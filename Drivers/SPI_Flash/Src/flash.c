// flash.c  — DMA 版 W25QXX 驱动
#include "flash.h"

// 外部 SPI handle
extern SPI_HandleTypeDef W25QXX_SPI_PORT;

// 内部完成标志（volatile，因为在中断/回调中修改）
static volatile uint8_t spi_dma_done_flag = 0;

// 超时时间默认（毫秒）
#ifndef W25QXX_DMA_TIMEOUT_MS
#define W25QXX_DMA_TIMEOUT_MS 5000
#endif

// ====================== 非 DMA 实现 ======================

// 发送单字节（不用 DMA）
static inline void SPI_Tx_Blocking(uint8_t data)
{
    HAL_SPI_Transmit(&W25QXX_SPI_PORT, &data, 1, 100);
}

// 发送 2 字节
static inline void SPI_Tx2_Blocking(uint16_t data)
{
    uint8_t tx[2];
    tx[0] = (uint8_t)(data >> 8);
    tx[1] = (uint8_t)(data & 0xFF);
    HAL_SPI_Transmit(&W25QXX_SPI_PORT, tx, 2, 100);
}

// 内部 DMA 阻塞封装：TransmitReceive（全双工）
static HAL_StatusTypeDef SPI_TxRx_DMA_Block(uint8_t *txBuf, uint8_t *rxBuf, uint16_t len, uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    spi_dma_done_flag = 0;
    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive_DMA(&W25QXX_SPI_PORT, txBuf, rxBuf, len);
    if (st != HAL_OK) return st;

    // 等待完成或超时
    while (!spi_dma_done_flag) {
        if ((HAL_GetTick() - start) > timeout_ms) {
            // 超时：尝试中止并返回错误
            HAL_SPI_Abort(&W25QXX_SPI_PORT);
            return HAL_TIMEOUT;
        }
    }
    return HAL_OK;
}

// 内部 DMA 阻塞封装：Transmit（单向）
static HAL_StatusTypeDef SPI_Tx_DMA_Block(uint8_t *txBuf, uint16_t len, uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    spi_dma_done_flag = 0;
    HAL_StatusTypeDef st = HAL_SPI_Transmit_DMA(&W25QXX_SPI_PORT, txBuf, len);
    if (st != HAL_OK) return st;

    while (!spi_dma_done_flag) {
        if ((HAL_GetTick() - start) > timeout_ms) {
            HAL_SPI_Abort(&W25QXX_SPI_PORT);
            return HAL_TIMEOUT;
        }
    }
    return HAL_OK;
}

// 内部 DMA 阻塞封装：Receive（只读时可用）
static HAL_StatusTypeDef SPI_Rx_DMA_Block(uint8_t *rxBuf, uint16_t len, uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    spi_dma_done_flag = 0;
    HAL_StatusTypeDef st = HAL_SPI_Receive_DMA(&W25QXX_SPI_PORT, rxBuf, len);
    if (st != HAL_OK) return st;

    while (!spi_dma_done_flag) {
        if ((HAL_GetTick() - start) > timeout_ms) {
            HAL_SPI_Abort(&W25QXX_SPI_PORT);
            return HAL_TIMEOUT;
        }
    }
    return HAL_OK;
}

// --- DMA 回调：覆盖 weak 实现（只在本文件内处理本设备的 SPI） ---
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &W25QXX_SPI_PORT) {
        spi_dma_done_flag = 1;
    }
}

void HAL_SPI_RxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &W25QXX_SPI_PORT) {
        spi_dma_done_flag = 1;
    }
}

void HAL_SPI_TxRxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &W25QXX_SPI_PORT) {
        spi_dma_done_flag = 1;
    }
}

// 如果 HAL 报错也清标志，避免死等（可选，但推荐）
void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi == &W25QXX_SPI_PORT) {
        spi_dma_done_flag = 1;
    }
}

// -------------------- 对外函数（保留函数名与接口，仅替换内部实现为 DMA） --------------------

void W25QXX_InitConfig(void)
{
    W25QXX_CS_H();//取消选择状态
}

// 单字节全双工（用 DMA 实现）
uint8_t W25QXX_ReadWriteByte(uint8_t bety)
{
    uint8_t rxTemp = 0;
    uint8_t tx = bety;
    // 使用短超时（你可以根据需要调整）
    if (SPI_TxRx_DMA_Block(&tx, &rxTemp, 1, W25QXX_DMA_TIMEOUT_MS) != HAL_OK) {
        // 出错则退回到阻塞 API（作为容错）或者返回 0xFF
        // 在此处选择返回 0xFF，或你可以调用 HAL_SPI_TransmitReceive 作为 fallback
        return 0xFF;
    }
    return rxTemp;
}

uint16_t W25QXX_ReadWriteHalfWord(uint16_t halfWord)
{
    uint16_t rxTemp = 0;
    uint8_t txBuf[2] = {(uint8_t)(halfWord >> 8), (uint8_t)(halfWord & 0xFF)};
    uint8_t rxBuf[2] = {0};
    if (SPI_TxRx_DMA_Block(txBuf, rxBuf, 2, W25QXX_DMA_TIMEOUT_MS) != HAL_OK) {
        return 0xFFFF;
    }
    rxTemp = (rxBuf[0] << 8) | rxBuf[1];
    return rxTemp;
}

/*
获取W25QXX设备ID
返回值：高8位生产ID
        低8位器件ID
*/
uint16_t W25QXX_GetID(void)
{
    uint16_t id=0;
    //发送读制造/器件号指令 0x90
    W25QXX_CS_L();
    W25QXX_ReadWriteByte(0x90);
    //发送24位地址，双字节对齐
    W25QXX_ReadWriteHalfWord(0x0000);    // 发送前两个字节：0x00 0x00
    W25QXX_ReadWriteByte(0x00);        // 发送第三个字节
    id = W25QXX_ReadWriteByte(0xFF)<<8;    //生产ID
    id |= W25QXX_ReadWriteByte(0xFF);        //器件ID
    W25QXX_CS_H();
    return id;
}

//读取状态寄存器
uint8_t W25QXX_ReadState(void)
{
    uint8_t state=0;
    W25QXX_CS_L();
    W25QXX_ReadWriteByte(0x05);
    state = W25QXX_ReadWriteByte(0xFF);//读取状态值
    W25QXX_CS_H();
    return state;
}
//写使能
void W25QXX_WriteENABLE(void)
{
    W25QXX_CS_L();
    SPI_Tx_Blocking(0x06);//写使能
    W25QXX_CS_H();
}

/*
    \brief：    扇区擦除（非 DMA）
*/
void W25QXX_SectorErase(uint32_t addr)
{
    while (W25QXX_ReadState() & W25QXX_BUSY); // 等待忙结束

    W25QXX_WriteENABLE();

    W25QXX_CS_L();
    SPI_Tx_Blocking(0x20);  // 扇区擦除命令

    // 发送地址 24bit
    SPI_Tx_Blocking((addr >> 16) & 0xFF);
    SPI_Tx_Blocking((addr >> 8) & 0xFF);
    SPI_Tx_Blocking(addr & 0xFF);

    W25QXX_CS_H();

}

/*
    \brief：    块擦除（非 DMA）
*/
void W25QXX_BlockErase(uint32_t addr)
{
    while (W25QXX_ReadState() & W25QXX_BUSY);

    W25QXX_WriteENABLE();

    W25QXX_CS_L();
    SPI_Tx_Blocking(0xD8);  // 64KB 块擦除（0xD8 比 0xDB 更常用）

    SPI_Tx_Blocking((addr >> 16) & 0xFF);
    SPI_Tx_Blocking((addr >> 8) & 0xFF);
    SPI_Tx_Blocking(addr & 0xFF);

    W25QXX_CS_H();
}

/*
    \brief：    自定义区域擦除（按扇区）
*/
void W25QXX_CustomErase(uint32_t addr, uint32_t len)
{
    uint32_t sectors = (len + W25QXX_SECTOR_SIZE - 1) / W25QXX_SECTOR_SIZE;
    for (uint32_t i = 0; i < sectors; i++)
    {
        W25QXX_SectorErase(addr + i * W25QXX_SECTOR_SIZE);
    }
}

/*
    \brief：    整片擦除（非 DMA）
*/
void W25QXX_ChipErase(void)
{
    while (W25QXX_ReadState() & W25QXX_BUSY);

    W25QXX_WriteENABLE();

    W25QXX_CS_L();
    SPI_Tx_Blocking(0x60);   // 全片擦除指令
    W25QXX_CS_H();

    while (W25QXX_ReadState() & W25QXX_BUSY);
}


/*
    \brief：    读数据
    \param：    addr：要读取的地址
                data：保存读取的数据
                size：读取的字节数（数据长度）
    \retval：    none
*/
void W25QXX_ReadData(uint32_t addr,uint8_t *data,uint16_t size)
{
    if(addr+size > W25QXX_END_ADDR)
    {
        return ;
    }
    uint8_t *pData=data;
    while(W25QXX_ReadState() & W25QXX_BUSY);//等待忙结束
    W25QXX_CS_L();
    W25QXX_ReadWriteByte(0x03);//读数据指令

    // 发送24位地址（保留你原来的双字节对齐方式）
    uint16_t addr_high = (addr & 0xFF0000) >> 16;        // 高8位地址
    uint16_t addr_mid_low = ((addr & 0xFF00) >> 8) << 8 | (addr & 0xFF);    // 中8位和低8位组合
    W25QXX_ReadWriteHalfWord((addr_high << 8) | (addr_mid_low >> 8));    // 发送高8位和中8位
    W25QXX_ReadWriteByte(addr & 0xFF);    // 发送低8位

    // 批量读取：使用一次 DMA 接收（tx 全为 0xFF）
    if (size > 0) {
        // 为了安全，动态分段读取，以避免一次性请求过大（可根据 MCU RAM/要求调整）
        const uint16_t MAX_DMA_CHUNK = 2048; // 每次最多读 2KB
        uint16_t remaining = size;
        while (remaining) {
            uint16_t this_len = (remaining > MAX_DMA_CHUNK) ? MAX_DMA_CHUNK : remaining;
            // 准备 txbuf 全 0xFF
            // 为避免在堆栈上分配很大的数组，逐次传输并使用同一小缓冲区，如果 this_len 较小可以使用局部数组
            // 这里我们用动态栈分配限制，若支持 VLAs 可以用 uint8_t txbuf[this_len];
            // 简化：当长度不是很大时直接申请临时缓冲（this_len <= MAX_DMA_CHUNK）
            uint8_t tx_dummy_buf[16]; // we will transmit in sub-chunks if this_len > 16
            uint16_t offset = 0;
            while (offset < this_len) {
                uint16_t sub = (this_len - offset > sizeof(tx_dummy_buf)) ? sizeof(tx_dummy_buf) : (this_len - offset);
                // 填充 tx_dummy_buf
                for (uint16_t i = 0; i < sub; ++i) tx_dummy_buf[i] = 0xFF;
                // 启动 DMA TxRx（注意 rx 指向 pData + offset_of_chunk）
                if (SPI_TxRx_DMA_Block(tx_dummy_buf, pData + offset, sub, W25QXX_DMA_TIMEOUT_MS) != HAL_OK) {
                    // 出错：中止并退出
                    W25QXX_CS_H();
                    return;
                }
                offset += sub;
            }

            remaining -= this_len;
            pData += this_len;
        }
    }

    W25QXX_CS_H();
}

//页编程
void W25QXX_PageWrite(uint32_t addr,uint8_t *data,uint16_t size)
{
    if(addr+size > W25QXX_END_ADDR)
        return ;
    uint8_t *pData = data;
    while(W25QXX_ReadState() & W25QXX_BUSY);//等待忙结束
    W25QXX_WriteENABLE();//写使能
    W25QXX_CS_L();
    W25QXX_ReadWriteByte(0x02);//页写指令

    // 使用双字节对齐发送地址
    uint16_t addr_high = (addr & 0xFF0000) >> 16;        // 高8位地址
    uint16_t addr_mid_low = ((addr & 0xFF00) >> 8) << 8 | (addr & 0xFF);    // 中8位和低8位组合
    W25QXX_ReadWriteHalfWord((addr_high << 8) | (addr_mid_low >> 8));    // 发送高8位和中8位
    W25QXX_ReadWriteByte(addr & 0xFF);    // 发送低8位

    // 批量写入数据：使用 DMA 发送（可以用 HAL_SPI_Transmit_DMA）
    // 为简化兼容性，分小块发送（page 内通常 size <= 256）
    uint16_t remaining = size;
    uint16_t offset = 0;
    const uint16_t TX_CHUNK = 512; // chunk size upper bound (通常不需要这么大)
    while (remaining) {
        uint16_t this_len = (remaining > TX_CHUNK) ? TX_CHUNK : remaining;
        // 由于 HAL_SPI_Transmit_DMA 只支持一次全部 tx，这里我们循环小段发送（blocking wrapper）
        if (SPI_Tx_DMA_Block(pData + offset, this_len, W25QXX_DMA_TIMEOUT_MS) != HAL_OK) {
            // 失败处理：退出并拉高 CS
            W25QXX_CS_H();
            return;
        }
        offset += this_len;
        remaining -= this_len;
    }

    W25QXX_CS_H();
}

/*
    \brief：    可跨页写数据（不考虑擦除，认为写入的地址都为0xFF）
    \param：    addr：要写入的地址
                data：写入的数据
                size：数据的数量（字节数）
    \retval：    none
*/
void W25QXX_StepOverPageWrite(uint32_t addr,uint8_t *data,uint32_t size)
{
    uint32_t addr_remain= 256 - addr%256;//当前页地址剩余
    uint8_t *pData=data;
    if(size <= addr_remain)
    {
        addr_remain = size;
    }
    while(1)
    {
        W25QXX_PageWrite(addr,pData,addr_remain);
        if(addr_remain == size) break;        //数据全部写入
        pData += addr_remain;    //数据地址偏移
        addr += addr_remain;    //地址偏移
        size -= addr_remain;    //计算剩余数据
        addr_remain = 256;//写入一页数据
        if(size <= addr_remain)    //计算当前页是否够写入剩余数据
        {
            addr_remain = size;
        }
    }
}

/*
    \brief：    可跨页写数据（考虑擦除和原有数据）
    \param：    addr：要写入的地址
                data：写入的数据
                size：数据的数量（字节数）
    \retval：    none
*/

void W25QXX_WriteData(uint32_t addr, uint8_t *data, uint32_t size)
{
    #define CHECK_BUFFER_SIZE 256
    static uint8_t check_buffer[CHECK_BUFFER_SIZE];

    static uint32_t write_size = 0;
    static uint32_t check_size = 0;
    
    uint32_t bytes_written = 0;
    
    while(bytes_written < size) {
        uint32_t sector_addr = addr - (addr % W25QXX_SECTOR_SIZE);
        uint32_t sector_offset = addr % W25QXX_SECTOR_SIZE;
        uint32_t remaining_in_sector = W25QXX_SECTOR_SIZE - sector_offset;
        if((size - bytes_written) < remaining_in_sector){
            write_size = size -bytes_written;
        }else{
            write_size = remaining_in_sector;
        }
        
        // 优化1：批量读取检查，而不是逐字节
        uint8_t need_erase = 0;
        uint32_t bytes_checked = 0;
        
        while(bytes_checked < write_size && !need_erase) {
            if(CHECK_BUFFER_SIZE < (write_size - bytes_checked)){
                check_size = CHECK_BUFFER_SIZE;
            }else{
                check_size = (write_size - bytes_checked);
            }
            
            // 批量读取检查
            W25QXX_ReadData(addr + bytes_checked, check_buffer, check_size);
            
            for(uint32_t i = 0; i < check_size; i++) {
                if(check_buffer[i] != 0xFF && 
                   check_buffer[i] != data[bytes_written + bytes_checked + i]) {
                    need_erase = 1;
                    break;
                }
            }
            bytes_checked += check_size;
        }
        
        if(need_erase) {
            // 优化2：减少不必要的读取
            // 直接擦除并写入需要的数据，跳过读取整个扇区
            W25QXX_SectorErase(sector_addr);
            
            // 只写入需要的数据，其他部分保持0xFF
            W25QXX_StepOverPageWrite(addr, data + bytes_written, write_size);
        } else {
            // 不需要擦除，直接写入
            W25QXX_StepOverPageWrite(addr, data + bytes_written, write_size);
        }
        
        addr += write_size;
        bytes_written += write_size;
    }
}
/*
使用此函数，写入速度约为3KB/s
void W25QXX_WriteData(uint32_t addr, uint8_t *data, uint32_t size)
{
    #define BUFFER_SIZE 256  // 使用256字节缓冲区
    static uint8_t buffer[BUFFER_SIZE];  // 只用一个缓冲区

    uint32_t bytes_processed = 0;
    uint32_t current_addr = addr;
    uint8_t *current_data = data;

    while(bytes_processed < size) {
        uint32_t sector_addr = current_addr - (current_addr % W25QXX_SECTOR_SIZE);
        uint32_t sector_offset = current_addr % W25QXX_SECTOR_SIZE;
        uint32_t remaining_in_sector = W25QXX_SECTOR_SIZE - sector_offset;
        uint32_t chunk_size = (size - bytes_processed < remaining_in_sector) ?
                             (size - bytes_processed) : remaining_in_sector;

        // 检查是否需要擦除（逐字节检查）
        uint8_t need_erase = 0;
        for(uint32_t i = 0; i < chunk_size; i++) {
            uint8_t current_byte;
            W25QXX_ReadData(current_addr + i, &current_byte, 1);
            if(current_byte != 0xFF && current_data[i] != current_byte) {
                need_erase = 1;
                break;
            }
        }

        if(need_erase) {
            // 需要擦除整个扇区
            // 分块读取-修改-写入整个扇区
            for(uint32_t sector_pos = 0; sector_pos < W25QXX_SECTOR_SIZE; sector_pos += BUFFER_SIZE) {
                uint32_t read_size = (W25QXX_SECTOR_SIZE - sector_pos > BUFFER_SIZE) ?
                                   BUFFER_SIZE : (W25QXX_SECTOR_SIZE - sector_pos);

                // 读取当前块（使用 DMA 读取）
                W25QXX_ReadData(sector_addr + sector_pos, buffer, read_size);

                // 如果是包含要写入数据的块，进行修改
                if(sector_pos <= sector_offset && sector_pos + read_size > sector_offset) {
                    uint32_t data_start = (sector_offset > sector_pos) ? (sector_offset - sector_pos) : 0;
                    uint32_t data_end = (sector_offset + chunk_size - sector_pos < read_size) ?
                                      (sector_offset + chunk_size - sector_pos) : read_size;
                    for(uint32_t j = data_start; j < data_end; j++) {
                        buffer[j] = current_data[j - data_start];
                    }
                }

                // 如果是擦除后的第一次写入，直接写入；否则需要先擦除
                if(sector_pos == 0) {
                    W25QXX_SectorErase(sector_addr);
                }

                W25QXX_StepOverPageWrite(sector_addr + sector_pos, buffer, read_size);
            }
        } else {
            // 不需要擦除，直接写入
            W25QXX_StepOverPageWrite(current_addr, current_data, chunk_size);
        }

        current_addr += chunk_size;
        current_data += chunk_size;
        bytes_processed += chunk_size;
    }
}
*/
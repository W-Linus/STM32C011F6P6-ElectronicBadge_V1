#include "ymodem.h"
#include <stdio.h>
#include "stm32c0xx_hal.h"

// 静态缓冲区 - 使用最小内存
static uint8_t ymodem_buffer[YMODEM_BUFFER_SIZE];
static uint16_t buffer_index = 0;
static uint16_t expected_packet_size = 0;

// 私有函数声明
static void send_response(uint8_t response);
static void parse_file_header(YModem_Handle_t *hmodem);
static uint16_t calculate_crc16(uint8_t *data, uint16_t length);
static bool verify_packet(YModem_Handle_t *hmodem);
static void handle_data_packet(YModem_Handle_t *hmodem);
static void handle_eot(YModem_Handle_t *hmodem);

// 简单的atoi实现，避免stdlib依赖
static uint32_t simple_atoi(const char *str) {
    uint32_t result = 0;
    
    while (*str >= '0' && *str <= '9') {
        result = result * 10 + (*str - '0');
        str++;
    }
    
    return result;
}

// 初始化YModem句柄
void YModem_Init(YModem_Handle_t *hmodem) {
    memset(hmodem, 0, sizeof(YModem_Handle_t));
    hmodem->state = YM_STATE_IDLE;
    hmodem->max_retries = 10;
    hmodem->use_crc = 1;          // 默认使用CRC校验
    hmodem->timeout_counter = 3000; // 3秒超时
}

// 启动YModem传输
void YModem_Start(YModem_Handle_t *hmodem, uint32_t flash_addr) {
    if (hmodem->state != YM_STATE_IDLE) {
        return;
    }
    
    // 重置状态
    memset(ymodem_buffer, 0, sizeof(ymodem_buffer));
    buffer_index = 0;
    expected_packet_size = 0;
    
    hmodem->state = YM_STATE_WAIT_HEADER;
    hmodem->flash_address = flash_addr;
    hmodem->bytes_received = 0;
    hmodem->bytes_written = 0;
    hmodem->expected_block = 1;
    hmodem->retry_count = 0;
    hmodem->is_first_packet = 1;
    hmodem->header_received = 0;
    hmodem->file_size_valid = 0;
    
    // 发送'C'启动传输（标准YModem启动方式）
    printf("YModem: Waiting for file transfer...\r\n");
    printf("YModem: Send 'C' to start CRC mode\r\n");
    send_response('C');  // 发送'C'请求使用CRC模式
}

// 处理接收到的字节
void YModem_ProcessByte(YModem_Handle_t *hmodem, uint8_t byte) {
    // 检查是否处于接收状态
    if (hmodem->state != YM_STATE_WAIT_HEADER &&
        hmodem->state != YM_STATE_RECEIVING_HEADER &&
        hmodem->state != YM_STATE_RECEIVING_DATA &&
        hmodem->state != YM_STATE_WAIT_DATA) {
        return;
    }
    
    // 重置重试计数
    hmodem->retry_count = 0;
    
    // 处理特殊字符
    if (buffer_index == 0) {
        switch (byte) {
            case EOT:
                if (hmodem->state == YM_STATE_WAIT_DATA || 
                    hmodem->state == YM_STATE_WAIT_EOT) {
                    // 处理传输结束
                    handle_eot(hmodem);
                }
                return;
                
            case CAN:
                if (hmodem->state != YM_STATE_IDLE) {
                    // 收到取消信号
                    hmodem->state = YM_STATE_CANCELED;
                    send_response(ACK);
                    if (hmodem->on_complete) {
                        hmodem->on_complete(YM_ERROR_CANCELED);
                    }
                }
                return;
        }
    }
    
    // 检查是否是新数据包的开始
    if (buffer_index == 0) {
        if (byte == SOH) {
            // 128字节数据包
            expected_packet_size = YMODEM_HEADER_SIZE + YMODEM_DATA_SIZE + YMODEM_CRC_SIZE;
            hmodem->state = YM_STATE_RECEIVING_HEADER;
            printf("YModem: Receiving 128-byte packet\r\n");
        } else if (byte == STX) {
            // 1024字节数据包
            // 注意：我们需要更大的缓冲区来处理1024字节
            // 由于STM32C0资源有限，我们可能无法处理1024字节
            printf("YModem: 1024-byte packet detected - not supported!\r\n");
            send_response(NAK);  // 发送NAK拒绝1024字节包
            return;
        } else {
            // 无效起始字符，忽略
            return;
        }
    }
    
    // 存储字节到缓冲区
    if (buffer_index < YMODEM_BUFFER_SIZE) {
        ymodem_buffer[buffer_index++] = byte;
    } else {
        // 缓冲区溢出
        printf("YModem: Buffer overflow!\r\n");
        buffer_index = 0;
        send_response(NAK);
        return;
    }
    
    // 检查是否收到完整的数据包
    if (buffer_index == expected_packet_size) {
        // 验证数据包
        if (verify_packet(hmodem)) {
            // 处理数据包
            if (hmodem->is_first_packet && ymodem_buffer[1] == 0) {
                // 第一个包是文件头
                parse_file_header(hmodem);
                send_response(ACK);
                hmodem->state = YM_STATE_WAIT_DATA;
            } else {
                // 数据包
                handle_data_packet(hmodem);
                send_response(ACK);
                hmodem->state = YM_STATE_WAIT_DATA;
            }
        } else {
            // 验证失败，请求重传
            send_response(NAK);
        }
        
        // 重置缓冲区
        buffer_index = 0;
        expected_packet_size = 0;
    }
}

// 处理超时
void YModem_ProcessTimeout(YModem_Handle_t *hmodem) {
    if (hmodem->state == YM_STATE_IDLE || 
        hmodem->state == YM_STATE_COMPLETE ||
        hmodem->state == YM_STATE_ERROR ||
        hmodem->state == YM_STATE_CANCELED) {
        return;
    }
    
    hmodem->retry_count++;
    
    if (hmodem->retry_count >= hmodem->max_retries) {
        // 超过最大重试次数
        printf("YModem: Max retries exceeded\r\n");
        hmodem->state = YM_STATE_ERROR;
        hmodem->error = YM_ERROR_TIMEOUT;
        send_response(CAN);
        send_response(CAN);
        
        if (hmodem->on_complete) {
            hmodem->on_complete(YM_ERROR_TIMEOUT);
        }
        return;
    }
    
    // 根据状态处理超时
    switch (hmodem->state) {
        case YM_STATE_WAIT_HEADER:
            // 重新发送启动字符
            printf("YModem: Timeout, resending 'C'\r\n");
            send_response('C');
            break;
            
        case YM_STATE_WAIT_DATA:
        case YM_STATE_RECEIVING_HEADER:
        case YM_STATE_RECEIVING_DATA:
            // 请求重传
            send_response(NAK);
            // 重置接收状态
            buffer_index = 0;
            expected_packet_size = 0;
            hmodem->state = YM_STATE_WAIT_DATA;
            break;
            
        case YM_STATE_WAIT_EOT:
            // 可能ACK丢失，重新发送ACK
            send_response(ACK);
            break;
            
        default:
            break;
    }
}

// 取消传输
void YModem_Cancel(YModem_Handle_t *hmodem) {
    if (hmodem->state != YM_STATE_IDLE && 
        hmodem->state != YM_STATE_COMPLETE &&
        hmodem->state != YM_STATE_ERROR &&
        hmodem->state != YM_STATE_CANCELED) {
        
        send_response(CAN);
        send_response(CAN);
        hmodem->state = YM_STATE_CANCELED;
        
        if (hmodem->on_complete) {
            hmodem->on_complete(YM_ERROR_CANCELED);
        }
    }
}

// 检查是否繁忙
bool YModem_IsBusy(YModem_Handle_t *hmodem) {
    return (hmodem->state != YM_STATE_IDLE && 
            hmodem->state != YM_STATE_COMPLETE &&
            hmodem->state != YM_STATE_ERROR &&
            hmodem->state != YM_STATE_CANCELED);
}

// ==================== 私有函数实现 ====================

// 发送响应
static void send_response(uint8_t response) {
    HAL_UART_Transmit(&YMODEM_UART, &response, 1, 100);
}

// 计算CRC16
static uint16_t calculate_crc16(uint8_t *data, uint16_t length) {
    uint16_t crc = 0x0000;
    uint16_t i;
    
    while (length--) {
        crc ^= (uint16_t)(*data++) << 8;
        
        for (i = 0; i < 8; i++) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;  // CRC-CCITT多项式
            } else {
                crc <<= 1;
            }
        }
    }
    
    return crc;
}

// 验证数据包
static bool verify_packet(YModem_Handle_t *hmodem) {
    uint8_t block_num = ymodem_buffer[1];
    uint8_t block_complement = ymodem_buffer[2];
    
    // 验证块编号
    if ((uint16_t)block_num + (uint16_t)block_complement != 0xFF) {
        printf("YModem: Block number error: %d + %d != 255\r\n", 
               block_num, block_complement);
        return false;
    }
    
    // 如果是第一个数据包（块0），不检查序号
    if (!hmodem->is_first_packet || block_num != 0) {
        // 检查块编号连续性
        if (block_num != hmodem->expected_block) {
            printf("YModem: Sequence error: expected %d, got %d\r\n",
                   hmodem->expected_block, block_num);
            return false;
        }
    }
    
    // 验证CRC
    if (hmodem->use_crc) {
        uint16_t received_crc = (ymodem_buffer[YMODEM_HEADER_SIZE + YMODEM_DATA_SIZE] << 8) |
                                 ymodem_buffer[YMODEM_HEADER_SIZE + YMODEM_DATA_SIZE + 1];
        uint16_t calculated_crc = calculate_crc16(&ymodem_buffer[1], 
                                                  YMODEM_HEADER_SIZE + YMODEM_DATA_SIZE - 1);
        
        if (received_crc != calculated_crc) {
            printf("YModem: CRC error: received 0x%04X, calculated 0x%04X\r\n",
                   received_crc, calculated_crc);
            return false;
        }
    }
    
    return true;
}

// 解析文件头
static void parse_file_header(YModem_Handle_t *hmodem) {
    uint8_t *data = &ymodem_buffer[YMODEM_HEADER_SIZE];
    uint16_t i = 0;
    
    // 解析文件名
    for (i = 0; i < sizeof(hmodem->filename) - 1 && data[i] != 0; i++) {
        hmodem->filename[i] = data[i];
    }
    hmodem->filename[i] = '\0';
    
    // 跳过文件名结束符
    while (*data != 0 && data < &ymodem_buffer[YMODEM_BUFFER_SIZE]) {
        data++;
    }
    data++; // 跳过NULL
    
    // 解析文件大小
    if (*data != 0 && data < &ymodem_buffer[YMODEM_BUFFER_SIZE]) {
        char size_str[16] = {0};
        i = 0;
        
        while (*data != 0 && i < sizeof(size_str) - 1) {
            size_str[i++] = *data++;
        }
        size_str[i] = '\0';
        
        hmodem->file_size = simple_atoi(size_str);
        hmodem->file_size_valid = 1;
        
        printf("YModem: Receiving file: %s, size: %lu bytes\r\n",
               hmodem->filename, hmodem->file_size);
    }
    
    hmodem->is_first_packet = 0;
}

// 处理数据包
static void handle_data_packet(YModem_Handle_t *hmodem) {
    uint8_t *data = &ymodem_buffer[YMODEM_HEADER_SIZE];
    uint32_t data_size = YMODEM_DATA_SIZE;
    
    // 如果是最后一个包，需要根据文件大小调整
    if (hmodem->file_size_valid) {
        uint32_t remaining = hmodem->file_size - hmodem->bytes_received;
        if (remaining < data_size) {
            data_size = remaining;
        }
    }
    
    // 写入Flash
    if (hmodem->write_flash) {
        //留空
    } else {
        // 如果没有提供写入函数，输出错误
        printf("YModem: No flash write function provided!\r\n");
        hmodem->state = YM_STATE_ERROR;
        hmodem->error = YM_ERROR_FLASH;
        return;
    }
    
    // 更新计数
    hmodem->bytes_written += data_size;
    hmodem->bytes_received += data_size;
    hmodem->expected_block++;
    
    // 进度回调
    if (hmodem->on_progress && hmodem->file_size_valid) {
        hmodem->on_progress(hmodem->bytes_received, hmodem->file_size);
    }
    
    // 检查是否完成
    if (hmodem->file_size_valid && 
        hmodem->bytes_received >= hmodem->file_size) {
        hmodem->state = YM_STATE_WAIT_EOT;
    }
}

// 处理EOT（传输结束）
static void handle_eot(YModem_Handle_t *hmodem) {
    if (hmodem->state == YM_STATE_WAIT_DATA) {
        // 第一次EOT，确认接收完成
        send_response(ACK);
        hmodem->state = YM_STATE_WAIT_EOT;
        printf("YModem: File received, waiting for completion...\r\n");
    } else if (hmodem->state == YM_STATE_WAIT_EOT) {
        // 第二次EOT，传输完成
        send_response(ACK);
        hmodem->state = YM_STATE_COMPLETE;
        printf("YModem: Transfer complete! Received %lu bytes\r\n",
               hmodem->bytes_received);
        
        if (hmodem->on_complete) {
            hmodem->on_complete(YM_ERROR_NONE);
        }
    } else {
        // 意外收到EOT
        printf("YModem: Unexpected EOT in state %d\r\n", hmodem->state);
        send_response(NAK);
    }
}
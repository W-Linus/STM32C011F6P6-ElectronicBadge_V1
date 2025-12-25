/* vim: set ai et ts=4 sw=4: */
/*
  STM32C0-adapted ST7735 driver
  - Replaced stm32g0xx include with stm32c0xx
  - Added ST7735_SPI_Write(...) wrapper that ensures 16-bit alignment for DMA/word accesses
    by copying unaligned buffers into an aligned temporary buffer in chunks.
  - All previous HAL_SPI_Transmit calls are routed through ST7735_SPI_Write.
  - Original functionality preserved.
*/

#include "stm32c0xx_hal.h"
#include "st7735.h"
#include <string.h>

#define DELAY 0x80

// based on Adafruit ST7735 library for Arduino
static const uint8_t
  init_cmds1[] = {            // Init for 7735R, part 1 (red or green tab)
    15,                       // 15 commands in list:
    ST7735_SWRESET,   DELAY,  //  1: Software reset, 0 args, w/delay
      150,                    //     150 ms delay
    ST7735_SLPOUT ,   DELAY,  //  2: Out of sleep mode, 0 args, w/delay
      255,                    //     500 ms delay
    ST7735_FRMCTR1, 3      ,  //  3: Frame rate ctrl - normal mode, 3 args:
      0x01, 0x2C, 0x2D,       //     Rate = fosc/(1x2+40) * (LINE+2C+2D)
    ST7735_FRMCTR2, 3      ,  //  4: Frame rate control - idle mode, 3 args:
      0x01, 0x2C, 0x2D,       //     Rate = fosc/(1x2+40) * (LINE+2C+2D)
    ST7735_FRMCTR3, 6      ,  //  5: Frame rate ctrl - partial mode, 6 args:
      0x01, 0x2C, 0x2D,       //     Dot inversion mode
      0x01, 0x2C, 0x2D,       //     Line inversion mode
    ST7735_INVCTR , 1      ,  //  6: Display inversion ctrl, 1 arg, no delay:
      0x07,                   //     No inversion
    ST7735_PWCTR1 , 3      ,  //  7: Power control, 3 args, no delay:
      0xA2,
      0x02,                   //     -4.6V
      0x84,                   //     AUTO mode
    ST7735_PWCTR2 , 1      ,  //  8: Power control, 1 arg, no delay:
      0xC5,                   //     VGH25 = 2.4C VGSEL = -10 VGH = 3 * AVDD
    ST7735_PWCTR3 , 2      ,  //  9: Power control, 2 args, no delay:
      0x0A,                   //     Opamp current small
      0x00,                   //     Boost frequency
    ST7735_PWCTR4 , 2      ,  // 10: Power control, 2 args, no delay:
      0x8A,                   //     BCLK/2, Opamp current small & Medium low
      0x2A,  
    ST7735_PWCTR5 , 2      ,  // 11: Power control, 2 args, no delay:
      0x8A, 0xEE,
    ST7735_VMCTR1 , 1      ,  // 12: Power control, 1 arg, no delay:
      0x0E,
    ST7735_INVOFF , 0      ,  // 13: Don't invert display, no args, no delay
    ST7735_MADCTL , 1      ,  // 14: Memory access control (directions), 1 arg:
      ST7735_ROTATION,        //     row addr/col addr, bottom to top refresh
    ST7735_COLMOD , 1      ,  // 15: set color mode, 1 arg, no delay:
      0x05 },                 //     16-bit color

#if (defined(ST7735_IS_128X128) || defined(ST7735_IS_160X128))
  init_cmds2[] = {            // Init for 7735R, part 2 (1.44" display)
    2,                        //  2 commands in list:
    ST7735_CASET  , 4      ,  //  1: Column addr set, 4 args, no delay:
      0x00, 0x00,             //     XSTART = 0
      0x00, 0x7F,             //     XEND = 127
    ST7735_RASET  , 4      ,  //  2: Row addr set, 4 args, no delay:
      0x00, 0x00,             //     XSTART = 0
      0x00, 0x7F },           //     XEND = 127
#endif // ST7735_IS_128X128

#ifdef ST7735_IS_160X80
  init_cmds2[] = {            // Init for 7735S, part 2 (160x80 display)
    3,                        //  3 commands in list:
    ST7735_CASET  , 4      ,  //  1: Column addr set, 4 args, no delay:
      0x00, 0x00,             //     XSTART = 0
      0x00, 0x4F,             //     XEND = 79
    ST7735_RASET  , 4      ,  //  2: Row addr set, 4 args, no delay:
      0x00, 0x00,             //     XSTART = 0
      0x00, 0x9F ,            //     XEND = 159
    ST7735_INVOFF, 1},        //  3: Invert colors
#endif

  init_cmds3[] = {            // Init for 7735R, part 3 (red or green tab)
    4,                        //  4 commands in list:
    ST7735_GMCTRP1, 16      , //  1: Magical unicorn dust, 16 args, no delay:
      0x02, 0x1c, 0x07, 0x12,
      0x37, 0x32, 0x29, 0x2d,
      0x29, 0x25, 0x2B, 0x39,
      0x00, 0x01, 0x03, 0x10,
    ST7735_GMCTRN1, 16      , //  2: Sparkles and rainbows, 16 args, no delay:
      0x03, 0x1d, 0x07, 0x06,
      0x2E, 0x2C, 0x29, 0x2D,
      0x2E, 0x2E, 0x37, 0x3F,
      0x00, 0x00, 0x02, 0x10,
    ST7735_NORON  ,    DELAY, //  3: Normal display on, no args, w/delay
      10,                     //     10 ms delay
    ST7735_DISPON ,    DELAY, //  4: Main screen turn on, no args w/delay
      100 };                  //     100 ms delay

/* ---------------------- Alignment-safe SPI transmit ----------------------
   STM32C0 SPI (Cortex-M0+) may hardfault if peripheral attempts half-word
   memory accesses to unaligned addresses (e.g. LDRH to odd address).
   To be safe, copy unaligned buffers to a 2-byte aligned temporary buffer
   and transmit in chunks. */
/*
static void ST7735_SPI_Write(uint8_t *data, uint32_t size){
    // 如果SPI正忙，等待
    while(HAL_SPI_GetState(&ST7735_SPI_PORT) == HAL_SPI_STATE_BUSY_TX);
    
    // 对齐检查
    if ((((uint32_t)data) & 0x1) == 0) {
        uint32_t remaining = size;
        uint8_t *ptr = data;
        
        while (remaining) {
            uint32_t chunk = (remaining > 0xFFFF) ? 0xFFFF : remaining;
            
            // 清除SPI错误标志（如果有）
            __HAL_SPI_CLEAR_OVRFLAG(&ST7735_SPI_PORT);
            
            // 开始DMA传输
            HAL_StatusTypeDef status = HAL_SPI_Transmit_DMA(&ST7735_SPI_PORT, ptr, (uint16_t)chunk);
            
            if (status == HAL_OK) {
                // 等待DMA传输完成
                while (HAL_SPI_GetState(&ST7735_SPI_PORT) == HAL_SPI_STATE_BUSY_TX);
            } else {
                // 如果DMA失败，回退到阻塞模式
                HAL_SPI_Transmit(&ST7735_SPI_PORT, ptr, (uint16_t)chunk, HAL_MAX_DELAY);
            }
            
            ptr += chunk;
            remaining -= chunk;
        }
        return;
    }
    
    // 非对齐缓冲区处理
    static uint8_t aligned_buf[512] __attribute__((aligned(2)));
    uint32_t remaining = size;
    uint8_t *ptr = data;
    
    while (remaining) {
        uint32_t chunk = (remaining > sizeof(aligned_buf)) ? sizeof(aligned_buf) : remaining;
        memcpy(aligned_buf, ptr, chunk);
        
        // 等待SPI就绪
        while(HAL_SPI_GetState(&ST7735_SPI_PORT) == HAL_SPI_STATE_BUSY_TX);
        
        HAL_StatusTypeDef status = HAL_SPI_Transmit_DMA(&ST7735_SPI_PORT, aligned_buf, (uint16_t)chunk);
        
        if (status == HAL_OK) {
            // 等待传输完成
            while (HAL_SPI_GetState(&ST7735_SPI_PORT) == HAL_SPI_STATE_BUSY_TX);
        } else {
            HAL_SPI_Transmit(&ST7735_SPI_PORT, aligned_buf, (uint16_t)chunk, HAL_MAX_DELAY);
        }
        
        ptr += chunk;
        remaining -= chunk;
    }
}
*/

static void ST7735_SPI_Write(uint8_t *data, uint32_t size)
{
    // If buffer address is even/aligned, we can transmit directly.
    if ((((uint32_t)data) & 0x1) == 0) {
        // transmit in chunks if size is large (some HAL drivers may limit length)
        uint32_t remaining = size;
        uint8_t *ptr = data;
        while (remaining) {
            uint32_t chunk = (remaining > 0xFFFF) ? 0xFFFF : remaining;
            HAL_SPI_Transmit_DMA(&ST7735_SPI_PORT, ptr, (uint16_t)chunk);
            while(HAL_SPI_GetState(&hspi1) != HAL_SPI_STATE_READY){
              //等待SPI就绪
            }
            //HAL_SPI_Transmit(&ST7735_SPI_PORT, ptr, (uint16_t)chunk, HAL_MAX_DELAY);
            ptr += chunk;
            remaining -= chunk;
        }
        return;
    }

    // Unaligned: copy to aligned temporary buffer in chunks
    static uint8_t aligned_buf[512] __attribute__((aligned(2)));
    uint32_t remaining = size;
    uint8_t *ptr = data;
    while (remaining) {
        uint32_t chunk = (remaining > sizeof(aligned_buf)) ? sizeof(aligned_buf) : remaining;
        memcpy(aligned_buf, ptr, chunk);
        HAL_SPI_Transmit_DMA(&ST7735_SPI_PORT, aligned_buf, (uint16_t)chunk);
        while(HAL_SPI_GetState(&hspi1) != HAL_SPI_STATE_READY){
          //等待SPI就绪
        }
        //HAL_SPI_Transmit(&ST7735_SPI_PORT, aligned_buf, (uint16_t)chunk, HAL_MAX_DELAY);
        ptr += chunk;
        remaining -= chunk;
    }
}


/* ---------------------- low-level helpers ---------------------- */

static void ST7735_Select() {
    HAL_GPIO_WritePin(ST7735_CS_GPIO_Port, ST7735_CS_Pin, GPIO_PIN_RESET);
}

void ST7735_Unselect() {
    HAL_GPIO_WritePin(ST7735_CS_GPIO_Port, ST7735_CS_Pin, GPIO_PIN_SET);
}

static void ST7735_Reset() {
    HAL_GPIO_WritePin(ST7735_RES_GPIO_Port, ST7735_RES_Pin, GPIO_PIN_RESET);
    HAL_Delay(5);
    HAL_GPIO_WritePin(ST7735_RES_GPIO_Port, ST7735_RES_Pin, GPIO_PIN_SET);
}

static void ST7735_WriteCommand(uint8_t cmd) {
    HAL_GPIO_WritePin(ST7735_DC_GPIO_Port, ST7735_DC_Pin, GPIO_PIN_RESET);
    ST7735_SPI_Write(&cmd, 1);
}

static void ST7735_WriteData(uint8_t* buff, size_t buff_size) {
    HAL_GPIO_WritePin(ST7735_DC_GPIO_Port, ST7735_DC_Pin, GPIO_PIN_SET);
    ST7735_SPI_Write(buff, (uint32_t)buff_size);
}

static void ST7735_ExecuteCommandList(const uint8_t *addr) {
    uint8_t numCommands, numArgs;
    uint16_t ms;

    numCommands = *addr++;
    while(numCommands--) {
        uint8_t cmd = *addr++;
        ST7735_WriteCommand(cmd);

        numArgs = *addr++;
        // If high bit set, delay follows args
        ms = numArgs & DELAY;
        numArgs &= ~DELAY;
        if(numArgs) {
            ST7735_WriteData((uint8_t*)addr, numArgs);
            addr += numArgs;
        }

        if(ms) {
            ms = *addr++;
            if(ms == 255) ms = 500;
            HAL_Delay(ms);
        }
    }
}

static void ST7735_SetAddressWindow(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1) {
    // column address set
    ST7735_WriteCommand(ST7735_CASET);
    uint8_t data[] = { 0x00, x0 + ST7735_XSTART, 0x00, x1 + ST7735_XSTART };
    ST7735_WriteData(data, sizeof(data));

    // row address set
    ST7735_WriteCommand(ST7735_RASET);
    data[1] = y0 + ST7735_YSTART;
    data[3] = y1 + ST7735_YSTART;
    ST7735_WriteData(data, sizeof(data));

    // write to RAM
    ST7735_WriteCommand(ST7735_RAMWR);
}

void ST7735_Init() {
    ST7735_Select();
    ST7735_Reset();
    ST7735_ExecuteCommandList(init_cmds1);
    ST7735_ExecuteCommandList(init_cmds2);
    ST7735_ExecuteCommandList(init_cmds3);
    ST7735_Unselect();
}

void ST7735_DrawPixel(uint16_t x, uint16_t y, uint16_t color) {
    if((x >= ST7735_WIDTH) || (y >= ST7735_HEIGHT))
        return;

    ST7735_Select();

    ST7735_SetAddressWindow(x, y, x+1, y+1);
    uint8_t data[] = { (uint8_t)(color >> 8), (uint8_t)(color & 0xFF) };
    ST7735_WriteData(data, sizeof(data));

    ST7735_Unselect();
}

static void ST7735_WriteChar(uint16_t x, uint16_t y, uint8_t ch, FontDef font, uint16_t color, uint16_t bgcolor) {
    uint32_t i, b, j;

    ST7735_SetAddressWindow(x, y, x+font.width-1, y+font.height-1);

    for(i = 0; i < font.height; i++) {
        b = font.data[(ch - 32) * font.height + i];
        for(j = 0; j < font.width; j++) {
            if((b << j) & 0x8000)  {
                uint8_t data[] = { (uint8_t)(color >> 8), (uint8_t)(color & 0xFF) };
                ST7735_WriteData(data, sizeof(data));
            } else {
                uint8_t data[] = { (uint8_t)(bgcolor >> 8), (uint8_t)(bgcolor & 0xFF) };
                ST7735_WriteData(data, sizeof(data));
            }
        }
    }
}

void ST7735_WriteString(uint16_t x, uint16_t y, const uint8_t* str, FontDef font, uint16_t color, uint16_t bgcolor) {
    ST7735_Select();

    while(*str) {
        if(x + font.width >= ST7735_WIDTH) {
            x = 0;
            y += font.height;
            if(y + font.height >= ST7735_HEIGHT) {
                break;
            }

            if(*str == ' ') {
                // skip spaces in the beginning of the new line
                str++;
                continue;
            }
        }

        ST7735_WriteChar(x, y, *str, font, color, bgcolor);
        x += font.width;
        str++;
    }

    ST7735_Unselect();
}

void ST7735_FillRectangle(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    // clipping
    if((x >= ST7735_WIDTH) || (y >= ST7735_HEIGHT)) return;
    if((x + w - 1) >= ST7735_WIDTH) w = ST7735_WIDTH - x;
    if((y + h - 1) >= ST7735_HEIGHT) h = ST7735_HEIGHT - y;

    ST7735_Select();
    ST7735_SetAddressWindow(x, y, x+w-1, y+h-1);

    uint8_t data[] = { (uint8_t)(color >> 8), (uint8_t)(color & 0xFF) };
    HAL_GPIO_WritePin(ST7735_DC_GPIO_Port, ST7735_DC_Pin, GPIO_PIN_SET);
    for(uint16_t yy = h; yy > 0; yy--) {
        for(uint16_t xx = w; xx > 0; xx--) {
            ST7735_SPI_Write(data, sizeof(data));
        }
    }

    ST7735_Unselect();
}

void ST7735_FillScreen(uint16_t color) {
    ST7735_FillRectangle(0, 0, ST7735_WIDTH, ST7735_HEIGHT, color);
}

void ST7735_DrawImage(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t* data) {
    if((x >= ST7735_WIDTH) || (y >= ST7735_HEIGHT)) return;
    if((x + w - 1) >= ST7735_WIDTH) return;
    if((y + h - 1) >= ST7735_HEIGHT) return;

    ST7735_Select();
    ST7735_SetAddressWindow(x, y, x+w-1, y+h-1);
    // data is 16-bit pixels; transmit as bytes
    ST7735_WriteData((uint8_t*)data, (size_t)sizeof(uint16_t) * (size_t)w * (size_t)h);
    ST7735_Unselect();
}


void ST7735_WriteChinese(uint16_t x, uint16_t y, uint16_t ChineseIndex, uint8_t ChineseFonts[][32], uint16_t color, uint16_t bgcolor){
    uint8_t c_Height = 16; // height of Chinese Character
    uint8_t c_Width = 16; // width of Chinese Character
    uint16_t c_Temp=0;
    uint8_t c_Temp_1,c_Temp_2;

    ST7735_Select();

    ST7735_SetAddressWindow(x, y, x+16-1, y+16-1);

        for(int i = 0; i < 32; i+=2){
            c_Temp&=0;
            c_Temp_1=ChineseFonts[ChineseIndex][i];
            c_Temp_2=ChineseFonts[ChineseIndex][i+1];
            c_Temp=c_Temp_1;
            c_Temp<<=8;
            c_Temp+=c_Temp_2;

            
            for(int j = 0; j < c_Width; j++){
                if((c_Temp<<j)&0x8000){
                    uint8_t data[]={ (uint8_t)(color>>8),(uint8_t)(color&0xFF) };
                    ST7735_WriteData(data,sizeof(data));
                }else{
                    uint8_t data[]={ (uint8_t)(bgcolor>>8),(uint8_t)(bgcolor&0xFF) };
                    ST7735_WriteData(data,sizeof(data));
                }
            
            }
            
        }
    ST7735_Unselect();
}

void ST7735_InvertColors(bool invert) {
    ST7735_Select();
    ST7735_WriteCommand(invert ? ST7735_INVON : ST7735_INVOFF);
    ST7735_Unselect();
}

void ST7735_BackLight_ON(void){
  __HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
	//HAL_GPIO_WritePin(ST7735_BackLight_GPIO_Port,ST7735_BackLight_Pin,GPIO_PIN_RESET);
}


void ST7735_BackLight_OFF(void){
  __HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 0);
	//HAL_GPIO_WritePin(ST7735_BackLight_GPIO_Port,ST7735_BackLight_Pin,GPIO_PIN_SET);
}

void ST7735_DrawImageFromFlash(uint16_t x, uint16_t y, uint16_t w, uint16_t h, 
                               uint32_t flash_addr, uint8_t* buffer, uint16_t buffer_size) {
    uint32_t bytes_per_row = w * 2;
    uint32_t total_bytes = w * h * 2;
    uint32_t bytes_read = 0;
    
    if((x >= ST7735_WIDTH) || (y >= ST7735_HEIGHT)) return;
    if((x + w - 1) >= ST7735_WIDTH) return;
    if((y + h - 1) >= ST7735_HEIGHT) return;
    
    ST7735_Select();
    ST7735_SetAddressWindow(x, y, x+w-1, y+h-1);
    
    // 分块传输
    while(bytes_read < total_bytes) {
        uint16_t bytes_to_read = (total_bytes - bytes_read) > buffer_size ? 
                                 buffer_size : (total_bytes - bytes_read);
        
        // 从Flash读取到缓冲区
        W25QXX_ReadData(flash_addr + bytes_read, buffer, bytes_to_read);
        
        // 传输到显示屏
        ST7735_WriteData(buffer, bytes_to_read);
        
        bytes_read += bytes_to_read;
    }
    
    ST7735_Unselect();
}

// 增加一个参数控制每次读取的行数
void ST7735_DrawImage_FromFlash(uint16_t x, uint16_t y,
                                uint16_t w, uint16_t h,
                                uint32_t flash_addr,
                                uint8_t swap,            // swap = 1 表示调换高低字节
                                uint16_t lines_per_read) // 新增：每次读取的行数
{
    uint16_t line_bytes = w * 2; // 每行字节数 (RGB565 = 2 bytes)
    // 动态计算缓冲区大小，避免溢出
    uint16_t max_buffer_size = lines_per_read * line_bytes;
    
    // 使用静态数组，但大小需要足够大
    // 这里可以根据你的实际需求调整最大缓冲区大小
    // 例如：如果屏幕宽160像素，lines_per_read=5，则需要160 * 2 * 5=1600字节
    static uint8_t line_buf[1600]; // 扩大缓冲区，支持多行读取
    
    // 确保请求的缓冲区大小不超过静态数组大小
    if(max_buffer_size > sizeof(line_buf)) {
        // 如果请求太大，调整lines_per_read
        lines_per_read = sizeof(line_buf) / line_bytes;
        if(lines_per_read == 0) lines_per_read = 1; // 至少一行
        max_buffer_size = lines_per_read * line_bytes;
    }

    /*
    ST7735_Select();
    ST7735_SetAddressWindow(x, y, x + w - 1, y + h - 1);
    ST7735_Unselect();
    */

    // 使用批量读取
    for(uint16_t row = 0; row < h; row += lines_per_read)
    {
        // 计算本次实际要读取的行数（最后可能不足lines_per_read行）
        uint16_t lines_to_read = lines_per_read;
        if(row + lines_to_read > h) {
            lines_to_read = h - row;
        }
        
        // Flash 中起始地址
        uint32_t addr = flash_addr + (uint32_t)row * line_bytes;
        uint16_t bytes_to_read = lines_to_read * line_bytes;
        
        // 一次性读取多行像素数据
        W25QXX_ReadData(addr, line_buf, bytes_to_read);
        
        // 若需要交换字节序
        if(swap)
        {
            // 遍历整个缓冲区，每2字节交换一次
            for(uint16_t i = 0; i < bytes_to_read; i += 2)
            {
                uint8_t tmp = line_buf[i];
                line_buf[i] = line_buf[i + 1];
                line_buf[i + 1] = tmp;
            }
        }
        
        // 一次性写入多行到 LCD
        ST7735_Select();
        ST7735_WriteData(line_buf, bytes_to_read);
        ST7735_Unselect();
    }
}

void ST7735_SetVideoWindow(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1){
    ST7735_Select();
    ST7735_SetAddressWindow(x0, y0, x1, y1);
    ST7735_Unselect();
}

void ST7735_SetBrightness(uint8_t brightness){
  switch(brightness){
    case 0:
    TIM14->CCR1 = 100-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 200-1);
    break;

    case 1:
    TIM14->CCR1 = 200-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 400-1);
    break;

    case 2:
    TIM14->CCR1 = 300-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 600-1);
    break;

    case 3:
    TIM14->CCR1 = 400-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 800-1);
    break;

    case 4:
    TIM14->CCR1 = 500-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
    break;

    case 5:
    TIM14->CCR1 = 600-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
    break;

    case 6:
    TIM14->CCR1 = 700-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
    break;
    
    case 7:
    TIM14->CCR1 = 800-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
    break;
    
    case 8:
    TIM14->CCR1 = 900-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
    break;
    
    case 9:
    TIM14->CCR1 = 1000-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
    break;

    default:
    TIM14->CCR1 = 1000-1;
    //__HAL_TIM_SET_COMPARE(&htim14, TIM_CHANNEL_1, 1000-1);
    break;
  }
}
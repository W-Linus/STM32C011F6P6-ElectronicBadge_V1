#ifndef __YMODEM_H
#define __YMODEM_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define YMODEM_UART huart1
extern UART_HandleTypeDef YMODEM_UART;

// YModem协议常量
#define SOH             0x01    // 128字节数据包起始
#define STX             0x02    // 1024字节数据包起始
#define EOT             0x04    // 传输结束
#define ACK             0x06    // 确认
#define NAK             0x15    // 否定确认
#define CAN             0x18    // 取消传输
#define CRC16           0x43    // 'C' - 请求CRC16模式

// 缓冲区大小 - 优化以适应6KB SRAM
#define YMODEM_BUFFER_SIZE      133     // SOH + 块号 + 补码 + 128数据 + CRC16
#define YMODEM_HEADER_SIZE      3       // SOH/STX + 块号 + 补码
#define YMODEM_DATA_SIZE        128     // 数据大小（只支持128字节模式）
#define YMODEM_CRC_SIZE         2       // CRC16大小

// 状态枚举
typedef enum {
    YM_STATE_IDLE = 0,
    YM_STATE_WAIT_HEADER,
    YM_STATE_RECEIVING_HEADER,
    YM_STATE_RECEIVING_DATA,
    YM_STATE_WAIT_DATA,
    YM_STATE_WAIT_EOT,
    YM_STATE_COMPLETE,
    YM_STATE_ERROR,
    YM_STATE_CANCELED
} YModem_State_t;

// 错误代码
typedef enum {
    YM_ERROR_NONE = 0,
    YM_ERROR_TIMEOUT,
    YM_ERROR_CRC,
    YM_ERROR_SEQUENCE,
    YM_ERROR_MEMORY,
    YM_ERROR_FLASH,
    YM_ERROR_CANCELED
} YModem_Error_t;

// YModem句柄结构体 - 最小化内存占用
typedef struct {
    // 状态和配置
    YModem_State_t state;
    YModem_Error_t error;
    uint8_t retry_count;
    uint8_t max_retries;
    uint16_t timeout_counter;
    
    // 传输信息
    uint32_t file_size;
    uint32_t bytes_received;
    uint32_t bytes_written;
    uint32_t flash_address;
    uint8_t expected_block;
    
    // 统计信息
    uint32_t crc_errors;
    uint32_t sequence_errors;
    uint32_t timeout_count;
    
    // 文件名（可选，节省内存时可不用）
    char filename[32];
    
    // 标志位
    uint8_t is_first_packet : 1;
    uint8_t use_crc : 1;
    uint8_t header_received : 1;
    uint8_t file_size_valid : 1;
    uint8_t reserved : 4;
    
    // 回调函数指针
    void (*write_flash)(uint32_t addr, uint8_t *data, uint32_t size);
    void (*on_progress)(uint32_t received, uint32_t total);
    void (*on_complete)(YModem_Error_t error);
} YModem_Handle_t;


// 公共函数
void YModem_Init(YModem_Handle_t *hmodem);
void YModem_Start(YModem_Handle_t *hmodem, uint32_t flash_addr);
void YModem_ProcessByte(YModem_Handle_t *hmodem, uint8_t byte);
void YModem_ProcessTimeout(YModem_Handle_t *hmodem);
void YModem_Cancel(YModem_Handle_t *hmodem);
bool YModem_IsBusy(YModem_Handle_t *hmodem);

#endif // __YMODEM_H
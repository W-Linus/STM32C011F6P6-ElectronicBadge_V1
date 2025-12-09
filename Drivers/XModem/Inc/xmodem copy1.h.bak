#ifndef __XMODEM_H_
#define __XMODEM_H_

#include "main.h"
#include "string.h"

#define XMODEM_UART huart1

// 状态枚举，新增 WAITING_FIRST_PACKET 状态
typedef enum {
    XM_STATE_IDLE = 0,
    XM_STATE_WAITING_FIRST_PACKET,  // 等待第一个包（可发送 'C' 请求 CRC）
    XM_STATE_WAIT_SOH,
    XM_STATE_RECEIVING,
    XM_STATE_WAIT_EOT,
    XM_STATE_COMPLETE,
    XM_STATE_ERROR,
    XM_STATE_CANCELED
} XModem_State_t;

// 错误代码
typedef enum {
    XM_ERROR_NONE = 0,
    XM_ERROR_TIMEOUT,
    XM_ERROR_CRC,
    XM_ERROR_SEQUENCE,
    XM_ERROR_FLASH,
    XM_ERROR_CANCELED
} XModem_Error_t;

typedef struct {
    // 状态和配置
    XModem_State_t state;
    XModem_Error_t error;
    uint8_t retry_count;       // 用于启动时的重试计数（等待第一个包）
    uint8_t max_retries;
    uint16_t timeout_counter;

    // 传输信息
    uint32_t bytes_received;
    uint32_t bytes_written;
    uint32_t flash_address;
    uint8_t expected_block;
    uint8_t last_block;

    // 统计信息
    uint32_t total_packets;
    uint32_t duplicate_packets;
    uint8_t last_block_num;
    uint8_t last_complement;
    uint32_t crc_errors;
    uint32_t sequence_errors;
    uint32_t timeout_count;
} XModem_Handle_t;

#define XMODEM_SOH  0x01    //开始
#define XMODEM_EOT  0x04    //结束
#define XMODEM_ACK  0x06    //应答
#define XMODEM_NAK  0x15    //拒绝或无应答
#define XMODEM_CAN  0x18    //取消传输
#define XMODEM_CRC  0x43    //'C',启用CRC校验

#define TIMEOUT_MS      10000   //最大超时时间
#define MAX_RETRIES     100     //最大重试次数


// 外部变量声明
extern volatile uint8_t xmodemDownloadMode;

// 函数声明
void xmodemInit(XModem_Handle_t *hmodem, uint8_t *data, uint16_t vidWidth, uint16_t vidHeight, uint16_t FPS, uint16_t frames);
void xmodemWaitTimeOut(XModem_Handle_t *hmodem);
void xmodemProcessData(XModem_Handle_t *hmodem, uint8_t *data);
void xmodemCancel(XModem_Handle_t *hmodem);
XModem_State_t xmodemGetState(XModem_Handle_t *hmodem);
void xmodemGetStats(XModem_Handle_t *hmodem);

#endif

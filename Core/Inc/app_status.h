#ifndef __APP_STATUS_H
#define __APP_STATUS_H

#include <stdint.h>

#include "main.h"

#define KEY_SCAN_MS       10U    /* 每 10ms 采样一次 */
#define KEY_STABLE_SCANS  3U     /* 连续 3 次相同才确认（约 30ms 消抖） */
#define KEY_LONG_MS       1000U  /* 按住满 1000ms 算长按 */

#define APP_TEXT_DEBUG    0U     /* 0：串口只发协议帧；1：保留旧的文本调试输出 */

#define KEY_STATE_UP      0U     /* 稳定松开 */
#define KEY_STATE_DOWN    1U     /* 稳定按下 */
typedef enum
{
    SELF_TEST_NOT_RUN = 0U,
    SELF_TEST_PASS    = 1U,
    SELF_TEST_FAIL    = 2U
} SelfTestState_t;
typedef struct
{
    uint32_t uptime_ms;
    uint32_t heartbeat_count;
    uint32_t key_short_count;
    uint32_t key_long_count;
    uint8_t  led_on;
    uint8_t  key_down;

    uint32_t flash_jedec_id;      /* Flash 原始 24 位 ID */
    SelfTestState_t flash_state;  /* Flash 自检：没测/通过/失败 */
    uint8_t  mpu_who_am_i;        /* MPU 原始 WHO_AM_I 字节 */
    SelfTestState_t mpu_state;    /* MPU 自检：没测/通过/失败 */
} AppStatus_t;



typedef enum
{
    OK = 0x00,
    UNKNOWN_CMD = 0x01,
    BAD_ARG = 0x02,
    BAD_CRC = 0x03,
    BAD_LEN = 0x04,
    BAD_VERSION = 0x05,
    BAD_TYPE = 0x06,
} StatusCode_t;


extern AppStatus_t g_status;
extern uint32_t status_print_ms;
extern uint32_t g_led_last_ms;
extern uint8_t  g_led_state;       /* 0 = 灭，1 = 亮 */

extern uint8_t  key_state;  /* 当前稳定状态 */
extern uint8_t  key_low_scans;        /* 松开时连续读到低电平的次数 */
extern uint8_t  key_high_scans;       /* 按下时连续读到高电平的次数 */
extern uint8_t  key_long_sent;        /* 本次按住是否已经报过长按 */
extern uint32_t key_scan_ms;          /* 上一次采样时刻 */
extern uint32_t key_down_ms;          /* 本次按下被确认的时刻 */

AppStatus_t Status_Capture(void);
void Key_Poll(void);
void Status_Print(void);



#endif

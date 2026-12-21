#ifndef __UART_APP_H
#define __UART_APP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "app_status.h"

#define PING 0x01U
#define STATUS 0x02U
void UartApp_Init(void);
void UartApp_Poll(void);
uint8_t UartApp_Send(const uint8_t *data, uint16_t len);
uint32_t UartApp_GetTxDropCount(void);
uint32_t UartApp_GetFrameOkCount(void);
uint32_t UartApp_GetFrameErrCount(void);
uint32_t UartApp_GetRxOverflowCount(void);

typedef struct
{
    uint8_t VER;
    uint8_t TYPE;
    uint8_t SEQ;
    uint8_t CMD;
    uint8_t CODE;
    uint8_t* ARGS;
    uint8_t BODY[36];
} UartApp_Frame_t;

extern UartApp_Frame_t Req_Data;
extern UartApp_Frame_t Rsp_Data;

#ifdef __cplusplus
}
#endif

#endif /* __UART_APP_H */

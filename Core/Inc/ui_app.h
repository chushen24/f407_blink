#ifndef UI_APP_H
#define UI_APP_H

#include <stdint.h>

typedef enum
{
  UI_LED_IDLE = 0,
  UI_LED_RECORDING = 1,
  UI_LED_ERROR = 2
} UiLedMode_t;

void UiApp_Init(uint32_t now_ms);
void UiApp_Poll(uint32_t now_ms);
void UiApp_LedSetMode(UiLedMode_t mode, uint32_t now_ms);
UiLedMode_t UiApp_LedGetMode(void);

#endif

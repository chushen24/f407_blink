#include "ui_app.h"
#include "app_status.h"
#include "main.h"

static UiLedMode_t g_led_mode = UI_LED_IDLE;

/* 所有 LED 输出都走这里：只有从灭变亮才累计一次心跳。 */
static void UiApp_LedOutput(uint8_t on)
{
    uint8_t next = (on != 0U) ? 1U : 0U;

    HAL_GPIO_WritePin(LED_GPIO_Port, LED_Pin, (next != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    if ((next != 0U) && (g_led_state == 0U))
    {
        g_status.heartbeat_count++;
    }
    g_led_state = next;
}

void UiApp_Init(uint32_t now_ms)
{
    g_led_mode = UI_LED_IDLE;
    UiApp_LedOutput(0U);
    g_led_last_ms = now_ms;
}

void UiApp_Poll(uint32_t now_ms)
{
    switch (g_led_mode)
    {
        case UI_LED_IDLE:
            /* 亮 100ms、灭 900ms。 */
            if (g_led_state == 1U)
            {
                if ((uint32_t)(now_ms - g_led_last_ms) >= 100U)
                {
                    g_led_last_ms = now_ms;
                    UiApp_LedOutput(0U);
                }
            }
            else
            {
                if ((uint32_t)(now_ms - g_led_last_ms) >= 900U)
                {
                    g_led_last_ms = now_ms;
                    UiApp_LedOutput(1U);
                }
            }
            break;

        case UI_LED_RECORDING:
            /* 亮 100ms、灭 100ms。 */
            if (g_led_state == 1U)
            {
                if ((uint32_t)(now_ms - g_led_last_ms) >= 100U)
                {
                    g_led_last_ms = now_ms;
                    UiApp_LedOutput(0U);
                }
            }
            else
            {
                if ((uint32_t)(now_ms - g_led_last_ms) >= 100U)
                {
                    g_led_last_ms = now_ms;
                    UiApp_LedOutput(1U);
                }
            }
            break;

        case UI_LED_ERROR:
            /* 故障常亮；重复写亮不会重复计数。 */
            UiApp_LedOutput(1U);
            break;

        default:
            break;
    }
}

void UiApp_LedSetMode(UiLedMode_t mode, uint32_t now_ms)
{
    if ((mode != UI_LED_IDLE) && (mode != UI_LED_RECORDING) && (mode != UI_LED_ERROR))
    {
        return;
    }
    if (mode == g_led_mode)
    {
        return;
    }

    /* 切模式先统一熄灭并从 now_ms 重新计时。 */
    UiApp_LedOutput(0U);
    g_led_mode = mode;
    g_led_last_ms = now_ms;

    if (mode == UI_LED_ERROR)
    {
        UiApp_LedOutput(1U);
    }
}

UiLedMode_t UiApp_LedGetMode(void)
{
    return g_led_mode;
}

#include "ui_app.h"
#include "OLED.h"
#include "app_status.h"
#include "main.h"

static UiLedMode_t g_led_mode = UI_LED_IDLE;
static char s_page[UI_ROWS][UI_COLS + 1];
static char s_shown[UI_ROWS][UI_COLS];
static uint8_t s_refresh_busy;
static uint8_t s_refresh_pending;
static uint8_t s_row;
static uint8_t s_col;
static uint32_t s_last_refresh_ms;

static char* Model_Name(UiLedMode_t mode)
{
    switch (mode)
    {
        case UI_LED_IDLE:
            return "IDLE";
        case UI_LED_RECORDING:
            return "RECORDING";
        case UI_LED_ERROR:
            return "ERROR";
        default:
            return "IDLE";
        }
}

void UiApp_PadLine(uint8_t row, char* text)
{
    uint8_t text_len = strlen(text);
    uint8_t i;
    for(i = 0; i < text_len; i++)
    {
        s_page[row][i] = text[i];
    }
    for (i = text_len; i < UI_COLS; i++)
    {
        s_page[row][i] = ' ';
    }
    s_page[row][i] = '\0';
}

uint32_t UiApp_Clamp5(uint32_t value)
{
    if (value > 99999U)
        return 99999U;
    return value;
}

void UiApp_BuildPage()
{
    char line[UI_COLS + 1U];
    AppStatus_t s = Status_Capture();
    (void)snprintf(line, sizeof(line), "MODE:%s", Model_Name(g_led_mode));
    UiApp_PadLine(0U, line);

    (void)snprintf(line, sizeof(line), "UP:%07lus",
               (unsigned long)(s.uptime_ms / 1000U));
    UiApp_PadLine(1U, line);

    (void)snprintf(line, sizeof(line), "S:%05lu L:%05lu",
               (unsigned long)UiApp_Clamp5(s.key_short_count),
               (unsigned long)UiApp_Clamp5(s.key_long_count));
    UiApp_PadLine(2U, line);

    (void)snprintf(line, sizeof(line), "HB:%05lu L:%u K:%u",
               (unsigned long)UiApp_Clamp5(s.heartbeat_count),
               (unsigned int)((s.led_on != 0U) ? 1U : 0U),
               (unsigned int)((s.key_down != 0U) ? 1U : 0U));
    UiApp_PadLine(3U, line);    
}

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
    OLED_Init();
    memset(s_shown, 0, sizeof(s_shown));
    s_refresh_busy = 0U;
    s_refresh_pending = 1U;
    s_row = 0U;
    s_col = 0U;
    s_last_refresh_ms = now_ms - UI_REFRESH_MS;
    UiApp_BuildPage();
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

    if ((s_refresh_busy == 0U) &&
        ((s_refresh_pending != 0U) ||
         ((uint32_t)(now_ms - s_last_refresh_ms) >= UI_REFRESH_MS)))
    {
        UiApp_BuildPage();
        s_refresh_busy = 1U;
        s_refresh_pending = 0U;
        s_row = 0U;
        s_col = 0U;
    }

    if (s_refresh_busy == 1)
    {
        char ch = s_page[s_row][s_col];

        if (ch != s_shown[s_row][s_col])
        {
            OLED_ShowChar((uint8_t)(s_row + 1U), (uint8_t)(s_col + 1U), ch);
            s_shown[s_row][s_col] = ch;
        }

        s_col++;
        if (s_col >= UI_COLS)
        {
            s_col = 0U;
            s_row++;
            if (s_row >= UI_ROWS)
            {
                s_row = 0U;
                s_refresh_busy = 0U;
                s_last_refresh_ms = now_ms;
            }
        }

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
    s_refresh_pending = 1U;
}

UiLedMode_t UiApp_LedGetMode(void)
{
    return g_led_mode;
}

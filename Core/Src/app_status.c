#include "app_status.h"
#include "uart_app.h"
#include <stdio.h>

AppStatus_t g_status = {0U};
uint32_t status_print_ms = 0U;
uint32_t g_led_last_ms = 0U;
uint8_t  g_led_state = 0U;       /* 0 = 灭，1 = 亮 */

uint8_t  key_state = KEY_STATE_UP;  /* 当前稳定状态 */
uint8_t  key_low_scans = 0U;        /* 松开时连续读到低电平的次数 */
uint8_t  key_high_scans = 0U;       /* 按下时连续读到高电平的次数 */
uint8_t  key_long_sent = 0U;        /* 本次按住是否已经报过长按 */
uint32_t key_scan_ms = 0U;          /* 上一次采样时刻 */
uint32_t key_down_ms = 0U;          /* 本次按下被确认的时刻 */

void Key_Print(const char* text, uint16_t len)
{
#if APP_TEXT_DEBUG
  (void)UartApp_Send((const uint8_t *)text, len);
#else
  (void)text;
  (void)len;
#endif
}
 void Key_Poll(void)
{
  uint32_t now_ms = HAL_GetTick();
  uint8_t is_down;

  if ((uint32_t)(now_ms - key_scan_ms) < KEY_SCAN_MS)
  {
    return;                         /* 不到 10ms，这一圈不采样 */
  }
  key_scan_ms = now_ms;             /* 记下这次采样时刻 */

  /* PA0 低电平有效：读到 RESET 表示按着 */
  is_down = (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) ? 1U : 0U;

  if (key_state == KEY_STATE_UP)
  {
    /* ---------- 松开状态：等一个稳定的“按下” ---------- */
    if (is_down == 1U)
    {
      key_low_scans++;
      if (key_low_scans >= KEY_STABLE_SCANS)
      {
        key_state = KEY_STATE_DOWN;   /* 确认按下了 */
        key_down_ms = now_ms;         /* 从这一刻开始计按住时长 */
        key_long_sent = 0U;           /* 本次还没报过长按 */
        key_low_scans = 0U;
        key_high_scans = 0U;
      }
    }
    else
    {
      key_low_scans = 0U;             /* 没连上，前面的低电平不算连续 */
    }
  }
  else
  {
    /* ---------- 按下状态：计时长按，同时看什么时候松开 ---------- */
    if (is_down == 1U)
    {
      key_high_scans = 0U;            /* 还按着，之前的高电平可能是抖动 */
      if ((key_long_sent == 0U) &&
          ((uint32_t)(now_ms - key_down_ms) >= KEY_LONG_MS))
      {
        key_long_sent = 1U;           /* 只报一次，按住多久都不重复 */
        g_status.key_long_count++;
        Key_Print("LONG\r\n", 6U);
      }
    }
    else
    {
      key_high_scans++;               /* 读到高：可能松动，也可能真松开 */
      if (key_high_scans >= KEY_STABLE_SCANS)
      {
        /* 稳定松开了：之前没到过长按 → 短按；到过长按就不再报短按 */
        if (key_long_sent == 0U)
        {
          g_status.key_short_count++;
          Key_Print("SHORT\r\n", 7U);
        }
        key_state = KEY_STATE_UP;
        key_low_scans = 0U;
        key_high_scans = 0U;
        key_long_sent = 0U;
      }
    }
  }
}

AppStatus_t Status_Capture(void)
{
  AppStatus_t s = g_status;
  s.uptime_ms = HAL_GetTick();
  s.led_on = (HAL_GPIO_ReadPin(LED_GPIO_Port, LED_Pin) == GPIO_PIN_SET) ? 1U : 0U;
  s.key_down = (key_state == KEY_STATE_DOWN) ? 1U : 0U;
  return s;
}

/* 临时的文本打印，只为让你现在看得见；后面会换成真正的 STATUS 帧 */
void Status_Print(void)
{
  AppStatus_t s = Status_Capture();   /* 只打印这份副本，不再碰原始计数 */
  char line[128];
  int n;

  n = snprintf(line, sizeof(line),
               "STATUS up=%lums hb=%lu short=%lu long=%lu led=%u key=%u\r\n",
               (unsigned long)s.uptime_ms,
               (unsigned long)s.heartbeat_count,
               (unsigned long)s.key_short_count,
               (unsigned long)s.key_long_count,
               (unsigned int)s.led_on,
               (unsigned int)s.key_down);

  if ((n > 0) && (n < (int)sizeof(line)))   /* 没出错、也没被截断才发 */
  {
    Key_Print(line, (uint16_t)n);
  }
}




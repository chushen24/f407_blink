#include "uart_app.h"
#include "usart.h"

#define RB_SIZE 128U
#define RB_MASK (RB_SIZE - 1U)

typedef struct
{
  uint8_t buf[RB_SIZE];
  volatile uint16_t head;
  volatile uint16_t tail;
} ring_t;

static ring_t g_rb;
static volatile uint32_t g_rx_overflow = 0U;
static volatile uint32_t g_frame_ok = 0U;
static volatile uint32_t g_frame_err = 0U;
static uint8_t g_dma_buf[128];

static uint8_t rb_push(ring_t *r, uint8_t b)
{
  uint16_t next = (uint16_t)((r->head + 1U) & RB_MASK);
  if (next == r->tail)
  {
    return 0U;                       /* 满：丢弃本次字节 */
  }
  r->buf[r->head] = b;
  r->head = next;
  return 1U;
}

static uint8_t rb_pop(ring_t *r, uint8_t *b)
{
  if (r->head == r->tail)
  {
    return 0U;
  }
  *b = r->buf[r->tail];
  r->tail = (uint16_t)((r->tail + 1U) & RB_MASK);
  return 1U;
}

static uint16_t crc16_modbus(const uint8_t *p, uint16_t n)
{
  uint16_t crc = 0xFFFFU;
  while (n-- > 0U)
  {
    crc ^= *p++;
    for (uint8_t i = 0U; i < 8U; i++)
    {
      if ((crc & 1U) != 0U)
      {
        crc = (uint16_t)((crc >> 1) ^ 0xA001U);
      }
      else
      {
        crc >>= 1;
      }
    }
  }
  return crc;
}

static void proto_on_frame(const uint8_t *data, uint8_t len)
{
  const uint8_t ok[] = "OK\r\n";
  (void)data;
  (void)len;
  g_frame_ok++;
  HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin);
  (void)HAL_UART_Transmit(&huart2, (uint8_t *)ok, 4U, 100U);  /* 解析在主循环，可阻塞发送 */
}

static void proto_on_error(void)
{
  const uint8_t err[] = "ERR\r\n";
  g_frame_err++;
  (void)HAL_UART_Transmit(&huart2, (uint8_t *)err, 5U, 100U);
}

static void proto_feed(uint8_t b)
{
  static uint8_t state = 0U;   /* 0:AA 1:55 2:LEN 3:DATA 4:CRC_L 5:CRC_H */
  static uint8_t idx = 0U;
  static uint8_t len = 0U;
  static uint8_t buf[1U + 32U + 2U];  /* LEN + DATA[32] + CRC(2) */

  switch (state)
  {
    case 0U:
      if (b == 0xAAU) { state = 1U; }
      break;
    case 1U:
      if (b == 0x55U) { state = 2U; }
      else if (b == 0xAAU) { state = 1U; }
      else { state = 0U; }
      break;
    case 2U:
      if ((b < 1U) || (b > 32U))
      {
        state = (b == 0xAAU) ? 1U : 0U;
        break;
      }
      len = b;
      buf[0] = b;
      idx = 1U;
      state = 3U;
      break;
    case 3U:
      buf[idx++] = b;
      if (idx == (uint8_t)(len + 1U)) { state = 4U; }
      break;
    case 4U:
      buf[idx++] = b;
      state = 5U;
      break;
    case 5U:
    {
      buf[idx++] = b;
      uint16_t crc_rx = (uint16_t)((uint16_t)buf[idx - 2U] |
                                    ((uint16_t)buf[idx - 1U] << 8));
      uint16_t crc_calc = crc16_modbus(buf, (uint16_t)(len + 1U));
      if (crc_rx == crc_calc) { proto_on_frame(&buf[1], len); }
      else { proto_on_error(); }
      state = 0U;
      break;
    }
    default:
      state = 0U;
      break;
  }
}

static void uart_app_start_rx(void)
{
  if (HAL_UARTEx_ReceiveToIdle_DMA(&huart2, g_dma_buf, (uint16_t)sizeof(g_dma_buf)) == HAL_OK)
  {
    /* 只用 IDLE/TC 事件，屏蔽半传输通知 */
    __HAL_DMA_DISABLE_IT(huart2.hdmarx, DMA_IT_HT);
  }
}

void UartApp_Init(void)
{
  uart_app_start_rx();
}

void UartApp_Poll(void)
{
  uint8_t b;
  while (rb_pop(&g_rb, &b) != 0U)
  {
    proto_feed(b);
  }
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size)
{
  /* 仅处理 USART2，其他串口直接返回 */
  if (huart->Instance != USART2)
  {
    return;
  }

  /* 只处理 IDLE/TC；HT(半传输)事件已在每次启动接收后屏蔽，此处再兜底过滤 */
  if (HAL_UARTEx_GetRxEventType(huart) == HAL_UART_RXEVENT_HT)
  {
    return;
  }

  /* 越界保护：接收长度不允许超过 DMA 缓冲区大小 */
  if (Size > sizeof(g_dma_buf))
  {
    Size = (uint16_t)sizeof(g_dma_buf);
  }

  /* 将收到的数据逐字节压入环形缓冲区 */
  for (uint16_t i = 0U; i < Size; i++)
  {
    /* 环形缓冲区已满导致压入失败，累加溢出计数 */
    if (rb_push(&g_rb, g_dma_buf[i]) == 0U)
    {
      g_rx_overflow++;
    }
  }

  /* Normal 模式：本次接收结束，必须重新挂下一包 */
  uart_app_start_rx();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART2)
  {
    __HAL_UART_CLEAR_OREFLAG(huart);  /* 清溢出标志 */
    uart_app_start_rx();              /* 重新挂 DMA 空闲接收 */
  }
}

#include "uart_app.h"
#include "usart.h"
#include <string.h>

#define RB_SIZE 128U
#define RB_MASK (RB_SIZE - 1U)

/* 第5步：一帧 DATA 最多 64 字节，STATUS 的 BODY 固定 36 字节 */
#define PROTO_MAX_DATA 64U
#define PROTO_STATUS_BODY_LEN 36U
#define PROTO_FRAME_MAX (5U + PROTO_MAX_DATA)

/* 第4步：发送队列（256 字节，其中最多可用 255 字节） */
#define TX_RB_SIZE 256U
#define TX_RB_MASK (TX_RB_SIZE - 1U)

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

/* TX 发送队列：主循环是生产者，发送中断是消费者 */
static uint8_t g_tx_buf[TX_RB_SIZE];
static volatile uint16_t g_tx_head = 0U;   /* 主循环写：下一个入队位置 */
static volatile uint16_t g_tx_tail = 0U;   /* 发送端读：下一个出队位置 */
static uint8_t g_tx_byte = 0U;             /* HAL 正在发送的那 1 个字节 */
static volatile uint8_t g_tx_busy = 0U;    /* 0 = 发送器空闲，1 = 正在发 */
static volatile uint32_t g_tx_drop = 0U;   /* 空间不足导致整条拒收的次数 */

UartApp_Frame_t Req_Data;
UartApp_Frame_t Rsp_Data;

void put_u32_le(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8U) & 0xFFU);
  p[2] = (uint8_t)((v >> 16U) & 0xFFU);
  p[3] = (uint8_t)((v >> 24U) & 0xFFU);
}

void put_u16_le(uint8_t *p, uint16_t v)
{
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8U) & 0xFFU);
}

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

/* 把 Rsp_Data 变成真正的二进制应答帧：AA 55 LEN DATA... CRC_L CRC_H。
   LEN 从 VER 开始算；CRC 覆盖 LEN + DATA。只有 STATUS 成功才有 36 字节 BODY。 */
static void Response(const UartApp_Frame_t *Rsp)
{
  uint8_t frame[PROTO_FRAME_MAX];
  uint8_t data_len = 5U;
  uint16_t crc;
  uint8_t i;

  frame[0] = 0xAAU;
  frame[1] = 0x55U;
  frame[3] = Rsp->VER;
  frame[4] = Rsp->TYPE;
  frame[5] = Rsp->SEQ;
  frame[6] = Rsp->CMD;
  frame[7] = Rsp->CODE;

  if ((Rsp->CMD == STATUS) && (Rsp->CODE == OK))
  {
    data_len = (uint8_t)(5U + PROTO_STATUS_BODY_LEN);
    for (i = 0U; i < PROTO_STATUS_BODY_LEN; i++)
    {
      frame[8U + i] = Rsp->BODY[i];
    }
  }
  frame[2] = data_len;
  crc = crc16_modbus(&frame[2], (uint16_t)data_len + 1U);
  frame[3U + data_len] = (uint8_t)(crc & 0xFFU);
  frame[4U + data_len] = (uint8_t)(crc >> 8U);
  (void)UartApp_Send(frame, (uint16_t)data_len + 5U);
}

/* 统一填应答头并发送；PING、错误应答不带 BODY，STATUS 成功由下面先填 BODY。 */
static void proto_reply(uint8_t seq, uint8_t cmd, uint8_t code)
{
  Rsp_Data.VER = 0x01U;
  Rsp_Data.TYPE = 0x81U;
  Rsp_Data.SEQ = seq;
  Rsp_Data.CMD = cmd;
  Rsp_Data.CODE = code;
  Response(&Rsp_Data);
}

/* buf 指向帧里的 DATA：VER TYPE SEQ CMD [ARGS...]，len 是这一帧的 DATA 长度。 */
static void proto_status(const uint8_t *buf, uint8_t len)
{
  uint8_t ver;
  uint8_t type;
  uint8_t seq = 0U;
  uint8_t cmd = 0U;

  /* CRC 对、但连 VER/TYPE/SEQ/CMD 都放不下：协议层 BAD_LEN，能取到 SEQ 就回显。 */
  if (len < 4U)
  {
    if (len >= 3U)
    {
      seq = buf[2];
    }
    proto_reply(seq, 0U, BAD_LEN);
    return;
  }

  ver = buf[0];
  type = buf[1];
  seq = buf[2];
  cmd = buf[3];
  if (ver != 0x01U) { proto_reply(seq, cmd, BAD_VERSION); return; }
  if (type != 0x01U) { proto_reply(seq, cmd, BAD_TYPE); return; }

  switch (cmd)
  {
    case PING:
      if (len != 4U) { proto_reply(seq, cmd, BAD_ARG); return; }
      proto_reply(seq, cmd, OK);
      return;

    case STATUS:
      if (len != 4U) { proto_reply(seq, cmd, BAD_ARG); return; }
      {
        AppStatus_t s = Status_Capture();
        memset(Rsp_Data.BODY, 0, sizeof(Rsp_Data.BODY));
        put_u32_le(Rsp_Data.BODY + 0U, s.uptime_ms);
        put_u32_le(Rsp_Data.BODY + 4U, s.heartbeat_count);
        put_u32_le(Rsp_Data.BODY + 8U, s.key_short_count);
        put_u32_le(Rsp_Data.BODY + 12U, s.key_long_count);
        Rsp_Data.BODY[16] = s.led_on;
        Rsp_Data.BODY[17] = s.key_down;
        put_u32_le(Rsp_Data.BODY + 20U, g_frame_ok);
        put_u32_le(Rsp_Data.BODY + 24U, g_frame_err);
        put_u32_le(Rsp_Data.BODY + 28U, g_tx_drop);
        put_u32_le(Rsp_Data.BODY + 32U, g_rx_overflow);
        proto_reply(seq, cmd, OK);
      }
      return;

    default:
      proto_reply(seq, cmd, UNKNOWN_CMD);
      return;
  }
}

static void proto_on_frame(const uint8_t *data, uint8_t len)
{
  g_frame_ok++;   /* CRC 通过就计数，后面命令不认识或参数错也不算帧错误 */
  proto_status(data, len);
}

static void proto_feed(uint8_t b)
{
  static uint8_t state = 0U;   /* 0:AA 1:55 2:LEN 3:DATA 4:CRC_L 5:CRC_H */
  static uint8_t idx = 0U;
  static uint8_t len = 0U;
  static uint8_t buf[1U + PROTO_MAX_DATA + 2U];  /* LEN + DATA[64] + CRC(2) */
  uint8_t pending[PROTO_FRAME_MAX];  /* 坏帧里还可能是新帧头的数据，留着重扫 */
  uint8_t pending_len = 0U;
  uint8_t pending_pos = 0U;
  uint8_t current = b;

  for (;;)
  {
    switch (state)
    {
      case 0U:
        if (current == 0xAAU) { state = 1U; }
        break;
      case 1U:
        if (current == 0x55U) { state = 2U; }
        else if (current == 0xAAU) { state = 1U; }
        else { state = 0U; }
        break;
      case 2U:
        if ((current < 1U) || (current > PROTO_MAX_DATA))
        {
          g_frame_err++;
          proto_reply(0U, 0U, BAD_LEN);
          state = (current == 0xAAU) ? 1U : 0U;
          break;
        }
        len = current;
        buf[0] = current;
        idx = 1U;
        state = 3U;
        break;
      case 3U:
        buf[idx++] = current;
        if (idx == (uint8_t)(len + 1U)) { state = 4U; }
        break;
      case 4U:
        buf[idx++] = current;
        state = 5U;
        break;
      case 5U:
      {
        buf[idx++] = current;
        uint16_t crc_rx = (uint16_t)((uint16_t)buf[idx - 2U] |
                                      ((uint16_t)buf[idx - 1U] << 8));
        uint16_t crc_calc = crc16_modbus(buf, (uint16_t)(len + 1U));
        state = 0U;
        if (crc_rx == crc_calc)
        {
          proto_on_frame(&buf[1], len);   /* 一整帧收齐、CRC 通过，才交给协议层 */
        }
        else
        {
          uint8_t seq = (len >= 3U) ? buf[3] : 0U;
          uint8_t cmd = (len >= 4U) ? buf[4] : 0U;
          uint8_t rest = (uint8_t)(pending_len - pending_pos);
          g_frame_err++;
          proto_reply(seq, cmd, BAD_CRC);

          /* 这条候选帧的 CRC 错了，但已吞进来的 DATA/CRC 里可能藏着下一帧的 AA 55。
             丢掉候选帧最前面的 AA，把剩余 buf[0..idx-1] 放到待重扫区最前面，
             后面再接上之前还没扫的 pending，随后由同一个状态机继续处理。 */
          memmove(&pending[idx], &pending[pending_pos], rest);
          memcpy(pending, buf, idx);
          pending_len = (uint8_t)(idx + rest);
          pending_pos = 0U;
        }
        break;
      }
      default:
        state = 0U;
        break;
    }

    if (pending_pos >= pending_len)
    {
      break;   /* 这一轮输入和待重扫字节都处理完了 */
    }
    current = pending[pending_pos++];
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

/* 把一整条消息复制进发送队列，立即返回。
   返回 1 = 全部入队；返回 0 = 剩余空间不够，这一条一个字也没进队列。 */
uint8_t UartApp_Send(const uint8_t *data, uint16_t len)
{
  uint16_t used;
  uint16_t free_bytes;
  uint16_t i;

  if (len == 0U)
  {
    return 1U;
  }
  if (data == 0)
  {
    return 0U;
  }

  used = (uint16_t)(((uint32_t)g_tx_head - (uint32_t)g_tx_tail) & TX_RB_MASK);
  free_bytes = (uint16_t)((TX_RB_SIZE - 1U) - used);

  if (len > free_bytes)
  {
    g_tx_drop++;       /* 放不下就整条拒收，避免发出半截消息 */
    return 0U;
  }

  for (i = 0U; i < len; i++)
  {
    g_tx_buf[g_tx_head] = data[i];
    g_tx_head = (uint16_t)((g_tx_head + 1U) & TX_RB_MASK);
  }
  return 1U;
}

uint32_t UartApp_GetTxDropCount(void)
{
  return g_tx_drop;
}

uint32_t UartApp_GetFrameOkCount(void)
{
  return g_frame_ok;
}

uint32_t UartApp_GetFrameErrCount(void)
{
  return g_frame_err;
}

uint32_t UartApp_GetRxOverflowCount(void)
{
  return g_rx_overflow;
}

/* 发送器空闲且队列非空时，取一个字节交给 HAL 用中断发送 */
static void tx_start_next(void)
{
  if ((g_tx_busy == 0U) && (g_tx_head != g_tx_tail))
  {
    g_tx_byte = g_tx_buf[g_tx_tail];
    g_tx_tail = (uint16_t)((g_tx_tail + 1U) & TX_RB_MASK);
    g_tx_busy = 1U;
    if (HAL_UART_Transmit_IT(&huart2, &g_tx_byte, 1U) != HAL_OK)
    {
      g_tx_busy = 0U;   /* 极少见的启动失败：释放状态，绝不在中断里死等 */
    }
  }
}

void UartApp_Poll(void)
{
  uint8_t b;
  while (rb_pop(&g_rb, &b) != 0U)
  {
    proto_feed(b);
  }
  tx_start_next();   /* 发送器空闲就启动；正在发就立即返回 */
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

/* 每发完一个字节，HAL 在中断里调用这里：接着发下一个字节 */
void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART2)
  {
    g_tx_busy = 0U;
    tx_start_next();
  }
}

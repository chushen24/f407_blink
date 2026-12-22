# f407_blink 串口命令协议（v1，第 8B 步）

本文件是**固件与上位机脚本之间的约定**。它先把已有功能做成可靠命令帧：
`PING` 与 `STATUS`。第 8B 步保持物理帧格式、请求和 PING 应答不变，只把 STATUS 的 BODY 从 36 字节扩展为 44 字节，追加自检原始读数与状态。

- 串口：USART2，`115200 8N1`，无流控。
- 字节序：多字节字段全部 **小端（little-endian）**。
- 第 5 步只用了请求 `REQ` 0x01 与应答 `RSP` 0x81；数据流/事件类型留给后续。

## 1. 物理帧（沿用第 3 步）

```text
+--------+--------+-----+-------------+-------+-------+
|  0xAA  |  0x55  | LEN | DATA[LEN]   | CRC_L | CRC_H |
+--------+--------+-----+-------------+-------+-------+
  魔数     魔数     1B     LEN 字节     CRC 低8位  高8位
```

- `LEN` 是 `DATA` 的字节数，**不包含**魔数、LEN 本身和 CRC。
- 合法范围：`1 <= LEN <= 64`（第 5 步把原来的 32 扩到 64；DMA 128B、RX ring 128B、TX queue 256B 没变）。
- `CRC16/MODBUS`：init `0xFFFF`，反射多项式 `0xA001`（正向 `0x8005`），输入输出不反转，无最终异或。
  覆盖范围是 **`LEN` + `DATA`**，不含 `AA 55`。标准校验值：ASCII `"123456789"` → `0x4B37`。
- 线上先发 `CRC_L = crc & 0xFF`，再发 `CRC_H = crc >> 8`。

> 数据长度最大 64 时整帧最多 69 字节。`LEN` 仍是一个字节。

## 2. DATA 内的命令头

### 请求 REQ（主机 → MCU）

```text
偏移   0        1         2        3       4...
      VER    TYPE=0x01   SEQ     CMD     ARGS（可选）
```

- `VER = 0x01`：协议版本。
- `SEQ`：主机给的请求编号，0..255；MCU 原样回显，用来配对应答。主机可循环使用。
- `CMD`：命令字；第 5 步有 `PING=0x01`、`STATUS=0x02`，都**不收参数**。

### 应答 RSP（MCU → 主机）

```text
偏移   0        1         2          3        4        5...
      VER=0x01 TYPE=0x81 SEQ回显   CMD回显   CODE     BODY（成功且命令有时）
```

- `TYPE=0x81` 表示应答；0x01/0x81 的最高位方向设计让后续 `0x82 DATA`、`0x83 EVENT` 等类型易区分。
- `CODE=0x00` 表示成功；非零见错误表，此时没有业务 `BODY`。
- 一次正常往返：一个合法请求 → 恰好一个 `RSP`，`SEQ`、`CMD` 都与请求一致。应用层错误也是 `RSP`，不是哑掉或回显文本。

## 3. 第 5 步命令

| CMD | 名字 | 请求参数 | 成功应答 BODY | 说明 |
|---|---|---|---|---|
| 0x01 | PING | 无；请求 DATA 必须恰好 4 字节 | 无；DATA 恰好 5 字节 | 验证双向链路、组帧、版本、配对 |
| 0x02 | STATUS | 无；请求 DATA 必须恰好 4 字节 | 44 字节，见下表 | 抓取一份当前状态快照（含自检结果） |

已知命令带了多余/不足的参数（即 DATA 长度不是 4）→ `BAD_ARG`。未知命令 → `UNKNOWN_CMD`。

### STATUS 的 44 字节 BODY

所有偏移相对 BODY 开头（整帧 DATA 的偏移 5）。

| BODY 偏移 | 长度 | 字段 | 类型/含义 |
|---:|---:|---|---|
| 0 | 4 | `uptime_ms` | u32，`HAL_GetTick()` 开机 ms 快照 |
| 4 | 4 | `heartbeat_count` | u32，LED 被点亮过多少次 |
| 8 | 4 | `key_short_count` | u32，有效短按次数 |
| 12 | 4 | `key_long_count` | u32，有效长按次数 |
| 16 | 1 | `led_on` | u8，快照时 LED 是否亮（0/1） |
| 17 | 1 | `key_down` | u8，快照时按键是否稳定按下（0/1） |
| 18 | 2 | `reserved` | u16，当前固定 0，给以后对齐/扩展，主机暂不解释 |
| 20 | 4 | `frame_ok_count` | u32，见下 |
| 24 | 4 | `frame_err_count` | u32，见下 |
| 28 | 4 | `tx_drop_count` | u32，TX 队列空间不够而整条拒收的累计次数 |
| 32 | 4 | `rx_overflow_count` | u32，RX ring 满而丢字节的累计次数 |
| 36 | 4 | `flash_jedec_id` | u32，W25Q 原始 24 位 JEDEC ID；例如 `0x00EF4017` 线上字节为 `17 40 EF 00` |
| 40 | 1 | `flash_state` | u8，W25Q 自检状态：0=`NOT_RUN`，1=`PASS`，2=`FAIL` |
| 41 | 1 | `mpu_who_am_i` | u8，MPU6050 `WHO_AM_I` 的原始读数；读失败时为 0 |
| 42 | 1 | `mpu_state` | u8，MPU6050 自检状态：0=`NOT_RUN`，1=`PASS`，2=`FAIL` |
| 43 | 1 | `selftest_reserved` | u8，自检扩展保留字节，当前固定为 0 |

STATUS 成功时：请求 DATA 长 4；应答 DATA 长 `5 + 44 = 49 = 0x31`；整帧长 `5 + 49 = 54 = 0x36` 字节，其中 `LEN=0x31`，CRC 覆盖 `LEN` 加 DATA 共 50 字节。旧版的 36/41/46 字节布局及 `LEN=0x2A` 不再有效，主机必须拒绝旧长度。

自检状态说明：

- 0=`NOT_RUN`：自检未执行；1=`PASS`：通过；2=`FAIL`：未通过。
- `flash_state` 通过条件：ID 非 `0x000000`、非 `0xFFFFFF`，且厂商字节（`flash_jedec_id >> 16`）为 `0xEF`。
- `mpu_state` 通过条件：读取成功且 `mpu_who_am_i == 0x68`。
- 读失败时仍保留原始读数：Flash 读失败得到 0，MPU 读失败得到 0；不能把原始读数和状态混成一个字段。
- BODY 是应用层从 `Status_Capture()` 快照逐字段显式编码的小端字节，不是 C 结构体的内存转储；新增字节只是接在旧字段之后，旧字段偏移 0..35 不变。

诊断计数含义（第 5 步参考实现）：

- `frame_ok_count`：外层 CRC 正确的 AA55 帧数。**包括**命令成功、未知命令、错误版本/类型/参数，以及 CRC 正确但 DATA 短于 4 的帧。STATUS 自己也是合法帧，所以它报告的值**已包含当前这条 STATUS 请求**。
- `frame_err_count`：外层帧错误：CRC 错，或物理 LEN 为 0 / 大于 64。应用层的 `UNKNOWN_CMD`/`BAD_ARG` 等不算帧错误。
- 诊断计数由 `UartApp_Get...Count()` 取，应用状态由 `Status_Capture()` 取；不要直接发送 C `struct` 的内存（编译器可能加 padding）。

> 第 8B 步的 STATUS 已包含 Flash ID 与两颗器件的自检结果，但仍只是完整任务书 STATUS 的子集：采样率、记录数、剩余容量等尚未实现的功能不应伪造数值。做到那些步骤时再追加字段并更新主机解析；**当前主机要求 BODY 恰好 44 字节**。

## 4. 结果码 CODE

| CODE | 名字 | 何时出现 | SEQ/CMD 回显 |
|---:|---|---|---|
| 0x00 | `OK` | 命令成功 | 原值 |
| 0x01 | `UNKNOWN_CMD` | CRC 正确、版本和类型正确，但 CMD 未实现 | 原值 |
| 0x02 | `BAD_ARG` | 已知 CMD 的参数长度不对（PING/STATUS 有多余字节等） | 原值 |
| 0x03 | `BAD_CRC` | 外层 CRC 不匹配 | LEN≥4 时尽量回显 DATA 中被当成 SEQ/CMD 的两个原始字节；LEN<4 时为 0。若数据本身也被干扰，这两个字节不可靠，主机应按超时处理 |
| 0x04 | `BAD_LEN` | 物理 LEN=0 或 >64（尚未收到 DATA，seq=cmd=0）；或 CRC 正确但 DATA 长 1..3（能拿到 SEQ 就回显，CMD=0） | 视情况，见左 |
| 0x05 | `BAD_VERSION` | 请求 VER != 0x01 | SEQ/CMD 原值 |
| 0x06 | `BAD_TYPE` | 请求 TYPE != 0x01 | SEQ/CMD 原值 |

0x07 及以后留给后续步骤（例如 BAD_STATE、FULL、FLASH_ERR、BUSY 等，届时在文档和两端代码中一起定义）。主机遇到未知 CODE 应报数值而不是崩溃。

注意：

- `BAD_CRC`/`BAD_LEN` 的应答本身仍是合法 RSP（自己的 CRC 正确）。请求坏掉时无法保证可靠配对；主机脚本会忽略 SEQ/CMD 不匹配的帧并等待至超时。
- 协议应答全部经 `UartApp_Send()` 入队，不在解析或中断里阻塞。若 TX 队列满，一条完整应答会被丢并计入 `tx_drop_count`（第4步策略）；此时主机等不到应答会超时，稍后可读 STATUS 诊断。正常 PING 应答 10 字节、STATUS 应答 54 字节，不会触发。

## 5. 字节布局示例（小端 CRC）

```text
PING 请求,  seq=0x42:  AA 55 04 01 01 42 01 74 9C                （整帧 9B）
STATUS 请求,seq=0x7E:  AA 55 04 01 01 7E 02 25 9D                （整帧 9B）
PING OK,    seq=0x42:  AA 55 05 01 81 42 01 00 B4 36             （DATA 5B，整帧 10B）
UNKNOWN_CMD,seq=0x10,cmd=0x7A:  AA 55 05 01 81 10 7A 01 F6 D7    （code=01）
BAD_CRC,    seq=0x56,cmd=0x01:  AA 55 05 01 81 56 01 03 B4 33    （code=03，假设原字段未损）

STATUS OK 黄金样例（BODY 44B，应答 DATA 49B，整帧 54B）：
AA 55 31 01 81 7E 02 00
44 33 22 11 A4 A3 A2 A1 B4 B3 B2 B1 C4 C3 C2 C1
01 00 00 00 0A 00 00 00 01 00 00 00 00 00 00 00 02 00 00 00
17 40 EF 00 01 68 01 00
0D EF
```

拆解 PING 请求：`AA55` 魔数；`04` LEN；`01` VER；`01` TYPE=REQ；`42` SEQ；`01` CMD=PING；`74 9C` CRC（0x9C74 小端）。
拆解 PING 应答：`05` LEN；`01` VER；`81` TYPE=RSP；`42` SEQ 回显；`01` CMD 回显；`00` OK；`B4 36` CRC。

主机 Python 对应 `DATA`：`bytes([0x01, 0x01, seq, cmd])`；应答 `bytes([0x01, 0x81, seq, cmd, code]) + body`。固件常量 `PROTO_VER/TYPE/CMD/ERR` 必须与这份表和脚本一致。

## 6. 解析器行为（参考实现）

`uart_app.c::proto_feed()` 在 RX ring 之后工作，每次从 `UartApp_Poll()` 拿一个字节喂入：

1. 滑动缓冲找 `AA 55`；不是头的字节丢掉。
2. 读 LEN；0 或 >64：`frame_err++`，回 `BAD_LEN(seq=0,cmd=0)`，只丢开头的 AA，再在剩余缓冲里找头。
3. LEN 合法但还没收齐：立即返回等下一字节；无延时忙等。
4. 收齐后算 CRC。正确：`frame_ok++`，把 DATA 交 `proto_on_frame()` 分发；然后移走整帧继续看有没有残余。
5. CRC 错：`frame_err++`，回 `BAD_CRC`（尽量回显），**只丢第一个 AA**，滑动重找。因此嵌在半截/坏候选后面的合法帧仍能被发现并应答。
6. 应用层校验 VER→TYPE→CMD→参数，错误回相应 CODE。所有 RSP 原路从非阻塞 TX 队列发出。

已验证示例：文本日志/随机噪声在合法帧前会被忽略；`AA AA 55` 能对齐第二个 AA；两个请求粘在一次 DMA 事件里会各得一个应答；`AA 55 04 01 02`（半截旧帧）紧跟一个完整 PING 时先得到针对坏候选的 `BAD_CRC`（其回显字段不可靠），随后完整 PING 仍得到自己的 `OK`。

**当前边界**：纯长度定界无法判断“还在传输”与“发送端永远不发了”。若半截候选声明的 LEN 很大且后续字节一直不够凑满它，滑动窗口可能继续等；要彻底解决需加入字节间空闲超时重同步，放到后续健壮性/模糊测试步骤。主机正常 9 字节请求不会触发。

## 7. 与第 3/4 步的变化

- 第 3 步测试帧 `AA 55 01 00 00 20` 现在无效：LEN=1、DATA=`00`，不是第 5 步请求，会得到 `BAD_LEN`/`BAD_VERSION` 的二进制应答，不再是 ASCII `OK`。
- 固件不再对协议请求回 ASCII `OK\r\n`/`ERR\r\n`。旧文本 `SHORT/LONG/STATUS` 由 `main.c` 的 `APP_TEXT_DEBUG` 开关控制，参考默认 `0`，所以线上只有二进制帧；按键计数仍更新，可通过 STATUS 查看。想临时用串口助手看文本，把它改 1 重新编译即可，但主机脚本应保持干净二进制流。
- `app_status.h` 把快照结构从 `main.c` 挪到共享头；`main.c` 的 static `Status_Capture()` 变成全局 `App_StatusCapture()`；UART 层新增只读 getter，不直接暴露可变全局。
- 帧上限 32→64；缓冲区/队列容量未变。错误时不再用阻塞 `HAL_UART_Transmit`；应答一律 `UartApp_Send()`。

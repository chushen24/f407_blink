#!/usr/bin/env python3
"""f407_blink 的上位机命令脚本（第 5 步雏形）。

用法：
    python tools/f407_log.py -p COM5 ping
    python tools/f407_log.py -p COM5 ping -n 3 --seq 0x10
    python tools/f407_log.py -p COM5 status
    python tools/f407_log.py selftest

只做 PING / STATUS 两种请求；真正收发串口需要 pyserial，selftest 不需要。
"""
from __future__ import annotations

import argparse
import struct
import sys
import time
from dataclasses import dataclass

MAGIC = b"\xAA\x55"
PROTO_VERSION = 0x01
TYPE_REQ = 0x01
TYPE_RSP = 0x81
CMD_PING = 0x01
CMD_STATUS = 0x02
MAX_DATA = 64
RSP_HEADER_LEN = 5
# 第 8B 步：BODY 末尾追加 flash/mpu 自检字段，旧字段偏移不变。
STATUS_BODY_LEN = 44
ERROR_OK = 0x00
ERROR_NAMES = {
    0x00: "OK",
    0x01: "UNKNOWN_CMD",
    0x02: "BAD_ARG",
    0x03: "BAD_CRC",
    0x04: "BAD_LEN",
    0x05: "BAD_VERSION",
    0x06: "BAD_TYPE",
}
STATUS_FORMAT = "<IIIIBBHIIIIIBBBB"
STATUS_FIELDS = (
    "uptime_ms",
    "heartbeat_count",
    "key_short_count",
    "key_long_count",
    "led_on",
    "key_down",
    "reserved",
    "frame_ok_count",
    "frame_err_count",
    "tx_drop_count",
    "rx_overflow_count",
    "flash_jedec_id",
    "flash_state",
    "mpu_who_am_i",
    "mpu_state",
    "selftest_reserved",
)
SELFTEST_STATE_NAMES = {0: "NOT_RUN", 1: "PASS", 2: "FAIL"}


class CliError(Exception):
    """Expected, user-facing error."""


@dataclass(frozen=True)
class Response:
    seq: int
    cmd: int
    code: int
    body: bytes


def crc16_modbus(data: bytes) -> int:
    """CRC-16/MODBUS: init 0xFFFF, reflected poly 0xA001, no final xor."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


def encode_frame(payload: bytes) -> bytes:
    """AA 55 | LEN | DATA | CRC_L CRC_H; CRC covers LEN + DATA."""
    if not 1 <= len(payload) <= MAX_DATA:
        raise ValueError(f"DATA 长度必须在 1..{MAX_DATA}，收到 {len(payload)}")
    body = bytes((len(payload),)) + payload
    return MAGIC + body + struct.pack("<H", crc16_modbus(body))


def build_request(seq: int, cmd: int, args: bytes = b"") -> bytes:
    """DATA = VER | TYPE=REQ | SEQ | CMD | ARGS。"""
    for name, value in (("seq", seq), ("cmd", cmd)):
        if not 0 <= value <= 0xFF:
            raise ValueError(f"{name} must be in 0..255")
    payload = bytes((PROTO_VERSION, TYPE_REQ, seq, cmd)) + args
    return encode_frame(payload)


class FrameParser:
    """Feed arbitrary serial bytes, get back CRC-valid DATA payloads.

    No delimiter is needed: ASCII logs and junk are skipped. After a bad CRC or
    invalid LEN only one byte is dropped, so a valid AA55 frame hidden behind a
    broken candidate is still found. This mirrors the firmware's sliding parser.
    """

    def __init__(self) -> None:
        self._buf = bytearray()

    def feed(self, data: bytes) -> list[bytes]:
        self._buf.extend(data)
        result: list[bytes] = []
        while True:
            buf = self._buf
            start = buf.find(MAGIC)
            if start < 0:
                # Keep a trailing AA: it may be the first half of the next header.
                if buf and buf[-1] == 0xAA:
                    del buf[:-1]
                else:
                    buf.clear()
                break
            if start:
                del buf[:start]
            if len(buf) < 3:
                break
            dlen = buf[2]
            if not 1 <= dlen <= MAX_DATA:
                del buf[:1]
                continue
            total = dlen + 5
            if len(buf) < total:
                break
            crc_rx = buf[3 + dlen] | (buf[4 + dlen] << 8)
            crc_calc = crc16_modbus(bytes(buf[2:3 + dlen]))
            if crc_rx != crc_calc:
                del buf[:1]
                continue
            result.append(bytes(buf[3:3 + dlen]))
            del buf[:total]
        return result


def parse_response(payload: bytes) -> Response:
    """Decode DATA of a response frame: VER TYPE SEQ CMD CODE [BODY]."""
    if len(payload) < RSP_HEADER_LEN:
        raise CliError(f"响应 DATA 太短：{len(payload)} 字节，至少需要 5")
    version, msg_type, seq, cmd, code = payload[:RSP_HEADER_LEN]
    if version != PROTO_VERSION:
        raise CliError(f"不支持的响应协议版本 0x{version:02X}")
    if msg_type != TYPE_RSP:
        raise CliError(f"收到的不是 RSP 响应，TYPE=0x{msg_type:02X}")
    return Response(seq=seq, cmd=cmd, code=code, body=payload[RSP_HEADER_LEN:])


def decode_status(body: bytes) -> dict[str, int]:
    """Decode the 44-byte STATUS body; explicit little-endian, no C padding."""
    if len(body) != STATUS_BODY_LEN:
        raise CliError(f"STATUS 正文应为 {STATUS_BODY_LEN} 字节，实际 {len(body)}")
    return dict(zip(STATUS_FIELDS, struct.unpack(STATUS_FORMAT, body)))


def selftest_state_text(value: int) -> str:
    """把固件 SelfTestState_t 转成可读文字；未来新增的值也安全显示。"""
    return SELFTEST_STATE_NAMES.get(value, f"UNKNOWN({value})")


def error_text(code: int) -> str:
    return ERROR_NAMES.get(code, "UNKNOWN_CODE")


def exchange(port, seq: int, cmd: int, timeout: float) -> tuple[Response, float]:
    """Send one request and wait for the matching (seq, cmd) response.

    Unrelated valid frames are ignored until the deadline; noise is skipped by
    FrameParser. There is no retry here: a timeout is reported to the caller.
    """
    request = build_request(seq, cmd)
    try:
        port.reset_input_buffer()
        port.write(request)
        port.flush()
    except (OSError, ValueError) as exc:
        raise CliError(f"写串口失败：{exc}") from exc

    started = time.perf_counter()
    deadline = started + timeout
    parser = FrameParser()
    unexpected: Response | None = None
    while True:
        remaining = deadline - time.perf_counter()
        if remaining <= 0:
            break
        try:
            port.timeout = remaining
            waiting = port.in_waiting or 1
            chunk = port.read(waiting)
        except (OSError, ValueError) as exc:
            raise CliError(f"读串口失败：{exc}") from exc
        if not chunk:
            continue
        for payload in parser.feed(chunk):
            response = parse_response(payload)
            if response.seq == seq and response.cmd == cmd:
                return response, time.perf_counter() - started
            unexpected = response

    extra = ""
    if unexpected is not None:
        extra = (f"；收到过不配对的响应 seq=0x{unexpected.seq:02X} "
                 f"cmd=0x{unexpected.cmd:02X} code=0x{unexpected.code:02X}")
    raise CliError(
        f"等待 seq=0x{seq:02X} cmd=0x{cmd:02X} 的响应超时（{timeout:g}s）{extra}。"
        "请检查 COM 口、接线、波特率、是否已下载最新固件，并确认串口助手已释放该端口。"
    )


def require_ok(what: str, response: Response) -> bool:
    if response.code == ERROR_OK:
        return True
    print(f"{what} 失败：seq=0x{response.seq:02X} cmd=0x{response.cmd:02X} "
          f"code=0x{response.code:02X} ({error_text(response.code)})")
    return False


def do_ping(port, seq: int, count: int, timeout: float) -> int:
    for index in range(count):
        this_seq = (seq + index) & 0xFF
        response, elapsed = exchange(port, this_seq, CMD_PING, timeout)
        if not require_ok("PING", response):
            return 1
        if response.body:
            print(f"PING 响应格式错误：OK 但正文有 {len(response.body)} 字节")
            return 1
        print(f"PING OK   seq=0x{response.seq:02X}  cmd=0x{CMD_PING:02X}  "
              f"code=0x00  RTT={elapsed * 1000:.1f} ms")
    return 0


def do_status(port, seq: int, timeout: float) -> int:
    response, elapsed = exchange(port, seq, CMD_STATUS, timeout)
    if not require_ok("STATUS", response):
        return 1
    fields = decode_status(response.body)
    print(f"STATUS OK seq=0x{response.seq:02X}  RTT={elapsed * 1000:.1f} ms")
    labels = {
        "uptime_ms": "开机时长 ms",
        "heartbeat_count": "LED 点亮的次数",
        "key_short_count": "短按次数",
        "key_long_count": "长按次数",
        "led_on": "当前 LED 亮？",
        "key_down": "当前按键稳定按下？",
        "reserved": "保留（应为 0）",
        "frame_ok_count": "CRC 正确的帧数",
        "frame_err_count": "CRC/LEN 帧错误数",
        "tx_drop_count": "TX 队列满拒收条数",
        "rx_overflow_count": "RX ring 溢出字节数",
        "flash_jedec_id": "Flash 原始 24 位 JEDEC ID",
        "flash_state": "Flash 自检结果",
        "mpu_who_am_i": "MPU6050 WHO_AM_I 原始读数",
        "mpu_state": "MPU6050 自检结果",
        "selftest_reserved": "自检保留字节（应为 0）",
    }
    for name in STATUS_FIELDS:
        value = fields[name]
        if name in ("flash_state", "mpu_state"):
            text = f"{selftest_state_text(value)} ({value})"
        elif name in ("flash_jedec_id", "mpu_who_am_i"):
            text = f"0x{value:08X} ({value})"
        elif isinstance(value, int) and value > 1:
            text = f"{value} (0x{value:08X})"
        else:
            text = str(value)
        print(f"  {name:<18} {text:<16} {labels[name]}")
    return 0


def do_selftest() -> int:
    """Offline checks: no pyserial and no board needed."""
    checks = 0

    def check(condition: bool, message: str) -> None:
        nonlocal checks
        checks += 1
        if not condition:
            raise AssertionError(message)

    check(crc16_modbus(b"123456789") == 0x4B37, "CRC reference vector")
    ping = build_request(0x42, CMD_PING)
    check(ping.hex(" ").upper() == "AA 55 04 01 01 42 01 74 9C", "known PING frame bytes")
    parser = FrameParser()
    responses = parser.feed(b"ASCII log\r\n" + b"\xAA" + ping[:3] + ping[3:])
    check(len(responses) == 1 and responses[0] == bytes((1, 1, 0x42, 1)),
          "parser skips text and split header")
    check(parser.feed(b"\x00\x11") == [] and parser.feed(b"\xAA\x55\x00") == [],
          "garbage/invalid length ignored until a CRC-valid frame completes")
    check(len(parser.feed(b"\xAA\x55")) == 0, "incomplete header does not crash")

    body = struct.pack(STATUS_FORMAT, 0x11223344, 0xA1A2A3A4, 0xB1B2B3B4,
                       0xC1C2C3C4, 1, 0, 0, 10, 1, 0, 2,
                       0x00EF4017, 1, 0x68, 1, 0)
    status_frame = encode_frame(bytes((1, 0x81, 0x7E, CMD_STATUS, 0)) + body)
    check(len(body) == 44 and status_frame.hex(" ").upper() ==
          "AA 55 31 01 81 7E 02 00 44 33 22 11 A4 A3 A2 A1 B4 B3 B2 B1 "
          "C4 C3 C2 C1 01 00 00 00 0A 00 00 00 01 00 00 00 00 00 00 00 "
          "02 00 00 00 17 40 EF 00 01 68 01 00 0D EF",
          "known 54-byte STATUS frame bytes")
    frames = parser.feed(b"SHORT\r\n" + status_frame[:7])
    check(frames == [], "partial STATUS waits for more bytes")
    frames = parser.feed(status_frame[7:])
    check(len(frames) == 1, "complete STATUS yields one payload")
    response = parse_response(frames[0])
    check((response.seq, response.cmd, response.code) == (0x7E, CMD_STATUS, 0),
          "STATUS header echo")
    decoded = decode_status(response.body)
    check(decoded["uptime_ms"] == 0x11223344 and decoded["key_short_count"] == 0xB1B2B3B4,
          "STATUS little-endian fields")
    check(decoded["led_on"] == 1 and decoded["reserved"] == 0 and decoded["frame_ok_count"] == 10 and
          decoded["frame_err_count"] == 1 and decoded["rx_overflow_count"] == 2,
          "STATUS bytes/alignment")
    check(decoded["flash_jedec_id"] == 0x00EF4017 and decoded["mpu_who_am_i"] == 0x68 and
          decoded["selftest_reserved"] == 0,
          "STATUS selftest raw fields and trailing reserved byte")
    check(selftest_state_text(decoded["flash_state"]) == "PASS" and
          selftest_state_text(decoded["mpu_state"]) == "PASS",
          "STATUS selftest PASS names")
    check(selftest_state_text(0) == "NOT_RUN" and selftest_state_text(2) == "FAIL" and
          selftest_state_text(9) == "UNKNOWN(9)", "selftest names and forward-compatible unknown")
    for wrong_length in (36, 43, 45):
        try:
            decode_status(body[:wrong_length] if wrong_length < 44 else body + b"\x00")
        except CliError:
            pass
        else:
            raise AssertionError(f"STATUS length {wrong_length} must be rejected")
    checks += 1
    bad_crc = bytearray(ping)
    bad_crc[-1] ^= 1
    check(parser.feed(bytes(bad_crc)) == [], "bad CRC is rejected")
    print(f"SELFTEST OK: {checks} offline checks passed (pyserial not needed)")
    return 0


def open_serial(port: str | None, baud: int, timeout: float):
    try:
        import serial
        from serial.tools import list_ports
    except ImportError as exc:
        raise CliError(
            "缺少 pyserial。请先安装：python -m pip install -r tools/requirements.txt"
        ) from exc

    if port is None:
        ports = sorted(item.device for item in list_ports.comports())
        if len(ports) == 1:
            port = ports[0]
            print(f"自动选择唯一串口：{port}", file=sys.stderr)
        elif not ports:
            raise CliError("没有发现串口。请接好开发板/USB 转串口，或用 -p COMx 指定。")
        else:
            raise CliError("发现多个串口：" + ", ".join(ports) + "。请用 -p COMx 指定。")
    try:
        return serial.serial_for_url(port, baudrate=baud, timeout=timeout, write_timeout=timeout)
    except (serial.SerialException, OSError, ValueError) as exc:
        raise CliError(f"无法打开串口 {port}：{exc}。是不是串口助手还占着它？") from exc


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="f407_blink 串口命令工具（PING / STATUS）")
    parser.add_argument("-p", "--port", help="串口号，如 COM5；只有一个串口时可省略")
    parser.add_argument("-b", "--baud", type=int, default=115200, help="默认 115200")
    parser.add_argument("--timeout", type=float, default=1.0, help="每次请求等待秒数，默认 1.0")
    sub = parser.add_subparsers(dest="command", required=True)

    ping = sub.add_parser("ping", help="发 PING，检查命令帧与应答配对")
    ping.add_argument("-n", "--count", type=int, default=1, help="连续发几次，默认 1")
    ping.add_argument("--seq", type=lambda s: int(s, 0), default=0x01, help="起始 SEQ，如 0x10")

    status = sub.add_parser("status", help="读取 MCU 的应用状态和串口诊断计数")
    status.add_argument("--seq", type=lambda s: int(s, 0), default=0x02, help="SEQ，如 0x20")

    sub.add_parser("selftest", help="离线检查本脚本的 CRC、组帧、解帧（不需要开发板）")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    if args.command == "selftest":
        try:
            return do_selftest()
        except AssertionError as exc:
            print(f"SELFTEST FAIL: {exc}")
            return 1
    if not 0 <= args.seq <= 0xFF:
        parser.error("--seq 必须在 0..255")
    if not 1 <= args.baud <= 4000000 or args.timeout <= 0:
        parser.error("baud 或 timeout 不合法")
    if args.command == "ping" and args.count < 1:
        parser.error("--count 至少为 1")

    port = None
    try:
        port = open_serial(args.port, args.baud, args.timeout)
        if args.command == "ping":
            return do_ping(port, args.seq, args.count, args.timeout)
        if args.command == "status":
            return do_status(port, args.seq, args.timeout)
        return 2
    except CliError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\n已取消", file=sys.stderr)
        return 130
    finally:
        if port is not None:
            port.close()


if __name__ == "__main__":
    raise SystemExit(main())

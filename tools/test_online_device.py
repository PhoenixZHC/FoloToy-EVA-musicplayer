"""在专用 EVA_DEVICE_TEST 固件上执行串口按键和状态断言，不刷写设备。"""
import argparse
import re
import time

PAGES = (
    "HOME PLATFORM LOGIN LIBRARY SONGS PLAYER ORDER ACCOUNT LOGOUT RADIO_MENU "
    "LETTERS CITIES STATIONS FM REMOVE_FAV SETTINGS DEVICE VERSION HELP NETWORK "
    "SSIDS PASSWORD HOTSPOT DIAGNOSTICS WAITING NOTICE"
).split()
KEYS = "udobsvmf"


def parse_status(line):
    # 仅输出测试固件的数值字段。常规启动日志可能包含无线网络信息。
    match = re.search(r"hil: (seq=\d+ (?:\w+=[\d,-]+ )+heap=\d+)$", line)
    if not match:
        return None
    row = dict(field.split("=") for field in match[1].split())
    row["page"] = PAGES[int(row["page"])]
    if any(int(row[name]) for name in ("dma", "lost", "error")):
        raise RuntimeError(f"显示或按键异常 {row}")
    return row


def status(port, expected=None):
    deadline = time.monotonic() + 15
    query_at = 0
    while time.monotonic() < deadline:
        if time.monotonic() >= query_at:
            port.write(b"EVA!?\n")
            query_at = time.monotonic() + 1
        line = re.sub(rb"\x1b\[[0-9;]*m", b"", port.readline()).strip().decode(errors="ignore")
        if re.search(r"Guru Meditation|assert failed|abort\(|stack overflow|LCD DMA timeout", line):
            raise RuntimeError("检测到设备异常，请在本机检查串口")
        row = parse_status(line)
        if row is None or (expected is not None and int(row["seq"]) == expected - 1):
            continue
        if expected is not None and int(row["seq"]) != expected:
            raise RuntimeError(f"按键计数异常 {row}")
        return row
    raise TimeoutError("未收到预期状态，请检查串口和 EVA_DEVICE_TEST 构建配置")


def run(port, operations):
    row = status(port)
    for op in operations:
        if op.startswith("+"):
            end = time.monotonic() + float(op[1:])
            while time.monotonic() < end:
                time.sleep(0.5)
                row = status(port, int(row["seq"]))
        elif op.startswith("@"):
            end = time.monotonic() + 50
            while row["busy"] == "1" and time.monotonic() < end:
                time.sleep(0.4)
                row = status(port, int(row["seq"]))
            if row["busy"] == "1" or op[1:] not in ("*", row["page"]):
                raise RuntimeError(f"未进入 {op} 对应的空闲状态 {row}")
        elif "=" in op:
            key, value = op.split("=", 1)
            if row.get(key) != value:
                raise RuntimeError(f"断言失败 {op} {row}")
        elif op and all(key in KEYS for key in op):
            for key in op:
                port.write(f"EVA!{key}\n".encode())
                time.sleep(0.1)
                row = status(port, int(row["seq"]) + 1)
        else:
            raise ValueError("无效的测试指令")
        print(op, row, flush=True)
    return row


def main():
    import serial
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("operations", nargs="*", help="例如 +4 @HOME home=0 d @HOME home=1 u")
    args = parser.parse_args()
    # ESP32-C3 开启串口可能复位，启动音播放完毕后才开始读取命令。
    with serial.Serial(port=None, baudrate=115200, timeout=0.15, write_timeout=12, exclusive=True) as port:
        port.dtr = port.rts = False
        port.port = args.port
        port.open()
        print("PASS", run(port, args.operations))


if __name__ == "__main__":
    main()

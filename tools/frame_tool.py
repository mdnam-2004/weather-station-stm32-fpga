"""Frame codec for the STM32 -> FPGA -> ESP32 link.

  python frame_tool.py selftest             Check the codec against fixed test vectors
  python frame_tool.py node T H MQ PM [ST]  Print a sensor-node frame (hex) for a USB-UART test
  python frame_tool.py monitor COM5         Decode FPGA output frames from a serial port (pyserial)
"""
import struct
import sys

STATUS_BITS = {
    0x01: "DHT_STALE",
    0x02: "DHT_LOST",
    0x04: "MQ_FAULT",
    0x08: "MQ_WARMUP",
    0x10: "DUST_FAULT",
}
ID_DATA, ID_TIMEOUT = 0x01, 0x02
NODE_LEN, BRIDGE_LEN = 9, 10
BRIDGE_FRAME_SIZE = 16


def crc8(data: bytes) -> int:
    """CRC-8, poly 0x07, init 0x00 (STM32 -> FPGA)."""
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) & 0xFF if crc & 0x80 else (crc << 1) & 0xFF
    return crc


def crc16_ccitt(data: bytes) -> int:
    """CRC-16/CCITT-FALSE, poly 0x1021, init 0xFFFF (FPGA -> ESP32)."""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def payload(temp_c: float, hum_pct: float, mq: int, dust_ugm3: float, status: int = 0) -> bytes:
    return struct.pack(">hHHHB", round(temp_c * 10), round(hum_pct * 10), mq,
                       min(65535, round(dust_ugm3 * 100)), status)


def node_frame(pl: bytes) -> bytes:
    """Frame sent by the STM32: [AA][55][LEN][payload][CRC8]."""
    body = bytes([NODE_LEN]) + pl
    return b"\xAA\x55" + body + bytes([crc8(body)])


def bridge_frame(pl: bytes, link_err: int = 0, pkt_id: int = ID_DATA) -> bytes:
    """Frame sent by the FPGA: [AA][ID][LEN][payload][LINK_ERR][CRC16][55]."""
    body = bytes([pkt_id, BRIDGE_LEN]) + pl + bytes([link_err])
    return b"\xAA" + body + struct.pack(">H", crc16_ccitt(body)) + b"\x55"


def decode_bridge(f: bytes) -> dict:
    if len(f) != BRIDGE_FRAME_SIZE or f[0] != 0xAA or f[-1] != 0x55 or f[2] != BRIDGE_LEN:
        raise ValueError("bad format")
    if crc16_ccitt(f[1:13]) != struct.unpack(">H", f[13:15])[0]:
        raise ValueError("bad CRC")
    t, h, mq, pm, st = struct.unpack(">hHHHB", f[3:12])
    return {
        "node": "timeout" if f[1] == ID_TIMEOUT else "online",
        "temp": t / 10, "hum": h / 10, "mq135": mq, "dust": pm / 100,
        "status": [name for bit, name in STATUS_BITS.items() if st & bit],
        "link_err": f[12],
    }


def selftest() -> None:
    # Reference check values of both CRC algorithms
    assert crc16_ccitt(b"123456789") == 0x29B1
    assert crc8(b"123456789") == 0xF4

    pl = payload(27.5, 61.0, 1234, 35.27, 0x08)
    nf = node_frame(pl)
    assert nf.hex() == "aa55090113026204d20dc708bd"
    bf = bridge_frame(pl, link_err=2)
    d = decode_bridge(bf)
    assert d == {"node": "online", "temp": 27.5, "hum": 61.0, "mq135": 1234, "dust": 35.27,
                 "status": ["MQ_WARMUP"], "link_err": 2}
    assert decode_bridge(bridge_frame(payload(-5.0, 0, 0, 0), pkt_id=ID_TIMEOUT))["temp"] == -5.0

    bad = bytearray(bf)
    bad[5] ^= 0x01
    try:
        decode_bridge(bytes(bad))
        raise AssertionError("corrupted frame accepted")
    except ValueError:
        pass
    print("node   frame:", nf.hex(" "))
    print("bridge frame:", bf.hex(" "))
    print("selftest passed")


def monitor(port: str) -> None:
    import serial  # pyserial

    buf = bytearray()
    with serial.Serial(port, 115200, timeout=0.1) as s:
        while True:
            buf += s.read(64)
            while len(buf) >= BRIDGE_FRAME_SIZE:
                if buf[0] != 0xAA:
                    buf.pop(0)
                    continue
                try:
                    print(decode_bridge(bytes(buf[:BRIDGE_FRAME_SIZE])))
                    del buf[:BRIDGE_FRAME_SIZE]
                except ValueError as e:
                    print("drop:", e)
                    buf.pop(0)


if __name__ == "__main__":
    if len(sys.argv) < 2 or sys.argv[1] == "selftest":
        selftest()
    elif sys.argv[1] == "node":
        a = sys.argv[2:]
        st = int(a[4], 0) if len(a) > 4 else 0
        print(node_frame(payload(float(a[0]), float(a[1]), int(a[2]), float(a[3]), st)).hex(" "))
    elif sys.argv[1] == "monitor":
        monitor(sys.argv[2])
    else:
        print(__doc__)

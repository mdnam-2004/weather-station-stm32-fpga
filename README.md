# Environmental Monitoring Station (STM32 + FPGA + ESP32)

A three-processor environmental monitoring station:

- **STM32F103** sensor node. Reads temperature and humidity (DHT11), gas level (MQ135) and dust density (GP2Y1010).
- **Gowin GW1NR-9 FPGA** (Tang Nano 9K). Validates each sensor frame in hardware and re-packs it with a CRC-16.
- **ESP32** gateway. Shows the data on a TFT display and publishes it over MQTT. It also serves a live web dashboard.

The repository holds the firmware for all three nodes, the Altium PCB project, a
parametric 3D-printable enclosure and a protocol test tool.

![STM32](https://img.shields.io/badge/STM32F103-SPL-03234B) ![FPGA](https://img.shields.io/badge/FPGA-Gowin%20GW1NR--9-orange) ![ESP32](https://img.shields.io/badge/ESP32-Arduino-red) ![PCB](https://img.shields.io/badge/PCB-Altium-A5915F) ![CAD](https://img.shields.io/badge/CAD-CadQuery-blue) ![License](https://img.shields.io/badge/license-MIT-green)

## System overview

```mermaid
flowchart LR
    subgraph NODE[STM32F103 sensor node]
        DHT[DHT11<br/>temp / humidity]
        MQ[MQ135<br/>gas]
        GP[GP2Y1010<br/>dust]
    end
    subgraph FPGA[Tang Nano 9K FPGA]
        RX[UART RX] --> P[parser + CRC-8 check] --> W[watchdog] --> C[CRC-16 packager] --> TX[UART TX]
    end
    subgraph GW[ESP32 gateway]
        TFT[ST7735 TFT]
        LED[warning LED]
        WEB[web dashboard]
        MQTT[MQTT client]
    end
    DHT & MQ & GP --> NODE
    NODE -- "13 B frame, CRC-8<br/>115200 8N1" --> RX
    TX -- "16 B frame, CRC-16<br/>115200 8N1" --> GW
    MQTT --> BROKER[(MQTT broker)]
```

## Features

- **Sensor node (STM32F103C8, SPL)**
  - Averages 16 MQ135 samples. Averages 10 dust readings, each taken 0.28 ms into the
    GP2Y1010's 0.32 ms LED pulse, as the datasheet specifies.
  - The DHT11 driver puts a timeout on every edge, so a missing sensor never blocks the loop.
    It also checks the checksum and that the values are plausible.
  - Each frame carries a **sensor health byte**:
    - DHT11: last read failed (stale value), or lost after 3 failures in a row.
    - MQ135: input stuck at a rail, or heater still warming up.
    - Dust sensor: input stuck at a rail.
  - An independent watchdog (4 s) recovers the node from a stall.
- **FPGA packet bridge (Verilog, 7 % LUT, Fmax 60 MHz at a 27 MHz clock)**
  - The UART receiver uses a two-flop synchronizer and samples each bit at its centre.
  - The frame parser resynchronizes on its own: a partial frame is dropped after 10 ms of silence.
  - The **CRC-8** of every input frame is checked. Corrupted frames are never forwarded,
    and a saturating link error counter reports them downstream.
  - A **node watchdog** reports a silent STM32 by sending timeout frames (ID `0x02`) that
    repeat the last good payload. The gateway can therefore tell a dead sensor node from
    a dead FPGA link.
  - The output frame is protected with **CRC-16/CCITT**. On-board LEDs show frame activity,
    CRC errors and node timeout.
- **ESP32 gateway (Arduino)**
  - Verifies the CRC-16 and resynchronizes on the next header byte after a bad frame.
  - TFT shows live values. A channel whose sensor is faulty shows `ERR` and cannot raise
    the air quality warning. The status bar shows link, node and sensor state.
  - MQTT JSON publishing with non-blocking reconnection and back-off.
  - Responsive web dashboard served from flash with no CDN, so it also works on a LAN
    without Internet. It has 6-minute history charts and a diagnostics panel: frame and
    CRC counters, sensor node state, link errors and sensor health.
- **Hardware**: single-layer Altium PCB that carries the Blue Pill, the Tang Nano 9K, the ESP32
  DevKit and the sensor headers. Parametric CadQuery enclosure with a separate sensor bay and
  airflow paths.

## Frame formats

**STM32 → FPGA** (13 bytes). Multi-byte fields are big-endian. The CRC-8 uses poly `0x07`,
init `0x00`, over LEN..STATUS.

| Byte | 0 | 1 | 2 | 3-4 | 5-6 | 7-8 | 9-10 | 11 | 12 |
|---|---|---|---|---|---|---|---|---|---|
| Field | `AA` | `55` | LEN=9 | T ×10 (int16) | RH ×10 | MQ135 raw | PM ×100 (µg/m³) | STATUS | CRC-8 |

**FPGA → ESP32** (16 bytes). The CRC-16/CCITT-FALSE covers ID..LINK_ERR.

| Byte | 0 | 1 | 2 | 3-11 | 12 | 13-14 | 15 |
|---|---|---|---|---|---|---|---|
| Field | `AA` | ID (`01` data, `02` node timeout) | LEN=10 | sensor payload + STATUS | LINK_ERR | CRC-16 | `55` |

STATUS bits: `0x01` DHT stale, `0x02` DHT lost, `0x04` MQ135 fault, `0x08` MQ135 warm-up, `0x10` dust sensor fault.

`tools/frame_tool.py` encodes and decodes both formats. It runs a self-test, prints test
frames you can send from a USB-UART adapter, and decodes live traffic from a serial port.

## Hardware

| Signal | STM32F103 (Blue Pill) | FPGA (Tang Nano 9K) | ESP32 DevKit |
|---|---|---|---|
| MQ135 AO (divider) | PA0 / ADC1_IN0 | | |
| GP2Y1010 LED / Vo (divider) | PA1 / PA3 (ADC1_IN3) | | |
| DHT11 data | PA4 | | |
| Node → FPGA UART | PA2 (USART2_TX) | pin 25 | |
| FPGA → gateway UART | | pin 48 | GPIO16 (RX2) |
| ST7735S TFT (CS, RST, DC, MOSI, SCK) | | | 25, 26, 27, 14, 13 |
| Warning LED | | LEDs on pins 10, 11, 13 | GPIO4 |

![Enclosure](docs/images/enclosure_views.png)
![Adapter plate for the compact PCB](docs/images/adapter_views.png)

## Repository layout

```
weather-station-stm32-fpga/
├── firmware/
│   ├── stm32_sensor_node/        Keil MDK project (STM32F103C8, SPL)
│   │   ├── user/                 main loop, pin map and constants (main.h)
│   │   ├── system/               DWT delays
│   │   └── hardware/             dht11, sensor (ADC, MQ135, GP2Y1010), uart_fpga
│   ├── fpga_packet_bridge/       Gowin EDA project (GW1NR-LV9QN88PC6/I5)
│   │   ├── src/                  fpga_packet_bridge.v, uart_rx.v, uart_tx.v, pin_map.cst, timing.sdc
│   │   └── sim/                  self-checking testbench (Icarus Verilog)
│   └── esp32_gateway/            Arduino sketch, web_page.h, secrets.h.example
├── hardware/
│   ├── pcb/                      Altium Designer project (schematic, PCB, libraries, OutJobs)
│   │   └── outputs/              Gerber + drill files, bom.csv
│   └── enclosure/                enclosure.py (CadQuery) and generated STEP / STL
├── tools/frame_tool.py           protocol codec, self-test, serial monitor
└── docs/images/
```

## Build and test

**STM32 sensor node.** Open `firmware/stm32_sensor_node/stm32_sensor_node.uvprojx` in Keil
MDK 5 with ARM Compiler 5 and the `Keil::STM32F1xx_DFP` pack. Build (F7), then flash with an
ST-Link (F8).

**FPGA.** Open `firmware/fpga_packet_bridge/fpga_packet_bridge.gprj` in Gowin EDA, run
Synthesize and Place & Route, then program the Tang Nano 9K. Run the simulation with:

```bash
cd firmware/fpga_packet_bridge
iverilog -g2005 -o tb.vvp sim/tb_fpga_packet_bridge.v src/*.v && vvp tb.vvp
```

**ESP32 gateway.** Install the ESP32 Arduino core and the libraries *PubSubClient*,
*Adafruit ST7735 and ST7789* and *Adafruit GFX*. Then:

```bash
cp firmware/esp32_gateway/secrets.h.example firmware/esp32_gateway/secrets.h   # WiFi + MQTT broker
arduino-cli compile --fqbn esp32:esp32:esp32doit-devkit-v1 firmware/esp32_gateway
```

Once the board is on WiFi, open `http://<ip>/` or `http://weatherstation.local/`. The TFT
shows the IP address every 3 s.

**Enclosure.** Run `python hardware/enclosure/enclosure.py` (CadQuery 2.x). It regenerates
all STEP and STL files. The body prints open side up; the lid and adapter plate are exported
flipped, ready to print.

**Protocol tool.**

```bash
python tools/frame_tool.py selftest
python tools/frame_tool.py monitor COM5      # needs pyserial
```

CI runs the protocol self-test, the FPGA testbench and the ESP32 compile on every push.

## Calibration notes

- The MQ135 value is reported as a raw ADC level. Its warning threshold (`MQ135_BAD_RAW`)
  should be set after a 24 h burn-in, against a reference meter.
- Dust density uses the GP2Y1010 typical slope of 0.17 mg/m³ per V. The zero offset varies
  between units, so for better accuracy set the clean-air voltage per sensor.
- Divider ratio, thresholds and timings are in `user/main.h` (STM32) and at the top of
  `esp32_gateway.ino`.

## License

MIT, see [LICENSE](LICENSE).

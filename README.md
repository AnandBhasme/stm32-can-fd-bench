# STM32 CAN FD Bench

A reproducible two-node Classical CAN and ISO CAN FD bench built with two NUCLEO-H7A3ZI-Q boards and two breadboard-mounted MCP2562FD transceivers.

This repository contains the standalone wiring schematic web app, the FDCAN1 firmware for both nodes, a flashing and dual-UART capture script, and the measured benchmark report covering 194,756 frames across Classical CAN (500 kbit/s, 8 B) and ISO CAN FD with BRS (500 kbit/s nominal / 2 Mbit/s data, 8 B and 64 B).

## Interactive setup guide

For the easiest setup experience, open [`web/index.html`](web/index.html) directly in any browser (no server or build step required):

```bash
xdg-open web/index.html
```

It includes the full two-node schematic with per-net wire highlighting (CANH, CANL, TX/RX, 5 V / 3.3 V, GND, termination), pin reference, top-view MCP2562FD pinout, persisted pre-power checklist, copyable FDCAN1 timing settings, and measured benchmark results.

## Repository layout

```text
stm32-can-fd-bench/
├── web/index.html               Standalone interactive wiring schematic and guide
├── docs/benchmark-results.md    Full setup notes, summary tables, and raw logs
├── firmware/                    CMake + STM32H7 HAL firmware for Node A and Node B
│   ├── CMakeLists.txt
│   ├── STM32H7A3xx_FLASH.ld
│   ├── startup_stm32h7a3xxq.s
│   └── Core/
└── scripts/run_bench.sh         Flashes Node B then Node A and captures both UARTs
```

## Hardware required

- 2 x STM32 NUCLEO-H7A3ZI-Q boards (SMPS variant, `STM32H7A3xxQ`)
- 2 x MCP2562FD CAN FD transceivers (confirm pin 5 is `VIO`, not `SPLIT` from the MCP2561FD)
- 4 x 100 nF ceramic decoupling capacitors (marked `104`)
- Termination: 2 x 120 Ohm resistors (1/4 W or higher)
- Breadboard, short jumper wires, and a twisted pair for CANH/CANL

## Wiring

Apply the same connections to both nodes. Do not cross TX and RX, and do not connect the 5 V or 3.3 V rails between boards. Join only GND, CANH, and CANL between Node A and Node B.

| MCP2562FD pin | Nucleo-H7A3ZI-Q connection | Notes |
| --- | --- | --- |
| 1 TXD | CN9 pin 27, PD1 (D66) | FDCAN1_TX (AF9) |
| 2 VSS | CN8 pin 11, GND | Joined between Node A and Node B |
| 3 VDD | CN8 pin 9, 5 V | Add 100 nF (`104`) to GND at the chip |
| 4 RXD | CN9 pin 25, PD0 (D67) | FDCAN1_RX (AF9) |
| 5 VIO | CN8 pin 7, 3.3 V | Add 100 nF (`104`) to GND at the chip |
| 6 CANL | Peer pin 6 (CANL) | Twisted with CANH |
| 7 CANH | Peer pin 7 (CANH) | Twisted with CANL |
| 8 STBY | CN8 pin 11, GND | Tied low for Normal mode |

Place one 120 Ohm resistor across CANH (pin 7) and CANL (pin 6) at each end of the bus (Node A and Node B). With both nodes unpowered, the two resistors sit in parallel and measure about 60 Ohm across CANH and CANL (within the MCP2562FD datasheet 50-65 Ohm load range). Open `web/index.html` directly in any browser for the full interactive schematic, net highlighter, and pre-power checklist.

Before powering up, verify with a multimeter:
1. Resistance across CANH and CANL is about 60 Ohm.
2. No continuity between 5 V, 3.3 V, and GND on either board.
3. Node A GND connects to Node B GND, and STBY connects to GND on both transceivers.
4. Node A 5 V and 3.3 V are isolated from Node B 5 V and 3.3 V.

## Software prerequisites

- `arm-none-eabi-gcc`
- `cmake` (>= 3.22) and `ninja`
- `openocd` (with ST-LINK support)
- STM32CubeH7 `Drivers/` directory containing `CMSIS`, `STM32H7xx_HAL_Driver` (with `stm32h7xx_hal_fdcan.c`), and `BSP/STM32H7xx_Nucleo`

## Build

Point `DRIVERS_ROOT` at your STM32CubeH7 `Drivers/` folder. Each build produces both `can_bench_a.elf` (initiator) and `can_bench_b.elf` (responder).

```bash
cd firmware

# 1 Hz Classical CAN ping-pong bring-up (500 kbit/s, 8 B)
cmake -B build_pingpong -G Ninja \
  -DDRIVERS_ROOT=/path/to/STM32CubeH7/Drivers \
  -DCAN_FD_MODE=0 -DBENCH_MODE=0
cmake --build build_pingpong

# Classical CAN benchmark (500 kbit/s, 8 B)
cmake -B build_classic -G Ninja \
  -DDRIVERS_ROOT=/path/to/STM32CubeH7/Drivers \
  -DCAN_FD_MODE=0 -DBENCH_MODE=1
cmake --build build_classic

# ISO CAN FD + BRS benchmark (500 kbit/s nominal, 2 Mbit/s data, 8 B)
cmake -B build_fd8 -G Ninja \
  -DDRIVERS_ROOT=/path/to/STM32CubeH7/Drivers \
  -DCAN_FD_MODE=1 -DFD_PAYLOAD_BYTES=8 -DBENCH_MODE=1
cmake --build build_fd8

# ISO CAN FD + BRS benchmark (500 kbit/s nominal, 2 Mbit/s data, 64 B)
cmake -B build_fd64 -G Ninja \
  -DDRIVERS_ROOT=/path/to/STM32CubeH7/Drivers \
  -DCAN_FD_MODE=1 -DFD_PAYLOAD_BYTES=64 -DBENCH_MODE=1
cmake --build build_fd64
```

## Run

Identify both ST-LINK serial numbers and serial device paths:

```bash
ls -l /dev/serial/by-id/
```

Flash Node B first, then Node A, and capture both UART logs (115200 8N1):

```bash
./scripts/run_bench.sh firmware/build_fd64 <SERIAL_A> <SERIAL_B> /dev/ttyACM1 /dev/ttyACM2 26
```

In `BENCH_MODE=1`, Node A automatically runs:
1. A 1,000-frame echo smoke test (`0x100` to `0x101`)
2. A 10,000-frame single-in-flight RTT measurement timed with `TIM2` (1 us/tick)
3. A 10-second one-way throughput stream (`0x102`)

Node B silences its periodic UART status line while echo traffic is active so serial I/O does not distort tail latency.

## Measured results

Full setup details, smoke tests, and raw captures are in [docs/benchmark-results.md](docs/benchmark-results.md).

| Profile | Payload | RTT p50 | RTT p99 | RTT max | Throughput (frames/s) | Payload throughput | Errors (`TEC/REC/BO`) |
| --- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| Classical CAN (500 kbit/s) | 8 B | 485 us | 498 us | 6,788 us | 4,261.4 | 34,091 B/s (272.7 kbit/s) | 0 / 0 / 0 |
| ISO CAN FD + BRS (500k / 2M) | 8 B | 237 us | 240 us | 242 us | 9,008.9 | 72,071 B/s (576.6 kbit/s) | 0 / 0 / 0 |
| ISO CAN FD + BRS (500k / 2M) | 64 B | 749 us | 755 us | 758 us | 2,897.1 | 185,411 B/s (1,483.3 kbit/s) | 0 / 0 / 0 |

The 6,788 us max RTT in the Classical CAN run was caused by Node B's blocking 2-second UART status print inside the echo loop before that print was silenced for the CAN FD runs. All 194,756 frames across the three runs completed with zero timeouts, zero mismatches, zero sequence gaps, zero duplicates, and zero RX FIFO0 overruns.

## References

- [Microchip MCP2561/2FD Datasheet (DS20005284B)](https://www.microchip.com/en-us/product/mcp2562fd)
- [ST Nucleo-144 MB1363 User Manual (UM2408)](https://www.st.com/resource/en/user_manual/dm00499171-stm32h7-nucleo-144-boards-mb1363-stmicroelectronics.pdf)
- [ST FDCAN Application Note (AN5348)](https://www.st.com/resource/en/application_note/dm00625700.pdf)

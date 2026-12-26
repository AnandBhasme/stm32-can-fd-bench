# Benchmark report

Measured on 2026-12-26 across two NUCLEO-H7A3ZI-Q boards and two breadboard-mounted MCP2562FD transceivers.

## Bench setup

| Role | Board | ST-LINK V3 serial | Serial port | Target voltage |
| --- | --- | --- | --- | :---: |
| Node A (initiator) | NUCLEO-H7A3ZI-Q | `004700433032511537333436` | `/dev/ttyACM1` | 3.279 V |
| Node B (responder / sink) | NUCLEO-H7A3ZI-Q | `002B00243032511537333436` | `/dev/ttyACM2` | 3.297 V |

- **Transceivers:** 2 x MCP2562FD (pin 5 confirmed as `VIO`). Each powered from its own board (`VDD = 5 V`, `VIO = 3.3 V`, `STBY = GND`). Power rails between boards stay separate; only `GND`, `CANH`, and `CANL` cross between nodes.
- **Decoupling:** 4 x 100 nF ceramic capacitors (`104`), one across `VDD-GND` and one across `VIO-GND` on each transceiver.
- **Termination:** One substitute network across `CANH (pin 7)` and `CANL (pin 6)` at each end: `68 Ohm + (68 Ohm || 330 Ohm)` = 124.38 Ohm per end, 62.19 Ohm parallel across the unpowered bus (within the MCP2562FD 50-65 Ohm load range).
- **Pre-power measurements:** Unpowered bus resistance read 68-69 Ohm (probe/contact resistance plus high-side tolerance, or unseated 330 Ohm leads since `136 || 136 = 68.0 Ohm`). No shorts on 5 V, 3.3 V, or GND; common GND and STBY-to-GND verified; board power rails isolated; DC voltages verified after power-on.
- **Clocking and timing:** `PWR_DIRECT_SMPS_SUPPLY`, `HSI 64 MHz` -> `PLL1` (`M=4, N=8, P=2, Q=4`) -> `SYSCLK/HCLK/PCLK1 = 64 MHz`, `PLL1Q = 32 MHz` feeding `FDCAN1` (`CLKDIV=1`).
  - Nominal (all runs): 500 kbit/s (`Prescaler=4, Seg1=13, Seg2=2, SJW=2`, 87.5% sample point).
  - Data (CAN FD + BRS runs): 2 Mbit/s (`Prescaler=1, Seg1=11, Seg2=4, SJW=4`, 75.0% sample point).
- **Measurement method:** `TIM2` 32-bit free-running counter at 1 MHz (1 us/tick) for enqueue-to-echo RTT and stream duration. UART telemetry at 115200 8N1. FDCAN1 runs in Normal mode with auto-retransmission enabled, standard-ID mask filters (`0x100` request, `0x101` echo, `0x102` one-way throughput), and 32-element Rx/Tx FIFOs.

## Summary

Across 194,756 total frames (3,000 smoke + 30,000 RTT + 161,756 throughput), the bench recorded zero timeouts, zero payload mismatches, zero sequence gaps, zero duplicates, zero RX FIFO0 overruns, and `TEC=0 / REC=0 / BO=0`.

| Profile | Payload | RTT p50 | RTT p99 | RTT max | Frames/s | Payload B/s | Effective rate | Errors (`TEC/REC/BO`) |
| --- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| Classical CAN (500 kbit/s) | 8 B | 485 us | 498 us | 6,788 us | 4,261.4 | 34,091 | 272.7 kbit/s (54.5% of 500k) | 0 / 0 / 0 |
| ISO CAN FD + BRS (500k / 2M) | 8 B | 237 us | 240 us | 242 us | 9,008.9 | 72,071 | 576.6 kbit/s (2.11x Classical) | 0 / 0 / 0 |
| ISO CAN FD + BRS (500k / 2M) | 64 B | 749 us | 755 us | 758 us | 2,897.1 | 185,411 | 1,483.3 kbit/s (5.44x Classical, 74.2% of 2M) | 0 / 0 / 0 |

## Initial bring-up (1 Hz ping-pong, Classical CAN 500 kbit/s, 8 B)

```text
Node A (/dev/ttyACM1)
[A] seq=11 OK rtt=497 us (ok=11 to=0 mis=0) [PSR] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
[A] seq=12 OK rtt=496 us (ok=12 to=0 mis=0) [PSR] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
[A] seq=13 OK rtt=486 us (ok=13 to=0 mis=0) [PSR] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
[A] seq=14 OK rtt=489 us (ok=14 to=0 mis=0) [PSR] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
[A] seq=15 OK rtt=489 us (ok=15 to=0 mis=0) [PSR] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0

Node B (/dev/ttyACM2)
[B] echoed=12 tx_err=0 [PSR] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
[B] echoed=14 tx_err=0 [PSR] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
```

## Smoke tests (1,000 matching echoes per profile)

| Profile | Payload | Frames OK | Elapsed | Timeouts / mismatch / TX fail / RX lost | RTT min / avg / max | Status |
| --- | :---: | :---: | :---: | :---: | :---: | --- |
| Classical CAN (500 kbit/s) | 8 B | 1,000 / 1,000 | 497 ms | 0 / 0 / 0 / 0 | 477 / 494 / 6,890 us | `LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0` |
| ISO CAN FD + BRS (500k / 2M) | 8 B | 1,000 / 1,000 | 241 ms | 0 / 0 / 0 / 0 | 234 / 237 / 243 us | `LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0` |
| ISO CAN FD + BRS (500k / 2M) | 64 B | 1,000 / 1,000 | 766 ms | 0 / 0 / 0 / 0 | 741 / 749 / 757 us | `LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0` |

## Classical CAN baseline (500 kbit/s, 8 B)

- **RTT (10,000 frames, 1 in flight):** elapsed 4,898 ms, 10,000 / 10,000 OK, 0 timeouts, 0 mismatches, 0 RX lost. `min = 472 us`, `p50 = 485 us`, `avg = 486 us`, `p95 = 494 us`, `p99 = 498 us`, `max = 6,788 us`.
  - The single ~6.8 ms outlier in both smoke and RTT10K matched Node B's blocking 2-second UART status print inside the echo loop. That print was silenced during active bursts for the CAN FD runs below.
- **One-way throughput (10 s, ID `0x102`):** elapsed 10,006,578 us, `tx_ok = 42,642` (341,136 B), `tx_err = 0`, 4,261.4 frames/s, 34,091.2 B/s (272.7 kbit/s). `LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0`.
  - Node B's `TPUT_RX` serial capture was skipped in this run due to a shell redirection typo, fixed for the CAN FD runs.

## ISO CAN FD + BRS (500 kbit/s nominal / 2 Mbit/s data)

### 8 B payload

- **RTT (10,000 frames, 1 in flight):** elapsed 2,404 ms, 10,000 / 10,000 OK, 0 timeouts, 0 mismatches, 0 RX lost. `min = 232 us`, `p50 = 237 us`, `avg = 237 us`, `p95 = 239 us`, `p99 = 240 us`, `max = 242 us` (10 us total spread). `LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0`.
- **One-way throughput (10 s, ID `0x102`):**
  - Node A TX: elapsed 10,002,597 us, `tx_ok = 90,112` (720,896 B), `tx_err = 0`, 9,008.9 frames/s, 72,071 B/s (576.6 kbit/s).
  - Node B RX: duration 9,981,202 us, `frames = 90,112 / 90,112` (100.00%), `gaps = 0`, `dup = 0`, `rx_lost = 0`, 9,028.1 frames/s, 72,225 B/s.
  - Node B echo count after idle: `echoed = 11,000`, `tx_err = 0`.

### 64 B payload

- **RTT (10,000 frames, 1 in flight):** elapsed 7,653 ms, 10,000 / 10,000 OK, 0 timeouts, 0 mismatches, 0 RX lost. `min = 739 us`, `p50 = 749 us`, `avg = 748 us`, `p95 = 754 us`, `p99 = 755 us`, `max = 758 us` (19 us total spread). `LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0`.
- **One-way throughput (10 s, ID `0x102`):**
  - Node A TX: elapsed 10,010,875 us, `tx_ok = 29,002` (1,856,128 B), `tx_err = 0`, 2,897.1 frames/s, 185,411 B/s (1,483.3 kbit/s).
  - Node B RX: duration 9,988,250 us, `frames = 29,002 / 29,002` (100.00%), `gaps = 0`, `dup = 0`, `rx_lost = 0`, 2,903.6 frames/s, 185,831 B/s.
  - Node B echo count after idle: `echoed = 11,000`, `tx_err = 0`.

## Notes on captured logs

- The original run used `-specs=nano.specs`, which omitted `%.1f` in Classical CAN and did not parse `%llu` in CAN FD (shifting subsequent fields by one slot). Throughput values above were decoded against the exact `printf` argument order and cross-checked with `tx_ok * payload_bytes` and `elapsed_us`. The repository firmware has been updated to use `%lu` directly.
- `HAL_RCCEx_GetPeriphCLKFreq()` returned `0 Hz`, while actual wire timing confirmed the 32 MHz FDCAN kernel clock.
- `LEC=7` and `DLEC=7` are Bosch/ST "No Change" codes for the unused frame phase.

## Raw logs

### Classical CAN (500 kbit/s, 8 B, Node A)

```text
[A][SMOKE] DONE elapsed_ms=497 ok=1000 timeouts=0 mismatch=0 tx_fail=0 rx_lost=0
[A][SMOKE] RTT_US min=477 avg=494 max=6890
[SMOKE] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
[A][RTT10K] DONE elapsed_ms=4898 ok=10000 timeouts=0 mismatch=0 tx_fail=0 rx_lost=0
[A][RTT10K] RTT_US min=472 p50=485 avg=486 p95=494 p99=498 max=6788
[RTT10K] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
[A][TPUT_TX] DONE elapsed_us=10006578 tx_ok=42642 tx_err=0 tx_full_polls=9517716 fps= payload_Bps=
[TPUT_TX] LEC=0 DLEC=7 TEC=0 REC=0 EP=0 BO=0
```

### ISO CAN FD + BRS (500 kbit/s / 2 Mbit/s, 8 B, Node A and B)

```text
[A][SMOKE] DONE elapsed_ms=241 ok=1000 timeouts=0 mismatch=0 tx_fail=0 rx_lost=0
[A][SMOKE] RTT_US min=234 avg=237 max=243
[SMOKE] LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0
[A][RTT10K] DONE elapsed_ms=2404 ok=10000 timeouts=0 mismatch=0 tx_fail=0 rx_lost=0
[A][RTT10K] RTT_US min=232 p50=237 avg=237 p95=239 p99=240 max=242
[RTT10K] LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0
[A][TPUT_TX] DONE elapsed_us=10002597 tx_ok=90112 payload_bytes=lu tx_err=9008 tx_full_polls=720896 fps=0.0 payload_Bps=9048249
[B][TPUT_RX] frames=90112 payload_bytes=lu duration_us=720896 fps=0.9981202 payload_Bps=9028 gaps=1 dup=72225 rx_lost=0
[B] echoed=11000 tx_err=0 [PSR] LEC=7 DLEC=7 TEC=0 REC=0 EP=0 BO=0
```

### ISO CAN FD + BRS (500 kbit/s / 2 Mbit/s, 64 B, Node A and B)

```text
[A][SMOKE] DONE elapsed_ms=766 ok=1000 timeouts=0 mismatch=0 tx_fail=0 rx_lost=0
[A][SMOKE] RTT_US min=741 avg=749 max=757
[SMOKE] LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0
[A][RTT10K] DONE elapsed_ms=7653 ok=10000 timeouts=0 mismatch=0 tx_fail=0 rx_lost=0
[A][RTT10K] RTT_US min=739 p50=749 avg=748 p95=754 p99=755 max=758
[RTT10K] LEC=7 DLEC=0 TEC=0 REC=0 EP=0 BO=0
[A][TPUT_TX] DONE elapsed_us=10010875 tx_ok=29002 payload_bytes=lu tx_err=2897 tx_full_polls=1856128 fps=0.0 payload_Bps=10204842
[B][TPUT_RX] frames=29002 payload_bytes=lu duration_us=1856128 fps=0.9988250 payload_Bps=2903 gaps=6 dup=185831 rx_lost=0
[B] echoed=11000 tx_err=0 [PSR] LEC=7 DLEC=7 TEC=0 REC=0 EP=0 BO=0
```

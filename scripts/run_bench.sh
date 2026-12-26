#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 5 ]]; then
  cat <<'USAGE'
Usage:
  ./scripts/run_bench.sh <build_dir> <serial_a> <serial_b> <port_a> <port_b> [capture_secs]

Example:
  ./scripts/run_bench.sh firmware/build_bench_fd64 \
    004700433032511537333436 002B00243032511537333436 \
    /dev/ttyACM1 /dev/ttyACM2 26
USAGE
  exit 1
fi

BUILD_DIR="$1"
SERIAL_A="$2"
SERIAL_B="$3"
PORT_A="$4"
PORT_B="$5"
CAPTURE_SECS="${6:-26}"

LOG_A="$(mktemp /tmp/can_bench_a.XXXXXX.log)"
LOG_B="$(mktemp /tmp/can_bench_b.XXXXXX.log)"
trap 'rm -f "$LOG_A" "$LOG_B"' EXIT

stty -F "$PORT_A" 115200 raw -echo -echoe -echok
stty -F "$PORT_B" 115200 raw -echo -echoe -echok

echo "Flashing Node B (responder) serial=${SERIAL_B}..."
openocd -f interface/stlink.cfg -c "adapter serial ${SERIAL_B}" \
  -c "transport select hla_swd" -f target/stm32h7x.cfg \
  -c "gdb_port disabled; telnet_port disabled; tcl_port disabled" \
  -c "program ${BUILD_DIR}/can_bench_b.elf verify reset exit" >/dev/null 2>&1

timeout "${CAPTURE_SECS}s" cat "$PORT_A" > "$LOG_A" 2>&1 &
PA=$!
timeout "${CAPTURE_SECS}s" cat "$PORT_B" > "$LOG_B" 2>&1 &
PB=$!

sleep 0.5
echo "Flashing Node A (initiator) serial=${SERIAL_A}..."
openocd -f interface/stlink.cfg -c "adapter serial ${SERIAL_A}" \
  -c "transport select hla_swd" -f target/stm32h7x.cfg \
  -c "gdb_port disabled; telnet_port disabled; tcl_port disabled" \
  -c "program ${BUILD_DIR}/can_bench_a.elf verify reset exit" >/dev/null 2>&1

wait "$PA" || true
wait "$PB" || true

echo ""
echo "=== Node A (${PORT_A}) ==="
cat "$LOG_A"
echo ""
echo "=== Node B (${PORT_B}) ==="
cat "$LOG_B"

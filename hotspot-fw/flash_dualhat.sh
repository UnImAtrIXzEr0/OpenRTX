#!/bin/bash
# Flash an MMDVM_HS_Dual_Hat firmware image over the Pi's UART (GPIO 20/21 reset/boot0),
# the same way the MMDVM_HS Makefile (target mmdvm_hs_dual_hat) does it.
#   sudo ./flash_dualhat.sh mmdvm_hs_dual_hat_m17slicer65.bin
set -e
BIN=$1
[ -f "$BIN" ] || { echo "usage: sudo $0 <firmware.bin>"; exit 1; }
FLASH=$(command -v stm32flash || ls /usr/local/bin/stm32flash 2>/dev/null || true)
[ -n "$FLASH" ] || { echo "stm32flash not found (sudo apt install stm32flash)"; exit 1; }
echo "Stopping MMDVMHost..."
systemctl stop mmdvmhost.timer 2>/dev/null || true
systemctl stop mmdvmhost
sleep 2
echo "Flashing $BIN ..."
"$FLASH" -v -w "$BIN" -g 0x0 -R -i 20,-21,21:-20,21 /dev/ttyAMA0
sleep 2
echo "Starting MMDVMHost..."
systemctl start mmdvmhost
sleep 5
grep -i "description" /var/log/pi-star/MMDVM-$(date -u +%Y-%m-%d).log | tail -1

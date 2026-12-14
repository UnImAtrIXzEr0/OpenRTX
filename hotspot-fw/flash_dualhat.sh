#!/bin/bash
# Flash an MMDVM_HS_Dual_Hat firmware image over the Pi's UART (GPIO 20/21 reset/boot0),
# the same way the MMDVM_HS Makefile (target mmdvm_hs_dual_hat) does it.
#   sudo ./flash_dualhat.sh mmdvm_hs_dual_hat_m17slicer65.bin
BIN=$1
[ -f "$BIN" ] || { echo "usage: sudo $0 <firmware.bin>"; exit 1; }
FLASH=$(command -v stm32flash || ls /usr/local/bin/stm32flash 2>/dev/null)
[ -n "$FLASH" ] || { echo "stm32flash not found (sudo apt install stm32flash)"; exit 1; }

# Watchdogs (Pi-Star / WPSD) restart MMDVMHost: stop them first, restart them afterwards
WD=$(systemctl list-units --all --plain --no-legend '*watchdog*' 2>/dev/null | awk '$1 ~ /(pistar|wpsd).*\.(service|timer)$/ && $3=="active" {print $1}')
for u in $WD mmdvmhost.timer mmdvmhost.service; do systemctl stop "$u" 2>/dev/null; done
sleep 2
if pgrep -x MMDVMHost >/dev/null; then
    echo "MMDVMHost still running, stopping it..."
    pkill -x MMDVMHost; sleep 3
fi
if pgrep -x MMDVMHost >/dev/null; then
    echo "MMDVMHost does not stop - nothing flashed"; systemctl start $WD 2>/dev/null; exit 1
fi

echo "Flashing $BIN ..."
"$FLASH" -v -w "$BIN" -g 0x0 -R -i 20,-21,21:-20,21 /dev/ttyAMA0
RC=$?
sleep 2
echo "Starting MMDVMHost..."
systemctl start mmdvmhost
for u in $WD; do systemctl start "$u" 2>/dev/null; done
[ $RC -eq 0 ] || { echo "stm32flash FAILED (rc $RC)"; exit $RC; }
sleep 6
grep -i "description" /var/log/pi-star/MMDVM-$(date -u +%Y-%m-%d).log | tail -1

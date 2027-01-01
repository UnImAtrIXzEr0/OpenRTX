#!/bin/bash
# Flash MMDVM_HS 1.6.6 (M17 slicer 71, no 4FSK AFC) on the MMDVM_HS_Dual_Hat hotspot.
#   bash flash_afcaus.sh check          look only, nothing is stopped or written
#   sudo bash flash_afcaus.sh flash     write the image with no 4FSK AFC
#   sudo bash flash_afcaus.sh restore   write the image in use since 27 Dec 2026 (AFC for all 4FSK modes) back
# Refuses to run unless the log shows an MMDVM_HS_Dual_Hat with 14.7456 MHz.
cd "$(dirname "$0")" || exit 1
NEW=mmdvm_hs_dual_hat_v166_m17s71.bin; NEW_MD5=49ba3bdf34d182f7a15727bfeca345b8
OLD=mmdvm_hs_dual_hat_v166_m17s71afc.bin; OLD_MD5=8e9da0ea487bf69742b7830514192af5
CONF=${CONF:-/etc/mmdvmhost}; LOGS=${LOGS:-/var/log/pi-star}
die() { echo "STOP: $*. Nothing written."; exit 1; }
desc() { ls -1 "$LOGS"/MMDVM-*.log 2>/dev/null | sort | xargs -r grep -hi "description:" | tail -1; }

case "${1:-check}" in
	check|flash) IMG=$NEW; MD5=$NEW_MD5 ;;
	restore)     IMG=$OLD; MD5=$OLD_MD5 ;;
	*) echo "usage: $0 check|flash|restore"; exit 1 ;;
esac

D=$(desc)
echo "Host:  $(hostname)"
echo "Modem: ${D:-no description line in $LOGS}"
if [ "${1:-check}" = restore ] && [ "${FORCE:-}" = 1 ]; then
	echo "FORCE=1: board check skipped"
else
	case "$D" in
		*MMDVM_HS_Dual_Hat*14.7456MHz*) ;;
		*) die "the log does not show an MMDVM_HS_Dual_Hat with 14.7456 MHz (wrong device, or MMDVMHost not started)" ;;
	esac
fi
PORT=$(awk -F= '/^\[Modem\]/{m=1;next} /^\[/{m=0} m && $1=="UARTPort"{gsub(/[ \r]/,"",$2); print $2; exit}' "$CONF")
[ "$PORT" = /dev/ttyAMA0 ] || die "modem port is '${PORT}', expected /dev/ttyAMA0"
[ -f "$IMG" ] || die "$IMG is missing next to this script"
echo "$MD5  $IMG" | md5sum -c - || die "checksum of $IMG is wrong"
FLASH=$(command -v stm32flash) || die "stm32flash is not installed (sudo apt install stm32flash)"
[ "${1:-check}" = check ] && { echo "OK: ready to flash. Nothing changed."; exit 0; }
[ "$(id -u)" -eq 0 ] || die "run with sudo"

# Watchdogs (Pi-Star / WPSD) restart MMDVMHost: stop them first, restart them afterwards
WD=$(systemctl list-units --all --plain --no-legend '*watchdog*' 2>/dev/null | awk '$1 ~ /(pistar|wpsd).*\.(service|timer)$/ && $3=="active" {print $1}')
back() { systemctl start mmdvmhost; for u in $WD; do systemctl start "$u" 2>/dev/null; done; }
trap back EXIT
for u in $WD mmdvmhost.timer mmdvmhost.service; do systemctl stop "$u" 2>/dev/null; done
sleep 2
pgrep -x MMDVMHost >/dev/null && { pkill -x MMDVMHost; sleep 3; }
pgrep -x MMDVMHost >/dev/null && die "MMDVMHost does not stop"

echo "Writing $IMG, do not switch off ..."
"$FLASH" -v -w "$IMG" -g 0x0 -R -i 20,-21,21:-20,21 "$PORT"; RC=$?
sleep 2
if [ $RC -ne 0 ]; then
	echo "stm32flash FAILED (rc $RC). Run the same command again, or go back with:"
	echo "  sudo FORCE=1 bash $0 restore"
	exit $RC
fi
trap - EXIT; back
sleep 8
echo "Now running: $(desc)"

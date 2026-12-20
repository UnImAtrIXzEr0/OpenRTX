#!/bin/bash
# SPDX-FileCopyrightText: 2026 DB2OE
# SPDX-License-Identifier: GPL-2.0-or-later
#
# m17-srccall: show the real M17 sender on radios behind a WPSD hotspot.
#
# MMDVMHost replaces the source callsign of reflector traffic with the
# hotspot callsign before sending it on RF, so radios only ever see the
# hotspot. This builds MMDVMHost (M17-Project v1.0, the source WPSD's
# binaries are built from) with a small patch that keeps the original
# sender as M17 extended callsign META data (callsign 1 = sender,
# callsign 2 = reflector/destination). If the stream carries META text or
# GPS of its own, both are sent in turn (one LSF cycle each).
#
# A systemd path unit watches /usr/local/bin/MMDVMHost: when a WPSD update
# replaces it, the update's binary is kept in /opt/m17-srccall/backup and
# the patched one is put back. Run "install" again to rebuild from the
# latest source, "uninstall" to go back to the WPSD binary.
#
# Usage: sudo bash m17-srccall.sh install|uninstall|status

set -euo pipefail

BASE=${M17SRC_BASE:-/opt/m17-srccall}
BIN=${M17SRC_BIN:-/usr/local/bin/MMDVMHost}
work=""
SRC_REPO=https://github.com/M17-Project/MMDVMHost.git
SRC_REF=v1.0
WIRINGPI_REF=3.20
UNIT=m17-srccall

log() { echo "m17-srccall: $*"; logger -t m17-srccall -- "$*" 2>/dev/null || true; }
die() { log "ERROR: $*"; exit 1; }

[ "$(id -u)" -eq 0 ] || die "run with sudo"

fs_rw() { command -v rpi-rw >/dev/null 2>&1 && rpi-rw || true; }

restart_host() {
	if systemctl list-unit-files mmdvmhost.service >/dev/null 2>&1; then
		systemctl restart mmdvmhost.service || log "could not restart mmdvmhost.service"
	else
		log "mmdvmhost.service not found, restart MMDVMHost yourself (or reboot)"
	fi
}

# Put the patched binary in place if a WPSD update replaced it
guard() {
	[ -x "$BASE/MMDVMHost" ] || exit 0
	if [ -f "$BIN" ] && cmp -s "$BIN" "$BASE/MMDVMHost"; then
		exit 0
	fi
	fs_rw
	mkdir -p "$BASE/backup"
	# On (re)install $BIN is either the original (saved by install) or an
	# older patched build: only back up binaries a WPSD update put there
	if [ "${1:-}" != "install" ] && [ -f "$BIN" ]; then
		cp -p "$BIN" "$BASE/backup/MMDVMHost.wpsd-$(date +%Y%m%d-%H%M%S)"
		ls -1t "$BASE"/backup/MMDVMHost.wpsd-* | tail -n +4 | xargs -r rm -f
	fi
	cp "$BASE/MMDVMHost" "$BIN.m17-srccall.tmp"
	chmod 755 "$BIN.m17-srccall.tmp"
	mv -f "$BIN.m17-srccall.tmp" "$BIN"
	if [ "${1:-}" = "install" ]; then
		log "patched MMDVMHost installed"
	else
		log "patched MMDVMHost put back after an update (WPSD binary saved in $BASE/backup)"
	fi
	restart_host
}

display_type() {
	local ini=/etc/mmdvmhost
	[ -f "$ini" ] || { echo None; return; }
	awk -F= '/^\[General\]/{g=1;next} /^\[/{g=0} g && $1=="Display"{gsub(/[ \r]/,"",$2); print $2; exit}' "$ini"
}

write_patch() {
	cat > "$1" <<'PATCH'
diff --git a/M17Control.cpp b/M17Control.cpp
index d5cf6da..e9bdb5d 100644
--- a/M17Control.cpp
+++ b/M17Control.cpp
@@ -85,6 +85,7 @@ m_rfCollectingLSF(),
 m_rfCollectedLSF(),
 m_rfLSFn(0U),
 m_netLSF(),
+m_netMetaCallsign(false),
 m_netLSFn(0U),
 m_rfTextBits(0x00U),
 m_netTextBits(0x00U),
@@ -679,6 +680,8 @@ void CM17Control::writeNetwork()
 
 		m_netLSF.setSource(m_callsign);
 		m_netLSF.setCAN(m_can);
+		m_netMetaCallsign = false;
+		addNetSourceMeta();
 
 		unsigned char dataType = m_netLSF.getDataType();
 		switch (dataType) {
@@ -739,6 +742,7 @@ void CM17Control::writeNetwork()
 
 			m_netLSF.setSource(m_callsign);
 			m_netLSF.setCAN(m_can);
+			addNetSourceMeta();
 
 			unsigned char encryptionType    = m_netLSF.getEncryptionType();
 			unsigned char encryptionSubType = m_netLSF.getEncryptionSubType();
@@ -1127,6 +1131,42 @@ void CM17Control::encodeEOTFrame(unsigned char* data) const
 		CSync::addM17EOTSync(data + 2U + i);
 }
 
+void CM17Control::addNetSourceMeta()
+{
+	// The source field now holds our callsign, so keep the original source
+	// on RF as extended callsign META data (callsign 1 = originator,
+	// callsign 2 = destination/reflector), as createRFLSF() does for RF
+	// repeats. If the stream carries META text or GPS of its own, send it and
+	// the callsigns in turn, one LSF cycle (six frames) each.
+	if (m_netLSF.getEncryptionType() != M17_ENCRYPTION_TYPE_NONE)
+		return;
+
+	unsigned char subType = m_netLSF.getEncryptionSubType();
+	if (subType == M17_ENCRYPTION_SUB_TYPE_CALLSIGNS)
+		return;
+
+	unsigned char meta[M17_META_LENGTH_BYTES];
+	m_netLSF.getMeta(meta);
+
+	bool empty = (subType == M17_ENCRYPTION_SUB_TYPE_TEXT);
+	for (unsigned int i = 0U; empty && (i < M17_META_LENGTH_BYTES); i++) {
+		if (meta[i] != 0x00U)
+			empty = false;
+	}
+
+	// Alternate with the sender's own META data
+	m_netMetaCallsign = !m_netMetaCallsign;
+	if (!empty && !m_netMetaCallsign)
+		return;
+
+	::memset(meta, 0x00U, M17_META_LENGTH_BYTES);
+	CM17Utils::encodeCallsign(m_source, meta + 0U);
+	CM17Utils::encodeCallsign(m_dest,   meta + 6U);
+
+	m_netLSF.setEncryptionSubType(M17_ENCRYPTION_SUB_TYPE_CALLSIGNS);
+	m_netLSF.setMeta(meta);
+}
+
 void CM17Control::createRFLSF(bool addCallsign)
 {
 	m_rfCurrentRFLSF = m_rfCurrentNetLSF;
diff --git a/M17Control.h b/M17Control.h
index 2875cfe..e6da247 100644
--- a/M17Control.h
+++ b/M17Control.h
@@ -75,6 +75,7 @@ private:
 	CM17LSF                    m_rfCollectedLSF;
 	unsigned int               m_rfLSFn;
 	CM17LSF                    m_netLSF;
+	bool                       m_netMetaCallsign;
 	unsigned int               m_netLSFn;
 	unsigned char              m_rfTextBits;
 	unsigned char              m_netTextBits;
@@ -118,6 +119,7 @@ private:
 	bool checkCallsign(const std::string& source) const;
 
 	void createRFLSF(bool addCallsign);
+	void addNetSourceMeta();
 
 	void writeEndRF();
 	void writeEndNet();
PATCH
}

do_install() {
	fs_rw
	log "installing build tools"
	apt-get update -qq
	DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
		build-essential git ca-certificates libsamplerate0-dev >/dev/null

	work=$(mktemp -d /tmp/m17-srccall.XXXXXX)
	trap '[ -n "$work" ] && rm -rf "$work"' EXIT

	log "fetching MMDVMHost $SRC_REF"
	git clone -q --depth 1 -b "$SRC_REF" "$SRC_REPO" "$work/MMDVMHost"
	write_patch "$work/m17-srccall.patch"
	git -C "$work/MMDVMHost" apply "$work/m17-srccall.patch" \
		|| die "patch does not apply to MMDVMHost $SRC_REF any more"

	local display jobs cflags libs mk
	display=$(display_type)
	jobs=$(nproc)
	cflags="-O3 -Wall -std=c++0x -pthread -DHAVE_LOG_H -DHAS_SRC -I/usr/local/include"
	libs="-lpthread -lutil -lsamplerate"
	mk=Makefile

	case "$display" in
	OLED|HD44780|PCF8574)
		# Same display support as WPSD's own build (Makefile.WPSD)
		log "display $display: building WiringPi and ArduiPi_OLED as WPSD does"
		git clone -q --depth 1 -b "$WIRINGPI_REF" https://github.com/WiringPi/WiringPi.git "$work/WiringPi"
		(cd "$work/WiringPi/wiringPi" && make -j"$jobs" >/dev/null && make install >/dev/null)
		(cd "$work/WiringPi/devLib" && make -j"$jobs" >/dev/null && make install >/dev/null)
		git clone -q --depth 1 --filter=blob:none --sparse \
			https://github.com/M17-Project/WPSD_CustomBinaries-Source.git "$work/wpsd-src"
		git -C "$work/wpsd-src" sparse-checkout set ArduiPi_OLED
		(cd "$work/wpsd-src/ArduiPi_OLED" && make >/dev/null && make install >/dev/null)
		ldconfig
		sed -e 's/ OLED\.o / HD44780.o OLED.o /' "$work/MMDVMHost/Makefile.Pi.OLED" \
			> "$work/MMDVMHost/Makefile.m17-srccall"
		mk=Makefile.m17-srccall
		cflags="$cflags -DOLED -DHD44780 -DPCF8574_DISPLAY -DREMOTE_COMMAND_NO_LOG"
		libs="-lwiringPi -lwiringPiDev -lArduiPi_OLED $libs"
		;;
	*)
		log "display ${display:-None}: standard build (Nextion/TFT/LCDproc included)"
		;;
	esac

	log "building MMDVMHost (takes a few minutes on a Pi Zero)"
	make -C "$work/MMDVMHost" -f "$mk" -j"$jobs" CFLAGS="$cflags" LIBS="$libs" MMDVMHost \
		> "$work/build.log" 2>&1 || { tail -20 "$work/build.log"; die "build failed"; }

	mkdir -p "$BASE/backup"
	install -m 755 "$work/MMDVMHost/MMDVMHost" "$BASE/MMDVMHost"
	if [ -f "$BIN" ] && ! [ -f "$BASE/backup/MMDVMHost.original" ]; then
		cp -p "$BIN" "$BASE/backup/MMDVMHost.original"
	fi
	install -m 755 "$0" "$BASE/m17-srccall.sh" 2>/dev/null || true

	cat > /etc/systemd/system/$UNIT.service <<EOF
[Unit]
Description=Keep the M17 sender patch in MMDVMHost after WPSD updates

[Service]
Type=oneshot
ExecStart=/bin/bash $BASE/m17-srccall.sh guard

[Install]
WantedBy=multi-user.target
EOF
	cat > /etc/systemd/system/$UNIT.path <<EOF
[Unit]
Description=Watch MMDVMHost for WPSD updates (m17-srccall)

[Path]
PathChanged=$BIN
Unit=$UNIT.service

[Install]
WantedBy=multi-user.target
EOF
	systemctl daemon-reload || log "systemctl daemon-reload failed"
	# The path unit catches updates, the service also checks once per boot
	systemctl enable --now $UNIT.path >/dev/null 2>&1 || log "could not enable $UNIT.path"
	systemctl enable $UNIT.service >/dev/null 2>&1 || log "could not enable $UNIT.service"

	guard_now
	log "done. Original WPSD binary: $BASE/backup/MMDVMHost.original"
}

guard_now() { ( guard install ) || true; }

do_uninstall() {
	fs_rw
	systemctl disable --now $UNIT.path >/dev/null 2>&1 || true
	systemctl disable $UNIT.service >/dev/null 2>&1 || true
	rm -f /etc/systemd/system/$UNIT.path /etc/systemd/system/$UNIT.service
	systemctl daemon-reload || log "systemctl daemon-reload failed"
	local orig
	orig=$(ls -1t "$BASE"/backup/MMDVMHost.wpsd-* 2>/dev/null | head -1 || true)
	[ -n "$orig" ] || orig="$BASE/backup/MMDVMHost.original"
	if [ -f "$orig" ]; then
		cp "$orig" "$BIN.m17-srccall.tmp" && chmod 755 "$BIN.m17-srccall.tmp"
		mv -f "$BIN.m17-srccall.tmp" "$BIN"
		log "restored $orig"
		restart_host
	else
		log "no saved WPSD binary found, run the WPSD update to get it back"
	fi
	rm -f "$BASE/MMDVMHost"
	log "removed (backups kept in $BASE/backup)"
}

do_status() {
	if [ -x "$BASE/MMDVMHost" ] && cmp -s "$BIN" "$BASE/MMDVMHost"; then
		echo "patched MMDVMHost active"
	elif [ -x "$BASE/MMDVMHost" ]; then
		echo "installed, but $BIN is not the patched binary (guard runs on next change/boot)"
	else
		echo "not installed"
	fi
	systemctl is-enabled $UNIT.path 2>/dev/null | sed 's/^/watcher: /' || true
	"$BIN" -v 2>/dev/null | head -1 || true
}

case "${1:-}" in
	install)   do_install ;;
	uninstall) do_uninstall ;;
	guard)     guard ;;
	status)    do_status ;;
	*) echo "usage: sudo bash $0 install|uninstall|status"; exit 1 ;;
esac

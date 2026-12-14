# MMDVM_HS_Dual_Hat test firmware: M17 slicer threshold

Test-only builds for an MMDVM_HS_Dual_Hat (14.7456 MHz TCXO), to find out whether the
fixed 4FSK slicer threshold for M17 (`ADF7021_SLICER_TH_M17`, marked "Test" upstream)
limits M17 receive BER.

* Source: https://github.com/g4klx/MMDVM_HS master 29ef194 (v1.6.5 20261203,
  Lights + ModeOffsets), `configs/MMDVM_HS_Dual_Hat.h`, arm-none-eabi-gcc 13.2.
* The only change between the images: `ADF7021_SLICER_TH_M17` = 59 (upstream value,
  control), 65, 71, 77.
* Flash: `sudo ./flash_dualhat.sh <image>.bin` (stm32flash over /dev/ttyAMA0, GPIO 20/21,
  as the MMDVM_HS Makefile target `mmdvm_hs_dual_hat`).
* Roll back with the hotspot dashboard's modem firmware update.

Not for general use; this branch only carries the files.

Round 2 (fine tuning around the best result, 71):
* `m17slicer68`, `m17slicer74`: slicer threshold 68 / 74, post demodulator bandwidth unchanged (7).
* `m17s71pbw5`, `m17s71pbw10`: slicer 71 with `ADF7021_POST_BW_M17` 5 / 10 (upstream 7, also marked "Test").

Round 3 (all with slicer 71):
* `m17s71afc`: `ADF7021_ENABLE_4FSK_AFC` (AFC for DMR, YSF, P25, NXDN and M17; upstream calls it experimental).
* `m17s71lin`: `AD7021_GAIN_AUTO_LIN` (AGC with high LNA linearity) instead of `AD7021_GAIN_AUTO`.
* `m17s71afclin`: both.

Round 4 (control):
* `m17s59afclin`: upstream slicer 59 with AFC and linear AGC, to see what the slicer change adds on top of AFC.

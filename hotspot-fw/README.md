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

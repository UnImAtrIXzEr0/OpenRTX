# MMDVM_HS 1.6.6 for the MMDVM_HS_Dual_Hat without 4FSK AFC

* Source: https://github.com/juribeparada/MMDVM_HS `3a3a60d` + `m17s71-ADF7021.patch`,
  `configs/MMDVM_HS_Dual_Hat.h`, `make hs`, Arm GNU Toolchain 14.2.Rel1.
* `v166_m17s71`: M17 slicer threshold 71 is the only change to upstream. The AFC is off for
  DMR, YSF, P25, NXDN and M17. D-Star and POCSAG keep their upstream setting.
* `v166_m17s71afc`: the previous image (4FSK AFC on), for the way back.
* `flash_afcaus.sh check|flash|restore`, run on the hotspot.

Test firmware, not for general use.

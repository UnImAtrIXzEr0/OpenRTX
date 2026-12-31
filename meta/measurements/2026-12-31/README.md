# Bench measurements, 31 December 2026

One Retevis RT3S and one TYT MD-380 (UHF, without hardware modification), measured before and after
the transmitter changes of 1.0.0-beta.6.

## Read this first

- **One radio of each type.** Other units can differ, above all in frequency and power.
- **Test builds were measured, not the published beta.6 files.** RT3S: test build `9b0cfaf2` (source
  `3759aec`). MD-380: test build `b818737d` (source `ecd1019`). The radio code is the same as in the
  tag `v1.0.0-beta.6`.
- **The exact carrier frequency comes from calibrating these two radios**, not from the firmware.
  Installing beta.6 does not correct the frequency of your radio.
- **The limits are yardsticks.** EN 300 086 applies to land mobile radio, not to amateur radio.
- **No calibrated laboratory equipment.** The uncertainties below are estimates.

## Setup

The radio feeds a LibreSDR through 60 dB of attenuation. A GPS-disciplined 10 MHz oscillator on the
second input is the frequency reference; the clock error of the SDR (3.2 ppm) is removed.
Harmonics were read with a tinySA Ultra behind the same 60 dB. Up to 1 W the radio was keyed over
USB, at 2.5 and 5 W with the PTT key.

| Quantity | Estimated uncertainty |
| --- | --- |
| Carrier frequency | a few Hz; repeated readings spread by 0.2 to 7.6 Hz |
| FM deviation | about 1 %, depends on the audio filter of the evaluation |
| Power | about ±1 dB. All values are relative to the 1 W step of the RT3S, 1.02 W on 22 Dec |
| Harmonics | several dB, the attenuators are not calibrated per frequency |
| M17 symbol error (EVM) | includes the error of the receiver |

## FM deviation

![Highest peak deviation of both radios before and after, against 2.5 and 5 kHz](02-fm-deviation.png)

Two tones, loud enough to drive the limiter. Highest peak in Hz, the higher of two runs where there
were two:

| Channel, tone | RT3S 435 MHz before | after | RT3S 145 MHz after | MD-380 before | after |
| --- | ---: | ---: | ---: | ---: | ---: |
| 12.5 kHz, none | 2403 | 2478 | 2442 | 2252 | 2446 |
| 12.5 kHz, 67.0 Hz | **2781** | 2482 | 2453 | **2544** | 2476 |
| 12.5 kHz, 254.1 Hz | – | 2466 | 2439 | – | 2397 |
| 25 kHz, none | 4968 | 4958 | 4956 | 4172 | 4968 |
| 25 kHz, 67.0 Hz | **5662** | 4996 | 4966 | 4776 | 4955 |
| 25 kHz, 254.1 Hz | – | 4952 | 4932 | – | 4843 |

Bold: above 2.5 or 5 kHz. With another audio filter one RT3S value read 5011 instead of 4996 Hz, so
the values just below the limit are at the limit.

Speech into the microphone of the MD-380 at 5 W: at most 2285 Hz on a 12.5 kHz channel, on a 25 kHz
channel 3888 Hz normal and 5074 Hz very loud. The last one was a single peak above 5 kHz of 0.03 ms.

## Start of a transmission, MD-380

![Power and carrier error in the first 20 ms, before and after](03-md380-tx-start.png)

| Plain carrier, 1 W | within 500 Hz | within 200 Hz | adjacent channel |
| --- | --- | --- | --- |
| before (`01da16ad`) | after 7.3 ms | after 9.6 ms | −17.5 dB |
| after, 3 transmissions | at once | after 0.6 to 0.7 ms | −60.8 to −62.3 dB |

All twelve starts, at 430.1 to 439.9 MHz and with a repeater shift of 0 and ±7.6 MHz, stayed within
272 Hz. The cause was the synthesizer: it sweeps down to the transmit frequency from about 17 MHz
above and then rings for about 10 ms. The firmware now waits for that (25 ms simplex, 30 ms with
+7.6 MHz shift) before it raises the power.

![Sweep of the synthesizer to the transmit frequency](04-md380-pll-sweep.png)

**Not solved:** with the PTT key and speech in FM the carrier starts about 1.1 kHz low on a 12.5 kHz
channel and 2.5 kHz low on a 25 kHz channel, and settles within about 20 ms. It grows with the
deviation setting and does not appear in M17, so the opening of the microphone path is the likely
cause. This is not proven. The adjacent channel stayed at −58 dB or lower.

## Drift during a transmission, RT3S

![Carrier frequency over 3.5 seconds, before and after](05-rt3s-drift.png)

The carrier used to start high and settle with a time constant of 0.7 s. The firmware now corrects
against it in steps. Over the first 3.5 s the carrier moves by 37 Hz at 435 MHz (before 149 Hz) and
15 Hz at 145 MHz (before 31 Hz).

At the end of a transmission (1 W, FM) the adjacent channel fell from −32.7 to −51.9 dB at 435 MHz
and from −40.4 to −54.6 dB at 145 MHz.

## Carrier frequency after calibration

![Carrier error of both radios before and after calibration](01-carrier-frequency.png)

The RT3S was set with a trim of 1, the MD-380 with 71 (qRTX or USB setting `ref_trim`). Temperature
matters more than what is left: the same RT3S read −0.5 Hz warm, +62 Hz just switched on at 25 °C,
and +6 to +20 Hz later. Independent of the trim, the firmware now keeps the carrier of the MD-380
in place when CTCSS is on: 4 to 7 Hz of difference, before 126 Hz.

## Output power

![Measured power against the menu value](06-output-power.png)

| Step | RT3S 435 MHz | RT3S 145 MHz | MD-380 435 MHz |
| --- | ---: | ---: | ---: |
| 0.1 W | 0.09 W | 0.10 W | 0.08 W |
| 1 W | 1.02 W | 1.02 W | 1.00 W |
| 2.5 W | 2.57 W | 2.55 W | 2.35 W |
| 5 W | 5.08 W | 4.87 W | 4.83 W |

## Harmonics

![Harmonics against the limit of EN 301 783 and a stricter guide value](07-harmonics.png)

**Weak point of the RT3S on 2 m:** the second harmonic (290 MHz) is −18.7 dBm at 0.1 W and 1 W and
−22.7 dBm at 2.5 W. That meets EN 301 783 (−13 dBm) but misses the guide value of the German BNetzA
order 33/2007 (60 dB below the carrier or −36 dBm) by 17, 11 and 3 dB. Whether that order still
applies was not checked. The third harmonic misses it by about 1 dB at 1 W. Beta.6 does not change
this. A low-pass filter for 2 m helps. On 435 MHz both radios meet both values.

## M17

![M17 eye diagrams of both radios](08-m17-eye.png)

Symbol error (EVM): RT3S 3.7 % at 435 MHz and 4.2 % at 145 MHz, MD-380 6.3 % (test signal). Speech on
the MD-380 at 5 W: no bad frame in 9.3 s. Beta.6 did not set out to improve this; before, the values
were 4.1, 4.5 and 6.3 %.

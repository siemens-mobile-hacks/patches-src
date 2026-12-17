# CX75 Helix decoder

Replaces the Epson SACC MP3/AAC chip of the Siemens CX75 with the Helix decoder: MP3, AAC-LC, HE-AAC v1 and v2.

| Patch | Decoding |
|---|---|
| `cx75_helix_decoder_dsp_CX75v13`, `_CX75v25` | Helix on the ARM; filter banks, dequantization and SBR on the DSP |
| `cx75_helix_decoder_CX75v13`, `_CX75v25` | everything on the ARM |

## Load of the ARM

| Stream | ARM only | DSP | Gain |
|---|---|---|---|
| MP3 128 kbit/s | 25.8 % | 8.0 % | ×3.23 |
| MP3 320 kbit/s | 28.2 % | 10.7 % | ×2.64 |
| AAC-LC 128 kbit/s | 26.0 % | 14.8 % | ×1.76 |
| HE-AAC v1 48 kbit/s | 64.9 % | 27.7 % | ×2.34 |
| HE-AAC v1 48 kbit/s, mono output | 56.9 % | 27.7 % | ×2.05 |
| HE-AAC v2 32 kbit/s | 83.1 % | 36.1 % | ×2.30 |
| HE-AAC v2 32 kbit/s, mono output | 31.9 % | 26.1 % | ×1.22 |

Measured on a CX75 at 104 MHz with [`../helix_bench`](../helix_bench): 44.1 kHz stereo streams of 12 s, decoding plus the DSP commands of the player.

## Build

```sh
cmake -B build && cmake --build build
```

Needs `teak-assembler` a0c20ba or newer from [teakra](https://github.com/siemens-mobile-hacks/teakra) and the fullflashes in `../../elfloader3/ff/`.

## Limitations

- Mask ROM 0605 is untested: no phone or dump was available, its free data memory is assumed to be that of 0602.
- Mono streams and HE-AAC v2: the synthesis filter bank of the SBR and the decorrelator and mixing of parametric stereo go to the DSP, the rest stays on the ARM.

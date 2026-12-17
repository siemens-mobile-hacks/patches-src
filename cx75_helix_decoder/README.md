# CX75 Helix decoder

Replaces the Epson SACC MP3/AAC chip of the Siemens CX75 with the Helix decoder: MP3, AAC-LC, HE-AAC v1 and v2.

| Patch | Decoding |
|---|---|
| `cx75_helix_decoder_dsp_CX75v13`, `_CX75v25` | Helix on the ARM; filter banks, dequantization and SBR on the DSP |
| `cx75_helix_decoder_CX75v13`, `_CX75v25` | everything on the ARM |

## Load of the ARM

| Stream | ARM only | DSP | Gain |
|---|---|---|---|
| MP3 128 kbit/s | 25.8 % | 10.6 % | ×2.43 |
| MP3 320 kbit/s | 28.1 % | 13.2 % | ×2.13 |
| AAC-LC 128 kbit/s | 25.8 % | 19.6 % | ×1.32 |
| HE-AAC v1 48 kbit/s | 65.3 % | 37.2 % | ×1.76 |
| HE-AAC v1 48 kbit/s, mono output | 57.1 % | 36.3 % | ×1.57 |
| HE-AAC v2 32 kbit/s | 82.6 % | 85.1 % | ×0.97 |

Measured on a CX75 at 104 MHz with [`../helix_bench`](../helix_bench): 44.1 kHz stereo streams of 12 s, decoding plus the DSP commands of the player.

## Build

```sh
cmake -B build && cmake --build build
```

Needs `teak-assembler` a0c20ba or newer from [teakra](https://github.com/siemens-mobile-hacks/teakra) and the fullflashes in `../../elfloader3/ff/`.

## Limitations

- Mask ROM 0605 is untested: no phone or dump was available, its free data memory is assumed to be that of 0602.
- HE-AAC v2 stays on the ARM: its core is mono, and only channel pairs go to the DSP.

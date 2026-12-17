# CX75 Helix decoder

Replaces the Epson SACC MP3/AAC chip of the Siemens CX75 with the Helix decoder: MP3, AAC-LC, HE-AAC v1 and v2.

| Patch | Decoding |
|---|---|
| `cx75_helix_decoder_dsp_CX75v13`, `_CX75v25` | Helix on the ARM; filter banks, dequantization and SBR on the DSP |
| `cx75_helix_decoder_CX75v13`, `_CX75v25` | everything on the ARM |

## Build

```sh
cmake -B build && cmake --build build
```

Needs `teak-assembler` a0c20ba or newer from [teakra](https://github.com/siemens-mobile-hacks/teakra) and the fullflashes in `../../elfloader3/ff/`.

## Limitations

- Mask ROM 0605 is untested: no phone or dump was available, its free data memory is assumed to be that of 0602.
- HE-AAC v2 and mono HE-AAC keep the SBR on the ARM.
- HE-AAC v2 was not tested.

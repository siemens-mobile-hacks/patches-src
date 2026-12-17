# CX75 Helix decoder

Software MP3 and AAC (LC, HE-AAC) decoder for the Siemens CX75 in place of its Epson SACC chip, based on Helix.
The music player keeps working as before: the patch takes the jobs of the SDD SACC driver and plays the PCM through the DSP PCM player.

## Variants

| Patch | Decoding |
|---|---|
| `cx75_helix_decoder_dsp_CX75v13/25` | Helix on the ARM, filter banks, dequantization and SBR on the DSP |
| `cx75_helix_decoder_CX75v13/25` | everything on the ARM |

Load of the ARM on a CX75 at 104 MHz, with the DSP / without:

| Stream | With DSP | ARM only |
|---|---|---|
| MP3 128 kbit/s | 7.4 % | 25.9 % |
| HE-AAC stereo | 27.5 % | 66.0 % |

Measured on a CX75 with a bench that decodes on the phone, before the core was loaded at run time.
The DSP variant falls back to the ARM when the DSP does not take a stream, for example a DSP mask ROM that it does not know.

## Build

```sh
cmake -B build && cmake --build build
```

Needs the ARM toolchain and `elf2vkp` of the patches repository, `teak-assembler` from [teakra](https://github.com/siemens-mobile-hacks/teakra) (labels and expressions, a0c20ba or newer) and the fullflashes in `../../elfloader3/ff/`.

## DSP side

The CX75 DSP is a TeakLite with a mask ROM (0602 or 0605) and a user ROM that the firmware loads at boot.
The patch changes nothing at boot. When a stream starts, `dsp/link.c` writes the core (`dsp/asm/core.asm`) into free program memory with the runtime commands of the mask ROM and hooks it into the idle loop and into runtime command 49; when the stream ends, it takes the hooks out.

| Path | Contents |
|---|---|
| `dsp/asm/` | DSP programs, see the header of each file |
| `dsp/*_map.h` | data memory of the DSP, shared by the programs and the ARM |
| `dsp/link.c` | runtime commands, loading of the core and of the codecs |
| `dsp/mp3.c`, `aac.c`, `sbr.c` | the codecs on the ARM side, operations for Helix |
| `sacc_dsp.c` | the player with the DSP |
| `tools/build_dsp.py` | assembles `dsp/asm` for both mask ROMs |

A codec is one program for the regions A, B and C of `dsp/asm/layout.inc` with its tables; overlays replace B and C between two jobs.
The DSP programs run under both mask ROMs, but only 0602 is tested: the free data memory of 0605 is taken to be the same and no 0605 phone or dump was available.

Helix hands the work to the DSP through its offload API (`mp3dsp.h`, `aacdsp.h` of `../lib/codec-helix`, flags `HELIX_MP3_DSP` and `HELIX_AAC_DSP`).

## Testing

The patch was tested on the pmb887x emulator (MP3 at 320 kbit/s and 22.05 kHz mono, stereo channel order, AAC-LC, HE-AAC v1, both firmware versions, both variants) and with a load bench on a CX75; these tools and the test streams use paths of the developer's machine and are not in the repository.
HE-AAC v2 (parametric stereo) is built in but was not tested: no such stream was at hand.

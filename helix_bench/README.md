# Helix bench

Load of the ARM and output of the DSP for the decoders of [`../cx75_helix_decoder`](../cx75_helix_decoder) on a CX75, built from the same sources.
The DSP runs the mask ROM with `harness.asm` in place of the firmware's user ROM, so the commands go through the pipe interrupt as in the firmware.

```sh
./make_streams.sh SOURCE                                # data/: 12 s of SOURCE as MP3, AAC-LC, HE-AAC v1 and v2
cmake -B build -DBOARD=siemens-cx75 && cmake --build build
../../pmb887x-emu/bsp/boot.sh build/app.bin             # on the phone
./run_emu.sh                                            # on the emulator, whose timing is not the phone's
```

Needs a pmb887x-emu checkout next to `patches-src`, and ffmpeg, lame and libfdk-aac for the streams.

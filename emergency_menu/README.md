# Emergency recovery — SG2 bootcore

An emergency recovery for BenQ-Siemens phones with the SG2 bootcore: EL71, E71 (BC85 V9) and S68 (V8).
It restores the phone from the SD card when the firmware no longer starts.

One patch fits every supported bootcore: they share the hook and the free area.
The patch changes one instruction at `A000101C` (the call of the firmware check) and puts a small loader into the free bootcore area `A001A000–A0039FFF`.
The loader runs from flash in place; it finds the early clock setup by decoding the bootcore's own firmware check, so it does not depend on bootcore addresses.
It reads `boot/recovery.elf` from the SD card into SDRAM at `A8100000` and runs it; the whole menu lives in that file, so it is updated by copying a new file to the card.
Without the key combination the hook returns the bootcore's own firmware check result, so a normal boot is unchanged.
When the card, the file or the ELF is missing or invalid, the loader returns to the bootcore with the same result, and the bootcore starts the firmware or its own service mode as without the patch.
The serial service boot runs before the hook and stays available.

## Usage

- Copy `recovery.elf` to the `boot` directory of the card: MMC, SDSC, SDHC or SDXC with FAT16, FAT32 or exFAT.
- Hold `*` and `#` and switch the phone on with the red key.
- Without the key combination, the bootcore follows its normal startup path even if the firmware is missing.
- `recovery.elf` is a 32-bit ARM ELF: a position-independent executable (`ET_DYN` with `R_ARM_RELATIVE` relocations, loaded at `A8100000`) or an executable linked inside `A8100000–A87FFFFF`.

The screen follows the phone layout: a status bar with the model and the RTC date (UTC), the screen title, the content and the soft key bar.
Up/down move the selection; the left soft key and the center key act as shown in the soft key bar, the right soft key goes back or cancels.
Long text wraps and scrolls; a long selected item scrolls sideways.

Menu items:

- **Reboot system now** requests a normal boot using the firmware reset record.
- **Restore from SD card**: browse the card (folders first, `..` or the right soft key goes up) and pick a `*.bin` file.
  - A full image (the size of the flash): the menu shows the model and IMEI of the image and of the phone and warns when they differ, then writes "All except bootcore", "Everything" (block 0 last) or one region at its own offset.
    One region is written only when the image has a region with the same name, start and size; when the region layouts differ, writing the whole image asks for confirmation.
  - A region image, for example a backup `EL71_FFS_0_490154203237518_20261210_120000.bin`: written to the region named in the file name or, failing that, to the first region of that size, and only when its content belongs to that region (block headers for EEPROM and FFS regions, `CJKT` at offset 0x3C for `BOOTCORE` and `FIRMWARE`).
  - The flash driver skips matching blocks and checks every block it writes. After the last write, recovery reads every selected range back from flash and compares its MD5 with the source bytes.
- **Backup to SD card**: mark regions and start. Recovery saves each region to `backup/MODEL_REGION_IMEI_YYYYMMDD_HHMMSS.bin`, closes it, then reopens it and verifies its size and MD5 against the bytes read from flash.
- **Apply patch (VKP)**: browse the card and pick a `*.vkp` file; the menu shows the writes, the patch state and the changes and conflicts of Apply and Revert, then offers Apply or Revert according to the current flash contents.
  The patch format follows `@sie-js/vkp`, the parser of `flasher89 apply`: old and new data, hex bytes, `0x`/`0i`/`0n` numbers, `"…"` (windows-1251) and `'…'` (UTF-16LE) strings, offset correctors and the `old_equal_ff` and `undo` pragmas; the file is read as UTF-8 when it is valid UTF-8, otherwise as windows-1251.
  Writes are checked in file order against the flash with the earlier writes applied, and Revert goes in the reverse order, so overlapping writes apply and revert correctly; writes already in place are skipped, and conflicting input prevents writing. After applying or reverting, recovery reads the affected erase blocks back and verifies their combined MD5 against the intended block contents.
- **Phone info**: board (HWID), LCD panel, PMIC family, flash chip, model, IMEI, ESN, SKEY, HASH, BKEY, bootcore version.
- **Power off**.

Reading and writing show the progress, the speed and the time left; the right soft key cancels between blocks.
Recovery removes an incomplete backup or one that fails verification. Cancelling a flash write leaves the flash written up to the reported address. Cancelling the subsequent MD5 check leaves the completed write unverified.

Regions are found as the firmware lays them out: `FULL`, `BOOTCORE` (`A0000000–A003FFFF`), every run of blocks with an `EELITE`, `EEFULL`, `TEGIC` or `FFS_n` header at the end of the block, `FIRMWARE` from `A0080000` to the first of them, and `FFS` covering all `FFS_n` regions when they are contiguous.

Supported hardware is detected as the firmware does: the board by the HWID pins, the LCD panel (JBT6K71, EPSON L5F30007T, EPSON PD161971A, EPSON L2F50333T) by the board and its strap pins, and the PMIC by its identification register.

## Build

```sh
../../pmb887x-emu/bsp/loaders/emergency/build.sh
cmake -S . -B build
cmake --build build
```

The BSP build produces `emergency-stub.bin` (the bootcore loader used by this patch, about 7 KiB) and `recovery.elf` (the menu for the card).
Set `-DEMERGENCY_STUB=PATH` to use another `emergency-stub.bin`.
The build produces `build/emergency_menu.vkp`.

## Install

The patch writes the bootcore block, which also holds the phone's BCORE data (IMEI, HASH).
Install it with flasher89: it reads that block from the phone, checks the old bytes of the patch, and writes the block back with the patch applied.

```sh
../../pmb887x-emu/bsp/flasher89.sh apply -i build/emergency_menu.vkp
```

Back up the fullflash first.
Never write a bootcore block taken from another phone.

To patch a fullflash or a dump of its first 256 KiB directly, for example for the emulator:

```sh
../../pmb887x-emu/bsp/loaders/emergency/tools/patch-bootcore.py EL71.bin emergency-stub.bin EL71-emergency.bin
pmb887x-emu --fullflash EL71-emergency.bin --startup EMERGENCY --sdcard card.img
```

`../../pmb887x-emu/bsp/loaders/emergency/tools/emulator-test.py` runs the menu scenarios in the emulator.

## Limitations

- Validated in pmb887x-emu only; not yet tested on a real phone.
- The card runs on a 1-bit bus at 6.5 MHz (about 600 KB/s); `MMCI_DAT1` is the slide sensor on EL71, so the 4-bit bus is not used.
- The loader keeps the SDRAM setup of the bootcore (`cgu_initialize_early` maps 8 MiB at `A8000000`), so `recovery.elf` with its data and stack must fit into `A8100000–A87FFFFF`; the loader rejects a larger image.
- The RTC date is shown in UTC: the firmware's time zone setting is not applied.

## Third-party

The file system is FatFs R0.16 by ChaN (`pmb887x-emu/bsp/third_party/fatfs`, FatFs license).
The menu fonts are the X11 Adobe Helvetica bitmap fonts (`helvR08`, `helvB08`, `helvR12`, `helvB12` from https://gitlab.freedesktop.org/xorg/font/adobe-100dpi), Copyright 1984-1989, 1994 Adobe Systems Incorporated, Copyright 1988, 1994 Digital Equipment Corporation; the permission notice is in `pmb887x-emu/bsp/loaders/emergency/recovery/font.c`.
`pmb887x-emu/bsp/loaders/emergency/tools/mkfont.py` converts the BDF files into `recovery/font.c`.

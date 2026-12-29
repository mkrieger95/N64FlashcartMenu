## File Browser

<!-- Could use a beauty screenshot here -->

The File Browser allows you to navigate and manage files on your N64 flashcart. Below are the key features and instructions on how to use the File Browser effectively.

### Features

- **File and folder navigation**: Browse through directories and files on your flashcart.
- **File operations**: Perform operations such as delete and show properties.
- **Save conversion**: Detect padded cartridge saves and create converted raw-save copies.
- **File information**: View detailed information about each file, including size and date modified.
- **Load files**: Load files from the file system.
- **Extract files**: Extract files from ZIP archives.
- **Switching tabs**: Switch between the file browser, favorites and history tabs.
- **Hide (system) files and folders**: Hides specific files/folders from view. See [menu settings documentation](./32_menu_settings.md#show-hidden-files).

### Usage Instructions

<!-- Maybe all the Control pages could be merged into this section? -->

1. **Navigating Files**:
   - Use the directional `Up` and `Down` buttons (`C-Up` and `C-Down` for fast scrolling) to move through the list of files and directories.
   - Press the `A` Button to open a directory or load a supported file.

2. **Performing File Operations**:
   - Highlight the file or directory you want to operate on.
   - Press the `R` Button to open the operations menu.
   - Select the desired operation (delete, show properties, set as default, extract) and follow the on-screen prompts.

3. **Viewing Settings menu**:
   - Press the `Z` Button to display the menu.

4. **Switching tabs**:
   - Press the `C-Right` and `C-Left` Buttons to switch between the file browser, favorites and history tabs.

5. **Extract files**:
   - Press the `A` Button on a ZIP file to open the archive.
   - Navigate to the file you want to extract.
   - Press the `A` Button to open the file info and press `A` again to extract the file.


### Convert raw N64 cartridge saves

During a manual launch of an unpatched N64 ROM, the menu checks the expected save size (including any save-type override) against its existing `.sav` in the configured save location. If the file is larger but ends in uniform `00` or `FF` padding, the menu offers to remove only that padding and launch the game. Confirm with `A` or cancel with `B`. The original remains next to the converted save as `<original>.scbak`; the conversion will not overwrite an existing backup. If the expected save is absent, the menu looks for a unique matching file with the same ROM stem in the configured save directory and beside the ROM (including a sibling `.sav` when the saves subfolder is enabled). It previews the size changes and offers byte-order selection before importing to the correct `.sav` location, leaving the source unchanged. Multiple matches or unsupported data stop the launch; use file properties to choose explicitly. No conversion is performed during unattended startup or automatically for emulator, disk-combination or patch launches.

For other raw save formats, enable **Show save files** in menu settings, highlight the file (`.sav`, `.eep`, `.sra`, `.srm` or `.fla`), and open its properties. Press `A` to open **Convert save**:

- Left/Right: select one of the supported N64 raw save sizes (512 B, 2 KiB, 32 KiB, 96 KiB or 128 KiB).
- Up/Down: keep the byte order, swap adjacent bytes, swap 16-bit halves within each 32-bit word, or reverse 32-bit words.
- A: preview a separate `<original>.converted.sav` copy in the same folder; the source is never changed.
- R: preview installation as a same-stem `.sav` beside the source; a pre-existing save is backed up first. The source remains unchanged unless it is itself the installed `.sav`, in which case the backup preserves it. This action does not select a different ROM or folder.
- A on either preview confirms the operation; B cancels or returns.

The converter accepts sector-aligned raw inputs from 512 bytes to 128 KiB. Enlarging a save fills the added bytes with `FF`, as the menu does for new saves; shortening is only permitted when the discarded suffix is uniformly `00` or `FF`. No game-specific checksum or save-format validation is performed. Byte order is not inferred: different orders can be indistinguishable in headerless data. Choose a conversion only when you know the source format and intended game. Combined emulator save containers, save states, Controller Pak dumps, and RTC metadata are not supported. A file extension alone does not establish that a file is an N64 save.

Converted output is closed, reopened and compared byte-for-byte with the expected transformed source before it is published. If a conversion is interrupted, inspect any `.sctmp` staging file and `.scbak` original before retrying. If the original is missing but the backup exists, the loader refuses to create a blank save.

To restore an original, enable **Show save files**, open the backup's file properties, select **Restore original**, and confirm. The backup is copied and verified back to its original filename while retaining the backup itself, and any current save is preserved as `.scprev` without overwriting an existing file. Long names use reversible `.scb`, `.sct` and `.scp` extensions when the longer suffix would exceed the FAT filename limit. Pending markers use `.scjournal` (or `.scj` for long names); interrupted staging output preserved during restoration uses `.scfailed` (or `.scf`). Separate long-name exports may use a shortened fingerprinted filename; use the original source for direct installation rather than guessing the ROM name from a shortened export. FAT is not transactional, so hardware power-loss recovery cannot be guaranteed.


### Export native cartridge saves to emulators

Select an original N64FlashcartMenu `.sav` in file properties, then press R (**Export save**). Export requires a single matching N64 ROM with the same filename stem, either beside the save or one folder above it when the save is in a `saves` directory. The ROM database or explicit save-type override must establish the cartridge save type, and the source must be exactly the native size. A 128 KiB file is not assumed to be FlashRAM rather than SRAM. Unknown or special save types, converted copies, combined saves **as inputs**, emulator containers and save states are not supported. Recognizable RetroArch RZIP-compressed data is rejected rather than interpreted as raw cartridge memory.

Select an emulator preset with Left/Right, press A to preview, then A to confirm that the source is in native N64 cartridge byte order. The preset fixes the file layout, extension, output size and byte order; there is no arbitrary resizing or byte-order selection in this export workflow.

| Native cartridge type | Gopher64 | Standalone Mupen64Plus (little-endian host) | RetroArch N64 (little-endian host) |
| --- | --- | --- | --- |
| EEPROM 4 Kbit (512 B) | 2 KiB `.eep`, FF padding | 2 KiB `.eep`, FF padding | 290 KiB `.srm`, EEPROM region padded with FF |
| EEPROM 16 Kbit (2 KiB) | 2 KiB `.eep`, unchanged | 2 KiB `.eep`, unchanged | 290 KiB `.srm`, EEPROM region unchanged |
| SRAM 256 Kbit (32 KiB) | 32 KiB `.sra`, unchanged | 32 KiB `.sra`, reverse each 32-bit word | 290 KiB `.srm`, SRAM region word-reversed |
| Banked SRAM (96 KiB) | 96 KiB `.sra`, unchanged | Not supported | Not supported |
| SRAM 1 Mbit (128 KiB) | 128 KiB `.sra`, unchanged | Not supported | Not supported |
| Standard FlashRAM (128 KiB) | 128 KiB `.fla`, unchanged | 128 KiB `.fla`, reverse each 32-bit word | 290 KiB `.srm`, FlashRAM region word-reversed |

These layouts are based on the [Gopher64 storage implementation](https://github.com/gopher64/gopher64/blob/main/src/ui/storage.rs), [Gopher64 SRAM/FlashRAM implementation](https://github.com/gopher64/gopher64/blob/main/src/device/cart/sram.rs), [Gopher64 conversion guide](https://github.com/gopher64/gopher64/wiki/Converting-save-files-from-Simple64-or-Project64), and [Mupen64Plus storage](https://github.com/mupen64plus/mupen64plus-core/blob/master/src/main/main.c), [SRAM](https://github.com/mupen64plus/mupen64plus-core/blob/master/src/device/cart/sram.c) and [FlashRAM](https://github.com/mupen64plus/mupen64plus-core/blob/master/src/device/cart/flashram.c) implementations. In particular, the Mupen64Plus core uses 32 KiB SRAM, so oversized SRAM types are not offered for that profile.

Exports retain the ROM filename stem and are placed in the dedicated `export-gopher64`, `export-mupen64plus` or `export-retroarch` subdirectory beside the source. This keeps them away from automatic save import and prevents collisions between targets. The source is opened read-only; the output is staged, closed, reopened, and verified byte-for-byte before a no-overwrite rename. A conflicting export or temporary file stops the operation.

**Moving an export to the emulator:** Use the exact same game, region and ROM revision. Close the emulator and back up its existing saves before copying the export. Some emulators, e.g. Gopher64, use a ROM-derived filename with a hash, so rename the exported file to the name expected by that emulator. The exported payload contains only the selected cartridge memory, not Controller Pak, RTC or save-state data. An export verifies the byte transformation, not the game's internal checksum, game progress, or source provenance; test the exported copy before replacing any save you rely on. Other unverified emulator/flashcart profiles are deliberately not offered.


#### RetroArch: Mupen64Plus-Next and ParaLLEl N64

The **RetroArch N64 (LE)** preset supports the shared raw SaveRAM layout of the [Mupen64Plus-Next core](https://github.com/libretro/mupen64plus-libretro-nx/blob/develop/libretro/libretro_memory.h) and the [ParaLLEl N64 core](https://github.com/libretro/parallel-n64/blob/master/libretro/libretro_memory.h) on little-endian hosts. Both format their cartridge memories and Controller Paks before exposing SaveRAM ([Next initialization](https://github.com/libretro/mupen64plus-libretro-nx/blob/develop/libretro/libretro.c), [ParaLLEl initialization](https://github.com/libretro/parallel-n64/blob/master/libretro/libretro.c)).

The exported file has exactly 296,960 bytes (290 KiB; 0x48800):

| Region | Offset | Size |
| --- | --- | --- |
| EEPROM | 0x00000 | 2 KiB |
| Controller Paks 1–4 | 0x00800 | 128 KiB |
| SRAM | 0x20800 | 32 KiB |
| FlashRAM | 0x28800 | 128 KiB |

The selected cartridge save is inserted in the appropriate region; all unused cartridge regions contain FF, and the four Controller Paks are initialized as empty, valid one-bank filesystems with distinct IDs, redundant ID and allocation-table checksums, and empty directories. No Controller Pak progress is transferred. The entire container is streamed and independently read back before publication; the source and any existing output are never overwritten. No additional dependency or full-container allocation is necessary.

**Important:** The ordinary RetroArch export creates a **new** uncompressed `.srm`, not a merge into an existing RetroArch save. Never replace a valuable existing `.srm` containing Controller Pak or other progress with the new export. Keep it backed up and use an isolated RetroArch save directory for testing, with the same ROM and compatible core. For straightforward transfer, disable RetroArch SaveRAM Compression and give the export the filename RetroArch expects for that game; compressed input, other cores, big-endian hosts, special FlashRAM, banked and 1 Mbit SRAM, RTC and save states are not supported by this preset. Real-game testing remains necessary to validate progress beyond the verified byte layout.


#### Safe RetroArch merge

If you already have an **uncompressed 296,960-byte** RetroArch N64 `.srm` from the same ROM/revision, copy it beside the native `.sav` with the same filename stem. For example, `saves/Game.sav` and `saves/Game.srm`. With the native save selected, choose the **RetroArch merge (LE)** export preset. It is offered only if the template passes size, recognizable format, Controller Pak ID and allocation-table checksum checks. If the preset is unavailable, check the original template without changing it.

The menu previews replacing only the appropriate native cartridge-memory region in a **new** `export-retroarch-merged/Game.srm` copy. All remaining bytes, including the four Controller Paks, unrelated cartridge memories, and the unused EEPROM tail for a 4 Kbit save, are preserved exactly. Both input files and existing output files remain untouched. The template and native source are fingerprinted and rechecked; changes, ambiguity, corruption, compressed input, or output collisions stop the operation. A compatible layout does not prove the template came from the same ROM or validate every game/Pak record. Confirm the ROM revision and test in an isolated save directory.

#### Integrity and recovery

- Source CRC32 is captured when the converter opens and rechecked when confirming; the conversion engine also fingerprints the complete source and any existing destination/template before and after the staged operation. The staged file is verified byte-for-byte, fingerprinted, and checked again through the final published filename. CRC32 detects accidental corruption, not malicious collisions or game-specific invalid saves.
- Before writing, check FAT free clusters for the full output and a conservative directory/journal reserve. Renaming an existing destination does not duplicate its allocation. Writes, close, reads, size and checksums remain checked because free capacity may change.
- A persistent `.scjournal`/`.scj` marker plus staging-file checks stop loading both missing and existing saves during incomplete transactions. Failed publication attempts restore the verified backup where possible, leaving markers and recovery files when uncertain. Restore retains the original backup and current prior save; any interrupted staged output is preserved as `.scfailed`/`.scf` rather than silently discarded. If recovery cannot complete, keep all recovery files and inspect them before retrying; do not remove the marker or temporary file until a good save has been verified. Recovery files are visible with **Show save files**.
- Named launch imports and installs require the expected ROM's save type to agree with the extension; incompatible SRAM/FlashRAM/EEPROM or a standalone `.srm` candidate is refused. The manual copy converter fixes the target size when a matching ROM identifies it, and cannot install an unassociated save. The raw-copy mode for unknown ROMs is still explicit and non-destructive; a headerless save cannot reliably prove its memory type, revision or byte order. Recognizable RZIP data is rejected even when its size matches a native save.
- Fault-injection tests exercise free-space failure, short reads/writes, source changes, corruption before and after publication, rename failure and interrupted rollback. FAT is not transactional; neither read-back checks nor a marker can guarantee survival of hardware failure or sudden power loss. Keep external backups of important saves.

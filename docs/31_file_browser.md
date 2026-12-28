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

During a manual launch of an unpatched N64 ROM, the menu checks the expected save size (including any save-type override) against its existing `.sav` in the configured save location. If the file is larger but ends in uniform `00` or `FF` padding, the menu offers to remove only that padding and launch the game. Confirm with `A` or cancel with `B`. The original remains next to the converted save as `<original>.scbak`; the conversion will not overwrite an existing backup. No conversion is performed during unattended startup or automatically for emulator, disk-combination or patch launches.

For other raw save formats, enable **Show save files** in menu settings, highlight the file (`.sav`, `.eep`, `.sra`, `.srm` or `.fla`), and open its properties. Press `A` to open **Convert save**:

- Left/Right: select one of the supported N64 raw save sizes (512 B, 2 KiB, 32 KiB, 96 KiB or 128 KiB).
- Up/Down: keep the byte order, swap adjacent bytes, swap 16-bit halves within each 32-bit word, or reverse 32-bit words.
- A: create `<original>.converted.sav` in the same folder. The source is never changed. B: cancel or return.

The converter accepts sector-aligned raw inputs from 512 bytes to 128 KiB. Enlarging a save fills the added bytes with `FF`, as the menu does for new saves; shortening is only permitted when the discarded suffix is uniformly `00` or `FF`. No game-specific checksum or save-format validation is performed. Byte order is not inferred: different orders can be indistinguishable in headerless data. Choose a conversion only when you know the source format and intended game. Combined emulator save containers, save states, Controller Pak dumps, and RTC metadata are not supported. A file extension alone does not establish that a file is an N64 save.

Before installing a converted copy, keep a separate backup and rename it to the ROM's expected `.sav` name in the appropriate folder. If a conversion is interrupted, inspect any `.sctmp` staging file and `.scbak` original before retrying. If the original is missing but the backup exists, the loader refuses to create a blank save; restore the original filename from the backup without overwriting another save. The menu refuses conflicting sidecar names and filenames too long to append the suffix without truncating the original name. FAT is not transactional, so hardware power-loss recovery cannot be guaranteed.

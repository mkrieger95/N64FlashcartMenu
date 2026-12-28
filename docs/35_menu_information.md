## Menu information
![N64FlashcartMenu menu information](./images/menu-information.png "N64FlashcartMenu menu information")  
> [!NOTE]
> The three-tab information display is available in newer menu versions. Older versions show Menu, Flashcart, and N64 information as separate entries in the Settings menu.

This information display has three tabs. Use `D-Pad Left` and `D-Pad Right` to switch between Menu Credits, Flashcart Information, and Hardware Information.

### Menu Credits
This tab shows the menu version, build date, developer credits, and licensing information. Press `L` or `Z` to see the open-source libraries used by the menu.

### Flashcart Information
This tab shows information about the flashcart, including its firmware version and supported features. The information shown depends on the flashcart in use.
![Screenshot of the Flashcart information screen](./images/sc64-flashcart-information.png "Screenshot of the Flashcart information screen")
When diagnostic readings are available, the menu shows an `L` / `Z` action hint. Press either button to view the readings provided by that flashcart, such as button state, input or battery voltage, temperature, and cart-specific values.

### Hardware Information
Select `Device information` from the browser menu to open the hardware dashboard. The dashboard brings console, flashcart, storage and controller information together on one screen:

- Console: detected platform, TV standard, RDRAM, Expansion Pak, framebuffer resolution, actual VI refresh rate, PAL60 timing detection on PAL consoles, progressive/interlaced scan, and physical 64DD detection.
- Flashcart and clock: detected model, firmware, USB debug support, selected RTC source and hardware clock snapshot.
- Storage: mounted SD filesystem type, usable total, used and free space in automatically selected decimal units (e.g. MB, GB, TB), and an outlined used-space bar showing used and free percentages. The bar is blue below 80% used, yellow at 80–94%, and red at 95% or higher (using the displayed percentage). Capacity refers to the filesystem data area, not raw SD card size.
- Controllers: connected controller type and detected N64 accessories for each of the four ports. A detected Controller Pak also shows free/total allocation pages and used/total note slots. Usage is read from filesystem metadata, not a scan of saved games.

Press `A` to refresh the hardware, storage and Controller Pak usage snapshot. Controller presence and accessory type update automatically from existing controller polling; Pak usage is not polled and requires a refresh after an accessory change. Invalid or unreadable Pak metadata and pending shadow Pak recovery are shown as unavailable.

Press `R` to refresh and export a plain-text diagnostic report to `sd:/menu/hardware-info.txt`. Subsequent reports use numbered filenames instead of overwriting existing reports. The report includes menu/SDK build information and the dashboard snapshot, but no ROM names, save contents, or device serial numbers. Export is only available on SD storage. Review the report before sharing it with a bug report.

Unknown or unsupported fields are shown as unavailable; no SD capacity is reported for non-SD storage. Flashcart feature details and diagnostics remain on the Flashcart Information tab, and menu version/build information remains on the Menu Credits tab.

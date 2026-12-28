## ROM Configuration

The N64FlashcartMenu default ROM configuration is provided from the internal database contained within the source code file `rom_info.c`.

> [!CAUTION]
> The N64FlashcartMenu internal database expects that you are using a flashcart that has an [UltraCIC](https://n64brew.dev/wiki/Checking_Integrated_Circuit) available. A Summercart64 and ED64 X series will definitely have one.

The N64FlashcartMenu allows overriding the ROM's database through the Rom Info menu for a specific ROM, which is useful when a new game dump is found, or required by a specific game hack which uses a game ID already occupied by the internal database.

> [!TIP]
> Some old ROM hacks may have adjusted the ROM code to manipulate the expected CIC and save type in order to allow compatibility with more available chips (usually 6102) as was used on flashcarts prior to 2018. If it does, you may need to override the internal database using the override settings.

### Destination market and TV standard

The ROM Info screen displays a destination-market flag and label beneath the ROM title, based on the ROM header's destination code. This is independent of the **TV standard** (NTSC, PAL or MPAL), which reflects the effective configured video standard, including any manual override.

The flags are conventional indicators for the declared market, not a verified country of manufacture or release. For example, North America uses the US flag, and the basic European market code (P) uses the European flag but can also appear on releases outside Europe. Market codes for Scandinavia, Gateway/LodgeNet and unknown or unspecified markets use a neutral globe instead of guessing a country. A ROM declaring region-free support uses a separate region-free globe.

The flags are embedded in the menu at build time and do not require extra SD-card files or a checksum database.

A **Rev 0**, **Rev 1**, etc. chip appears beside the market for regional game codes with multiple known revisions in the static Libretro / No-Intro 2026.11.14 catalog snapshot. It displays the version declared in the ROM header, including revision zero for original releases. Single-revision or uncatalogued codes have no chip; the header version remains available in Extra ROM Info. This is not checksum verification and hacks reusing a known game code may also display a chip. No SD-card scanning or database downloads are required.

### Homebrew Header
The N64FlashcartMenu fully supports the [homebrew header](https://n64brew.dev/wiki/ROM_Header#Advanced_Homebrew_ROM_Header)
ROM's that use this do not need to be in the internal database and are automatically setup using its suggested settings.

### Available Manual Overrides
Overrides will be stored in a file `<rom name>.ini` adjacent to the ROM.
If you override the defaults and want to go back to the default ones, delete the `<rom name>.ini` file.  
![ROM advanced options menu](./images/rom-advanced-options.png "ROM advanced options menu") 

#### CIC type
The Checking Integrated Circuit [CIC](https://n64brew.dev/wiki/Checking_Integrated_Circuit) was a physical security chip used by retail Nintendo 64 game cartridges that prevented unlicensed and pirated game cartridges from running and used in conjunction with the [PIF](https://n64brew.dev/wiki/PIF-NUS). 

![Manual CIC options menu](./images/manual-cic-options.png "Manual CIC options menu")

> [!WARNING]
> Changing the CIC type to an unsupported one may result in a blank screen for that particular ROM until you manually delete the override file!

For more detailed information regarding the various CIC chips, please visit [micro-64.com's game CIC database](http://micro-64.com/database/gamecic.shtml).

#### Save type
Games that have been programmed to include an internal save system might use various types of chips, methods and sizes.

![Manual savetype options menu](./images/manual-savetype-options.png "Manual savetype options menu")

> [!WARNING]
> Using the wrong save type can cause unwanted behaviors on games and/or corrupt existing ones!

For more detailed information regarding the various saving methods, please visit [micro-64.com's game save database](http://micro-64.com/database/gamesave.shtml)

#### TV standard
All ROMs are generally programmed to work with a single type of television output setting, whether it's NTSC, PAL or MPAL or their multiple variants.

![Manual tvtype options menu](./images/manual-tvtype-options.png "Manual tvtype options menu")

Forcing the TV standard may allow the ROM to work on your display, however:

1. Be aware that not every CRT from the 1990s and 2000s is compatible with both NTSC and PAL standards.
2. Be aware that flat TVs from late 2010s-2020s might have other issues, such as when a game changes its internal resolution during gameplay (i.e. Resident Evil 2 with Expansion Pak).
3. Expect potential side effects:
   - Speed issues
   - Audio/visual desynchronization
   - Other unexpected/unwanted behaviors

#### RDRAM Clear
Certain ROM's such as RTYI demo do not correctly clear RAM on initialization. This may allow individual ROMs to boot as expected, but is not required for any commmercially released ROM.

# ROM destination indicators

The 13 country/European flags in this directory are rasterized from
[hampusborgos/country-flags](https://github.com/hampusborgos/country-flags/tree/c09927e63705529bbf59ca6684cd9b23225dddad/svg),
which documents the flags as public-domain designs sourced from Wikimedia Commons.
The neutral and region-free globes are original graphics for this project.

Each PNG has a 48 × 32 pixel RGBA canvas. National flags preserve their
source aspect ratio with transparent padding, rather than being stretched.
The normal Makefile converts them to losslessly compressed RGBA16 libdragon
sprites; no external asset downloads or SVG renderer are needed to build.

To replace a flag, render its vector source at a larger resolution, resize to
fit the 48 × 32 canvas (preserving aspect ratio) and center it on transparent
padding. Keep the `region-<code>.png` filename and update attribution if needed.

# Glulx Next

An early standalone Glulx player for the ZX Spectrum Next and compatible 2 MiB systems, developed and tested first with ZILF games.

## Play a game

1. [Download the pre-built player ZIP](https://github.com/bananaretrotv-lab/glulx-next/releases/download/v0.1.1/glulx-next-v0.1.1.zip) and extract it into a folder on the SD card.
2. Put your story in the same folder as `text-game.nex`. Name it `GAME.GBLORB`, `GAME.GLB`, or `GAME.ULX`.
3. Launch `text-game.nex` from the Next browser. Use a separate folder per game because each folder uses `GAME.SAV` and `GAME.BAK`.

Type `/` by itself and press Enter to hide or show illustrations without advancing the story. With the picture hidden, the reading pane expands to 23 lines. The game controls `SAVE`, `RESTORE`, `RESTART`, and one-turn `UNDO` are available in stories that implement them.

## Compatibility

- Requires 2 MiB RAM. Audio uses the Next DMA counter behaviour documented for core 3.1.4 and later.
- Fixed Glulx story memory up to 192 KiB, with up to 64 KiB each for the VM stack and writable story memory in the save-enabled build. The port implements a subset of Glulx and Glk. Heap allocation, memory growth, floating point and full Unicode are outside the current profile.
- Blorb pictures support 256 × 104 non-interlaced PNGs with 8-bit indexed, RGB or RGBA samples. The player converts them to RGB332. Indexed and RGBA transparency can be fully transparent or fully opaque.
- Bundled sound uses signed 8-bit mono AIFF at 8 kHz, with COMM followed by SSND and up to 240,000 samples per resource. Two channels can mix a loop and a one-shot effect.
- Illustrated Adventure was tested on the N-GO for graphics, layered audio, save, restore, restart, undo and exit. Cloak of Darkness and ZIL Experiment reached their endings in CSpect. Command latency varies. One N-GO Adventure lamp pickup took roughly 15 seconds, with smooth audio.

## Keyboard timing

The standalone player starts at 28 MHz. The keyboard driver scales its delay to the actual Next CPU speed and uses a longer debounce and repeat interval. The updated player passed story replays in CSpect. Confirmation of key repeat on physical hardware is pending.

## Build

Use PowerShell 7 and the Windows [z88dk v2.4 toolchain](https://github.com/z88dk/z88dk/releases/tag/v2.4) with its configuration, libraries and library sources. The verified frontend was `v23854-4d530b6eb7-20251002`.

```powershell
./compile-glulxe.ps1 -Toolchain 'C:/path/to/z88dk' -StandaloneBlorb -SaveRestore -PlayerOnly
```

The player is written to `build/story-blorb-save/text-game.nex`. For release builds, use the command above. The other build profiles refer to development fixtures from the original workspace.

## Credits and licensing

The Next-specific code is MIT licensed. The upstream components retain their own licences. See [CREDITS.md](CREDITS.md) for attribution, source links and the z88dk build modifications.

## Package media for a ZILF game

Compile the story with ZILF 1.10 using `Zilf.exe build main.zil --glulx`. Write the game to request a 104-pixel-high graphics window and use the matching Glk picture and sound resource numbers. The interpreter displays media when the story requests it.

For the included packing helper, export the picture as a 256 × 104 non-interlaced PNG and the samples as raw unsigned 8-bit mono PCM at 8 kHz. Keep the wind sample to 30 seconds or less. The helper converts the samples to signed AIFF inside the Blorb.

```powershell
./pack-blorb-fixture.ps1 -StoryPath main.ulx -OutputPath GAME.GBLORB `
    -Title 'My Game' -Author 'Author Name' -PngPictures opening.png `
    -HookSample cue.pcm -AmbientSample wind.pcm
```

The example uses picture resource 1, one-shot sound resource 1 and ambient sound resource 2. The fixture helper takes the first 1,200 samples of the cue and fades its tail. For other resource IDs or a longer cue, use a Blorb packer that preserves the same PNG and AIFF formats.

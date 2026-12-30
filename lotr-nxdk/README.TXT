# Lord of the Rings (jflemer/lotr) - Original Xbox Port (nxdk)

Complete port of the **Lord of the Rings** engine (`github.com/jflemer/lotr`, LGPL 2.1+) to the **Original Xbox** console using the open-source **nxdk** SDK.

## What has been changed from the original

1. **Zero dependencies on `libxml2` (`liblotr/lotr_xml.h`, `liblotr/lotr_xml.c`)**
   - Lightweight, dependency-free XML DOM parser and generator for savegames (`savegame.0`..`savegame.9`).
   - Saves uncompressed, ASCII formatted XML fully compatible with the PC version.
   - Frees strings returned by `xmlNodeGetContent()` in `utils.c`, eliminating memory leaks (significant on 64MB Xbox RAM).

2. **Dedicated SDL2 backend for Xbox (`liblotr/lotr_nxdk.c`)**
   - Disables dependency on `libhqx` and `SDL2_mixer`.
   - Fixed texture `SDL_PIXELFORMAT_ARGB8888` (`320x200`) instead of allocating surface/texture every frame.
   - Integer scaling `2x` (`640x400`) centered on `640x480` image with `nearest` filtering.
   - Built-in 8-channel SFX software mixer (22050 Hz, mono `AUDIO_U8`/`AUDIO_S8`) based directly on `SDL_OpenAudioDevice`.
   - Built-in SMF 0/1 MIDI music synthesizer (`liblotr/lotr_midi_synth.h`, `liblotr/lotr_midi_synth.c`) - 2-operator FM synthesis without `libm`, `SDL2_mixer` or external SoundFonts.

3. **Full support for Original Xbox pad (`SDL_GameController`) + USB keyboards**
   - D-Pad and left analog stick (with dead zone `12000`): character movement and menu navigation.
   - `A` = `Enter` (confirm), `B` = `x` (cancel / end turn), `X` = `Space` (main menu), `Y` = `g` (pick up).
   - `LB` = `u` (use), `RB` = `t` (talk), `LT` = `v` + `Shift` (walk faster), `RT` = `a` + `Ctrl` (attack).
   - `START` = `Esc` (options / save), `BACK` = `c` (character selection), `R3` = `m` (magic), `L3` = `h` (help).
   - `BACK + START` = clean exit to Xbox dashboard.
   - `L3 + R3` = toggle simple letter input from the pad (useful for NPC questions), regardless of full USB keyboard support.

4. **Xbox Filesystem (`compat_nxdk.c`, `liblotr/utils.c`, `src/lotr.c`)**
   - Game data loaded from `D:\data\` (with fallbacks `D:`, `E:\Games\LOTR\data`, `E:\Games\LOTR`, also uppercase).
   - Saved games stored on HDD partition `E:\UDATA\4c4f5452\` with file `TitleMeta.xbx`, write test (probe), `fflush`/`ferror` in `lotr_xml.c` and fallbacks: `E:\Games\LOTR\saves` → `E:\lotr_saves` → `D:\saves`.
   - Error screen `lotr_nxdk_fatal_screen()` prints missing file via `debugPrint` instead of closing the application with a black screen.

5. **PDCLib Compatibility (`compat_nxdk.h`, `compat_nxdk.c`)**
   - Provides functions/macros missing from PDCLib: `bzero`, `random`, `srandom`, `strcasecmp`, `strncasecmp`, `strdup`.
   - Disables POSIX headers (`<unistd.h>`, `<sys/stat.h>`) under `#ifdef NXDK`.

## How to compile to `.xbe` and `.iso`

1. Install and activate the **nxdk** environment:
   ```bash
   source /path/to/nxdk/bin/activate
   ```
2. Copy legally owned data files of the original *JRR Tolkien's The Lord of the Rings, Vol. I* game to the `data/` directory next to `default.xbe` (or later copy them to the disk / XISO image as `D:\data\`).
   Required include: `arts.dat`, `arts.idx`, `arts.pal`, `shapes.dat`, `shapes.ndx`, `shapes.pal`, `snd.dat`, `snd.ndx`, `map0..6`.
3. Build the project:
   ```bash
   make
   ```
   Additional options: `make DEBUG=1` (debug mode/cheats), `make DEMO=1` (demo version), `make CD=1` (CD version).
4. You can run the resulting `bin/default.xbe` and `LordOfTheRings.iso` files in the **xemu** emulator or transfer them via FTP to a modded Original Xbox console (e.g. `E:\Games\LOTR\`).

## Notes on MIDI Music

The original engine used `SDL2_mixer` to play embedded MIDI tracks from `snd.dat`. In this port, music playback is implemented by a proprietary FM SMF 0/1 synthesizer (`liblotr/lotr_midi_synth.c`), operating on constant integer arrays (zero dependencies on `libm` and SoundFont) and mixed with SFX in `lotr_audio_callback`. The **Music** option in the pause menu (`START`) works as standard, and `midi_disabled` is set to `0` after the audio device has been successfully opened.

## License

The engine code remains licensed under the **GNU LGPL 2.1 or later** (as listed in the `jflemer/lotr` repository). Game data files are not part of this package.

# Super Taxi Driver Revived

*[Leggi in italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![Driving at 3440x1440, 21:9](docs/screenshot.png)

**Super Taxi Driver** (1999), running on Windows 10 and 11, in Italian, English, Spanish, French, German or Dutch.
The game was made for DirectDraw, Direct3D 5 and Direct3D Retained Mode on Windows 95/98. Retained Mode
(`d3drm.dll`) is gone from current Windows, and with the system's DirectDraw the game hangs before its window
appears. This project gives it a new `ddraw.dll` and `d3drm.dll`, written from scratch, that draw the game's 3D
with Direct3D 11 at the resolution of your monitor.

The original Italian executable of 1999 is unchanged. The fix is two DLLs next to it, a small launcher and a
settings file.

## Play

1. Download `SuperTaxiDriver-Revived.zip` from the [Releases](../../releases) page and unzip it.
2. Run `Super Taxi Driver\SuperTaxiDriver.exe` and pick the language.

You don't need to install anything, mount an image or have the CD. The game runs in a borderless full-screen
window at the size of your monitor. Keys and joystick are set in the game's own options menu. Options and high
scores are kept in the game's `Data` folder.

## What it fixes

- **Graphics.** `ddraw.dll` implements what the game uses from DirectDraw and Direct3D 5 on Direct3D 11, and
  `d3drm.dll` the part of Direct3D Retained Mode it uses: frames, meshes from the `.x` files, lights, fog,
  textures. A software renderer stays as a fallback.
- **High resolution.** The 3D is drawn at the size it has on screen. The game read the picture back from the
  graphics card several times a frame (to find colours and to blend the dashboard): those steps are done on the
  graphics card now.
- **Wide screens.** On 16:9 and 21:9 monitors the 3D fills the whole width; menus and dashboard stay in the
  4:3 middle.
- **Draw distance.** The city is drawn three times farther than the original, and the fog moves back with it.
- **Music.** The CD audio tracks play from `music\trackNN.ogg`; the game's CD commands and volume are emulated.
- **Voices.** The game left its sound buffers locked, and on current Windows they played silence.
- **Languages.** The Italian game of 1999 takes the texts, voices and pictures with writing of the European
  edition of 2000 (English, Spanish, French, German, Dutch). That edition has the textures at half the
  resolution, so its graphics are not used. Accented letters of the Spanish and French fonts show correctly,
  and the yes key of the game's questions follows the language (O in French, J in German and Dutch).
- **The window.** It comes to the front with the keyboard focus when the game starts.

The game runs at 20 frames a second, as it always did: its logic is tied to that rate.

## Settings

`SuperTaxiRevived.ini`, next to the game:

| Section | Key | Values (default first) | Effect |
| --- | --- | --- | --- |
| `[game]` | `language` | `it`, `en`, `es`, `fr`, `de`, `nl` | the language (the launcher sets it) |
| `[launcher]` | `ask` | `1`, `0` | 0 = the launcher starts the game without asking (its "don't ask again" box sets it) |
| `[display]` | `mode` | `fullscreen`, `window` | fullscreen is a borderless window scaled to the monitor |
| `[display]` | `topmost` | `1`, `0` | keep the game window above other windows |
| `[display]` | `filter` | `sharp`, `smooth` | scaling of the 2D picture (menus, dashboard) |
| `[display]` | `integer_scale` | `0`, `1` | scale the 2D picture by whole numbers only |
| `[display]` | `render_scale` | `0`, `1`..`8` | 3D resolution: 0 = as high as the screen allows, 1 = 640x480, n = n times |
| `[display]` | `renderer` | `gpu`, `cpu` | Direct3D 11, or the software renderer if the graphics card gives trouble |
| `[display]` | `fill_cracks` | `1`, `0` | close the thin gaps between polygons that show at high resolution |
| `[display]` | `max_fps` | `60`, `0`, *n* | most frames shown a second (0 = the monitor's refresh rate) |
| `[display]` | `shading` | `original`, `smooth` | flat-shaded faces as in 1999, or lighting blended across faces |
| `[display]` | `widescreen` | `1`, `0` | 3D across the whole width of wide screens, or 4:3 with black borders |
| `[display]` | `draw_distance` | `3`, `1`..`10` | how far the city is drawn, in times the original |
| `[audio]` | `music_volume` | `100`, `0`..`100` | music volume in percent (the game's own setting applies on top) |
| `[mouse]` | `capture` | `auto`, `on`, `off` | keep the cursor in the game (auto = in fullscreen only) |
| `[debug]` | `log` | `1`, `0`, `2` | `ddraw_log.txt`: 0 none, 1 problems, 2 everything |

`SuperTaxiDriver.exe [--lang it|en|es|fr|de|nl] [--ask] [game arguments...]`: `--lang` starts a language
without the window, `--ask` shows the window even when `ask=0`. Other arguments go to the game.

## Building

Needs Python 3 with Pillow, 7-Zip, ffmpeg (on `PATH`) and Visual Studio 2022 with C++. The discs are not in this
repository: their zips go in `source\` (names in `tools\build.py`): the Italian CD of 1999 (the game and the
music) and the European re-release of 2000 (the languages).

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
```

It runs `build.bat` (the two DLLs and the launcher) and `tools\build.py` (the game folder, unpacked straight from
the discs: the game files, the music as Ogg Vorbis, `lang\<code>\` for each language), then writes
`dist\Super Taxi Driver\` and `dist\SuperTaxiDriver-Revived.zip`. `python tools\build.py` alone builds `game\`
for development; `build.bat` then copies the DLLs into it.

| Path | Contents |
| --- | --- |
| `wrapper\src\` | the `ddraw.dll` sources (C): DirectDraw, Direct3D, the GPU and software renderers |
| `wrapper\src\rm\` | Direct3D Retained Mode; `d3drm_fwd.c` is `d3drm.dll`, which forwards to `ddraw.dll` |
| `wrapper\src\game.c`, `lang.c` | the patches to the game, and the languages |
| `wrapper\src\cdaudio.c`, `dsound_fix.c` | the CD music, and the voices fix |
| `wrapper\SuperTaxiRevived.ini` | the default settings |
| `launcher\` | `SuperTaxiDriver.exe`, the language choice |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` (automated test runs), `is5cab.py` (InstallShield 5 cabinets), `bin2iso.py`, `disasm.py`, `xdump.py` (binary `.x` dumper), `ghidra\` |
| `NOTES.md` | how the game and the port work, and the findings behind each fix |

`wrapper\build\logger\Release\ddraw.dll` is a second DLL with the same name: a diagnostic proxy that logs every
DirectDraw / Direct3D call and passes it to the system's DirectDraw.

## Testing

`tools\run_test.ps1` starts the game, sends keys at given seconds, closes it and prints what happened:

```
pwsh -File tools/run_test.ps1 -Seconds 60 -FrameShots 5 -Front -Keys "20:esc 25:enter 29:enter 33:enter 50:up*4000"
```

Test windows stay on top. Environment variables read by `ddraw.dll`:

| Variable | Effect |
| --- | --- |
| `STD_LOG_LEVEL=n` | log level, overrides `[debug] log` |
| `STD_LOG=path` | log file instead of `ddraw_log.txt` |
| `STD_LANGUAGE=code` | language, overrides `[game] language` |
| `STD_DRAW_DISTANCE=n` | draw distance, overrides `[display] draw_distance` |
| `STD_BACKGROUND_INPUT=1` | keyboard input also when the window is not in front (set by `run_test.ps1`) |
| `STD_SHOTS=n` | save the shown frame every n seconds in `shots\` (BMP) |
| `STD_DUMP_FRAME=n` / `key` | write every 3D draw of frame n (or of the frame after F12) to `dump_frame.txt` |
| `STD_FILL_DEBUG=1` | draw the gap filling in magenta |
| `STD_TEST_CLOSE_AT=s` | close the game window after s seconds |
| `STD_PROFILE=s` | sample the game thread for 10 s from second s and log where the time goes |
| `STD_LIMIT=n` | with the logger DLL: log each kind of call only n times (default 30) |

## License

The code in this repository is under the [MIT License](LICENSE); `wrapper\src\third_party\stb_vorbis.c` is
public domain (or MIT) by Sean Barrett. Super Taxi Driver and its data belong to their rights holders.

## Support

This project is free. If it is useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).

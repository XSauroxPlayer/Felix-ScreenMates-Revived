# Felix ScreenMates Revived

*[Italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

**The Felix ScreenMates** (AdTools, 1999), the desktop cat, on Windows 10 and 11: no installer, no boxes of old
screen dragged around, larger on high resolution screens, and nothing written to Windows.

![Felix at 2x, frames drawn by the DLL in a test run](docs/screenshot.png)

## Play

1. Download `Felix-ScreenMates-Revived.zip` from the [releases](../../releases) and unzip it anywhere.
2. Run `BRISCOLA.EXE` (the name the program had on its disc).

Felix peeks up from the bottom of the screen, then walks along the taskbar and the title bars of your windows,
sits, plays and watches TV. Drag him with the mouse; right click him for the menu (Stand Still, About, Exit).
Exit shows a goodbye picture: click it or close it.

## What it fixes

The unchanged `BRISCOLA.EXE` loads our `winmm.dll` from its folder, which:

- draws Felix in per-pixel transparent windows: the original copied the screen under him into his window, which on
  Windows Vista and later shows boxes of stale screen and trails around him;
- enlarges him on large screens (the game sees a smaller screen and the picture is scaled), crisp or smooth, and
  makes the program DPI aware, so Windows does not blur it;
- keeps him on title bars that are really there (not on hidden or cloaked windows, not on invisible borders);
- removes "Run on Startup", which copied the program to `C:\Program Files`, wrote the registry and made a Start menu
  shortcut, and refuses any such write; its ini file stays in the program folder instead of `C:\Windows`
  (VirtualStore);
- centres the About box, which also closes with Esc or its X button now, and enlarges the goodbye picture.

To start Felix with Windows, put a shortcut to `BRISCOLA.EXE` in your Startup folder (Win+R, `shell:startup`).

## Settings

`FelixScreenMates.ini`, section `[Display]`:

| Key | Values |
| --- | --- |
| `Scale` | `auto` (default: as large as on a 1024x768 screen of 1999; 1.5 at 1080p, 2 at 1440p, 3 at 2160p), or `1` to `8` |
| `Filter` | `auto` (default: sharp pixels for whole numbers, smooth otherwise), `nearest`, `smooth` |

Section `[Debug]`: `LogLevel=0` writes no `felix_log.txt`; the log says what happened if something goes wrong.

## Building

Needs Visual Studio 2022 (C++), Python 3, 7-Zip and the original `BRISCOLA.EXE` (307,200 bytes, PE time stamp
0x37bd8616) in the repository folder.

```
build.bat                                   :: wrapper\build\Release\winmm.dll and deskrun.exe
python tools\build.py                       :: game folder game\
powershell -File tools\make_dist.ps1        :: dist\Felix-ScreenMates-Revived.zip
```

`tools/gen_winmm_proxy.py` generates the stubs that pass the other winmm functions to the system DLL. `NOTES.md` has
the analysis (Ghidra) and the details.

## Testing

`tools/run_test.ps1` runs the program on a hidden desktop of its own (`deskrun.exe`), so nothing shows on the
screen and the mouse is not touched; the DLL writes frames of what the user would see (`FELIX_SHOTS`), clicks and
menu commands are posted to its windows:

```
powershell -File tools\run_test.ps1 -Seconds 30 -ShotsEvery 1000 -Window "800 600 1400 500" -Actions "10:rclick CHsmate;12:key DTpopmenu 27"
python tools\contact.py game\shots scratch\contact.png
```

## License

The code in this repository is under the MIT license (see `LICENSE`).
The Felix ScreenMates and its data belong to their rights holders. Felix is a trademark of its owner.

## Support

This project is free. If it is useful to you, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).

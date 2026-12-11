# The Felix ScreenMates (BRISCOLA.EXE): notes

Goal: the original program runs on Windows 10/11 from a folder, no installer, larger on high resolution screens, and
never writes to Windows (registry, Program Files, Start menu, AppData, VirtualStore).

## What it is

`BRISCOLA.EXE` (307,200 bytes, PE time stamp `0x37bd8616` = 1999-08-20, file date 1999-11-11) is not a card game: it
is **The Felix ScreenMates** by AdTools, Inc. (built on CodeHammer's "ScreenMates" engine, `G:\ScrMates\Dtopper_Felix`),
a desktop toy: Felix, a black and white cat, drops onto the desktop, walks along the taskbar and the title bars of
windows, sits, plays, watches a TV set, and can be picked up with the mouse. Right click: a menu (Stand Still,
Run on Startup, About, Exit). It is a single exe; everything (pictures, palette, menu, dialogs) is in its resources.

MSVC 6 C++, GDI only (no DirectX), 256-colour palette `IDB_PAL`. The exe also carries leftover texts of other
ScreenMates built on the same engine (Guitar Willie, Santa, a bouncer): unused here.

| Path | Contents |
| --- | --- |
| `BRISCOLA.EXE` | the original, the only source (not in git) |
| `decomp/` | copy of the exe; `decomp/Briscola/` Ghidra export (`all.c`, `functions.tsv`, `strings.tsv`) |
| `ghidra_project/` | Ghidra project |
| `wrapper/` | our `winmm.dll` (C, CMake, Visual Studio 2022, Win32) and the test tool `deskrun.exe` |
| `game/` | test game folder (`tools/build.py`) |

Ghidra (headless, `JAVA_HOME` = a JDK 21):
`analyzeHeadless ghidra_project Briscola -import decomp\BRISCOLA.EXE -scriptPath tools\ghidra -postScript ExportDecomp.java decomp\Briscola`.
`tools/fn.py <addr>` prints a function of the export, `tools/disasm.py <addr> [n]` disassembles the exe.

## Resources

`FIG` 301-328 and 1200: the animation frames, `FIG1` header + zlib (inflate 1.1.2 is linked in). `DIB IDB_PAL`: the
palette (16x16 8-bit DIB, 256 colours; contains pure magenta 255,0,255). Two cursors, an icon, menu `IDR_POPUP`,
dialogs 101 (About), 102 (Customize: musician you like / dislike, unused by Felix), 107. No `IDM_MUSIC` resource,
so the MIDI player (0x409320: resource -> temp file -> MCI sequencer) never plays.

## How it works

- `WinMain` 0x409500. Command line (0x409610): `-1 <path>` copies the exe to `<path>` and starts it with
  `-2 <old>`, which deletes the old file (self-move used by the installer logic). Single instance: a hidden
  `DTpopmenu` window with the mate's id (0x404810). Process priority: IDLE.
- Hidden helper windows: `trail` "Message Mate" (owner of everything, 100 ms timer = the animation tick,
  0x408d70), `DTpopmenu` "xtest" (popup menu and its commands, wndproc 0x4084e0), `BouncerMisc`.
- Visible pieces: popup windows of class `CHsmate` (wndproc 0x40b630; 2 at a time for Felix: the cat and an object
  like the TV set), owned by `trail`. Mouse: 0x200-0x204 go to the sprite under the point (0x40b5c0); dragging
  follows `GetCursorPos` (state 7 at 0x402800).
- Painting (the "screen grab" technique): `CHsmate` windows are opaque rectangles. On WM_PAINT (0x40b3e0) the game
  moves the window off screen, calls `UpdateWindow` on every top-level window (EnumWindows callback 0x40b1d0),
  copies the screen under the window into a background bitmap (BitBlt from `GetDC(NULL)`, 0x401600), moves the window
  back, then paints background + sprites (0x40b080, masks from a key colour 0x4011f0). Moving (0x40b230,
  0x40aeb0) shifts the background and grabs the newly uncovered parts of the screen; the `trail` window is shown for
  an instant over the area the mate left, to make the windows below repaint.
- Where it walks (0x404a10): the work area (`SPI_GETWORKAREA`), the taskbar (`Shell_TrayWnd`), other `CHsmate`
  windows, and windows whose style has all of `WS_OVERLAPPEDWINDOW` (title bar tops, found by `GetTopWindow` /
  `GetWindow` / `GetWindowRect` / `IsWindowVisible`).
- Screen size: `GetDeviceCaps(HORZRES/VERTRES)` of `GetDC(NULL)`.
- `DeskToppers.ini` opened by bare name (Windows folder, so VirtualStore on writes): `[Custom] MusoLike`,
  `MusoDislike`, `Custom%d TypeName`.
- "Run on Startup" (command 0x6a, 0x406800): copies the exe to `C:\Program Files\ScreenMates\` (0x407460,
  `CreateDirectory` + `CopyFile`), writes `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` (0x407520), makes the
  Start menu shortcut `ScreenMates\Guitar Willie` (IShellLink, 0x407100). Unchecking deletes the Run value.
- Menu commands (jump table 0x408698): 0x65 Customize dialog, 0x66 Exit, 0x67 About, 0x68 Stand Still,
  0x6a Run on Startup.

## Problems on Windows 10/11

1. The screen grab: with DWM the copy comes from a desktop that is not yet composed, and it goes stale whenever
   anything under the mate changes, so the cat drags boxes of old screen around and leaves trails. The `trail`
   window flashes. `UpdateWindow` on every window is slow and waits on hung programs.
2. "Run on Startup" writes to Program Files, the registry and the Start menu. `DeskToppers.ini` lands in
   VirtualStore.
3. On a large screen the cat is tiny (it was drawn for 800x600 / 1024x768).
4. Windows that DWM cloaks (suspended store apps, other virtual desktops) are "visible" to `IsWindowVisible`: the cat
   would sit on title bars nobody sees; `GetWindowRect` includes the invisible resize borders.

## The port: our winmm.dll

The exe imports only `mciSendCommandA` from WINMM, and winmm.dll is not a KnownDLL: our `winmm.dll` next to the exe
is loaded instead of the system one, passes every winmm export on to the system DLL (`tools/gen_winmm_proxy.py`
makes the jump stubs) and patches the exe's import table. No byte of the exe's code is changed.

- `system.c`: bare-named ini files go to the game folder; registry opens are read-only and registry writes,
  `CopyFile`, `CreateDirectory`, `SetFileAttributes` and `CoCreateInstance` are refused; "Run on Startup" is removed
  from the popup menu (`LoadMenuA`); the temporary folder is the game folder.
- `screen.c`:
  - `CHsmate` windows are created `WS_EX_LAYERED`. Every BitBlt from a screen DC (`GetDC(NULL)`) fills the target
    with the key colour RGB(255,0,254) (not in the palette); nothing is ever drawn on the screen DC. The game's
    WM_PAINT draws into a 32-bit DIB of ours (`BeginPaint`), and `EndPaint` hands it to `UpdateLayeredWindow` with the
    key colour fully transparent (premultiplied alpha). Clicks on transparent pixels go through to the windows below.
  - Layered windows get no WM_PAINT: `InvalidateRect` marks the window, `UpdateWindow` (or the end of the message
    that invalidated it) sends WM_PAINT; `BeginPaint` clears the mark (the game invalidates inside its own WM_PAINT).
  - The window position the game sets is kept and reaches the screen together with the next picture, so the cat
    never shows a frame at the new place with the old picture. A window moved without a new picture is moved after
    the message (`flush_moves`); that move sends messages to the window again, so the flush is not re-entered and
    clears its flag first (else endless recursion on Exit, when the game parks the cat at -1,-1).
  - `SetPriorityClass(IDLE)` is ignored: an idle process on a busy PC skips animation ticks
    (`FELIX_IDLE_PRIORITY=1` keeps it, for comparisons).
  - Scale: the game sees a screen smaller by the factor (screen size, work area, window rectangles, client rectangles,
    update rectangles, cursor, mouse messages divided; window positions and sizes, the popup menu position and
    invalidated rectangles multiplied). Pictures are enlarged when presented (nearest neighbour, or bilinear on
    premultiplied pixels). The process is per-monitor DPI aware (`SetProcessDpiAwarenessContext` in DllMain), so
    Windows does not stretch it again.
  - The EnumWindows + UpdateWindow pass before a grab is skipped. The `trail` window never moves or shows.
  - Other programs' windows: cloaked ones are not visible, rectangles are the visible frame
    (`DWMWA_EXTENDED_FRAME_BOUNDS`).

Settings: `FelixScreenMates.ini` (`[Display] Scale`, `Filter`; `[Debug] LogLevel`). Log: `felix_log.txt`.

## Testing

`tools/run_test.ps1` runs the game folder on a hidden desktop (`deskrun.exe`, from the Labyrinth port): nothing
appears on the user's screen, no real input. `FELIX_SHOTS=<ms>` makes the DLL write `shots\frame_NNNN.bmp` (the logical
screen with the mate's windows on a checkerboard) and `shots\window_NNNN.bmp` (the physical layered picture);
`tools/contact.py` makes a contact sheet. `-Window "x y w h"` puts a captioned window on the test desktop,
`-Actions` posts clicks and commands (see `tools/deskrun.c`).

CHRONO TRIGGER (Steam, PC) - random crash fix
=============================================

Unofficial fan-made fix. Not made or endorsed by Square Enix. Use at your own risk.


WHAT IT FIXES

The Steam version crashes at random, sometimes after an hour and sometimes after a few
minutes. This fix removes two causes.

1. Memory leak (entering areas). Every time you enter an area, the game compiles the same
shader about 136 times (once per sprite) and never releases any of them. The game is
a 32-bit program, so after enough area changes it runs out of memory and crashes.

This fix makes the game compile that shader once and reuse it. In testing, the
memory lost each time you enter an area dropped from about 10 MB to about 0.3 MB.

2. Memory corruption (closing menus), new in version 4. When a menu window closes after
a button press, the game writes into memory it has already given back. Most of the time
nothing happens, but it can damage other data and crash the game later in a completely
different place. About 60 windows (menus, shops, the save screen and others) share this
code. This fix keeps the window's input handler alive until the game is done with it.
In testing, a memory checker found this error 6 times in 18 minutes without the fix and
0 times in 16 minutes with it.


INSTALL

1. Close the game.
2. In Steam: right-click CHRONO TRIGGER > Manage > Browse local files.
3. Copy version.dll from this folder into the folder that opens
   (the one containing "Chrono Trigger.exe").
4. Start the game through Steam as usual.

That is all. No game file is replaced or modified.


CHECK THAT IT IS WORKING

Press Win+R, type  %TEMP%\ct-shaderfix.log  and press Enter.
After starting the game and loading a save, the file should end with lines like:

    loaded, import table redirected
    menu fix on
    engine helpers found, fix active
    compiled and now sharing: Shaders/example_Simple.vsh|Shaders/ShaderDrawPalettedTexture.fsh

If it says "imports not found: game left untouched" or "menu fix off", your game version differs from
the one this was made for, and that part of the fix has switched itself off.


STILL CRASHING?

The game can only use 2 GB of memory, and this fix does not change that limit. On some
PCs the game may get close to it even without the leak. All testing was done with a
"Chrono Trigger.exe" that had also been patched to use up to 4 GB.

If you still get crashes, back up "Chrono Trigger.exe" and apply a 4 GB patch to it
(for example "4GB Patch" by NTCore). Keep version.dll in place. Steam's "Verify
integrity of game files" undoes that patch, so reapply it afterwards.


UNINSTALL

Delete version.dll from the game folder.


GOOD TO KNOW

- Made for and tested on the Steam version, executable version 2.0.0.1
  (Steam build 11890051, build date 2023/07/26). Windows 10/11.
- Tested on one PC only (AMD graphics card): short stress tests of repeated area changes
  and about 16 minutes of menus, shops, saving and battles with the menu fix.
  It has not been through long play sessions on many machines.
- A small leak remains (the per-sprite settings are still never freed), so a very
  long session can still eventually run out of memory. Restarting the game resets it.
- Steam "Verify integrity of game files" does not remove this file.
- Some antivirus programs are suspicious of any DLL placed next to a game. The full
  source code is public, so you can read or rebuild it yourself:
  https://github.com/simsala112-cmd/ChronoTrigger-ShaderLeakFix
- Steam Deck / Linux (Proton): untested. It would need the launch option
  WINEDLLOVERRIDES="version=n,b" %command%
- Saves are not touched.

SHA-256 of version.dll:
30F676255C2B1732872F54A516B1C7C84334EACAD1E920E063D29982C08BE326


HOW IT WORKS (technical)

The game engine (cocos2d-x) imports three functions from the Windows system file
version.dll. A file with that name in the game folder is loaded instead; this one
forwards all 17 version.dll functions to the real system file, so nothing breaks.

When it loads, it redirects two entries in the game's import table:

- GLProgram::createWithFilenames(vsh, fsh)
  Each distinct pair of shader files is compiled once; later requests get the
  same program back.

- GLProgramState::getOrCreateWithGLProgram(program)
  For a shared program the game gets its own private state object instead of the
  engine's one-per-program cached state, so each sprite keeps its own palette.

The leak fix never frees anything, so it cannot free something the game still uses.

It also changes two function pointers in the game's memory, after checking that this is
exactly the game version it was made for:

- The update function and the touch callback of the menu input handler now run inside a
  small wrapper that calls retain() before and release() after. Without it, the function
  at Chrono Trigger.exe+0x1DCF10 runs an action that can delete the handler, and then
  writes to it at +0x1DD086 (a use-after-free).

To rebuild: install Visual Studio 2022 with the C++ desktop workload, open the
"x86 Native Tools Command Prompt", go to the folder with the source files and run
build.bat. Source: https://github.com/simsala112-cmd/ChronoTrigger-ShaderLeakFix


VERSION HISTORY

4  Fixed memory corruption when menu windows close.
3  Updated README, same fix as version 1.
1  First release: fixed the shader memory leak.

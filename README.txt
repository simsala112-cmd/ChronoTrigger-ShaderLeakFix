CHRONO TRIGGER (Steam, PC) - random crash fix
=============================================

Unofficial fan-made fix. Not made or endorsed by Square Enix. Use at your own risk.


WHAT IT FIXES

The Steam version crashes at random, usually while entering a new area, sometimes
after an hour and sometimes after a few minutes.

The cause is a memory leak. Every time you enter an area, the game compiles the same
shader about 136 times (once per sprite) and never releases any of them. The game is
a 32-bit program, so after enough area changes it runs out of memory and crashes.

This fix makes the game compile that shader once and reuse it. In testing, the
memory lost each time you enter an area dropped from about 10 MB to about 0.3 MB.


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
    engine helpers found, fix active
    compiled and now sharing: Shaders/example_Simple.vsh|Shaders/ShaderDrawPalettedTexture.fsh

If it says "imports not found: game left untouched", your game version differs from
the one this was made for, and the fix has switched itself off without changing anything.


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
- Tested on one PC only: a few short stress tests of repeated area changes.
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
5B829BF97C2264336F7EEE127FBCDA461DDF6F0FFC37E4703F1852291C245111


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

The fix never frees anything, so it cannot free something the game still uses.

To rebuild: install Visual Studio 2022 with the C++ desktop workload, open the
"x86 Native Tools Command Prompt", go to the folder with the source files and run
build.bat. Source: https://github.com/simsala112-cmd/ChronoTrigger-ShaderLeakFix

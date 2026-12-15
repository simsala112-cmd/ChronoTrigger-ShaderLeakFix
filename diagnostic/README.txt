CHRONO TRIGGER (Steam, PC) - crash fix, DIAGNOSTIC VERSION
==========================================================

This is the normal crash fix plus a crash log. Use it only to find out why the game
still crashes for you, then go back to the normal version.


HOW TO USE IT

1. Close the game.
2. In Steam: right-click CHRONO TRIGGER > Manage > Browse local files.
3. Replace version.dll there with the version.dll from this folder.
4. Play until the game crashes.
5. Press Win+R, type  %TEMP%  and press Enter. Find the file
       ct-shaderfix-diag.log
   and send it, together with a short note on what you were doing when it crashed.


OPTIONAL: TEST WITHOUT THE FIX

To see whether the fix itself plays a role, create an empty text file called
       ct-nofix.txt
in the game folder. The fix is then switched off and only the log is written. Play until
it crashes and send the log again. Delete ct-nofix.txt to switch the fix back on.


WHAT IS IN THE LOG

- Windows version, amount of RAM, graphics card and driver version
- whether the 4 GB patch is active, and how much memory the game uses over time
- names of loaded program files that are not part of Windows (for example overlays)
- if the game crashes: the error code and where in the program it happened

File names only, no folders, so your Windows user name is not in it. Nothing is sent
anywhere; the log stays on your PC until you send it yourself. You can read it in Notepad.


UNINSTALL

Delete version.dll from the game folder, or replace it with the normal version.


BUILDING IT YOURSELF

You need Visual Studio 2022 (or its Build Tools) with the C++ desktop tools.

1. Open the "x86 Native Tools Command Prompt for VS 2022" (the game is 32-bit).
2. Go to this folder and run build.bat. It creates version.dll.

Source files:
- shaderfix-diag.cpp   the fix, plus the calls into the crash log
- diag.h               the crash log
- version.def          the exported functions, passed on to the real Windows version.dll

SHA-256 of the released version.dll:
a20ee4841d9b452341d88bc0909e5f6d4c0fc5a455c40b577b8b7e7ef4853ff5
Your own build will have a different SHA-256, because the build time is stored in the file.

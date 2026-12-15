@echo off
rem Run from the "x86 Native Tools Command Prompt for VS 2022" (the game is 32-bit).
cl /nologo /O2 /Oy- /MT /LD /EHsc /W3 shaderfix-diag.cpp /link /DEF:version.def /OUT:version.dll /OPT:REF

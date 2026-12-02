@echo off
rem Compila o RADAR98.EXE com o Open Watcom no proprio Windows (rode o OWSETENV.BAT antes).
wcl386 -q -cc -bt=nt -l=nt_win -w4 -os -s -fe=RADAR98.EXE RADAR98.C wsock32.lib
wrc -q -bt=nt -r RADAR98.RC -fo=RADAR98.RES
wrc -q -bt=nt RADAR98.RES RADAR98.EXE
del RADAR98.OBJ
del RADAR98.RES

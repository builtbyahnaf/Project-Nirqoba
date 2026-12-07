@echo off
call "C:\Program Files\Microsoft Visual Studio8\BuildTools\VC\Auxiliary\Buildcvars64.bat" > /dev/null
cd /d "D:\Actual Project Files\Project Nirqobauild\p14probe"
cl /O2 /nologo empty.c /Fe:empty_c.exe > /dev/null
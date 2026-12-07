@echo off
cd %~dp0
title 编译
g++ -v
echo 请确认编译器版本，无异议请继续
pause > NUL
cls
echo 开始编译？&&pause > NUL
set YY=%date:~2,2%
set MM=%date:~5,2%
set DD=%date:~8,2%
set HH=%time:~0,2%
set MI=%time:~3,2%
echo 输出文件为：TouchKeyboard-%YY%%MM%%DD%%HH%%MI%%SS%.exe
md Output > NUL
windres touch_keyboard.rc -O coff -o touch_keyboard.o 
g++ touch_keyboard.cpp touch_keyboard.o -o Output\TouchKeyboard-%YY%%MM%%DD%%HH%%MI%%SS%.exe -Os -static -lshell32 -lcomctl32 -lkernel32 -luser32 -lgdi32 -mwindows
if exist "Output\TouchKeyboard-%YY%%MM%%DD%%HH%%MI%%SS%.exe" (
	echo 编译成功，压缩中
	"%~dp0bin\upx.exe" --best --force "Output\TouchKeyboard-%YY%%MM%%DD%%HH%%MI%%SS%.exe"
	echo 压缩结束，编译结果在编译目录下的 Output 文件夹
) else (
	echo 编译失败！
)
echo 编译结束，正在清理
del /Q touch_keyboard.o
pause
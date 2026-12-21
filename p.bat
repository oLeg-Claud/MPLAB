@echo off
set "MY_FILE=%2"

:: Если второй параметр не указан, ставим Data.h
if "%MY_FILE%"=="" set "MY_FILE=Data.h"

cd %1
cd "_I"
..\..\h2meta.exe %MY_FILE% MetaData.h Patern.h newFormat
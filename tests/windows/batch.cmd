@echo off
setlocal enabledelayedexpansion
set n=0
for /l %%i in (1,1,3) do (
  set /a n+=%%i
  echo %%i:!n!>>numbers.txt
)
if defined n (
  if exist numbers.txt (
    type numbers.txt | findstr 3:6 >matched.txt
  ) else (
    exit /b 8
  )
) else (
  exit /b 7
)
if !n!==0 (echo wrong) else (echo sum=!n!)
for /f "tokens=1,2 delims=:" %%a in (matched.txt) do echo fields=%%a+%%b
for /f "delims=" %%x in ('echo hello world') do echo nested=%%x
for %%x in (a b) do echo item=%%x
mkdir folder1
for /d %%d in (folder*) do echo dir=%%d
call :test skip last
exit /b 0
:test
shift
echo shifted=%1
goto :eof

@echo off
setlocal
rem ===========================================================================
rem  LotusBot Loader - Release x64 build (MSVC + KeyAuth 1.3 SDK)
rem  Output: bin\LotusLoader.exe
rem ===========================================================================
set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"
if not exist "%VCVARS%" (
  echo ERROR: Visual Studio 2022 Community not found at %VCVARS%
  exit /b 1
)
call "%VCVARS%" x64 >nul
if errorlevel 1 exit /b 1

cd /d "%~dp0"
if not exist bin mkdir bin
del /q bin\*.obj bin\*.res 2>nul

rc /nologo /fo bin\resource.res resource.rc
if errorlevel 1 (
  echo ERROR: resource compile failed
  exit /b 1
)

cl /nologo /std:c++17 /utf-8 /O2 /GL /MD /EHsc /W3 ^
  /DNDEBUG /DUNICODE /D_UNICODE /DCURL_STATICLIB /DSODIUM_STATIC /D_CRT_SECURE_NO_WARNINGS ^
  /I sdk /I sdk\lib /I sdk\lib\curl /I sdk\lib\libsodium ^
  main.cpp anti_debug.cpp bin\resource.res ^
  /Fo:bin\ /Fe:bin\LotusLoader.exe ^
  /link /LTCG /GUARD:CF /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /SUBSYSTEM:WINDOWS ^
  /LIBPATH:sdk /LIBPATH:sdk\lib\curl /LIBPATH:sdk\lib\libsodium ^
  library_x64.lib zlib.lib winhttp.lib urlmon.lib bcrypt.lib ^
  user32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib advapi32.lib ws2_32.lib crypt32.lib wldap32.lib normaliz.lib uuid.lib ^
  /NODEFAULTLIB:LIBCMT
if errorlevel 1 (
  echo ERROR: build failed
  exit /b 1
)
del /q bin\*.obj 2>nul
echo.
echo Build complete: %~dp0bin\LotusLoader.exe
exit /b 0

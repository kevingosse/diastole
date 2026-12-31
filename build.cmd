@echo off
rem Builds everything into build\. Extra arguments go to "cmake --build", for example: build.cmd --target diastole
setlocal
set "ROOT=%~dp0"
if not defined DIASTOLE_BUILD set "DIASTOLE_BUILD=%ROOT%build"
if not defined VSCMD_VER (
  for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
)
if not defined VSCMD_VER call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
rem Both only do something the first time. The compilers are about 415 MB.
node "%ROOT%toolchain\get.mjs" || exit /b 1
if not exist "%ROOT%kit\node_modules" call npm ci --prefix "%ROOT%kit" || exit /b 1
rem Set DIASTOLE_CORE to a folder with a finished engine core to build without Blood.
if defined DIASTOLE_CORE set "CORE=-DDIASTOLE_CORE=%DIASTOLE_CORE:\=/%"
if not exist "%DIASTOLE_BUILD%\build.ninja" (
  cmake -S "%ROOT%." -B "%DIASTOLE_BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl %CORE% || exit /b 1
)
cmake --build "%DIASTOLE_BUILD%" %*

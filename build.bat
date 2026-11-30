@echo off
setlocal
set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    echo Error: Visual Studio 64-bit vcvars64.bat not found.
    exit /b 1
)
call "%VCVARS%" >nul 2>&1
cl /nologo /W4 /O2 /MT /EHsc /LD dxgi_proxy.cpp /Fe:dxgi.dll /link /DEF:dxgi.def
if errorlevel 1 exit /b 1
echo Build succeeded: dxgi.dll (x64)

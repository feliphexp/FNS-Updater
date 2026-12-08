@echo off
echo ========================================
echo   Compilando FNS Updater (FNS Oficial)
echo ========================================
subst Z: /D >nul 2>&1
subst Z: "%~dp0."
C:\devkitPro\msys2\usr\bin\bash.exe -l "/z/build_fns.sh"
set EXITCODE=%ERRORLEVEL%
subst Z: /D >nul 2>&1
if %EXITCODE% EQU 0 (
    echo.
    echo [OK] FNS-Updater.nro compilado com sucesso!
) else (
    echo.
    echo [ERRO] Falha na compilacao. Codigo: %EXITCODE%
)
pause
exit /b %EXITCODE%

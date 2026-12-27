@echo off
rem Builds build\CS_MemViz.exe with g++ (MinGW / MSYS2). Visual Studio is not needed.
rem The build folder can be copied anywhere: the exe only needs the tracker folder next to it.
rem The ImGui files are compiled only the first time; delete the build folder to redo them.
setlocal
cd /d "%~dp0"
set "OUT=..\build"
if not exist "%OUT%\tracker" mkdir "%OUT%\tracker"

where g++ >nul 2>nul
if errorlevel 1 (
    echo g++ was not found. Install MSYS2 and add C:\msys64\ucrt64\bin to PATH.
    exit /b 1
)

set "IMGUI=imgui imgui_draw imgui_tables imgui_widgets imgui_impl_win32 imgui_impl_dx11"
set "TODO="
for %%f in (%IMGUI%) do if not exist "%OUT%\%%f.o" call set "TODO=%%TODO%% %%f"
if defined TODO (
    echo Compiling%TODO%
    rem "start /b" compiles them at the same time, "more" ends when all of them have ended.
    (for %%f in (%TODO%) do @start "" /b g++ -std=c++17 -O2 -c "src\%%f.cpp" -o "%OUT%\%%f.o") 2>&1 | more
)
for %%f in (%IMGUI%) do if not exist "%OUT%\%%f.o" exit /b 1

for %%f in (main memviz_runner memviz_runs) do (
    echo Compiling %%f.cpp
    g++ -std=c++17 -O2 -Wall -Wno-unknown-pragmas -c "src\%%f.cpp" -o "%OUT%\%%f.o" || exit /b 1
)

rem The icon of the app.
windres -I src src\memviz.rc -o "%OUT%\memviz_icon.o" || exit /b 1

g++ "%OUT%\*.o" -o "%OUT%\CS_MemViz.exe" -static -mwindows -ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lgdi32 -limm32 -lcomdlg32 -lole32
if errorlevel 1 (
    echo Linking failed. If CS_MemViz is open, close it and build again.
    exit /b 1
)

rem The app adds these to the student's program.
copy /y ..\tracker\tracker?*.h "%OUT%\tracker\" >nul || exit /b 1
echo Done: build\CS_MemViz.exe

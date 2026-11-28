@echo off
rem Offline park check: builds build\park_test.exe from the real src\parks.inl (engine stubbed), runs it for every
rem style (args: [seed number] [width height]) and draws build\parks.png with tools\park_draw.py.
setlocal
cd /d "%~dp0\.."
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build\tobj mkdir build\tobj
python -c "import re,io;s=io.open('src/ui.cpp',encoding='utf-8').read();i=s.index('std::vector<std::pair<PathSeg, int>> Noded(');j=s.index('\n}\n',i)+3;io.open('build/noded.inl','w',encoding='utf-8').write(s[i:j])" || exit /b 1
cl /nologo /O2 /MT /EHsc /utf-8 /std:c++17 /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /Ithird_party\imgui /Fobuild\tobj\ /Febuild\park_test.exe ^
  tools\park_test.cpp src\diag.cpp src\catalog.cpp src\planner.cpp src\i18n.cpp third_party\imgui\imgui.cpp third_party\imgui\imgui_draw.cpp third_party\imgui\imgui_widgets.cpp third_party\imgui\imgui_tables.cpp user32.lib >build\park_test_build.txt || (type build\park_test_build.txt & exit /b 1)
cd build
.\park_test.exe %*
python ..\tools\park_draw.py

# Builds the player package: build\release\DistrictPlanner-<version>.zip = dinput8.dll + INSTALL.txt.
# The DLL needs nothing else: static C runtime (/MT), only Windows' own DLLs (d3d11, d3dcompiler_47, user32, gdi32,
# ole32, shell32, imm32, kernel32), all game data read from the game's own files at run time.
# usage: powershell -NoProfile -File tools\make_release.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
if (-not $NoBuild) { & (Join-Path $root 'build.bat') | Out-Host; if ($LASTEXITCODE) { throw 'build failed' } }
$ver = (Select-String -Path src\version.h -Pattern '"(v[\d.]+)"').Matches[0].Groups[1].Value
$out = Join-Path $root "build\release"
$stage = Join-Path $out "stage"
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item build\dinput8.dll $stage
$txt = @"
District Planner $ver - mod for Workers & Resources: Soviet Republic

INSTALL (EN)
1. Copy dinput8.dll into the game folder, next to SOVIET64.exe
   (Steam: right click the game > Manage > Browse local files).
2. Start the game and load a save. The mod's buttons appear on the right; F8 opens the planner.
   Language: Settings (gear button). Remove the mod: delete dinput8.dll.

УСТАНОВКА (RU)
1. Скопируйте dinput8.dll в папку игры, рядом с SOVIET64.exe
   (Steam: правой кнопкой по игре > Управление > Просмотреть локальные файлы).
2. Запустите игру и загрузите сохранение. Кнопки мода появятся справа, F8 открывает планировщик.
   Язык: «Settings» (кнопка с шестерёнкой). Удалить мод: удалите dinput8.dll.

INSTALACJA (PL)
1. Skopiuj dinput8.dll do folderu gry, obok SOVIET64.exe.
2. Uruchom grę i wczytaj zapis. Przyciski moda są po prawej, F8 otwiera planer. Usunięcie: skasuj dinput8.dll.

INSTALLATION (FR)
1. Copiez dinput8.dll dans le dossier du jeu, à côté de SOVIET64.exe.
2. Lancez le jeu et chargez une partie. Les boutons du mod sont à droite, F8 ouvre le planificateur. Désinstaller : supprimez dinput8.dll.

INSTALACIÓN (ES)
1. Copie dinput8.dll en la carpeta del juego, junto a SOVIET64.exe.
2. Inicie el juego y cargue una partida. Los botones del mod están a la derecha, F8 abre el planificador. Desinstalar: borre dinput8.dll.

安装 (ZH)
1. 将 dinput8.dll 复制到游戏文件夹，与 SOVIET64.exe 放在一起。
2. 启动游戏并载入存档。模组按钮在右侧，F8 打开规划器。卸载：删除 dinput8.dll。

Needs: Windows 10/11 64-bit. Either launch button of the game works (DirectX 11.0 or 11.1).
Building works on game builds 1.1.1.13 (DirectX 11.1), Steam 26898154 (DirectX 11.1) and 26953348 (both).
Linux / Steam Deck (not tested): add  WINEDLLOVERRIDES="dinput8=n,b" %command%  to the game's launch options.
If another mod already uses dinput8.dll (some mod loaders do), only one of them can be installed.
Save before building. https://github.com/Jaroslawczyk/SovietRepubPlanner
"@
[IO.File]::WriteAllText((Join-Path $stage 'INSTALL.txt'), $txt, (New-Object Text.UTF8Encoding $true))
$zip = Join-Path $out "DistrictPlanner-$ver.zip"
Remove-Item $zip -ErrorAction SilentlyContinue
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
Remove-Item $stage -Recurse -Force
Get-Item $zip | Select-Object FullName, Length

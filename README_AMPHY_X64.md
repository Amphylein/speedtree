# Amphy SpeedTree 4.1 x64 — lokale Entwicklungsanleitung

Status: Quellcode-Kandidat, noch kein nativer Windows-Build in dieser
Bearbeitung und keine Abnahme der 87 SPT-Dateien. Keine neue SDK-LIB in
AC_work, WorldEditor-Renewal oder das ursprüngliche MartySama-Extern kopiert.
Der originale Fork-Branch bleibt unverändert. Die SDK-Lizenz/Notices und
Authorization-Funktionen des ursprünglichen 4.1-Zweigs bleiben unverändert.

## 1. Was geändert wurde
- CMake 3.25+, x64 MSVC, Z-up, statische LIB. C++17 für alten SDK-Code,
  keine private MSVC-STL-Allocator-API im neuen Ziel. Legacy CRT Debug
  /MTd + Iterator Debug 2, optional optimiertes /MTd Release oder separate
  konventionelle /MT Release-Builds. Keine abgeschalteten Debug-Prüfungen.
- Branch.cpp: null Branch-Span verwendet Anfang des Frequenzprofils statt 0/0.
  LibSpline_Source/IdvSpline.cpp: Eingabe vor float->int begrenzen, NaN,
  Inf, leere/konstante Kurven und degenerierte LUT-Samplingintervalle
  behandeln; Grenzen beim Aufbau der 500er Tabelle einhalten.
- Native Probe: SPT laden, Compute, finite Bounds, Branch-/Frond-Indizes
  und Leaf-Zentren; Spline-Regression inklusive NaN/Inf.
- Optionale Legacy-Adapter-Header für den tatsächlichen alten Metin2
  CPU-Leaf-Card/Static-Lighting/No-Wind-Renderer. Übersetzung der 4.1
  SIndexed/SLeaf/S360Billboard/SLodValues/SMapBank-Strukturen in Legacy-Sicht,
  32->16 Bit mit Limits, mehrere Strips mit degenerierten Verbindern,
  getrennte Branch-LOD-Indizes, CPU-Karten/Billboards. Mesh Leaves und
  separate Billboard-Texturen werden mit Diagnose abgelehnt. Keine
  GPU-Windportierung; die bestehende Konfiguration nutzt WRAPPER_USE_NO_WIND.
  Blattfarbe ist der erste Eckfarbwert (historischer Renderer: eine Farbe
  pro Blatt), Schatten-UVs ohne vorhandenen Shadow-Stream sind null.
- Native und Legacy-Probe als separate Prozesse je Asset/Seed, mit Timeout,
  CSV, SHA-256 und JSON. Installation verweigert fehlgeschlagenen Testreport.
- Lokale Overlay-Installation und Restore; kein Überschreiben des Extern-
  Junctions. Der Adapter ist **nicht** binär kompatibel mit der alten LIB.
- Source-Level-Abgleich: AC_work bf139fc9, WorldEditor-Renewal 14edab3;
  alle gezielt geprüften Wrapper-Textanker vorhanden. 324 synthetische
  Paritätsfälle der Strip-Kombination in JS geprüft (kein C++-Build).

## 2. Bauen (Visual Studio 2026 x64 Developer PowerShell)

```powershell
cd "$env:USERPROFILE\Desktop"
git clone --depth 1 --single-branch --branch feature/amphy-x64 https://github.com/Amphylein/speedtree.git SpeedTree41-dev
cd .\SpeedTree41-dev
cmake -S . -B build-x64 -G "Visual Studio 18 2026" -A x64 -DAMPHY_LEGACY_DEBUG_ABI=ON
cmake --build build-x64 --config Debug --parallel
ctest --test-dir build-x64 -C Debug --output-on-failure
```

Alternativ den bereits installierten unterstützten VS-Generator wählen
(cmake --help). Keine x86- oder /MDd-LIB in den WE einbauen.
Erwartete Ausgaben:
build-x64/Debug/SpeedTreeRT.lib,
build-x64/Debug/amphy-speedtree-test.exe,
build-x64/Debug/amphy-speedtree-legacy-test.exe,
build-x64/legacy/include/SpeedTreeRT.h (Adapter),
build-x64/legacy/include/SpeedTree41Native.h (native API).
Bei Compilerfehlern vollständige CMake/MSBuild-Diagnosen sichern; nicht die
alte SpeedTreeRT.lib überschreiben oder Iterator-Checks abschalten.

```powershell
dumpbin /headers .\build-x64\Debug\SpeedTreeRT.lib | Select-String 'machine'
dumpbin /directives .\build-x64\Debug\SpeedTreeRT.lib | Select-String 'ITERATOR_DEBUG_LEVEL|RuntimeLibrary' | Sort-Object -Unique
```

## 3. Cinnamonfern und vollständigen lokalen Bestand testen

```powershell
& .\build-x64\Debug\amphy-speedtree-test.exe "D:\ymir work\tree\n2_cinnamonfern_rt_03.spt" 1
& .\build-x64\Debug\amphy-speedtree-legacy-test.exe "D:\ymir work\tree\n2_cinnamonfern_rt_03.spt" 1
powershell -ExecutionPolicy Bypass -File .\tools\Test-SptCorpus.ps1 -TreeDirectory 'D:\ymir work\tree'
```

Erwartet: COMPUTE OK und LEGACY GEOMETRY PASS. Das sind Erwartungen, keine
bereits beobachteten Resultate. Für die bisherigen 87 SPT ergibt Seed 1
174 Probezeilen. Weitere Seeds im selben Developer PowerShell:

```powershell
& .\tools\Test-SptCorpus.ps1 -TreeDirectory 'D:\ymir work\tree' -Seeds @(1,2,7)
```

Falls ExecutionPolicy den direkten Aufruf blockiert, im aktuellen
PowerShell-Prozess Set-ExecutionPolicy -Scope Process Bypass verwenden.
Die Reports stehen in einem neuen reports-x64/spt-Debug-* Ordner.
Alle drei Cinnamonfern müssen enthalten sein. Fehlerhafte Modelle und
etwaige neue 4.1-API-Limits sind im CSV sichtbar; keine stille Geometrie-
Auslassung. Vergleiche Bounds, LODs, UV, Texturen und Kollisionen mit den 84
bisher funktionierenden SPTs; kein 1:1-Versprechen nur anhand ExitCode.

## 4. In den bereits gestagten WorldEditor integrieren (erst nach PASS)

Die folgende lokale Installation ist nur für den bereits vorhandenen
AC_work-editor-test Checkout gedacht. Sie ändert Debug|x64 Projekte und
Wrapper-Dateien, nicht die GitHub-Repositories und nicht Extern.
WorldEditor und Debugger schließen. Falls die frühere Cinnamonfern-
Sperrliste schon aktiv ist, den Forest-Guard vorher anhand seiner lokalen
Sicherung rückgängig machen, ohne andere Änderungen zu verlieren. Die
Nullpointer-Korrektur in Area.cpp darf bleiben.

```powershell
$AC = "$env:USERPROFILE\Desktop\AC_work-editor-test"
$Report = (Get-ChildItem .\reports-x64 -Directory |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1).FullName
$Report = Join-Path $Report 'summary.json'
powershell -ExecutionPolicy Bypass -File .\tools\Enable-WorldEditorSpeedTree41.ps1 -AC $AC -Report $Report
```

Das Skript prüft den Debug-Report, alle Asset-/Build-Hashes, Source-Anker,
legt neue lokale Adapter-Header und SpeedTree41Amphy.lib im isolierten
Overlay ab, passt die benötigten x64 Include-/Linkpfade an und sichert
alle bearbeiteten Dateien. Linker verwendet einen anderen LIB-Namen und
ignoriert die alte SpeedTreeRT.lib als Defaultlib. Die Legacy-Sicht
verwendet einen nur in diesem Overlay sichtbaren CSpeedTreeRT-Alias.
Die native SDK-LIB verwendet unverändert die eigentliche 4.1-API.
Alle Consumer müssen neu gebaut werden; keine alten .obj/.lib mischen.

```powershell
$Client = Join-Path $AC 'metin2_client\Srcs\Client'
$WE = Join-Path $Client 'WorldEditor\WorldEditor.vcxproj'
msbuild.exe $WE /t:Rebuild /m /p:Configuration=Debug /p:Platform=x64 "/p:SolutionDir=$Client/" "/bl:$env:TEMP\WorldEditor-SpeedTree41.binlog"
if ($LASTEXITCODE -ne 0) { throw 'WorldEditor rebuild failed; do not copy the EXE.' }
$Bin = Join-Path $Client 'bin\WorldEditor\x64\Debug'
Copy-Item "$Bin\WorldEditor_Debug_x64.exe" 'D:\ymir work\' -Force
Get-ChildItem "$Bin\*.pdb" | Copy-Item -Destination 'D:\ymir work\' -Force
Start-Process -FilePath 'D:\ymir work\WorldEditor_Debug_x64.exe' -WorkingDirectory 'D:\'
```

Die bestehende Physik-DLL und ihre Umgebungsvariablen bleiben wie zuvor.
Wüstenmap öffnen, alle drei Pflanzen ansehen, andere Maps, Schatten, LOD,
Kamera, Laden/Entladen, Tree-Vorschau, Map-Kopie speichern/reopen, AreaData
und Kollisionsdaten vergleichen. Der SDK-Adapter bildet CO_CAPSULE für
Legacy-Caller auf deren alten CO_CYLINDER-Pfad ab, keine neue physikalische
Kapselsemantik; Rotation ist über native API verfügbar, alte 4-Argument-
Caller übernehmen sie nicht. Neue AMPHYCOL-Kollision ist getrennt.
Das ist kein nachgewiesener Ersatz der alten DLL/LIB und keine
Client-Produktionsfreigabe. Alte SPT-Dateien bleiben unverändert.

## 5. Rollback
```powershell
powershell -ExecutionPolicy Bypass -File .\tools\Restore-WorldEditorSpeedTree41.ps1 -AC $AC
```
Danach erneut vollständigen WorldEditor-Rebuild, alte EXE/PDB übernehmen.
Restore prüft aktuelle Datei-Hashes, um spätere Änderungen nicht zu
überschreiben, und archiviert das Overlay. Wenn es nach dem Staging
andere lokale Änderungen gab, manuell abgleichen.

## 6. Optional: echte Release-ABI separat
```powershell
cmake -S . -B build-x64-mt -G "Visual Studio 18 2026" -A x64 -DAMPHY_LEGACY_DEBUG_ABI=OFF
cmake --build build-x64-mt --config Release --parallel
ctest --test-dir build-x64-mt -C Release --output-on-failure
```
Nur eigenständig prüfen. Ein konventioneller /MT Client benötigt auch
passende Release-ABI-Versionen aller anderen externen Bibliotheken.
Nicht im aktuellen /MTd WorldEditor oder optimierten Debug-ABI Client
verwenden. Ziel ist eine spätere separate Client-Portierung nach den
Map-/GUI-Gates.

## Offen
Native MSVC-2026-Kompilierung, die tatsächlichen 87 Assets und zusätzliche
Seeds, Vergleich mit altem SDK, D3D9Ex-Renderer-/Editor-Abnahme, echte
Release-ABI-Kette und möglicher C++20-SDK-Port. Legacy-Adapter unterstützt
nur die untersuchte aktive Renderer-Konfiguration, keine allgemeine
vollständige API-/ABI-Kompatibilität. Kein GPU-Wind, kein SPT-to-GR2-
Exporter in diesem Schritt. Diese Aufgaben gehören zur V1–V10-Roadmap
in AC_work README_VEGETATION.md.

## 2026-11-30 local acceptance update
User reports successful MSVC x64 Debug build, all 87 SPT native and legacy probes (174 cases at seed 1) after fixing the zero maximum branch radius division in Branch.cpp, and successful WorldEditor integration/map loading. This is user-reported local acceptance, not independent CI. The radius fix and diagnostic prints are now committed; PS 5.1 default path initialization moved after param. Additional seeds, exact geometry/UV/collision comparison, real release ABI and complete client migration remain open. Local build artifacts and assets are not published.

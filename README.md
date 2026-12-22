# TrueSync v1.0.1 – Tempo Correction

VST2- och VST3-effekt (64-bit) för Windows 7 och senare. VST2 för Ableton Live 9.6, VST3 för Live 10+ och andra program.
Byggd av 2F Productions (info@2f.se). Samma byggkedja som TrueTrigg: eget VST2-gränssnitt, CMake, GitHub Actions på
windows-2022 med Visual Studio 2022 (toolset v143), statisk runtime. VST3-delen byggs med Steinbergs VST 3 SDK (MIT-licens).

TrueSync läser det frilagda trumspåret, hittar taktslagen 1-2-3-4 och gör en grid (mall). Mallen appliceras sedan på alla
spår, som sparas som nya filer i 44,1 kHz 24 bitar med ett fast BPM.

## Filer

| Fil | Innehåll |
|---|---|
| `TrueSyncDSP.h` | Slag, taktslag, tidskarta, HUMANIZE, skarvpunkter (SPLICE), fasvokoder (SMOOTH), WAV/AIFF (ren C++) |
| `TrueSyncCore.h` | Gemensamt för VST2/VST3: griden, spårlistan, uppspelning, export, `.grid`-filen, sparat tillstånd |
| `TrueSync.cpp`, `TrueSyncVST3.cpp` | VST2- och VST3-versionen |
| `TrueSyncEditor.cpp` | Fönstret (GDI+) |
| `Manual.h` | Inforutans texter och manualen (ENG/SWE) |
| `TrueSyncTests.cpp`, `HostTests.cpp` | Tester som körs i bygget (HostTests provar även fönstret med musen) |
| `RenderGui.cpp` | Ritar fönstret till PNG-bilder |

Parametrarnas ordning får aldrig ändras (sparade projekt). Nya läggs sist.

## Installation

Hämta `TrueSync-win64` från senaste lyckade bygget under Actions. `TrueSync.dll` (VST2) läggs i Lives VST-mapp,
`TrueSync.vst3` (VST3) i `C:\Program Files\Common Files\VST3`.

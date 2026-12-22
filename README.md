# ROM Volume (VPX 10.9 plugin)

Adjusts the volume of the table's ROM sound only, saved per table. PuP videos, backglass sounds,
table sounds and the exciters are left alone. Works for every ROM, because it scales the sound the
emulator sends to VPX, not anything in the ROM.

- Menu: F12 > Plugin Settings > ROM Volume (0-200%, mute, show level).
- Keys: Windows+F6 up, Windows+F5 down, Windows+F4 mute. Change them in `romvolume.ini` ([Keys]).
- Levels are kept in `romlevels.ini`, next to the dll. 50% = -6 dB, 200% = +6 dB.
- Covers PinMAME, AltSound and VPMU ([Settings] Sources), and tables run by the SPIKE 2 VPX app: its engine plays
  the sound itself but rereads `%LOCALAPPDATA%\Spike2Vpx\audio.json` every half second, so the level is written there.
  It can only turn those down (the app stops at 100%), and the app's own volume is put back when the table ends.
- The Legacy VPX (used by the SPIKE 2 app) has its own copy of the dll; its `romvolume.ini` (package\romvolume-legacy.ini)
  points to the settings and levels of VPX 10.9. Copy a new dll to BOTH.
- Turning the plugin on in the menu needs a VPX restart (it must load before VPX's audio mixer).

Build: `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`, then `cmake --build build --config Release`.
Install: copy `build\Release\plugin-romvolume64.dll`, `package\plugin.cfg` and `package\romvolume.ini` to
`E:\pinball files\VPX 10.9\plugins\romvolume`.
Enable: `VPX 10.9 settings to install\Enable ROM Volume plugin.cmd`.
Test: copy the dll to an empty folder, then `build\Release\volume_test.exe <that folder>`.
Real tests: `test\spike2-app-test.ps1` (SPIKE 2 app) and `test\maker-test.ps1` (a list of tables).

Taito tables with a script error or a freeze on quit in VPX 10.9: see [docs/taito-tables.md](docs/taito-tables.md).

The headers in third_party come from github.com/vpinball/vpinball (plugin SDK).

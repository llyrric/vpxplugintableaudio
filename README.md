# ROM Volume

A [Visual Pinball X 10.9](https://github.com/vpinball/vpinball) plugin that changes the volume of a table's **ROM sound
only**: the music, speech and effects that come from the game's own ROM. Each table remembers its level.

- Adjust it in the game, from the F12 menu or with keys you choose.
- 0 to 200 %, plus mute. 50 % is -6 dB, 200 % is +6 dB.
- Table sounds, PuP videos, backglass sounds and exciters are left alone.
- Works with every ROM VPX's PinMAME plugin can play, because it scales the sound on its way to VPX and never touches the ROM.
- Also covers AltSound packs, and SPIKE 2 tables run by the [SPIKE 2 VPX app](https://github.com/ajbergh/spike2-vpx).

## Requirements

- Windows 64-bit and Visual Pinball X **10.9** (tested on 10.9.0 Beta, Rev. 7328, 64-bit BGFX). VPX 10.8 cannot load it.

## Install

### 1. Download

Get `ROMVolume.zip` from the [latest release](https://github.com/llyrric/vpxplugintableaudio/releases/latest). Before you extract it, right-click the zip,
choose Properties, tick **Unblock** if it is there, and press OK. (Or [build it yourself](#build-it-yourself).)

### 2. Copy to VPX

Close VPX. Extract the zip and copy the `romvolume` folder in it to the `plugins` folder of your VPX 10.9 folder (the one with `VPinballX.exe` or `VPinballX_BGFX64.exe`).
You then have, for example, `C:\vPinball\VPX 10.9\plugins\romvolume\plugin.cfg`.

### 3. Turn it on

With VPX closed, open `%APPDATA%\VPinballX\10.9\VPinballX.ini` in Notepad and add this at the end (if the section is
already there, only set `Enable`):

```ini
[Plugin.ROMVolume]
Enable = 1
```

Always restart VPX after turning the plugin on: it has to load before VPX's sound mixer.

### 4. Check it

Start a table with ROM sound, insert a coin, and press `Windows+F4`: the ROM goes silent and the level shows on the
playfield. Press it again to bring the sound back.

## Use

| Key | Action |
|---|---|
| `Windows+F6` | ROM volume up 5 % |
| `Windows+F5` | ROM volume down 5 % |
| `Windows+F4` | Mute / unmute |

Or open **F12 > Plugin Settings > ROM Volume**:

| Setting | What it does |
|---|---|
| ROM volume (%) | Level for this table, saved for next time |
| Mute ROM | Silent until you turn it off or close the table |
| Show level | Shows the level on the playfield when a key is pressed |

## Settings file

`romvolume.ini`, next to the dll. Changes apply at the next table start.

| Section | Setting | Meaning | Default |
|---|---|---|---|
| `[Settings]` | `Step` | Percent per key press (1-50) | `5` |
| | `Default` | Level of tables you never adjusted | `100` |
| | `Sources` | Plugins whose sound counts as the ROM | `PinMAME, AltSound, VPMU` |
| | `Folder` | Use the settings and levels of another ROM Volume folder (see below) | not set |
| `[Keys]` | `RomUp`, `RomDown`, `RomMute` | The keys | see above |

Write a key as modifiers + key, for example `RomUp = Ctrl+Shift+PageUp`, or `None` for no key. Modifiers: `Shift`, `Ctrl`,
`Alt`, `Windows`. Keys: `F1`-`F24`, `A`-`Z`, `0`-`9`, `NumPad0`-`NumPad9`, `VolumeUp`, `VolumeDown`, `VolumeMute`, `Add`,
`Subtract`, `PageUp`, `PageDown`, `Home`, `End`, `Insert`, `Delete`, `Up`, `Down`, `Left`, `Right`, `Pause`, `ScrollLock`.
A key used here no longer reaches the game, so do not pick one the table needs.

The levels are in `romlevels.ini`, made next to the dll the first time you change one. Delete a line to reset that table.

## SPIKE 2 tables

The SPIKE 2 VPX app starts its own VPX. If that is another VPX folder than the one above, install the plugin there too:

1. Copy the dll and `plugin.cfg` to its `plugins\romvolume` folder.
2. Copy `package\romvolume-legacy.ini` (also in the zip) there **as `romvolume.ini`**, and set `Folder` in it to your first
   `plugins\romvolume` folder. Both then share the same keys and levels.
3. If that VPX uses another `VPinballX.ini`, turn the plugin on there as well.

The app's own volume is the maximum on these tables, so they can be turned down but not above its 100 %. The app's
volume is put back when the table closes.

## Troubleshooting

Look for `ROMVolume` in `%APPDATA%\VPinballX\10.9\vpinball.log`.

| Problem | Try |
|---|---|
| Not in the Plugin Settings menu | Check the folder holds the dll and `plugin.cfg`, that `Enable = 1` is set, and restart VPX |
| The level changes but the sound does not | The log should say `Sound from plugin PinMAME: ROM`. If it does not, the table plays no ROM sound: some use their own recordings, or are missing ROM files |
| Music continues when muted | That music comes from the table or a PuP pack, not the ROM |
| A key does nothing | Another program uses it. The plugin keeps trying for a minute, then gives up: pick another key |
| A Taito table stops with a script error, or freezes on quit | See [Taito tables in VPX 10.9](docs/taito-tables.md) |

## Tested tables

Muting by key was measured on tables from Sega, Capcom, Premier, Gottlieb, Alvin G, Game Plan, Atari, Zaccaria, International
Concepts, Midway, Stern, Taito and Williams, and on Foo Fighters LE in the SPIKE 2 app. An actual AltSound pack has not been tested.

## Build it yourself

You need [Visual Studio 2022](https://visualstudio.microsoft.com/) with "Desktop development with C++",
[CMake](https://cmake.org/) 3.20 or newer, and [Git](https://git-scm.com/).

In PowerShell:

```powershell
git clone https://github.com/llyrric/vpxplugintableaudio.git
cd vpxplugintableaudio
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The plugin is now `build\Release\plugin-romvolume64.dll`. The VPX plugin headers it needs are included.

Then close VPX and copy the files, in the same PowerShell window. Change the first line to your VPX 10.9 folder (the one with `VPinballX.exe` or `VPinballX_BGFX64.exe`):

```powershell
$vpx = "C:\vPinball\VPX 10.9"
$to = "$vpx\plugins\romvolume"
New-Item -ItemType Directory -Force $to
Copy-Item build\Release\plugin-romvolume64.dll, package\plugin.cfg, package\romvolume.ini $to
```

## Update or remove

- **Update:** close VPX, download the latest release (or run `git pull` and build again) and copy the new dll over the old one (in both VPX folders if you
  use two). Keep your `romvolume.ini` and `romlevels.ini`.
- **Turn off:** set `Enable = 0` in `VPinballX.ini`. **Remove:** also delete the `plugins\romvolume` folder.

## For developers

`build\Release\volume_test.exe <folder with the dll and romvolume.ini>` runs the plugin in a simulated VPX. Use a copy, not
your real plugin folder. `test\maker-test.ps1` (a list of tables) and `test\spike2-app-test.ps1` measure the sound of the
real VPX; they contain paths of the author's cabinet, so edit them first.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE). The headers in `third_party` come from the plugin SDK of
[VPX](https://github.com/vpinball/vpinball) and keep their own license headers.

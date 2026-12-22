# Taito tables in VPX 10.9

Some Taito do Brasil tables stop with a script error in VPX 10.9, or start and then freeze VPX when you quit.
Neither problem comes from the ROM Volume plugin: the start error is the same with the plugin turned off.

Fixed and tested this way on VPX 10.9.0 Beta (Rev. 7328, Windows 64-bit) with the PinMAME plugin:

| Table | ROM | ROM Volume |
|---|---|---|
| Zarza (Taito do Brasil - 1982) v4 | `zarza` | works |
| Polar Explorer (Taito 1983) v4 | `polar` | works |
| Last Starfighter, The (Taito, 1983) v1.01 | `fireactd` | nothing to adjust: the table turns its ROM sound off and plays its own sounds |

Other tables with the same "NVram patch for Taito do Brasil tables by Pmax65" in their script should need the same
fix, but have not been tested.

## Do you need it?

- The table shows `Runtime error on line ...: Description unavailable` when it starts, and
- `%APPDATA%\VPinballX\10.9\vpinball.log` has this line just before the error:
  `WScript.Shell: RegRead(L"HKCU\\Software\\Freeware\\Visual PinMame\\globals\\nvram_directory") is not implemented`

## The easy way

You need the table, its ROM, and VPX 10.9 with the PinMAME plugin already working. Close VPX, download
`ROMVolume.zip` from the [latest release](https://github.com/llyrric/vpxplugintableaudio/releases/latest), extract it, open PowerShell in that folder and run this with your own two paths:

```powershell
powershell -ExecutionPolicy Bypass -File tools\fix-taito-table.ps1 -Table "C:\vPinball\Tables\Zarza (Taito do Brasil - 1982) v4.vpx" -Vpx "C:\vPinball\VPX 10.9\VPinballX.exe"
```

It answers `Fixed:` and the file it wrote. If it cannot find VPinMAME's nvram folder, add `-Nvram "C:\...\VPinMAME\nvram"`.

The script writes a corrected copy of the table's own script next to the table, with the same name and `.vbs` at the end.
VPX uses that file instead of the script inside the table. The `.vpx` is not changed. If there already was a `.vbs`,
it is kept as `.vbs.bak`. If the table's script is not what the tool expects, it changes nothing and says so.

## By hand

1. Extract the script: `VPinballX.exe -ExtractVBS "<table>.vpx"`. It appears next to the table as `<table>.vbs`.
   Keep that name. Make the changes below in it with a text editor.

2. In `Function GetNVramPath()`, replace the `Set WshShell` and `GetNVramPath` lines with this, using your own folder:

   ```vb
   GetNVramPath = "C:\vPinball\VPinMAME\nvram"
   On Error Resume Next
   Set WshShell = CreateObject("WScript.Shell")
   GetNVramPath = WshShell.RegRead("HKCU\Software\Freeware\Visual PinMame\globals\nvram_directory")
   On Error Goto 0
   ```

3. Below `Dim NVramPatchCoinCnt`, add:

   ```vb
   Dim NVramPatchMatchEnded
   ```

4. In `Sub NVramPatchExit`, remove the `Do ... Loop Until LampState(20) = 1` lines and change the `If`, so that this is left:

   ```vb
   If LampState(GameOverLampID) And NVramPatchMatchEnded Then
       Kill GetNVramPath + "\" + cGameName + ".nvb"
   End If
   ```

5. At the start of `Sub NVramPatchKeyCheck`, add:

   ```vb
   If LampState(GameOverLampID) = 0 Then
       NVramPatchMatchEnded = False
   ElseIf LampState(20) = 1 Then
       NVramPatchMatchEnded = True
   End If
   ```

## Check it

1. Start the table: no script error.
2. Insert a coin, wait a few seconds and quit: VPX closes at once.
3. Start it again: the credit is still there.

## Why it happens

- **Error at start:** the script reads VPinMAME's nvram folder from the registry with `WScript.Shell`. VPX 10.9 has its
  own `WScript.Shell`, which refuses `RegRead`.
- **Freeze on quit:** the script waits for lamp 20 to light, to be sure the match has ended before the ROM stops, as
  otherwise high scores and credits can be lost. In VPX 10.9 the ROM does not advance while the table closes, so if the
  lamp is off at that moment the wait never ends. The fix notes the lamp during normal play instead. If you quit before
  the match has ended, the backup from the start of the session is kept and used next time.

## Updating or undoing

Delete the `.vbs` to go back to the table's own script. Also delete it when you install a new version of the table:
VPX would otherwise keep using the old script. Then check whether the new version still needs the fix.

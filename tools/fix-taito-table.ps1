# Fixes Taito do Brasil tables whose script contains Pmax65's "NVram patch", for VPX 10.9.
# Writes the corrected script next to the table as "<table name>.vbs". The .vpx is not changed.
# See docs/taito-tables.md.
param(
    [Parameter(Mandatory)][string]$Table,   # the table's .vpx file
    [Parameter(Mandatory)][string]$Vpx,     # VPinballX.exe (10.9), used to extract the script
    [string]$Nvram                          # VPinMAME's nvram folder; found from the registry if left out
)
$ErrorActionPreference = 'Stop'
$Table = (Resolve-Path -LiteralPath $Table).ProviderPath
if ([IO.Path]::GetExtension($Table) -ne '.vpx') { throw "Not a .vpx file: $Table" }
if (-not $Nvram) {
    $Nvram = (Get-ItemProperty 'HKCU:\Software\Freeware\Visual PinMame\globals' -ErrorAction SilentlyContinue).nvram_directory
    if (-not $Nvram) { throw 'VPinMAME nvram folder not found in the registry: pass it with -Nvram' }
}
$Nvram = $Nvram.TrimEnd('\')
if (-not (Test-Path -LiteralPath $Nvram -PathType Container)) { throw "nvram folder not found: $Nvram" }

$vbs = [IO.Path]::ChangeExtension($Table, '.vbs')
$had = Test-Path -LiteralPath $vbs
if ($had) { $source = $vbs }
else {
    # Extract from a temporary copy, so that a table that needs no fix gets no .vbs
    $dir = Join-Path ([IO.Path]::GetTempPath()) ('taito-' + [guid]::NewGuid().ToString('N'))
    [void](New-Item -ItemType Directory -Path $dir)
    $copy = Join-Path $dir 'table.vpx'; $source = Join-Path $dir 'table.vbs'
    Copy-Item -LiteralPath $Table -Destination $copy
    $p = Start-Process -FilePath $Vpx -ArgumentList "-ExtractVBS `"$copy`"" -PassThru
    if (-not $p.WaitForExit(60000)) { $p.Kill(); throw 'VPX did not finish extracting the script' }
    if (-not (Test-Path -LiteralPath $source)) { throw 'VPX did not extract the script' }
}
$latin1 = [Text.Encoding]::GetEncoding(28591)   # keeps every byte of the script as it is
$s = [IO.File]::ReadAllText($source, $latin1)
if (-not $had) { Remove-Item -LiteralPath $copy, $source; Remove-Item -LiteralPath $dir }
if ($s -match 'NVramPatchMatchEnded') { 'Already fixed: ' + $vbs; return }

function Replace-Once([string]$text, [string]$pattern, [scriptblock]$by, [string]$what) {
    $m = [regex]::Matches($text, $pattern)
    if ($m.Count -ne 1) { throw "This script is different ($what found $($m.Count) times): nothing was changed. See the manual steps in docs/taito-tables.md" }
    $text.Substring(0, $m[0].Index) + (& $by $m[0]) + $text.Substring($m[0].Index + $m[0].Length)
}
$s = Replace-Once $s '(?i)([ \t]*Set WshShell = CreateObject\("WScript\.Shell"\)[ \t]*\r?\n)([ \t]*GetNVramPath = WshShell\.RegRead\([^\r\n]*\r?\n)' {
    param($m)
    "    ' VPX 10.9 refuses RegRead, so this folder is used when the registry cannot be read`r`n    GetNVramPath = `"$Nvram`"`r`n    On Error Resume Next`r`n" +
    $m.Groups[1].Value + $m.Groups[2].Value + "    On Error Goto 0`r`n" } 'GetNVramPath'
$s = Replace-Once $s '(?i)[ \t]*If LampState\(GameOverLampID\) ?Then[ \t]*\r?\n[ \t]*(Kill [^\r\n]*)\r?\n[ \t]*Do[ \t]*\r?\n[ \t]*LampTimer_Timer[^\r\n]*\r?\n[ \t]*Loop Until LampState\(20\) = 1[^\r\n]*\r?\n[ \t]*End If' {
    param($m)
    "    ' VPX 10.9 stops the ROM while the table closes, so waiting here for lamp 20 could hang VPX.`r`n" +
    "    ' NVramPatchKeyCheck notes during play that the match has ended. If it has not, the backup is kept.`r`n" +
    "    If LampState(GameOverLampID) And NVramPatchMatchEnded Then`r`n        " + $m.Groups[1].Value + "`r`n    End If" } 'the wait in NVramPatchExit'
$s = Replace-Once $s '(?i)Dim NVramPatchCoinCnt[ \t]*\r?\n' { param($m) $m.Value + "Dim NVramPatchMatchEnded`r`n" } 'Dim NVramPatchCoinCnt'
$s = Replace-Once $s '(?i)Sub NVramPatchKeyCheck[ \t]*\r?\n' {
    param($m)
    $m.Value + "    If LampState(GameOverLampID) = 0 Then`r`n        NVramPatchMatchEnded = False`r`n    ElseIf LampState(20) = 1 Then`r`n        NVramPatchMatchEnded = True`r`n    End If`r`n" } 'NVramPatchKeyCheck'

if ($had) {
    $bak = $vbs + '.bak'
    if (Test-Path -LiteralPath $bak) { throw "Backup already exists, nothing was changed: $bak" }
    Copy-Item -LiteralPath $vbs -Destination $bak
}
[IO.File]::WriteAllText($vbs, $s, $latin1)
'Fixed: ' + $vbs

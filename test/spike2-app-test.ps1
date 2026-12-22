# Real test with a table run by the SPIKE 2 VPX app: presses the ROM volume keys and measures the engine's sound.
# Uses a copy of the VPX settings (in build\), so the real ones are not changed. Run it outside of the Claude app sandbox.
param([string]$Game = 'foo_fighters_le')
. "$PSScriptRoot\meter-lib.ps1"
Add-Type -Namespace T -Name U -MemberDefinition '[DllImport("user32.dll")]public static extern void keybd_event(byte k,byte s,uint f,IntPtr e);[DllImport("user32.dll")]public static extern bool SetForegroundWindow(IntPtr h);'
$out = Join-Path (Split-Path $PSScriptRoot) 'build\spike2-app-test.txt'
function Say($t) { $l = '{0:HH:mm:ss} {1}' -f (Get-Date), $t; $l; Add-Content $out $l }
Set-Content $out ''
$real = "$env:APPDATA\VPinballX\10.9\VPinballX.ini"
$t = [IO.File]::ReadAllText($real)
Say "real settings: ROMVolume section present = $($t -match '\[Plugin\.ROMVolume\]')"
foreach ($n in 'SSFImpact','TeensyFX') { $t = [regex]::Replace($t, "(?ms)(^\[Plugin\.$n\][^\[]*?^Enable[ \t]*=)[^\r\n]*", '${1} 0') }
$t = [regex]::Replace($t, '(?ms)^\[Plugin\.ROMVolume\][^\[]*', '') + "`r`n`r`n[Plugin.ROMVolume]`r`nEnable = 1`r`n"
$ini = Join-Path (Split-Path $PSScriptRoot) 'build\spike2-test.ini'
[IO.File]::WriteAllText($ini, $t)
$json = "$env:LOCALAPPDATA\Spike2Vpx\audio.json"
function Json { if (Test-Path $json) { [IO.File]::ReadAllText($json) } else { '(no file)' } }
Say "audio.json before: $(Json)"
$setup = [IO.File]::ReadAllText("$env:LOCALAPPDATA\Spike2Vpx\setup.json") | ConvertFrom-Json
$g = $setup.games | Where-Object title -eq $Game | Select-Object -First 1
if (-not $g) { Say "game $Game not paired"; exit 1 }
function Q($s) { '"' + ($s -replace '(\\*)"', '$1$1\"') + '"' }
$a = '-NoProfile -ExecutionPolicy Bypass -File {0} -Card {1} -Table {2} -AppGame {3} -VpxArguments {4}' -f (Q "$env:LOCALAPPDATA\Programs\SPIKE 2 VPX\Play-Spike2Vpx.ps1"), (Q $g.image), (Q $g.table), (Q $g.title), (Q ('-Ini "' + $ini + '"'))
$launcher = Start-Process powershell -ArgumentList $a -PassThru -WindowStyle Hidden -RedirectStandardOutput "$out.launcher.txt" -RedirectStandardError "$out.launcher-err.txt"
$sw = [Diagnostics.Stopwatch]::StartNew(); $vpx = $null
while ($sw.Elapsed.TotalSeconds -lt 150 -and -not $launcher.HasExited) {
    $vpx = Get-Process VPinballX_BGFX64 -ErrorAction SilentlyContinue | Where-Object MainWindowHandle -ne 0 | Select-Object -First 1
    if ($vpx) { break }; Start-Sleep -Milliseconds 500 }
if (-not $vpx) { Say 'VPX did not open'; exit 1 }
Say "VPX open after $([int]$sw.Elapsed.TotalSeconds) s"; Start-Sleep 25
function Key([byte[]]$k) { foreach ($x in $k) { [T.U]::keybd_event($x,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 60 }; [array]::Reverse($k); foreach ($x in $k) { [T.U]::keybd_event($x,0,2,[IntPtr]::Zero) }; Start-Sleep -Milliseconds 120 }
function Measure-Step($label) {
    Start-Sleep -Milliseconds 900; $e = @(Get-Process s2v-engine -ErrorAction SilentlyContinue); $max = -1.0; $w = [Diagnostics.Stopwatch]::StartNew(); $next = 0
    while ($w.Elapsed.TotalSeconds -lt 9) {
        if ($w.Elapsed.TotalSeconds -ge $next) { [void][T.U]::SetForegroundWindow($vpx.MainWindowHandle); Key @(0x35); $next += 3 }   # 5 = coin: a sound to measure
        foreach ($p in $e) { $max = [math]::Max($max, [Met]::Peak([uint32]$p.Id)) }; Start-Sleep -Milliseconds 15 }
    Say ("{0,-22} engine peak {1:N4}   audio.json {2}" -f $label, $max, (Json)) }
Measure-Step 'start (100%)'
1..10 | ForEach-Object { Key @(0x5B,0x74) }; Measure-Step 'Windows+F5 x10 (50%)'
Key @(0x5B,0x73); Measure-Step 'Windows+F4 (mute)'
Key @(0x5B,0x73); Measure-Step 'Windows+F4 (50% again)'
1..10 | ForEach-Object { Key @(0x5B,0x75) }; Measure-Step 'Windows+F6 x10 (100%)'
Key @(0x5B,0x74); Say "one down before closing: $(Json)"
[void]$vpx.CloseMainWindow(); [void]$vpx.WaitForExit(20000); Say "VPX closed itself: $($vpx.HasExited)"
Say "audio.json after: $(Json)"
if (-not $launcher.WaitForExit(40000)) { Say 'launcher still running' }
Select-String -Path "$env:APPDATA\VPinballX\10.9\vpinball.log" -Pattern 'ROMVolume' | ForEach-Object { Say $_.Line }
Say 'DONE'

# Plays each table in turn, drops coins for sound, and measures VPX's output with the ROM on, muted by key, and on again.
# The settings copy ($Ini) must have the playfield volume at 0, so that only the ROM is heard. List: one .vpx path per line.
param([string]$List, [string]$Ini, [string]$Out)
. "$PSScriptRoot\meter-lib.ps1"
Add-Type -Namespace T -Name U -MemberDefinition '[DllImport("user32.dll")]public static extern void keybd_event(byte k,byte s,uint f,IntPtr e);[DllImport("user32.dll")]public static extern bool SetForegroundWindow(IntPtr h);'
$log = "$env:APPDATA\VPinballX\10.9\vpinball.log"
function Key([byte[]]$k) { foreach ($x in $k) { [T.U]::keybd_event($x,0,0,[IntPtr]::Zero); Start-Sleep -Milliseconds 80 }; [array]::Reverse($k); foreach ($x in $k) { [T.U]::keybd_event($x,0,2,[IntPtr]::Zero) }; Start-Sleep -Milliseconds 80 }
function Tail-Log([long]$from) { $fs = [IO.File]::Open($log,'Open','Read','ReadWrite,Delete'); try { if ($fs.Length -lt $from) { $from = 0 }; [void]$fs.Seek($from,'Begin'); (New-Object IO.StreamReader($fs)).ReadToEnd() } finally { $fs.Dispose() } }
function Peak($p, $sec) { $m = -1.0; $w = [Diagnostics.Stopwatch]::StartNew(); $next = 0
    while ($w.Elapsed.TotalSeconds -lt $sec -and -not $p.HasExited) {
        if ($w.Elapsed.TotalSeconds -ge $next) { $p.Refresh(); if ($p.MainWindowHandle -ne 0) { [void][T.U]::SetForegroundWindow($p.MainWindowHandle) }; Key @(0x35); Key @(0x31); $next += 2 }
        $m = [math]::Max($m, [Met]::Peak([uint32]$p.Id)); Start-Sleep -Milliseconds 15 }
    [math]::Round($m, 4) }
foreach ($table in Get-Content -LiteralPath $List -Encoding UTF8) {
    if (-not $table.Trim()) { continue }
    $name = [IO.Path]::GetFileNameWithoutExtension($table); $from = (Get-Item -LiteralPath $log).Length
    $p = Start-Process 'E:\pinball files\VPX 10.9\VPinballX.exe' -ArgumentList "-Ini `"$Ini`" -Play `"$table`"" -PassThru
    $w = [Diagnostics.Stopwatch]::StartNew(); $text = ''
    while ($w.Elapsed.TotalSeconds -lt 60 -and -not $p.HasExited) { Start-Sleep -Milliseconds 500; $text = Tail-Log $from; if ($text -match 'Startup done') { break } }
    $r = 'did not start'
    if ($text -match 'Startup done') {
        Start-Sleep 6
        $a = Peak $p 4; Key @(0x5B,0x73); Start-Sleep -Milliseconds 800; $b = Peak $p 4; Key @(0x5B,0x73); Start-Sleep -Milliseconds 800; $c = Peak $p 4
        $text = Tail-Log $from
        $src = ([regex]::Matches($text, 'Sound from plugin (\w+): (ROM|not)') | ForEach-Object { $_.Groups[1].Value + '=' + $_.Groups[2].Value }) -join ' '
        $v = if ($src -notmatch '=ROM') { 'NO ROM SOUND' } elseif ($a -le 0 -and $c -le 0) { 'SILENT' } elseif ($b -le 0) { 'OK' } else { 'CHECK' }
        $r = "$v  on $a  muted $b  on $c  [$src]"
    }
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    Start-Sleep 1
    $l = "{0,-60} {1}" -f $name, $r; $l; Add-Content -LiteralPath $Out $l -Encoding UTF8
}

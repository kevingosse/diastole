# Measures apps side by side, all in the same way: same screen, same window size, nothing in front of them, one at a time, in
# rounds that go through the list forwards and backwards. Needs PowerShell 7 and a quiet PC.
#
#   pwsh bench.ps1 apps.json out.json [-Rounds 4] [-Seconds 8] [-X -7680] [-Y 0] [-Shots folder] [-Only name,name] [-Quiet 12]
#
# While other programs use more than `Quiet` % of the PC, it waits, for as long as `Patience` seconds per app.
#
# apps.json: [{ "name": "...", "exe": "...", "args": ["..."], "cwd": "..." }]. Frames are counted by frames.exe, from outside and
# before the CPU is measured, so that counting them costs nobody anything.
param([Parameter(Mandatory)][string]$Apps, [Parameter(Mandatory)][string]$Out, [int]$Rounds = 4, [int]$Seconds = 8, [int]$X = 0, [int]$Y = 0, [int]$Width = 2400, [int]$Height = 1600, [int]$SettleMs = 4000, [string]$Shots = '', [double]$Quiet = 12, [int]$Patience = 600, [string[]]$Only = @(), [string]$Frames = "$PSScriptRoot\frames.exe")
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class Win {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int t, uint flags);
  [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int a, out int v, int s);
  public static IntPtr Find(HashSet<uint> pids) { IntPtr found = IntPtr.Zero; long best = 0; EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (!pids.Contains(p) || !IsWindowVisible(h)) return true; int cloaked; DwmGetWindowAttribute(h, 14, out cloaked, 4); RECT r; GetWindowRect(h, out r); long area = (long)(r.R - r.L) * (r.B - r.T); if (cloaked == 0 && area > 90000 && area > best) { best = area; found = h; } return true; }, IntPtr.Zero); return found; }
}
'@
[void][Win]::SetProcessDpiAwarenessContext([IntPtr](-4))
# The app's process and those it started. Windows reuses process numbers, so only what is younger than the app can be its child.
function Get-Tree([int]$root) {
  $all = Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId, CreationDate
  $born = ($all | Where-Object ProcessId -eq $root).CreationDate
  $set = [Collections.Generic.HashSet[uint32]]::new(); [void]$set.Add([uint32]$root)
  do { $n = $set.Count; foreach ($p in $all) { if ($set.Contains($p.ParentProcessId) -and $born -and $p.CreationDate -ge $born) { [void]$set.Add($p.ProcessId) } } } while ($set.Count -ne $n)
  , $set
}
# CPU time in ms of the app and of Windows' compositor, private memory in MB; time in ms of when that was read.
function Get-Usage($tree) {
  $rows = Get-CimInstance Win32_PerfRawData_PerfProc_Process -Property IDProcess, Name, PercentProcessorTime, WorkingSetPrivate, Timestamp_Sys100NS
  $u = @{ cpu = 0.0; dwm = 0.0; memory = 0.0; idle = 0.0; at = 0.0 }
  foreach ($r in $rows) {
    $u.at = [double]$r.Timestamp_Sys100NS / 1e4
    if ($r.Name -eq '_Total') { continue }
    if ($r.IDProcess -eq 0) { $u.idle = [double]$r.PercentProcessorTime / 1e4; continue }
    if ($r.Name -like 'dwm*') { $u.dwm += [double]$r.PercentProcessorTime / 1e4 }
    if ($tree.Contains([uint32]$r.IDProcess)) { $u.cpu += [double]$r.PercentProcessorTime / 1e4; $u.memory += [double]$r.WorkingSetPrivate / 1MB }
  }
  $u
}
$list = @(Get-Content $Apps -Raw | ConvertFrom-Json) | Where-Object { !$Only -or $Only -contains $_.name }
$results = @()
for ($round = 0; $round -lt $Rounds; $round++) {
  $order = @($list); if ($round % 2) { [array]::Reverse($order) }
  foreach ($app in $order) {
    $wait = [Diagnostics.Stopwatch]::StartNew(); $calm = 0
    while ($calm -lt 3 -and $wait.Elapsed.TotalSeconds -lt $Patience) { $busy = (Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime; if ($busy -le $Quiet) { $calm++ } else { $calm = 0 }; Start-Sleep -Milliseconds 700 }
    $start = [Diagnostics.ProcessStartInfo]::new($app.exe); $start.UseShellExecute = $false; $start.RedirectStandardOutput = $true; $start.RedirectStandardError = $true
    foreach ($a in $app.args) { $start.ArgumentList.Add($a) }
    if ($app.cwd) { $start.WorkingDirectory = $app.cwd }
    $clock = [Diagnostics.Stopwatch]::StartNew(); $p = [Diagnostics.Process]::Start($start); $null = $p.StandardOutput.ReadToEndAsync(); $null = $p.StandardError.ReadToEndAsync()
    $h = [IntPtr]::Zero; while ($h -eq [IntPtr]::Zero -and $clock.ElapsedMilliseconds -lt 15000 -and !$p.HasExited) { $h = [Win]::Find((Get-Tree $p.Id)); [Threading.Thread]::Sleep(20) }
    if ($h -eq [IntPtr]::Zero) { Write-Host "$($app.name): no window"; continue }
    Start-Sleep -Milliseconds 700
    $w = [Win+RECT]::new(); $c = [Win+RECT]::new()
    for ($k = 0; $k -lt 2; $k++) { [void][Win]::GetWindowRect($h, [ref]$w); [void][Win]::GetClientRect($h, [ref]$c); [void][Win]::SetWindowPos($h, [IntPtr](-1), $X + 40, $Y + 40, $Width + ($w.R - $w.L) - $c.R, $Height + ($w.B - $w.T) - $c.B, 0x10); Start-Sleep -Milliseconds 200 }
    [void][Win]::GetClientRect($h, [ref]$c)
    Start-Sleep -Milliseconds $SettleMs
    $f = (& $Frames ([int64]$h) 3) -split ' '
    Start-Sleep -Milliseconds 500
    $tree = Get-Tree $p.Id
    for ($try = 0; $try -lt 3; $try++) {
      $a = Get-Usage $tree; Start-Sleep -Seconds $Seconds; $b = Get-Usage $tree
      $ms = $b.at - $a.at; $all = [Environment]::ProcessorCount
      $others = [math]::Round(($all - ($b.idle - $a.idle) / $ms - ($b.cpu - $a.cpu) / $ms) / $all * 100, 1)
      if ($others -le $Quiet) { break }
      Start-Sleep -Seconds 3
    }
    $gpu = 0.0; $dwmGpu = 0.0; $n = 0; $dwmIds = @((Get-Process dwm).Id)
    try { foreach ($set in (Get-Counter '\GPU Engine(*)\Utilization Percentage' -SampleInterval 1 -MaxSamples 3)) { $n++; foreach ($s in $set.CounterSamples) { if ($s.InstanceName -match 'pid_(\d+)_') { $id = [uint32]$Matches[1]; if ($tree.Contains($id)) { $gpu += $s.CookedValue } elseif ($dwmIds -contains $id) { $dwmGpu += $s.CookedValue } } } } } catch {}
    if ($n) { $gpu /= $n; $dwmGpu /= $n }
    if ($Shots -and $round -eq 0) { [void][Win]::GetWindowRect($h, [ref]$w); $m = [Drawing.Bitmap]::new($w.R - $w.L, $w.B - $w.T); $g = [Drawing.Graphics]::FromImage($m); $dc = $g.GetHdc(); [void][Win]::PrintWindow($h, $dc, 2); $g.ReleaseHdc($dc); $m.Save((Join-Path $Shots "$($app.name -replace '[^\w-]+', '-').png")); $g.Dispose(); $m.Dispose() }
    $r = [pscustomobject]@{ name = $app.name; round = $round; fps = [double]$f[0]; gap = [double]$f[1]; gap95 = [double]$f[2]; longest = [double]$f[3]; cpu = [math]::Round(($b.cpu - $a.cpu) / $ms * 100, 1); dwm = [math]::Round(($b.dwm - $a.dwm) / $ms * 100, 1); memory = [math]::Round($b.memory, 1); processes = $tree.Count; gpu = [math]::Round($gpu, 1); dwmGpu = [math]::Round($dwmGpu, 1); others = $others; size = "$($c.R)x$($c.B)" }
    $results += $r; $results | ConvertTo-Json -Depth 3 | Set-Content $Out
    Write-Host ("{0,-26} {1,6} fps (95 % {2,5} ms, longest {3,5})  CPU {4,6} %  compositor {5,5} %  {6,6} MB  {7} processes  GPU {8,5} %, compositor {9,5} %  rest of the PC {10} %  {11}" -f $r.name, $r.fps, $r.gap95, $r.longest, $r.cpu, $r.dwm, $r.memory, $r.processes, $r.gpu, $r.dwmGpu, $r.others, $r.size)
    [void][Win]::PostMessageW($h, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    if (!$p.WaitForExit(3000)) { foreach ($q in $tree) { try { Stop-Process -Id $q -Force -ErrorAction Stop } catch {} } }
    Start-Sleep -Milliseconds 700
  }
}
Write-Host ''
$results | Group-Object name | ForEach-Object { $g = $_.Group; $mid = { param($k) $v = @($g.$k | Sort-Object); $v[[math]::Floor(($v.Count - 1) / 2)] }; Write-Host ("{0,-26} median of {1}: {2,6} fps  CPU {3,6} % ({4} to {5})  memory {6,6} MB  GPU {7,5} %" -f $_.Name, $g.Count, (& $mid fps), (& $mid cpu), ($g.cpu | Measure-Object -Minimum).Minimum, ($g.cpu | Measure-Object -Maximum).Maximum, (& $mid memory), (& $mid gpu)) }

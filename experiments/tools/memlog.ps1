# Starts an app, samples its memory while it runs, takes screenshots, then stops it.
param([Parameter(Mandatory)][string]$Exe,[string]$Dir='.',[int]$Seconds=30,[int]$EveryMs=2000,[string]$ShotAt='',[string]$ShotOut='shot',[string[]]$ExeArgs=@(),[string]$Csv='')
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class M { [StructLayout(LayoutKind.Sequential)] public struct C { public uint cb,pf; public UIntPtr pws,ws,qpp,qp,qnp,qn,pfu,ppfu,priv,pwsPriv; public ulong shared; }
 [DllImport("psapi.dll")] public static extern bool GetProcessMemoryInfo(IntPtr h, ref C c, uint cb);
 public static double[] Get(IntPtr h){ C c=new C(); c.cb=(uint)Marshal.SizeOf(typeof(C)); GetProcessMemoryInfo(h,ref c,c.cb); return new double[]{ (double)c.pwsPriv/1048576,(double)c.priv/1048576,(double)c.ws/1048576 }; }
 public delegate bool P(IntPtr h, IntPtr l); [DllImport("user32.dll")] public static extern bool EnumWindows(P p, IntPtr l); [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid); [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h); [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out R r); [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr d, uint f); [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v); public struct R { public int L,T,Rr,B; }
 public static IntPtr Find(uint pid){ IntPtr f=IntPtr.Zero; EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h,out p); R r; if(p==pid&&IsWindowVisible(h)&&GetClientRect(h,out r)&&r.Rr>100){f=h;return false;} return true; },IntPtr.Zero); return f; } }
'@
[void][M]::SetProcessDpiAwarenessContext([IntPtr](-4)); $a=@{FilePath=$Exe;WorkingDirectory=$Dir;PassThru=$true}; if($ExeArgs.Count){$a.ArgumentList=$ExeArgs}; $p=Start-Process @a; $sw=[Diagnostics.Stopwatch]::StartNew(); $shots=@($ShotAt -split ',' | Where-Object {$_} | ForEach-Object {[int]$_}); $k=0; $rows=@(); $cpu0=$null
function Shot($n){ $h=[M]::Find([uint32]$p.Id); if($h -eq [IntPtr]::Zero){return}; $r=New-Object M+R; [void][M]::GetClientRect($h,[ref]$r); $b=New-Object Drawing.Bitmap $r.Rr,$r.B; $g=[Drawing.Graphics]::FromImage($b); $d=$g.GetHdc(); [void][M]::PrintWindow($h,$d,3); $g.ReleaseHdc($d); $w=[Math]::Min(1300,$r.Rr); $s=New-Object Drawing.Bitmap $b,(New-Object Drawing.Size $w,([int]($r.B*$w/$r.Rr))); $s.Save("$ShotOut.$n.png"); $s.Dispose(); $g.Dispose(); $b.Dispose() }
$next=0; while($sw.ElapsedMilliseconds -lt $Seconds*1000){ if($p.HasExited){ "exited with code $($p.ExitCode) after $($sw.ElapsedMilliseconds) ms"; break }
 if($k -lt $shots.Count -and $sw.ElapsedMilliseconds -ge $shots[$k]){ Shot $shots[$k]; $k++ }
 if($sw.ElapsedMilliseconds -ge $next){ $m=[M]::Get($p.Handle); $p.Refresh(); $c=$p.TotalProcessorTime.TotalMilliseconds; $t=$sw.ElapsedMilliseconds; $pc= if($null -ne $cpu0){ [Math]::Round(100*($c-$cpu0)/($t-$t0),1) } else { '' }; $cpu0=$c; $t0=$t; $rows+=[pscustomobject]@{s=[Math]::Round($t/1000,1);PrivWS=[Math]::Round($m[0],1);Commit=[Math]::Round($m[1],1);WS=[Math]::Round($m[2],1);CpuPctOfCore=$pc}; $next+=$EveryMs }
 Start-Sleep -Milliseconds 20 }
if(-not $p.HasExited){ Stop-Process -Id $p.Id -Force }; if($Csv){$rows|Export-Csv $Csv -NoTypeInformation}; $rows | Format-Table -AutoSize | Out-String -Width 200

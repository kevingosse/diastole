param([Parameter(Mandatory)][string]$Exe,[string[]]$ExeArgs=@(),[string]$Label='app',[int]$Runs=3,[int]$SettleMs=3000,[int]$IdleMs=5000,[string]$Shot='',[string]$Cwd='',[int]$MinColors=6)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class W {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
  [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr h, int a, out int v, int s);
  public struct RECT { public int L,T,R,B; }
  [DllImport("user32.dll")] public static extern IntPtr GetDC(IntPtr h);
  [DllImport("user32.dll")] public static extern int ReleaseDC(IntPtr h, IntPtr dc);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x,int y,int cx,int cy,uint f);
  [DllImport("gdi32.dll")] public static extern IntPtr CreateCompatibleDC(IntPtr h);
  [DllImport("gdi32.dll")] public static extern bool DeleteDC(IntPtr h);
  [DllImport("gdi32.dll")] public static extern bool DeleteObject(IntPtr h);
  [DllImport("gdi32.dll")] public static extern IntPtr SelectObject(IntPtr dc, IntPtr o);
  [DllImport("gdi32.dll")] public static extern bool StretchBlt(IntPtr d,int x,int y,int w,int h,IntPtr s,int sx,int sy,int sw,int sh,uint rop);
  [DllImport("gdi32.dll")] public static extern IntPtr CreateDIBSection(IntPtr dc, ref BMI b, uint u, out IntPtr bits, IntPtr s, uint o);
  [StructLayout(LayoutKind.Sequential)] public struct BMI { public int size,w,h; public short planes,bpp; public int comp,img,xp,yp,used,imp; public int c; }
  // distinct colours in the client area as really shown on screen: >=6 means text/controls are painted
  public static int Distinct(IntPtr hw){ RECT r; if(!GetWindowRect(hw,out r)) return 0; int W0=r.R-r.L,H0=r.B-r.T; if(W0<50||H0<50) return 0; IntPtr sdc=GetDC(IntPtr.Zero), m=CreateCompatibleDC(sdc); BMI b=new BMI(); b.size=40;b.w=W0;b.h=-H0;b.planes=1;b.bpp=32; IntPtr bits; IntPtr bm=CreateDIBSection(sdc,ref b,0,out bits,IntPtr.Zero,0); IntPtr old=SelectObject(m,bm); PrintWindow(hw,m,2); int[] px=new int[W0*H0]; Marshal.Copy(bits,px,0,px.Length); SelectObject(m,old); DeleteObject(bm); DeleteDC(m); ReleaseDC(IntPtr.Zero,sdc); var s=new HashSet<int>(); for(int y=90;y<H0-20;y+=2) for(int x=20;x<W0-20;x+=3){ s.Add(px[y*W0+x]&0xF8F8F8); if(s.Count>=6) return 6; } return s.Count; }
  public static IntPtr Find(HashSet<uint> pids) { IntPtr f=IntPtr.Zero; EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h,out p); int c=0; if(pids.Contains(p)&&IsWindowVisible(h)){ DwmGetWindowAttribute(h,14,out c,4); RECT r; GetWindowRect(h,out r); if(c==0 && r.R-r.L>100&&r.B-r.T>100){f=h;return false;} } return true;},IntPtr.Zero); return f; }
}
'@
[void][W]::SetProcessDpiAwarenessContext([IntPtr](-4))
function Tree([int]$root){ $all=Get-CimInstance Win32_Process -Property ProcessId,ParentProcessId,Name; $set=New-Object 'System.Collections.Generic.HashSet[uint32]'; [void]$set.Add([uint32]$root); do{ $n=$set.Count; foreach($p in $all){ if($set.Contains($p.ParentProcessId)){[void]$set.Add($p.ProcessId)} } } while($set.Count -ne $n); ,$set }
$rows=@()
for($i=0;$i -lt $Runs;$i++){
  $sw=[Diagnostics.Stopwatch]::StartNew()
  $si=New-Object Diagnostics.ProcessStartInfo $Exe; $si.UseShellExecute=$false; foreach($a in $ExeArgs){$si.ArgumentList.Add($a)}; if($Cwd){$si.WorkingDirectory=$Cwd}
  $p=[Diagnostics.Process]::Start($si); $h=[IntPtr]::Zero
  $pids=New-Object 'System.Collections.Generic.HashSet[uint32]'; [void]$pids.Add([uint32]$p.Id)
  while($h -eq [IntPtr]::Zero -and $sw.ElapsedMilliseconds -lt 15000){ $h=[W]::Find($pids); if($h -eq [IntPtr]::Zero){[Threading.Thread]::Sleep(1)} }
  $tWin=$sw.Elapsed.TotalMilliseconds
  [void][W]::SetWindowPos($h,[IntPtr](-1),0,0,0,0,0x13)
  $tContent=[double]::NaN; while($sw.ElapsedMilliseconds -lt 15000){ if([W]::Distinct($h) -ge $MinColors){ $tContent=$sw.Elapsed.TotalMilliseconds; break }; [Threading.Thread]::Sleep(1) }
  Start-Sleep -Milliseconds $SettleMs
  $t=Tree $p.Id
  $cpu0=0.0; foreach($q in $t){ try{$cpu0+=(Get-Process -Id $q -ErrorAction Stop).TotalProcessorTime.TotalMilliseconds}catch{} }
  Start-Sleep -Milliseconds $IdleMs
  $cpu1=0.0; $commit=0.0; $ws=0.0
  foreach($q in $t){ try{$g=Get-Process -Id $q -ErrorAction Stop; $cpu1+=$g.TotalProcessorTime.TotalMilliseconds; $commit+=$g.PrivateMemorySize64; $ws+=$g.WorkingSet64}catch{} }
  $pws=0.0; $pf=Get-CimInstance Win32_PerfRawData_PerfProc_Process -Property IDProcess,WorkingSetPrivate; foreach($x in $pf){ if($t.Contains([uint32]$x.IDProcess)){$pws+=$x.WorkingSetPrivate} }
  $gpu=0.0; try{ foreach($s in (Get-Counter '\GPU Process Memory(*)\Dedicated Usage' -ErrorAction Stop).CounterSamples){ if($s.InstanceName -match 'pid_(\d+)_' -and $t.Contains([uint32]$Matches[1])){$gpu+=$s.CookedValue} } }catch{}
  $gp=0.0; $ns=0; try{ foreach($set in (Get-Counter '\GPU Engine(*engtype_3D)\Utilization Percentage' -SampleInterval 1 -MaxSamples 2 -ErrorAction Stop)){ $ns++; foreach($s in $set.CounterSamples){ if($s.InstanceName -match 'pid_(\d+)_' -and $t.Contains([uint32]$Matches[1])){$gp+=$s.CookedValue} } } }catch{}; if($ns){$gp/=$ns}; $ttl=''; try{ $p.Refresh(); $ttl=$p.MainWindowTitle }catch{}
  if($Shot -and $i -eq 0 -and $h -ne [IntPtr]::Zero){ $r=New-Object W+RECT; [void][W]::GetWindowRect($h,[ref]$r); $b=New-Object Drawing.Bitmap ($r.R-$r.L),($r.B-$r.T); $gr=[Drawing.Graphics]::FromImage($b); $dc=$gr.GetHdc(); [void][W]::PrintWindow($h,$dc,2); $gr.ReleaseHdc($dc); $b.Save($Shot); $gr.Dispose(); $b.Dispose() }
  $rows+=[pscustomobject]@{Label=$Label;Run=$i;WindowMs=[math]::Round($tWin,0);ContentMs=[math]::Round($tContent,0);Procs=$t.Count;PrivWS_MB=[math]::Round($pws/1MB,1);Commit_MB=[math]::Round($commit/1MB,1);WS_MB=[math]::Round($ws/1MB,1);GPU_MB=[math]::Round($gpu/1MB,1);CpuPct=[math]::Round(($cpu1-$cpu0)/$IdleMs*100,1);GpuPct=[math]::Round($gp,1);Title=$ttl}
  if($h -ne [IntPtr]::Zero){[void][W]::PostMessageW($h,0x10,[IntPtr]::Zero,[IntPtr]::Zero)}; if(-not $p.WaitForExit(3000)){ foreach($q in $t){ try{Stop-Process -Id $q -Force -ErrorAction Stop}catch{} } }
  Start-Sleep -Milliseconds 300
}
$rows | Format-Table * -AutoSize | Out-String -Width 260

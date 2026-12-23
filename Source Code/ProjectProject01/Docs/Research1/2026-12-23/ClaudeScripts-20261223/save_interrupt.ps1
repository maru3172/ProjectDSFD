# 12-23 performance and stability check: save interrupted by a killed process, then recovered in a fresh process.
param([int]$Cycles=12,[string]$Tag='',[string]$Namespace='')
$ErrorActionPreference='Continue'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\SaveInterrupt-20261223'; New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$ns=if($Namespace){$Namespace}else{[guid]::NewGuid().ToString('N')}; $rand=[Random]::new(20261223); $runs=Join-Path $out 'runs.log'
function Note($m){ "[$(Get-Date -Format o)] $m" | Add-Content $runs }
function Count-Lines($file,$pattern){ if(Test-Path -LiteralPath $file){ @(Select-String -LiteralPath $file -Pattern $pattern).Count } else { 0 } }
Note "namespace $ns cycles $Cycles"
$base=@("`"$w\ProjectDFSD.uproject`"",'-unattended','-nop4','-nosplash','-nosound','-nullrhi','-TestExit="Automation Test Queue Empty"',"-ProjectSaveInterrupt=$ns")
for($k=1;$k -le $Cycles;$k++){
  $wl=Join-Path $out ("writer-{0:d2}{1}.log" -f $k,$Tag)
  # A log left by an earlier run must not be read as this cycle's progress (12-23 cycle 1 was killed by a stale file).
  Remove-Item -LiteralPath $wl -ErrorAction SilentlyContinue
  $p=Start-Process -FilePath $exe -ArgumentList ($base+@("-abslog=`"$wl`"",'-ExecCmds="Automation RunTests ProjectProject01.Save.InterruptWriter"','-ProjectSaveInterruptWriter')) -PassThru -WindowStyle Hidden -WorkingDirectory $w
  $limit=(Get-Date).AddSeconds(240); $c=0
  do { Start-Sleep -Milliseconds 500; $c=Count-Lines $wl '\[SaveInterrupt\] Committed=' } until($c -ge 1 -or $p.HasExited -or (Get-Date) -gt $limit)
  if($c -lt 1){ Note ("cycle {0} writer committed nothing (exited={1}); skipped" -f $k,$p.HasExited); if(!$p.HasExited){Stop-Process -Id $p.Id -Force}; continue }
  # kill at a random moment after the first commit
  $delay=$rand.Next(300,4000); Start-Sleep -Milliseconds $delay
  $killedAfterCommits=Count-Lines $wl '\[SaveInterrupt\] Committed='
  if(!$p.HasExited){ Stop-Process -Id $p.Id -Force }; $p.WaitForExit()
  $vals=@(Select-String -LiteralPath $wl -Pattern '\[SaveInterrupt\] Committed=(\d+)' | ForEach-Object { [int64]$_.Matches[0].Groups[1].Value })
  $last=if($vals.Count){($vals|Measure-Object -Maximum).Maximum}else{0}
  $rl=Join-Path $out ("reader-{0:d2}{1}.log" -f $k,$Tag)
  Remove-Item -LiteralPath $rl -ErrorAction SilentlyContinue
  $extra=@("-abslog=`"$rl`"",'-ExecCmds="Automation RunTests ProjectProject01.Save.InterruptReader"','-ProjectSaveInterruptReader',"-ProjectSaveInterruptCommitted=$last")
  if($k -eq $Cycles){$extra+='-ProjectSaveInterruptCleanup'}
  $r=Start-Process -FilePath $exe -ArgumentList ($base+$extra) -PassThru -WindowStyle Hidden -WorkingDirectory $w
  if(!$r.WaitForExit(300000)){Stop-Process -Id $r.Id -Force}
  $res=''; $info=''
  if(Test-Path -LiteralPath $rl){
    $res=(Select-String -LiteralPath $rl -Pattern 'Test Completed\. Result=\{(\w+)\}' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ','
    $m=Select-String -LiteralPath $rl -Pattern '\[SaveInterrupt\] Recovered=[^\[]*' | Select-Object -First 1; if($m){$info=$m.Matches[0].Value}
  }
  Note ("cycle {0} killedAfter={1}ms commitsLogged={2} lastCommitted={3} reader={4} {5}" -f $k,$delay,$killedAfterCommits,$last,$res,$info)
}
Note "done"

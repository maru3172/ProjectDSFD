# 12-23 network check, second half: shutter replication under packet lag/loss (ProjectProject01.Editor.ShutterReplication).
param([int]$Runs=2)
$ErrorActionPreference='Stop'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\ShutterReplication-20261223'; New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$conds=@(@(0,0),@(60,1),@(150,2),@(250,5))
foreach($c in $conds){ for($k=1;$k -le $Runs;$k++){
  $label="ShutterReplication-lag{0}-loss{1}-r{2}" -f $c[0],$c[1],$k; $log=Join-Path $out "$label.log"; if(Test-Path $log){continue}
  $a=@("`"$w\ProjectDFSD.uproject`"",'-unattended','-nop4','-nosplash','-nosound','-nullrhi','-forcelogflush',"-UserDir=`"$out\user-$label`"","-abslog=`"$log`"",
    '-ExecCmds="Automation RunTests ProjectProject01.Editor.ShutterReplication"','-TestExit="Automation Test Queue Empty"',"-PktLag=$($c[0])","-PktLoss=$($c[1])")
  $sw=[Diagnostics.Stopwatch]::StartNew(); $p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $w
  if(!$p.WaitForExit(900000)){Stop-Process -Id $p.Id -Force; $to=' TIMEOUT'}else{$to=''}
  $res=(Select-String -Path $log -Pattern 'Test Completed\. Result=\{(\w+)\}' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ','
  "[$(Get-Date -Format o)] $label exit=$($p.ExitCode) result=$res wall=$([int]$sw.Elapsed.TotalSeconds)s$to" | Add-Content (Join-Path $out 'runs.log')
}}
"[$(Get-Date -Format o)] done" | Add-Content (Join-Path $out 'runs.log')

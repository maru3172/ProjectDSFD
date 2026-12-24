# 12-23 performance check 1: network conditions. Existing PIE tests with packet lag/loss on the local NetDriver.
$ErrorActionPreference='Stop'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\NetworkConditions-20261223'; New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$conds=@(@(0,0),@(60,1),@(150,2),@(250,5))
$tests=@(@{Name='ThreeClientTravel';Render=$true},@{Name='MultiplayerRescue';Render=$false})
foreach($t in $tests){ foreach($c in $conds){
  $label="{0}-lag{1}-loss{2}" -f $t.Name,$c[0],$c[1]; $log=Join-Path $out "$label.log"; if(Test-Path $log){continue}
  $a=@("`"$w\ProjectDFSD.uproject`"",'-unattended','-nop4','-nosplash','-nosound',"-UserDir=`"$out\user-$label`"","-abslog=`"$log`"",
    "-ExecCmds=`"Automation RunTests ProjectProject01.Editor.$($t.Name)`"",'-TestExit="Automation Test Queue Empty"',"-PktLag=$($c[0])","-PktLoss=$($c[1])")
  if($t.Render){$a+=@('-d3d12','-windowed','-ResX=1280','-ResY=720')}else{$a+='-nullrhi'}
  $sw=[Diagnostics.Stopwatch]::StartNew(); $p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $w
  if(!$p.WaitForExit(900000)){Stop-Process -Id $p.Id -Force; $to=' TIMEOUT'}else{$to=''}
  $res=(Select-String -Path $log -Pattern 'Test Completed\. Result=\{(\w+)\}' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ','
  $start=(Select-String -Path $log -Pattern '^\[([^\]]+)\].*Test Started' | Select-Object -First 1); $end=(Select-String -Path $log -Pattern '^\[([^\]]+)\].*Test Completed' | Select-Object -Last 1)
  "[$(Get-Date -Format o)] $label exit=$($p.ExitCode) result=$res wall=$([int]$sw.Elapsed.TotalSeconds)s$to" | Add-Content (Join-Path $out 'runs.log')
}}
"[$(Get-Date -Format o)] done" | Add-Content (Join-Path $out 'runs.log')

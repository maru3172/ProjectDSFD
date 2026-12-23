$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\NetworkConditions-20261223'
$exe='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
foreach($c in @(@(0,0),@(250,5),@(0,0),@(250,5))){
  $k=@(Get-ChildItem $out -Filter ("MultiplayerRescue-lag{0}-loss{1}*.log" -f $c[0],$c[1])).Count+1
  $label="MultiplayerRescue-lag{0}-loss{1}-r{2}" -f $c[0],$c[1],$k; $log=Join-Path $out "$label.log"
  $a=@("`"$w\ProjectDFSD.uproject`"",'-unattended','-nop4','-nosplash','-nosound',"-UserDir=`"$out\user-$label`"","-abslog=`"$log`"",'-ExecCmds="Automation RunTests ProjectProject01.Editor.MultiplayerRescue"','-TestExit="Automation Test Queue Empty"',"-PktLag=$($c[0])","-PktLoss=$($c[1])",'-nullrhi')
  $sw=[Diagnostics.Stopwatch]::StartNew(); $p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $w; if(!$p.WaitForExit(900000)){Stop-Process -Id $p.Id -Force}
  $res=(Select-String -Path $log -Pattern 'Test Completed\. Result=\{(\w+)\}' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ','
  $err=(Select-String -Path $log -Pattern 'timed out at step (\d+)' | Select-Object -First 1).Matches.Value
  "[$(Get-Date -Format o)] $label result=$res wall=$([int]$sw.Elapsed.TotalSeconds)s $err" | Add-Content (Join-Path $out 'runs.log')
}

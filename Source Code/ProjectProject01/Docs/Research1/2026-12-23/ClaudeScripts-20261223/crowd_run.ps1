# 12-23 crowding check for #122: existing chain vs -MannequinRoamingCorridorAvoidance, 3 shutter seeds x 10 games each.
$ErrorActionPreference='Stop'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\RoamingPathCrowding-20261223'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
function Start-Run($variant,$seed){
  $log=Join-Path $out "$variant-$seed.log"; if(Test-Path $log){throw "$log exists"}
  $a=@("`"$w\ProjectDFSD.uproject`"",'-unattended','-nop4','-nosplash','-nosound','-nullrhi',"-abslog=`"$log`"",
    '-ExecCmds="Automation RunTests ProjectProject01.Simulation.SingleCompare.Chase.TwoStage"','-TestExit="Automation Test Queue Empty"',
    "-SinglePlayerShutterSeed=$seed",'-SingleSimMap=ShutterGeneratorTestLevel','-SingleSimExitFrom=LevelTest01','-SingleSimWaypoints=4',
    '-SingleSimLookBack','-SingleSimDilation=4','-SingleSimLimit=120','-SingleSimRuns=10')
  if($variant -eq 'candidate'){ $a+='-MannequinRoamingCorridorAvoidance' }
  "[$(Get-Date -Format o)] start $variant-$seed" | Add-Content (Join-Path $out 'runs.log')
  Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $w
}
foreach($seed in 731,1291,558714){
  $p1=Start-Run 'existing' $seed; $p2=Start-Run 'candidate' $seed
  foreach($p in $p1,$p2){ if(!$p.WaitForExit(1500000)){ Stop-Process -Id $p.Id -Force } }
  foreach($v in 'existing','candidate'){
    $log=Join-Path $out "$v-$seed.log"; $n=@(Select-String -Path $log -Pattern 'Test Completed. Result=\{Success\}').Count
    "[$(Get-Date -Format o)] done $v-$seed success=$n" | Add-Content (Join-Path $out 'runs.log')
  }
}
"[$(Get-Date -Format o)] all done" | Add-Content (Join-Path $out 'runs.log')

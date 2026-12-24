# AI time/space complexity runs (12-24). Runs each AI in use at several sizes N with Unreal Insights CPU tracing.
#   single: chain chase (TwoStage) + reactive partner, partner game on the 99-position map, N = mannequins kept
#   multi : multiplayer mannequin state machine + match bots, bot match M3S3 on its map, N = -MultiplayMannequinCount
# usage: pwsh -File RunComplexity.ps1 -ProjectRoot <project dir> -Out <folder> [-Kind single|multi|both] [-Reps 3]
# Do not run while another measurement or build runs on this PC: timing is sensitive to CPU load.
param([Parameter(Mandatory)][string]$ProjectRoot,[Parameter(Mandatory)][string]$Out,[ValidateSet('single','multi','both')][string]$Kind='both',[int]$Reps=3,
      [string]$SingleN="10,20,30,45,60,80,99",[string]$MultiN="2,4,6,10,14,20",[int]$BotLimit=240)
$ErrorActionPreference='Stop'
$uproject=Join-Path $ProjectRoot 'ProjectDFSD.uproject'
$v=(Get-Content -LiteralPath $uproject -Raw | ConvertFrom-Json).EngineAssociation
$exe="C:\Program Files\Epic Games\UE_$v\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$traces=Join-Path $env:TEMP 'ProjectDSFD-ComplexityTraces'; New-Item -ItemType Directory -Force -Path $traces | Out-Null
function Note($m){ "[$(Get-Date -Format o)] $m" | Tee-Object -FilePath (Join-Path $Out 'runs.log') -Append }
function Run($label,[string[]]$extra){
  $log=Join-Path $Out "$label.log"; if(Test-Path -LiteralPath $log){ Note "skip $label (log exists)"; return }
  $trace=Join-Path $traces "$label.utrace"
  $a=@(('"{0}"' -f $uproject),'-unattended','-nop4','-nosplash','-nosound','-nullrhi',('-UserDir="{0}"' -f (Join-Path $Out "user-$label")),
       ('-abslog="{0}"' -f $log),'-trace=cpu,frame',("-tracefile=$trace"),'-TestExit="Automation Test Queue Empty"')+$extra
  $sw=[Diagnostics.Stopwatch]::StartNew(); $p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $ProjectRoot
  if(!$p.WaitForExit(1200000)){ Stop-Process -Id $p.Id -Force; Note "$label TIMEOUT"; return }
  $res=(Select-String -LiteralPath $log -Pattern 'Test Completed\. Result=\{(\w+)\}' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ','
  if(Test-Path -LiteralPath $trace){ Copy-Item -LiteralPath $trace -Destination $Out -Force }
  Note "$label exit=$($p.ExitCode) result=$res wall=$([int]$sw.Elapsed.TotalSeconds)s trace=$(Test-Path -LiteralPath $trace)"
}
# Comma-separated sizes (pwsh -File passes "10,20" as one string).
$SingleSizes=@($SingleN -split "," | ForEach-Object { [int]$_.Trim() }); $MultiSizes=@($MultiN -split "," | ForEach-Object { [int]$_.Trim() })
$rng=[Random]::new(1224)
for($rep=1;$rep -le $Reps;$rep++){
  if($Kind -ne 'multi'){
    foreach($n in ($SingleSizes | Sort-Object { $rng.Next() })){
      Run ("single-n{0:d2}-r{1}" -f $n,$rep) @('-ExecCmds="Automation RunTests ProjectProject01.Simulation.SingleCompare.Partner.Reactive.Run01"',
        '-SingleSimMap=TwoStageMannequinAITestLevelMannequinCountUp','-SingleSimExitFrom=LevelTest01','-SingleSimMannequinAI=TwoStage',
        "-SingleSimMannequinCount=$n",'-SinglePlayerShutterSeed=731','-SingleSimWaypoints=4','-SingleSimLookBack','-SingleSimDilation=1','-SingleSimLimit=24','-SingleSimRuns=1')
    }
  }
  if($Kind -ne 'single'){
    foreach($n in ($MultiSizes | Sort-Object { $rng.Next() })){
      Run ("multi-n{0:d2}-r{1}" -f $n,$rep) @('-ExecCmds="Automation RunTests ProjectProject01.Simulation.BotMatch.Ladder.M3S3.Run01"',
        "-BotSimLimit=$BotLimit","-MultiplayMannequinCount=$n",'-ComplexitySpaceLog')
    }
  }
}
Note 'done'

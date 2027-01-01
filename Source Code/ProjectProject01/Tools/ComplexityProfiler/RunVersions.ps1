# Times the AI scopes of three versions side by side (12-29): old code, new code on one sight thread, new code on four. Put the built modules in Saved/AiPerfBins/old and new2 first; they are swapped before each run.
# usage: pwsh -File RunVersions.ps1 -Root <project dir> -Out <folder> [-Reps 3] [-SingleN ..] [-MultiN ..]
param([string]$Root,[string]$Out,[int]$Reps=3,[string]$SingleN="10,20,30,45,60,80,99",[string]$MultiN="2,4,6,10,14,20")
$ErrorActionPreference='Stop'; $uproject=Join-Path $Root 'ProjectDFSD.uproject'; $bins=Join-Path $Root 'Saved/AiPerfBins'; $live=Join-Path $Root 'Binaries/Win64'
$v=(Get-Content -LiteralPath $uproject -Raw | ConvertFrom-Json).EngineAssociation; $exe="C:\Program Files\Epic Games\UE_$v\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
New-Item -ItemType Directory -Force -Path $Out | Out-Null; $traces=Join-Path $env:TEMP 'ProjectDSFD-ComplexityTraces'; New-Item -ItemType Directory -Force -Path $traces | Out-Null
# Every run leaves a 130 MB asset-list cache of the engine; 145 of them filled the disk on 12-29. Also waits while the PC is short of memory or disk.
function Tidy($user){ $c=Join-Path $user 'Intermediate'; if((Split-Path $user -Leaf) -like 'user-*' -and (Test-Path -LiteralPath $c)){ try{ Remove-Item -LiteralPath $c -Recurse -Force -ErrorAction Stop }catch{} } }
function WaitForRoom(){ while($true){ $o=Get-CimInstance Win32_OperatingSystem; $mem=[math]::Min($o.FreePhysicalMemory,$o.FreeVirtualMemory)/1MB; $disk=(Get-PSDrive C).Free/1GB; if($mem -ge 14 -and $disk -ge 25){ break }; Note ("waiting: memory {0:n0} GB, disk {1:n0} GB free" -f $mem,$disk); Start-Sleep 60 } }
function Note($m){ "$(Get-Date -Format 'MM-dd HH:mm:ss') $m" | Tee-Object -FilePath (Join-Path $Out 'runs.log') -Append }
function Run($which,$label,[string[]]$extra){
  $name="$which-$label"; $log=Join-Path $Out "$name.log"; if(Test-Path -LiteralPath $log){ Note "skip $name"; return }
  if(Get-Process UnrealEditor,UnrealEditor-Cmd,UnrealBuildTool -ErrorAction SilentlyContinue){ throw 'another editor or build is running' }
  Copy-Item (Join-Path $bins "$(if($which -eq "old"){"old"}else{"new2"})/*") $live -Force; $trace=Join-Path $traces "$name.utrace"; if(Test-Path $trace){ Remove-Item $trace -Force }
  $a=@(('"{0}"' -f $uproject),'-unattended','-nop4','-nosplash','-nosound','-nullrhi',('-UserDir="{0}"' -f (Join-Path $Out "user-$name")),('-abslog="{0}"' -f $log),'-trace=cpu,frame',"-tracefile=$trace",'-TestExit="Automation Test Queue Empty"')+$extra
  if($which -ne "old"){ $t=if($which -eq "one"){1}else{4}; $a=$a | ForEach-Object { $_ -replace "-ExecCmds=.Automation",("-ExecCmds=`"Project.AISightThreads {0}, Automation" -f $t) } }
  WaitForRoom; Start-Sleep 5; $sw=[Diagnostics.Stopwatch]::StartNew(); $p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $Root
  if(!$p.WaitForExit(1200000)){ Stop-Process -Id $p.Id -Force; Note "$name TIMEOUT"; return }
  Tidy (Join-Path $Out "user-$name"); $ok=Test-Path -LiteralPath $trace; if($ok){ Move-Item -LiteralPath $trace -Destination $Out -Force }; Note "$name exit=$($p.ExitCode) wall=$([int]$sw.Elapsed.TotalSeconds)s trace=$ok"
}
$rng=[Random]::new(1228)
for($rep=1;$rep -le $Reps;$rep++){
  $jobs=@($SingleN -split ',' | ForEach-Object { ,@('single',[int]$_) })+@($MultiN -split ',' | Where-Object { $_ } | ForEach-Object { ,@('multi',[int]$_) })
  $turn=$rep
  foreach($j in ($jobs | Sort-Object { $rng.Next() })){ $n=$j[1]; $turn++; $label="{0}-n{1:d2}-r{2}" -f $j[0],$n,$rep
    if($j[0] -eq 'single'){ $x=@('-ExecCmds="Automation RunTests ProjectProject01.Simulation.SingleCompare.Partner.Reactive.Run01"','-SingleSimMap=TwoStageMannequinAITestLevelMannequinCountUp','-SingleSimExitFrom=LevelTest01','-SingleSimMannequinAI=TwoStage',"-SingleSimMannequinCount=$n",'-SinglePlayerShutterSeed=731','-SingleSimWaypoints=4','-SingleSimLookBack','-SingleSimDilation=1','-SingleSimLimit=24','-SingleSimRuns=1') }
    else { $x=@('-ExecCmds="Automation RunTests ProjectProject01.Simulation.BotMatch.Ladder.M3S3.Run01"','-BotSimLimit=240',"-MultiplayMannequinCount=$n",'-ComplexitySpaceLog') }
    $ways=@('old','one','four'); $k=$turn % 3; foreach($w in ($ways[$k],$ways[($k+1)%3],$ways[($k+2)%3])){ Run $w $label $x } }
}
Note 'done'

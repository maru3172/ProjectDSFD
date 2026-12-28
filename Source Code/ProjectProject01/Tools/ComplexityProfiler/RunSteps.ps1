# CPU / GPU / memory use while the game renders, capped at 60 frames (12-29). One sample a second, before and after in alternating order.
# usage: pwsh -File RunSteps.ps1 -Root <project dir> -Out <folder> -Sets main=old,s169=new2 [-Reps 3] [-SingleN ..] [-MultiN ..]
# Sets: label=folder under Saved/AiPerfBins. The order of the sets turns by one every run, so none of them always starts on a cool laptop.
param([string]$Root,[string]$Out,[int]$Reps=3,[string]$SingleN="10,30,60,99",[string]$MultiN="",[string]$Sets)
$map=[ordered]@{}; foreach($p in ($Sets -split ',')){ $k,$b=$p -split '='; if(!(Test-Path -LiteralPath (Join-Path $Root "Saved/AiPerfBins/$b/UnrealEditor-ProjectProject01.dll"))){ throw "no build $b" }; $map[$k]=$b }; $keys=@($map.Keys)
$ErrorActionPreference='Stop'; $uproject=Join-Path $Root 'ProjectDFSD.uproject'; $bins=Join-Path $Root 'Saved/AiPerfBins'; $live=Join-Path $Root 'Binaries/Win64'; $cores=[Environment]::ProcessorCount
$v=(Get-Content -LiteralPath $uproject -Raw | ConvertFrom-Json).EngineAssociation; $exe="C:\Program Files\Epic Games\UE_$v\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"; New-Item -ItemType Directory -Force -Path $Out | Out-Null
# Every run leaves a 130 MB asset-list cache of the engine; 145 of them filled the disk on 12-29. Also waits while the PC is short of memory or disk.
function Tidy($user){ $c=Join-Path $user 'Intermediate'; if((Split-Path $user -Leaf) -like 'user-*' -and (Test-Path -LiteralPath $c)){ try{ Remove-Item -LiteralPath $c -Recurse -Force -ErrorAction Stop }catch{} } }
function WaitForRoom(){ while($true){ $o=Get-CimInstance Win32_OperatingSystem; $mem=[math]::Min($o.FreePhysicalMemory,$o.FreeVirtualMemory)/1MB; $disk=(Get-PSDrive C).Free/1GB; if($mem -ge 14 -and $disk -ge 25){ break }; Note ("waiting: memory {0:n0} GB, disk {1:n0} GB free" -f $mem,$disk); Start-Sleep 60 } }
function Note($m){ "$(Get-Date -Format 'MM-dd HH:mm:ss') $m" | Tee-Object -FilePath (Join-Path $Out 'runs.log') -Append }
function Run($which,$label,$cmd,[string[]]$extra){
  $name="$which-$label"; $log=Join-Path $Out "$name.log"; if(Test-Path -LiteralPath $log){ Note "skip $name"; return }
  for($t=0;$t -lt 90 -and (Get-Process UnrealEditor,UnrealEditor-Cmd,UnrealBuildTool -ErrorAction SilentlyContinue);$t++){ Start-Sleep 1 }
  if(Get-Process UnrealEditor,UnrealEditor-Cmd,UnrealBuildTool -ErrorAction SilentlyContinue){ throw 'another editor or build is running' }
  Copy-Item (Join-Path $bins "$($map[$which])/*") $live -Force; $user=Join-Path $Out "user-$name"
  $a=@(('"{0}"' -f $uproject),'-unattended','-nop4','-nosplash','-nosound','-RenderOffscreen',('-UserDir="{0}"' -f $user),('-abslog="{0}"' -f $log),'-TestExit="Automation Test Queue Empty"',('-ExecCmds="t.MaxFPS 60, csvprofile start, {0}"' -f $cmd))+$extra
  $rows=[Collections.Generic.List[string]]::new(); $rows.Add("time`tcpu_all_pct`tcpu_onecore_pct`tgpu3d_pct`tgpu_total_pct`tgpu_power_w`tworking_set_mb`tprivate_mb`tgpu_mem_mb")
  WaitForRoom; Start-Sleep 5; $sw=[Diagnostics.Stopwatch]::StartNew(); $p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $Root; $lastCpu=$null; $lastAt=0
  while(!$p.HasExited){ if($sw.Elapsed.TotalSeconds -gt 900){ Stop-Process -Id $p.Id -Force; Note "$name TIMEOUT"; break }
    try{ $p.Refresh(); $cpu=$p.TotalProcessorTime.TotalMilliseconds; $at=$sw.Elapsed.TotalMilliseconds; $ws=$p.WorkingSet64/1MB; $pm=$p.PrivateMemorySize64/1MB
      $g=0.0; $gm=0.0; $c=Get-Counter -Counter "\GPU Engine(pid_$($p.Id)_*engtype_3D)\Utilization Percentage","\GPU Process Memory(pid_$($p.Id)_*)\Dedicated Usage" -ErrorAction SilentlyContinue
      if($c){ foreach($s in $c.CounterSamples){ if($s.Path -like '*gpu engine*'){ $g+=$s.CookedValue } else { $gm+=$s.CookedValue/1MB } } }
      $n=(& nvidia-smi --query-gpu=utilization.gpu,power.draw --format=csv,noheader,nounits 2>$null) -split ','
      if($null -ne $lastCpu -and $at -gt $lastAt){ $one=100*($cpu-$lastCpu)/($at-$lastAt); $rows.Add(("{0}`t{1:f1}`t{2:f0}`t{3:f1}`t{4}`t{5}`t{6:f0}`t{7:f0}`t{8:f0}" -f (Get-Date).ToUniversalTime().ToString('HH:mm:ss.fff'),($one/$cores),$one,$g,"$($n[0])".Trim(),"$($n[1])".Trim(),$ws,$pm,$gm)) }
      $lastCpu=$cpu; $lastAt=$at }catch{}
    Start-Sleep -Milliseconds 300 }
  $rows | Set-Content -LiteralPath (Join-Path $Out "$name.usage.tsv") -Encoding utf8
  $csv=Get-ChildItem -LiteralPath $user -Recurse -Filter '*.csv' -ErrorAction SilentlyContinue | Where-Object FullName -like '*Profiling*' | Sort-Object Length -Descending | Select-Object -First 1
  if(!$csv){ $csv=Get-ChildItem -Path (Join-Path $Root 'Saved/Profiling/CSV') -Filter '*.csv' -ErrorAction SilentlyContinue | Where-Object LastWriteTime -gt (Get-Date).AddMinutes(-5) | Sort-Object LastWriteTime -Descending | Select-Object -First 1 }
  if($csv){ for($t=0;$t -lt 40;$t++){ try{ Copy-Item -LiteralPath $csv.FullName -Destination (Join-Path $Out "$name.frames.csv") -Force -ErrorAction Stop; break }catch{ Start-Sleep -Milliseconds 500 } } }
  Tidy $user
  Note "$name exit=$($p.ExitCode) wall=$([int]$sw.Elapsed.TotalSeconds)s samples=$($rows.Count-1) frames=$([bool]$csv)"
}
$rng=[Random]::new(1229)
for($rep=1;$rep -le $Reps;$rep++){
  $jobs=[Collections.Generic.List[object]]::new(); foreach($q in ($SingleN -split ',' | Where-Object { $_ })){ $jobs.Add([pscustomobject]@{K='single';N=[int]$q}) }; foreach($q in ($MultiN -split ',' | Where-Object { $_ })){ $jobs.Add([pscustomobject]@{K='multi';N=[int]$q}) }; $turn=$rep
  foreach($j in ($jobs | Sort-Object { $rng.Next() })){ $n=$j.N; $turn++; $label="{0}-n{1:d2}-r{2}" -f $j.K,$n,$rep
    if($j.K -eq 'single'){ $cmd='Automation RunTests ProjectProject01.Simulation.SingleCompare.Partner.Reactive.Run01'; $x=@('-SingleSimMap=TwoStageMannequinAITestLevelMannequinCountUp','-SingleSimExitFrom=LevelTest01','-SingleSimMannequinAI=TwoStage',"-SingleSimMannequinCount=$n",'-SinglePlayerShutterSeed=731','-SingleSimWaypoints=4','-SingleSimLookBack','-SingleSimDilation=1','-SingleSimLimit=40','-SingleSimRuns=1') }
    else { $cmd='Automation RunTests ProjectProject01.Simulation.BotMatch.Ladder.M3S3.Run01'; $x=@('-BotSimLimit=60','-BotSimDilation=1',"-MultiplayMannequinCount=$n") }
    $order=0..($keys.Count-1) | ForEach-Object { $keys[($_+$turn)%$keys.Count] }
    foreach($w in $order){ Run $w $label $cmd $x } }
}
Note 'done'

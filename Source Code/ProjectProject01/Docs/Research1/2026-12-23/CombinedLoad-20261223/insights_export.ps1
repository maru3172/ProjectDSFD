# Export thread list, timer statistics and per-frame GameThread events from the stability pilot traces (no spaces in export paths).
$ErrorActionPreference='Stop'
$g='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\GameplayStabilityQA\Retry-20261222171235'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\CombinedLoad-20261223'
$tmp='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-CombinedLoad'; New-Item -ItemType Directory -Force $tmp | Out-Null
$ins='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealInsights.exe'
foreach($name in 'Baseline','Combined'){
  $t=$tmp.Replace('\','/')
  $cmds=@("TimingInsights.ExportThreads $t/$name-threads.csv",
          "TimingInsights.ExportTimerStatistics $t/$name-timerstats.csv -threads=*",
          "TimingInsights.ExportTimingEvents $t/$name-gameframes.csv -columns=ThreadName,TimerName,StartTime,EndTime,Duration,Depth -threads=GameThread -timers=FEngineLoop::Tick")
  foreach($c in $cmds){
    $a=@("-OpenTraceFile=`"$g\$name.utrace`"","-ABSLOG=`"$tmp\$name-insights.log`"",'-AutoQuit','-NoUI',"-ExecOnAnalysisCompleteCmd=`"$c`"")
    $p=Start-Process -FilePath $ins -ArgumentList $a -PassThru -WindowStyle Hidden; if(!$p.WaitForExit(600000)){Stop-Process -Id $p.Id -Force; "timeout $name"}
    Copy-Item "$tmp\$name-insights.log" (Join-Path $out ("$name-insights-" + ($c.Split(' ')[0].Split('.')[1]) + '.log')) -Force
  }
}
Get-ChildItem $tmp -Filter *.csv | ForEach-Object { Copy-Item $_.FullName $out -Force; "$($_.Name) $([int]($_.Length/1KB))KB" }

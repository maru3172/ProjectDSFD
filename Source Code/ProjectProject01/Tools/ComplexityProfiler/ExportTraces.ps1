# Export the ProjectAI_* CPU scopes of every .utrace in a folder to CSV with Unreal Insights (headless), one CSV per trace.
# Same export command as the 12-23 same-map timing check (Docs/Research1/2026-12-23/SameMapAIDecisionTiming-20261223).
# usage: pwsh -File ExportTraces.ps1 -Folder <folder with .utrace files>
param([Parameter(Mandatory)][string]$Folder)
$ErrorActionPreference='Stop'
$insights=Get-ChildItem 'C:\Program Files\Epic Games' -Directory | Where-Object Name -like 'UE_*' | Sort-Object Name -Descending |
  ForEach-Object { Join-Path $_.FullName 'Engine\Binaries\Win64\UnrealInsights.exe' } | Where-Object { Test-Path $_ } | Select-Object -First 1
if(!$insights){ throw 'UnrealInsights.exe not found' }
# Insights cuts the export path at the first space ("Source Code"), so export to a temp folder without spaces and copy back.
$temp=Join-Path $env:TEMP 'ProjectDSFD-ComplexityCsv'; New-Item -ItemType Directory -Force -Path $temp | Out-Null
if($temp -match ' '){ throw "temp folder has a space: $temp" }
foreach($trace in Get-ChildItem -LiteralPath $Folder -Filter '*.utrace' | Sort-Object Name){
  $csv=Join-Path $Folder ($trace.BaseName+'.csv'); if(Test-Path -LiteralPath $csv){ continue }
  $tempCsv=Join-Path $temp ($trace.BaseName+'.csv'); Remove-Item -LiteralPath $tempCsv -ErrorAction SilentlyContinue
  $dest=$tempCsv.Replace('\','/')
  $a=@(('-OpenTraceFile="{0}"' -f $trace.FullName),('-ABSLOG="{0}"' -f (Join-Path $Folder ($trace.BaseName+'-insights.log'))),'-AutoQuit','-NoUI',
       ('-ExecOnAnalysisCompleteCmd="TimingInsights.ExportTimingEvents {0} -columns=ThreadName,TimerName,StartTime,EndTime,Duration,Depth -threads=GameThread -timers=ProjectAI_*"' -f $dest))
  $p=Start-Process -FilePath $insights -ArgumentList $a -WindowStyle Hidden -PassThru
  if(!$p.WaitForExit(300000)){ Stop-Process -Id $p.Id -Force; "$($trace.BaseName) export TIMEOUT"; continue }
  if(Test-Path -LiteralPath $tempCsv){ Copy-Item -LiteralPath $tempCsv -Destination $csv }
  "$($trace.BaseName) exit=$($p.ExitCode) csv=$(Test-Path -LiteralPath $csv)"
}

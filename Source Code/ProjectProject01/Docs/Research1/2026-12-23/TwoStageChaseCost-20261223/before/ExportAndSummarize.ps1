param([Parameter(Mandatory)][string]$TempFolder)
$ErrorActionPreference='Stop'
$dir=$PSScriptRoot
$engine='C:/Program Files/Epic Games/UE_5.9/Engine/Binaries/Win64/UnrealInsights.exe'
$traces=@(Get-ChildItem -LiteralPath $dir -Filter '*.utrace' | Sort-Object Name)
if($traces.Count -ne 12){throw "Expected 12 traces, found $($traces.Count)"}
Add-Type -Path (Join-Path $dir 'ProjectAiTimingReport.cs')
$status=Join-Path $dir 'export-status.log'
$all=[Collections.Generic.List[object]]::new()
$conditions=[Collections.Generic.List[object]]::new()
foreach($trace in $traces){
    $label=$trace.BaseName
    $csv=Join-Path $TempFolder "$label.csv"
    $dest=$csv.Replace('\','/')
    $abslog=Join-Path $dir "$label-insights.log"
    $argsList=@(('-OpenTraceFile="{0}"' -f $trace.FullName),('-ABSLOG="{0}"' -f $abslog),'-AutoQuit','-NoUI',
        ('-ExecOnAnalysisCompleteCmd="TimingInsights.ExportTimingEvents {0} -columns=ThreadName,TimerName,StartTime,EndTime,Duration,Depth -threads=GameThread -timers=ProjectAI_*"' -f $dest))
    $proc=Start-Process -FilePath $engine -ArgumentList $argsList -WindowStyle Hidden -PassThru
    if(!$proc.WaitForExit(160000)){Stop-Process -Id $proc.Id;throw "$label extract timed out"}
    if($proc.ExitCode -ne 0 -or !(Test-Path -LiteralPath $csv)){throw "$label export failed"}
    Copy-Item -LiteralPath $csv -Destination $dir
    $decision=if($label.StartsWith('basic')){'ProjectAI_MannBasicDecision'}else{'ProjectAI_MannChainDecision'}
    $parsed=[ProjectAiTimingReport]::Analyze($csv,$label,$decision)
    foreach($row in $parsed){$all.Add($row)}
    $mann=$parsed|Where-Object Timer -eq $decision
    $partnerTicks=($parsed|Where-Object Timer -eq 'ProjectAI_PartnerController').Samples
    $mannNet=($parsed|Where-Object Timer -eq 'MannequinScopesMinusPartnerOverlap').InclusiveMsPerSecond
    $partnerNet=($parsed|Where-Object Timer -eq 'PartnerScopesUnion').InclusiveMsPerSecond
    $source=Join-Path $dir "$label.log"
    $cohort=Select-String -LiteralPath $source -Pattern 'TimingCohort Count=(\d+) Original=(\d+) Hash=([0-9a-fA-F]+)'|Select-Object -First 1
    $route=Select-String -LiteralPath $source -Pattern '\[SingleSim\] Start .*Route=([0-9]+)'|Select-Object -First 1
    $conditions.Add([pscustomobject]@{
       Case=$label; Group=($label -replace '-r\d+$',''); BodyCount=[int]$cohort.Matches[0].Groups[1].Value
       Cohort=$cohort.Matches[0].Groups[3].Value; RouteCm=[int]$route.Matches[0].Groups[1].Value
       MannequinCalls=$mann.Samples; PartnerTicks=$partnerTicks
       MannequinP50us=[math]::Round($mann.MedianMicroseconds,3); MannequinP95us=[math]::Round($mann.P95Microseconds,3)
       MannequinMsPerSec=[math]::Round($mannNet,5); PartnerMsPerSec=[math]::Round($partnerNet,5)
       MannequinMsPerPartnerTick=[math]::Round($mannNet*10/$partnerTicks,6)
       PartnerMsPerPartnerTick=[math]::Round($partnerNet*10/$partnerTicks,6)
    })
    "[$(Get-Date -Format o)] $label trace extracted and analyzed" | Tee-Object -FilePath $status -Append
}
$all|Export-Csv -LiteralPath (Join-Path $dir 'timers-per-trial.csv') -NoTypeInformation
$conditions|Export-Csv -LiteralPath (Join-Path $dir 'same-map-per-trial.csv') -NoTypeInformation
if(@($conditions|Select-Object -ExpandProperty RouteCm -Unique).Count -ne 1){throw 'Planned routes differ'}
foreach($g in ($conditions|Group-Object BodyCount)){
    if(@($g.Group|Select-Object -ExpandProperty Cohort -Unique).Count -ne 1){throw 'A matched cohort differs'}
}
$metrics=@('MannequinMsPerSec','PartnerMsPerSec','MannequinMsPerPartnerTick','PartnerMsPerPartnerTick','MannequinP50us','MannequinP95us')
$summary=foreach($g in ($conditions|Group-Object Group)){
    foreach($metric in $metrics){
        $values=@($g.Group|Select-Object -ExpandProperty $metric|Sort-Object)
        if($values.Count -ne 3){throw "Expected three independent captures for $($g.Name)"}
        $avg=($values|Measure-Object -Average).Average
        $variance=(($values|ForEach-Object {[math]::Pow($_-$avg,2)}|Measure-Object -Sum).Sum)/($values.Count-1)
        [pscustomobject]@{Group=$g.Name; Metric=$metric; Trials=$values.Count; Median=$values[1]; Min=$values[0]; Max=$values[2]; Mean=[math]::Round($avg,5); SampleSd=[math]::Round([math]::Sqrt($variance),5)}
    }
}
$summary|Export-Csv -LiteralPath (Join-Path $dir 'same-map-summary.csv') -NoTypeInformation
$summary|Where-Object Metric -in 'MannequinMsPerPartnerTick','PartnerMsPerPartnerTick'|Format-Table -AutoSize

$ErrorActionPreference='Stop'

function Measure-Durations([string]$Capture,[string]$Group,[double[]]$Values) {
    [Array]::Sort($Values)
    $mean = ($Values | Measure-Object -Average).Average
    $squares = 0.0
    foreach ($value in $Values) { $squares += [Math]::Pow($value - $mean, 2) }
    $median = ($Values[[int][Math]::Floor(($Values.Count - 1) / 2)] + $Values[[int][Math]::Ceiling(($Values.Count - 1) / 2)]) / 2
    $rank = ($Values.Count - 1) * 0.95
    $lower = [int][Math]::Floor($rank)
    $p95 = $Values[$lower] + ($Values[[int][Math]::Ceiling($rank)] - $Values[$lower]) * ($rank - $lower)
    [pscustomobject]@{
        Capture=$Capture
        MetricGroup=$Group
        Count=$Values.Count
        MeanMs=[Math]::Round($mean,6)
        StdevMs=[Math]::Round([Math]::Sqrt($squares / ($Values.Count - 1)),6)
        MedianMs=[Math]::Round($median,6)
        P95Ms=[Math]::Round($p95,6)
    }
}

$summary = foreach ($label in @('Baseline','Combined')) {
    $rows = Import-Csv (Join-Path $PSScriptRoot "$label-frame-fire.csv")
    $open = @($rows | Where-Object { $_.Duration -eq '+inf' })
    Write-Host "$label open timing scopes omitted: $($open.Count)"
    $rows = $rows | Where-Object { $_.Duration -ne '+inf' } | Sort-Object { [double]$_.StartTime }
    $frames = @($rows | Where-Object TimerName -eq 'FEngineLoop::Tick')
    $events = @($rows | Where-Object TimerName -eq 'ProjectPlaygroundFire')
    Measure-Durations $label 'AllEngineLoopTicks' @($frames | ForEach-Object { [double]$_.Duration * 1000 })
    if (!$events.Count) { continue }

    $firstEvent = 0
    $overlappingFrames = [Collections.Generic.List[double]]::new()
    $scopeDurations = [Collections.Generic.List[double]]::new()
    foreach ($frame in $frames) {
        $start = [double]$frame.StartTime
        $end = [double]$frame.EndTime
        while ($firstEvent -lt $events.Count -and [double]$events[$firstEvent].EndTime -le $start) { $firstEvent++ }
        $union = 0.0
        $coveredEnd = $start
        for ($index = $firstEvent; $index -lt $events.Count -and [double]$events[$index].StartTime -lt $end; $index++) {
            $eventStart = [Math]::Max([double]$events[$index].StartTime, $coveredEnd)
            $eventEnd = [Math]::Min([double]$events[$index].EndTime, $end)
            if ($eventEnd -gt $eventStart) {
                $union += $eventEnd - $eventStart
                $coveredEnd = $eventEnd
            }
        }
        if ($union -gt 0) {
            $overlappingFrames.Add([double]$frame.Duration * 1000)
            $scopeDurations.Add($union * 1000)
        }
    }
    Measure-Durations $label 'EngineLoopTicksWithFireActorScope' $overlappingFrames.ToArray()
    Measure-Durations $label 'FireActorScopeUnionPerActiveFrame' $scopeDurations.ToArray()
}
$summary | Export-Csv (Join-Path $PSScriptRoot 'summary.csv') -NoTypeInformation
$summary | Format-Table -AutoSize

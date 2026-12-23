
param([Parameter(Mandatory=$true)][string]$ProjectDir,[Parameter(Mandatory=$true)][string]$OutputDir)
$ErrorActionPreference='Stop'
$out=$OutputDir
$status=Join-Path $out 'status.log'
function WriteStatus([string]$m){ "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss K') $m" | Add-Content -LiteralPath $status -Encoding UTF8 }
function WaitIdle {
    $deadline=(Get-Date).AddMinutes(15)
    while(Get-Process -Name UnrealEditor,UnrealEditor-Cmd,UnrealBuildTool,LiveCodingConsole,cl,link,UbaHost -ErrorAction SilentlyContinue){
        if((Get-Date) -gt $deadline){throw 'Timed out waiting for an idle editor'}
        Start-Sleep -Seconds 10
    }
}
try {
    $buildCommit=(git -C $ProjectDir rev-parse HEAD).Trim()
    if($LASTEXITCODE -or -not $buildCommit.StartsWith('39ecedd')){throw 'Unexpected measured build revision'}
    $runtimeDifferences=@(git -C $ProjectDir diff --name-only 5c4006a HEAD -- 'Source/ProjectProject01' 'Config' 'Content')
    if($LASTEXITCODE -or $runtimeDifferences.Count){throw 'Unexpected difference in the game runtime or its content'}
    $engine='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
    function Run([string]$label,[string]$test,[int]$count,[string]$extra='') {
        WaitIdle
        $folder=Join-Path $out $label
        [IO.Directory]::CreateDirectory($folder)|Out-Null
        $log=Join-Path $folder 'Run.log'
        $memory=Join-Path $folder 'Memory.csv'
        [IO.File]::WriteAllText($memory,('UtcTime,PID,WorkingSetMiB,PrivateMiB,Handles'+[Environment]::NewLine),[Text.UTF8Encoding]::new($false))
        $arg='"'+(Join-Path $ProjectDir 'ProjectDFSD.uproject')+'" -unattended -nopause -nosplash -RenderOffscreen -NoLiveCoding -ForceAutoTestExit -BotSimMap=MultiplayTest -BotSimDilation=4 -BotSimLimit=600 "-TestExit=Automation Test Queue Empty" "-ExecCmds=Automation RunTests '+$test+'" "-AbsLog='+$log+'" "-UserDir='+$folder+'" '+$extra
        $process=Start-Process -FilePath $engine -ArgumentList $arg -WorkingDirectory $ProjectDir -WindowStyle Hidden -PassThru
        WriteStatus "Starting $label expected=$count PID=$($process.Id) revision=$buildCommit"
        $limit=(Get-Date).AddHours(2)
        do {
            $process.Refresh()
            if($process.HasExited){break}
            if((Get-Date) -ge $limit){throw "Owned test process exceeded cap, PID $($process.Id)"}
            $row='{0},{1},{2},{3},{4}' -f (Get-Date).ToUniversalTime().ToString('o'),$process.Id,
                [math]::Round($process.WorkingSet64/1MB,2),[math]::Round($process.PrivateMemorySize64/1MB,2),$process.HandleCount
            [IO.File]::AppendAllText($memory,$row+[Environment]::NewLine,[Text.UTF8Encoding]::new($false))
        } while(-not $process.WaitForExit(5000))
        if($process.ExitCode -ne 0){throw "$label exit=$($process.ExitCode)"}
        $completed=@(Select-String -LiteralPath $log -Pattern 'Test Completed.*Result=\{Success\}')
        $results=@(Select-String -LiteralPath $log -Pattern '\[BotSim\] Run=(\S+).*Result=(OneEscaped|BothEscaped|MannequinWin)')
        $distinct=@($results | ForEach-Object {$_.Matches[0].Groups[1].Value} | Sort-Object -Unique)
        if($completed.Count -ne $count -or $distinct.Count -ne $count){throw "$label test count=$($completed.Count) result count=$($distinct.Count) expected=$count"}
        $results | ForEach-Object Line | Set-Content -LiteralPath (Join-Path $folder 'Outcomes.txt') -Encoding UTF8
        Select-String -LiteralPath $log -Pattern '\[BotSim\] Cost Run=' | ForEach-Object Line | Set-Content -LiteralPath (Join-Path $folder 'Costs.txt') -Encoding UTF8
        WriteStatus "Completed $label uniqueResults=$count"
    }
    Run 'RepeatedMatches' 'ProjectProject01.Simulation.BotMatch.Level5' 20 '-LogCmds="LogGarbage Verbose"'
    $names=(1..3 | ForEach-Object {'ProjectProject01.Simulation.BotMatch.Level5.Run'+$_.ToString('00')}) -join '+'
    $baselineTrace=Join-Path $out 'Baseline.utrace'
    $stressTrace=Join-Path $out 'Combined.utrace'
    Run 'Baseline' $names 3 ('-trace=cpu,gpu,frame,bookmark "-tracefile='+$baselineTrace+'" "-BotSimCustom=mannequinCount:10;timeLimitSeconds:300;spreadingFire:false"')
    Run 'Combined' $names 3 ('-trace=cpu,gpu,frame,bookmark "-tracefile='+$stressTrace+'" "-BotSimCustom=mannequinCount:10;timeLimitSeconds:300;spreadingFire:true"')
    if(!(Test-Path -LiteralPath $baselineTrace) -or !(Test-Path -LiteralPath $stressTrace)){throw 'Missing comparison Insights trace'}
    WriteStatus 'Complete: repeated-match and combined-load captures collected'
} catch { WriteStatus ('FAILED: '+$_.Exception.Message); exit 1 }

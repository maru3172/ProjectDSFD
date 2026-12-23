# Measures how long a lowered or raised working fire shutter takes to change the navmesh and mannequin paths
# (ProjectProject01.Navigation.ShutterNavLatency) in a -game process on the MultiplayTest map. Build the editor first.
# usage: pwsh -File RunShutterNavLatency.ps1 -ProjectRoot <project folder> -WorkDir <new folder> [-Runs 3] [-MaxFps 60] [-Repeats 3] [-Cases 8]
param([Parameter(Mandatory)][string]$ProjectRoot,[Parameter(Mandatory)][string]$WorkDir,[int]$Runs=3,[int]$MaxFps=60,[int]$Repeats=3,[int]$Cases=8)
$ErrorActionPreference='Stop'
$engineVersion=(Get-Content -Raw (Join-Path $ProjectRoot 'ProjectDFSD.uproject') | ConvertFrom-Json).EngineAssociation
$exe="C:\Program Files\Epic Games\UE_$engineVersion\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$runLog=Join-Path $WorkDir 'runs.log'  # not $runs: PowerShell names ignore case and -Runs is the count
for($k=1;$k -le $Runs;$k++){
    $log=Join-Path $WorkDir ("run-{0:d2}.log" -f $k)
    Remove-Item -LiteralPath $log -ErrorAction SilentlyContinue
    $a=@("`"$(Join-Path $ProjectRoot 'ProjectDFSD.uproject')`"",'/Game/MyProject/Level/MultiplayTest','-game','-nullrhi','-nosound','-unattended','-nosplash','-nopause','-forcelogflush',
        "-abslog=`"$log`"",'-ProjectShutterNavLatency',"-ProjectShutterNavLatencyRepeats=$Repeats","-ProjectShutterNavLatencyCases=$Cases",
        "-ExecCmds=`"t.MaxFPS $MaxFps,Automation RunTests ProjectProject01.Navigation.ShutterNavLatency`"",'-TestExit="Automation Test Queue Empty"')
    $p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $ProjectRoot
    if(!$p.WaitForExit(900000)){Stop-Process -Id $p.Id -Force;$p.WaitForExit()}
    $res=(Select-String -LiteralPath $log -Pattern 'Test Completed\. Result=\{(\w+)\}.*ShutterNavLatency' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ','
    "[$(Get-Date -Format o)] run $k exit $($p.ExitCode) result $res" | Add-Content $runLog
}

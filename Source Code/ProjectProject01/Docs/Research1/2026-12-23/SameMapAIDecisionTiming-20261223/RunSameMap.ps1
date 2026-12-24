param([Parameter(Mandatory)][string]$ProjectRoot)
$ErrorActionPreference='Stop'
$uproject=Join-Path $ProjectRoot 'ProjectDFSD.uproject'
$v=(Get-Content -LiteralPath $uproject -Raw | ConvertFrom-Json).EngineAssociation
$exe="C:\Program Files\Epic Games\UE_$v\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$out=$PSScriptRoot
$status=Join-Path $out 'runs.log'
$temp=Join-Path $env:TEMP 'ProjectDSFD-SameMapTrace-20261223'
New-Item -ItemType Directory -Path $temp -Force | Out-Null
function Note($message){ "[$(Get-Date -Format o)] $message" | Tee-Object -FilePath $status -Append }
$orders=@(
    ,@('basic-29','chain-29','chain-58','chain-99')
    ,@('chain-58','chain-99','chain-29','basic-29')
    ,@('chain-29','basic-29','chain-99','chain-58')
)
for($rep=0;$rep -lt $orders.Count;$rep++){
    foreach($condition in $orders[$rep]){
        $variant,$count=$condition -split '-'
        $label=('{0}-r{1}' -f $condition,($rep+1))
        $ai=if($variant -eq 'basic'){'Basic'}else{'TwoStage'}
        $trace=Join-Path $temp "$label.utrace"
        $log=Join-Path $out "$label.log"
        if(Test-Path -LiteralPath $log){throw "Log already exists for $label"}
        $user=Join-Path $out "user-$label"
        $argsList=@(('"{0}"' -f $uproject),'-unattended','-nop4','-nosplash','-nosound','-nullrhi',
            ('-UserDir="{0}"' -f $user),('-abslog="{0}"' -f $log),
            '-ExecCmds="Automation RunTests ProjectProject01.Simulation.SingleCompare.Partner.Reactive.Run01"',
            '-TestExit="Automation Test Queue Empty"','-trace=cpu,frame',("-tracefile=$trace"),
            '-SingleSimMap=TwoStageMannequinAITestLevelMannequinCountUp','-SingleSimExitFrom=LevelTest01',
            ("-SingleSimMannequinAI=$ai"),("-SingleSimMannequinCount=$count"),
            '-SinglePlayerShutterSeed=731','-SingleSimWaypoints=4','-SingleSimLookBack','-SingleSimDilation=1','-SingleSimLimit=24','-SingleSimRuns=1')
        Note "Starting $label on the 99-position map at shutter seed 731"
        $p=Start-Process -FilePath $exe -ArgumentList $argsList -WindowStyle Hidden -PassThru -WorkingDirectory $ProjectRoot
        if(-not $p.WaitForExit(240000)){Stop-Process -Id $p.Id; $p.WaitForExit();throw "$label timed out"}
        $pass=@(Select-String -LiteralPath $log -Pattern 'Test Completed. Result=\{Success\}').Count
        $cohort=@(Select-String -LiteralPath $log -Pattern "\[SingleSim\] TimingCohort Count=$count Original=99 Hash=[0-9A-F]{8}")
        if($p.ExitCode -ne 0 -or $pass -ne 1 -or $cohort.Count -ne 1 -or !(Test-Path -LiteralPath $trace)){
            Note "Failed $label exit=$($p.ExitCode) passed=$pass cohorts=$($cohort.Count)"
            throw "Inspect $log"
        }
        Copy-Item -LiteralPath $trace -Destination $out
        Note "Completed $label $($cohort[0].Line -replace '^.*TimingCohort ', '')"
    }
}

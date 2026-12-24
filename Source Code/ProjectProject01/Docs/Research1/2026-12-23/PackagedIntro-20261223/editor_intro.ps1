# Re-run the editor intro tests after moving their drive into FProjectSingleIntroFlowCheck (must still pass unchanged).
param([string]$ProjectRoot,[string]$Log)
$exe='C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$a=@("`"$(Join-Path $ProjectRoot 'ProjectDFSD.uproject')`"",'-unattended','-nopause','-nosplash','-RenderOffscreen','-NoLiveCoding','-forcelogflush',"-abslog=`"$Log`"",
    '-ExecCmds="Automation RunTests ProjectProject01.Editor.SingleIntroFlow+ProjectProject01.Editor.SingleIntroAfterTravel"','-TestExit="Automation Test Queue Empty"')
$p=Start-Process -FilePath $exe -ArgumentList $a -PassThru -WindowStyle Hidden -WorkingDirectory $ProjectRoot
if(!$p.WaitForExit(900000)){Stop-Process -Id $p.Id -Force}
"exit $($p.ExitCode)"

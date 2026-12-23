# Build editor and client, package, then run the packaged soak through the round-trip tool.
param([int]$Cycles=8)
$ErrorActionPreference='Stop'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\PackagedSoak-20261223'; New-Item -ItemType Directory -Force -Path $out | Out-Null
Push-Location $w
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 *> (Join-Path $out 'editor-build.log'); "editor build exit $LASTEXITCODE"; if($LASTEXITCODE){exit 1}
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 -Target ProjectDFSD -Configuration Development *> (Join-Path $out 'client-build.log'); "client build exit $LASTEXITCODE"; if($LASTEXITCODE){exit 1}
Pop-Location
& 'C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat' BuildCookRun "-project=$w\ProjectDFSD.uproject" -target=ProjectDFSD -platform=Win64 -clientconfig=Development -skipbuild -cook -stage -pak -archive "-archivedirectory=$out\Client" -unattended *> (Join-Path $out 'client-package.log')
"package exit $LASTEXITCODE"; if($LASTEXITCODE){exit 1}
pwsh -NoProfile -File (Join-Path $w 'Tools\ProjectProject01SmokeTest\RunPackagedRoundTrip.ps1') -ProjectRoot $w -ClientExe (Join-Path $out 'Client\Windows\ProjectDFSD.exe') -WorkDir (Join-Path $out "run-$Cycles") -Test PackagedSoak -TimeoutSec (180+100*$Cycles) -ExtraClientArgs "-ProjectPackagedSoakCycles=$Cycles" *> (Join-Path $out "run-$Cycles-console.log")
"run exit $LASTEXITCODE"
Get-Content (Join-Path $out "run-$Cycles\runs.log") -Tail 3
Select-String -Path (Join-Path $out "run-$Cycles\packaged-client.log") -Pattern 'Test Completed|\[PackagedSoak\]|Error: (Packaged|Bot|Lobby|The )' | ForEach-Object { $l=$_.Line; $i=[Math]::Max(0,$l.IndexOf('[PackagedSoak]')); if($l -match 'Test Completed|Error'){$i=[Math]::Max(0,$l.IndexOf('LogAutomationController'))}; $l.Substring($i,[Math]::Min(220,$l.Length-$i)) }

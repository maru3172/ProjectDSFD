# Rebuild the client with the first-frames log, re-stage without cooking again, then run straight-in and from-title launches.
$ErrorActionPreference='Stop'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\PackagedIntro-20261223'
Push-Location $w
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 -Target ProjectDFSD -Configuration Development *> (Join-Path $out 'client-build-2.log'); "client build exit $LASTEXITCODE"; if($LASTEXITCODE){exit 1}
Pop-Location
& 'C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat' BuildCookRun "-project=$w\ProjectDFSD.uproject" -target=ProjectDFSD -platform=Win64 -clientconfig=Development -skipbuild -skipcook -stage -pak -archive "-archivedirectory=$out\Client" -unattended *> (Join-Path $out 'client-package-2.log')
"package exit $LASTEXITCODE"; if($LASTEXITCODE){exit 1}
$exe=Join-Path $out 'Client\Windows\ProjectDFSD.exe'; $t=Join-Path $w 'Tools\ProjectProject01SmokeTest\RunPackagedIntro.ps1'
pwsh -NoProfile -File $t -ClientExe $exe -WorkDir (Join-Path $out 'runs2') -Sizes 1920x1080 -Runs 3 *> (Join-Path $out 'runs2-console.log')
pwsh -NoProfile -File $t -ClientExe $exe -WorkDir (Join-Path $out 'runs2') -Sizes 1920x1080 -Runs 3 -FromTitle *> (Join-Path $out 'runs2-title-console.log')
Get-Content (Join-Path $out 'runs2\runs.log')
Get-ChildItem (Join-Path $out 'runs2') -Filter 'intro-*.log' | ForEach-Object { $_.Name; Select-String -LiteralPath $_.FullName -Pattern '\[PackagedIntro\] (OpenedFrom|First90FramesMs|Done)[^\r\n]*|Expected .([^'']+). to be true' | Select-Object -First 5 | ForEach-Object { $_.Matches[0].Value.Substring(0,[Math]::Min(330,$_.Matches[0].Value.Length)) } }

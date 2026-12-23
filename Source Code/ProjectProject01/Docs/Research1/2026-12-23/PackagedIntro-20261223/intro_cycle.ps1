# Build the client, package it, then run the packaged intro at five window sizes.
$ErrorActionPreference='Stop'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$out='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\PackagedIntro-20261223'
Push-Location $w
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 -Target ProjectDFSD -Configuration Development *> (Join-Path $out 'client-build.log'); "client build exit $LASTEXITCODE"; if($LASTEXITCODE){exit 1}
Pop-Location
& 'C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\RunUAT.bat' BuildCookRun "-project=$w\ProjectDFSD.uproject" -target=ProjectDFSD -platform=Win64 -clientconfig=Development -skipbuild -cook -stage -pak -archive "-archivedirectory=$out\Client" -unattended *> (Join-Path $out 'client-package.log')
"package exit $LASTEXITCODE"; if($LASTEXITCODE){exit 1}
pwsh -NoProfile -File (Join-Path $w 'Tools\ProjectProject01SmokeTest\RunPackagedIntro.ps1') -ClientExe (Join-Path $out 'Client\Windows\ProjectDFSD.exe') -WorkDir (Join-Path $out 'runs') *> (Join-Path $out 'runs-console.log')
"runs exit $LASTEXITCODE"
Get-Content (Join-Path $out 'runs\runs.log')
Get-ChildItem (Join-Path $out 'runs') -Filter 'intro-*.log' | ForEach-Object { $f=$_.FullName; Select-String -LiteralPath $f -Pattern '\[PackagedIntro\] (Viewport|Done)[^\r\n]*' | Select-Object -First 2 | ForEach-Object { $_.Matches[0].Value } }

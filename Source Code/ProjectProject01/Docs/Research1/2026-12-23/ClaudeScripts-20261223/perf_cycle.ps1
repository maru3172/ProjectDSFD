# Build the measurement worktree, run the 12 same-map timing trials into <Phase>, then export and summarise.
param([Parameter(Mandatory)][string]$Phase)
$ErrorActionPreference='Stop'
$w='C:\Users\maru3\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01'
$src='C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\SameMapAIDecisionTiming-20261223'
$out="C:\DSFD\ProjectDSFD\Source Code\ProjectProject01\Saved\Research1\TwoStageChaseCost-20261223\$Phase"
if(Test-Path -LiteralPath $out){throw "$out exists"}
New-Item -ItemType Directory -Path $out | Out-Null
foreach($f in 'RunSameMap.ps1','ExportAndSummarize.ps1','ProjectAiTimingReport.cs'){Copy-Item (Join-Path $src $f) $out}
Push-Location $w
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 *> (Join-Path $out 'build.log'); $b=$LASTEXITCODE; Pop-Location
"build exit $b"; if($b){exit 1}
$temp=Join-Path $env:TEMP "ProjectDSFD-ChaseCost-$Phase"; Remove-Item -Recurse -Force $temp -ErrorAction SilentlyContinue
# RunSameMap writes traces to this fixed folder first; start empty so no earlier trace is reused.
Remove-Item -Recurse -Force (Join-Path $env:TEMP "ProjectDSFD-SameMapTrace-20261223") -ErrorAction SilentlyContinue
pwsh -NoProfile -File (Join-Path $out 'RunSameMap.ps1') -ProjectRoot $w *> (Join-Path $out 'run-console.log'); "runs exit $LASTEXITCODE"
New-Item -ItemType Directory -Force -Path $temp | Out-Null
pwsh -NoProfile -File (Join-Path $out 'ExportAndSummarize.ps1') -TempFolder $temp *> (Join-Path $out 'export-console.log'); "export exit $LASTEXITCODE"

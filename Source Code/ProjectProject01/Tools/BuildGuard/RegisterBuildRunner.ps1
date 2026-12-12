# Registers this PC as a team build PC (GitHub Actions self-hosted runner) for the Unreal build check.
#
# Routing (unreal-build.yml, job "route"): a PR is built on its author's own PC first (runner label unreal-<github login>);
# when that PC is offline, on any online team build PC (label unreal). So each member can keep their own PC on and build
# their own PRs, and nobody has to keep a PC on for everyone.
#
# Usage (PowerShell, normal user, in the repository folder):
#   1. Ask the repository admin for a registration token (Git manager → PR · 자동 검사 → "팀원 빌드 서버 등록 토큰").
#      The token is valid for one hour.
#   2. pwsh -File "Source Code/ProjectProject01/Tools/BuildGuard/RegisterBuildRunner.ps1" -Token <token> -Login <your GitHub login>
#   The runner starts now and again at every logon (Task Scheduler). Its window must stay open (minimize it).
#
# Requirements: the Unreal Engine version named in ProjectDFSD.uproject (EngineAssociation) at -EngineDir (default: the
# launcher's folder C:\Program Files\Epic Games\UE_<version>), about 30 GB free on the runner drive for the build checkout.
# Code from team PRs runs on this PC. Pull requests from forks never run here (the workflow excludes them).
param(
    [Parameter(Mandatory)][string]$Token,
    [string]$Login = '',
    [string]$Repository = 'maru3172/ProjectDSFD',
    [string]$RunnerDir = 'C:\actions-runner',
    [string]$EngineDir = '',   # empty: UE_<EngineAssociation of ProjectDFSD.uproject> in the launcher's default folder
    [string]$TaskName = 'GitHub Actions Runner (ProjectDSFD unreal)'
)
$ErrorActionPreference = 'Stop'

if (-not $Login) {
    $gh = Get-Command gh -ErrorAction SilentlyContinue
    if ($gh) { $Login = (& $gh.Source api user --jq .login 2>$null) }
    if (-not $Login) { throw 'Pass -Login <your GitHub login> (or log in with: gh auth login).' }
}
$Login = $Login.Trim().ToLowerInvariant()
if ($Login -notmatch '^[a-z0-9-]+$') { throw "Not a GitHub login: $Login" }
$engineVersion = (Get-Content -LiteralPath (Join-Path $PSScriptRoot '..\..\ProjectDFSD.uproject') -Raw | ConvertFrom-Json).EngineAssociation
if (-not $EngineDir) { $EngineDir = "C:\Program Files\Epic Games\UE_$engineVersion" }
if (-not (Test-Path -LiteralPath (Join-Path $EngineDir 'Engine\Build\BatchFiles\Build.bat'))) {
    throw "Unreal Engine $engineVersion not found at $EngineDir. Install it or pass -EngineDir."
}
if (Test-Path -LiteralPath (Join-Path $RunnerDir '.runner')) {
    throw "$RunnerDir is already a registered runner. Remove it first: cd $RunnerDir; .\config.cmd remove --token <removal token>"
}

# Latest official runner release for Windows x64.
New-Item -ItemType Directory -Force -Path $RunnerDir | Out-Null
$release = Invoke-RestMethod -Uri 'https://api.github.com/repos/actions/runner/releases/latest' -Headers @{ 'User-Agent' = 'build-runner-setup' }
$asset = $release.assets | Where-Object { $_.name -match '^actions-runner-win-x64-[0-9.]+\.zip$' } | Select-Object -First 1
if (-not $asset) { throw 'Could not find the Windows x64 runner package in the latest release.' }
$zip = Join-Path $env:TEMP $asset.name
Write-Host "Downloading $($asset.name)"
Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zip -Headers @{ 'User-Agent' = 'build-runner-setup' }
Expand-Archive -LiteralPath $zip -DestinationPath $RunnerDir -Force
Remove-Item -LiteralPath $zip -Force

# Labels: "unreal" puts this PC in the shared pool, "unreal-<login>" lets the workflow pick it first for the owner's PRs.
$name = "$($env:COMPUTERNAME)-unreal"
Push-Location $RunnerDir
try {
    & .\config.cmd --unattended --url "https://github.com/$Repository" --token $Token --name $name --labels "unreal,unreal-$Login" --work _work --replace
    if ($LASTEXITCODE -ne 0) { throw "Runner registration failed (exit $LASTEXITCODE). The token may have expired (1 hour); ask for a new one." }
} finally { Pop-Location }

# Start at logon in the user's session (the build needs the user's engine install and drive access), no time limit,
# also on battery. Same task name as on the admin PC so the Git manager's "빌드 서버 켜기" works everywhere.
$action = New-ScheduledTaskAction -Execute (Join-Path $RunnerDir 'run.cmd') -WorkingDirectory $RunnerDir
$trigger = New-ScheduledTaskTrigger -AtLogOn -User "$env:USERDOMAIN\$env:USERNAME"
$settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero)
$principal = New-ScheduledTaskPrincipal -UserId "$env:USERDOMAIN\$env:USERNAME" -LogonType Interactive
Register-ScheduledTask -TaskName $TaskName -Action $action -Trigger $trigger -Settings $settings -Principal $principal -Force | Out-Null
Start-ScheduledTask -TaskName $TaskName

Write-Host ""
Write-Host "Registered build PC '$name' with labels unreal, unreal-$Login."
Write-Host "Your PRs build on this PC while it is on; otherwise on any other online team build PC."
Write-Host "Keep the runner window open (minimize it). Closing it stops the build PC until the next logon."

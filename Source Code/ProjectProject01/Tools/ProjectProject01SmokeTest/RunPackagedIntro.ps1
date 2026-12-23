# Runs the single-player intro (ProjectProject01.SinglePlayer.PackagedIntroFlow) in a packaged Development client at several
# window sizes. Each run starts on SinglePlayerIntro, drives the intro to the title with the editor test's checks, and saves
# viewport screenshots. No sound (the intro's sounds are procedural objects, created without an audio device).
# Use -FromTitle: launched straight into the intro map, the automation starts about 5 s after the intro does (12-23), past
# its 2.25 s opening fade, so the two fade checks cannot be observed.
# usage: pwsh -File RunPackagedIntro.ps1 -ClientExe <packaged ProjectDFSD.exe> -WorkDir <new folder> -FromTitle [-Sizes 1280x720,1920x1080] [-Runs 1]
param([Parameter(Mandatory)][string]$ClientExe,[Parameter(Mandatory)][string]$WorkDir,
    [string[]]$Sizes=@('1280x720','1920x1080','2560x1080','1600x1200','1920x1200'),[int]$Runs=1,
    [switch]$FromTitle)  # start on the game's default map and open the intro from there, as a new game does, instead of launching into it
$ErrorActionPreference='Stop'
$Sizes=@($Sizes | ForEach-Object { $_ -split ',' } | Where-Object { $_ -match '^\d+x\d+$' })  # pwsh -File passes "a,b" as one string
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$runLog=Join-Path $WorkDir 'runs.log'
foreach($size in $Sizes){
    $w,$h=$size.Split('x')
    for($k=1;$k -le $Runs;$k++){
        $tag="$size-r$k"+$(if($FromTitle){'-title'}else{''}); $log=Join-Path $WorkDir "intro-$tag.log"; $shots=Join-Path $WorkDir "shots-$tag"
        Remove-Item -LiteralPath $log -ErrorAction SilentlyContinue
        $a=@($(if($FromTitle){'-ProjectPackagedIntroFromTitle'}else{'/Game/MyProject/Level/SinglePlayerIntro'}),'-windowed',"-ResX=$w","-ResY=$h",'-ForceRes','-nosound','-unattended','-nosplash','-forcelogflush',
            ('-UserDir="{0}"' -f (Join-Path $WorkDir "user-$tag")),"-abslog=`"$log`"",'-ProjectPackagedIntro',"-ProjectPackagedIntroShots=`"$shots`"",
            '-ExecCmds="Automation RunTests ProjectProject01.SinglePlayer.PackagedIntroFlow"','-TestExit="Automation Test Queue Empty"')
        $p=Start-Process -FilePath $ClientExe -ArgumentList $a -PassThru -WorkingDirectory (Split-Path $ClientExe)
        if(!$p.WaitForExit(400000)){Stop-Process -Id $p.Id -Force;$p.WaitForExit()}
        $res=(Select-String -LiteralPath $log -Pattern 'Test Completed\. Result=\{(\w+)\}.*PackagedIntroFlow' | ForEach-Object { $_.Matches[0].Groups[1].Value }) -join ','
        "[$(Get-Date -Format o)] $tag exit $($p.ExitCode) result $res" | Add-Content $runLog
    }
}

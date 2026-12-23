param([Parameter(Mandatory)][string]$ProjectRoot,[Parameter(Mandatory)][string]$ClientExe)
$ErrorActionPreference='Stop'
$work=$PSScriptRoot
$backend=Join-Path $ProjectRoot 'Tools/ProjectProject01Backend'
$engineVersion=(Get-Content (Join-Path $ProjectRoot 'ProjectDFSD.uproject') -Raw|ConvertFrom-Json).EngineAssociation
$editor="C:\Program Files\Epic Games\UE_$engineVersion\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
if(!(Test-Path -LiteralPath $ClientExe)){throw 'Packaged client executable missing'}
$mysqlDir='C:/Program Files/MySQL/MySQL Server 8.0'
$dbPort=23307  # 12-23 Claude: isolated tests use 23307 (project rule); Codex draft used 35067
$gamePort=17821
$api='http://127.0.0.1:5080'
$datadir=Join-Path $work 'database'
if(Test-Path -LiteralPath $datadir){throw 'The test requires a new database directory'}
function Note($step){ "[$(Get-Date -Format o)] $step" | Tee-Object -FilePath (Join-Path $work 'runs.log') -Append }
function New-Entropy {
    $random=[Security.Cryptography.RandomNumberGenerator]::Create()
    try { $bytes=New-Object byte[] 32; $random.GetBytes($bytes); return [Convert]::ToBase64String($bytes) }
    finally { $random.Dispose() }
}
if (Get-NetTCPConnection -State Listen -ErrorAction SilentlyContinue | Where-Object LocalPort -in $dbPort,5080) { throw 'The local QA port is already in use' }
if (Get-NetUDPEndpoint -ErrorAction SilentlyContinue | Where-Object LocalPort -eq $gamePort) { throw 'The local QA game port is already in use' }
if(Get-Process -Name UnrealEditor,UnrealEditor-Cmd,UnrealBuildTool,cl,link,UbaHost -ErrorAction SilentlyContinue){throw 'Wait for other Unreal tasks before the dedicated smoke test'}

New-Item -ItemType Directory -Path $datadir | Out-Null
$mysqld=Join-Path $mysqlDir 'bin/mysqld.exe'
$mysql=Join-Path $mysqlDir 'bin/mysql.exe'
$baseFlags=@('--no-defaults',('--basedir="{0}"' -f $mysqlDir),('--datadir="{0}"' -f $datadir))
$db=$null; $apiProc=$null; $client=$null; $configured=$false; $bin=Join-Path $work 'backend'
$adminKey=New-Entropy
$admin=@{'X-ProjectProject01-Admin-Key'=$adminKey}
try {
    Note 'Initializing a disposable loopback MySQL environment'
    $init=Start-Process -FilePath $mysqld -ArgumentList ($baseFlags+@('--initialize-insecure','--console')) -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $work 'mysql-init.log')
    if(!$init.WaitForExit(180000)){Stop-Process -Id $init.Id;throw 'MySQL initialization timed out'}
    if($init.ExitCode -ne 0){throw "MySQL initialization failed ($($init.ExitCode))"}
    $db=Start-Process -FilePath $mysqld -ArgumentList ($baseFlags+@('--bind-address=127.0.0.1',"--port=$dbPort",'--mysqlx=OFF','--local-infile=OFF','--console')) -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $work 'mysql.log')
    $limit=(Get-Date).AddSeconds(50)
    do{
        if($db.HasExited){throw 'Isolated MySQL exited'}
        $up=Get-NetTCPConnection -LocalPort $dbPort -State Listen -ErrorAction SilentlyContinue
        if(!$up){Start-Sleep -Milliseconds 750}
    }until($up -or (Get-Date) -gt $limit)
    if(!$up){throw 'Isolated MySQL is not listening'}
    $password=[guid]::NewGuid().ToString('N')+[guid]::NewGuid().ToString('N')
    $sql="CREATE USER 'dsfd_fixture'@'127.0.0.1' IDENTIFIED BY '$password'; GRANT ALL ON projectproject01.* TO 'dsfd_fixture'@'127.0.0.1'; ALTER USER 'root'@'localhost' IDENTIFIED BY '$([guid]::NewGuid().ToString('N'))';"
    $sql | & $mysql --no-defaults --host=127.0.0.1 "--port=$dbPort" --user=root
    if($LASTEXITCODE){throw 'Isolated schema account setup failed'}

    Note 'Building the backend against the isolated project checkout'
    $bin=Join-Path $work 'backend'
    & dotnet build (Join-Path $backend 'ProjectProject01Backend.csproj') -c Debug -o $bin *> (Join-Path $work 'api-build.log')
    if($LASTEXITCODE){throw 'Backend build failed'}
    $env:ConnectionStrings__ProjectProject01="Server=127.0.0.1;Port=$dbPort;User ID=dsfd_fixture;Password=$password;SslMode=Disabled"
    $env:GameServer__SharedSecret=New-Entropy
    $env:GameServer__TicketKey=New-Entropy
    $env:Administrator__ApiKey=$adminKey
    $env:Bots__EnableDedicatedMatches='true'
    $env:ASPNETCORE_ENVIRONMENT='Production'
    $apiArgs=@(('"{0}"' -f (Join-Path $bin 'ProjectProject01Backend.dll')),'--urls',$api,'--contentRoot',('"{0}"' -f $backend))
    $apiProc=Start-Process -FilePath (Get-Command dotnet).Source -ArgumentList $apiArgs -WorkingDirectory $backend -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $work 'api.log') -RedirectStandardError (Join-Path $work 'api-error.log')
    $limit=(Get-Date).AddSeconds(65)
    $health=$null
    do {
        if($apiProc.HasExited){throw 'Isolated backend exited'}
        try { $health=Invoke-WebRequest "$api/health" -UseBasicParsing -TimeoutSec 3 } catch { Start-Sleep -Milliseconds 750 }
    }until($health.StatusCode -eq 200 -or (Get-Date) -gt $limit)
    if($health.StatusCode -ne 200){throw 'Isolated backend health probe failed'}
    Note 'Backend health returned HTTP 200'
    $settings=@{enabled=$true; executable=$editor; projectRoot=$ProjectRoot; editorLocalTest=$true; editorBackendUrl=$api; firstPort=$gamePort; maximumConcurrent=1}
    $reply=Invoke-WebRequest "$api/api/admin/game-server-demand" -Headers $admin -Method Put -ContentType 'application/json' -Body ($settings|ConvertTo-Json -Compress) -UseBasicParsing -TimeoutSec 15
    Note "Operator configured the independent editor dedicated server with HTTP $($reply.StatusCode)"
    $configured=$true
    $env:PROJECT_QA_ROUND_TRIP_ACCOUNT='e2e_'+[guid]::NewGuid().ToString('N').Substring(0,10)
    $env:PROJECT_QA_ROUND_TRIP_PASSWORD='Qa7!'+[guid]::NewGuid().ToString('N')
    $data=@{accountId=$env:PROJECT_QA_ROUND_TRIP_ACCOUNT; password=$env:PROJECT_QA_ROUND_TRIP_PASSWORD; displayName='Local QA'}
    # 12-23 Claude: the backend rejects requests without the client version headers (VersionMismatch); send the configured versions like the packaged client does.
    $compat=(Get-Content (Join-Path $backend 'appsettings.json') -Raw|ConvertFrom-Json).Compatibility
    $versionHeaders=@{'X-ProjectProject01-Client-Build'="$($compat.ClientBuildVersion)";'X-ProjectProject01-Api-Version'="$($compat.ApiVersion)";'X-ProjectProject01-Game-Data-Version'="$($compat.GameDataVersion)";'X-ProjectProject01-Network-Protocol'="$($compat.NetworkProtocolVersion)"}
    Note ("Version headers: "+(($versionHeaders.GetEnumerator()|Sort-Object Name|ForEach-Object{"$($_.Name)=$($_.Value)"}) -join ' '))
    $registration=Invoke-WebRequest "$api/api/auth/register" -Method Post -Headers $versionHeaders -ContentType 'application/json' -Body ($data|ConvertTo-Json -Compress) -UseBasicParsing -TimeoutSec 15
    Note "Isolated fixture account created with HTTP $($registration.StatusCode)"

    $log=Join-Path $work 'packaged-client.log'
    $clientArgs=@('-unattended','-windowed','-ResX=1280','-ResY=720','-d3d12','-nosound','-nosplash',
        ('-UserDir="{0}"' -f (Join-Path $work 'client-user')),('-abslog="{0}"' -f $log),'-ProjectPackagedRoundTrip',
        '-ini:Engine:[/Script/ProjectProject01.ProjectProject01AuthSubsystem]:ApiBaseUrl=http://127.0.0.1:5080,[/Script/ProjectProject01.ProjectProject01LobbySubsystem]:ApiBaseUrl=http://127.0.0.1:5080,[/Script/ProjectProject01.ProjectProject01GameInstance]:SecurityApiBaseUrl=http://127.0.0.1:5080','-ini:Game:[/Script/ProjectProject01.ProjectProject01AuthSubsystem]:ApiBaseUrl=http://127.0.0.1:5080,[/Script/ProjectProject01.ProjectProject01LobbySubsystem]:ApiBaseUrl=http://127.0.0.1:5080,[/Script/ProjectProject01.ProjectProject01GameInstance]:SecurityApiBaseUrl=http://127.0.0.1:5080','-ExecCmds="Automation RunTests ProjectProject01.Multiplayer.PackagedRoundTrip"','-TestExit="Automation Test Queue Empty"')
    # 12-23 Claude: -ini command-line overrides did not change the packaged client's backend address (retry-04/05 still called the VPN address).
    # Write the loopback address into the client's own user config layer, which the packaged build reads after the defaults.
    $userConfig=Join-Path $work 'client-user/Saved/Config/Windows'; New-Item -ItemType Directory -Force -Path $userConfig | Out-Null
    $sections="[/Script/ProjectProject01.ProjectProject01AuthSubsystem]`r`nApiBaseUrl=$api`r`nAllowedInsecureVpnApiBaseUrl=$api`r`n`r`n[/Script/ProjectProject01.ProjectProject01LobbySubsystem]`r`nApiBaseUrl=$api`r`nAllowedInsecureVpnApiBaseUrl=$api`r`n`r`n[/Script/ProjectProject01.ProjectProject01GameInstance]`r`nSecurityApiBaseUrl=$api`r`nAllowedInsecureVpnSecurityApiBaseUrl=$api`r`n"
    foreach($name in 'Engine.ini','Game.ini'){ Set-Content -LiteralPath (Join-Path $userConfig $name) -Value $sections -Encoding utf8 }
    Note 'Client user config points the backend to the loopback fixture'
    Note 'Starting packaged Development client with the round-trip automation'
    $client=Start-Process -FilePath $ClientExe -ArgumentList $clientArgs -WorkingDirectory (Split-Path $ClientExe) -WindowStyle Hidden -PassThru
    if(!$client.WaitForExit(280000)){Stop-Process -Id $client.Id; $client.WaitForExit();throw 'Packaged round-trip wall clock limit reached'}
    $count=@(Select-String -LiteralPath $log -Pattern 'Test Completed. Result=\{Success\}.*PackagedRoundTrip').Count
    Note "Packaged round trip ended with exit $($client.ExitCode) and $count successes"
    if($client.ExitCode -ne 0 -or $count -ne 1){throw 'Inspect the preserved packaged and dedicated logs'}
} finally {
    if($configured -and $apiProc -and !$apiProc.HasExited){
        try{Invoke-WebRequest "$api/api/admin/game-server-demand" -Headers $admin -Method Put -ContentType 'application/json' -Body '{"enabled":false}' -UseBasicParsing -TimeoutSec 15|Out-Null} catch{Note 'Isolated dedicated server cleanup request failed'}
    }
    if($client -and !$client.HasExited){Stop-Process -Id $client.Id}
    if($apiProc -and !$apiProc.HasExited){Stop-Process -Id $apiProc.Id}
    if($db -and !$db.HasExited){Stop-Process -Id $db.Id -Force}
    # 12-23 Claude: Stop-Process on the Start-Process handle left mysqld running twice (Codex 10:19, Claude 14:28). Stop every mysqld on this data folder.
    Get-CimInstance Win32_Process -Filter "Name='mysqld.exe'" | Where-Object { $_.CommandLine -like "*$datadir*" } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
    Get-CimInstance Win32_Process -Filter "Name='dotnet.exe'" | Where-Object { $_.CommandLine -like "*$bin*" } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
    Start-Sleep 2; if(Get-NetTCPConnection -State Listen -ErrorAction SilentlyContinue | Where-Object LocalPort -in $dbPort,5080){ Note 'WARNING: a fixture port is still listening after cleanup' }
    Note 'Fixture processes stopped. Logs and disposable account database retained.'
}

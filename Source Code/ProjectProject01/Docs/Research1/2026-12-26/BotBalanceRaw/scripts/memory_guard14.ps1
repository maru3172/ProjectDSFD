# Keeps the laptop from running out of memory while the balance queue runs (12-29). Looks once a minute; if less than 2.5 GB can still be
# reserved twice in a row, it stops the newest measuring editor. The ladder plays the missing games again by itself.
param([string]$Queue)
function Say($m){ Add-Content -LiteralPath $Queue -Value ("{0} guard: {1}" -f (Get-Date -Format 'MM-dd HH:mm'),$m) -Encoding utf8 }
$low=0; $stopped=0
while($true){ Start-Sleep 60
  $tail=Get-Content -LiteralPath $Queue -Tail 6; if($tail -match 'done final14_queue|final14 STOP|final14 FAILED'){ "queue ended, guard stopped $stopped editors"; break }
  $free=(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory/1MB; if($free -lt 2.5){ $low++ } else { $low=0 }
  if($low -ge 2){ $e=@(Get-CimInstance Win32_Process -Filter "Name='UnrealEditor-Cmd.exe'" | Where-Object CommandLine -like '*Ladder*' | Sort-Object CreationDate -Descending)
    if($e.Count -ge 1){ Say ("{0:N1} GB left, stopping one of {1} editors" -f $free,$e.Count); Stop-Process -Id $e[0].ProcessId -Force -ErrorAction SilentlyContinue; $stopped++ }; $low=0; if($stopped -ge 4){ Say 'stopped 4 editors, giving up'; "stopped 4 editors"; break } } }

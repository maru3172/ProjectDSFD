# Removes only the engine caches (user-*\Intermediate) that tonight's measuring runs left. Logs, tables and results stay.
$ErrorActionPreference='Stop'
$root='C:\Users\USER\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01\Saved\Research1'
$names='AiBeforeAfter-20261228','AiShadow-20261228','AiShadow2-20261228','AiUsage-20261229','AiUsage1x-20261229','AiUsagePilot-20261229','AiUsagePilot2-20261229'
if(Get-Process UnrealEditor,UnrealEditor-Cmd -ErrorAction SilentlyContinue){ throw 'an editor is running' }
$before=(Get-PSDrive C).Free/1GB; $n=0
foreach($name in $names){ $dir=Join-Path $root $name; if(!(Test-Path -LiteralPath $dir)){ continue }
  foreach($u in Get-ChildItem -LiteralPath $dir -Directory -Filter 'user-*'){ $c=Join-Path $u.FullName 'Intermediate'
    if((Test-Path -LiteralPath $c) -and $c.StartsWith($root+'\Ai') -and $c.EndsWith('\Intermediate')){ Remove-Item -LiteralPath $c -Recurse -Force; $n++ } } }
'removed {0} cache folders, disk free {1:N1} -> {2:N1} GB' -f $n,$before,((Get-PSDrive C).Free/1GB)
foreach($name in $names){ $dir=Join-Path $root $name; if(Test-Path -LiteralPath $dir){ $f=Get-ChildItem -LiteralPath $dir -File; '{0}: {1} files kept, {2:N2} GB' -f $name,$f.Count,(($f | Measure-Object Length -Sum).Sum/1GB) } }

# Old measuring runs, all logged and merged: removes the engine's asset-list caches and temp copies whose original is in a result folder.
$ErrorActionPreference='Stop'
$root='C:\Users\USER\AppData\Local\Temp\ProjectDSFD-ChaseDispersion-920d829616064d72bb38bf19f7c7c5d1\Source Code\ProjectProject01\Saved\Research1'
if(Get-Process UnrealEditor,UnrealEditor-Cmd -ErrorAction SilentlyContinue){ throw 'an editor is running' }
$start=(Get-PSDrive C).Free/1GB; $n=0
$caches=@(Get-ChildItem -LiteralPath $root -Directory -Recurse -Depth 4 -Filter 'CachedAssetRegistry' | Where-Object { $_.Parent.Name -eq 'Intermediate' -and $_.FullName.StartsWith($root+'\') })
$caches | Group-Object { $_.FullName.Substring($root.Length+1).Split('\')[0] } | ForEach-Object { '  {0} x{1}' -f $_.Name,$_.Count }
foreach($c in $caches){ $other=@(Get-ChildItem -LiteralPath $c.FullName -File -Recurse | Where-Object Name -notlike 'CachedAssetRegistry*'); if($other.Count){ 'kept (unexpected files): '+$c.FullName; continue }; Remove-Item -LiteralPath $c.FullName -Recurse -Force; $n++ }
'caches removed {0} of {1}, disk free {2:N0} -> {3:N0} GB' -f $n,$caches.Count,$start,((Get-PSDrive C).Free/1GB)
$have=@{}; Get-ChildItem -LiteralPath $root -File -Recurse -Depth 2 -Include '*.csv','*.utrace' | ForEach-Object { $have["$($_.Name)|$($_.Length)"]=1 }
foreach($t in 'C:\Users\USER\AppData\Local\Temp\ProjectDSFD-ComplexityCsv','C:\Users\USER\AppData\Local\Temp\ProjectDSFD-ComplexityTraces'){ $gone=0; $kept=0; $size=0
  foreach($f in Get-ChildItem -LiteralPath $t -File){ if($have["$($f.Name)|$($f.Length)"]){ $size+=$f.Length; Remove-Item -LiteralPath $f.FullName -Force; $gone++ } else { $kept++ } }
  '{0}: removed {1} copies ({2:N1} GB), kept {3} without an original' -f (Split-Path $t -Leaf),$gone,($size/1GB),$kept }
'disk free {0:N0} GB' -f ((Get-PSDrive C).Free/1GB)

# JPEG copies (quality 80) of the screenshots from the valid from-title packaged intro runs, for the repository.
param([string]$Root)
Add-Type -AssemblyName System.Drawing
$enc=[System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object { $_.MimeType -eq 'image/jpeg' }
$p=New-Object System.Drawing.Imaging.EncoderParameters(1); $p.Param[0]=New-Object System.Drawing.Imaging.EncoderParameter([System.Drawing.Imaging.Encoder]::Quality,[long]80)
$n=0
Get-ChildItem (Join-Path $Root 'runs2') -Directory -Filter 'shots-*-title' | ForEach-Object {
  $dst=Join-Path $Root ("shots-jpg\" + $_.Name.Substring(6)); New-Item -ItemType Directory -Force $dst | Out-Null
  Get-ChildItem $_.FullName -Filter *.png | ForEach-Object { $img=[System.Drawing.Image]::FromFile($_.FullName); $img.Save((Join-Path $dst ($_.BaseName+'.jpg')),$enc,$p); $img.Dispose(); $n++ }
}
"jpg $n"

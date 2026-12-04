param(
 [Parameter(Mandatory=$true)][string]$Capture,
 [string]$Dxc,
 [string]$Output = ".\CAS-MB-Disassembly"
)
$ErrorActionPreference = "Stop"
if (-not $Dxc) {
 $cmd = Get-Command dxc.exe -ErrorAction SilentlyContinue
 if ($cmd) { $Dxc = $cmd.Source }
 else {
  $root = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) "Windows Kits\10\bin"
  $Dxc = Get-ChildItem $root -Filter dxc.exe -Recurse -ErrorAction SilentlyContinue |
   Where-Object { $_.Directory.Name -eq 'x64' } |
   Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
 }
}
if (-not $Dxc -or -not (Test-Path $Dxc)) { throw "DXC not found. Supply -Dxc with the path to Microsoft's dxc.exe." }
$targets = @(
 'e60aef3ca52bef61','b93bd84c1d322569','cb91b47c928b2113',
 'cbff463571d9a97a','f99ac6ef7c7b8980','04780942179e5c07',
 '4fc01e63ccb6af1a','764433b9fd3fb161','729704b01104a696',
 '0fb42390d3d14167','801bc1458756ac41'
)
New-Item -ItemType Directory -Force -Path $Output | Out-Null
$temp = $null
try {
 if (Test-Path $Capture -PathType Leaf) {
  $temp = Join-Path ([IO.Path]::GetTempPath()) ("f125-" + [guid]::NewGuid())
  Expand-Archive -LiteralPath $Capture -DestinationPath $temp
  $Capture = $temp
 }
 $files = Get-ChildItem -LiteralPath $Capture -Recurse -File -Filter '*.bin'
 $failed = 0
 foreach ($h in $targets) {
  $f = $files | Where-Object { $_.BaseName -match ("_"+$h+"$") } | Select-Object -First 1
  if (-not $f) { Write-Warning "Missing $h"; $failed++; continue }
  $dest = Join-Path $Output ($f.BaseName + ".asm.txt")
  & $Dxc -dumpbin $f.FullName 2>&1 | Out-File -LiteralPath $dest -Encoding utf8
  if ($LASTEXITCODE -ne 0) { Write-Warning "DXC failed for $h"; $failed++ }
  else { Write-Host "Disassembled $h" }
 }
 if ($failed) { throw "$failed target(s) missing or failed; inspect output." }
} finally { if ($temp) { Remove-Item -LiteralPath $temp -Recurse -Force } }
Write-Host "Done. Keep disassembly local; do not commit game shader binaries."

param([Parameter(Mandatory=$true)][string]$GameRoot)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $GameRoot).Path
$out = Join-Path $PWD ('GRIDCareerProbe_' + (Get-Date -Format yyyyMMdd_HHmmss))
New-Item -ItemType Directory -Path $out | Out-Null
$files = Get-ChildItem -LiteralPath $root -File -Recurse -ErrorAction SilentlyContinue
$names = '(?i)career|driver|entrant|roster|team|teammate|camera|cockpit|chase|bonnet|bumper|replay|vehicle|database|gamedb|locali[sz]|mckane|manzi'
$files | Where-Object {$_.FullName.Substring($root.Length) -match $names} | ForEach-Object {
 [pscustomobject]@{Path=$_.FullName.Substring($root.Length).TrimStart('\');Bytes=$_.Length;Extension=$_.Extension}
} | Export-Csv -LiteralPath (Join-Path $out 'candidate_assets.csv') -NoTypeInformation -Encoding UTF8
# Scan small likely data files for plain-text strings only. Do not parse or
# modify unknown binary packages, saves or executables.
$ext = @('.xml','.json','.csv','.txt','.ini','.cfg','.lua','.yaml','.yml','.db','.bin','.dat','.erp','.bxml','.lng')
$terms = '(?i)nathan.{0,12}mckane|mckane|valentin.{0,12}manzi|manzi|teammate|team_mate|field.?of.?view|camera.?fov|\bfov\b'
$rows = New-Object System.Collections.Generic.List[object]
$scanned=0; $bytes=0
foreach($file in $files){
 if($file.Length -gt 16MB -or $file.Length -eq 0 -or $ext -notcontains $file.Extension.ToLowerInvariant()){continue}
 if($file.FullName.Substring($root.Length) -notmatch $names -and $file.Extension -notin @('.xml','.json','.csv','.ini','.cfg')){continue}
 if($bytes+$file.Length -gt 512MB){break}
 try{
  $raw=[System.IO.File]::ReadAllBytes($file.FullName);$bytes+=$raw.Length;$scanned++
  foreach($enc in @([Text.Encoding]::ASCII,[Text.Encoding]::Unicode)){
   $str=$enc.GetString($raw)
   $ms=[regex]::Matches($str,$terms)
   foreach($m in ($ms | Select-Object -First 32)){
    $start=[Math]::Max(0,$m.Index-64);$len=[Math]::Min(160,$str.Length-$start)
    $context=$str.Substring($start,$len) -replace '[^\x20-\x7e]','.'
    $rows.Add([pscustomobject]@{Path=$file.FullName.Substring($root.Length).TrimStart('\');Encoding=$enc.WebName;CharacterOffset=$m.Index;Match=$m.Value;Context=$context})
   }
  }
 }catch{Write-Warning ('Skipped '+$file.Name)}
 if($rows.Count -ge 5000){break}
}
$rows | Export-Csv -LiteralPath (Join-Path $out 'string_candidates.csv') -NoTypeInformation -Encoding UTF8
"Files indexed: $($files.Count); inspected: $scanned; bytes: $bytes; string candidates: $($rows.Count). These are leads, not verified IDs. Compressed/packed data will require a format-specific parser." | Set-Content -LiteralPath (Join-Path $out 'summary.txt')
Write-Host "Done. Send the contents of $out"

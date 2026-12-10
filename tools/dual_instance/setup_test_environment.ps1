param([string]$Source='D:\HM2-Coop-Diagnostics\coop-stage-20261210T113032Z-16631aba\game', [string]$ModDll, [string]$ModSha256)
. "$PSScriptRoot\common.ps1"
$base=Existing $Root; $s=Existing $Source; ChildOf $s $base
if((Split-Path -Leaf $s) -ne 'game' -or (Split-Path -Leaf (Split-Path -Parent $s)) -notmatch '^coop-stage-'){throw 'Use a verified coop-stage copy with a receipt, not a Steam installation'}
$m=Get-Content -LiteralPath (Existing (Join-Path (Split-Path -Parent $s) 'receipt.json')) -Raw | ConvertFrom-Json
if($m.game -ne $s -or @($m.files).Count -ne $Assets.Count){throw 'Invalid staging receipt'}
$hashes=[ordered]@{}
foreach($n in $Assets){
 $entry=@($m.files | Where-Object {$_.name -eq $n})
 $h=Hash (Join-Path $s $n)
 if($entry.Count -ne 1 -or $entry[0].sha256 -ne $h){throw "Staging hash mismatch: $n"}
 $hashes[$n]=$h
}
$h=Hash (Join-Path $s 'winmm.dll')
if($m.mod_sha256 -ne $h){throw 'Staging DLL hash mismatch'}
$dllSource=Existing (Join-Path $s 'winmm.dll')
if([bool]$ModDll -ne [bool]$ModSha256){throw 'Use -ModDll and -ModSha256 together'}
if($ModDll){
 if($ModSha256 -notmatch '^[0-9a-f]{64}$'){throw 'Expected DLL SHA-256 must be 64 hex digits'}
 $dllSource=Existing $ModDll
 if((Split-Path -Leaf $dllSource) -ne 'winmm.dll'){throw 'Selected DLL must be named winmm.dll'}
 $h=Hash $dllSource
 if($h -ne $ModSha256){throw 'Selected DLL hash mismatch'}
}
$hashes['winmm.dll']=$h
$r=Join-Path $base ('dual-'+[datetime]::UtcNow.ToString('yyyyMMddTHHmmssZ')+'-'+[guid]::NewGuid().ToString('N').Substring(0,12))
NewDir $r
foreach($role in @('Host','Client')){
 $p=Join-Path $r $role; NewDir $p
 foreach($dir in @('Game','Logs','Config','Diagnostics')){NewDir (Join-Path $p $dir)}
 NewDir (Join-Path $p 'Game\Config')
 foreach($n in $hashes.Keys){
  $q=Join-Path $p ('Game\'+$n)
  $assetSource=if($n -eq 'winmm.dll'){$dllSource}else{Existing (Join-Path $s $n)}
  Copy-Item -LiteralPath $assetSource -Destination $q
  if((Hash $q) -ne $hashes[$n]){throw "Failed copy verification: $role/$n"}
 }
}
@{schema=1;source=$s;mod_source=$dllSource;expected=$hashes;status='FILES_STAGED_ONLY'} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $r 'receipt.json') -Encoding UTF8
$r

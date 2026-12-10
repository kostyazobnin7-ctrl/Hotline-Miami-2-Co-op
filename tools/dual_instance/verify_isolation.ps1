param([Parameter(Mandatory=$true)][string]$Run)
. "$PSScriptRoot\common.ps1"
$r=CheckRun $Run
$m=Get-Content -LiteralPath (Existing (Join-Path $r 'receipt.json')) -Raw | ConvertFrom-Json
if($m.schema -ne 1 -or $m.status -ne 'FILES_STAGED_ONLY'){throw 'Unknown receipt'}
foreach($role in @('Host','Client')){
 $p=Join-Path $r $role
 foreach($n in @('Game','Game\Config','Logs','Config','Diagnostics')){[void](Existing (Join-Path $p $n))}
 $game=Existing (Join-Path $p 'Game')
 foreach($n in @('coop.log','coop_crash_log.txt')){
  $path=Join-Path $game $n
  $present=Test-Path -LiteralPath $path
  if($present){
   $item=Get-Item -LiteralPath (Existing $path) -Force
   if($item.PSIsContainer -or $item.LinkType){throw "Unexpected log path type: $role/$n"}
  }
  "LOG PATH (static, not runtime-verified): $role $path; exists=$present"
 }
 foreach($n in ($Assets+@('winmm.dll'))){
  $v=$m.expected.PSObject.Properties[$n]
  if($null -eq $v -or (Hash (Join-Path $p ('Game\'+$n))) -ne $v.Value){throw "File integrity failure: $role/$n"}
 }
}
'FILES: both copies match receipt; expected paths contain no reparse points.'
try {
 $ports=@(Get-NetUDPEndpoint -ErrorAction Stop | Where-Object {$_.LocalPort -in @(47800..47808)} | Select-Object -ExpandProperty LocalPort -Unique)
 if($ports.Count){'UDP: local endpoint(s) in use: '+($ports -join ', ')}else{'UDP: no local endpoint observed on 47800..47808; not a reservation or connectivity test.'}
} catch {'UDP: availability unknown (endpoint enumeration failed).'}
$documents=[Environment]::GetFolderPath([Environment+SpecialFolder]::Personal)
if($documents){
 $relative='My Games\HotlineMiami2'
 $shared=Join-Path $documents $relative
 foreach($role in @('Host','Client')){
  "$role profile (legacy/no-opt-in candidate): "+(Join-Path $shared 'coop_profile\coop_progress.dat')
  "$role backups (legacy/no-opt-in candidate): "+(Join-Path $shared 'coop_backups')
 }
 "Vanilla candidate (not observed at runtime): "+(Join-Path $shared 'savedata.vfs')
 'LEGACY (no opt-in): Host and Client in the same Windows identity resolve coop_profile\coop_progress.dat and coop_backups under the same Documents save root regardless of their Game folders.'
}else{
 'BLOCKED: verifier Documents root unavailable; mod coop_profile\coop_progress.dat and coop_backups routing cannot be established.'
}
foreach($role in @('Host','Client')){
 $mod=Join-Path $r "$role\ModSaves"
 "$role mod-only opt-in candidate (requires supporting DLL and -coop_instance_saves; runtime unverified): $mod"
}
'Both real process identities and their final Documents targets, including folder redirections: UNPROVEN.'
'Vanilla savedata.vfs and Steam userdata write targets: UNPROVEN. Steam Cloud configuration, account isolation and synchronization behavior: UNPROVEN.'
'Steam entitlement, registered launch and concurrent instances: UNPROVEN. Launch blocked.'
throw 'Isolation launch blocked: real save routing, Steam Cloud and legitimate concurrent launch remain unproven.'

param([Parameter(Mandatory=$true)][string]$Run)
. "$PSScriptRoot\common.ps1"
$r=CheckRun $Run
$m=Get-Content -LiteralPath (Existing (Join-Path $r 'receipt.json')) -Raw | ConvertFrom-Json
if($m.schema -ne 1 -or $m.status -ne 'FILES_STAGED_ONLY'){throw 'Unknown receipt'}
foreach($role in @('Host','Client')){
 $p=Join-Path $r $role
 foreach($n in @('Game','Game\Config','Logs','Config','Diagnostics')){[void](Existing (Join-Path $p $n))}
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
'UNPROVEN: ordinary Steam entitlement, registered launch context, concurrent instances, actual Documents/AppData/Steam userdata save paths and Cloud isolation. Launch blocked.'

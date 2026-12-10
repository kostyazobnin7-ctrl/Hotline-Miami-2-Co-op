param([Parameter(Mandatory=$true)][string]$Run)
. "$PSScriptRoot\common.ps1"
$r=CheckRun $Run
$out=Join-Path $r ('collected-'+[guid]::NewGuid().ToString('N'))
$count=0
foreach($role in @('Host','Client')){
 $logs=Existing (Join-Path $r "$role\Game")
 foreach($n in @('coop.log','coop_crash_log.txt')){
  $p=Join-Path $logs $n
  if(Test-Path -LiteralPath $p -PathType Leaf){
   $p=Existing $p
   if($count -eq 0){NewDir $out}
   Copy-Item -LiteralPath $p -Destination (Join-Path $out "$role-$n")
   $count++
  }
 }
}
if($count){$out}else{'No whitelisted logs found.'}

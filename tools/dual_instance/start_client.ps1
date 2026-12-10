param([Parameter(Mandatory=$true)][string]$Run)
& "$PSScriptRoot\verify_isolation.ps1" -Run $Run
throw 'Client launch blocked: Steam registered context, entitlement, concurrent instance handling, save paths and Cloud isolation are not proven. Nothing launched.'

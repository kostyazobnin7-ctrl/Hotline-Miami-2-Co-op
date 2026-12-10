$ErrorActionPreference='Stop'
$Root='D:\HM2-Coop-Diagnostics'
$Assets=@('HotlineMiami2.exe','hlm2_data_desktop.wad','hlm2_music_desktop.wad','hlm2_patch_desktop.wad','SDL2.dll','fmod.dll','FreeImage.dll','glew32.dll','steam_api.dll','d3dx9_43.dll','gamecontrollerdb.txt','Config\System.json')
function Existing($p) {
 $p=[IO.Path]::GetFullPath($p)
 for($x=$p;$x;$x=Split-Path -Parent $x) {
  if((Get-Item -LiteralPath $x -Force).Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Reparse point prohibited'}
 }
 $p
}
function ChildOf($p,$base) {
 if(-not $p.StartsWith($base.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)){throw 'Path outside authorized directory'}
}
function CheckRun($p) {
 $p=Existing $p; $base=Existing $Root
 if((Split-Path -Parent $p) -ne $base -or (Split-Path -Leaf $p) -notmatch '^dual-[0-9]{8}T[0-9]{6}Z-[0-9a-f]{12}$'){throw 'Not a launcher run'}
 $p
}
function Hash($p){(Get-FileHash -LiteralPath (Existing $p) -Algorithm SHA256).Hash}
function NewDir($p){if(Test-Path -LiteralPath $p){throw 'Destination exists'}; New-Item -ItemType Directory -Path $p | Out-Null}

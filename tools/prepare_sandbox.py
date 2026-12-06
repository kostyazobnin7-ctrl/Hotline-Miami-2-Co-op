"""Generate an isolated preparation plan. Never starts Sandbox or the game."""
import argparse
import hashlib
import json
from pathlib import Path
import uuid
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parent.parent
PREPARE = r'''$ErrorActionPreference = 'Stop'
if ($env:USERNAME -ne 'WDAGUtilityAccount') { throw 'Run only inside Windows Sandbox.' }
$profileRoot = [IO.Path]::GetFullPath($env:USERPROFILE).TrimEnd('\') + '\'
$paths = @([Environment]::GetFolderPath('MyDocuments'), $env:APPDATA, $env:LOCALAPPDATA)
foreach ($path in $paths) {
    $resolved = [IO.Path]::GetFullPath($path)
    if (-not $resolved.StartsWith($profileRoot, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Profile isolation check failed: $resolved"
    }
    $item = Get-Item -LiteralPath $resolved
    while ($item -and $item.FullName.StartsWith($profileRoot, [StringComparison]::OrdinalIgnoreCase)) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Redirected profile rejected.' }
        $item = $item.Parent
    }
}
$testRoot = 'C:\HM2CoopTest'
if (Test-Path -LiteralPath $testRoot) { throw 'Test directory already exists; refusing to overwrite.' }
New-Item -ItemType Directory -Path "$testRoot\game" | Out-Null
# Source game and DLL mappings are read-only; host profiles are not mapped.
$gameFiles = @('HotlineMiami2.exe', 'hlm2_data_desktop.wad', 'hlm2_music_desktop.wad',
 'hlm2_patch_desktop.wad', 'SDL2.dll', 'fmod.dll', 'FreeImage.dll', 'glew32.dll',
 'steam_api.dll', 'd3dx9_43.dll', 'gamecontrollerdb.txt')
foreach ($name in $gameFiles) {
    $source = Join-Path 'C:\CoopSource' $name
    if (Test-Path -LiteralPath $source) { Copy-Item -LiteralPath $source -Destination "$testRoot\game" }
}
if (Test-Path -LiteralPath 'C:\CoopSource\Config') {
    Copy-Item -LiteralPath 'C:\CoopSource\Config' -Destination "$testRoot\game\Config" -Recurse
}
Copy-Item -LiteralPath 'C:\CoopBuild\winmm.dll' -Destination "$testRoot\game\winmm.dll" -Force
$savePath = Join-Path $paths[0] 'My Games\HotlineMiami2'
if (Test-Path -LiteralPath $savePath) {
    Copy-Item -LiteralPath $savePath -Destination "$testRoot\saves-before" -Recurse
}
@{profile=$profileRoot; documents=$paths[0]; appdata=$paths[1]; localappdata=$paths[2]; game="$testRoot\game"; game_launched=$false} |
    ConvertTo-Json | Set-Content -LiteralPath 'C:\CoopEvidence\isolation.json' -Encoding UTF8
Write-Host 'Preparation complete. Game NOT launched. A legitimate Steam session may still be required.'
'''


def prepare(game: Path, dll: Path, output: Path) -> Path:
    game, dll, output = game.resolve(), dll.resolve(), output.resolve()
    if not (game / 'HotlineMiami2.exe').is_file() or not (game / 'hlm2_data_desktop.wad').is_file():
        raise ValueError('Expected an existing game installation')
    if not dll.is_file() or dll.name.lower() != 'winmm.dll':
        raise ValueError('Expected a built winmm.dll')
    run = output / ('sandbox-' + uuid.uuid4().hex[:12])
    run.mkdir(parents=True, exist_ok=False)
    scripts, evidence = run / 'scripts', run / 'evidence'
    scripts.mkdir(); evidence.mkdir()
    (scripts / 'prepare.ps1').write_text(PREPARE, encoding='utf-8-sig')
    cfg = ET.Element('Configuration')
    ET.SubElement(cfg, 'Networking').text = 'Disable'
    ET.SubElement(cfg, 'ClipboardRedirection').text = 'Disable'
    folders = ET.SubElement(cfg, 'MappedFolders')
    for host, guest, readonly in [(game, r'C:\CoopSource', True), (dll.parent, r'C:\CoopBuild', True),
                                   (scripts, r'C:\CoopScripts', True), (evidence, r'C:\CoopEvidence', False)]:
        entry = ET.SubElement(folders, 'MappedFolder')
        ET.SubElement(entry, 'HostFolder').text = str(host)
        ET.SubElement(entry, 'SandboxFolder').text = guest
        ET.SubElement(entry, 'ReadOnly').text = str(readonly).lower()
    logon = ET.SubElement(cfg, 'LogonCommand')
    ET.SubElement(logon, 'Command').text = r'powershell.exe -NoProfile -ExecutionPolicy Bypass -File C:\CoopScripts\prepare.ps1'
    ET.indent(cfg)
    ET.ElementTree(cfg).write(run / 'prepare-only.wsb', encoding='utf-8', xml_declaration=True)
    manifest = {'game': str(game), 'dll': str(dll), 'dll_sha256': hashlib.sha256(dll.read_bytes()).hexdigest(),
                'game_launched': False, 'sandbox_launched': False,
                'networking': 'disabled; legitimate Steam/session prerequisites remain unresolved',
                'documentation': 'https://learn.microsoft.com/en-us/windows/security/application-security/application-isolation/windows-sandbox/windows-sandbox-configure-using-wsb-file'}
    (run / 'manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    return run


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', type=Path, required=True)
    parser.add_argument('--dll', type=Path, default=ROOT / 'build_v11/Release/winmm.dll')
    parser.add_argument('--output', type=Path, default=ROOT / 'work/isolated-runs')
    args = parser.parse_args()
    print(prepare(args.game, args.dll, args.output))

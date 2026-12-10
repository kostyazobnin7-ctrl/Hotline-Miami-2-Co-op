# Dual-instance launcher: phase one
PowerShell 5.1. Run setup_test_environment.ps1; pass its resulting directory as -Run to verify_isolation.ps1 or collect_logs.ps1. Setup accepts -Source only for a matching verified coop-stage-*\game with sibling receipt.json under D:\HM2-Coop-Diagnostics. It uses a strict asset allowlist and creates fresh independent copies; it does not clone saves, dumps, Steam identity, or credentials.

File isolation is not save isolation. Host/Client Logs, Config and Diagnostics are reserved test directories, not active game redirects. Both start scripts intentionally refuse launch; stop never touches other processes. UDP checks are observations only. Logs are collected only from the fixed filenames in the role’s Game folder (`coop.log` and `coop_crash_log.txt`). Do not copy raw memory dumps here.

For actual tests use two legitimately authorized Steam environments (separate Windows test profiles on two PCs, or an already approved isolated guest). First prove vanilla launch, campaign loading and all real save paths (Documents, AppData and Steam userdata), and ensure Cloud will not write to the original. Back up saves separately. Deploy only the verified build to the permitted test installation. On private LAN use CO-OP > HOST GAME, then CO-OP > JOIN GAME with the private host IP and UDP 47800; do not forward public ports. Record host/client values before room entry and compare. A prepared copy is not a successful co-op test.

The audited CLI forms are host `-coop_host -coop_port P -coop_nick Host` and client `-coop_join 127.0.0.1 -coop_port P -coop_nick Client` (same P; default 47800). Client tries P+1 through P+8 (use P <= 65527 for all fallback ports). These are reference only, not a bypass for the launch gates. The socket binds to all interfaces. The mod uses shared Documents coop_profile and backups; legitimate Steam authorization and distinct Windows save roots must be proven independently.

## Phase two: path evidence
The verifier reports each EXE-relative log path and checks any existing log is a regular non-link file. The EXE-relative routing comes from source, not a game run. Reserved role directories do not redirect writes. The mod uses Windows Personal Documents / My Games / HotlineMiami2 for both coop_profile/coop_progress.dat and coop_backups. A same-identity launch shares that root even with different executables. The verifier's own Documents path is not a measurement of either future game process. Prove real runtime identities and final redirected targets, vanilla savedata.vfs, Steam userdata and Cloud isolation independently; the launcher remains closed.

To stage a newer trusted build without changing the source stage, pass -ModDll
(pointing to winmm.dll) and -ModSha256 (a pinned expected hash from the trusted
build record). Setup still verifies the original staging receipt, then copies
the selected DLL into each fresh role and records its source and verified hash.
This only prepares files: the start scripts remain blocked. No Steam metadata,
vanilla saves or prior stage are copied or modified.

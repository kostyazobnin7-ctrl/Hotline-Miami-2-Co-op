# HM2 Co-op 1.1 roadmap

Status at `29f23f2`: development, not release-ready. The order below is a release gate, not a claim that the stages passed. Historical milestones remain in [docs/ROADMAP.md](docs/ROADMAP.md).

| Stage | Implemented or documented | Remaining evidence |
| --- | --- | --- |
| A. Campaign startup and room transitions | Client RoomFlow path and guarded paired room-state writes; mocked checks for accepted/skipped override; diagnostic stage logging. | No fresh paired native/Co-op traces establish campaign readiness or the cause of the historical startup crash. Transition through supported native flow only; no guessed engine calls or fabricated global state. |
| B. Input | Client capture gate, tracked key/button release and focus-loss handling. Standalone input-gate checks exist. | Verify keyboard/controller, menu capture, Alt+Tab, disconnect, and regain focus in both real clients. |
| C. Synchronization | Standalone loopback covers position and normal lobby/room/door/story messages; earlier project notes record additional in-game milestones. | Prove two real game processes enter and complete the same ordinary campaign level; check doors, combat, pause/restart and sequencing. |
| D. Characters and presentation | Existing overlay, character picker and sprite rendering. | Validate Jacket and Martin as distinct selectable/rendered characters before marking complete; verify all peers see the same choice. |
| E. Persistence and isolated deployment | Separate mod progress filename; staging tools report save-routing and Steam/launch blockers. | Verify distinct actual Windows Documents/AppData/Steam userdata and independently entitled Steam copies. Protect originals and test a save round-trip and resume from disposable slots only. A separate EXE directory does not isolate saves or Steam Cloud. |
| F. Regression and release | Win32 builds, standalone CTest targets (`room_step_contract`, `input_gate`, `network`), and historical diagnostics/reports. | Complete the live matrix below, record evidence, then build and hash release artifacts. Workshop and custom maps are outside this release gate. |

## Live campaign acceptance

Use the same build and game version on all peers. Before any run, verify legitimate Steam access and distinct test save/Cloud scopes on each machine; inventory and hash protected saves before and after without overwriting them. Record the timestamp, build, number of players, observed results and sanitized log references. Stop on launch conflicts, unverified save scope, or unexpected protected-save change. No DRM workarounds.

| Players | Required real-game checks | Status |
| --- | --- | --- |
| 2 | Native startup from menu, both peers enter, play and finish one unmodified campaign level; verify doors/combat, focus changes, pause/restart, and test-slot resume. | Not verified |
| 3 | Repeat the 2-player gate with an additional peer; verify each peer's input, character and room progression; check ordinary disconnect/rejoin. | Not verified |
| 4 | Repeat with all four slots; verify start/ready, character and progression on all four, and finish the same level. | Not verified |

A responsive Steam game window is only a launch smoke check. Passing standalone tests does not establish that in-game lobby UI, native campaign initialization, combat, or a full level work. A second isolated, legitimately entitled Windows test environment is not yet verified.

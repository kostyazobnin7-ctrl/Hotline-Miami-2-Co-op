#pragma once
#include <cstdint>

namespace hm2coop::core {

// Client kill-report policy (mod_main.cpp, EnemySync client block).
//
// The host is authoritative: it owns the enemy snapshot and deactivates a
// reported enemy by instance_id (deactivate_world_enemy). A client reports an
// enemy that vanished locally only when the fresh host snapshot still lists
// that instance and no report for it is already pending.
//
// Distance must NOT gate the report: long-range kills (rifle across the room,
// >110 px) otherwise never reach the host, the enemy stays alive in host
// snapshots and the room-clear chain never completes (fixed in 84547d5).
inline constexpr bool should_report_client_kill(bool fresh_host_snapshot,
                                                bool host_has_enemy,
                                                bool pending_already) noexcept {
    return fresh_host_snapshot && host_has_enemy && !pending_already;
}

// An enemy absent from a fresh, non-truncated host snapshot was removed by the
// host and can be suppressed locally, unless a local kill report for it is
// still pending (the host may not have processed it yet).
inline constexpr bool should_suppress_client_enemy(bool fresh_host_snapshot,
                                                   bool snapshot_truncated,
                                                   bool pending_local) noexcept {
    return fresh_host_snapshot && !snapshot_truncated && !pending_local;
}

} // namespace hm2coop::core

#pragma once
#include "core/version.hpp"
#include "game/hm2_state.hpp"
#include "net/protocol.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace hm2coop::game {

// Offline evidence contract, not a game adapter or a network payload.
// An attempt freezes the current roster. Zero denotes an unoccupied slot.
struct ChapterAttempt {
    net::LevelPlan plan = net::LevelPlan::Continue;
    bool session_started = false;
    uint64_t session = 0;
    uint64_t attempt = 0;
    std::array<uint64_t, MAX_PLAYERS> occupants{};
    std::string host_chapter_key;
};

enum class ChapterScene { Unknown, Menu, Transition, SettledOutsideMenu };

// No current production signal supplies either field. A room is not a chapter.
struct NativeChapterEntry {
    std::string chapter_key;
    bool initialized = false;
};

struct ChapterObservation {
    uint64_t session = 0;
    uint64_t attempt = 0;
    uint64_t occupant = 0;
    ChapterScene scene = ChapterScene::Unknown;
    GameSnapshot snapshot{};
    std::optional<NativeChapterEntry> native;
};

using ChapterObservations = std::array<std::optional<ChapterObservation>, MAX_PLAYERS>;

enum class ChapterVerdict {
    NoAttempt, InvalidRoster, MissingPeer, StaleEvidence, NotPlayable,
    NativeEvidenceMissing, ChapterMismatch, Corroborated
};

inline bool local_chapter_candidate(const GameSnapshot& snapshot, ChapterScene scene) {
    // Default pending_room_id = -1 alone cannot establish that a transition settled.
    return scene == ChapterScene::SettledOutsideMenu && snapshot.valid &&
        snapshot.room_id >= 0 && snapshot.pending_room_id == -1 && snapshot.local_player.found;
}

// Compare one fresh set only. No cached successes survive a retry or a rejoin.
inline ChapterVerdict assess_chapter_entry(const ChapterAttempt& target,
                                           const ChapterObservations& current) {
    if (!target.session_started || target.plan != net::LevelPlan::NativeMenu ||
        !target.session || !target.attempt) return ChapterVerdict::NoAttempt;

    std::size_t count = 0;
    for (std::size_t i = 0; i < target.occupants.size(); ++i) {
        const auto token = target.occupants[i];
        if (!token) continue;
        for (std::size_t j = 0; j < i; ++j)
            if (target.occupants[j] == token) return ChapterVerdict::InvalidRoster;
        ++count;
    }
    if (!target.occupants[0] || count < 2) return ChapterVerdict::InvalidRoster;
    if (target.host_chapter_key.empty()) return ChapterVerdict::NativeEvidenceMissing;

    for (std::size_t i = 0; i < current.size(); ++i) {
        if (!target.occupants[i]) {
            if (current[i]) return ChapterVerdict::StaleEvidence;
            continue;
        }
        if (!current[i]) return ChapterVerdict::MissingPeer;
        const auto& obs = *current[i];
        if (obs.session != target.session || obs.attempt != target.attempt ||
            obs.occupant != target.occupants[i]) return ChapterVerdict::StaleEvidence;
        if (!local_chapter_candidate(obs.snapshot, obs.scene)) return ChapterVerdict::NotPlayable;
        if (!obs.native || !obs.native->initialized || obs.native->chapter_key.empty())
            return ChapterVerdict::NativeEvidenceMissing;
        if (obs.native->chapter_key != target.host_chapter_key) return ChapterVerdict::ChapterMismatch;
    }
    return ChapterVerdict::Corroborated;
}

} // namespace hm2coop::game

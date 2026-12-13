#include "game/chapter_evidence.hpp"
#include "ui/level_select.hpp"
#include <cstdio>

using namespace hm2coop;
using namespace hm2coop::game;
using Verdict = ChapterVerdict;

#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

int main() {
    // All values below are synthetic correlation tokens, not HM2 chapter/room mappings.
    ChapterAttempt target{};
    ChapterObservations current{};
    const auto assess = [&] { return assess_chapter_entry(target, current); };
    CHECK(assess() == Verdict::NoAttempt);
    net::StartPayload start{};
    start.started = 1;
    start.room_id = 0x7fffffff;
    target.session_started = start.started != 0;
    target.session = 11;
    target.occupants = {101, 102, 103, 104};
    CHECK(ui::level_action(target.plan, true) == ui::LevelAction::ContinueCampaign);
    CHECK(assess() == Verdict::NoAttempt); // Continue / Enter is not a new native attempt.
    target.plan = net::LevelPlan::NativeMenu;
    CHECK(ui::level_action(target.plan, true) == ui::LevelAction::ManualMenu);
    CHECK(assess() == Verdict::NoAttempt); // Network Start or handing off the menu is insufficient.

    target.attempt = 22;
    for (std::size_t i = 0; i < current.size(); ++i) {
        auto& obs = current[i].emplace();
        obs.session = target.session;
        obs.attempt = target.attempt;
        obs.occupant = target.occupants[i];
        obs.scene = ChapterScene::SettledOutsideMenu;
        obs.snapshot.valid = true;
        obs.snapshot.room_id = static_cast<int32_t>(start.room_id);
        obs.snapshot.local_player.found = true;
        CHECK(local_chapter_candidate(obs.snapshot, obs.scene));
    }
    CHECK(assess() == Verdict::NativeEvidenceMissing); // Even identical rooms on four peers.
    target.host_chapter_key = "synthetic:A";
    CHECK(assess() == Verdict::NativeEvidenceMissing);
    for (auto& sample : current) sample->native = NativeChapterEntry{target.host_chapter_key, true};
    CHECK(assess() == Verdict::Corroborated);

    const auto complete = current;
    const auto expected = target;
    for (std::size_t i = 0; i < current.size(); ++i) {
        auto& obs = *current[i];
        const auto saved = obs;
        ++obs.session;
        CHECK(assess() == Verdict::StaleEvidence);
        obs = saved; ++obs.attempt;
        CHECK(assess() == Verdict::StaleEvidence);
        obs = saved; ++obs.occupant;
        CHECK(assess() == Verdict::StaleEvidence);
        obs = saved;
        for (auto scene : {ChapterScene::Unknown, ChapterScene::Menu, ChapterScene::Transition}) {
            obs.scene = scene;
            CHECK(assess() == Verdict::NotPlayable);
        }
        obs = saved; obs.snapshot.valid = false;
        CHECK(assess() == Verdict::NotPlayable);
        obs = saved; obs.snapshot.room_id = -1;
        CHECK(assess() == Verdict::NotPlayable);
        obs = saved; obs.snapshot.pending_room_id = obs.snapshot.room_id;
        CHECK(assess() == Verdict::NotPlayable);
        obs = saved; obs.snapshot.local_player.found = false;
        CHECK(assess() == Verdict::NotPlayable);
        obs = saved; obs.native->chapter_key = "synthetic:a";
        CHECK(assess() == Verdict::ChapterMismatch);
        obs = saved; obs.native->chapter_key.clear();
        CHECK(assess() == Verdict::NativeEvidenceMissing);
        obs = saved; obs.native->initialized = false;
        CHECK(assess() == Verdict::NativeEvidenceMissing);
        obs = saved; obs.native.reset();
        CHECK(assess() == Verdict::NativeEvidenceMissing);
        current[i].reset();
        CHECK(assess() == Verdict::MissingPeer);
        current[i] = saved;
    }

    target.session_started = false;
    CHECK(assess() == Verdict::NoAttempt);
    target = expected; target.session = 0;
    CHECK(assess() == Verdict::NoAttempt);
    target = expected; target.attempt = 0;
    CHECK(assess() == Verdict::NoAttempt);
    target = expected; target.plan = net::LevelPlan::Continue;
    CHECK(assess() == Verdict::NoAttempt);
    target = expected; target.occupants[0] = 0;
    CHECK(assess() == Verdict::InvalidRoster);
    target = expected; target.occupants[2] = target.occupants[1];
    CHECK(assess() == Verdict::InvalidRoster);
    target = expected; target.occupants[1] = 0;
    CHECK(assess() == Verdict::StaleEvidence); // Unexpected sample in an empty slot.
    current[1].reset();
    ++target.attempt;
    CHECK(assess() == Verdict::StaleEvidence);
    for (auto& sample : current) if (sample) sample->attempt = target.attempt;
    CHECK(assess() == Verdict::Corroborated); // Three players, including a slot gap.
    target.occupants[2] = 0;
    current[2].reset();
    ++target.attempt;
    for (auto& sample : current) if (sample) sample->attempt = target.attempt;
    CHECK(assess() == Verdict::Corroborated); // P1 and P4.
    target.occupants[3] = 0;
    current[3].reset();
    CHECK(assess() == Verdict::InvalidRoster);
    target = expected; current = complete;
    ++target.attempt;
    CHECK(assess() == Verdict::StaleEvidence); // No reuse after retry.
    std::puts("Chapter evidence contract: synthetic cases passed; no native game adapter");
    return 0;
}

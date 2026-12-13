#include "game/chapter_evidence.hpp"

#include <array>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace hm2coop;
using namespace hm2coop::game;

namespace {
// Offline fixture only. No parser, native adapter, clock comparison or proof of authenticity.
// A fresh context binds a frozen roster to independent synthetic execution streams.
struct Context {
    ChapterAttempt attempt;
    uint64_t build;
    std::array<uint64_t, MAX_PLAYERS> execution;
};

enum class Source { Unknown, SyntheticVerified, Observer, Heuristic };
enum class Kind { Selected, TransitionSettled, ActiveConfirmed };
enum class Result { Unknown, Mismatch, Corroborated };

struct Event {
    Kind kind;
    uint64_t build, session, attempt;
    std::size_t slot;
    uint64_t occupant, sequence;
    std::string chapter_key{};
    bool initialized = false;
    std::optional<GameSnapshot> snapshot;
    ChapterScene scene = ChapterScene::Unknown;
};

// Provenance is supplied by the fixture separately, not asserted by the payload.
struct Record { uint64_t execution; Source source; Event event; };
using Trace = std::vector<Record>;

Result replay(const Context& context, const Trace& records) {
    auto target = context.attempt;
    if (!context.build || !target.host_chapter_key.empty()) return Result::Unknown;
    for (std::size_t i = 0; i < MAX_PLAYERS; ++i) {
        const auto id = context.execution[i];
        if ((id == 0) != (target.occupants[i] == 0)) return Result::Unknown;
        for (std::size_t j = 0; j < i; ++j)
            if (id && id == context.execution[j]) return Result::Unknown;
    }

    std::array<uint64_t, MAX_PLAYERS> last{};
    std::array<bool, MAX_PLAYERS> settled{};
    ChapterObservations current{};
    for (const auto& record : records) {
        const auto& e = record.event;
        const auto i = e.slot;
        if (record.source != Source::SyntheticVerified || i >= MAX_PLAYERS ||
            !record.execution || record.execution != context.execution[i] ||
            e.build != context.build || e.session != target.session || e.attempt != target.attempt ||
            e.occupant != target.occupants[i] || e.sequence <= last[i]) return Result::Unknown;
        last[i] = e.sequence; // Strictly increasing per source only; gaps are allowed.

        // Host selection opens this trace. No cross-peer ordering thereafter.
        if (target.host_chapter_key.empty()) {
            if (i != 0 || e.kind != Kind::Selected || e.chapter_key.empty() || e.initialized ||
                e.snapshot || e.scene != ChapterScene::Unknown) return Result::Unknown;
            target.host_chapter_key = e.chapter_key;
        } else if (e.kind == Kind::TransitionSettled) {
            if (settled[i] || !e.chapter_key.empty() || e.initialized || e.snapshot ||
                e.scene != ChapterScene::SettledOutsideMenu) return Result::Unknown;
            settled[i] = true;
        } else {
            if (e.kind != Kind::ActiveConfirmed || !settled[i] || current[i] ||
                e.chapter_key.empty() || !e.initialized || !e.snapshot ||
                !local_chapter_candidate(*e.snapshot, e.scene)) return Result::Unknown;
            current[i] = ChapterObservation{e.session, e.attempt, e.occupant, e.scene,
                *e.snapshot, NativeChapterEntry{e.chapter_key, e.initialized}};
        }
    }

    // Do not surface an early mismatch while another participant is still missing.
    for (std::size_t i = 0; i < MAX_PLAYERS; ++i)
        if (target.occupants[i] && !current[i]) return Result::Unknown;
    switch (assess_chapter_entry(target, current)) {
    case ChapterVerdict::Corroborated: return Result::Corroborated;
    case ChapterVerdict::ChapterMismatch: return Result::Mismatch;
    default: return Result::Unknown;
    }
}
} // namespace

#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

int main() {
    // All tokens are synthetic. Use a sparse roster and overlapping source ordinals.
    const Context ctx{{net::LevelPlan::NativeMenu, true, 11, 22, {101, 0, 0, 104}, {}},
                      33, {401, 0, 0, 404}};
    const auto sample = [&](Kind kind, std::size_t slot, uint64_t seq) {
        Event e{kind, ctx.build, ctx.attempt.session, ctx.attempt.attempt, slot,
                ctx.attempt.occupants[slot], seq};
        if (kind != Kind::TransitionSettled) e.chapter_key = "synthetic:A";
        if (kind != Kind::Selected) e.scene = ChapterScene::SettledOutsideMenu;
        if (kind == Kind::ActiveConfirmed) {
            e.initialized = true;
            auto& snapshot = e.snapshot.emplace();
            snapshot.valid = true;
            snapshot.room_id = INT32_MAX; // Nonnegative sentinel only, never a chapter key.
            snapshot.local_player.found = true;
        }
        return Record{ctx.execution[slot], Source::SyntheticVerified, e};
    };
    const Trace good{sample(Kind::Selected, 0, 1), sample(Kind::TransitionSettled, 3, 1),
                     sample(Kind::TransitionSettled, 0, 4), sample(Kind::ActiveConfirmed, 0, 8),
                     sample(Kind::ActiveConfirmed, 3, 8)};
    const auto unknown = [&](const Trace& input) { return replay(ctx, input) == Result::Unknown; };
    CHECK(replay(ctx, good) == Result::Corroborated);
    auto t = good; std::swap(t[3], t[4]);
    CHECK(replay(ctx, t) == Result::Corroborated); // Either peer can finish first.
    CHECK(unknown({}));
    for (std::size_t i = 0; i < good.size(); ++i) {
        t = good; t.erase(t.begin() + i); CHECK(unknown(t));
        t = good; t.insert(t.begin() + i, good[i]); CHECK(unknown(t));
        t = good; ++t[i].event.build; CHECK(unknown(t));
        t = good; ++t[i].event.session; CHECK(unknown(t));
        t = good; ++t[i].event.attempt; CHECK(unknown(t));
        t = good; ++t[i].event.occupant; CHECK(unknown(t));
        t = good; t[i].event.slot = MAX_PLAYERS; CHECK(unknown(t));
        t = good; t[i].event.sequence = 0; CHECK(unknown(t));
        for (auto source : {Source::Observer, Source::Heuristic, Source::Unknown}) {
            t = good; t[i].source = source; CHECK(unknown(t));
        }
    }

    t = good; std::swap(t[0], t[1]); CHECK(unknown(t));
    t = good; t[0] = sample(Kind::Selected, 3, 1); t[1].event.sequence = 2; CHECK(unknown(t));
    t = good; t[0].event.chapter_key.clear(); CHECK(unknown(t));
    t = good; t.insert(t.begin() + 1, sample(Kind::Selected, 0, 2)); CHECK(unknown(t));
    t = good; t.insert(t.begin() + 2, sample(Kind::TransitionSettled, 3, 2)); CHECK(unknown(t));
    t = good; std::swap(t[1], t[4]); std::swap(t[1].event.sequence, t[4].event.sequence);
    CHECK(unknown(t)); // Active before settled even though source sequence increases.
    t = good; t[1].event.scene = ChapterScene::Transition; CHECK(unknown(t));
    t = good; t[1].event.chapter_key = "synthetic:A"; CHECK(unknown(t));
    t = good; t[3].event.sequence = 4; CHECK(unknown(t));
    t = good; t[3].event.sequence = 3; CHECK(unknown(t));
    t = good; t[3].event.initialized = false; CHECK(unknown(t));
    t = good; t[3].event.snapshot.reset(); CHECK(unknown(t));
    t = good; t[4].event.chapter_key.clear(); CHECK(unknown(t));
    t = good; t[4].event.slot = 1; t[4].event.occupant = t[4].execution = 0; CHECK(unknown(t));
    t = good; t[4].execution = ctx.execution[0]; CHECK(unknown(t)); // Relabelled host stream.
    t = good; t.push_back(sample(Kind::ActiveConfirmed, 3, 9)); CHECK(unknown(t));
    t.back().event.chapter_key = "synthetic:B"; CHECK(unknown(t)); // Conflicting duplicate.
    t = good; t[3].event.chapter_key = "synthetic:B";
    CHECK(replay(ctx, t) == Result::Mismatch);
    t[4].event.snapshot->local_player.found = false; CHECK(unknown(t));
    t.pop_back(); CHECK(unknown(t)); // No mismatch inference from partial evidence.

    auto c = ctx; ++c.attempt.attempt; CHECK(replay(c, good) == Result::Unknown);
    c = ctx; ++c.execution[3]; CHECK(replay(c, good) == Result::Unknown);
    c = ctx; c.build = 0; t = good;
    for (auto& r : t) r.event.build = 0;
    CHECK(replay(c, t) == Result::Unknown);
    c = ctx; c.attempt.session_started = false; CHECK(replay(c, good) == Result::Unknown);
    c = ctx; c.attempt.host_chapter_key = "synthetic:A"; CHECK(replay(c, good) == Result::Unknown);
    c = ctx; c.execution[3] = c.execution[0]; t = good;
    t[1].execution = t[4].execution = c.execution[0];
    CHECK(replay(c, t) == Result::Unknown); // Same stream cannot corroborate two peers.
    std::puts("Chapter telemetry: synthetic replay contract passed; no native adapter");
    return 0;
}

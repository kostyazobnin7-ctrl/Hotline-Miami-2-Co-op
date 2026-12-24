#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace hm2coop::net {

inline constexpr uint32_t PACKET_MAGIC = 0x43324D48; // "HM2C"
inline constexpr size_t MAX_PACKET_SIZE = 1200;
inline constexpr size_t MAX_NICK_LEN = 24;
inline constexpr uint32_t PING_INTERVAL_MS = 500;
inline constexpr uint32_t PEER_TIMEOUT_MS = 5000;
inline constexpr uint32_t HELLO_RESEND_MS = 500;
inline constexpr uint32_t CONNECT_TIMEOUT_MS = 10000;

enum class MsgType : uint8_t {
    Hello       = 1,
    Welcome     = 2,
    Reject      = 3,
    LobbyState  = 4,
    Ready       = 5,
    Start       = 6,
    Ping        = 7,
    Pong        = 8,
    Leave       = 9,
    PlayerState = 10,
    RoomFlow    = 11,
    Doors       = 12,
    StoryEvent  = 13,
    SaveSync    = 14,
    SaveAck     = 15,
    LobbyMask   = 16,
    ControlAck  = 17,
    EnemySync   = 18,
    CombatEvent = 19
};

enum class RejectReason : uint8_t {
    None            = 0,
    VersionMismatch = 1,
    ExeMismatch     = 2,
    LobbyFull       = 3,
    AlreadyStarted  = 4
};

// Lobby start mode, not a room or chapter ID. Zero is the original v2 behavior.
enum class LevelPlan : uint16_t { Continue = 0, NativeMenu = 1 };

constexpr bool valid_level_plan(LevelPlan plan) {
    return plan == LevelPlan::Continue || plan == LevelPlan::NativeMenu;
}

// Bit 0 retains legacy Ready. Bit 1 opts into the host's manual-selection plan.
constexpr uint8_t ready_code(LevelPlan plan) {
    return plan == LevelPlan::NativeMenu ? 3 : 1;
}

#pragma pack(push, 1)
struct PacketHeader {
    uint32_t magic;
    uint16_t proto_ver;
    uint8_t  type;
    uint8_t  flags;
    uint32_t seq;
    uint32_t ack;
};

struct HelloPayload {
    char     mod_version[16];
    char     nick[MAX_NICK_LEN];
    uint32_t exe_crc32;
    uint64_t lobby_request;
};

struct WelcomePayload {
    uint8_t  player_id;
    uint8_t  max_players;
    uint16_t reserved;
    char     host_nick[MAX_NICK_LEN];
    uint64_t lobby_generation;
    uint64_t lobby_request;
};

struct RejectPayload {
    uint8_t reason; // RejectReason
    char    host_mod_version[16];
};

struct PingPongPayload {
    uint32_t timestamp_ms;
};

inline constexpr uint8_t TUTORIAL_DOWN = 0x10;
inline constexpr uint8_t TUTORIAL_FINISHED = 0x20;

struct PlayerStatePayload {
    uint8_t  player_id;
    uint8_t  flags;      // bit0: alive, bit1: paused, bit2: in_dialog
    uint16_t sprite_id;
    uint32_t tick;
    uint32_t room_id;
    float    x;
    float    y;
    float    angle;
    float    frame;
};

struct LobbyPeerEntry {
    uint8_t  player_id;
    uint8_t  occupied;
    uint8_t  ready;
    uint8_t  mask_choice; // zero = Auto/unknown; 1..4 = explicit
    uint16_t rtt_ms;
    char     nick[MAX_NICK_LEN];
};

struct LobbyStatePayload {
    uint8_t        started;
    uint8_t        max_players;
    LevelPlan      level_plan; // formerly reserved, still 16 bits
    LobbyPeerEntry entries[4];
    uint64_t lobby_generation;
};

struct LobbyMaskPayload {
    uint64_t lobby_generation;
    uint8_t mask_choice;
};

struct ReadyPayload {
    uint8_t ready; // 0 = not ready, 1 = legacy, 3 = native menu
};

struct StartPayload {
    uint8_t  started;
    uint8_t  reserved[3];
    uint32_t room_id;
};

struct RoomFlowPayload {
    int32_t  room_id;
    uint32_t flow_seq;
    uint8_t  paused;
    uint8_t  flags; // bit0: restart
    uint16_t reserved;
};

inline constexpr size_t MAX_SYNC_DOORS = 32;
inline constexpr size_t MAX_SYNC_ENEMIES = 24;

// Host-authoritative snapshot of active combat enemies (enemy families:
// objEnemy 50, objVictim 1337, tutorial hostiles 2308/2309, other enemy roots).
struct EnemyNetEntry {
    int32_t instance_id;
    int32_t object_index;
    float   x;
    float   y;
    float   angle;
    uint8_t state;      // 0 = active
    uint8_t reserved[3];
};

struct EnemySyncPayload {
    int32_t        room_id;
    uint32_t       seq;
    uint32_t       host_tick;
    uint32_t       count;
    EnemyNetEntry  enemies[MAX_SYNC_ENEMIES];
};

// Client-reported engagement with a host-tracked enemy.
enum class CombatEventType : uint8_t {
    Hit      = 1,
    Knockout = 2,
    Kill     = 3
};

struct CombatEventPayload {
    int32_t  room_id;
    int32_t  instance_id;
    int32_t  object_index;
    float    x;
    float    y;
    uint8_t  kind;      // CombatEventType
    uint8_t  reserved[3];
};

struct DoorNetEntry {
    float   x;
    float   y;
    float   angle;
    int32_t object_index;
};

struct DoorsPayload {
    int32_t      room_id;
    uint32_t     count;
    DoorNetEntry doors[MAX_SYNC_DOORS];
};

enum class StoryEventType : uint8_t {
    PauseState    = 1,
    LevelRestart  = 2,
    DialogAdvance = 3,
    LevelComplete = 4
};

struct StoryEventPayload {
    uint8_t  event_type;
    uint8_t  reserved[3];
    uint32_t seq;
    int32_t  room_id;
    int32_t  arg0;
    int32_t  arg1;
};

// Scoped to a single connection, including when a player reuses a slot.
struct ControlAck {
    uint64_t generation;
    uint32_t serial;
};

struct ControlFrame {
    ControlAck id;
    MsgType kind;
    RoomFlowPayload room;
    StoryEventPayload story;
};

struct SaveSyncPayload {
    uint32_t total_size;
    uint32_t crc32;
    uint16_t chunk_idx;
    uint16_t total_chunks;
    uint16_t chunk_len;
    uint16_t reserved;
    uint8_t  data[512];
};

struct SaveAckPayload {
    uint32_t crc32;
    uint16_t chunk_idx;
    uint8_t  ok;
    uint8_t  reserved;
};
#pragma pack(pop)

inline std::vector<uint8_t> build_packet(MsgType type, uint16_t proto_ver, uint32_t seq, uint32_t ack,
                                         const void* payload = nullptr, size_t payload_size = 0) {
    std::vector<uint8_t> buf(sizeof(PacketHeader) + payload_size);
    PacketHeader hdr{};
    hdr.magic = PACKET_MAGIC;
    hdr.proto_ver = proto_ver;
    hdr.type = static_cast<uint8_t>(type);
    hdr.flags = 0;
    hdr.seq = seq;
    hdr.ack = ack;
    std::memcpy(buf.data(), &hdr, sizeof(PacketHeader));
    if (payload && payload_size > 0) {
        std::memcpy(buf.data() + sizeof(PacketHeader), payload, payload_size);
    }
    return buf;
}

} // namespace hm2coop::net

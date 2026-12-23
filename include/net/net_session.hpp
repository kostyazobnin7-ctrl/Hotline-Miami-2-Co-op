#pragma once
#include "core/version.hpp"
#include "net/protocol.hpp"
#include "net/udp_socket.hpp"

#include <array>
#include <deque>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace hm2coop::net {

enum class Role : uint8_t {
    None   = 0,
    Host   = 1,
    Client = 2
};

enum class ConnectionState : uint8_t {
    Disconnected = 0,
    Connecting   = 1,
    Connected    = 2,
    Rejected     = 3
};

// A lobby gate only: this does not assert local campaign initialization.
enum class LobbyStartStatus : uint8_t {
    HostUnavailable, AlreadyStarted, NoClients, WaitingForReady, CanStart
};

struct PeerSlot {
    bool        occupied = false;
    bool        ready = false;
    uint8_t     player_id = 0;
    std::string nick;
    Endpoint    ep;
    uint32_t    last_recv_ms = 0;
    uint32_t    last_ping_sent_ms = 0;
    uint32_t    rtt_ms = 0;
    uint8_t     mask_choice = 0;
    uint64_t    lobby_generation = 0;
    uint64_t    lobby_request = 0;
    uint32_t    last_mask_seq = 0;
    uint32_t    sample_ms = 0;
    bool        has_state = false;
    PlayerStatePayload last_state{};
};

class NetSession {
public:
    NetSession() = default;
    ~NetSession();

    bool start_host(uint16_t port, const std::string& nick, uint32_t exe_crc32, bool loopback_only = false);
    bool start_client(const std::string& host_ip, uint16_t port, const std::string& nick, uint32_t exe_crc32, bool loopback_only = false);
    void stop();

    void update(uint32_t now_ms);
    void send_local_player_state(const PlayerStatePayload& st);
    void set_local_ready(bool ready);
    void set_local_mask_choice(uint8_t choice);
    LevelPlan level_plan() const { return level_plan_; }
    bool has_level_plan() const {
        return state_ == ConnectionState::Connected &&
            (role_ == Role::Host || (role_ == Role::Client && last_lobby_seq_ != 0));
    }
    bool can_change_level_plan() const;
    bool set_level_plan(LevelPlan plan);
    LobbyStartStatus lobby_start_status() const;
    void start_session(uint32_t room_id = 0);
    void send_room_flow(const RoomFlowPayload& rf);
    bool consume_pending_room_flow(RoomFlowPayload& out);
    void send_doors(const DoorsPayload& dp);
    bool consume_pending_doors(DoorsPayload& out);
    void send_story_event(const StoryEventPayload& ev);
    bool consume_pending_story_event(StoryEventPayload& out);
    void send_save_sync(const std::vector<uint8_t>& data, uint32_t crc32);
    bool consume_received_save(std::vector<uint8_t>& out_data, uint32_t& out_crc);
    uint32_t save_acks_received() const { return save_acks_recv_; }
    void send_enemy_sync(const EnemySyncPayload& es);
    bool consume_pending_enemy_sync(EnemySyncPayload& out);
    uint32_t enemy_sync_recv_count() const { return enemy_sync_recv_; }
    void send_combat_event(const CombatEventPayload& ev);
    bool consume_pending_combat_event(CombatEventPayload& out);

    Role role() const { return role_; }
    ConnectionState state() const { return state_; }
    RejectReason reject_reason() const { return reject_reason_; }
    bool session_started() const { return session_started_; }
    uint8_t local_player_id() const { return local_id_; }
    uint16_t local_port() const { return sock_.local_port(); }
    uint32_t packets_sent() const { return pkts_sent_; }
    uint32_t packets_recv() const { return pkts_recv_; }

    const std::array<PeerSlot, MAX_PLAYERS>& peers() const { return peers_; }
    int connected_peer_count() const;

private:
    void handle_packet(const Endpoint& src, const uint8_t* data, size_t len, uint32_t now_ms);
    void handle_hello(const Endpoint& src, const PacketHeader& hdr, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_welcome(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_reject(const uint8_t* payload, size_t plen);
    void handle_ping(const Endpoint& src, const PacketHeader& hdr, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_pong(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_leave(const Endpoint& src);
    void handle_player_state(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_lobby_state(const Endpoint& src, uint32_t seq, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_lobby_mask(const Endpoint& src, uint32_t seq, const uint8_t* payload, size_t plen);
    void handle_ready(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_start(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);

    void handle_doors(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);

    void handle_save_sync(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_save_ack(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_enemy_sync(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void handle_combat_event(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms);
    void broadcast_lobby_state();

    int find_peer_by_endpoint(const Endpoint& ep) const;
    void send_raw(const Endpoint& dst, MsgType type, const void* payload = nullptr, size_t plen = 0);

    UdpSocket sock_;
    Role role_ = Role::None;
    ConnectionState state_ = ConnectionState::Disconnected;
    RejectReason reject_reason_ = RejectReason::None;
    bool session_started_ = false;
    LevelPlan level_plan_ = LevelPlan::Continue;
    uint32_t last_lobby_broadcast_ms_ = 0;

    uint64_t lobby_generation_ = 0;
    uint64_t lobby_request_ = 0;
    uint32_t last_lobby_seq_ = 0;
    uint32_t last_mask_send_ms_ = 0;
    uint8_t local_mask_choice_ = 0;
    uint8_t local_id_ = 0;
    std::string local_nick_;
    uint32_t local_exe_crc_ = 0;
    Endpoint host_ep_{};

    uint32_t next_seq_ = 1;
    uint32_t last_hello_ms_ = 0;
    uint32_t connect_start_ms_ = 0;
    uint32_t pkts_sent_ = 0;
    uint32_t pkts_recv_ = 0;

    std::array<PeerSlot, MAX_PLAYERS> peers_{};

    std::mutex flow_mtx_;
    bool has_host_room_flow_ = false;
    RoomFlowPayload latest_host_room_flow_{};
    struct Outbox {
        std::deque<ControlFrame> queue;
        uint32_t serial = 0;
        uint32_t sent_at = 0;
        bool sent = false;
    };
    std::array<Outbox, MAX_PLAYERS> outbox_{};
    std::deque<ControlFrame> inbox_;
    uint32_t received_serial_ = 0;
    void enqueue_control(size_t slot, ControlFrame frame);
    void flush_control(size_t slot, uint32_t now);
    void receive_control(const Endpoint&, MsgType, const uint8_t*, size_t, uint32_t);

    PlayerStatePayload own_sample_{};
    uint8_t door_owner(int32_t room, const DoorNetEntry& door) const;
    bool has_pending_doors_ = false;
    DoorsPayload pending_doors_{};


    std::vector<uint8_t> recv_save_buf_;
    uint32_t recv_save_total_ = 0;
    uint32_t recv_save_crc_ = 0;
    uint16_t recv_save_chunks_got_ = 0;
    uint16_t recv_save_total_chunks_ = 0;
    bool has_received_save_ = false;
    uint32_t save_acks_recv_ = 0;

    uint32_t enemy_sync_seq_ = 0;
    uint32_t enemy_sync_recv_ = 0;
    bool has_pending_enemy_sync_ = false;
    EnemySyncPayload pending_enemy_sync_{};
    std::deque<CombatEventPayload> combat_inbox_;
};

} // namespace hm2coop::net

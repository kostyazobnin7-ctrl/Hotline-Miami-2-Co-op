#include "net/net_session.hpp"
#include "net/localhost_mode.hpp"
#include "diag/logger.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>

namespace hm2coop::net {

namespace {
uint64_t next_lobby_generation() {
    static std::atomic<uint64_t> next{static_cast<uint64_t>(std::chrono::system_clock::now().time_since_epoch().count())};
    return ++next;
}
bool newest(uint32_t value, uint32_t previous) {
    const uint32_t distance = value - previous;
    return distance != 0 && distance < 0x80000000u;
}
}

NetSession::~NetSession() {
    stop();
}

bool NetSession::start_host(uint16_t port, const std::string& nick, uint32_t exe_crc32, bool loopback_only) {
    stop();
    if (!localhost_port_allowed(port, loopback_only)) return false;
    if (!sock_.open(port, false, 8, loopback_only)) {
        return false;
    }
    role_ = Role::Host;
    state_ = ConnectionState::Connected;
    reject_reason_ = RejectReason::None;
    session_started_ = false;
    last_lobby_broadcast_ms_ = 0;
    local_id_ = 0;
    local_nick_ = nick.substr(0, MAX_NICK_LEN - 1);
    local_exe_crc_ = exe_crc32;

    peers_[0].occupied = true;
    peers_[0].ready = true;
    peers_[0].player_id = 0;
    peers_[0].nick = local_nick_;
    peers_[0].mask_choice = local_mask_choice_;

    HM2_LOG_INFO("NET", "Host started on port " + std::to_string(port) + " nick=" + local_nick_);
    return true;
}

bool NetSession::start_client(const std::string& host_ip, uint16_t port, const std::string& nick, uint32_t exe_crc32, bool loopback_only) {
    stop();
    if (!localhost_target_allowed(host_ip, loopback_only) || !localhost_port_allowed(port, loopback_only)) {
        HM2_LOG_ERR("NET", "Localhost requires 127.0.0.1 and port 1024 to 65527");
        return false;
    }
    if (!Endpoint::parse(host_ip, port, host_ep_)) {
        HM2_LOG_ERR("NET", "Invalid host IP: " + host_ip);
        return false;
    }
    if (!sock_.open(static_cast<uint16_t>(port + 1), true, 8, loopback_only)) {
        return false;
    }
    role_ = Role::Client;
    state_ = ConnectionState::Connecting;
    lobby_request_ = next_lobby_generation();
    reject_reason_ = RejectReason::None;
    session_started_ = false;
    local_id_ = 0;
    local_nick_ = nick.substr(0, MAX_NICK_LEN - 1);
    local_exe_crc_ = exe_crc32;
    last_hello_ms_ = 0;
    connect_start_ms_ = 0;

    HM2_LOG_INFO("NET", "Client connecting to " + host_ep_.to_string() + " from local port " + std::to_string(sock_.local_port()));
    return true;
}

void NetSession::stop() {
    if (role_ == Role::Client && state_ == ConnectionState::Connected) {
        send_raw(host_ep_, MsgType::Leave);
    } else if (role_ == Role::Host) {
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::Leave);
            }
        }
    }
    sock_.close();
    role_ = Role::None;
    state_ = ConnectionState::Disconnected;
    reject_reason_ = RejectReason::None;
    session_started_ = false;
    last_lobby_broadcast_ms_ = 0;
    lobby_generation_ = 0;
    level_plan_ = LevelPlan::Continue;
    last_lobby_seq_ = 0;
    last_mask_send_ms_ = 0;
    for (auto& p : peers_) {
        p = PeerSlot{};
    }
    std::lock_guard<std::mutex> lk(flow_mtx_);
    has_host_room_flow_ = false;
    inbox_.clear();
    outbox_ = {};
    received_serial_ = 0;
    own_sample_ = {};
    has_pending_doors_ = false;
    enemy_sync_seq_ = 0;
    enemy_sync_recv_ = 0;
    has_pending_enemy_sync_ = false;
    pending_enemy_sync_ = {};
    combat_inbox_.clear();
}

void NetSession::send_raw(const Endpoint& dst, MsgType type, const void* payload, size_t plen) {
    auto pkt = build_packet(type, NET_PROTO_VERSION, next_seq_++, 0, payload, plen);
    if (sock_.send_to(dst, pkt.data(), pkt.size())) {
        ++pkts_sent_;
        diag::Logger::instance().record_packet("OUT type=" + std::to_string(static_cast<int>(type)) + " -> " + dst.to_string());
    }
}

void NetSession::update(uint32_t now_ms) {
    if (role_ == Role::None || !sock_.is_open()) return;

    uint8_t buf[MAX_PACKET_SIZE];
    Endpoint src{};
    while (true) {
        int n = sock_.recv_from(src, buf, sizeof(buf));
        if (n <= 0) break;
        ++pkts_recv_;
        handle_packet(src, buf, static_cast<size_t>(n), now_ms);
    }

    if (role_ == Role::Client) {
        if (state_ == ConnectionState::Connecting) {
            if (connect_start_ms_ == 0) connect_start_ms_ = now_ms;
            if (now_ms - connect_start_ms_ > CONNECT_TIMEOUT_MS) {
                HM2_LOG_WARN("NET", "Connection timed out");
                state_ = ConnectionState::Disconnected;
                sock_.close();
                return;
            }
            if (last_hello_ms_ == 0 || now_ms - last_hello_ms_ >= HELLO_RESEND_MS) {
                HelloPayload hp{};
                std::strncpy(hp.mod_version, MOD_VERSION, sizeof(hp.mod_version) - 1);
                std::strncpy(hp.nick, local_nick_.c_str(), sizeof(hp.nick) - 1);
                hp.exe_crc32 = local_exe_crc_;
                hp.lobby_request = lobby_request_;
                send_raw(host_ep_, MsgType::Hello, &hp, sizeof(hp));
                last_hello_ms_ = now_ms;
            }
        } else if (state_ == ConnectionState::Connected) {
            if (lobby_generation_ && !session_started_ &&
                (last_mask_send_ms_ == 0 || now_ms - last_mask_send_ms_ >= 500)) {
                LobbyMaskPayload mp{lobby_generation_, local_mask_choice_};
                send_raw(host_ep_, MsgType::LobbyMask, &mp, sizeof(mp));
                last_mask_send_ms_ = now_ms;
            }
            auto& host_slot = peers_[0];
            if (host_slot.last_recv_ms != 0 && now_ms - host_slot.last_recv_ms > PEER_TIMEOUT_MS) {
                HM2_LOG_WARN("NET", "Host timed out");
                state_ = ConnectionState::Disconnected;
                sock_.close();
                return;
            }
            if (host_slot.last_ping_sent_ms == 0 || now_ms - host_slot.last_ping_sent_ms >= PING_INTERVAL_MS) {
                PingPongPayload pp{now_ms};
                send_raw(host_ep_, MsgType::Ping, &pp, sizeof(pp));
                host_slot.last_ping_sent_ms = now_ms;
            }
        }
    } else if (role_ == Role::Host) {
        for (size_t i = 1; i < peers_.size(); ++i) {
            auto& p = peers_[i];
            if (!p.occupied) continue;
            if (p.last_recv_ms != 0 && now_ms - p.last_recv_ms > PEER_TIMEOUT_MS) {
                HM2_LOG_WARN("NET", "Client slot " + std::to_string(i) + " (" + p.nick + ") timed out");
                p = PeerSlot{};
                broadcast_lobby_state();
                continue;
            }
            flush_control(i, now_ms);
            if (p.last_ping_sent_ms == 0 || now_ms - p.last_ping_sent_ms >= PING_INTERVAL_MS) {
                PingPongPayload pp{now_ms};
                send_raw(p.ep, MsgType::Ping, &pp, sizeof(pp));
                p.last_ping_sent_ms = now_ms;
            }
        }
        if (last_lobby_broadcast_ms_ == 0 || now_ms - last_lobby_broadcast_ms_ >= 1000) {
            broadcast_lobby_state();
            last_lobby_broadcast_ms_ = now_ms;
        }
    }
}

void NetSession::send_local_player_state(const PlayerStatePayload& st) {
    if (state_ != ConnectionState::Connected) return;
    PlayerStatePayload out = st;
    out.player_id = local_id_;
    own_sample_ = out;
    if (role_ == Role::Client) {
        send_raw(host_ep_, MsgType::PlayerState, &out, sizeof(out));
    } else if (role_ == Role::Host) {
        peers_[0].has_state = true;
        peers_[0].last_state = out;
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::PlayerState, &out, sizeof(out));
            }
        }
    }
}

void NetSession::handle_packet(const Endpoint& src, const uint8_t* data, size_t len, uint32_t now_ms) {
    if (len < sizeof(PacketHeader)) return;
    PacketHeader hdr{};
    std::memcpy(&hdr, data, sizeof(PacketHeader));
    if (hdr.magic != PACKET_MAGIC) return;

    diag::Logger::instance().record_packet("IN type=" + std::to_string(hdr.type) + " <- " + src.to_string());

    const uint8_t* payload = data + sizeof(PacketHeader);
    size_t plen = len - sizeof(PacketHeader);
    auto type = static_cast<MsgType>(hdr.type);

    if (type == MsgType::Hello) {
        handle_hello(src, hdr, payload, plen, now_ms);
        return;
    }
    if (hdr.proto_ver != NET_PROTO_VERSION) {
        return;
    }

    switch (type) {
        case MsgType::Welcome:     handle_welcome(src, payload, plen, now_ms); break;
        case MsgType::Reject:      handle_reject(payload, plen); break;
        case MsgType::LobbyState:  handle_lobby_state(src, hdr.seq, payload, plen, now_ms); break;
        case MsgType::LobbyMask:   handle_lobby_mask(src, hdr.seq, payload, plen); break;
        case MsgType::Ready:       handle_ready(src, payload, plen, now_ms); break;
        case MsgType::Start:       handle_start(src, payload, plen, now_ms); break;
        case MsgType::Ping:        handle_ping(src, hdr, payload, plen, now_ms); break;
        case MsgType::Pong:        handle_pong(src, payload, plen, now_ms); break;
        case MsgType::Leave:       handle_leave(src); break;
        case MsgType::PlayerState: handle_player_state(src, payload, plen, now_ms); break;
        case MsgType::RoomFlow:
        case MsgType::StoryEvent:
        case MsgType::ControlAck: receive_control(src, type, payload, plen, now_ms); break;
        case MsgType::Doors:       handle_doors(src, payload, plen, now_ms); break;
        case MsgType::EnemySync:   handle_enemy_sync(src, payload, plen, now_ms); break;
        case MsgType::CombatEvent: handle_combat_event(src, payload, plen, now_ms); break;

        case MsgType::SaveSync:    handle_save_sync(src, payload, plen, now_ms); break;
        case MsgType::SaveAck:     handle_save_ack(src, payload, plen, now_ms); break;
        default: break;
    }
}

void NetSession::handle_hello(const Endpoint& src, const PacketHeader& hdr, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Host || plen < offsetof(HelloPayload, lobby_request)) return;
    HelloPayload hp{};
    std::memcpy(&hp, payload, std::min(plen, sizeof(hp)));
    hp.mod_version[sizeof(hp.mod_version) - 1] = '\0';
    hp.nick[sizeof(hp.nick) - 1] = '\0';

    if (hdr.proto_ver != NET_PROTO_VERSION || std::string(hp.mod_version) != MOD_VERSION) {
        RejectPayload rp{};
        rp.reason = static_cast<uint8_t>(RejectReason::VersionMismatch);
        std::strncpy(rp.host_mod_version, MOD_VERSION, sizeof(rp.host_mod_version) - 1);
        send_raw(src, MsgType::Reject, &rp, sizeof(rp));
        HM2_LOG_WARN("NET", "Rejected client (version mismatch): " + src.to_string());
        return;
    }
    if (local_exe_crc_ != 0 && hp.exe_crc32 != 0 && hp.exe_crc32 != local_exe_crc_) {
        RejectPayload rp{};
        rp.reason = static_cast<uint8_t>(RejectReason::ExeMismatch);
        std::strncpy(rp.host_mod_version, MOD_VERSION, sizeof(rp.host_mod_version) - 1);
        send_raw(src, MsgType::Reject, &rp, sizeof(rp));
        HM2_LOG_WARN("NET", "Rejected client (exe mismatch): " + src.to_string());
        return;
    }

    if (!hp.lobby_request) return;
    int existing = find_peer_by_endpoint(src);
    if (existing > 0) {
        // A new connection at the same endpoint must wait for Leave or peer timeout.
        if (peers_[existing].lobby_request != hp.lobby_request) return;
        WelcomePayload wp{static_cast<uint8_t>(existing), MAX_PLAYERS, 0, {}, peers_[existing].lobby_generation, hp.lobby_request};
        std::strncpy(wp.host_nick, local_nick_.c_str(), sizeof(wp.host_nick) - 1);
        send_raw(src, MsgType::Welcome, &wp, sizeof(wp));
        peers_[existing].last_recv_ms = now_ms;
        return;
    }

    for (size_t i = 1; i < peers_.size(); ++i) {
        if (!peers_[i].occupied) {
            peers_[i].occupied = true;
            peers_[i].ready = false;
            peers_[i].player_id = static_cast<uint8_t>(i);
            peers_[i].nick = hp.nick;
            peers_[i].ep = src;
            peers_[i].last_recv_ms = now_ms;

            peers_[i].lobby_generation = next_lobby_generation();
            peers_[i].lobby_request = hp.lobby_request;
            WelcomePayload wp{static_cast<uint8_t>(i), MAX_PLAYERS, 0, {}, peers_[i].lobby_generation, hp.lobby_request};
            std::strncpy(wp.host_nick, local_nick_.c_str(), sizeof(wp.host_nick) - 1);
            send_raw(src, MsgType::Welcome, &wp, sizeof(wp));
            HM2_LOG_INFO("NET", "Client joined slot " + std::to_string(i) + ": " + peers_[i].nick + " (" + src.to_string() + ")");
            broadcast_lobby_state();
            {
                std::lock_guard<std::mutex> lk(flow_mtx_);
                outbox_[i] = {};
                if (has_host_room_flow_ && level_plan_ != LevelPlan::NativeMenu) {
                    enqueue_control(i, {{}, MsgType::RoomFlow, latest_host_room_flow_, {}});
                }
            }
            return;
        }
    }

    RejectPayload rp{};
    rp.reason = static_cast<uint8_t>(RejectReason::LobbyFull);
    std::strncpy(rp.host_mod_version, MOD_VERSION, sizeof(rp.host_mod_version) - 1);
    send_raw(src, MsgType::Reject, &rp, sizeof(rp));
}

void NetSession::handle_welcome(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Client || state_ != ConnectionState::Connecting || !(src == host_ep_) || plen < sizeof(WelcomePayload)) return;
    WelcomePayload wp{};
    std::memcpy(&wp, payload, sizeof(wp));
    wp.host_nick[sizeof(wp.host_nick) - 1] = '\0';
    if (wp.player_id == 0 || wp.player_id >= MAX_PLAYERS || !wp.lobby_generation || wp.lobby_request != lobby_request_) return;
    lobby_generation_ = wp.lobby_generation;
    local_id_ = wp.player_id;
    state_ = ConnectionState::Connected;
    peers_[0].occupied = true;
    peers_[0].ready = true;
    peers_[0].player_id = 0;
    peers_[0].nick = wp.host_nick[0] ? wp.host_nick : "Host";
    peers_[0].ep = host_ep_;
    peers_[0].last_recv_ms = now_ms;
    if (local_id_ < MAX_PLAYERS) {
        peers_[local_id_].occupied = true;
        peers_[local_id_].player_id = local_id_;
        peers_[local_id_].nick = local_nick_;
    }
    HM2_LOG_INFO("NET", "Connected to host! Assigned player_id=" + std::to_string(local_id_));
}

void NetSession::handle_reject(const uint8_t* payload, size_t plen) {
    if (role_ != Role::Client || plen < sizeof(RejectPayload)) return;
    RejectPayload rp{};
    std::memcpy(&rp, payload, sizeof(rp));
    reject_reason_ = static_cast<RejectReason>(rp.reason);
    state_ = ConnectionState::Rejected;
    sock_.close();
    HM2_LOG_WARN("NET", "Rejected by host, reason=" + std::to_string(rp.reason));
}

void NetSession::handle_ping(const Endpoint& src, const PacketHeader&, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (plen < sizeof(PingPongPayload)) return;
    int idx = find_peer_by_endpoint(src);
    if (idx >= 0) peers_[idx].last_recv_ms = now_ms;
    send_raw(src, MsgType::Pong, payload, sizeof(PingPongPayload));
}

void NetSession::handle_pong(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (plen < sizeof(PingPongPayload)) return;
    int idx = find_peer_by_endpoint(src);
    if (idx < 0) return;
    PingPongPayload pp{};
    std::memcpy(&pp, payload, sizeof(pp));
    peers_[idx].last_recv_ms = now_ms;
    uint32_t sample = (now_ms >= pp.timestamp_ms) ? (now_ms - pp.timestamp_ms) : 0;
    if (peers_[idx].rtt_ms == 0) {
        peers_[idx].rtt_ms = sample;
    } else {
        // Smooth RTT (ignore single spikes, similar to HM1 Co-op v2.1)
        if (sample > peers_[idx].rtt_ms * 3 / 2 + 25) {
            peers_[idx].rtt_ms = (peers_[idx].rtt_ms * 7 + sample) / 8;
        } else {
            peers_[idx].rtt_ms = (peers_[idx].rtt_ms * 3 + sample) / 4;
        }
    }
}

void NetSession::handle_leave(const Endpoint& src) {
    if (role_ == Role::Client && src == host_ep_) {
        HM2_LOG_INFO("NET", "Host left the session");
        state_ = ConnectionState::Disconnected;
        sock_.close();
    } else if (role_ == Role::Host) {
        int idx = find_peer_by_endpoint(src);
        if (idx > 0) {
            HM2_LOG_INFO("NET", "Client slot " + std::to_string(idx) + " left");
            peers_[idx] = PeerSlot{};
            broadcast_lobby_state();
        }
    }
}

void NetSession::handle_player_state(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (plen < sizeof(PlayerStatePayload)) return;
    PlayerStatePayload st{};
    std::memcpy(&st, payload, sizeof(st));
    int idx = find_peer_by_endpoint(src);
    if (idx < 0) return;
    peers_[idx].last_recv_ms = now_ms;

    if (role_ == Role::Host) {
        st.player_id = static_cast<uint8_t>(idx);
        peers_[idx].sample_ms = now_ms;
        peers_[idx].has_state = true;
        peers_[idx].last_state = st;
        // Relay to other clients
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (i != static_cast<size_t>(idx) && peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::PlayerState, &st, sizeof(st));
            }
        }
    } else {
        if (st.player_id < MAX_PLAYERS) {
            peers_[st.player_id].occupied = true;
            peers_[st.player_id].sample_ms = now_ms;
            peers_[st.player_id].has_state = true;
            peers_[st.player_id].last_state = st;
        }
    }
}

void NetSession::set_local_ready(bool ready) {
    if (state_ != ConnectionState::Connected) return;
    if (local_id_ < MAX_PLAYERS) {
        peers_[local_id_].ready = ready;
    }
    if (role_ == Role::Host) {
        broadcast_lobby_state();
    } else if (role_ == Role::Client) {
        ReadyPayload rp{};
        if (ready) rp.ready = ready_code(level_plan_);
        send_raw(host_ep_, MsgType::Ready, &rp, sizeof(rp));
    }
}

bool NetSession::can_change_level_plan() const {
    if (role_ != Role::Host || state_ != ConnectionState::Connected || session_started_) return false;
    for (size_t i = 1; i < peers_.size(); ++i)
        if (peers_[i].occupied && peers_[i].ready) return false;
    return true;
}

bool NetSession::set_level_plan(LevelPlan plan) {
    if (!valid_level_plan(plan) || plan == level_plan_ || !can_change_level_plan()) return false;
    level_plan_ = plan;
    broadcast_lobby_state();
    return true;
}

LobbyStartStatus NetSession::lobby_start_status() const {
    if (role_ != Role::Host || state_ != ConnectionState::Connected)
        return LobbyStartStatus::HostUnavailable;
    if (session_started_) return LobbyStartStatus::AlreadyStarted;

    bool has_client = false;
    for (size_t i = 1; i < peers_.size(); ++i) {
        if (!peers_[i].occupied) continue;
        has_client = true;
        if (!peers_[i].ready) return LobbyStartStatus::WaitingForReady;
    }
    return has_client ? LobbyStartStatus::CanStart : LobbyStartStatus::NoClients;
}

void NetSession::start_session(uint32_t room_id) {
    // All callers, including automatic starts, must respect the same lobby gate.
    if (lobby_start_status() != LobbyStartStatus::CanStart) return;
    session_started_ = true;
    StartPayload sp{};
    sp.started = 1;
    sp.room_id = room_id;
    for (size_t i = 1; i < peers_.size(); ++i) {
        if (peers_[i].occupied) {
            send_raw(peers_[i].ep, MsgType::Start, &sp, sizeof(sp));
        }
    }
    broadcast_lobby_state();
    HM2_LOG_INFO("NET", "Host started co-op session (room=" + std::to_string(room_id) + ")");
}

void NetSession::broadcast_lobby_state() {
    if (role_ != Role::Host) return;
    LobbyStatePayload ls{};
    ls.started = session_started_ ? 1 : 0;
    ls.max_players = MAX_PLAYERS;
    ls.level_plan = level_plan_;
    for (size_t i = 0; i < MAX_PLAYERS && i < 4; ++i) {
        ls.entries[i].player_id = static_cast<uint8_t>(i);
        ls.entries[i].occupied = peers_[i].occupied ? 1 : 0;
        ls.entries[i].ready = peers_[i].ready ? 1 : 0;
        ls.entries[i].mask_choice = peers_[i].mask_choice;
        ls.entries[i].rtt_ms = static_cast<uint16_t>(std::min<uint32_t>(peers_[i].rtt_ms, 65535u));
        std::strncpy(ls.entries[i].nick, peers_[i].nick.c_str(), MAX_NICK_LEN - 1);
    }
    for (size_t i = 1; i < peers_.size(); ++i) {
        if (peers_[i].occupied) {
            ls.lobby_generation = peers_[i].lobby_generation;
            send_raw(peers_[i].ep, MsgType::LobbyState, &ls, sizeof(ls));
        }
    }
}

void NetSession::handle_lobby_state(const Endpoint& src, uint32_t seq, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Client || !(src == host_ep_) || plen < sizeof(LobbyStatePayload)) return;
    LobbyStatePayload ls{};
    std::memcpy(&ls, payload, sizeof(ls));
    if (!lobby_generation_ || ls.lobby_generation != lobby_generation_ ||
        (last_lobby_seq_ && !newest(seq, last_lobby_seq_))) return;
    if (!valid_level_plan(ls.level_plan)) return;
    level_plan_ = ls.level_plan;
    last_lobby_seq_ = seq;
    peers_[0].last_recv_ms = now_ms;
    session_started_ = (ls.started != 0);
    for (size_t i = 0; i < MAX_PLAYERS && i < 4; ++i) {
        const auto& e = ls.entries[i];
        if (e.occupied) {
            peers_[i].occupied = true;
            peers_[i].player_id = e.player_id;
            peers_[i].ready = (e.ready != 0);
            peers_[i].mask_choice = e.mask_choice <= 4 ? e.mask_choice : 0;
            if (i != 0) {
                peers_[i].rtt_ms = e.rtt_ms;
            }
            char nick_buf[MAX_NICK_LEN];
            std::memcpy(nick_buf, e.nick, MAX_NICK_LEN);
            nick_buf[MAX_NICK_LEN - 1] = '\0';
            peers_[i].nick = nick_buf;
        } else {
            peers_[i] = PeerSlot{};
        }
    }
}

void NetSession::set_local_mask_choice(uint8_t choice) {
    if (choice > 4 || local_mask_choice_ == choice) return;
    local_mask_choice_ = choice;
    last_mask_send_ms_ = 0;
    if (role_ == Role::Host && !session_started_) {
        peers_[0].mask_choice = choice;
        broadcast_lobby_state();
    }
}

void NetSession::handle_lobby_mask(const Endpoint& src, uint32_t seq, const uint8_t* payload, size_t plen) {
    if (role_ != Role::Host || session_started_ || plen != sizeof(LobbyMaskPayload)) return;
    const int idx = find_peer_by_endpoint(src);
    if (idx <= 0) return;
    LobbyMaskPayload mp{};
    std::memcpy(&mp, payload, sizeof(mp));
    auto& p = peers_[idx];
    if (mp.lobby_generation != p.lobby_generation || mp.mask_choice > 4 ||
        (p.last_mask_seq && !newest(seq, p.last_mask_seq))) return;
    p.last_mask_seq = seq;
    if (p.mask_choice == mp.mask_choice) return;
    p.mask_choice = mp.mask_choice;
    broadcast_lobby_state();
}

void NetSession::handle_ready(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Host || plen < sizeof(ReadyPayload)) return;
    int idx = find_peer_by_endpoint(src);
    if (idx <= 0) return;
    ReadyPayload rp{};
    std::memcpy(&rp, payload, sizeof(rp));
    // A previous plan's Ready may arrive after the host changed the menu choice.
    // Unready always clears consent, including from earlier v2 clients.
    if (rp.ready && rp.ready != ready_code(level_plan_)) return;
    peers_[idx].last_recv_ms = now_ms;
    peers_[idx].ready = (rp.ready != 0);
    HM2_LOG_INFO("NET", "Player " + std::to_string(idx) + " ready=" + std::to_string(peers_[idx].ready ? 1 : 0));
    broadcast_lobby_state();
}

void NetSession::handle_start(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Client || !(src == host_ep_) || plen < sizeof(StartPayload)) return;
    StartPayload sp{};
    std::memcpy(&sp, payload, sizeof(sp));
    peers_[0].last_recv_ms = now_ms;
    session_started_ = (sp.started != 0);
    HM2_LOG_INFO("NET", "Session started by host (room=" + std::to_string(sp.room_id) + ")");
}

// One outstanding command per connection. A slow client cannot delay another.
void NetSession::enqueue_control(size_t slot, ControlFrame frame) {
    auto& box = outbox_[slot];
    if (box.queue.size() >= 128) {
        HM2_LOG_WARN("NET", "Control backlog exceeded for slot " + std::to_string(slot));
        send_raw(peers_[slot].ep, MsgType::Leave);
        peers_[slot] = PeerSlot{};
        box = {};
        return;
    }
    frame.id = {peers_[slot].lobby_generation, ++box.serial};
    box.queue.push_back(frame);
}

void NetSession::flush_control(size_t slot, uint32_t now) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    auto& box = outbox_[slot];
    if (box.queue.empty() || (box.sent && now - box.sent_at < 150)) return;
    const auto& frame = box.queue.front();
    send_raw(peers_[slot].ep, frame.kind, &frame, sizeof(frame));
    box.sent = true;
    box.sent_at = now;
}

void NetSession::receive_control(const Endpoint& src, MsgType type, const uint8_t* payload,
                                 size_t len, uint32_t now) {
    if (state_ != ConnectionState::Connected) return;
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (type == MsgType::ControlAck) {
        if (role_ != Role::Host || len != sizeof(ControlAck)) return;
        const int i = find_peer_by_endpoint(src);
        if (i <= 0) return;
        ControlAck ack{};
        std::memcpy(&ack, payload, len);
        auto& box = outbox_[i];
        if (!box.sent || box.queue.empty() || ack.generation != peers_[i].lobby_generation ||
            ack.serial != box.queue.front().id.serial) return;
        peers_[i].last_recv_ms = now;
        box.queue.pop_front();
        box.sent = false;
        return;
    }
    if (role_ != Role::Client || !(src == host_ep_) || len != sizeof(ControlFrame)) return;
    ControlFrame frame{};
    std::memcpy(&frame, payload, len);
    if (frame.id.generation != lobby_generation_ || frame.kind != type) return;
    if (frame.id.serial == received_serial_ + 1u) {
        if (inbox_.size() >= 128) return;
        inbox_.push_back(frame);
        received_serial_ = frame.id.serial;
    } else if (frame.id.serial != received_serial_) {
        return;
    }
    // A duplicate means the previous acknowledgement may have been lost.
    peers_[0].last_recv_ms = now;
    send_raw(host_ep_, MsgType::ControlAck, &frame.id, sizeof(frame.id));
}

void NetSession::send_room_flow(const RoomFlowPayload& rf) {
    if (role_ != Role::Host || state_ != ConnectionState::Connected || level_plan_ == LevelPlan::NativeMenu) return;
    std::lock_guard<std::mutex> lk(flow_mtx_);
    latest_host_room_flow_ = rf;
    has_host_room_flow_ = true;
    for (size_t i = 1; i < peers_.size(); ++i)
        if (peers_[i].occupied) enqueue_control(i, {{}, MsgType::RoomFlow, rf, {}});
}

bool NetSession::consume_pending_room_flow(RoomFlowPayload& out) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (inbox_.empty() || inbox_.front().kind != MsgType::RoomFlow) return false;
    out = inbox_.front().room;
    inbox_.pop_front();
    return true;
}

// A nearby player drives the hinge. Distant doors stay with the host.
// Slot order resolves ties identically across all processes.
uint8_t NetSession::door_owner(int32_t room, const DoorNetEntry& door) const {
    uint8_t owner = 0;
    float best = 54.f * 54.f;
    for (uint8_t i = 0; i < peers_.size(); ++i) {
        const auto& peer = peers_[i];
        if (!peer.occupied || (i != local_id_ && !peer.has_state)) continue;
        const auto& sample = i == local_id_ ? own_sample_ : peer.last_state;
        if (!(sample.flags & 1) || sample.room_id != uint32_t(room)) continue;
        const float dx = door.x - sample.x, dy = door.y - sample.y;
        const float d = dx * dx + dy * dy;
        if (d < best) { best = d; owner = i; }
    }
    return owner;
}

void NetSession::send_doors(const DoorsPayload& dp) {
    if (state_ != ConnectionState::Connected || dp.count > MAX_SYNC_DOORS) return;
    if (role_ == Role::Client) {
        if (!session_started_) return;
        DoorsPayload local{};
        local.room_id = dp.room_id;
        for (uint32_t n = 0; n < dp.count; ++n)
            if (door_owner(dp.room_id, dp.doors[n]) == local_id_)
                local.doors[local.count++] = dp.doors[n];
        if (local.count) send_raw(host_ep_, MsgType::Doors, &local, sizeof(local));
    } else if (role_ == Role::Host) {
        for (size_t i = 1; i < peers_.size(); ++i)
            if (peers_[i].occupied) send_raw(peers_[i].ep, MsgType::Doors, &dp, sizeof(dp));
    }
}

bool NetSession::consume_pending_doors(DoorsPayload& out) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (!has_pending_doors_) return false;
    out = pending_doors_;
    has_pending_doors_ = false;
    return true;
}

void NetSession::handle_doors(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (plen != sizeof(DoorsPayload) || state_ != ConnectionState::Connected) return;
    const int idx = find_peer_by_endpoint(src);
    if (idx < 0 || (role_ == Role::Host && !session_started_)) return;
    DoorsPayload dp{};
    std::memcpy(&dp, payload, sizeof(dp));
    if (dp.count > MAX_SYNC_DOORS || dp.room_id <= 0) return;
    if (role_ == Role::Host && own_sample_.room_id != uint32_t(dp.room_id)) return;
    peers_[idx].last_recv_ms = now_ms;
    std::lock_guard<std::mutex> lk(flow_mtx_);
    for (uint32_t i = 0; i < dp.count; ++i) {
        const auto& d = dp.doors[i];
        if (!std::isfinite(d.x) || !std::isfinite(d.y) || !std::isfinite(d.angle) ||
            std::fabs(d.angle) > 3600.f) continue;
        const auto owner = door_owner(dp.room_id, d);
        if (role_ == Role::Host ? owner != idx : (session_started_ && owner == local_id_)) continue;
        if (!has_pending_doors_ || pending_doors_.room_id != dp.room_id) {
            pending_doors_ = {};
            pending_doors_.room_id = dp.room_id;
        }
        // Merge different clients' doors until the next engine step.
        uint32_t k = 0;
        for (; k < pending_doors_.count; ++k) {
            const auto& old = pending_doors_.doors[k];
            if (old.object_index == d.object_index && old.x == d.x && old.y == d.y) break;
        }
        if (k == MAX_SYNC_DOORS) continue;
        pending_doors_.doors[k] = d;
        if (k == pending_doors_.count) ++pending_doors_.count;
        has_pending_doors_ = true;
    }
}

void NetSession::send_story_event(const StoryEventPayload& ev) {
    if (state_ != ConnectionState::Connected || role_ != Role::Host) return;
    std::lock_guard<std::mutex> lk(flow_mtx_);
    for (size_t i = 1; i < peers_.size(); ++i)
        if (peers_[i].occupied) enqueue_control(i, {{}, MsgType::StoryEvent, {}, ev});
}

bool NetSession::consume_pending_story_event(StoryEventPayload& out) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (inbox_.empty() || inbox_.front().kind != MsgType::StoryEvent) return false;
    out = inbox_.front().story;
    inbox_.pop_front();
    return true;
}

void NetSession::send_save_sync(const std::vector<uint8_t>& data, uint32_t crc32) {
    if (role_ != Role::Host || state_ != ConnectionState::Connected || data.empty()) return;
    const size_t kChunk = 512;
    uint16_t total_chunks = static_cast<uint16_t>((data.size() + kChunk - 1) / kChunk);
    for (uint16_t c = 0; c < total_chunks; ++c) {
        SaveSyncPayload sp{};
        sp.total_size = static_cast<uint32_t>(data.size());
        sp.crc32 = crc32;
        sp.chunk_idx = c;
        sp.total_chunks = total_chunks;
        size_t off = static_cast<size_t>(c) * kChunk;
        size_t clen = std::min(kChunk, data.size() - off);
        sp.chunk_len = static_cast<uint16_t>(clen);
        std::memcpy(sp.data, data.data() + off, clen);
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::SaveSync, &sp, sizeof(sp));
            }
        }
    }
}

bool NetSession::consume_received_save(std::vector<uint8_t>& out_data, uint32_t& out_crc) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (!has_received_save_) return false;
    out_data = std::move(recv_save_buf_);
    out_crc = recv_save_crc_;
    has_received_save_ = false;
    return true;
}

void NetSession::handle_save_sync(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Client || !(src == host_ep_) || plen < sizeof(SaveSyncPayload)) return;
    peers_[0].last_recv_ms = now_ms;
    SaveSyncPayload sp{};
    std::memcpy(&sp, payload, sizeof(sp));
    if (sp.total_size == 0 || sp.total_size > 1024 * 1024 || sp.chunk_len > 512 || sp.chunk_idx >= sp.total_chunks) {
        return;
    }
    bool completed = false;
    {
        std::lock_guard<std::mutex> lk(flow_mtx_);
        if (sp.chunk_idx == 0 || recv_save_crc_ != sp.crc32 || recv_save_buf_.size() != sp.total_size) {
            recv_save_buf_.assign(sp.total_size, 0);
            recv_save_total_ = sp.total_size;
            recv_save_crc_ = sp.crc32;
            recv_save_chunks_got_ = 0;
            recv_save_total_chunks_ = sp.total_chunks;
            has_received_save_ = false;
        }
        size_t off = static_cast<size_t>(sp.chunk_idx) * 512;
        if (off + sp.chunk_len <= recv_save_buf_.size()) {
            std::memcpy(recv_save_buf_.data() + off, sp.data, sp.chunk_len);
            ++recv_save_chunks_got_;
        }
        if (recv_save_chunks_got_ >= recv_save_total_chunks_) {
            has_received_save_ = true;
            completed = true;
        }
    }
    SaveAckPayload ack{sp.crc32, sp.chunk_idx, completed ? 1u : 0u, 0};
    send_raw(host_ep_, MsgType::SaveAck, &ack, sizeof(ack));
}

void NetSession::handle_save_ack(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Host || plen < sizeof(SaveAckPayload)) return;
    int idx = find_peer_by_endpoint(src);
    if (idx <= 0) return;
    peers_[idx].last_recv_ms = now_ms;
    ++save_acks_recv_;
}

void NetSession::send_enemy_sync(const EnemySyncPayload& es) {
    if (role_ != Role::Host || state_ != ConnectionState::Connected || !session_started_) return;
    if (es.room_id <= 0 || es.count > MAX_SYNC_ENEMIES) return;
    EnemySyncPayload out = es;
    out.seq = ++enemy_sync_seq_;
    for (size_t i = 1; i < peers_.size(); ++i) {
        if (peers_[i].occupied) send_raw(peers_[i].ep, MsgType::EnemySync, &out, sizeof(out));
    }
}

bool NetSession::consume_pending_enemy_sync(EnemySyncPayload& out) {
    if (!has_pending_enemy_sync_) return false;
    out = pending_enemy_sync_;
    has_pending_enemy_sync_ = false;
    return true;
}

void NetSession::handle_enemy_sync(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Client || !(src == host_ep_) || state_ != ConnectionState::Connected ||
        !session_started_ || plen != sizeof(EnemySyncPayload)) return;
    EnemySyncPayload es{};
    std::memcpy(&es, payload, sizeof(es));
    if (es.room_id <= 0 || es.count > MAX_SYNC_ENEMIES) return;
    for (uint32_t i = 0; i < es.count; ++i) {
        const auto& e = es.enemies[i];
        if (e.instance_id <= 0 || e.object_index < 0 ||
            !std::isfinite(e.x) || !std::isfinite(e.y) || !std::isfinite(e.angle) ||
            std::fabs(e.x) > 1.0e6f || std::fabs(e.y) > 1.0e6f || std::fabs(e.angle) > 1.0e5f) return;
    }
    if (has_pending_enemy_sync_ && !newest(es.seq, pending_enemy_sync_.seq)) return;
    pending_enemy_sync_ = es;
    has_pending_enemy_sync_ = true;
    ++enemy_sync_recv_;
    peers_[0].last_recv_ms = now_ms;
}

void NetSession::send_combat_event(const CombatEventPayload& ev) {
    if (role_ != Role::Client || state_ != ConnectionState::Connected || !session_started_) return;
    if (ev.room_id <= 0 || ev.instance_id <= 0 || ev.kind < 1 || ev.kind > 3 ||
        !std::isfinite(ev.x) || !std::isfinite(ev.y)) return;
    send_raw(host_ep_, MsgType::CombatEvent, &ev, sizeof(ev));
}

void NetSession::handle_combat_event(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Host || state_ != ConnectionState::Connected || !session_started_ ||
        plen != sizeof(CombatEventPayload)) return;
    const int idx = find_peer_by_endpoint(src);
    if (idx <= 0) return;
    CombatEventPayload ev{};
    std::memcpy(&ev, payload, sizeof(ev));
    if (ev.room_id <= 0 || ev.room_id != static_cast<int32_t>(own_sample_.room_id)) return;
    if (ev.instance_id <= 0 || ev.kind < 1 || ev.kind > 3 ||
        !std::isfinite(ev.x) || !std::isfinite(ev.y)) return;
    peers_[idx].last_recv_ms = now_ms;
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (combat_inbox_.size() >= 32) combat_inbox_.pop_front();
    combat_inbox_.push_back(ev);
}

bool NetSession::consume_pending_combat_event(CombatEventPayload& out) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (combat_inbox_.empty()) return false;
    out = combat_inbox_.front();
    combat_inbox_.pop_front();
    return true;
}

int NetSession::find_peer_by_endpoint(const Endpoint& ep) const {
    if (role_ == Role::Client) {
        return (ep == host_ep_) ? 0 : -1;
    }
    for (size_t i = 1; i < peers_.size(); ++i) {
        if (peers_[i].occupied && peers_[i].ep == ep) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int NetSession::connected_peer_count() const {
    int count = 0;
    for (const auto& p : peers_) {
        if (p.occupied) ++count;
    }
    return count;
}

} // namespace hm2coop::net

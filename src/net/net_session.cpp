#include "net/net_session.hpp"
#include "diag/logger.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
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
    has_pending_room_flow_ = false;
    last_recv_flow_seq_ = 0;
    has_pending_doors_ = false;
    has_pending_story_ = false;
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
        case MsgType::RoomFlow:    handle_room_flow(src, payload, plen, now_ms); break;
        case MsgType::Doors:       handle_doors(src, payload, plen, now_ms); break;
        case MsgType::StoryEvent:  handle_story_event(src, payload, plen, now_ms); break;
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
                if (has_host_room_flow_) {
                    send_raw(src, MsgType::RoomFlow, &latest_host_room_flow_, sizeof(latest_host_room_flow_));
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

void NetSession::send_room_flow(const RoomFlowPayload& rf) {
    if (role_ != Role::Host || state_ != ConnectionState::Connected) return;
    {
        std::lock_guard<std::mutex> lk(flow_mtx_);
        latest_host_room_flow_ = rf;
        has_host_room_flow_ = true;
    }
    for (size_t i = 1; i < peers_.size(); ++i) {
        if (peers_[i].occupied) {
            send_raw(peers_[i].ep, MsgType::RoomFlow, &rf, sizeof(rf));
        }
    }
}

bool NetSession::consume_pending_room_flow(RoomFlowPayload& out) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (!has_pending_room_flow_) return false;
    out = pending_room_flow_;
    has_pending_room_flow_ = false;
    return true;
}

void NetSession::handle_room_flow(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (role_ != Role::Client || !(src == host_ep_) || plen < sizeof(RoomFlowPayload)) return;
    RoomFlowPayload rf{};
    std::memcpy(&rf, payload, sizeof(rf));
    peers_[0].last_recv_ms = now_ms;
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (rf.flow_seq > last_recv_flow_seq_ || rf.flow_seq == 0) {
        last_recv_flow_seq_ = rf.flow_seq;
        pending_room_flow_ = rf;
        has_pending_room_flow_ = true;
    }
}

void NetSession::send_doors(const DoorsPayload& dp) {
    if (state_ != ConnectionState::Connected) return;
    if (role_ == Role::Client) {
        send_raw(host_ep_, MsgType::Doors, &dp, sizeof(dp));
    } else if (role_ == Role::Host) {
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::Doors, &dp, sizeof(dp));
            }
        }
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
    if (plen < sizeof(DoorsPayload)) return;
    int idx = find_peer_by_endpoint(src);
    if (idx < 0) return;
    peers_[idx].last_recv_ms = now_ms;
    DoorsPayload dp{};
    std::memcpy(&dp, payload, sizeof(dp));
    if (dp.count > MAX_SYNC_DOORS) dp.count = MAX_SYNC_DOORS;
    {
        std::lock_guard<std::mutex> lk(flow_mtx_);
        pending_doors_ = dp;
        has_pending_doors_ = true;
    }
    if (role_ == Role::Host) {
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (i != static_cast<size_t>(idx) && peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::Doors, &dp, sizeof(dp));
            }
        }
    }
}

void NetSession::send_story_event(const StoryEventPayload& ev) {
    if (state_ != ConnectionState::Connected) return;
    if (role_ == Role::Client) {
        send_raw(host_ep_, MsgType::StoryEvent, &ev, sizeof(ev));
    } else if (role_ == Role::Host) {
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::StoryEvent, &ev, sizeof(ev));
            }
        }
    }
}

bool NetSession::consume_pending_story_event(StoryEventPayload& out) {
    std::lock_guard<std::mutex> lk(flow_mtx_);
    if (!has_pending_story_) return false;
    out = pending_story_;
    has_pending_story_ = false;
    return true;
}

void NetSession::handle_story_event(const Endpoint& src, const uint8_t* payload, size_t plen, uint32_t now_ms) {
    if (plen < sizeof(StoryEventPayload)) return;
    int idx = find_peer_by_endpoint(src);
    if (idx < 0) return;
    peers_[idx].last_recv_ms = now_ms;
    StoryEventPayload ev{};
    std::memcpy(&ev, payload, sizeof(ev));
    {
        std::lock_guard<std::mutex> lk(flow_mtx_);
        pending_story_ = ev;
        has_pending_story_ = true;
    }
    if (role_ == Role::Host) {
        for (size_t i = 1; i < peers_.size(); ++i) {
            if (i != static_cast<size_t>(idx) && peers_[i].occupied) {
                send_raw(peers_[i].ep, MsgType::StoryEvent, &ev, sizeof(ev));
            }
        }
    }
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

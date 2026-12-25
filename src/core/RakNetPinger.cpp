#include "core/RakNetPinger.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace javaui {
namespace {

constexpr uint8_t kRakNetMagic[16] = {
    0x00, 0xFF, 0xFF, 0x00, 0xFE, 0xFE, 0xFE, 0xFE,
    0xFD, 0xFD, 0xFD, 0xFD, 0x12, 0x34, 0x56, 0x78
};

struct WinsockInit {
    WinsockInit() noexcept {
#ifdef _WIN32
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
#endif
    }
};

void ensureWinsock() noexcept {
    static WinsockInit sInit;
    (void)sInit;
}

std::string trimCopy(std::string_view sv) {
    size_t a = 0;
    size_t b = sv.size();
    while (a < b && (sv[a] == ' ' || sv[a] == '\t' || sv[a] == '\r' || sv[a] == '\n')) ++a;
    while (b > a && (sv[b - 1] == ' ' || sv[b - 1] == '\t' || sv[b - 1] == '\r' || sv[b - 1] == '\n')) --b;
    return std::string(sv.substr(a, b - a));
}

void writeBe64(uint8_t* dst, uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        dst[i] = static_cast<uint8_t>((v >> (56 - i * 8)) & 0xFF);
    }
}

// The few places where Winsock and POSIX sockets differ.
#ifdef _WIN32
using SocketLen = int;

void setNonBlocking(SOCKET sock) noexcept {
    u_long on = 1;
    ioctlsocket(sock, FIONBIO, &on);
}
// > 0 readable, 0 timed out, < 0 failed
int waitReadable(SOCKET sock, int timeoutMs) noexcept {
    fd_set readSet;
    FD_ZERO(&readSet);
    FD_SET(sock, &readSet);
    timeval tv{};
    tv.tv_sec  = static_cast<long>(timeoutMs / 1000);
    tv.tv_usec = static_cast<long>((timeoutMs % 1000) * 1000);
    return select(0, &readSet, nullptr, nullptr, &tv);
}
bool lastErrorIsTransient() noexcept {
    int const err = WSAGetLastError();
    return err == WSAEWOULDBLOCK || err == WSAEINTR || err == WSAECONNRESET;
}
#else
using SOCKET    = int;
using SocketLen = socklen_t;
constexpr SOCKET INVALID_SOCKET = -1;

void closesocket(SOCKET sock) noexcept { close(sock); }
void setNonBlocking(SOCKET sock) noexcept { fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK); }
// poll, not select: a game has far more than FD_SETSIZE descriptors open.
int waitReadable(SOCKET sock, int timeoutMs) noexcept {
    pollfd p{sock, POLLIN, 0};
    int const n = poll(&p, 1, timeoutMs);
    return n < 0 && errno == EINTR ? 0 : n;
}
bool lastErrorIsTransient() noexcept {
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == ECONNREFUSED;
}
#endif

struct ResolvedEndpoint {
    sockaddr_storage addr{};
    int              addrLen{0};
    int              family{AF_UNSPEC};
};

std::string stripBrackets(std::string_view host) {
    std::string trimmed = trimCopy(host);
    if (trimmed.size() >= 2 && trimmed.front() == '[' && trimmed.back() == ']') {
        return trimmed.substr(1, trimmed.size() - 2);
    }
    return trimmed;
}

bool tryPingEndpoint(
    ResolvedEndpoint const&      ep,
    uint8_t                      packetId,
    int                          timeoutMs,
    ServerPingResult&            out,
    std::atomic<uint64_t> const* genCounter,
    uint64_t                     expectedGen
) {
    auto isCancelled = [&]() noexcept {
        return genCounter && genCounter->load(std::memory_order_acquire) != expectedGen;
    };
    if (isCancelled()) return false;

    SOCKET sock = socket(ep.family, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) return false;

    setNonBlocking(sock);

    uint8_t packet[33]{};
    packet[0] = packetId; // 0x01 = ID_UNCONNECTED_PING, 0x02 = ID_UNCONNECTED_PING_OPEN_CONNECTIONS
    auto const nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now().time_since_epoch()
    )
                           .count();
    writeBe64(packet + 1, static_cast<uint64_t>(nowMs));
    std::memcpy(packet + 9, kRakNetMagic, sizeof(kRakNetMagic));
    writeBe64(packet + 25, 0x4A61766155493031ULL ^ static_cast<uint64_t>(nowMs));

    auto const t0   = std::chrono::steady_clock::now();
    int const  sent = static_cast<int>(sendto(
        sock,
        reinterpret_cast<char const*>(packet),
        sizeof(packet),
        0,
        reinterpret_cast<sockaddr const*>(&ep.addr),
        static_cast<SocketLen>(ep.addrLen)
    ));
    if (sent != static_cast<int>(sizeof(packet))) {
        closesocket(sock);
        return false;
    }

    auto const deadline = t0 + std::chrono::milliseconds(std::clamp(timeoutMs, 250, 4000));
    bool       ok       = false;
    while (!isCancelled()) {
        auto const now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        auto const remMs  = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        auto const sliceMs = std::min<int64_t>(remMs, 60);

        int const sel = waitReadable(sock, static_cast<int>(sliceMs));
        if (sel == 0) continue;
        if (sel < 0) break;

        char             recvBuf[2048]{};
        sockaddr_storage from{};
        SocketLen        fromLen = sizeof(from);
        int const        n       = static_cast<int>(
            recvfrom(sock, recvBuf, static_cast<int>(sizeof(recvBuf)), 0, reinterpret_cast<sockaddr*>(&from), &fromLen)
        );
        if (n <= 0) {
            if (lastErrorIsTransient()) continue;
            break;
        }

        auto const t1 = std::chrono::steady_clock::now();
        if (n < 35 || static_cast<uint8_t>(recvBuf[0]) != 0x1C) continue;
        if (std::memcmp(recvBuf + 17, kRakNetMagic, sizeof(kRakNetMagic)) != 0) continue;

        uint16_t const strLen = (static_cast<uint16_t>(static_cast<uint8_t>(recvBuf[33])) << 8)
                              | static_cast<uint16_t>(static_cast<uint8_t>(recvBuf[34]));
        if (35 + static_cast<int>(strLen) > n) continue;

        std::string_view payload(recvBuf + 35, strLen);
        if (RakNetPinger::parsePongPayload(payload, out)) {
            out.state     = ServerPingResult::State::Online;
            out.latencyMs = static_cast<int>(
                std::max<int64_t>(1, std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count())
            );
            ok = true;
            break;
        }
    }

    closesocket(sock);
    return ok;
}

} // namespace

int latencyToJavaBars(int latencyMs, bool online) noexcept {
    if (!online || latencyMs < 0) return 0;
    if (latencyMs < 150) return 5;
    if (latencyMs < 300) return 4;
    if (latencyMs < 600) return 3;
    if (latencyMs < 1000) return 2;
    return 1;
}

bool parseHostPort(std::string_view input, std::string& outHost, uint16_t& outPort) {
    std::string trimmed = trimCopy(input);
    if (trimmed.empty()) return false;
    outPort = 19132;
    if (trimmed.front() == '[') {
        auto closeBracket = trimmed.find(']');
        if (closeBracket == std::string::npos) return false;
        outHost = trimCopy(trimmed.substr(1, closeBracket - 1));
        if (closeBracket + 1 < trimmed.size() && trimmed[closeBracket + 1] == ':') {
            std::string portStr = trimmed.substr(closeBracket + 2);
            try {
                int p = std::stoi(portStr);
                if (p >= 1 && p <= 65535) outPort = static_cast<uint16_t>(p);
            } catch (...) {
            }
        }
        return !outHost.empty();
    }
    auto colon = trimmed.rfind(':');
    if (colon != std::string::npos && trimmed.find(':') == colon) {
        std::string portStr = trimmed.substr(colon + 1);
        outHost             = trimCopy(trimmed.substr(0, colon));
        try {
            int p = std::stoi(portStr);
            if (p >= 1 && p <= 65535) outPort = static_cast<uint16_t>(p);
        } catch (...) {
        }
    } else {
        outHost = std::move(trimmed);
    }
    return !outHost.empty();
}

std::vector<SavedServer> parseExternalServersTxt(std::filesystem::path const& path) {
    std::vector<SavedServer> out;
    std::ifstream            f(path);
    if (!f) return out;
    std::string line;
    while (std::getline(f, line)) {
        line = trimCopy(line);
        if (line.empty()) continue;
        // Format: id:name:host:port[:timestamp]
        std::vector<std::string> parts;
        std::stringstream        ss(line);
        std::string              tok;
        while (std::getline(ss, tok, ':')) parts.push_back(tok);
        if (parts.size() < 4) continue;
        SavedServer sv;
        sv.name = trimCopy(parts[1]);
        sv.host = trimCopy(parts[2]);
        try {
            int p = std::stoi(parts[3]);
            if (p >= 1 && p <= 65535) sv.port = static_cast<uint16_t>(p);
        } catch (...) {
            sv.port = 19132;
        }
        if (!sv.host.empty()) {
            if (sv.name.empty()) sv.name = sv.host;
            out.push_back(std::move(sv));
        }
    }
    return out;
}

std::string RakNetPinger::makeKey(std::string const& host, uint16_t port) {
    return host + ":" + std::to_string(port);
}

bool RakNetPinger::parsePongPayload(std::string_view payload, ServerPingResult& out) {
    // MCPE;motd1;protocol;version;online;max;serverUid;motd2;gamemode;...
    // Supports escaped semicolons ("\;") inside MOTD strings.
    std::vector<std::string> parts;
    std::string              cur;
    cur.reserve(payload.size());
    for (size_t i = 0; i < payload.size(); ++i) {
        if (payload[i] == '\\' && i + 1 < payload.size() && payload[i + 1] == ';') {
            cur.push_back(';');
            ++i;
        } else if (payload[i] == ';') {
            parts.push_back(std::move(cur));
            cur.clear();
        } else {
            cur.push_back(payload[i]);
        }
    }
    parts.push_back(std::move(cur));

    if (parts.size() < 6 || (parts[0] != "MCPE" && parts[0] != "MCEE")) return false;
    out.motdLine1   = parts[1];
    out.versionName = parts[3];
    try {
        out.onlinePlayers = std::max(0, std::stoi(parts[4]));
        out.maxPlayers    = std::max(0, std::stoi(parts[5]));
    } catch (...) {
    }
    if (parts.size() >= 8) {
        out.motdLine2 = parts[7];
    }
    return true;
}

RakNetPinger::~RakNetPinger() {
    cancel();
}

void RakNetPinger::cancel() {
    mGeneration.fetch_add(1, std::memory_order_acq_rel);
    if (mWorker.joinable()) {
        mWorker.join();
    }
}

void RakNetPinger::setBedrockStatus(std::string const& host, uint16_t port, ServerPingResult const& result) {
    std::lock_guard lock(mMutex);
    auto const      key = makeKey(host, port);
    auto&           dst = mBedrockResults[key];
    // Preserve richer MOTD/player metadata if an existing Bedrock status already has it and the new one is a connectivity-only probe.
    if (dst.state == ServerPingResult::State::Online && result.state == ServerPingResult::State::Online) {
        if (!result.motdLine1.empty()) dst.motdLine1 = result.motdLine1;
        if (!result.motdLine2.empty()) dst.motdLine2 = result.motdLine2;
        if (!result.versionName.empty()) dst.versionName = result.versionName;
        if (result.onlinePlayers > 0 || result.maxPlayers > 0) {
            dst.onlinePlayers = result.onlinePlayers;
            dst.maxPlayers    = result.maxPlayers;
        }
        if (result.latencyMs >= 0) dst.latencyMs = result.latencyMs;
        return;
    }
    dst = result;
}

void RakNetPinger::clearBedrockStatuses() {
    std::lock_guard lock(mMutex);
    mBedrockResults.clear();
}

ServerPingResult RakNetPinger::getStatus(std::string const& host, uint16_t port) const {
    std::lock_guard lock(mMutex);
    auto const      key = makeKey(host, port);
    auto            it  = mResults.find(key);
    auto            bit = mBedrockResults.find(key);

    bool const hasRaw = (it != mResults.end());
    bool const hasBr  = (bit != mBedrockResults.end());

    // Priority:
    // 1. Raw RakNet Online (has exact measured RTT + MOTD + player counts)
    // 2. Bedrock ServerLocator Online (handles NetherNet HTTPS Probe & RakNet via engine)
    // 3. Pinging / Idle / Offline
    if (hasRaw && it->second.state == ServerPingResult::State::Online) {
        return it->second;
    }
    if (hasBr && bit->second.state == ServerPingResult::State::Online) {
        return bit->second;
    }
    if (hasRaw && it->second.state == ServerPingResult::State::Pinging) {
        return it->second;
    }
    if (hasBr && bit->second.state == ServerPingResult::State::Pinging) {
        return bit->second;
    }
    if (hasRaw) return it->second;
    if (hasBr) return bit->second;
    return {};
}

ServerPingResult RakNetPinger::pingOnce(
    std::string const&           host,
    uint16_t                     port,
    int                          timeoutMs,
    std::atomic<uint64_t> const* genCounter,
    uint64_t                     expectedGen
) {
    ServerPingResult res;
    res.state = ServerPingResult::State::Offline;
    ensureWinsock();

    auto isCancelled = [&]() noexcept {
        return genCounter && genCounter->load(std::memory_order_acquire) != expectedGen;
    };
    if (isCancelled()) return res;

    std::string const queryHost = stripBrackets(host);
    if (queryHost.empty()) return res;

    addrinfo hints{};
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;

    addrinfo*         info    = nullptr;
    std::string const portStr = std::to_string(port);
    if (getaddrinfo(queryHost.c_str(), portStr.c_str(), &hints, &info) != 0 || !info) {
        return res;
    }

    // Order IPv4 candidates first, followed by IPv6 candidates (matching Bedrock/MercuryUI behavior).
    std::vector<ResolvedEndpoint> v4;
    std::vector<ResolvedEndpoint> v6;
    for (addrinfo* rp = info; rp != nullptr; rp = rp->ai_next) {
        if (rp->ai_family != AF_INET && rp->ai_family != AF_INET6) continue;
        if (!rp->ai_addr || rp->ai_addrlen == 0 || rp->ai_addrlen > sizeof(sockaddr_storage)) continue;
        ResolvedEndpoint ep;
        std::memcpy(&ep.addr, rp->ai_addr, rp->ai_addrlen);
        ep.addrLen = static_cast<int>(rp->ai_addrlen);
        ep.family  = rp->ai_family;
        if (rp->ai_family == AF_INET) {
            v4.push_back(ep);
        } else {
            v6.push_back(ep);
        }
    }
    freeaddrinfo(info);

    std::vector<ResolvedEndpoint> endpoints;
    endpoints.reserve(v4.size() + v6.size());
    endpoints.insert(endpoints.end(), v4.begin(), v4.end());
    endpoints.insert(endpoints.end(), v6.begin(), v6.end());

    // Try each resolved endpoint with a retry (0x01 primary + 0x02 fallback) so single UDP drops
    // or proxies requiring ID_UNCONNECTED_PING_OPEN_CONNECTIONS do not report false offline.
    int const perAttemptMs = std::clamp(timeoutMs / 2, 450, 1500);
    for (auto const& ep : endpoints) {
        if (isCancelled()) return res;
        if (tryPingEndpoint(ep, 0x01, perAttemptMs, res, genCounter, expectedGen)) return res;
        if (isCancelled()) return res;
        if (tryPingEndpoint(ep, 0x02, perAttemptMs, res, genCounter, expectedGen)) return res;
    }
    return res;
}

void RakNetPinger::pingAllAsync(std::vector<SavedServer> const& servers) {
    cancel();
    uint64_t const gen = mGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;

    {
        std::lock_guard lock(mMutex);
        for (auto const& sv : servers) {
            auto& st = mResults[makeKey(sv.host, sv.port)];
            st.state = ServerPingResult::State::Pinging;
        }
    }

    auto copy = servers;
    mWorker   = std::thread([this, gen, list = std::move(copy)]() {
        std::vector<std::thread> jobs;
        jobs.reserve(std::min<size_t>(list.size(), 8));
        size_t const maxConcurrent = 6;
        for (size_t i = 0; i < list.size(); i += maxConcurrent) {
            if (mGeneration.load(std::memory_order_acquire) != gen) return;
            jobs.clear();
            size_t const end = std::min(list.size(), i + maxConcurrent);
            for (size_t j = i; j < end; ++j) {
                auto const sv = list[j];
                jobs.emplace_back([this, gen, sv]() {
                    if (mGeneration.load(std::memory_order_acquire) != gen) return;
                    auto r = pingOnce(sv.host, sv.port, 2400, &mGeneration, gen);
                    if (mGeneration.load(std::memory_order_acquire) != gen) return;
                    std::lock_guard lock(mMutex);
                    mResults[makeKey(sv.host, sv.port)] = std::move(r);
                });
            }
            for (auto& t : jobs) {
                if (t.joinable()) t.join();
            }
        }
    });
}

} // namespace javaui

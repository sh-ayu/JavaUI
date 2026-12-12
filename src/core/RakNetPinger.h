#pragma once

#include "core/JavaUIConfig.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace javaui {

struct ServerPingResult {
    enum class State { Idle, Pinging, Online, Offline };
    State       state         = State::Idle;
    int         latencyMs     = -1;
    int         onlinePlayers = 0;
    int         maxPlayers    = 0;
    std::string motdLine1;
    std::string motdLine2;
    std::string versionName;
};

// Maps latency (ms) to Java Edition 5-bar signal quality (0 = offline/error, 1..5 = signal bars).
int latencyToJavaBars(int latencyMs, bool online) noexcept;

// Parses Bedrock external_servers.txt format: index:name:host:port
std::vector<SavedServer> parseExternalServersTxt(std::filesystem::path const& path);

// Parses "host" or "host:port" string into host + port (default 19132).
bool parseHostPort(std::string_view input, std::string& outHost, uint16_t& outPort);

class RakNetPinger {
public:
    RakNetPinger() = default;
    ~RakNetPinger();

    RakNetPinger(RakNetPinger const&)            = delete;
    RakNetPinger& operator=(RakNetPinger const&) = delete;

    void             pingAllAsync(std::vector<SavedServer> const& servers);
    void             setBedrockStatus(std::string const& host, uint16_t port, ServerPingResult const& result);
    void             clearBedrockStatuses();
    ServerPingResult getStatus(std::string const& host, uint16_t port) const;
    void             cancel();

    static std::string makeKey(std::string const& host, uint16_t port);
    static bool        parsePongPayload(std::string_view payload, ServerPingResult& out);

private:
    static ServerPingResult pingOnce(
        std::string const&           host,
        uint16_t                     port,
        int                          timeoutMs,
        std::atomic<uint64_t> const* genCounter  = nullptr,
        uint64_t                     expectedGen = 0
    );

    mutable std::mutex                                mMutex;
    std::unordered_map<std::string, ServerPingResult> mResults;
    std::unordered_map<std::string, ServerPingResult> mBedrockResults;
    std::atomic<uint64_t>                             mGeneration{0};
    std::thread                                       mWorker;
};

} // namespace javaui

#include "JoinProbe.hpp"

#include "Clock.hpp"
#include "Jni.hpp"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace javaui::android {
namespace {

constexpr std::size_t kMaxAnswer = 64 * 1024;

int latencyMs(double since) { return std::max(1, static_cast<int>((now() - since) * 1000.0)); }

bool waitFor(int sock, short events, double until) {
    for (;;) {
        int const left = static_cast<int>((until - now()) * 1000.0);
        if (left <= 0) return false;
        pollfd    p{sock, events, 0};
        int const n = poll(&p, 1, left);
        if (n > 0) return true;
        if (n == 0 || errno != EINTR) return false;
    }
}

struct PlainAnswer {
    bool        reachable = false; // the port takes TCP connections
    std::string response;
    int         latency = -1;
};

// GET /v1/join without TLS: what a server at home answers. A TLS port shows at least that it is there.
PlainAnswer plainGet(std::string const& host, std::uint16_t port) {
    PlainAnswer out;
    std::string bare = host;
    if (bare.size() > 2 && bare.front() == '[' && bare.back() == ']') bare = bare.substr(1, bare.size() - 2);
    addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found   = nullptr;
    if (getaddrinfo(bare.c_str(), std::to_string(port).c_str(), &hints, &found) != 0 || !found) return out;
    addrinfo const* use = found;
    for (auto const* a = found; a; a = a->ai_next) {
        if (a->ai_family == AF_INET) {
            use = a;
            break;
        }
    }
    double const start = now();
    int const    sock  = socket(use->ai_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (sock >= 0) {
        int       error = 0;
        socklen_t size  = sizeof(error);
        out.reachable   = connect(sock, use->ai_addr, use->ai_addrlen) == 0
                       || (errno == EINPROGRESS && waitFor(sock, POLLOUT, start + 1.5)
                           && getsockopt(sock, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0);
        if (out.reachable) {
            std::string const request =
                "GET /v1/join HTTP/1.1\r\nHost: " + host + ":" + std::to_string(port) + "\r\nUser-Agent: JavaUI\r\nConnection: close\r\n\r\n";
            double const until = now() + 2.0;
            if (send(sock, request.data(), request.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(request.size())) {
                char buffer[4096];
                while (out.response.size() < kMaxAnswer && waitFor(sock, POLLIN, until)) {
                    ssize_t const n = recv(sock, buffer, sizeof(buffer), 0);
                    if (n <= 0) break;
                    if (out.latency < 0) out.latency = latencyMs(start);
                    out.response.append(buffer, static_cast<std::size_t>(n));
                }
            }
        }
        close(sock);
    }
    freeaddrinfo(found);
    return out;
}

// The body of a 200 answer, through Android's own HTTPS client.
std::optional<std::string> httpsGet(JavaVM* vm, std::string const& address) {
    Env           env(vm);
    JNIEnv* const e = env.get();
    if (!e || e->PushLocalFrame(16) != JNI_OK) return std::nullopt;
    auto const failed = [e] {
        if (!e->ExceptionCheck()) return false;
        e->ExceptionClear();
        return true;
    };
    std::optional<std::string> out;
    [&] {
        jclass const urlClass    = e->FindClass("java/net/URL");
        jclass const connClass   = urlClass ? e->FindClass("java/net/HttpURLConnection") : nullptr;
        jclass const streamClass = connClass ? e->FindClass("java/io/InputStream") : nullptr;
        if (!streamClass) return;
        jmethodID const newUrl     = e->GetMethodID(urlClass, "<init>", "(Ljava/lang/String;)V");
        jmethodID const open       = newUrl ? e->GetMethodID(urlClass, "openConnection", "()Ljava/net/URLConnection;") : nullptr;
        jmethodID const connectMs  = open ? e->GetMethodID(connClass, "setConnectTimeout", "(I)V") : nullptr;
        jmethodID const readMs     = connectMs ? e->GetMethodID(connClass, "setReadTimeout", "(I)V") : nullptr;
        jmethodID const redirects  = readMs ? e->GetMethodID(connClass, "setInstanceFollowRedirects", "(Z)V") : nullptr;
        jmethodID const property   = redirects ? e->GetMethodID(connClass, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V") : nullptr;
        jmethodID const code       = property ? e->GetMethodID(connClass, "getResponseCode", "()I") : nullptr;
        jmethodID const stream     = code ? e->GetMethodID(connClass, "getInputStream", "()Ljava/io/InputStream;") : nullptr;
        jmethodID const disconnect = stream ? e->GetMethodID(connClass, "disconnect", "()V") : nullptr;
        jmethodID const read       = disconnect ? e->GetMethodID(streamClass, "read", "([B)I") : nullptr;
        if (!read) return;
        jstring const text = e->NewStringUTF(address.c_str());
        jobject const url  = text ? e->NewObject(urlClass, newUrl, text) : nullptr;
        if (failed() || !url) return;
        jobject const conn = e->CallObjectMethod(url, open);
        if (failed() || !conn) return;
        e->CallVoidMethod(conn, connectMs, jint{3000});
        e->CallVoidMethod(conn, readMs, jint{3000});
        e->CallVoidMethod(conn, redirects, jboolean{JNI_FALSE});
        jstring const agentKey = e->NewStringUTF("User-Agent"); // Android's default one names the phone
        jstring const agent    = agentKey ? e->NewStringUTF("JavaUI") : nullptr;
        if (failed() || !agent) return;
        e->CallVoidMethod(conn, property, agentKey, agent);
        if (failed()) return;
        jint const status = e->CallIntMethod(conn, code);
        if (!failed() && status == 200) {
            jobject const    in     = e->CallObjectMethod(conn, stream);
            jbyteArray const buffer = !failed() && in ? e->NewByteArray(4096) : nullptr;
            std::string      body;
            while (buffer && body.size() < kMaxAnswer) {
                jint const n = e->CallIntMethod(in, read, buffer);
                if (failed() || n <= 0) break;
                auto const at = body.size();
                body.resize(at + static_cast<std::size_t>(n));
                e->GetByteArrayRegion(buffer, 0, n, reinterpret_cast<jbyte*>(body.data() + at));
            }
            out = std::move(body);
        }
        e->CallVoidMethod(conn, disconnect);
        failed();
    }();
    failed();
    e->PopLocalFrame(nullptr);
    return out;
}

std::optional<ServerPingResult> httpsStatus(JavaVM* vm, std::string const& host, std::uint16_t port) {
    double const start = now();
    auto const   body  = httpsGet(vm, "https://" + host + ":" + std::to_string(port) + "/v1/join");
    auto         r     = body ? parseJoinInfo(*body) : std::nullopt;
    if (r) r->latencyMs = latencyMs(start);
    return r;
}

} // namespace

JoinProbe probeServer(JavaVM* vm, std::string const& host, std::uint16_t port) {
    bool const                      named = isHostName(host);
    std::optional<ServerPingResult> onHttps;
    std::thread                     https;
    if (named && port != kHttpsPort) https = std::thread([&] { onHttps = httpsStatus(vm, host, kHttpsPort); });

    JoinProbe  out;
    auto const plain = plainGet(host, port);
    if (auto const body = httpOkBody(plain.response)) {
        out.status = parseJoinInfo(*body);
        if (out.status) out.status->latencyMs = plain.latency;
    }
    if (!out.status && plain.reachable && named) out.status = httpsStatus(vm, host, port);
    if (https.joinable()) https.join();

    out.port = chooseJoinPort(port, plain.reachable, onHttps.has_value());
    if (!out.status) out.status = std::move(onHttps);
    return out;
}

} // namespace javaui::android

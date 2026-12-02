// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
#include "DiscordIpc.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

#if defined (_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <cerrno>
 #include <fcntl.h>
 #include <poll.h>
 #include <sys/socket.h>
 #include <sys/un.h>
 #include <unistd.h>
#endif

namespace nx
{

namespace
{
    std::string frame (int op, const std::string& json)
    {
        std::string f (8, '\0');
        const uint32_t h[2] = { (uint32_t) op, (uint32_t) json.size() };
        for (int i = 0; i < 2; ++i)
            for (int b = 0; b < 4; ++b) f[(size_t) (i * 4 + b)] = (char) ((h[i] >> (8 * b)) & 0xff);    // little endian on every system
        return f + json;
    }

    uint32_t le32 (const std::string& s, size_t at)
    {
        uint32_t v = 0;
        for (int b = 3; b >= 0; --b) v = (v << 8) | (uint8_t) s[at + (size_t) b];
        return v;
    }

    /** A whole frame at the front of buf: removed into op / json. */
    bool takeFrame (std::string& buf, int& op, std::string& json)
    {
        if (buf.size() < 8) return false;
        const uint32_t len = le32 (buf, 4);
        if (len > (1u << 20)) { buf.clear(); op = -1; return true; }          // garbage: drop it
        if (buf.size() < 8 + (size_t) len) return false;
        op = (int) le32 (buf, 0);
        json = buf.substr (8, len);
        buf.erase (0, 8 + (size_t) len);
        return true;
    }

    int64_t nowMs()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    const char* readyFrame = R"({"cmd":"DISPATCH","evt":"READY","data":{"v":1,"user":{"id":"1","username":"test"}},"nonce":null})";
}

//==============================================================================
#if defined (_WIN32)

struct DiscordIpc::Native { HANDLE h = INVALID_HANDLE_VALUE; };

DiscordIpc::DiscordIpc() : native (std::make_unique<Native>()) {}
DiscordIpc::~DiscordIpc() { close(); }
bool DiscordIpc::isConnected() const noexcept { return native->h != INVALID_HANDLE_VALUE; }
int DiscordIpc::processId() { return (int) GetCurrentProcessId(); }

bool DiscordIpc::connect (const std::vector<std::string>& paths)
{
    close();
    for (auto& p : paths)
    {
        HANDLE h = CreateFileA (p.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) { native->h = h; inbox.clear(); return true; }
    }
    return false;
}

bool DiscordIpc::send (int op, const std::string& json)
{
    if (! isConnected()) return false;
    const auto f = frame (op, json);
    DWORD written = 0;
    if (! WriteFile (native->h, f.data(), (DWORD) f.size(), &written, nullptr) || written != (DWORD) f.size()) { close(); return false; }
    return true;
}

int DiscordIpc::read (int& op, std::string& json, int timeoutMs)
{
    const auto until = nowMs() + timeoutMs;
    for (;;)
    {
        if (takeFrame (inbox, op, json)) return op < 0 ? 0 : 1;
        if (! isConnected()) return -1;
        DWORD avail = 0;
        if (! PeekNamedPipe (native->h, nullptr, 0, nullptr, &avail, nullptr)) { close(); return -1; }
        if (avail > 0)
        {
            std::string chunk (avail, '\0');
            DWORD got = 0;
            if (! ReadFile (native->h, chunk.data(), avail, &got, nullptr)) { close(); return -1; }
            inbox.append (chunk.data(), got);
            continue;
        }
        if (nowMs() >= until) return 0;
        Sleep (5);
    }
}

void DiscordIpc::close()
{
    if (native->h != INVALID_HANDLE_VALUE) CloseHandle (native->h);
    native->h = INVALID_HANDLE_VALUE;
    inbox.clear();
}

std::vector<std::string> DiscordIpc::defaultPaths()
{
    std::vector<std::string> out;
    for (int i = 0; i < 10; ++i) out.push_back ("\\\\?\\pipe\\discord-ipc-" + std::to_string (i));
    return out;
}

//==============================================================================
struct LocalIpcServer::Impl
{
    std::string path;
    bool replyReady = true;
    std::thread th;
    std::atomic<bool> running { false }, drop { false };
    std::atomic<int> conns { 0 };
    mutable std::mutex m;
    HANDLE pipe = INVALID_HANDLE_VALUE;
    std::vector<std::pair<int, std::string>> frames;

    bool io (bool write, void* data, DWORD n, DWORD& done)
    {
        OVERLAPPED ov {};
        ov.hEvent = CreateEventA (nullptr, TRUE, FALSE, nullptr);
        const BOOL ok = write ? WriteFile (pipe, data, n, &done, &ov) : ReadFile (pipe, data, n, &done, &ov);
        bool result = ok != FALSE;
        if (! ok && GetLastError() == ERROR_IO_PENDING) result = GetOverlappedResult (pipe, &ov, &done, TRUE) != FALSE;
        CloseHandle (ov.hEvent);
        return result;
    }

    void loop()
    {
        auto name = path;
        if (name.rfind ("\\\\?\\", 0) == 0) name = "\\\\.\\" + name.substr (4);
        while (running)
        {
            HANDLE h = CreateNamedPipeA (name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                                         1, 65536, 65536, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE) { Sleep (20); continue; }
            OVERLAPPED ov {};
            ov.hEvent = CreateEventA (nullptr, TRUE, FALSE, nullptr);
            bool connected = ConnectNamedPipe (h, &ov) != FALSE;
            if (! connected)
            {
                const DWORD e = GetLastError();
                if (e == ERROR_PIPE_CONNECTED) connected = true;
                else if (e == ERROR_IO_PENDING)
                    while (running && ! connected)
                        if (WaitForSingleObject (ov.hEvent, 50) == WAIT_OBJECT_0) { DWORD x = 0; connected = GetOverlappedResult (h, &ov, &x, FALSE) != FALSE; break; }
            }
            if (! connected) { CancelIo (h); CloseHandle (ov.hEvent); CloseHandle (h); continue; }
            CloseHandle (ov.hEvent);
            { std::lock_guard<std::mutex> l (m); pipe = h; }
            ++conns;
            drop = false;
            std::string inbox;
            while (running && ! drop)
            {
                DWORD avail = 0;
                if (! PeekNamedPipe (h, nullptr, 0, nullptr, &avail, nullptr)) break;
                if (avail == 0) { Sleep (5); continue; }
                std::string chunk (avail, '\0');
                DWORD got = 0;
                { std::lock_guard<std::mutex> l (m); if (! io (false, chunk.data(), avail, got)) break; }
                inbox.append (chunk.data(), got);
                int op = 0;
                std::string json;
                while (takeFrame (inbox, op, json))
                {
                    { std::lock_guard<std::mutex> l (m); frames.push_back ({ op, json }); }
                    if (op == DiscordIpc::Handshake && replyReady) send (DiscordIpc::Frame, readyFrame);
                }
            }
            { std::lock_guard<std::mutex> l (m); pipe = INVALID_HANDLE_VALUE; }
            DisconnectNamedPipe (h);
            CloseHandle (h);
        }
    }

    bool send (int op, const std::string& json)
    {
        std::lock_guard<std::mutex> l (m);
        if (pipe == INVALID_HANDLE_VALUE) return false;
        auto f = frame (op, json);
        DWORD done = 0;
        return io (true, f.data(), (DWORD) f.size(), done);
    }
};

bool LocalIpcServer::start()
{
    impl->running = true;
    impl->th = std::thread ([this] { impl->loop(); });
    return true;
}

void LocalIpcServer::stop()
{
    if (! impl->running.exchange (false)) return;
    if (impl->th.joinable()) impl->th.join();
}

void LocalIpcServer::dropClient() { impl->drop = true; }

#else
//==============================================================================
struct DiscordIpc::Native { int fd = -1; };

DiscordIpc::DiscordIpc() : native (std::make_unique<Native>()) {}
DiscordIpc::~DiscordIpc() { close(); }
bool DiscordIpc::isConnected() const noexcept { return native->fd >= 0; }
int DiscordIpc::processId() { return (int) ::getpid(); }

namespace
{
    int connectUnix (const std::string& p)
    {
        sockaddr_un addr {};
        if (p.size() >= sizeof (addr.sun_path)) return -1;
        const int fd = ::socket (AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        ::fcntl (fd, F_SETFD, FD_CLOEXEC);
       #ifdef SO_NOSIGPIPE
        const int one = 1;
        ::setsockopt (fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof (one));
       #endif
        addr.sun_family = AF_UNIX;
        std::memcpy (addr.sun_path, p.c_str(), p.size() + 1);
        if (::connect (fd, (sockaddr*) &addr, sizeof (addr)) != 0) { ::close (fd); return -1; }
        ::fcntl (fd, F_SETFL, ::fcntl (fd, F_GETFL, 0) | O_NONBLOCK);
        return fd;
    }

    bool writeAll (int fd, const std::string& data, int timeoutMs)
    {
       #ifdef MSG_NOSIGNAL
        const int flags = MSG_NOSIGNAL;
       #else
        const int flags = 0;
       #endif
        size_t off = 0;
        const auto until = nowMs() + timeoutMs;
        while (off < data.size())
        {
            const auto n = ::send (fd, data.data() + off, data.size() - off, flags);
            if (n > 0) { off += (size_t) n; continue; }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) && nowMs() < until)
            {
                pollfd p { fd, POLLOUT, 0 };
                ::poll (&p, 1, 20);
                continue;
            }
            return false;
        }
        return true;
    }

    /** 1: bytes appended; 0: nothing within timeout; -1: closed / error. */
    int readSome (int fd, std::string& buf, int timeoutMs)
    {
        pollfd p { fd, POLLIN, 0 };
        const int r = ::poll (&p, 1, timeoutMs);
        if (r == 0) return 0;
        if (r < 0) return errno == EINTR ? 0 : -1;
        if ((p.revents & (POLLERR | POLLNVAL)) != 0) return -1;
        char chunk[4096];
        const auto n = ::recv (fd, chunk, sizeof (chunk), 0);
        if (n > 0) { buf.append (chunk, (size_t) n); return 1; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
        return -1;
    }
}

bool DiscordIpc::connect (const std::vector<std::string>& paths)
{
    close();
    for (auto& p : paths)
        if (const int fd = connectUnix (p); fd >= 0) { native->fd = fd; inbox.clear(); return true; }
    return false;
}

bool DiscordIpc::send (int op, const std::string& json)
{
    if (! isConnected()) return false;
    if (! writeAll (native->fd, frame (op, json), 500)) { close(); return false; }
    return true;
}

int DiscordIpc::read (int& op, std::string& json, int timeoutMs)
{
    const auto until = nowMs() + timeoutMs;
    for (;;)
    {
        if (takeFrame (inbox, op, json)) return op < 0 ? 0 : 1;
        if (! isConnected()) return -1;
        const int r = readSome (native->fd, inbox, (int) std::max<int64_t> (0, until - nowMs()));
        if (r < 0) { close(); return -1; }
        if (r == 0 && nowMs() >= until) return 0;
    }
}

void DiscordIpc::close()
{
    if (native->fd >= 0) ::close (native->fd);
    native->fd = -1;
    inbox.clear();
}

std::vector<std::string> DiscordIpc::defaultPaths()
{
    std::vector<std::string> dirs;
    for (const char* env : { "XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP" })
        if (const char* v = std::getenv (env); v != nullptr && *v != '\0') dirs.push_back (v);
    dirs.push_back ("/tmp");
    std::vector<std::string> bases;
    for (auto d : dirs)
    {
        while (d.size() > 1 && d.back() == '/') d.pop_back();
        bases.push_back (d);
        bases.push_back (d + "/app/com.discordapp.Discord");     // Flatpak
        bases.push_back (d + "/snap.discord");                    // Snap
    }
    std::vector<std::string> out;
    for (int i = 0; i < 10; ++i)
        for (auto& b : bases) out.push_back (b + "/discord-ipc-" + std::to_string (i));
    return out;
}

//==============================================================================
struct LocalIpcServer::Impl
{
    std::string path;
    bool replyReady = true;
    std::thread th;
    std::atomic<bool> running { false }, drop { false };
    std::atomic<int> conns { 0 };
    mutable std::mutex m;
    int listenFd = -1, client = -1;
    std::vector<std::pair<int, std::string>> frames;

    void loop()
    {
        std::string inbox;
        while (running)
        {
            int c;
            { std::lock_guard<std::mutex> l (m); c = client; }
            if (c < 0)
            {
                pollfd p { listenFd, POLLIN, 0 };
                if (::poll (&p, 1, 50) > 0)
                    if (const int fd = ::accept (listenFd, nullptr, nullptr); fd >= 0)
                    {
                        ::fcntl (fd, F_SETFL, ::fcntl (fd, F_GETFL, 0) | O_NONBLOCK);
                        std::lock_guard<std::mutex> l (m);
                        client = fd;
                        inbox.clear();
                        ++conns;
                    }
                continue;
            }
            if (drop.exchange (false)) { closeClient(); continue; }
            if (readSome (c, inbox, 50) < 0) { closeClient(); continue; }
            int op = 0;
            std::string json;
            while (takeFrame (inbox, op, json))
            {
                { std::lock_guard<std::mutex> l (m); frames.push_back ({ op, json }); }
                if (op == DiscordIpc::Handshake && replyReady) send (DiscordIpc::Frame, readyFrame);
            }
        }
        closeClient();
    }

    void closeClient()
    {
        std::lock_guard<std::mutex> l (m);
        if (client >= 0) ::close (client);
        client = -1;
    }

    bool send (int op, const std::string& json)
    {
        std::lock_guard<std::mutex> l (m);
        return client >= 0 && writeAll (client, frame (op, json), 500);
    }
};

bool LocalIpcServer::start()
{
    sockaddr_un addr {};
    if (impl->path.size() >= sizeof (addr.sun_path)) return false;
    ::unlink (impl->path.c_str());
    impl->listenFd = ::socket (AF_UNIX, SOCK_STREAM, 0);
    if (impl->listenFd < 0) return false;
    addr.sun_family = AF_UNIX;
    std::memcpy (addr.sun_path, impl->path.c_str(), impl->path.size() + 1);
    if (::bind (impl->listenFd, (sockaddr*) &addr, sizeof (addr)) != 0 || ::listen (impl->listenFd, 4) != 0)
    {
        ::close (impl->listenFd);
        impl->listenFd = -1;
        return false;
    }
    impl->running = true;
    impl->th = std::thread ([this] { impl->loop(); });
    return true;
}

void LocalIpcServer::stop()
{
    if (! impl->running.exchange (false)) return;
    if (impl->th.joinable()) impl->th.join();
    if (impl->listenFd >= 0) ::close (impl->listenFd);
    impl->listenFd = -1;
    ::unlink (impl->path.c_str());
}

void LocalIpcServer::dropClient() { impl->drop = true; }

#endif

//==============================================================================
LocalIpcServer::LocalIpcServer (std::string path, bool replyReady) : impl (std::make_unique<Impl>())
{
    impl->path = std::move (path);
    impl->replyReady = replyReady;
}

LocalIpcServer::~LocalIpcServer() { stop(); }
int LocalIpcServer::connections() const { return impl->conns.load(); }
bool LocalIpcServer::sendToClient (int op, const std::string& json) { return impl->send (op, json); }

std::vector<std::pair<int, std::string>> LocalIpcServer::frames() const
{
    std::lock_guard<std::mutex> l (impl->m);
    return impl->frames;
}

void LocalIpcServer::clearFrames()
{
    std::lock_guard<std::mutex> l (impl->m);
    impl->frames.clear();
}

} // namespace nx

// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Discord local IPC transport: the desktop client listens on discord-ipc-0..9, a Unix socket (macOS / Linux, in
// $XDG_RUNTIME_DIR, $TMPDIR, /tmp, and the Flatpak / Snap folders) or a named pipe (Windows, \\?\pipe\discord-ipc-N).
// Frames: op (uint32 LE), length (uint32 LE), JSON. No JUCE here (windows.h stays out of the JUCE headers), no SDK, no
// network: a local socket only. Reads never block longer than the timeout given; used by the integrations thread only.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nx
{

class DiscordIpc
{
public:
    enum Op { Handshake = 0, Frame = 1, Close = 2, Ping = 3, Pong = 4 };

    DiscordIpc();
    ~DiscordIpc();

    /** Tries each path in order; true once one accepts. */
    bool connect (const std::vector<std::string>& paths);
    bool isConnected() const noexcept;
    bool send (int op, const std::string& json);
    /** 1: a frame was read into op / json; 0: none within timeoutMs; -1: the connection is gone (closed here). */
    int read (int& op, std::string& json, int timeoutMs);
    void close();

    /** discord-ipc-0..9 in the usual places of this system. */
    static std::vector<std::string> defaultPaths();
    static int processId();

    struct Native;

private:
    std::unique_ptr<Native> native;
    std::string inbox;
};

/** Tests only: a fake Discord client listening on one path (Unix socket or named pipe), one connection at a time.
    Records every frame, answers the handshake with a READY dispatch (unless told not to), can send frames. */
class LocalIpcServer
{
public:
    explicit LocalIpcServer (std::string path, bool replyReady = true);
    ~LocalIpcServer();
    bool start();
    void stop();
    int connections() const;
    std::vector<std::pair<int, std::string>> frames() const;
    void clearFrames();
    /** Sends a frame to the connected client; false when none. */
    bool sendToClient (int op, const std::string& json);
    /** Closes the current connection (Discord quitting). */
    void dropClient();

    struct Impl;

private:
    std::unique_ptr<Impl> impl;
};

} // namespace nx

// Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
// Discord Rich Presence: what Aura plays, shown as a "Listening" activity (type 2) through the local Discord IPC.
// - DiscordClient runs on the integrations thread only (connect, handshake, SET_ACTIVITY, pings, reconnect every 15 s
//   while Discord is not running). The UI thread only hands it a snapshot (Integrations::update).
// - Updates are coalesced (at most one every 2 s, Discord allows about 5 per 20 s) and only sent on a real change: a new
//   text, play / pause, or a seek that moves the timestamps by more than 2 s.
// - Artwork: Discord needs a public HTTPS URL. Off by default (privacy). On: Cover Art Archive from the file's
//   MusicBrainz album id (no lookup), else the iTunes Search API (public, no key); cached in memory and on disk
//   (misses kept 7 days). No URL: the "aura" asset (the logo).
#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <map>
#include "DiscordIpc.h"
#include "HttpTransport.h"

namespace nx
{

struct TrackInfo;

struct DiscordConfig
{
    bool enabled = false;
    juce::String clientId;                       // Discord application (Client ID): built in, or accounts.json › discord › client_id
    juce::String details = "{title}", state = "{artist}";
    juce::String timestamps = "remaining";       // remaining | elapsed | hidden
    bool showAlbum = true, onlineCovers = false;

    static DiscordConfig fromVar (const juce::var& v);   // settings.json › "discord"
    bool operator== (const DiscordConfig&) const = default;
};

struct PresenceInfo
{
    bool hasTrack = false, playing = false;
    juce::String title, artist, album, format, dac;
    juce::String localFile;                      // local audio file (its MusicBrainz album id, read on the integrations thread)
    juce::String albumArtist;
    int trackNumber = 0;
    int serial = 0;                              // + 1 at each engine track change (a new playback, for scrobbling)
    double duration = 0.0, position = 0.0;       // seconds
    bool operator== (const PresenceInfo&) const = default;
};

/** "FLAC 24/192", "DSD256", "WAV 24/352,8", "MP3". */
juce::String presenceFormat (const TrackInfo& t);
/** {title} {artist} {album} {format} {dac} replaced; trimmed; at most 128 characters (Discord's limit). */
juce::String expandPresenceTemplate (const juce::String& pattern, const PresenceInfo& info);
/** The SET_ACTIVITY "activity" object; void when there is nothing playing (the activity is cleared). */
juce::var buildPresenceActivity (const DiscordConfig& cfg, const PresenceInfo& info, const juce::String& coverUrl, juce::int64 nowMs);

/** Public artwork URL for Discord. Blocking (integrations thread). */
class CoverFinder
{
public:
    explicit CoverFinder (juce::File cacheFile);
    /** "" when none; the miss is remembered for 7 days. */
    juce::String find (const juce::String& artist, const juce::String& album, const juce::String& musicBrainzAlbumId, juce::int64 nowMs);
    static juce::String coverArtArchiveUrl (const juce::String& musicBrainzAlbumId);
    HttpTransport transport = defaultHttpTransport();
    int requests = 0;                            // tests

private:
    void load();
    void save() const;
    juce::File file;
    struct Entry { juce::String url; juce::int64 when = 0; };
    std::map<juce::String, Entry> cache;
    bool loaded = false;
};

class DiscordClient
{
public:
    explicit DiscordClient (juce::File coverCache) : covers (std::move (coverCache)) {}

    /** Integrations thread: connects / sends / answers pings as needed. */
    void tick (const DiscordConfig& cfg, const PresenceInfo& info, juce::int64 nowMs);
    void disconnect();
    bool isConnected() const noexcept { return ipc.isConnected(); }
    bool isReady() const noexcept { return ready; }

    /** Settings: "Connecté à Discord", "Discord n'est pas lancé"... */
    juce::String statusText() const;

    // tests
    std::vector<std::string> paths = DiscordIpc::defaultPaths();
    int reconnectMs = 15000, minSendMs = 2000;
    CoverFinder covers;

private:
    void send (const juce::var& activity, juce::int64 nowMs);
    juce::String coverFor (const DiscordConfig& cfg, const PresenceInfo& info, juce::int64 nowMs);

    DiscordIpc ipc;
    bool ready = false, everConnected = false;
    juce::int64 lastAttempt = -1000000, handshakeAt = 0, lastSend = -1000000;
    juce::String connectedId, lastKey, coverKey, coverUrl, rejected;
    juce::int64 lastStart = 0, lastEnd = 0;
    bool sentSomething = false;
    int nonce = 0;
    std::atomic<int> status { 0 };               // 0 off, 1 searching, 2 handshake, 3 ready, 4 rejected (bad Client ID)
};

} // namespace nx

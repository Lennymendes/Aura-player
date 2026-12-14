// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Remote files read by HTTP Range requests (Google Drive), cached on disk block by block.
//
// StreamCache: one folder of cached files (<key>.bin + <key>.map: the blocks present), bounded in bytes; the files used
// least recently go first, never one that is open (a track playing or preloaded for gapless is pinned while a
// CachedFile of it exists).
// RangeStream: a juce::InputStream for the decoder thread over a CachedFile. Its own thread fetches the missing blocks
// from the current position onwards (read-ahead); a read waits only for its own blocks; a seek far away cancels the
// request in flight and starts again at the new offset. 200 (whole body) and 206 (partial) answers are both handled;
// errors are retried with a growing pause (429 / 403 rate limits, 5xx, network), a 401 asks the owner for a new token
// once. The audio thread never sees any of this: the engine reads the stream on its decoder thread.
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace nx
{

class StreamCache;

/** One remote file in the cache: its size, the blocks present, their bytes. Thread-safe. */
class CachedFile
{
public:
    static constexpr juce::int64 blockSize = 1 << 20;
    ~CachedFile();

    const juce::String& getKey() const noexcept { return key; }
    juce::int64 getSize() const noexcept { return size; }
    int numBlocks() const noexcept { return (int) ((size + blockSize - 1) / blockSize); }
    bool hasBlock (int b) const;
    /** Every block of [offset, offset + length) present. */
    bool hasRange (juce::int64 offset, juce::int64 length) const;
    /** The first missing block at or after `from` (numBlocks() if none). */
    int firstMissing (int from) const;
    /** Writes block b (its whole length; the last one may be shorter). */
    bool writeBlock (int b, const void* data, size_t bytes);
    /** Reads bytes already present. False if any of them is missing. */
    bool read (juce::int64 offset, void* dest, int bytes);
    juce::int64 bytesPresent() const;

private:
    friend class StreamCache;
    CachedFile (StreamCache& owner, juce::String key, juce::File data, juce::int64 size);
    void saveMap() const;

    StreamCache& cache;
    juce::String key;
    juce::File data;
    juce::int64 size;
    mutable std::mutex lock;
    std::vector<uint8_t> present;
    std::unique_ptr<juce::FileOutputStream> writer;
    std::unique_ptr<juce::FileInputStream> reader;
    int writesSinceSave = 0;
};

class StreamCache
{
public:
    StreamCache (juce::File folder, juce::int64 maxBytes);

    /** The cached file of `key` (a remote file id) of `size` bytes, created empty if needed; pinned while held.
        A cached file of another size (the remote file changed) is started again. */
    std::shared_ptr<CachedFile> acquire (const juce::String& key, juce::int64 size);
    void setMaxBytes (juce::int64 bytes);
    juce::int64 getMaxBytes() const noexcept { return maxBytes.load(); }
    /** Bytes of every cached file on disk. */
    juce::int64 usedBytes() const;
    /** Removes the least recently used files until the cache fits, never a pinned one. */
    void evict();
    /** Removes every file that is not pinned ("Vider le cache"). */
    void clear();
    bool isPinned (const juce::String& key) const;
    juce::File getFolder() const { return folder; }

private:
    friend class CachedFile;
    void released (const juce::String& key);
    juce::File dataFile (const juce::String& key) const;

    juce::File folder;
    std::atomic<juce::int64> maxBytes;
    mutable std::mutex lock;
    std::map<juce::String, std::weak_ptr<CachedFile>> open;
};

/** Fetches [offset, offset + length) of the remote file; calls sink with the bytes as they arrive (the body is
    already cut to the asked range: a server that ignores Range and sends the whole file is handled); sink returns false
    to cancel. Returns the HTTP status (0: no connection). Runs on the stream's thread. */
using RangeFetcher = std::function<int (juce::int64 offset, juce::int64 length, const std::function<bool (const void*, size_t)>& sink)>;

/** A RangeFetcher over a URL with headers made at each request (a token that changed is used at once). */
RangeFetcher httpRangeFetcher (juce::URL url, std::function<juce::String()> headers, int timeoutMs = 20000);
/** Ends at once the httpRangeFetcher request running on that thread (a stream closing must not wait for the network). */
void cancelHttpRangeFetch (std::thread::id thread);

class RangeStream : public juce::InputStream
{
public:
    struct Options
    {
        juce::int64 readAheadBytes = 48 << 20;          // kept ahead of the read position
        std::function<bool()> onUnauthorized;          // 401: get a new token (true = try again)
        std::vector<int> retryMs { 500, 1000, 2000, 4000, 8000, 16000 };
        int readTimeoutMs = 30000;                     // a read gives up (and the decoder reports it) after this
        std::function<void (const juce::String&)> logger;   // the stream's life (requests, waits, seeks, errors), if wanted
        juce::String threadName = "Aura flux reseau";  // the fetching thread's name (stackshots, debuggers)
    };

    RangeStream (std::shared_ptr<CachedFile> file, RangeFetcher fetch, Options options);
    RangeStream (std::shared_ptr<CachedFile> file, RangeFetcher fetch) : RangeStream (std::move (file), std::move (fetch), Options {}) {}
    ~RangeStream() override;

    juce::int64 getTotalLength() override { return file->getSize(); }
    /** Also true once a read gave up (network error, time-out, the reader thread asked to stop): a decoder looping on
        empty reads stops there. A seek clears it. */
    bool isExhausted() override { return position >= file->getSize() || aborted.load(); }
    int read (void* dest, int numBytes) override;
    juce::int64 getPosition() override { return position.load(); }
    bool setPosition (juce::int64 pos) override;

    /** Waits (up to timeoutMs) until [offset, offset + length) is in the cache: a preload, or the tags of a file. */
    bool fetchRange (juce::int64 offset, juce::int64 length, int timeoutMs);
    juce::String getError() const;
    int getRequestCount() const noexcept { return requests.load(); }

private:
    void run();
    bool fetchRun (int firstBlock, int lastBlock);
    bool stillWanted (int block, juce::int64 offset, juce::int64 length) const;
    void log (const juce::String& line) const;

    std::shared_ptr<CachedFile> file;
    RangeFetcher fetch;
    Options options;
    std::atomic<juce::int64> position { 0 };
    std::atomic<juce::int64> want { 0 }, wantEnd { 0 };   // what is needed now: [want, wantEnd) then the read-ahead
    std::atomic<bool> quit { false }, failed { false }, aborted { false };
    std::atomic<int> requests { 0 };
    std::mutex readerLock, wakeLock;                     // each waits on its own (see the .cpp)
    std::condition_variable wake, progress;
    mutable std::mutex errorLock;
    juce::String error;
    std::thread worker;
};

} // namespace nx

// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "RangeStream.h"
#include "../Core/AudioLog.h"
#include <algorithm>

namespace nx
{

//==============================================================================
CachedFile::CachedFile (StreamCache& owner, juce::String k, juce::File d, juce::int64 s)
    : cache (owner), key (std::move (k)), data (std::move (d)), size (s)
{
    present.assign ((size_t) numBlocks(), 0);
    // the blocks already fetched in an earlier session: <key>.map = the size (8 bytes) then one byte per block
    juce::MemoryBlock map;
    const auto mapFile = data.withFileExtension ("map");
    if (data.existsAsFile() && mapFile.loadFileAsData (map) && map.getSize() == 8 + present.size()
        && (juce::int64) juce::ByteOrder::littleEndianInt64 (map.getData()) == size)
        std::memcpy (present.data(), static_cast<const char*> (map.getData()) + 8, present.size());
    else
    {
        data.deleteFile();                                          // another size: the remote file changed
        mapFile.deleteFile();
    }
}

CachedFile::~CachedFile()
{
    {
        std::lock_guard<std::mutex> l (lock);
        reader.reset();
        writer.reset();
        saveMap();
    }
    cache.released (key);
}

void CachedFile::saveMap() const
{
    juce::MemoryOutputStream out;
    out.writeInt64 (size);
    out.write (present.data(), present.size());
    data.withFileExtension ("map").replaceWithData (out.getData(), out.getDataSize());
}

bool CachedFile::hasBlock (int b) const
{
    std::lock_guard<std::mutex> l (lock);
    return b >= 0 && b < (int) present.size() && present[(size_t) b] != 0;
}

bool CachedFile::hasRange (juce::int64 offset, juce::int64 length) const
{
    if (length <= 0) return true;
    const int first = (int) (offset / blockSize), last = (int) ((std::min (offset + length, size) - 1) / blockSize);
    std::lock_guard<std::mutex> l (lock);
    for (int b = first; b <= last; ++b)
        if (b < 0 || b >= (int) present.size() || present[(size_t) b] == 0) return false;
    return true;
}

int CachedFile::firstMissing (int from) const
{
    std::lock_guard<std::mutex> l (lock);
    for (int b = std::max (0, from); b < (int) present.size(); ++b)
        if (present[(size_t) b] == 0) return b;
    return (int) present.size();
}

juce::int64 CachedFile::bytesPresent() const
{
    std::lock_guard<std::mutex> l (lock);
    juce::int64 n = 0;
    for (size_t b = 0; b < present.size(); ++b)
        if (present[b]) n += std::min (blockSize, size - (juce::int64) b * blockSize);
    return n;
}

bool CachedFile::writeBlock (int b, const void* bytes, size_t n)
{
    std::lock_guard<std::mutex> l (lock);
    if (b < 0 || b >= (int) present.size()) return false;
    if (writer == nullptr)
    {
        data.getParentDirectory().createDirectory();
        writer = std::make_unique<juce::FileOutputStream> (data);
        if (! writer->openedOk()) { writer.reset(); return false; }
    }
    if (! writer->setPosition ((juce::int64) b * blockSize) || ! writer->write (bytes, n)) return false;
    writer->flush();
    present[(size_t) b] = 1;
    if (++writesSinceSave >= 8) { writesSinceSave = 0; saveMap(); }
    return true;
}

bool CachedFile::read (juce::int64 offset, void* dest, int bytes)
{
    if (! hasRange (offset, bytes)) return false;
    std::lock_guard<std::mutex> l (lock);
    if (reader == nullptr)
    {
        reader = std::make_unique<juce::FileInputStream> (data);
        if (! reader->openedOk()) { reader.reset(); return false; }
    }
    return reader->setPosition (offset) && reader->read (dest, bytes) == bytes;
}

//==============================================================================
StreamCache::StreamCache (juce::File f, juce::int64 max) : folder (std::move (f)), maxBytes (max)
{
    folder.createDirectory();
}

juce::File StreamCache::dataFile (const juce::String& key) const
{
    return folder.getChildFile (juce::File::createLegalFileName (key).replaceCharacter (' ', '_') + ".bin");
}

std::shared_ptr<CachedFile> StreamCache::acquire (const juce::String& key, juce::int64 size)
{
    std::shared_ptr<CachedFile> f;
    {
        std::lock_guard<std::mutex> l (lock);
        if (auto it = open.find (key); it != open.end()) f = it->second.lock();
        if (f != nullptr && f->getSize() != size) f = nullptr;            // changed remotely: a new file (the old one ends with its readers)
        if (f == nullptr)
        {
            f = std::shared_ptr<CachedFile> (new CachedFile (*this, key, dataFile (key), juce::jmax ((juce::int64) 0, size)));
            open[key] = f;
        }
    }
    dataFile (key).setLastModificationTime (juce::Time::getCurrentTime());   // used now: the last to go
    evict();
    return f;
}

void StreamCache::released (const juce::String& key)
{
    std::lock_guard<std::mutex> l (lock);
    if (auto it = open.find (key); it != open.end() && it->second.expired()) open.erase (it);
}

bool StreamCache::isPinned (const juce::String& key) const
{
    std::lock_guard<std::mutex> l (lock);
    auto it = open.find (key);
    return it != open.end() && ! it->second.expired();
}

void StreamCache::setMaxBytes (juce::int64 bytes)
{
    maxBytes = bytes;
    evict();
}

juce::int64 StreamCache::usedBytes() const
{
    juce::int64 total = 0;
    for (const auto& e : juce::RangedDirectoryIterator (folder, false, "*.bin", juce::File::findFiles)) total += e.getFileSize();
    return total;
}

void StreamCache::evict()
{
    std::vector<juce::File> files;
    juce::int64 total = 0;
    for (const auto& e : juce::RangedDirectoryIterator (folder, false, "*.bin", juce::File::findFiles))
    {
        files.push_back (e.getFile());
        total += e.getFileSize();
    }
    if (total <= maxBytes.load()) return;
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() < b.getLastModificationTime(); });
    for (auto& f : files)
    {
        if (total <= maxBytes.load()) break;
        const auto key = f.getFileNameWithoutExtension();
        if (isPinned (key)) continue;                                      // playing or preloaded: never under the listener
        total -= f.getSize();
        f.deleteFile();
        f.withFileExtension ("map").deleteFile();
    }
}

void StreamCache::clear()
{
    for (const auto& e : juce::RangedDirectoryIterator (folder, false, "*.bin", juce::File::findFiles))
        if (! isPinned (e.getFile().getFileNameWithoutExtension()))
        {
            e.getFile().deleteFile();
            e.getFile().withFileExtension ("map").deleteFile();
        }
}

//==============================================================================
namespace
{
    std::mutex fetchesLock;
    std::map<std::thread::id, juce::WebInputStream*> fetches;     // the request each stream thread is waiting on

    struct RegisteredFetch
    {
        explicit RegisteredFetch (juce::WebInputStream& w) { std::lock_guard<std::mutex> l (fetchesLock); fetches[std::this_thread::get_id()] = &w; }
        ~RegisteredFetch() { std::lock_guard<std::mutex> l (fetchesLock); fetches.erase (std::this_thread::get_id()); }
    };
}

void cancelHttpRangeFetch (std::thread::id thread)
{
    std::lock_guard<std::mutex> l (fetchesLock);
    if (auto it = fetches.find (thread); it != fetches.end()) it->second->cancel();
}

RangeFetcher httpRangeFetcher (juce::URL url, std::function<juce::String()> headers, int timeoutMs)
{
    return [url, headers, timeoutMs] (juce::int64 offset, juce::int64 length, const std::function<bool (const void*, size_t)>& sink) -> int
    {
        juce::WebInputStream web (url, false);
        RegisteredFetch registered (web);
        juce::String h = headers ? headers() : juce::String();
        if (h.isNotEmpty() && ! h.endsWith ("\n")) h << "\r\n";
        h << "Range: bytes=" << offset << "-" << (offset + length - 1) << "\r\n";
        web.withExtraHeaders (h);
        web.withConnectionTimeout (timeoutMs);
        if (! web.connect (nullptr)) return web.getStatusCode();          // 0: no connection
        const int status = web.getStatusCode();
        if (status != 200 && status != 206) return status;
        // 200: the server ignored Range and sends the whole file: skip up to the offset
        juce::int64 skip = status == 200 ? offset : 0, left = length;
        juce::HeapBlock<char> buf (1 << 16);
        while (left > 0)
        {
            const int n = web.read (buf.get(), 1 << 16);
            if (n <= 0) break;
            int from = 0;
            if (skip > 0) { from = (int) std::min<juce::int64> (skip, n); skip -= from; }
            const auto take = (size_t) std::min<juce::int64> (left, n - from);
            if (take == 0) continue;
            if (! sink (buf.get() + from, take)) return status;            // cancelled
            left -= (juce::int64) take;
        }
        return left == 0 ? status : 0;                                     // cut short: like a lost connection
    };
}

//==============================================================================
RangeStream::RangeStream (std::shared_ptr<CachedFile> f, RangeFetcher fetcher, Options o)
    : file (std::move (f)), fetch (std::move (fetcher)), options (std::move (o))
{
    worker = std::thread ([this] { run(); });
}

RangeStream::~RangeStream()
{
    {
        std::lock_guard<std::mutex> l (lock);
        quit = true;
    }
    wake.notify_all();
    progress.notify_all();
    if (worker.joinable())
    {
        cancelHttpRangeFetch (worker.get_id());        // a request stalled on the network: ended now, not at its time-out
        worker.join();
    }
}

juce::String RangeStream::getError() const
{
    std::lock_guard<std::mutex> l (const_cast<std::mutex&> (lock));
    return error;
}

bool RangeStream::setPosition (juce::int64 pos)
{
    position = juce::jlimit ((juce::int64) 0, file->getSize(), pos);
    {
        std::lock_guard<std::mutex> l (lock);
        want = position;
        wantEnd = position;
        failed = false;                                                     // a seek tries again
    }
    wake.notify_all();
    return true;
}

bool RangeStream::fetchRange (juce::int64 offset, juce::int64 length, int timeoutMs)
{
    offset = juce::jlimit ((juce::int64) 0, file->getSize(), offset);
    length = std::min (length, file->getSize() - offset);
    if (file->hasRange (offset, length)) return true;
    std::unique_lock<std::mutex> l (lock);
    want = offset;
    wantEnd = offset + length;
    failed = false;
    wake.notify_all();
    // in slices: the decoder thread asked to stop (engine stopping, app quitting) leaves at once. A thread killed while
    // waiting here would keep this lock for ever, and the stream could never be closed.
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    bool logged = false;
    while (! progress.wait_for (l, std::chrono::milliseconds (100), [&] { return quit.load() || failed.load() || file->hasRange (offset, length); }))
    {
        if (juce::Thread::currentThreadShouldExit()) return false;
        const auto now = juce::Time::getMillisecondCounter();
        if (now >= until) break;
        if (! logged && options.logName.isNotEmpty() && now + (juce::uint32) timeoutMs - until > 3000)
        {
            logged = true;
            audioLog (options.logName + " : lecture en attente du réseau (octet " + juce::String (offset) + ", " + juce::String (requests.load()) + " requête(s))");
        }
    }
    const bool ok = file->hasRange (offset, length);
    if (! ok && options.logName.isNotEmpty())
        audioLog (options.logName + " : lecture abandonnée à l'octet " + juce::String (offset) + (error.isNotEmpty() ? " (" + error + ")" : juce::String (" (délai dépassé)")));
    return ok;
}

int RangeStream::read (void* dest, int numBytes)
{
    const auto n = (int) std::min<juce::int64> (numBytes, file->getSize() - position);
    if (n <= 0) return 0;
    if (! file->hasRange (position, n) && ! fetchRange (position, n, options.readTimeoutMs)) return 0;   // error or time-out: the decoder stops
    if (! file->read (position, dest, n)) return 0;
    position += n;
    {
        std::lock_guard<std::mutex> l (lock);
        if (want < position) { want = position; wantEnd = position; }      // the read-ahead follows the reader
    }
    wake.notify_all();
    return n;
}

void RangeStream::run()
{
    const auto bs = CachedFile::blockSize;
    while (! quit.load())
    {
        int first, last;
        {
            std::unique_lock<std::mutex> l (lock);
            const auto from = (int) (want.load() / bs);
            const auto horizon = (int) (std::min (file->getSize(), std::max (wantEnd.load(), want.load() + options.readAheadBytes)) / bs);
            first = failed.load() ? file->numBlocks() : file->firstMissing (from);
            if (first >= file->numBlocks() || first > horizon)
            {
                wake.wait_for (l, std::chrono::milliseconds (250));
                continue;
            }
            // one request: at most 8 MB of missing blocks in a row
            last = first;
            while (last + 1 < file->numBlocks() && last + 1 <= horizon && last - first < 7 && ! file->hasBlock (last + 1)) ++last;
        }
        if (! fetchRun (first, last))
        {
            std::lock_guard<std::mutex> l (lock);
            failed = true;
            progress.notify_all();
        }
    }
}

bool RangeStream::fetchRun (int firstBlock, int lastBlock)
{
    const auto bs = CachedFile::blockSize;
    const auto size = file->getSize();
    bool refreshed = false;
    size_t attempt = 0;
    int b = firstBlock;
    std::vector<char> block;
    block.reserve ((size_t) bs);
    while (b <= lastBlock && ! quit.load())
    {
        const auto offset = (juce::int64) b * bs;
        const auto length = std::min ((juce::int64) (lastBlock + 1) * bs, size) - offset;
        block.clear();
        bool cancelled = false;
        ++requests;
        const int status = fetch (offset, length, [&] (const void* data, size_t n)
        {
            auto* p = static_cast<const char*> (data);
            while (n > 0)
            {
                const auto blockLen = (size_t) std::min (bs, size - (juce::int64) b * bs);
                const auto take = std::min (n, blockLen - block.size());
                block.insert (block.end(), p, p + take);
                p += take;
                n -= take;
                if (block.size() == blockLen)
                {
                    if (! file->writeBlock (b, block.data(), block.size())) return false;
                    block.clear();
                    ++b;
                    progress.notify_all();
                }
            }
            // a seek elsewhere: this request is no longer what the reader needs
            const auto w = want.load();
            if (quit.load() || w < offset || w >= offset + length + options.readAheadBytes) { cancelled = true; return false; }
            return true;
        });
        if (quit.load() || cancelled || b > lastBlock) return true;
        if (status == 401 && ! refreshed && options.onUnauthorized && options.onUnauthorized()) { refreshed = true; continue; }
        const bool retry = status == 0 || status == 200 || status == 206 || status == 403 || status == 429 || status >= 500;
        const auto what = status == 0 ? juce::String ("connexion perdue") : "HTTP " + juce::String (status);
        if (options.logName.isNotEmpty())
            audioLog (options.logName + " : " + what + " (octets " + juce::String (offset) + "+" + juce::String (length) + ", essai "
                      + juce::String ((int) attempt + 1) + ")");
        if (! retry || attempt >= options.retryMs.size())
        {
            std::lock_guard<std::mutex> l (lock);
            error = what;
            return false;
        }
        // a pause that grows, with a random part (several streams must not retry together); a seek ends it
        const int pause = options.retryMs[attempt++] + juce::Random::getSystemRandom().nextInt (250);
        std::unique_lock<std::mutex> l (lock);
        const auto w = want.load();
        wake.wait_for (l, std::chrono::milliseconds (pause), [&] { return quit.load() || want.load() != w; });
        if (want.load() != w) return true;
    }
    return true;
}

} // namespace nx

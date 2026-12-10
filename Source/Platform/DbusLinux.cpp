// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
#include "DbusLinux.h"
#include "MediaControls.h"
#include <juce_events/juce_events.h>
#include <atomic>
#include <cstdint>
#include <mutex>

#if JUCE_LINUX
 #include <dlfcn.h>
 #include <unistd.h>
#endif

namespace nx::dbus
{

#if JUCE_LINUX
namespace
{
    // ---- the part of libdbus-1's C API Aura uses, declared here (ABI of libdbus 1.x) ----------------------------
    using dbus_bool_t = uint32_t;                              // dbus_bool_t is a 32-bit unsigned int, never C++ bool
    struct DBusConnection;
    struct DBusMessage;
    struct DBusError { const char* name; const char* message; unsigned int bits; void* padding1; void* reserve[4]; };
    struct DBusMessageIter { void* opaque[16]; };              // 72 bytes in libdbus on 64 bits: room to spare

    enum : int { busSession = 0 };
    enum : int { typeInvalid = 0, typeString = 's', typeBool = 'b', typeDouble = 'd', typeInt64 = 'x', typeUint32 = 'u',
                 typeInt32 = 'i', typePath = 'o', typeVariant = 'v', typeArray = 'a', typeDictEntry = 'e' };
    enum : int { msgMethodCall = 1, msgMethodReturn = 2, msgError = 3, msgSignal = 4 };

    struct Api
    {
        void (*error_init) (DBusError*);
        void (*error_free) (DBusError*);
        dbus_bool_t (*threads_init_default)();
        DBusConnection* (*bus_get_private) (int, DBusError*);
        void (*set_exit_on_disconnect) (DBusConnection*, dbus_bool_t);
        int (*request_name) (DBusConnection*, const char*, unsigned int, DBusError*);
        void (*add_match) (DBusConnection*, const char*, DBusError*);
        dbus_bool_t (*read_write) (DBusConnection*, int);
        DBusMessage* (*pop_message) (DBusConnection*);
        dbus_bool_t (*send) (DBusConnection*, DBusMessage*, uint32_t*);
        void (*flush) (DBusConnection*);
        void (*close) (DBusConnection*);
        void (*connection_unref) (DBusConnection*);
        DBusMessage* (*send_with_reply_and_block) (DBusConnection*, DBusMessage*, int, DBusError*);
        void (*message_unref) (DBusMessage*);
        int (*message_get_type) (DBusMessage*);
        const char* (*message_get_interface) (DBusMessage*);
        const char* (*message_get_member) (DBusMessage*);
        const char* (*message_get_path) (DBusMessage*);
        DBusMessage* (*new_method_return) (DBusMessage*);
        DBusMessage* (*new_error) (DBusMessage*, const char*, const char*);
        DBusMessage* (*new_signal) (const char*, const char*, const char*);
        DBusMessage* (*new_method_call) (const char*, const char*, const char*, const char*);
        dbus_bool_t (*iter_init) (DBusMessage*, DBusMessageIter*);
        int (*iter_get_arg_type) (DBusMessageIter*);
        void (*iter_get_basic) (DBusMessageIter*, void*);
        dbus_bool_t (*iter_next) (DBusMessageIter*);
        void (*iter_recurse) (DBusMessageIter*, DBusMessageIter*);
        void (*iter_init_append) (DBusMessage*, DBusMessageIter*);
        dbus_bool_t (*iter_append_basic) (DBusMessageIter*, int, const void*);
        dbus_bool_t (*iter_open_container) (DBusMessageIter*, int, const char*, DBusMessageIter*);
        dbus_bool_t (*iter_close_container) (DBusMessageIter*, DBusMessageIter*);
    };

    const Api* loadApi()
    {
        static const Api* api = []() -> const Api*
        {
            void* lib = dlopen ("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
            if (lib == nullptr) lib = dlopen ("libdbus-1.so", RTLD_NOW | RTLD_LOCAL);
            if (lib == nullptr) return nullptr;
            static Api a;
            bool ok = true;
            auto sym = [&] (auto& fn, const char* name) { fn = reinterpret_cast<std::decay_t<decltype (fn)>> (dlsym (lib, name)); ok = ok && fn != nullptr; };
            sym (a.error_init, "dbus_error_init");
            sym (a.error_free, "dbus_error_free");
            sym (a.threads_init_default, "dbus_threads_init_default");
            sym (a.bus_get_private, "dbus_bus_get_private");
            sym (a.set_exit_on_disconnect, "dbus_connection_set_exit_on_disconnect");
            sym (a.request_name, "dbus_bus_request_name");
            sym (a.add_match, "dbus_bus_add_match");
            sym (a.read_write, "dbus_connection_read_write");
            sym (a.pop_message, "dbus_connection_pop_message");
            sym (a.send, "dbus_connection_send");
            sym (a.flush, "dbus_connection_flush");
            sym (a.close, "dbus_connection_close");
            sym (a.connection_unref, "dbus_connection_unref");
            sym (a.send_with_reply_and_block, "dbus_connection_send_with_reply_and_block");
            sym (a.message_unref, "dbus_message_unref");
            sym (a.message_get_type, "dbus_message_get_type");
            sym (a.message_get_interface, "dbus_message_get_interface");
            sym (a.message_get_member, "dbus_message_get_member");
            sym (a.message_get_path, "dbus_message_get_path");
            sym (a.new_method_return, "dbus_message_new_method_return");
            sym (a.new_error, "dbus_message_new_error");
            sym (a.new_signal, "dbus_message_new_signal");
            sym (a.new_method_call, "dbus_message_new_method_call");
            sym (a.iter_init, "dbus_message_iter_init");
            sym (a.iter_get_arg_type, "dbus_message_iter_get_arg_type");
            sym (a.iter_get_basic, "dbus_message_iter_get_basic");
            sym (a.iter_next, "dbus_message_iter_next");
            sym (a.iter_recurse, "dbus_message_iter_recurse");
            sym (a.iter_init_append, "dbus_message_iter_init_append");
            sym (a.iter_append_basic, "dbus_message_iter_append_basic");
            sym (a.iter_open_container, "dbus_message_iter_open_container");
            sym (a.iter_close_container, "dbus_message_iter_close_container");
            if (! ok) return nullptr;
            a.threads_init_default();
            return &a;
        }();
        return api;
    }

    bool sessionAddressKnown()
    {
        if (juce::SystemStats::getEnvironmentVariable ("DBUS_SESSION_BUS_ADDRESS", {}).isNotEmpty()) return true;
        const auto runtime = juce::SystemStats::getEnvironmentVariable ("XDG_RUNTIME_DIR", {});
        return runtime.isNotEmpty() && juce::File (runtime).getChildFile ("bus").exists();
    }

    /** A private session connection (closed and released with this object). */
    struct Connection
    {
        Connection()
        {
            if ((api = loadApi()) == nullptr || ! sessionAddressKnown()) return;
            DBusError e;
            api->error_init (&e);
            conn = api->bus_get_private (busSession, &e);
            api->error_free (&e);
            if (conn != nullptr) api->set_exit_on_disconnect (conn, 0);
        }
        ~Connection()
        {
            if (conn == nullptr) return;
            api->close (conn);
            api->connection_unref (conn);
        }
        const Api* api = nullptr;
        DBusConnection* conn = nullptr;
    };

    struct Msg     // owns a message
    {
        Msg (const Api* a, DBusMessage* m) : api (a), msg (m) {}
        ~Msg() { if (msg != nullptr) api->message_unref (msg); }
        Msg (const Msg&) = delete;
        const Api* api; DBusMessage* msg;
    };

    // ---- writing values ----------------------------------------------------------------------------------------
    struct Writer
    {
        const Api* api;
        DBusMessageIter* it;
        void str (const juce::String& s)   { const char* p = s.toRawUTF8(); api->iter_append_basic (it, typeString, &p); }
        void path (const juce::String& s)  { const char* p = s.toRawUTF8(); api->iter_append_basic (it, typePath, &p); }
        void boolean (bool b)              { dbus_bool_t v = b ? 1 : 0; api->iter_append_basic (it, typeBool, &v); }
        void number (double d)             { api->iter_append_basic (it, typeDouble, &d); }
        void int64 (juce::int64 x)         { int64_t v = x; api->iter_append_basic (it, typeInt64, &v); }
        void uint32 (uint32_t u)           { api->iter_append_basic (it, typeUint32, &u); }

        /** A variant holding a string, a bool, a double, an int64, an object path ("o:" prefix) or a string array. */
        void variant (const juce::var& v)
        {
            const char* sig = v.isBool() ? "b" : v.isDouble() ? "d" : v.isInt64() || v.isInt() ? "x" : v.isArray() ? "as"
                            : v.toString().startsWith ("o:") ? "o" : "s";
            DBusMessageIter sub;
            api->iter_open_container (it, typeVariant, sig, &sub);
            Writer w { api, &sub };
            if (v.isBool()) w.boolean ((bool) v);
            else if (v.isDouble()) w.number ((double) v);
            else if (v.isInt64() || v.isInt()) w.int64 ((juce::int64) v);
            else if (v.isArray())
            {
                DBusMessageIter arr;
                api->iter_open_container (&sub, typeArray, "s", &arr);
                Writer a { api, &arr };
                for (auto& s : *v.getArray()) a.str (s.toString());
                api->iter_close_container (&sub, &arr);
            }
            else if (v.toString().startsWith ("o:")) w.path (v.toString().substring (2));
            else w.str (v.toString());
            api->iter_close_container (it, &sub);
        }

        /** a{sv} from a list of (name, value). */
        void dict (const juce::NamedValueSet& values)
        {
            DBusMessageIter arr;
            api->iter_open_container (it, typeArray, "{sv}", &arr);
            for (auto& nv : values)
            {
                DBusMessageIter entry;
                api->iter_open_container (&arr, typeDictEntry, nullptr, &entry);
                Writer e { api, &entry };
                e.str (nv.name.toString());
                if (auto* o = nv.value.getDynamicObject())   // a nested a{sv} (Metadata) in its variant
                {
                    DBusMessageIter var;
                    api->iter_open_container (&entry, typeVariant, "a{sv}", &var);
                    Writer (api, &var).dict (o->getProperties());
                    api->iter_close_container (&entry, &var);
                }
                else e.variant (nv.value);
                api->iter_close_container (&arr, &entry);
            }
            api->iter_close_container (it, &arr);
        }
        Writer (const Api* a, DBusMessageIter* i) : api (a), it (i) {}
    };

    // ---- reading values ----------------------------------------------------------------------------------------
    juce::var readValue (const Api* api, DBusMessageIter* it)
    {
        switch (api->iter_get_arg_type (it))
        {
            case typeString: case typePath: { const char* s = nullptr; api->iter_get_basic (it, &s); return juce::String::fromUTF8 (s != nullptr ? s : ""); }
            case typeBool:   { dbus_bool_t b = 0; api->iter_get_basic (it, &b); return b != 0; }
            case typeDouble: { double d = 0; api->iter_get_basic (it, &d); return d; }
            case typeInt64:  { int64_t x = 0; api->iter_get_basic (it, &x); return (juce::int64) x; }
            case typeUint32: { uint32_t u = 0; api->iter_get_basic (it, &u); return (juce::int64) u; }
            case typeInt32:  { int32_t i = 0; api->iter_get_basic (it, &i); return (int) i; }
            case typeVariant: { DBusMessageIter sub; api->iter_recurse (it, &sub); return readValue (api, &sub); }
            case typeArray:
            {
                DBusMessageIter sub;
                api->iter_recurse (it, &sub);
                if (api->iter_get_arg_type (&sub) == typeDictEntry)
                {
                    auto* o = new juce::DynamicObject();
                    do
                    {
                        DBusMessageIter entry;
                        api->iter_recurse (&sub, &entry);
                        const auto key = readValue (api, &entry).toString();
                        api->iter_next (&entry);
                        o->setProperty (key, readValue (api, &entry));
                    } while (api->iter_next (&sub));
                    return juce::var (o);
                }
                juce::Array<juce::var> list;
                if (api->iter_get_arg_type (&sub) != typeInvalid)
                    do { list.add (readValue (api, &sub)); } while (api->iter_next (&sub));
                return list;
            }
            default: return {};
        }
    }

    /** The message's arguments, in order. */
    juce::Array<juce::var> args (const Api* api, DBusMessage* m)
    {
        juce::Array<juce::var> out;
        DBusMessageIter it;
        if (api->iter_init (m, &it))
            do { out.add (readValue (api, &it)); } while (api->iter_next (&it));
        return out;
    }

    juce::String str (const char* s) { return juce::String::fromUTF8 (s != nullptr ? s : ""); }
}

bool available() { return loadApi() != nullptr && sessionAddressKnown(); }

//==============================================================================
// Sleep inhibition
struct Inhibitor::Impl : juce::Thread
{
    Impl() : juce::Thread ("NX inhibit") {}
    ~Impl() override { signalThreadShouldExit(); wake.signal(); stopThread (3000); }

    void run() override
    {
        Connection c;
        while (! threadShouldExit())
        {
            wake.wait (-1);
            if (threadShouldExit()) break;
            const bool want = desired.load();
            if (c.conn == nullptr || want == (method.load() != Method::None)) continue;
            if (want) take (c); else release (c);
        }
        release (c);
    }

    DBusMessage* callBlock (Connection& c, DBusMessage* m)
    {
        DBusError e;
        c.api->error_init (&e);
        auto* reply = c.api->send_with_reply_and_block (c.conn, m, 2000, &e);
        c.api->error_free (&e);
        c.api->message_unref (m);
        return reply;
    }

    void take (Connection& c)
    {
        // the portal (GNOME, KDE, Flatpak): "suspend" only, the screen may still sleep
        if (auto* m = c.api->new_method_call ("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Inhibit", "Inhibit"))
        {
            DBusMessageIter it;
            c.api->iter_init_append (m, &it);
            Writer w (c.api, &it);
            w.str ("");
            w.uint32 (4);
            juce::NamedValueSet opts;
            opts.set ("reason", juce::String ("Aura : lecture audio en cours"));
            w.dict (opts);
            if (auto* reply = callBlock (c, m))
            {
                Msg r (c.api, reply);
                const auto a = args (c.api, reply);
                if (c.api->message_get_type (reply) == msgMethodReturn && ! a.isEmpty()) { handle = a[0].toString(); method = Method::Portal; return; }
            }
        }
        // ScreenSaver: holds the system awake, and the screen too (signalled in the Computer card)
        if (auto* m = c.api->new_method_call ("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver", "org.freedesktop.ScreenSaver", "Inhibit"))
        {
            DBusMessageIter it;
            c.api->iter_init_append (m, &it);
            Writer w (c.api, &it);
            w.str ("Aura");
            w.str ("Lecture audio en cours");
            if (auto* reply = callBlock (c, m))
            {
                Msg r (c.api, reply);
                const auto a = args (c.api, reply);
                if (c.api->message_get_type (reply) == msgMethodReturn && ! a.isEmpty()) { cookie = (uint32_t) (juce::int64) a[0]; method = Method::ScreenSaver; }
            }
        }
    }

    void release (Connection& c)
    {
        if (c.conn == nullptr || method.load() == Method::None) return;
        DBusMessage* m = method.load() == Method::Portal
            ? c.api->new_method_call ("org.freedesktop.portal.Desktop", handle.toRawUTF8(), "org.freedesktop.portal.Request", "Close")
            : c.api->new_method_call ("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver", "org.freedesktop.ScreenSaver", "UnInhibit");
        if (m != nullptr)
        {
            if (method.load() == Method::ScreenSaver)
            {
                DBusMessageIter it;
                c.api->iter_init_append (m, &it);
                Writer (c.api, &it).uint32 (cookie);
            }
            if (auto* reply = callBlock (c, m)) c.api->message_unref (reply);
        }
        method = Method::None;
    }

    juce::WaitableEvent wake;
    std::atomic<bool> desired { false };
    std::atomic<Method> method { Method::None };
    juce::String handle;
    uint32_t cookie = 0;
};

Inhibitor& Inhibitor::get() { static Inhibitor i; return i; }
Inhibitor::Inhibitor() : impl (std::make_unique<Impl>()) { if (available()) impl->startThread(); }
Inhibitor::~Inhibitor() = default;
void Inhibitor::set (bool inhibit) { impl->desired = inhibit; impl->wake.signal(); }
Inhibitor::Method Inhibitor::current() const { return impl->method.load(); }

//==============================================================================
// MPRIS2
namespace
{
    constexpr const char* objectPath = "/org/mpris/MediaPlayer2";
    constexpr const char* rootIface = "org.mpris.MediaPlayer2";
    constexpr const char* playerIface = "org.mpris.MediaPlayer2.Player";
    constexpr const char* propsIface = "org.freedesktop.DBus.Properties";

    const char* introspection = R"(<!DOCTYPE node PUBLIC "-//freedesktop//DTD D-BUS Object Introspection 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd">
<node>
 <interface name="org.freedesktop.DBus.Introspectable"><method name="Introspect"><arg type="s" direction="out"/></method></interface>
 <interface name="org.freedesktop.DBus.Properties">
  <method name="Get"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="out"/></method>
  <method name="GetAll"><arg type="s" direction="in"/><arg type="a{sv}" direction="out"/></method>
  <method name="Set"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="v" direction="in"/></method>
  <signal name="PropertiesChanged"><arg type="s"/><arg type="a{sv}"/><arg type="as"/></signal>
 </interface>
 <interface name="org.mpris.MediaPlayer2">
  <method name="Raise"/><method name="Quit"/>
  <property name="CanQuit" type="b" access="read"/><property name="CanRaise" type="b" access="read"/>
  <property name="HasTrackList" type="b" access="read"/><property name="Identity" type="s" access="read"/>
  <property name="DesktopEntry" type="s" access="read"/>
  <property name="SupportedUriSchemes" type="as" access="read"/><property name="SupportedMimeTypes" type="as" access="read"/>
 </interface>
 <interface name="org.mpris.MediaPlayer2.Player">
  <method name="Next"/><method name="Previous"/><method name="Pause"/><method name="PlayPause"/><method name="Stop"/><method name="Play"/>
  <method name="Seek"><arg type="x" direction="in"/></method>
  <method name="SetPosition"><arg type="o" direction="in"/><arg type="x" direction="in"/></method>
  <method name="OpenUri"><arg type="s" direction="in"/></method>
  <signal name="Seeked"><arg type="x"/></signal>
  <property name="PlaybackStatus" type="s" access="read"/><property name="LoopStatus" type="s" access="readwrite"/>
  <property name="Rate" type="d" access="readwrite"/><property name="Shuffle" type="b" access="readwrite"/>
  <property name="Metadata" type="a{sv}" access="read"/><property name="Volume" type="d" access="readwrite"/>
  <property name="Position" type="x" access="read"/><property name="MinimumRate" type="d" access="read"/>
  <property name="MaximumRate" type="d" access="read"/><property name="CanGoNext" type="b" access="read"/>
  <property name="CanGoPrevious" type="b" access="read"/><property name="CanPlay" type="b" access="read"/>
  <property name="CanPause" type="b" access="read"/><property name="CanSeek" type="b" access="read"/>
  <property name="CanControl" type="b" access="read"/>
 </interface>
</node>)";

    struct Snapshot
    {
        NowPlayingInfo info;
        juce::String trackId = "/org/mpris/MediaPlayer2/TrackList/NoTrack", artUrl;
        double positionAtMs = 0.0;
        double position (double nowMs) const { return info.position + (info.playing ? (nowMs - positionAtMs) / 1000.0 : 0.0); }
    };

    class Mpris final : public MediaControls, private juce::Thread
    {
    public:
        explicit Mpris (Callbacks c) : juce::Thread ("NX MPRIS"), calls (std::move (c))
        {
            if (! available()) return;
            startThread();
            for (int i = 0; i < 200 && ! ready.load() && ! failed.load(); ++i) juce::Thread::sleep (5);   // the name is owned before we return
        }

        ~Mpris() override
        {
            stopThread (3000);
            if (lastArt.existsAsFile()) lastArt.deleteFile();
        }

        juce::String getName() const override
        {
            return ready.load() ? "MPRIS2 (" + busName + ")" : juce::String ("MPRIS2 indisponible (pas de bus de session)");
        }

        void update (const NowPlayingInfo& now) override
        {
            std::lock_guard<std::mutex> l (lock);
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            const auto old = state;
            state.info.title = now.title; state.info.artist = now.artist; state.info.album = now.album;
            state.info.duration = now.duration; state.info.playing = now.playing; state.info.hasTrack = now.hasTrack;
            state.info.loop = now.loop; state.info.shuffle = now.shuffle; state.info.volume = now.volume;
            state.info.volumeLocked = now.volumeLocked; state.info.canNext = now.canNext; state.info.canPrevious = now.canPrevious;
            state.info.position = now.position;
            state.positionAtMs = nowMs;
            if (now.title != old.info.title || now.artist != old.info.artist || now.album != old.info.album || now.duration != old.info.duration
                || now.hasTrack != old.info.hasTrack)
                state.trackId = now.hasTrack ? "/org/nextdsp/aura/track/" + juce::String (++trackSerial) : "/org/mpris/MediaPlayer2/TrackList/NoTrack";
            // a new picture under a new name each time (cover_<n>.png): desktops cache by URL and would keep the old one
            if (now.artworkPng.getSize() > 0 && now.artworkId != shownArtworkId && calls.artworkDir != juce::File())
            {
                shownArtworkId = now.artworkId;
                calls.artworkDir.createDirectory();
                auto f = calls.artworkDir.getChildFile ("cover_" + juce::String (++artSerial) + ".png");
                if (f.replaceWithData (now.artworkPng.getData(), now.artworkPng.getSize()))
                {
                    if (lastArt.existsAsFile()) lastArt.deleteFile();
                    lastArt = f;
                    state.artUrl = juce::URL (f).toString (false);
                }
            }
            else if (! now.hasTrack || (now.artworkId.isEmpty() && state.trackId != old.trackId)) state.artUrl = {};
            // what changed, for PropertiesChanged; a jump of the position, for Seeked
            if (state.info.playing != old.info.playing || state.info.hasTrack != old.info.hasTrack) changed.add ("PlaybackStatus");
            if (state.trackId != old.trackId || state.artUrl != old.artUrl) changed.add ("Metadata");
            if (state.info.loop != old.info.loop) changed.add ("LoopStatus");
            if (state.info.shuffle != old.info.shuffle) changed.add ("Shuffle");
            if (state.info.volume != old.info.volume || state.info.volumeLocked != old.info.volumeLocked) changed.add ("Volume");
            if (state.info.canNext != old.info.canNext) changed.add ("CanGoNext");
            if (state.info.canPrevious != old.info.canPrevious) changed.add ("CanGoPrevious");
            if (state.trackId == old.trackId && old.info.hasTrack && std::abs (old.position (nowMs) - now.position) > 1.0) seeked = true;
            changed.removeDuplicates (false);
        }

    private:
        void run() override
        {
            Connection c;
            if (c.conn == nullptr) { failed = true; return; }
            for (auto name : { juce::String ("org.mpris.MediaPlayer2.aura"),
                               "org.mpris.MediaPlayer2.aura.instance" + juce::String ((int) getpid()) })   // a second Aura
            {
                DBusError e;
                c.api->error_init (&e);
                const int r = c.api->request_name (c.conn, name.toRawUTF8(), 4 /* DO_NOT_QUEUE */, &e);
                c.api->error_free (&e);
                if (r == 1 /* PRIMARY_OWNER */) { busName = name; break; }
            }
            if (busName.isEmpty()) { failed = true; return; }
            ready = true;
            while (! threadShouldExit())
            {
                if (! c.api->read_write (c.conn, 50)) break;              // disconnected
                while (auto* m = c.api->pop_message (c.conn))
                {
                    Msg owned (c.api, m);
                    if (c.api->message_get_type (m) == msgMethodCall) handle (c, m);
                }
                emitChanges (c);
            }
        }

        juce::var playerProperty (const juce::String& p, double nowMs) const
        {
            const auto& i = state.info;
            if (p == "PlaybackStatus") return ! i.hasTrack ? "Stopped" : i.playing ? "Playing" : "Paused";
            if (p == "LoopStatus") return i.loop == 1 ? "Track" : i.loop == 2 ? "Playlist" : "None";
            if (p == "Rate" || p == "MinimumRate" || p == "MaximumRate") return 1.0;
            if (p == "Shuffle") return i.shuffle;
            if (p == "Volume") return i.volumeLocked ? 1.0 : i.volume;
            if (p == "Position") return (juce::int64) std::llround (juce::jmax (0.0, state.position (nowMs)) * 1.0e6);
            if (p == "CanGoNext") return i.canNext;
            if (p == "CanGoPrevious") return i.canPrevious;
            if (p == "CanPlay" || p == "CanPause" || p == "CanSeek") return i.hasTrack;
            if (p == "CanControl") return true;
            if (p == "Metadata")
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("mpris:trackid", "o:" + state.trackId);
                if (i.hasTrack)
                {
                    o->setProperty ("mpris:length", (juce::int64) std::llround (i.duration * 1.0e6));
                    o->setProperty ("xesam:title", i.title);
                    o->setProperty ("xesam:album", i.album);
                    o->setProperty ("xesam:artist", juce::Array<juce::var> { i.artist });
                    if (state.artUrl.isNotEmpty()) o->setProperty ("mpris:artUrl", state.artUrl);
                }
                return juce::var (o);
            }
            return {};
        }

        static juce::var rootProperty (const juce::String& p)
        {
            if (p == "CanQuit" || p == "CanRaise" || p == "HasTrackList") return false;
            if (p == "Identity") return "Aura";
            if (p == "DesktopEntry") return "aura";
            if (p == "SupportedUriSchemes" || p == "SupportedMimeTypes") return juce::Array<juce::var>();
            return {};
        }

        static juce::StringArray playerNames()
        {
            return { "PlaybackStatus", "LoopStatus", "Rate", "Shuffle", "Metadata", "Volume", "Position", "MinimumRate", "MaximumRate",
                     "CanGoNext", "CanGoPrevious", "CanPlay", "CanPause", "CanSeek", "CanControl" };
        }

        void reply (Connection& c, DBusMessage* call, std::function<void (Writer&)> fill = {})
        {
            Msg r (c.api, c.api->new_method_return (call));
            if (r.msg == nullptr) return;
            if (fill) { DBusMessageIter it; c.api->iter_init_append (r.msg, &it); Writer w (c.api, &it); fill (w); }
            c.api->send (c.conn, r.msg, nullptr);
        }

        void error (Connection& c, DBusMessage* call, const char* name, const juce::String& text)
        {
            Msg r (c.api, c.api->new_error (call, name, text.toRawUTF8()));
            if (r.msg != nullptr) c.api->send (c.conn, r.msg, nullptr);
        }

        /** Runs on the message thread (the controller's callbacks are not thread-safe), unless this object is gone. */
        void onMessageThread (std::function<void()> fn)
        {
            if (! fn) return;
            std::weak_ptr<int> weak = alive;
            juce::MessageManager::callAsync ([weak, fn = std::move (fn)] { if (! weak.expired()) fn(); });
        }

        void handle (Connection& c, DBusMessage* m)
        {
            const auto iface = str (c.api->message_get_interface (m)), member = str (c.api->message_get_member (m));
            if (str (c.api->message_get_path (m)) != objectPath) { error (c, m, "org.freedesktop.DBus.Error.UnknownObject", "no such object"); return; }
            const auto a = args (c.api, m);
            const double nowMs = juce::Time::getMillisecondCounterHiRes();

            if (iface == "org.freedesktop.DBus.Introspectable" && member == "Introspect") { reply (c, m, [] (Writer& w) { w.str (introspection); }); return; }
            if (iface == propsIface)
            {
                const auto on = a.size() > 0 ? a[0].toString() : juce::String();
                std::lock_guard<std::mutex> l (lock);
                if (member == "Get" && a.size() >= 2)
                {
                    const auto v = on == playerIface ? playerProperty (a[1].toString(), nowMs) : rootProperty (a[1].toString());
                    if (v.isVoid()) { error (c, m, "org.freedesktop.DBus.Error.UnknownProperty", "no such property"); return; }
                    reply (c, m, [&] (Writer& w)
                    {
                        if (auto* o = v.getDynamicObject())
                        {
                            DBusMessageIter var;
                            c.api->iter_open_container (w.it, typeVariant, "a{sv}", &var);
                            Writer (c.api, &var).dict (o->getProperties());
                            c.api->iter_close_container (w.it, &var);
                        }
                        else w.variant (v);
                    });
                    return;
                }
                if (member == "GetAll")
                {
                    juce::NamedValueSet all;
                    if (on == playerIface) for (auto& p : playerNames()) all.set (p, playerProperty (p, nowMs));
                    else if (on == rootIface) for (auto p : { "CanQuit", "CanRaise", "HasTrackList", "Identity", "DesktopEntry", "SupportedUriSchemes", "SupportedMimeTypes" })
                        all.set (p, rootProperty (p));
                    reply (c, m, [&] (Writer& w) { w.dict (all); });
                    return;
                }
                if (member == "Set" && a.size() >= 3 && on == playerIface)
                {
                    const auto p = a[1].toString();
                    const auto v = a[2];
                    if (p == "LoopStatus" && calls.setLoop)
                    {
                        const int mode = v.toString() == "Track" ? 1 : v.toString() == "Playlist" ? 2 : 0;
                        onMessageThread ([f = calls.setLoop, mode] { f (mode); });
                    }
                    else if (p == "Shuffle" && calls.setShuffle) onMessageThread ([f = calls.setShuffle, on = (bool) v] { f (on); });
                    else if (p == "Volume" && calls.setVolume && ! state.info.volumeLocked)   // fixed / locked volume (DSD Direct): ignored
                        onMessageThread ([f = calls.setVolume, vol = juce::jlimit (0.0, 1.0, (double) v)] { f (vol); });
                    else if (p == "Volume" || p == "Rate") changed.add (p);   // refused: tell the client the real value again
                    reply (c, m);
                    return;
                }
                error (c, m, "org.freedesktop.DBus.Error.InvalidArgs", "invalid arguments");
                return;
            }
            if (iface == rootIface)
            {
                reply (c, m);   // Raise / Quit: CanRaise and CanQuit are false
                return;
            }
            if (iface == playerIface)
            {
                std::function<void()> fn;
                if (member == "Play") fn = calls.play;
                else if (member == "Pause") fn = calls.pause;
                else if (member == "PlayPause") fn = calls.toggle;
                else if (member == "Next") fn = calls.next;
                else if (member == "Previous") fn = calls.previous;
                else if (member == "Stop") fn = calls.stop ? calls.stop : calls.pause;
                else if (member == "Seek" && a.size() >= 1 && calls.seek)
                {
                    std::lock_guard<std::mutex> l (lock);
                    const double to = juce::jmax (0.0, state.position (nowMs) + (double) (juce::int64) a[0] / 1.0e6);
                    if (to < state.info.duration) fn = [f = calls.seek, to] { f (to); };
                    else fn = calls.next;   // MPRIS: past the end = next track
                }
                else if (member == "SetPosition" && a.size() >= 2 && calls.seek)
                {
                    std::lock_guard<std::mutex> l (lock);
                    const double to = (double) (juce::int64) a[1] / 1.0e6;
                    if (a[0].toString() == state.trackId && to >= 0.0 && to <= state.info.duration) fn = [f = calls.seek, to] { f (to); };
                }
                else if (member != "OpenUri") { error (c, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method"); return; }
                onMessageThread (fn);
                reply (c, m);
                return;
            }
            error (c, m, "org.freedesktop.DBus.Error.UnknownMethod", "unknown method");
        }

        void emitChanges (Connection& c)
        {
            juce::NamedValueSet props;
            bool seek = false;
            juce::int64 posUs = 0;
            {
                std::lock_guard<std::mutex> l (lock);
                const double nowMs = juce::Time::getMillisecondCounterHiRes();
                for (auto& p : changed) props.set (p, playerProperty (p, nowMs));
                changed.clear();
                seek = std::exchange (seeked, false);
                posUs = (juce::int64) std::llround (juce::jmax (0.0, state.position (nowMs)) * 1.0e6);
            }
            if (! props.isEmpty())
                if (auto* s = c.api->new_signal (objectPath, propsIface, "PropertiesChanged"))
                {
                    Msg owned (c.api, s);
                    DBusMessageIter it, none;
                    c.api->iter_init_append (s, &it);
                    Writer w (c.api, &it);
                    w.str (playerIface);
                    w.dict (props);
                    c.api->iter_open_container (&it, typeArray, "s", &none);
                    c.api->iter_close_container (&it, &none);
                    c.api->send (c.conn, s, nullptr);
                }
            if (seek)
                if (auto* s = c.api->new_signal (objectPath, playerIface, "Seeked"))
                {
                    Msg owned (c.api, s);
                    DBusMessageIter it;
                    c.api->iter_init_append (s, &it);
                    Writer (c.api, &it).int64 (posUs);
                    c.api->send (c.conn, s, nullptr);
                }
            if (! props.isEmpty() || seek) c.api->flush (c.conn);
        }

        Callbacks calls;
        std::shared_ptr<int> alive = std::make_shared<int> (0);
        std::mutex lock;
        Snapshot state;
        juce::StringArray changed;
        bool seeked = false;
        int trackSerial = 0, artSerial = 0;
        juce::String shownArtworkId, busName;
        juce::File lastArt;
        std::atomic<bool> ready { false }, failed { false };
    };
}

std::unique_ptr<MediaControls> createMpris (MediaControls::Callbacks callbacks) { return std::make_unique<Mpris> (std::move (callbacks)); }

//==============================================================================
// Client (tests)
struct Client::Impl
{
    Connection c;
    juce::StringArray received;

    juce::var callForValue (DBusMessage* m)
    {
        if (m == nullptr || c.conn == nullptr) return {};
        DBusError e;
        c.api->error_init (&e);
        auto* reply = c.api->send_with_reply_and_block (c.conn, m, 3000, &e);
        c.api->error_free (&e);
        c.api->message_unref (m);
        if (reply == nullptr) return {};
        Msg r (c.api, reply);
        if (c.api->message_get_type (reply) != msgMethodReturn) return {};
        const auto a = args (c.api, reply);
        return a.isEmpty() ? juce::var (true) : a[0];
    }
};

Client::Client() : impl (std::make_unique<Impl>()) {}
Client::~Client() = default;
bool Client::connected() const { return impl->c.conn != nullptr; }

juce::var Client::getProperty (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& prop)
{
    if (! connected()) return {};
    auto* m = impl->c.api->new_method_call (dest.toRawUTF8(), path.toRawUTF8(), propsIface, "Get");
    DBusMessageIter it;
    impl->c.api->iter_init_append (m, &it);
    Writer w (impl->c.api, &it);
    w.str (iface);
    w.str (prop);
    return impl->callForValue (m);
}

bool Client::call (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& method)
{
    if (! connected()) return false;
    return ! impl->callForValue (impl->c.api->new_method_call (dest.toRawUTF8(), path.toRawUTF8(), iface.toRawUTF8(), method.toRawUTF8())).isVoid();
}

bool Client::callInt64 (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& method, juce::int64 v)
{
    if (! connected()) return false;
    auto* m = impl->c.api->new_method_call (dest.toRawUTF8(), path.toRawUTF8(), iface.toRawUTF8(), method.toRawUTF8());
    DBusMessageIter it;
    impl->c.api->iter_init_append (m, &it);
    Writer (impl->c.api, &it).int64 (v);
    return ! impl->callForValue (m).isVoid();
}

bool Client::callPathInt64 (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& method,
                            const juce::String& objectPath, juce::int64 v)
{
    if (! connected()) return false;
    auto* m = impl->c.api->new_method_call (dest.toRawUTF8(), path.toRawUTF8(), iface.toRawUTF8(), method.toRawUTF8());
    DBusMessageIter it;
    impl->c.api->iter_init_append (m, &it);
    Writer w (impl->c.api, &it);
    w.path (objectPath);
    w.int64 (v);
    return ! impl->callForValue (m).isVoid();
}

bool Client::setProperty (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& prop, const juce::var& value)
{
    if (! connected()) return false;
    auto* m = impl->c.api->new_method_call (dest.toRawUTF8(), path.toRawUTF8(), propsIface, "Set");
    DBusMessageIter it;
    impl->c.api->iter_init_append (m, &it);
    Writer w (impl->c.api, &it);
    w.str (iface);
    w.str (prop);
    w.variant (value);
    return ! impl->callForValue (m).isVoid();
}

void Client::watchSignals (const juce::String& pathFilter)
{
    if (! connected()) return;
    DBusError e;
    impl->c.api->error_init (&e);
    impl->c.api->add_match (impl->c.conn, ("type='signal',path='" + pathFilter + "'").toRawUTF8(), &e);
    impl->c.api->error_free (&e);
}

juce::StringArray Client::drainSignals (int waitMs)
{
    juce::StringArray out;
    if (! connected()) return out;
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) waitMs;
    do
    {
        impl->c.api->read_write (impl->c.conn, 20);
        while (auto* m = impl->c.api->pop_message (impl->c.conn))
        {
            Msg owned (impl->c.api, m);
            if (impl->c.api->message_get_type (m) == msgSignal)
            {
                auto name = str (impl->c.api->message_get_member (m));
                if (name == "PropertiesChanged")
                    if (const auto a = args (impl->c.api, m); a.size() >= 2)
                        if (auto* o = a[1].getDynamicObject())
                            for (auto& nv : o->getProperties()) name << " " << nv.name.toString();
                out.add (name);
            }
        }
    } while (juce::Time::getMillisecondCounter() < end);
    return out;
}

#else   // ===================================================================== macOS / Windows: nothing on a session bus
bool available() { return false; }
struct Inhibitor::Impl {};
Inhibitor& Inhibitor::get() { static Inhibitor i; return i; }
Inhibitor::Inhibitor() = default;
Inhibitor::~Inhibitor() = default;
void Inhibitor::set (bool) {}
Inhibitor::Method Inhibitor::current() const { return Method::None; }
struct Client::Impl {};
Client::Client() = default;
Client::~Client() = default;
bool Client::connected() const { return false; }
juce::var Client::getProperty (const juce::String&, const juce::String&, const juce::String&, const juce::String&) { return {}; }
bool Client::call (const juce::String&, const juce::String&, const juce::String&, const juce::String&) { return false; }
bool Client::callInt64 (const juce::String&, const juce::String&, const juce::String&, const juce::String&, juce::int64) { return false; }
bool Client::callPathInt64 (const juce::String&, const juce::String&, const juce::String&, const juce::String&, const juce::String&, juce::int64) { return false; }
bool Client::setProperty (const juce::String&, const juce::String&, const juce::String&, const juce::String&, const juce::var&) { return false; }
void Client::watchSignals (const juce::String&) {}
juce::StringArray Client::drainSignals (int) { return {}; }
#endif

} // namespace nx::dbus

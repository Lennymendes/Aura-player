// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Linux session bus through libdbus-1, loaded at run time (dlopen "libdbus-1.so.3"): no headers or link dependency,
// and when the library or the session bus is missing (a headless box, CI) everything here just reports "unavailable".
//  - MPRIS2 (org.mpris.MediaPlayer2.aura): media keys, the desktop's Now Playing (MediaControls_stub.cpp builds it).
//  - Keeping the computer awake while music plays: org.freedesktop.portal.Inhibit (suspend), else
//    org.freedesktop.ScreenSaver.Inhibit (which also keeps the screen on).
//  - A small client, used by the tests to read what Aura exposes like a desktop would.
// All bus traffic runs on its own threads, never on the audio thread nor blocking the message thread.
#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

namespace nx::dbus
{

/** libdbus-1 loaded and a session bus address known. */
bool available();

/** Sleep inhibition on the session bus (portal first, then ScreenSaver). set() returns at once; the calls run on a
    background thread. */
class Inhibitor
{
public:
    static Inhibitor& get();
    void set (bool inhibit);
    enum class Method { None, Portal, ScreenSaver };
    Method current() const;
    ~Inhibitor();
private:
    Inhibitor();
    struct Impl;
    std::unique_ptr<Impl> impl;
};

/** A client connection (tests): calls a method or reads a property of another bus name, as a desktop would. */
class Client
{
public:
    Client();
    ~Client();
    bool connected() const;
    /** org.freedesktop.DBus.Properties.Get: strings, booleans, numbers, object paths, string arrays and a{sv}
        dictionaries come back as juce::var (a dictionary as a DynamicObject). void when it failed. */
    juce::var getProperty (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& prop);
    /** A method call with no argument, or with one int64 / one (object path, int64) / Properties.Set (iface, prop, variant). */
    bool call (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& method);
    bool callInt64 (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& method, juce::int64 v);
    bool callPathInt64 (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& method,
                        const juce::String& objectPath, juce::int64 v);
    bool setProperty (const juce::String& dest, const juce::String& path, const juce::String& iface, const juce::String& prop, const juce::var& value);
    /** Signals received on this connection so far ("Seeked", "PropertiesChanged"), after a match rule for `sender`. */
    void watchSignals (const juce::String& pathFilter);
    juce::StringArray drainSignals (int waitMs);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace nx::dbus

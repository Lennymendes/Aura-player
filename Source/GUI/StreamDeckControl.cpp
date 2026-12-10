// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck, côté application: the snapshot the plugin shows (one JSON property per section), the commands
// it sends and the 10 Hz comparison that pushes a section as soon as it changes (only while a plugin listens).
#include "AppController.h"
#include "../Core/Text.h"

namespace nx
{

bool AppController::setStreamDeckEnabled (bool on)
{
    appSettings.set ("streamDeckBridge", on);
    if (! on) { streamDeckBridge->stop(); return true; }
    juce::String err;
    streamDeckSent.clear();
    streamDeckBridge->setState (juce::JSON::toString (buildStreamDeckState(), true));
    if (! streamDeckBridge->start ((int) appSettings.get ("streamDeckPort", 0), streamDeckPairingFile(), err))
    {
        showMessage (err);
        return false;
    }
    if (streamDeckBridge->getPort() != (int) appSettings.get ("streamDeckPort", 0)) appSettings.set ("streamDeckPort", streamDeckBridge->getPort());
    return true;
}

juce::var AppController::buildStreamDeckState()
{
    auto* root = new juce::DynamicObject();
    auto section = [root] (const char* name)
    {
        auto* o = new juce::DynamicObject();
        root->setProperty (name, juce::var (o));
        return o;
    };

    auto* bridge = section ("bridge");
    bridge->setProperty ("version", 1);
    bridge->setProperty ("app", "Aura " NX_VERSION);

    auto* license = section ("license");
    license->setProperty ("edition", isPremium() ? "premium" : "free");

    auto* pos = section ("position");
    pos->setProperty ("position", eng->getPositionSeconds());
    pos->setProperty ("duration", eng->getDurationSeconds());
    pos->setProperty ("playing", eng->getState() == PlaybackEngine::State::Playing);
    return juce::var (root);
}

juce::String AppController::handleStreamDeckCommand (const juce::String& c, const juce::StringPairArray&)
{
    if (c == "ping") return R"({"status":"ok"})";
    return R"({"status":"bad_request","error":"command"})";
}

void AppController::streamDeckTick (bool force)
{
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    lastStreamDeckTick = now;
    if (! streamDeckBridge->isRunning()) return;
    const auto state = buildStreamDeckState();
    streamDeckBridge->setState (juce::JSON::toString (state, true));
    auto* patch = new juce::DynamicObject();
    juce::var patchVar (patch);
    if (auto* o = state.getDynamicObject())
        for (auto& p : o->getProperties())
        {
            const auto name = p.name.toString();
            const auto json = juce::JSON::toString (p.value, true);
            auto& sent = streamDeckSent[name];
            if (json == sent) continue;
            if (name == "position" && ! force && sent.isNotEmpty())
            {
                // the position runs on its own: once a second (the plugin interpolates), at once after a jump / pause
                const auto old = juce::JSON::parse (sent);
                const double expected = (double) old.getProperty ("position", 0.0) + ((bool) old.getProperty ("playing", false) ? now - lastStreamDeckPosition : 0.0);
                const bool jumped = std::abs ((double) p.value.getProperty ("position", 0.0) - expected) > 1.0
                                 || (bool) p.value.getProperty ("playing", false) != (bool) old.getProperty ("playing", false)
                                 || (double) p.value.getProperty ("duration", 0.0) != (double) old.getProperty ("duration", 0.0);
                if (! jumped && now - lastStreamDeckPosition < 1.0) continue;
            }
            if (name == "position") lastStreamDeckPosition = now;
            sent = json;
            patch->setProperty (p.name, p.value);
        }
    if (! patch->getProperties().isEmpty()) streamDeckBridge->publish ("patch", juce::JSON::toString (patchVar, true));
}

} // namespace nx

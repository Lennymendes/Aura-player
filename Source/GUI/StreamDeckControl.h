// Aura — Copyright (c) 2026 NextDSP. Proprietary, all rights reserved (see LICENSE).
// Pont local Stream Deck: the names the plugin sees (conversion axis, DSD handling, listening modes) and the wire badge.
#pragma once

#include "../Engine/PlaybackPlan.h"
#include "../DSP/StudioTools.h"
#include "../Core/Text.h"
#include <cmath>

namespace nx
{

namespace streamdeck
{
    /** The conversion axis of the Stream Deck (one value cycled): native, dxd, xzAutomatic, dsd64, dsd128, dsd256. */
    inline juce::String conversionMode (const EngineSettings& s)
    {
        if (s.pcmToDsd == EngineSettings::xzAutomatic) return "xzAutomatic";
        if (s.pcmToDsd == 64 || s.pcmToDsd == 128 || s.pcmToDsd == 256) return "dsd" + juce::String (s.pcmToDsd);
        return s.upsampleToDxd ? "dxd" : "native";
    }

    inline juce::StringArray conversionModes() { return { "native", "dxd", "xzAutomatic", "dsd64", "dsd128", "dsd256" }; }

    inline juce::String conversionLabel (const juce::String& id)
    {
        if (id == "native") return "Natif"_t;
        if (id == "dxd") return "DXD";
        if (id == "xzAutomatic") return "XZ Automatic";
        return id.toUpperCase().replace ("DSD", "PCM -> DSD");
    }

    inline juce::String dsdHandling (DsdMode m)
    {
        switch (m)
        {
            case DsdMode::Native:       return "native";
            case DsdMode::DoP:          return "dop";
            case DsdMode::ConvertToPcm: return "dxd";
            case DsdMode::Auto:         break;
        }
        return "auto";
    }

    inline juce::String monitorMode (StudioToolsState::Monitor m)
    {
        switch (m)
        {
            case StudioToolsState::Monitor::Mono:     return "mono";
            case StudioToolsState::Monitor::MidSolo:  return "mid";
            case StudioToolsState::Monitor::SideSolo: return "side";
            case StudioToolsState::Monitor::Stereo:   break;
        }
        return "stereo";
    }

    /** "352,8" / "96": a rate in kHz the French way, without the unit. */
    inline juce::String khz (double hz) { return formatRate (hz).upToFirstOccurrenceOf (" ", false, false); }

    inline juce::var nullable (double v) { return std::isfinite (v) ? juce::var (v) : juce::var(); }

    /** What reaches the DAC, for the keys: "DXD 384 kHz", "DSD256 DoP", "DSD128", "24 / 96 kHz". */
    struct Wire
    {
        juce::String badge, kind, dsdRate, transport = "none";   // kind: PCM / DXD / DSD; transport: native / DoP / none
        int bits = 0, dsdMultiple = 0;
        double outputRate = 0.0;                                   // Hz (DSD: the bit rate)
    };
    inline Wire describeWire (const PlaybackPlan& plan, int deviceBits)
    {
        Wire w;
        const bool dop = plan.wire == WireFormat::DoP, native = plan.wire == WireFormat::NativeDsd;
        w.dsdMultiple = dop ? (int) std::lround (plan.deviceRate * 16.0 / 44100.0) : native ? (int) std::lround (plan.deviceRate / 44100.0) : 0;
        w.outputRate = plan.deviceRate * (dop ? 16.0 : 1.0);
        if (w.dsdMultiple > 0)
        {
            w.kind = "DSD";
            w.bits = 1;
            w.dsdRate = "DSD" + juce::String (w.dsdMultiple);
            w.transport = dop ? "DoP" : "native";
            w.badge = w.dsdRate + (dop ? " DoP" : "");
            return w;
        }
        w.bits = plan.conversion == PlaybackPlan::Conversion::None && ! plan.source.isDsd() ? plan.source.bitsPerSample : (deviceBits > 0 ? deviceBits : 32);
        if (plan.deviceRate >= 352800.0) { w.kind = "DXD"; w.badge = "DXD " + khz (plan.deviceRate) + " kHz"; }
        else { w.kind = "PCM"; w.badge = juce::String (w.bits) + " / " + khz (plan.deviceRate) + " kHz"; }
        return w;
    }
}


} // namespace nx

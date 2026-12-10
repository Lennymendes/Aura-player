// A snapshot shaped like Aura's /api/streamdeck/state (StreamDeckControl.cpp).
import type { AuraState } from "../src/bridge.ts";

export function auraState (over: Partial<Record<string, Record<string, unknown>>> = {}): AuraState
{
    const base: AuraState = {
        bridge: { version: 1, app: "Aura 1.0.0" },
        license: { edition: "premium" },
        transport: { state: "playing", title: "So What", artist: "Miles Davis", album: "Kind of Blue", shuffle: false, repeat: "off",
                     isFavorite: false, canFavorite: true, abLoop: "off", loopA: null, loopB: null, coverHash: "abc" },
        position: { position: 65, duration: 545, playing: true },
        telemetry: { active: true, codec: "FLAC", sourceSampleRateHz: 48000, outputSampleRateHz: 384000, bitDepth: 24, channels: 2,
                     streamKind: "DXD", dsdRate: "", dsdTransport: "none", formatBadge: "DXD 384 kHz", bitPerfect: false, dspActive: false,
                     quality: "Amélioré", preampDb: 0, truePeakDb: -0.8, dr: 12, dacName: "RME ADI-2 DAC", exclusiveMode: true, memoryPlay: true },
        conversion: { mode: "dxd", modes: ["native", "dxd", "xzAutomatic", "dsd64", "dsd128", "dsd256"],
                      available: ["native", "dxd", "xzAutomatic", "dsd64", "dsd128", "dsd256"], dsdHandling: "auto" },
        dsp: { modules: {
                   headphoneEq: { on: false, pro: false, locked: false, available: true }, parametricEq: { on: false, pro: false, locked: false, available: true },
                   convolution: { on: false, pro: true, locked: false, available: true }, e9ds: { on: true, pro: true, locked: false, available: true },
                   smartComfort: { on: false, pro: true, locked: false, available: true }, stageAir: { on: false, pro: true, locked: false, available: true },
                   crossfeed: { on: false, pro: false, locked: false, available: true }, autoTruePeak: { on: true, pro: false, locked: false, available: true },
                   invertPhase: { on: false, pro: false, locked: false, available: true }, dspAutoByDevice: { on: true, pro: true, locked: false, available: true } },
               monitorMode: "stereo", monitorModes: ["stereo", "mono", "mid", "side"], preset: "user.salon", presetName: "Salon", dirty: true,
               presets: [{ id: "builtin.bitperfect", name: "Bit-Perfect", pro: false }, { id: "user.salon", name: "Salon", pro: true },
                         { id: "user.casque", name: "Casque", pro: true }] },
        replayGain: { mode: "album", modes: ["off", "album", "track", "auto"], applyToDsd: false, appliedGainDb: -6.5 },
        volume: { volume: 50, volumeDb: -18.1, muted: false, bitPerfect: false, volumeLocked: false, lockReason: "" },
        sleep: { active: true, mode: "minutes", remainingSeconds: 1455, durations: ["15", "30", "45", "60"] },
        views: { lyricsVisible: false, lyricsOffsetMs: 0, immersiveActive: false, immersiveStyle: "split",
                 immersiveStyles: ["split", "centered", "minimal", "solarium", "deck"], studioViewVisible: false, miniPlayerVisible: false,
                 animatedCovers: false, streamerMode: false, window: true },
        devices: { list: ["Haut-parleurs MacBook", "RME ADI-2 DAC", "Merging Anubis"], active: "RME ADI-2 DAC", exclusive: true, memoryPlay: true,
                   hardwareFamily: "rme", hardwareProfiles: ["High Precision DoP", "Velvet DXD"], hardwareProfile: 1 }
    };
    for (const [k, v] of Object.entries (over)) base[k] = { ...base[k], ...v };
    return base;
}

export function freeState (): AuraState
{
    const s = auraState ({ license: { edition: "free" }, conversion: { mode: "native", available: ["native"] } });
    const modules = s.dsp.modules as Record<string, Record<string, unknown>>;
    for (const m of Object.values (modules)) if (m.pro) { m.locked = true; m.on = false; }
    return s;
}

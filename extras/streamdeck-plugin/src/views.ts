// Aura — Copyright (c) 2026 NextDSP. What each action shows and sends, from Aura's state and the action's settings:
// pure functions (no Stream Deck), so that every key and dial can be tested without a device.
import type { AuraState, BridgeStatus } from "./bridge.ts";
import { formatDb, formatTime, type IconName, type KeyView } from "./render.ts";

export type Settings = Record<string, unknown>;
export type Command = { c: string; params?: Record<string, string | number | boolean> };
/** The $B1 layout of a Stream Deck+ dial: title, icon, value, indicator (0..100). */
export type DialView = { title: string; value: string; icon: IconName; indicator?: number; tone?: KeyView["tone"]; pro?: boolean };

type Section = Record<string, unknown>;
const sec = (s: AuraState, name: string): Section => (s[name] ?? {}) as Section;
const str = (v: unknown, d = ""): string => (typeof v === "string" ? v : v === undefined || v === null ? d : String (v));
const num = (v: unknown, d = 0): number => (typeof v === "number" && Number.isFinite (v) ? v : d);
const bool = (v: unknown): boolean => v === true;
const list = (v: unknown): string[] => (Array.isArray (v) ? v.map ((x) => str (x)) : []);
const premium = (s: AuraState) => str (sec (s, "license").edition) === "premium";

// ---------------------------------------------------------------------------------------------------------------------
// Labels (as in Aura)

export const moduleLabels: Record<string, string> = {
    headphoneEq: "OPRA / Casque", parametricEq: "EQ 20 bandes", convolution: "FIR 64 bits", e9ds: "E9DS",
    smartComfort: "Smart Comfort", stageAir: "Stage Air", crossfeed: "Crossfeed", autoTruePeak: "Auto-Headroom",
    invertPhase: "Polarité Ø", dspAutoByDevice: "Profils par DAC"
};
export const monitorLabels: Record<string, string> = { stereo: "Stéréo", mono: "Mono", mid: "Mid", side: "Side" };
export const conversionLabels: Record<string, string> = {
    native: "Natif", dxd: "DXD", xzAutomatic: "XZ Auto", dsd64: "DSD64", dsd128: "DSD128", dsd256: "DSD256"
};
export const replayGainLabels: Record<string, string> = { off: "Off", album: "Album", track: "Piste", auto: "Auto" };
export const styleLabels: Record<string, string> = {
    split: "Classique", centered: "Sonoma", minimal: "Minimaliste", solarium: "Solarium", deck: "Spectrum Deck"
};
const premiumStyles = new Set (["solarium", "deck"]);

/** The next item of a list (wrapping), or the first. */
export function step<T> (items: T[], current: T, dir: number): T | undefined
{
    if (items.length === 0) return undefined;
    const i = items.indexOf (current);
    if (i < 0) return items[0];
    return items[((i + (dir < 0 ? -1 : 1)) % items.length + items.length) % items.length];
}

// ---------------------------------------------------------------------------------------------------------------------
// 1. Télémétrie audio

export function telemetryKey (s: AuraState, settings: Settings): KeyView
{
    const t = sec (s, "telemetry");
    if (! bool (t.active)) return { label: "Aura", value: "À l'arrêt", sub: str (t.dacName) || "—", icon: "wave", tone: "off" };
    const perfect = bool (t.bitPerfect);
    const tone = perfect ? "perfect" : bool (t.dspActive) ? "dsp" : "accent";
    const status = perfect ? "Bit-Perfect" : bool (t.dspActive) ? "DSP actif" : str (t.quality);
    if (str (settings.show) === "dac")
        return { label: status, value: str (t.dacName) || "DAC", sub: str (t.formatBadge), tone, active: perfect };
    if (str (settings.show) === "preamp")
    {
        const peak = t.truePeakDb === null || t.truePeakDb === undefined ? "" : `TP ${formatDb (num (t.truePeakDb))}`;
        return { label: "Préampli", value: formatDb (num (t.preampDb)), sub: peak || status, tone, active: bool (t.dspActive) };
    }
    const kind = str (t.streamKind);
    const badge = str (t.formatBadge);
    // "DXD 384 kHz" -> label DXD + value "384 kHz"; "DSD256 DoP" stays whole; "24 / 96 kHz" -> PCM
    const value = kind === "DXD" ? badge.replace (/^DXD\s*/, "") : badge;
    return { label: kind === "DSD" ? str (t.dsdTransport) === "DoP" ? "DSD · DoP" : "DSD natif" : kind, value, sub: status, tone, active: perfect };
}

export function telemetryDial (s: AuraState): DialView
{
    const t = sec (s, "telemetry");
    if (! bool (t.active)) return { title: "Aura", value: "À l'arrêt", icon: "wave", tone: "off" };
    const perfect = bool (t.bitPerfect);
    return { title: perfect ? "Bit-Perfect" : bool (t.dspActive) ? "DSP actif" : str (t.quality), value: str (t.formatBadge), icon: "wave",
             tone: perfect ? "perfect" : "dsp" };
}

// ---------------------------------------------------------------------------------------------------------------------
// 2. Module AURA DSP

export function moduleKey (s: AuraState, settings: Settings): KeyView
{
    const id = str (settings.module, "crossfeed");
    const modules = (sec (s, "dsp").modules ?? {}) as AuraState;
    const m = sec (modules, id);
    const on = bool (m.on), locked = bool (m.locked);
    const available = m.available !== false;
    return {
        label: moduleLabels[id] ?? id, value: locked ? "Premium" : ! available ? "Indisponible" : on ? "Activé" : "Coupé",
        icon: id === "headphoneEq" ? "headphones" : "eq", tone: on ? "dsp" : "off", active: on, pro: bool (m.pro) && ! premium (s)
    };
}

export function moduleCommand (settings: Settings): Command
{
    return { c: "toggleDspModule", params: { module: str (settings.module, "crossfeed") } };
}

// ---------------------------------------------------------------------------------------------------------------------
// 3. Écoute Stéréo / Mono / Mid / Side

export function monitorKey (s: AuraState, settings: Settings): KeyView
{
    const cur = str (sec (s, "dsp").monitorMode, "stereo");
    const target = str (settings.mode, "cycle");
    const label = monitorLabels[cur] ?? cur;
    if (target !== "cycle") return { label: "Écoute", value: monitorLabels[target] ?? target, icon: "monitor", active: cur === target, tone: cur === target && target !== "stereo" ? "dsp" : "accent" };
    return { label: "Écoute", value: label, icon: "monitor", tone: cur === "stereo" ? "accent" : "dsp", active: cur !== "stereo" };
}

export function monitorCommand (settings: Settings): Command
{
    const target = str (settings.mode, "cycle");
    return target === "cycle" ? { c: "cycleMonitorMode" } : { c: "setMonitorMode", params: { mode: target } };
}

export function monitorDial (s: AuraState): DialView
{
    const modes = list (sec (s, "dsp").monitorModes);
    const cur = str (sec (s, "dsp").monitorMode, "stereo");
    return { title: "Écoute", value: monitorLabels[cur] ?? cur, icon: "monitor", indicator: modes.length > 1 ? (100 * Math.max (0, modes.indexOf (cur))) / (modes.length - 1) : 0,
             tone: cur === "stereo" ? "accent" : "dsp" };
}

// ---------------------------------------------------------------------------------------------------------------------
// 4. Préréglage AURA DSP

type Preset = { id: string; name: string; pro: boolean };
export function presets (s: AuraState): Preset[]
{
    const raw = sec (s, "dsp").presets;
    return Array.isArray (raw) ? raw.map ((p) => ({ id: str ((p as Section).id), name: str ((p as Section).name), pro: bool ((p as Section).pro) })) : [];
}

export const bitPerfectId = "builtin.bitperfect";

export function presetKey (s: AuraState, settings: Settings): KeyView
{
    const dsp = sec (s, "dsp");
    const active = str (dsp.preset);
    const dirty = bool (dsp.dirty);
    const id = str (settings.preset);
    if (id)
    {
        const p = presets (s).find ((x) => x.id === id);
        const on = active === id;
        return { label: "Préréglage", value: (p?.name ?? "—") + (on && dirty ? " *" : ""), icon: "stack", active: on,
                 tone: id === bitPerfectId ? "perfect" : "dsp", pro: (p?.pro ?? false) && ! premium (s) };
    }
    return { label: "Préréglage", value: active ? str (dsp.presetName) + (dirty ? " *" : "") : "Aucun", icon: "stack", tone: active === bitPerfectId ? "perfect" : "dsp", active: active !== "" };
}

export function presetCommand (settings: Settings): Command
{
    const id = str (settings.preset);
    if (! id) return { c: "cycleDspPreset" };
    return id === bitPerfectId ? { c: "activateBitPerfect" } : { c: "applyDspPreset", params: { id } };
}

/** The dial browses without applying (the selection is local to the dial); a push applies it. */
export function presetDial (s: AuraState, selected: string | undefined): DialView
{
    const all = presets (s);
    const dsp = sec (s, "dsp");
    const id = selected ?? str (dsp.preset);
    const p = all.find ((x) => x.id === id);
    const pending = selected !== undefined && selected !== str (dsp.preset);
    return { title: pending ? "Préréglage · clic pour appliquer" : "Préréglage", value: (p?.name ?? "Aucun") + (! pending && bool (dsp.dirty) ? " *" : ""),
             icon: "stack", indicator: all.length > 1 ? (100 * Math.max (0, all.findIndex ((x) => x.id === id))) / (all.length - 1) : 0,
             tone: pending ? "warn" : id === bitPerfectId ? "perfect" : "dsp", pro: (p?.pro ?? false) && ! premium (s) };
}

export function presetBrowse (s: AuraState, selected: string | undefined, ticks: number): string | undefined
{
    const ids = presets (s).map ((p) => p.id);
    return step (ids, selected ?? str (sec (s, "dsp").preset), ticks);
}

// ---------------------------------------------------------------------------------------------------------------------
// 5. Conversion / XZ Automatic / DSD

export function conversionKey (s: AuraState, settings: Settings): KeyView
{
    const c = sec (s, "conversion");
    const cur = str (c.mode, "native");
    const target = str (settings.mode, "cycle");
    const available = list (c.available);
    if (target !== "cycle")
        return { label: "Conversion", value: conversionLabels[target] ?? target, icon: "convert", active: cur === target,
                 tone: target === "native" ? "perfect" : "dsp", pro: ! available.includes (target) };
    return { label: "Conversion", value: conversionLabels[cur] ?? cur, icon: "convert", tone: cur === "native" ? "perfect" : "dsp", active: cur !== "native",
             pro: available.length <= 1 };
}

export function conversionCommand (settings: Settings): Command
{
    const target = str (settings.mode, "cycle");
    return target === "cycle" ? { c: "cycleConversionMode" } : { c: "setConversionMode", params: { mode: target } };
}

export function conversionDial (s: AuraState, selected: string | undefined): DialView
{
    const c = sec (s, "conversion");
    const modes = list (c.modes);
    const cur = str (c.mode, "native");
    const id = selected ?? cur;
    const pending = selected !== undefined && selected !== cur;
    return { title: pending ? "Conversion · clic pour appliquer" : "Conversion", value: conversionLabels[id] ?? id, icon: "convert",
             indicator: modes.length > 1 ? (100 * Math.max (0, modes.indexOf (id))) / (modes.length - 1) : 0,
             tone: pending ? "warn" : id === "native" ? "perfect" : "dsp", pro: ! list (c.available).includes (id) };
}

export function conversionBrowse (s: AuraState, selected: string | undefined, ticks: number): string | undefined
{
    const c = sec (s, "conversion");
    return step (list (c.modes), selected ?? str (c.mode, "native"), ticks);
}

// ---------------------------------------------------------------------------------------------------------------------
// 6. Sortie DAC & moteur

export function outputKey (s: AuraState, settings: Settings): KeyView
{
    const d = sec (s, "devices");
    const target = str (settings.target, "dac");
    if (target === "exclusive")
        return { label: "Mode exclusif", value: bool (d.exclusive) ? "Activé" : "Coupé", icon: "lock", active: bool (d.exclusive), tone: "perfect", pro: ! premium (s) };
    if (target === "memoryPlay")
        return { label: "Memory Play", value: bool (d.memoryPlay) ? "Activé" : "Coupé", icon: "chip", active: bool (d.memoryPlay), tone: "perfect" };
    if (target === "hardwareProfile")
    {
        const names = list (d.hardwareProfiles);
        const i = num (d.hardwareProfile, -1);
        return { label: str (d.hardwareFamily).toUpperCase() || "Profil", value: i >= 0 && names[i] ? names[i] : "Aucun", icon: "chip", tone: "accent",
                 active: i >= 0, pro: ! premium (s) };
    }
    const device = str (settings.device);
    const active = str (d.active);
    if (device) return { label: "Sortie", value: device, icon: "chip", active: device === active, tone: "perfect", sub: device === active ? "active" : "" };
    return { label: "Sortie", value: active || "—", icon: "chip", tone: "perfect", active: true };
}

export function outputCommand (settings: Settings): Command
{
    const target = str (settings.target, "dac");
    if (target === "exclusive") return { c: "toggleExclusiveMode" };
    if (target === "memoryPlay") return { c: "toggleMemoryPlay" };
    if (target === "hardwareProfile") return { c: "cycleHardwareProfile" };
    const device = str (settings.device);
    return device ? { c: "setOutputDevice", params: { name: device } } : { c: "cycleOutputDevice" };
}

export function outputDial (s: AuraState, selected: string | undefined): DialView
{
    const d = sec (s, "devices");
    const devices = list (d.list);
    const active = str (d.active);
    const id = selected ?? active;
    const pending = selected !== undefined && selected !== active;
    return { title: pending ? "DAC · clic pour choisir" : "Sortie DAC", value: id || "—", icon: "chip",
             indicator: devices.length > 1 ? (100 * Math.max (0, devices.indexOf (id))) / (devices.length - 1) : 0, tone: pending ? "warn" : "perfect" };
}

export function outputBrowse (s: AuraState, selected: string | undefined, ticks: number): string | undefined
{
    const d = sec (s, "devices");
    return step (list (d.list), selected ?? str (d.active), ticks);
}

// ---------------------------------------------------------------------------------------------------------------------
// 7. ReplayGain

export function replayGainKey (s: AuraState, settings: Settings): KeyView
{
    const rg = sec (s, "replayGain");
    const cur = str (rg.mode, "off");
    const target = str (settings.mode, "cycle");
    const gain = rg.appliedGainDb === null || rg.appliedGainDb === undefined ? "aucun gain" : formatDb (num (rg.appliedGainDb));
    if (target !== "cycle")
        return { label: "ReplayGain", value: replayGainLabels[target] ?? target, sub: cur === target ? gain : "", icon: "gain", active: cur === target,
                 tone: target === "off" ? "perfect" : "dsp" };
    return { label: "ReplayGain", value: replayGainLabels[cur] ?? cur, sub: cur === "off" ? "bit-perfect" : gain, icon: "gain",
             tone: cur === "off" ? "perfect" : "dsp", active: cur !== "off" };
}

export function replayGainCommand (settings: Settings): Command
{
    const target = str (settings.mode, "cycle");
    return target === "cycle" ? { c: "cycleReplayGainMode" } : { c: "setReplayGainMode", params: { mode: target } };
}

// ---------------------------------------------------------------------------------------------------------------------
// 8. Minuterie de veille

export const longPressMs = 600;

function sleepText (s: AuraState): { value: string; sub: string; active: boolean; seconds: number }
{
    const sl = sec (s, "sleep");
    const mode = str (sl.mode, "off");
    const seconds = num (sl.remainingSeconds, 0);
    if (mode === "minutes" || mode === "clock") return { value: formatTime (seconds), sub: "avant l'arrêt", active: true, seconds };
    if (mode === "endOfTrack") return { value: "Fin morceau", sub: "arrêt prévu", active: true, seconds: 0 };
    if (mode === "endOfAlbum") return { value: "Fin album", sub: "arrêt prévu", active: true, seconds: 0 };
    return { value: "Off", sub: "15 · 30 · 45 · 60", active: false, seconds: 0 };
}

export function sleepKey (s: AuraState): KeyView
{
    const t = sleepText (s);
    return { label: "Veille", value: t.value, sub: t.sub, icon: "moon", active: t.active, tone: t.active ? "warn" : "off",
             progress: t.seconds > 0 ? Math.min (1, t.seconds / 3600) : undefined };
}

/** A short press cycles 15 / 30 / 45 / 60 / off; a long one (>= 600 ms) stops the timer. */
export function sleepRelease (heldMs: number): Command
{
    return heldMs >= longPressMs ? { c: "setSleepTimer", params: { value: "off" } } : { c: "cycleSleepTimer" };
}

export function sleepDial (s: AuraState): DialView
{
    const t = sleepText (s);
    return { title: "Minuterie", value: t.value, icon: "moon", indicator: t.seconds > 0 ? Math.min (100, (100 * t.seconds) / 3600) : 0, tone: t.active ? "warn" : "off" };
}

export function sleepRotate (ticks: number): Command { return { c: "adjustSleepTimer", params: { minutes: 5 * ticks } }; }

export function sleepPush (s: AuraState): Command
{
    return sleepText (s).active ? { c: "setSleepTimer", params: { value: "off" } } : { c: "setSleepTimer", params: { value: "30" } };
}

// ---------------------------------------------------------------------------------------------------------------------
// 9. Volume

function volumeText (s: AuraState): { value: string; sub: string; locked: boolean; level: number }
{
    const vol = sec (s, "volume");
    const level = num (vol.volume, 100);
    if (bool (vol.volumeLocked))
        return { value: "FIXE", sub: str (vol.lockReason) === "dop" ? "DSD DoP" : "DSD Direct", locked: true, level: 100 };
    if (bool (vol.muted)) return { value: "Muet", sub: "", locked: false, level: 0 };
    if (bool (vol.bitPerfect)) return { value: "0 dB", sub: "Bit-Perfect", locked: false, level: 100 };
    return { value: formatDb (num (vol.volumeDb)), sub: `${Math.round (level)} %`, locked: false, level };
}

export function volumeKey (s: AuraState, settings: Settings): KeyView
{
    const t = volumeText (s);
    const role = str (settings.role, "up");
    const label = role === "mute" ? "Muet" : role === "down" ? "Volume −" : "Volume +";
    if (t.locked) return { label, value: t.value, sub: t.sub, icon: "lock", tone: "warn" };
    return { label, value: t.value, sub: t.sub, icon: role === "mute" || t.value === "Muet" ? "mute" : "volume",
             tone: t.sub === "Bit-Perfect" ? "perfect" : "accent", active: role === "mute" && t.value === "Muet", progress: t.level / 100 };
}

export function volumeStep (settings: Settings): number { return num (Number (settings.step), 1) === 0.5 ? 0.5 : 1; }

export function volumeCommand (settings: Settings): Command
{
    const role = str (settings.role, "up");
    if (role === "mute") return { c: "toggleMute" };
    return { c: "adjustVolume", params: { db: (role === "down" ? -1 : 1) * volumeStep (settings) } };
}

export function volumeDial (s: AuraState): DialView
{
    const t = volumeText (s);
    return { title: t.locked ? "Volume verrouillé" : "Volume", value: t.locked ? `${t.value} · ${t.sub}` : t.value, icon: t.locked ? "lock" : t.value === "Muet" ? "mute" : "volume",
             indicator: t.level, tone: t.locked ? "warn" : t.sub === "Bit-Perfect" ? "perfect" : "accent" };
}

export function volumeRotate (settings: Settings, ticks: number): Command
{
    return { c: "adjustVolume", params: { db: ticks * volumeStep (settings) } };
}

// ---------------------------------------------------------------------------------------------------------------------
// 10. Transport & favori

export const transportRoles = ["playPause", "previous", "next", "stop", "shuffle", "repeat", "favorite"] as const;

export function transportKey (s: AuraState, settings: Settings): KeyView
{
    const t = sec (s, "transport");
    const role = str (settings.role, "playPause");
    const playing = str (t.state) === "playing";
    switch (role)
    {
        case "previous": return { value: "Précédent", icon: "previous" };
        case "next":     return { value: "Suivant", icon: "next" };
        case "stop":     return { value: "Stop", icon: "stop", tone: str (t.state) === "stopped" ? "off" : "accent" };
        case "shuffle":  return { value: bool (t.shuffle) ? "Aléatoire" : "Dans l'ordre", icon: "shuffle", active: bool (t.shuffle), tone: bool (t.shuffle) ? "accent" : "off" };
        case "repeat":
        {
            const r = str (t.repeat, "off");
            return { value: r === "one" ? "Répéter 1" : r === "all" ? "Répéter tout" : "Sans répétition", icon: "repeat", active: r !== "off", tone: r === "off" ? "off" : "accent" };
        }
        case "favorite":
            return { value: bool (t.isFavorite) ? "Favori" : "Ajouter", icon: bool (t.isFavorite) ? "heartFilled" : "heart", active: bool (t.isFavorite),
                     tone: bool (t.canFavorite) ? "accent" : "off", sub: str (t.title) };
        default:
            return { value: playing ? "Pause" : "Lecture", sub: str (t.title), icon: playing ? "pause" : "play", active: playing };
    }
}

export function transportCommand (settings: Settings): Command
{
    const role = str (settings.role, "playPause");
    const c: Record<string, string> = { playPause: "playPause", previous: "previous", next: "next", stop: "stop", shuffle: "toggleShuffle",
                                        repeat: "cycleRepeat", favorite: "toggleFavorite" };
    return { c: c[role] ?? "playPause" };
}

/** The position now: the last one sent (once a second) + the time since, while playing. */
export function livePosition (s: AuraState, receivedAt: number, now: number): number
{
    const p = sec (s, "position");
    const pos = num (p.position) + (bool (p.playing) ? Math.max (0, now - receivedAt) / 1000 : 0);
    const dur = num (p.duration);
    return dur > 0 ? Math.min (pos, dur) : pos;
}

export function transportDial (s: AuraState, position: number): DialView
{
    const t = sec (s, "transport");
    const dur = num (sec (s, "position").duration);
    return { title: str (t.title) || "Aura", value: dur > 0 ? `${formatTime (position)} / ${formatTime (dur)}` : formatTime (position),
             icon: str (t.state) === "playing" ? "play" : "pause", indicator: dur > 0 ? (100 * position) / dur : 0 };
}

export function seekRotate (ticks: number): Command { return { c: "seek", params: { d: 5 * ticks } }; }

// ---------------------------------------------------------------------------------------------------------------------
// 11. Boucle A-B & paroles

export function loopLyricsKey (s: AuraState, settings: Settings): KeyView
{
    const role = str (settings.role, "loop");
    const views = sec (s, "views");
    const offset = num (views.lyricsOffsetMs);
    const offsetText = `${offset > 0 ? "+" : ""}${offset} ms`;
    if (role === "lyrics")
        return { label: "Paroles", value: bool (views.lyricsVisible) ? "Affichées" : "Masquées", icon: "lyrics", active: bool (views.lyricsVisible),
                 tone: bool (views.window) ? "accent" : "off", sub: bool (views.window) ? "" : "fenêtre fermée" };
    if (role === "offsetUp" || role === "offsetDown" || role === "offsetReset")
        return { label: role === "offsetReset" ? "Décalage · zéro" : role === "offsetUp" ? "Paroles +100 ms" : "Paroles −100 ms", value: offsetText,
                 icon: "lyrics", active: offset !== 0 };
    const t = sec (s, "transport");
    const loop = str (t.abLoop, "off");
    if (loop === "active") return { label: "Boucle", value: "A ↔ B", sub: `${formatTime (num (t.loopA))} → ${formatTime (num (t.loopB))}`, icon: "loop", active: true, tone: "warn" };
    if (loop === "a_set") return { label: "Boucle", value: "A —", sub: `${formatTime (num (t.loopA))} → B ?`, icon: "loop", active: true, tone: "accent" };
    return { label: "Boucle", value: "Off", sub: "A puis B", icon: "loop", tone: "off" };
}

export function loopLyricsCommand (settings: Settings): Command
{
    switch (str (settings.role, "loop"))
    {
        case "lyrics": return { c: "toggleLyrics" };
        case "offsetUp": return { c: "adjustLyricsOffset", params: { ms: 100 } };
        case "offsetDown": return { c: "adjustLyricsOffset", params: { ms: -100 } };
        case "offsetReset": return { c: "resetLyricsOffset" };
        default: return { c: "stepABLoop" };
    }
}

export function lyricsOffsetDial (s: AuraState): DialView
{
    const offset = num (sec (s, "views").lyricsOffsetMs);
    return { title: "Décalage des paroles", value: `${offset > 0 ? "+" : ""}${offset} ms`, icon: "lyrics", indicator: 50 + Math.max (-50, Math.min (50, offset / 100)),
             tone: offset === 0 ? "accent" : "warn" };
}

export function lyricsOffsetRotate (ticks: number): Command { return { c: "adjustLyricsOffset", params: { ms: 100 * ticks } }; }

// ---------------------------------------------------------------------------------------------------------------------
// 12. Vues & visuels

export function viewsKey (s: AuraState, settings: Settings): KeyView
{
    const views = sec (s, "views");
    const role = str (settings.role, "immersive");
    const noWindow = ! bool (views.window);
    const style = str (views.immersiveStyle, "split");
    const onOff = (on: boolean) => (on ? "Activé" : "Coupé");
    switch (role)
    {
        case "studioView":
            return { label: "Studio View", value: onOff (bool (views.studioViewVisible)), icon: "view", active: bool (views.studioViewVisible), pro: ! premium (s),
                     tone: noWindow ? "off" : "accent" };
        case "miniPlayer":
            return { label: "Lecteur flottant", value: onOff (bool (views.miniPlayerVisible)), icon: "view", active: bool (views.miniPlayerVisible), tone: noWindow ? "off" : "accent" };
        case "animatedCovers":
        {
            // Streamer mode keeps covers still; "disponible": this album's folder has an animated cover
            if (bool (views.animatedCoversBlocked)) return { label: "Pochettes animées", value: "Coupé", sub: "mode Streamer", icon: "view", tone: "off" };
            const on = bool (views.animatedCovers);
            return { label: "Pochettes animées", value: onOff (on), sub: bool (views.animatedCoverAvailable) ? "disponible" : "", icon: "view", active: on,
                     tone: "accent" };
        }
        case "streamerMode":
            return { label: "Mode Streamer", value: onOff (bool (views.streamerMode)), icon: "view", active: bool (views.streamerMode), tone: "warn" };
        case "cycleStyle":
            return { label: "Style immersif", value: styleLabels[style] ?? style, icon: "view", active: bool (views.immersiveActive) };
        default:
            return { label: "Vue immersive", value: onOff (bool (views.immersiveActive)), sub: styleLabels[style] ?? style, icon: "view",
                     active: bool (views.immersiveActive), tone: noWindow ? "off" : "accent" };
    }
}

export function viewsCommand (settings: Settings): Command
{
    const c: Record<string, string> = { immersive: "toggleImmersive", studioView: "toggleStudioView", miniPlayer: "toggleMiniPlayer",
                                        animatedCovers: "toggleAnimatedCovers", streamerMode: "toggleStreamerMode", cycleStyle: "cycleImmersiveStyle" };
    return { c: c[str (settings.role, "immersive")] ?? "toggleImmersive" };
}

export function viewsDial (s: AuraState): DialView
{
    const views = sec (s, "views");
    const styles = list (views.immersiveStyles);
    const style = str (views.immersiveStyle, "split");
    return { title: bool (views.immersiveActive) ? "Vue immersive · activée" : "Vue immersive", value: styleLabels[style] ?? style, icon: "view",
             indicator: styles.length > 1 ? (100 * Math.max (0, styles.indexOf (style))) / (styles.length - 1) : 0,
             pro: premiumStyles.has (style) && ! premium (s) };
}

export function stylesRotate (ticks: number): Command { return { c: "cycleImmersiveStyle", params: { dir: ticks < 0 ? -1 : 1 } }; }

// ---------------------------------------------------------------------------------------------------------------------
// Property inspector: the lists Aura knows (sent by the plugin, the inspector cannot read streamdeck.json)

export function inspectorPayload (s: AuraState, status: BridgeStatus)
{
    const d = sec (s, "devices");
    const c = sec (s, "conversion");
    const modules = (sec (s, "dsp").modules ?? {}) as AuraState;
    return {
        type: "aura",
        status,
        edition: str (sec (s, "license").edition, "free"),
        app: str (sec (s, "bridge").app),
        presets: presets (s).map ((p) => ({ value: p.id, label: p.name, pro: p.pro && ! premium (s) })),
        devices: list (d.list).map ((x) => ({ value: x, label: x })),
        activeDevice: str (d.active),
        hardwareProfiles: list (d.hardwareProfiles).map ((x, i) => ({ value: String (i), label: x })),
        modules: Object.keys (moduleLabels).map ((id) => ({ value: id, label: moduleLabels[id], pro: bool (sec (modules, id).pro) && ! premium (s) })),
        conversions: list (c.modes).map ((m) => ({ value: m, label: conversionLabels[m] ?? m, pro: ! list (c.available).includes (m) })),
        styles: list (sec (s, "views").immersiveStyles).map ((x) => ({ value: x, label: styleLabels[x] ?? x, pro: premiumStyles.has (x) && ! premium (s) }))
    };
}

// ---------------------------------------------------------------------------------------------------------------------
// Offline / result helpers

export function offlineDial (status: BridgeStatus): DialView
{
    return { title: "Aura", value: status === "unauthorized" ? "Jeton refusé" : status === "unreachable" ? "Ne répond pas" : "Hors ligne", icon: "offline", tone: "off" };
}

export { formatTime };

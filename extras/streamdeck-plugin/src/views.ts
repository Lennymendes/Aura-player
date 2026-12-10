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
// Offline / result helpers

export function offlineDial (status: BridgeStatus): DialView
{
    return { title: "Aura", value: status === "unauthorized" ? "Jeton refusé" : status === "unreachable" ? "Ne répond pas" : "Hors ligne", icon: "offline", tone: "off" };
}

export { formatTime };

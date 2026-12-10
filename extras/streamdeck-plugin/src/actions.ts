// Aura — Copyright (c) 2026 NextDSP. The Stream Deck actions: thin glue between the SDK (keys, Stream Deck+ dials) and
// views.ts (what to show, what to send). Every visible key / dial is redrawn when Aura's state or the connection changes,
// only when its picture actually changes.
import { action, SingletonAction, type DialAction, type DialDownEvent, type DialRotateEvent, type DidReceiveSettingsEvent,
                     type KeyAction, type KeyDownEvent, type KeyUpEvent, type TouchTapEvent, type WillAppearEvent,
                     type WillDisappearEvent } from "@elgato/streamdeck";
import type { JsonObject } from "@elgato/utils";      // the SDK's own JSON types (a dependency of @elgato/streamdeck)
import { bridge } from "./connection.ts";
import { colours, dataUrl, iconSvg, renderKey, renderOffline, toneColour, type KeyView } from "./render.ts";
import * as v from "./views.ts";

type Instance = {
    action: KeyAction<JsonObject> | DialAction<JsonObject>;
    owner: AuraAction;
    settings: JsonObject;
    selected?: string;          // a dial browsing a list (preset, conversion, DAC) before the push applies it
    pressedAt?: number;
    drawn?: string;
};

const instances = new Map<string, Instance>();

/** Redraws every visible action (Aura's state or the connection changed). */
export function redrawAll (): void
{
    for (const inst of instances.values()) void draw (inst);
}

async function draw (inst: Instance): Promise<void>
{
    const online = bridge.status === "online";
    const state = bridge.state;
    if (inst.action.isDial())
    {
        const d = online ? inst.owner.dial (state, inst.settings, inst) : v.offlineDial (bridge.status);
        const colour = d.tone === "off" ? colours.dim : toneColour (d.tone);
        const feedback = {
            title: d.pro ? `${d.title} · PRO` : d.title,
            value: d.value,
            icon: dataUrl (iconSvg (d.icon, colour, 48)),
            indicator: Math.round (d.indicator ?? 0)
        };
        const key = JSON.stringify (feedback);
        if (key === inst.drawn) return;
        inst.drawn = key;
        await inst.action.setFeedback (feedback);
        return;
    }
    const svg = online ? renderKey (inst.owner.key (state, inst.settings)) : renderOffline (bridge.status, inst.owner.title);
    if (svg === inst.drawn) return;
    inst.drawn = svg;
    await inst.action.setImage (dataUrl (svg));
}

async function run (inst: Instance, cmd: v.Command | null): Promise<void>
{
    if (cmd === null) return;
    if (bridge.status !== "online")
    {
        bridge.reconnect();                     // Aura may just have started: try at once
        await inst.action.showAlert();
        return;
    }
    const r = await bridge.command (cmd.c, cmd.params ?? {});
    if (r.status !== "ok") await inst.action.showAlert();   // premium_required (PRO badge already shown), locked, unavailable
}

/** Base of the Aura actions: keys call press(), dials rotate() / push(). */
export type { Instance };

export abstract class AuraAction extends SingletonAction<JsonObject>
{
    abstract readonly title: string;
    abstract key (state: typeof bridge.state, settings: JsonObject): KeyView;
    abstract press (settings: JsonObject, inst: Instance): v.Command | null;
    /** The dial's display; by default the key's text. */
    dial (state: typeof bridge.state, settings: JsonObject, _inst: Instance): v.DialView
    {
        const k = this.key (state, settings);
        return { title: k.label ?? this.title, value: k.value, icon: k.icon ?? "wave", tone: k.tone, pro: k.pro };
    }
    rotate (_inst: Instance, _ticks: number): v.Command | null { return null; }
    push (inst: Instance): v.Command | null { return this.press (inst.settings, inst); }
    /** A key released after `heldMs` (long press: the sleep timer's « off »). Null: the press already acted. */
    release (_inst: Instance, _heldMs: number): v.Command | null { return null; }

    override async onWillAppear (ev: WillAppearEvent<JsonObject>): Promise<void>
    {
        const inst: Instance = { action: ev.action, owner: this, settings: ev.payload.settings };
        instances.set (ev.action.id, inst);
        await draw (inst);
    }

    override onWillDisappear (ev: WillDisappearEvent<JsonObject>): void
    {
        instances.delete (ev.action.id);
    }

    override async onDidReceiveSettings (ev: DidReceiveSettingsEvent<JsonObject>): Promise<void>
    {
        const inst = instances.get (ev.action.id);
        if (inst === undefined) return;
        inst.settings = ev.payload.settings;
        inst.selected = undefined;
        inst.drawn = undefined;
        await draw (inst);
    }

    override async onKeyDown (ev: KeyDownEvent<JsonObject>): Promise<void>
    {
        const inst = instances.get (ev.action.id);
        if (inst === undefined) return;
        inst.pressedAt = Date.now();
        await run (inst, this.press (inst.settings, inst));
    }

    override async onKeyUp (ev: KeyUpEvent<JsonObject>): Promise<void>
    {
        const inst = instances.get (ev.action.id);
        if (inst === undefined || inst.pressedAt === undefined) return;
        const held = Date.now() - inst.pressedAt;
        inst.pressedAt = undefined;
        await run (inst, this.release (inst, held));
    }

    override async onDialRotate (ev: DialRotateEvent<JsonObject>): Promise<void>
    {
        const inst = instances.get (ev.action.id);
        if (inst === undefined) return;
        const cmd = this.rotate (inst, ev.payload.ticks);
        if (cmd === null) { inst.drawn = undefined; await draw (inst); return; }   // browsing: shown at once, applied on push
        await run (inst, cmd);
    }

    override async onDialDown (ev: DialDownEvent<JsonObject>): Promise<void>
    {
        const inst = instances.get (ev.action.id);
        if (inst !== undefined) await run (inst, this.push (inst));
    }

    override async onTouchTap (ev: TouchTapEvent<JsonObject>): Promise<void>
    {
        const inst = instances.get (ev.action.id);
        if (inst !== undefined) await run (inst, this.push (inst));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// 1 - 6

@action ({ UUID: "com.nextdsp.aura.telemetry" })
export class TelemetryAction extends AuraAction
{
    readonly title = "Format";
    key (s: typeof bridge.state, settings: JsonObject) { return v.telemetryKey (s, settings); }
    override dial (s: typeof bridge.state) { return v.telemetryDial (s); }
    /** A press shows the next detail: format -> DAC -> préampli. */
    press (settings: JsonObject, inst: Instance): v.Command | null
    {
        const next = v.step (["format", "dac", "preamp"], String (settings.show ?? "format"), 1) ?? "format";
        inst.settings = { ...settings, show: next };
        void inst.action.setSettings (inst.settings);
        void draw (inst);
        return null;
    }
    override rotate (inst: Instance, ticks: number) { this.press (inst.settings, inst); void ticks; return null; }
    override push () { return null; }
}

@action ({ UUID: "com.nextdsp.aura.dsp-module" })
export class DspModuleAction extends AuraAction
{
    readonly title = "DSP";
    key (s: typeof bridge.state, settings: JsonObject) { return v.moduleKey (s, settings); }
    press (settings: JsonObject) { return v.moduleCommand (settings); }
}

@action ({ UUID: "com.nextdsp.aura.monitor" })
export class MonitorAction extends AuraAction
{
    readonly title = "Écoute";
    key (s: typeof bridge.state, settings: JsonObject) { return v.monitorKey (s, settings); }
    press (settings: JsonObject) { return v.monitorCommand (settings); }
    override dial (s: typeof bridge.state) { return v.monitorDial (s); }
    override rotate (_inst: Instance, ticks: number): v.Command { return { c: "cycleMonitorMode", params: { dir: ticks < 0 ? -1 : 1 } }; }
    override push (): v.Command { return { c: "setMonitorMode", params: { mode: "stereo" } }; }
}

@action ({ UUID: "com.nextdsp.aura.dsp-preset" })
export class DspPresetAction extends AuraAction
{
    readonly title = "Préréglage";
    key (s: typeof bridge.state, settings: JsonObject) { return v.presetKey (s, settings); }
    press (settings: JsonObject) { return v.presetCommand (settings); }
    override dial (s: typeof bridge.state, _settings: JsonObject, inst: Instance) { return v.presetDial (s, inst.selected); }
    override rotate (inst: Instance, ticks: number) { inst.selected = v.presetBrowse (bridge.state, inst.selected, ticks); return null; }
    override push (inst: Instance): v.Command | null
    {
        const id = inst.selected;
        inst.selected = undefined;
        if (id === undefined) return null;
        return id === v.bitPerfectId ? { c: "activateBitPerfect" } : { c: "applyDspPreset", params: { id } };
    }
}

@action ({ UUID: "com.nextdsp.aura.conversion" })
export class ConversionAction extends AuraAction
{
    readonly title = "Conversion";
    key (s: typeof bridge.state, settings: JsonObject) { return v.conversionKey (s, settings); }
    press (settings: JsonObject) { return v.conversionCommand (settings); }
    override dial (s: typeof bridge.state, _settings: JsonObject, inst: Instance) { return v.conversionDial (s, inst.selected); }
    override rotate (inst: Instance, ticks: number) { inst.selected = v.conversionBrowse (bridge.state, inst.selected, ticks); return null; }
    override push (inst: Instance): v.Command | null
    {
        const mode = inst.selected;
        inst.selected = undefined;
        return mode === undefined ? null : { c: "setConversionMode", params: { mode } };
    }
}

@action ({ UUID: "com.nextdsp.aura.output" })
export class OutputAction extends AuraAction
{
    readonly title = "Sortie";
    key (s: typeof bridge.state, settings: JsonObject) { return v.outputKey (s, settings); }
    press (settings: JsonObject) { return v.outputCommand (settings); }
    override dial (s: typeof bridge.state, _settings: JsonObject, inst: Instance) { return v.outputDial (s, inst.selected); }
    override rotate (inst: Instance, ticks: number) { inst.selected = v.outputBrowse (bridge.state, inst.selected, ticks); return null; }
    override push (inst: Instance): v.Command | null
    {
        const name = inst.selected;
        inst.selected = undefined;
        return name === undefined ? null : { c: "setOutputDevice", params: { name } };
    }
}

export const actions: AuraAction[] = [
    new TelemetryAction(), new DspModuleAction(), new MonitorAction(), new DspPresetAction(), new ConversionAction(), new OutputAction()
];

import { test } from "node:test";
import assert from "node:assert/strict";
import * as v from "../src/views.ts";
import { auraState, freeState } from "./fixtures.ts";

test ("1. telemetry: DXD 384 kHz, DSD256 DoP, PCM bit-perfect, stopped; DAC and preamp views", () =>
{
    const dxd = v.telemetryKey (auraState(), {});
    assert.deepEqual ([dxd.label, dxd.value, dxd.sub, dxd.tone], ["DXD", "384 kHz", "Amélioré", "accent"]);
    const dop = v.telemetryKey (auraState ({ telemetry: { streamKind: "DSD", formatBadge: "DSD256 DoP", dsdTransport: "DoP", bitPerfect: true } }), {});
    assert.deepEqual ([dop.label, dop.value, dop.sub, dop.tone, dop.active], ["DSD · DoP", "DSD256 DoP", "Bit-Perfect", "perfect", true]);
    const pcm = v.telemetryKey (auraState ({ telemetry: { streamKind: "PCM", formatBadge: "24 / 96 kHz", bitPerfect: true } }), {});
    assert.equal (pcm.value, "24 / 96 kHz");
    assert.equal (v.telemetryKey (auraState ({ telemetry: { active: false } }), {}).value, "À l'arrêt");
    assert.equal (v.telemetryKey (auraState(), { show: "dac" }).value, "RME ADI-2 DAC");
    assert.equal (v.telemetryKey (auraState ({ telemetry: { dspActive: true, preampDb: -3.5 } }), { show: "preamp" }).value, "-3,5 dB");
    assert.equal (v.telemetryDial (auraState()).value, "DXD 384 kHz");
});

test ("2. DSP module: on / off, PRO and locked in Free, the toggle command", () =>
{
    const e9 = v.moduleKey (auraState(), { module: "e9ds" });
    assert.deepEqual ([e9.label, e9.value, e9.active, e9.pro], ["E9DS", "Activé", true, false]);
    const free = v.moduleKey (freeState(), { module: "e9ds" });
    assert.deepEqual ([free.value, free.pro, free.active], ["Premium", true, false]);
    assert.equal (v.moduleKey (freeState(), { module: "crossfeed" }).pro, false);
    assert.deepEqual (v.moduleCommand ({ module: "stageAir" }), { c: "toggleDspModule", params: { module: "stageAir" } });
});

test ("3. listening: cycle or a direct mode; the dial resets to stereo", () =>
{
    assert.equal (v.monitorKey (auraState ({ dsp: { monitorMode: "side" } }), {}).value, "Side");
    assert.equal (v.monitorKey (auraState ({ dsp: { monitorMode: "mid" } }), { mode: "mid" }).active, true);
    assert.deepEqual (v.monitorCommand ({}), { c: "cycleMonitorMode" });
    assert.deepEqual (v.monitorCommand ({ mode: "mono" }), { c: "setMonitorMode", params: { mode: "mono" } });
    assert.equal (v.monitorDial (auraState ({ dsp: { monitorMode: "mono" } })).indicator, 100 / 3);
});

test ("4. presets: * when modified, Bit-Perfect free, the dial browses then applies", () =>
{
    assert.equal (v.presetKey (auraState(), {}).value, "Salon *");
    assert.equal (v.presetKey (auraState(), { preset: "user.casque" }).active, false);
    assert.equal (v.presetKey (freeState(), { preset: "user.casque" }).pro, true);
    assert.equal (v.presetKey (freeState(), { preset: "builtin.bitperfect" }).pro, false);
    assert.deepEqual (v.presetCommand ({ preset: "builtin.bitperfect" }), { c: "activateBitPerfect" });
    assert.deepEqual (v.presetCommand ({ preset: "user.casque" }), { c: "applyDspPreset", params: { id: "user.casque" } });
    const next = v.presetBrowse (auraState(), undefined, 1);
    assert.equal (next, "user.casque");
    assert.equal (v.presetDial (auraState(), next).title, "Préréglage · clic pour appliquer");
    assert.equal (v.presetBrowse (auraState(), next, 1), "builtin.bitperfect", "wraps");
});

test ("5. conversion: XZ Automatic and PCM -> DSD named as in Aura, PRO in Free", () =>
{
    assert.equal (v.conversionKey (auraState ({ conversion: { mode: "xzAutomatic" } }), {}).value, "XZ Auto");
    assert.equal (v.conversionKey (freeState(), { mode: "dsd256" }).pro, true);
    assert.equal (v.conversionKey (freeState(), { mode: "native" }).pro, false);
    assert.deepEqual (v.conversionCommand ({ mode: "dsd128" }), { c: "setConversionMode", params: { mode: "dsd128" } });
    assert.equal (v.conversionBrowse (auraState(), undefined, 1), "xzAutomatic");
    assert.equal (v.conversionBrowse (auraState(), undefined, -1), "native");
});

test ("6. output: a DAC, the next one, exclusive / Memory Play / hardware profile", () =>
{
    assert.equal (v.outputKey (auraState(), {}).value, "RME ADI-2 DAC");
    assert.equal (v.outputKey (auraState(), { device: "Merging Anubis" }).active, false);
    assert.deepEqual (v.outputCommand ({ device: "Merging Anubis" }), { c: "setOutputDevice", params: { name: "Merging Anubis" } });
    assert.deepEqual (v.outputCommand ({}), { c: "cycleOutputDevice" });
    assert.equal (v.outputKey (auraState(), { target: "hardwareProfile" }).value, "Velvet DXD");
    assert.equal (v.outputKey (freeState(), { target: "exclusive" }).pro, true);
    assert.equal (v.outputBrowse (auraState(), undefined, 1), "Merging Anubis");
});

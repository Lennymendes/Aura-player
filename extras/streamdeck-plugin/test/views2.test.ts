import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import vm from "node:vm";
import * as v from "../src/views.ts";
import { renderCover, renderKey } from "../src/render.ts";
import { auraState, freeState } from "./fixtures.ts";

test ("7. ReplayGain: mode and the gain applied, Off = bit-perfect", () =>
{
    const k = v.replayGainKey (auraState(), {});
    assert.deepEqual ([k.value, k.sub], ["Album", "-6,5 dB"]);
    assert.equal (v.replayGainKey (auraState ({ replayGain: { mode: "off", appliedGainDb: null } }), {}).sub, "bit-perfect");
    assert.deepEqual (v.replayGainCommand ({ mode: "track" }), { c: "setReplayGainMode", params: { mode: "track" } });
    assert.deepEqual (v.replayGainCommand ({}), { c: "cycleReplayGainMode" });
});

test ("8. sleep timer: live countdown 24:15, long press = off, dial ± 5 min", () =>
{
    assert.equal (v.sleepKey (auraState()).value, "24:15");
    assert.equal (v.sleepKey (auraState ({ sleep: { mode: "endOfAlbum", remainingSeconds: null } })).value, "Fin album");
    assert.equal (v.sleepKey (auraState ({ sleep: { mode: "off", active: false } })).value, "Off");
    assert.deepEqual (v.sleepRelease (200), { c: "cycleSleepTimer" });
    assert.deepEqual (v.sleepRelease (800), { c: "setSleepTimer", params: { value: "off" } });
    assert.deepEqual (v.sleepRotate (-2), { c: "adjustSleepTimer", params: { minutes: -10 } });
    assert.deepEqual (v.sleepPush (auraState()), { c: "setSleepTimer", params: { value: "off" } });
    assert.deepEqual (v.sleepPush (auraState ({ sleep: { mode: "off" } })), { c: "setSleepTimer", params: { value: "30" } });
});

test ("9. volume: dB steps, 0 dB bit-perfect, FIXE when DoP / DSD Direct", () =>
{
    assert.equal (v.volumeKey (auraState(), {}).value, "-18,1 dB");
    assert.deepEqual (v.volumeCommand ({ role: "down", step: "0.5" }), { c: "adjustVolume", params: { db: -0.5 } });
    assert.deepEqual (v.volumeCommand ({ role: "mute" }), { c: "toggleMute" });
    assert.deepEqual (v.volumeRotate ({ step: 1 }, 3), { c: "adjustVolume", params: { db: 3 } });
    const perfect = v.volumeKey (auraState ({ volume: { volume: 100, volumeDb: 0, bitPerfect: true } }), {});
    assert.deepEqual ([perfect.value, perfect.sub, perfect.tone], ["0 dB", "Bit-Perfect", "perfect"]);
    const locked = v.volumeKey (auraState ({ volume: { volumeLocked: true, lockReason: "dop" } }), {});
    assert.deepEqual ([locked.value, locked.sub, locked.icon], ["FIXE", "DSD DoP", "lock"]);
    assert.equal (v.volumeDial (auraState ({ volume: { volumeLocked: true, lockReason: "dsdDirect" } })).value, "FIXE · DSD Direct");
});

test ("10. transport: roles, favourite, live position between two updates, seek ± 5 s", () =>
{
    assert.equal (v.transportKey (auraState(), {}).value, "Pause");
    assert.equal (v.transportKey (auraState ({ transport: { state: "paused" } }), {}).icon, "play");
    assert.equal (v.transportKey (auraState ({ transport: { isFavorite: true } }), { role: "favorite" }).icon, "heartFilled");
    assert.deepEqual (v.transportCommand ({ role: "repeat" }), { c: "cycleRepeat" });
    assert.deepEqual (v.transportCommand ({ role: "favorite" }), { c: "toggleFavorite" });
    assert.equal (v.livePosition (auraState(), 1000, 3500), 67.5);
    assert.equal (v.livePosition (auraState ({ position: { playing: false } }), 1000, 3500), 65);
    assert.equal (v.transportDial (auraState(), 65).value, "1:05 / 9:05");
    assert.deepEqual (v.seekRotate (-1), { c: "seek", params: { d: -5 } });
    const cover = renderCover (Buffer.from ("jpeg").toString ("base64"), "pause", "So What");
    assert.ok (cover.includes ("data:image/jpeg;base64,anBlZw==") && cover.includes ("So What"));
});

test ("11. A-B loop and lyrics: A —, A ↔ B with times, offset ± 100 ms", () =>
{
    assert.equal (v.loopLyricsKey (auraState ({ transport: { abLoop: "a_set", loopA: 30 } }), {}).value, "A —");
    const ab = v.loopLyricsKey (auraState ({ transport: { abLoop: "active", loopA: 30, loopB: 95 } }), {});
    assert.deepEqual ([ab.value, ab.sub], ["A ↔ B", "0:30 → 1:35"]);
    assert.deepEqual (v.loopLyricsCommand ({}), { c: "stepABLoop" });
    assert.deepEqual (v.loopLyricsCommand ({ role: "offsetDown" }), { c: "adjustLyricsOffset", params: { ms: -100 } });
    assert.equal (v.loopLyricsKey (auraState ({ views: { lyricsOffsetMs: 300 } }), { role: "offsetUp" }).value, "+300 ms");
    assert.equal (v.loopLyricsKey (auraState ({ views: { window: false } }), { role: "lyrics" }).sub, "fenêtre fermée");
    assert.deepEqual (v.lyricsOffsetRotate (2), { c: "adjustLyricsOffset", params: { ms: 200 } });
});

test ("12. views: immersive and its 5 styles, Studio View PRO in Free", () =>
{
    assert.equal (v.viewsKey (auraState(), {}).sub, "Classique");
    assert.equal (v.viewsKey (freeState(), { role: "studioView" }).pro, true);
    assert.equal (v.viewsKey (auraState(), { role: "studioView" }).pro, false);
    assert.equal (v.viewsDial (auraState ({ views: { immersiveStyle: "deck" } })).value, "Spectrum Deck");
    assert.deepEqual (v.viewsCommand ({ role: "streamerMode" }), { c: "toggleStreamerMode" });
    const anim = v.viewsKey (auraState ({ views: { animatedCovers: true, animatedCoverAvailable: true } }), { role: "animatedCovers" });
    assert.deepEqual ([anim.value, anim.sub, anim.active], ["Activé", "disponible", true]);
    const blocked = v.viewsKey (auraState ({ views: { animatedCovers: true, animatedCoversBlocked: true } }), { role: "animatedCovers" });
    assert.deepEqual ([blocked.value, blocked.sub, blocked.tone], ["Coupé", "mode Streamer", "off"]);
    assert.deepEqual (v.stylesRotate (-3), { c: "cycleImmersiveStyle", params: { dir: -1 } });
});

test ("every key of every action draws (Premium, Free, extreme values)", () =>
{
    const states = [auraState(), freeState(), auraState ({ telemetry: { active: false } })];
    const keys = [v.telemetryKey, v.moduleKey, v.monitorKey, v.presetKey, v.conversionKey, v.outputKey, v.replayGainKey, v.volumeKey,
                  v.transportKey, v.loopLyricsKey, v.viewsKey];
    for (const s of states) for (const k of keys) assert.match (renderKey (k (s, {})), /<\/svg>$/);
});

test ("inspector: lists from Aura (PRO marked in Free), a form for each of the 12 actions, its script runs", () =>
{
    const p = v.inspectorPayload (freeState(), "online");
    assert.equal (p.edition, "free");
    assert.deepEqual (p.presets.map ((x) => x.pro), [false, true, true]);
    assert.equal (p.modules.find ((m) => m.value === "e9ds")?.pro, true);
    assert.equal (p.conversions.find ((m) => m.value === "native")?.pro, false);
    assert.equal (p.devices.length, 3);
    assert.equal (p.styles.find ((x) => x.value === "solarium")?.pro, true);

    const html = readFileSync (new URL ("../com.nextdsp.aura.sdPlugin/ui/inspector.html", import.meta.url), "utf8");
    const script = html.slice (html.indexOf ("<script>") + 8, html.indexOf ("</script>"));
    const manifest = JSON.parse (readFileSync (new URL ("../com.nextdsp.aura.sdPlugin/manifest.json", import.meta.url), "utf8"));
    // the page's script, with a fake DOM: FORMS must name every action and the page must register on the socket
    const sent: string[] = [];
    const el = () => ({ appendChild () {}, set textContent (_x: string) {}, style: {}, className: "", value: "", checked: false, open: false, onclick: null });
    const context = {
        document: { getElementById: el, createElement: el }, JSON, Number, String, Array, Object,
        WebSocket: class { readyState = 1; onopen: (() => void) | null = null; onmessage: unknown = null; send (m: string) { sent.push (m); } constructor () { setTimeout (() => this.onopen?.(), 0); } },
        window: {} as Record<string, unknown>, setTimeout
    };
    vm.runInNewContext (script + "\n;window.FORMS = FORMS;", context);
    const forms = (context.window as { FORMS: Record<string, unknown> }).FORMS;
    for (const a of manifest.Actions) assert.ok (a.UUID.replace ("com.nextdsp.aura.", "") in forms, a.UUID);
    (context.window.connectElgatoStreamDeckSocket as (...a: string[]) => void) ("28196", "PI-UUID", "registerPropertyInspector", "{}",
        JSON.stringify ({ action: "com.nextdsp.aura.volume", payload: { settings: { role: "down" } } }));
    return new Promise<void> ((resolve) => setTimeout (() =>
    {
        assert.deepEqual (JSON.parse (sent[0]), { event: "registerPropertyInspector", uuid: "PI-UUID" });
        assert.ok (sent.some ((m) => JSON.parse (m).event === "sendToPlugin"));
        resolve();
    }, 20));
});

import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync, existsSync } from "node:fs";

const root = new URL ("../com.nextdsp.aura.sdPlugin/", import.meta.url);
const manifest = JSON.parse (readFileSync (new URL ("manifest.json", root), "utf8"));
/** An image path of the manifest (no extension): an .svg or .png must exist. */
const image = (p: string) => existsSync (new URL (`${p}.svg`, root)) || existsSync (new URL (`${p}.png`, root));

test ("manifest: SDK v2, Node 24, Stream Deck 7.1+, macOS and Windows, NextDSP", () =>
{
    assert.equal (manifest.UUID, "com.nextdsp.aura");
    assert.equal (manifest.SDKVersion, 2);
    assert.equal (manifest.Nodejs.Version, "24");
    assert.equal (manifest.Software.MinimumVersion, "7.1");
    assert.equal (manifest.Author, "NextDSP");
    assert.equal (manifest.CodePath, "bin/plugin.js");
    assert.match (manifest.Version, /^\d+\.\d+\.\d+\.\d+$/);
    assert.deepEqual (manifest.OS.map ((o: { Platform: string }) => o.Platform).sort(), ["mac", "windows"]);
    assert.ok (existsSync (new URL (`${manifest.Icon}.png`, root)), "plugin icon: PNG (streamdeck validate)");
    assert.ok (image (manifest.CategoryIcon));
    assert.equal (manifest.URL, undefined, "no URL: streamdeck validate wants it reachable");
});

test ("manifest: the 12 actions, keys and Stream Deck+ dials, every file present", () =>
{
    const ids = manifest.Actions.map ((a: { UUID: string }) => a.UUID);
    assert.deepEqual (ids, ["telemetry", "dsp-module", "monitor", "dsp-preset", "conversion", "output", "replaygain", "sleep", "volume",
                            "transport", "loop-lyrics", "views"].map ((x) => `com.nextdsp.aura.${x}`));
    assert.equal (new Set (ids).size, 12);
    for (const a of manifest.Actions)
    {
        assert.ok (a.Controllers.includes ("Keypad"), a.UUID);
        assert.ok (image (a.Icon) && a.States.every ((s: { Image: string }) => image (s.Image)), `${a.UUID}: icons`);
        assert.ok (existsSync (new URL (a.PropertyInspectorPath, root)), `${a.UUID}: inspector`);
        if (a.Controllers.includes ("Encoder"))
        {
            assert.equal (a.Encoder.layout, "$B1", a.UUID);
            assert.ok (a.Encoder.TriggerDescription.Rotate && a.Encoder.TriggerDescription.Push, `${a.UUID}: dial help`);
        }
    }
    const dials = manifest.Actions.filter ((a: { Controllers: string[] }) => a.Controllers.includes ("Encoder")).length;
    assert.equal (dials, 10);
});

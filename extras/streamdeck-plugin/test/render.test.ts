import { test } from "node:test";
import assert from "node:assert/strict";
import { renderKey, renderOffline, dataUrl, formatTime, formatDb, iconNames, iconSvg, escapeXml } from "../src/render.ts";

const balanced = (svg: string) =>
{
    // every element opened is closed (self-closing or paired): enough to catch a broken template
    const stack: string[] = [];
    for (const m of svg.matchAll (/<(\/?)([a-zA-Z]+)[^>]*?(\/?)>/g))
    {
        if (m[3] === "/") continue;
        if (m[1] === "/") { if (stack.pop() !== m[2]) return false; }
        else stack.push (m[2]);
    }
    return stack.length === 0;
};

test ("keys: 144 x 144 SVG, well formed, texts escaped", () =>
{
    const svg = renderKey ({ label: "Format", value: "DSD256 DoP", sub: "R&D <DAC>", tone: "perfect", active: true, pro: true, progress: 0.5 });
    assert.match (svg, /^<svg xmlns="http:\/\/www.w3.org\/2000\/svg" width="144" height="144"/);
    assert.ok (balanced (svg));
    assert.ok (svg.includes ("R&amp;D &lt;DAC&gt;"));
    assert.ok (svg.includes (">PRO<"));
    assert.ok (svg.includes ('width="56"'), "progress bar at half of 112 px");
    assert.ok (! renderKey ({ value: "x" }).includes (">PRO<"));
    for (const icon of iconNames) assert.ok (balanced (renderKey ({ value: "v", icon })) && balanced (iconSvg (icon)), icon);
});

test ("offline keys say why", () =>
{
    assert.ok (renderOffline ("offline").includes ("Aura fermé"));
    assert.ok (renderOffline ("unauthorized").includes ("Jeton refusé"));
    assert.ok (renderOffline ("unreachable").includes ("Aura ne répond pas"));
    assert.ok (dataUrl ("<svg/>").startsWith ("data:image/svg+xml;charset=utf8,%3Csvg"));
});

test ("time and dB the French way", () =>
{
    assert.equal (formatTime (1455), "24:15");
    assert.equal (formatTime (3723), "1:02:03");
    assert.equal (formatTime (-4), "0:00");
    assert.equal (formatDb (-12.46), "-12,5 dB");
    assert.equal (formatDb (0.01), "0 dB");
    assert.equal (formatDb (6), "+6 dB");
    assert.equal (formatDb (null), "—");
    assert.equal (escapeXml (`"'`), "&quot;&apos;");
});

import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, mkdirSync, writeFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import { smoke } from "../scripts/smoke.mjs";

/** A .sdPlugin folder holding only bin/plugin.js. */
function pluginWith (code: string): string
{
    const dir = mkdtempSync (path.join (tmpdir(), "aura-smoke-dir-"));
    mkdirSync (path.join (dir, "bin"));
    writeFileSync (path.join (dir, "bin", "plugin.js"), code);
    return dir;
}

// what an esbuild ESM bundle of a CommonJS dependency did before the createRequire banner
// (ESM like the real bundle: an import makes Node load it as a module, where `require` does not exist)
const brokenBundle = `import "node:path";
var __require = (x) => { if (typeof require !== "undefined") return require (x); throw Error ('Dynamic require of "' + x + '" is not supported'); };
__require ("events");`;

// registers like the SDK: argv -port ... -registerEvent ... -pluginUUID ..., then stays connected
const registering = `const a = process.argv; const arg = (k) => a[a.indexOf (k) + 1];
const ws = new WebSocket ("ws://127.0.0.1:" + arg ("-port"));
ws.onopen = () => ws.send (JSON.stringify ({ event: arg ("-registerEvent"), uuid: arg ("-pluginUUID") }));
setInterval (() => {}, 1000);`;

test ("start-up check: a bundle that registers passes, the « Dynamic require » crash fails", async () =>
{
    const good = pluginWith (registering), broken = pluginWith (brokenBundle);
    try
    {
        const { received } = await smoke ({ dir: good, timeoutMs: 8000, settleMs: 300 });
        assert.deepEqual (JSON.parse (received[0]), { event: "registerPlugin", uuid: "com.nextdsp.aura" });
        await assert.rejects (smoke ({ dir: broken, timeoutMs: 8000, settleMs: 300 }), /Dynamic require of "events"/);
    }
    finally
    {
        rmSync (good, { recursive: true, force: true });
        rmSync (broken, { recursive: true, force: true });
    }
});

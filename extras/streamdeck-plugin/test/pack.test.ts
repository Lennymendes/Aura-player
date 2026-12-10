import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, cpSync, mkdirSync, writeFileSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import zlib from "node:zlib";
import { pack } from "../scripts/pack.mjs";

/** Reads a zip back (central directory): names and contents, CRC checked. */
function unzip (buf: Buffer): Map<string, Buffer>
{
    const out = new Map<string, Buffer>();
    const end = buf.lastIndexOf (Buffer.from ([0x50, 0x4b, 0x05, 0x06]));
    let at = buf.readUInt32LE (end + 16);
    for (let i = 0; i < buf.readUInt16LE (end + 10); i++)
    {
        assert.equal (buf.readUInt32LE (at), 0x02014b50);
        const crc = buf.readUInt32LE (at + 16), size = buf.readUInt32LE (at + 20), n = buf.readUInt16LE (at + 28);
        const name = buf.toString ("utf8", at + 46, at + 46 + n), local = buf.readUInt32LE (at + 42);
        const start = local + 30 + buf.readUInt16LE (local + 26) + buf.readUInt16LE (local + 28);
        const data = zlib.inflateRawSync (buf.subarray (start, start + size));
        assert.equal (zlib.crc32 (data), crc, name);
        out.set (name, data);
        at += 46 + n + buf.readUInt16LE (at + 30) + buf.readUInt16LE (at + 32);
    }
    return out;
}

test ("AuraPlayer.streamDeckPlugin: the sdPlugin folder zipped, plugin.js included, logs left out", () =>
{
    const tmp = mkdtempSync (path.join (tmpdir(), "aura-pack-"));
    try
    {
        const dir = path.join (tmp, "com.nextdsp.aura.sdPlugin");
        cpSync (new URL ("../com.nextdsp.aura.sdPlugin", import.meta.url), dir, { recursive: true });
        mkdirSync (path.join (dir, "bin"), { recursive: true });
        writeFileSync (path.join (dir, "bin", "plugin.js"), "console.log ('aura');\n");
        mkdirSync (path.join (dir, "logs"), { recursive: true });
        writeFileSync (path.join (dir, "logs", "x.log"), "secret");
        const out = path.join (tmp, "AuraPlayer.streamDeckPlugin");
        pack (out, dir);
        const files = unzip (readFileSync (out));
        assert.ok (files.has ("com.nextdsp.aura.sdPlugin/manifest.json"));
        assert.equal (files.get ("com.nextdsp.aura.sdPlugin/bin/plugin.js")?.toString(), "console.log ('aura');\n");
        assert.ok (files.has ("com.nextdsp.aura.sdPlugin/ui/inspector.html"));
        assert.ok (files.has ("com.nextdsp.aura.sdPlugin/imgs/actions/volume.svg"));
        assert.ok (! [...files.keys()].some ((f) => f.includes ("/logs/")));
        assert.ok ([...files.keys()].every ((f) => f.startsWith ("com.nextdsp.aura.sdPlugin/")));
        // the same input gives the same bytes (fixed dates)
        const again = path.join (tmp, "again.streamDeckPlugin");
        pack (again, dir);
        assert.deepEqual (readFileSync (again), readFileSync (out));
        // no plugin.js: refused with a clear message
        rmSync (path.join (dir, "bin"), { recursive: true });
        assert.throws (() => pack (out, dir), /npm run build/);
    }
    finally
    {
        rmSync (tmp, { recursive: true, force: true });
    }
});

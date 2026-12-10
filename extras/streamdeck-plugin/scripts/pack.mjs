// Aura — Copyright (c) 2026 NextDSP. Builds AuraPlayer.streamDeckPlugin: a zip holding the com.nextdsp.aura.sdPlugin
// folder (what Stream Deck installs on a double-click, macOS and Windows). No dependency: zlib's deflate and crc32.
//   node scripts/pack.mjs [output file]       (run `npm run build` first: bin/plugin.js must exist)
import { readdirSync, readFileSync, statSync, writeFileSync, existsSync } from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import zlib from "node:zlib";

const here = path.dirname (fileURLToPath (import.meta.url));
const pluginDir = path.join (here, "..", "com.nextdsp.aura.sdPlugin");
const folder = "com.nextdsp.aura.sdPlugin";

/** Every file to ship (relative paths with "/"), logs and hidden files left out. */
export function listFiles (dir = pluginDir, prefix = "")
{
    const out = [];
    for (const name of readdirSync (dir).sort())
    {
        if (name.startsWith (".") || (prefix === "" && name === "logs")) continue;
        const full = path.join (dir, name);
        if (statSync (full).isDirectory()) out.push (...listFiles (full, `${prefix}${name}/`));
        else out.push (`${prefix}${name}`);
    }
    return out;
}

/** A zip (deflate) of `entries` [{ name, data }]. */
export function zip (entries)
{
    const locals = [], central = [];
    let offset = 0;
    const dosTime = 0, dosDate = (2026 - 1980) << 9 | 12 << 5 | 1;   // fixed date: the same input gives the same file
    for (const { name, data } of entries)
    {
        const nameBuf = Buffer.from (name, "utf8");
        const deflated = zlib.deflateRawSync (data, { level: 9 });
        const crc = zlib.crc32 (data);
        const local = Buffer.alloc (30);
        local.writeUInt32LE (0x04034b50, 0); local.writeUInt16LE (20, 4); local.writeUInt16LE (0x0800, 6); local.writeUInt16LE (8, 8);
        local.writeUInt16LE (dosTime, 10); local.writeUInt16LE (dosDate, 12); local.writeUInt32LE (crc, 14);
        local.writeUInt32LE (deflated.length, 18); local.writeUInt32LE (data.length, 22); local.writeUInt16LE (nameBuf.length, 26);
        locals.push (local, nameBuf, deflated);
        const c = Buffer.alloc (46);
        c.writeUInt32LE (0x02014b50, 0); c.writeUInt16LE (0x031e, 4); c.writeUInt16LE (20, 6); c.writeUInt16LE (0x0800, 8); c.writeUInt16LE (8, 10);
        c.writeUInt16LE (dosTime, 12); c.writeUInt16LE (dosDate, 14); c.writeUInt32LE (crc, 16); c.writeUInt32LE (deflated.length, 20);
        c.writeUInt32LE (data.length, 24); c.writeUInt16LE (nameBuf.length, 28); c.writeUInt32LE ((0o100644 << 16) >>> 0, 38); c.writeUInt32LE (offset, 42);
        central.push (c, nameBuf);
        offset += 30 + nameBuf.length + deflated.length;
    }
    const centralBuf = Buffer.concat (central);
    const end = Buffer.alloc (22);
    end.writeUInt32LE (0x06054b50, 0); end.writeUInt16LE (entries.length, 8); end.writeUInt16LE (entries.length, 10);
    end.writeUInt32LE (centralBuf.length, 12); end.writeUInt32LE (offset, 16);
    return Buffer.concat ([...locals, centralBuf, end]);
}

export function pack (output = path.join (here, "..", "AuraPlayer.streamDeckPlugin"), dir = pluginDir)
{
    const manifest = JSON.parse (readFileSync (path.join (dir, "manifest.json"), "utf8"));
    if (! existsSync (path.join (dir, manifest.CodePath))) throw new Error (`${manifest.CodePath} manquant : lancez d'abord « npm run build »`);
    const files = listFiles (dir);
    writeFileSync (output, zip (files.map ((f) => ({ name: `${folder}/${f}`, data: readFileSync (path.join (dir, f)) }))));
    return { output, files };
}

if (process.argv[1] && fileURLToPath (import.meta.url) === path.resolve (process.argv[1]))
{
    const { output, files } = pack (process.argv[2] ? path.resolve (process.argv[2]) : undefined);
    console.log (`${path.basename (output)} : ${files.length} fichiers`);
}

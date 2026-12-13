// Aura — Copyright (c) 2026 NextDSP. Starts the built bin/plugin.js as Stream Deck does (cwd = the .sdPlugin folder,
// -port -pluginUUID -registerEvent -info) against a minimal stand-in for Stream Deck's WebSocket, and checks that it loads
// (no "Dynamic require", no import crash), registers, and is still running a moment later.
//   node scripts/smoke.mjs        (after `npm run build`)
import { createServer } from "node:http";
import { createHash } from "node:crypto";
import { spawn } from "node:child_process";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const pluginDir = fileURLToPath (new URL ("../com.nextdsp.aura.sdPlugin/", import.meta.url));

/** The text messages of the client frames in `buf` (masked, as a client sends them); the rest stays in the buffer. */
export function readFrames (buf)
{
    const messages = [];
    let at = 0;
    while (buf.length - at >= 2)
    {
        const opcode = buf[at] & 0x0f;
        let len = buf[at + 1] & 0x7f, head = 2;
        if (len === 126) { if (buf.length - at < 4) break; len = buf.readUInt16BE (at + 2); head = 4; }
        else if (len === 127) { if (buf.length - at < 10) break; len = Number (buf.readBigUInt64BE (at + 2)); head = 10; }
        const masked = (buf[at + 1] & 0x80) !== 0;
        const total = head + (masked ? 4 : 0) + len;
        if (buf.length - at < total) break;
        const mask = masked ? buf.subarray (at + head, at + head + 4) : null;
        const data = Buffer.from (buf.subarray (at + head + (masked ? 4 : 0), at + total));
        if (mask) for (let i = 0; i < data.length; i++) data[i] ^= mask[i & 3];
        if (opcode === 1) messages.push (data.toString ("utf8"));
        at += total;
    }
    return { messages, rest: buf.subarray (at) };
}

/** A WebSocket server reduced to what the plugin needs to register: the handshake and its text frames. */
export function fakeStreamDeck (onMessage)
{
    const server = createServer();
    server.on ("upgrade", (req, socket) =>
    {
        const accept = createHash ("sha1").update (req.headers["sec-websocket-key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest ("base64");
        socket.write (`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
        let buf = Buffer.alloc (0);
        socket.on ("data", (d) =>
        {
            const r = readFrames (Buffer.concat ([buf, d]));
            buf = r.rest;
            for (const m of r.messages) onMessage (m);
        });
        socket.on ("error", () => {});
    });
    return new Promise ((resolve) => server.listen (0, "127.0.0.1", () => resolve ({ server, port: server.address().port })));
}

export async function smoke ({ dir = pluginDir, timeoutMs = 15000, settleMs = 1500 } = {})
{
    const received = [];
    const { server, port } = await fakeStreamDeck ((m) => received.push (m));
    const home = mkdtempSync (path.join (tmpdir(), "aura-smoke-"));   // no streamdeck.json there: the plugin starts offline
    const info = { application: { font: ".AppleSystemUIFont", language: "fr", platform: "mac", platformVersion: "15.0.0", version: "7.1.0" },
                   plugin: { uuid: "com.nextdsp.aura", version: "1.0.0.0" }, devicePixelRatio: 2,
                   colors: { buttonPressedBackgroundColor: "#303030FF", buttonPressedBorderColor: "#646464FF", buttonPressedTextColor: "#969696FF",
                             disabledColor: "#F7821B59", highlightColor: "#F7821BFF", mouseDownColor: "#CF6304FF" }, devices: [] };
    const child = spawn (process.execPath, ["bin/plugin.js", "-port", String (port), "-pluginUUID", "com.nextdsp.aura",
                                            "-registerEvent", "registerPlugin", "-info", JSON.stringify (info)],
                         { cwd: dir, env: { ...process.env, HOME: home, APPDATA: home, XDG_CONFIG_HOME: home }, stdio: ["ignore", "pipe", "pipe"] });
    let output = "", exited = null;
    child.stdout.on ("data", (d) => output += d);
    child.stderr.on ("data", (d) => output += d);
    child.on ("exit", (code, signal) => exited = { code, signal });
    const wait = (ms) => new Promise ((r) => setTimeout (r, ms));
    try
    {
        const end = Date.now() + timeoutMs;
        const registered = () => received.some ((m) => { try { const o = JSON.parse (m); return o.event === "registerPlugin" && o.uuid === "com.nextdsp.aura"; } catch { return false; } });
        while (! registered() && exited === null && Date.now() < end) await wait (50);
        if (! registered()) throw new Error (`no registration${exited ? ` (exited ${JSON.stringify (exited)})` : ""}\n${output}`);
        await wait (settleMs);
        if (exited !== null) throw new Error (`plugin.js exited after registering ${JSON.stringify (exited)}\n${output}`);
        if (/Dynamic require|ERR_REQUIRE|Cannot find module|SyntaxError|ReferenceError|TypeError/.test (output)) throw new Error (`errors at start-up:\n${output}`);
        return { received, output };
    }
    finally
    {
        child.kill();
        server.closeAllConnections?.();
        server.close();
        rmSync (home, { recursive: true, force: true });
    }
}

if (process.argv[1] && fileURLToPath (import.meta.url) === path.resolve (process.argv[1]))
{
    const { received } = await smoke();
    console.log (`plugin.js démarré et enregistré auprès de Stream Deck (${received.length} message(s) reçus)`);
}

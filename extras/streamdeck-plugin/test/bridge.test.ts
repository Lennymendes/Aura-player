import { test } from "node:test";
import assert from "node:assert/strict";
import { createServer, type Server, type ServerResponse } from "node:http";
import { mkdtempSync, writeFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import { AuraBridge, type BridgeStatus } from "../src/bridge.ts";

/** A stand-in for Aura's bridge: same routes, same SSE framing, same 403. */
function fakeAura (token: string)
{
    const streams = new Set<ServerResponse>();
    const commands: Record<string, unknown>[] = [];
    let state = { transport: { state: "playing", title: "Piste" }, volume: { volume: 50 } };
    const server: Server = createServer ((req, res) =>
    {
        if (req.headers.authorization !== `Bearer ${token}`) { res.writeHead (403).end ('{"status":"forbidden"}'); return; }
        if (req.url === "/api/streamdeck/events")
        {
            res.writeHead (200, { "Content-Type": "text/event-stream" });
            res.write (`retry: 2000\n\nevent: state\ndata: ${JSON.stringify (state)}\n\n`);
            streams.add (res);
            req.on ("close", () => streams.delete (res));
            return;
        }
        if (req.url === "/api/streamdeck/cmd")
        {
            let body = "";
            req.on ("data", (c) => body += c);
            req.on ("end", () => { commands.push (JSON.parse (body)); res.end ('{"status":"ok"}'); });
            return;
        }
        res.writeHead (404).end();
    });
    return {
        server, commands, streams,
        listen: () => new Promise<number> ((resolve) => server.listen (0, "127.0.0.1", () => resolve ((server.address() as { port: number }).port))),
        patch: (p: object) => { for (const s of streams) s.write (`: ping\n\nevent: patch\ndata: ${JSON.stringify (p)}\n\n`); },
        close: () => new Promise<void> ((resolve) => { for (const s of streams) s.destroy(); server.close (() => resolve()); server.closeAllConnections(); }),
        setState: (s: typeof state) => { state = s; }
    };
}

const until = async (what: () => boolean, ms = 3000) =>
{
    const end = Date.now() + ms;
    while (! what() && Date.now() < end) await new Promise ((r) => setTimeout (r, 10));
    return what();
};

test ("connects from streamdeck.json, follows patches, sends commands, reconnects when Aura restarts", async () =>
{
    const dir = mkdtempSync (path.join (tmpdir(), "aura-sd-"));
    const file = path.join (dir, "streamdeck.json");
    const statuses: BridgeStatus[] = [];
    const bridge = new AuraBridge ({ file, retryMs: [40, 80], silenceMs: 1500 });
    bridge.on ("status", (s: BridgeStatus) => statuses.push (s));
    try
    {
        // Aura not running: no file
        bridge.start();
        assert.ok (await until (() => bridge.status === "offline"));

        // Aura starts: file + server
        const aura = fakeAura ("aa".repeat (16));
        const port = await aura.listen();
        writeFileSync (file, JSON.stringify ({ port, token: "aa".repeat (16), pid: process.pid, version: 1 }));
        assert.ok (await until (() => bridge.status === "online"), "online after the file appears");
        assert.equal ((bridge.state.transport as { title: string }).title, "Piste");

        // a patch replaces only its sections
        const seen: string[][] = [];
        bridge.on ("state", (_s: unknown, sections: string[]) => seen.push (sections));
        aura.patch ({ volume: { volume: 30 } });
        assert.ok (await until (() => (bridge.state.volume as { volume: number }).volume === 30));
        assert.equal ((bridge.state.transport as { title: string }).title, "Piste");
        assert.deepEqual (seen.at (-1), ["volume"]);

        // commands: JSON body with the token
        assert.deepEqual (await bridge.command ("adjustVolume", { db: -0.5 }), { status: "ok" });
        assert.deepEqual (aura.commands.at (-1), { c: "adjustVolume", db: -0.5 });

        // Aura quits: unreachable, then offline once its file is gone
        await aura.close();
        assert.ok (await until (() => bridge.status === "unreachable"));
        assert.deepEqual (await bridge.command ("playPause"), { status: "offline" });
        rmSync (file);
        assert.ok (await until (() => bridge.status === "offline"));

        // Aura again, with a new token (each launch): back online on its own
        const again = fakeAura ("bb".repeat (16));
        const port2 = await again.listen();
        writeFileSync (file, JSON.stringify ({ port: port2, token: "bb".repeat (16), pid: process.pid, version: 1 }));
        assert.ok (await until (() => bridge.status === "online"), "reconnected");

        // a stale token: unauthorized until the file is right
        writeFileSync (file, JSON.stringify ({ port: port2, token: "cc".repeat (16), pid: process.pid, version: 1 }));
        bridge.reconnect();
        assert.ok (await until (() => bridge.status === "unauthorized"));
        writeFileSync (file, JSON.stringify ({ port: port2, token: "bb".repeat (16), pid: process.pid, version: 1 }));
        assert.ok (await until (() => bridge.status === "online"));
        await again.close();
    }
    finally
    {
        bridge.stop();
        rmSync (dir, { recursive: true, force: true });
    }
    assert.ok (statuses.includes ("offline") && statuses.includes ("online") && statuses.includes ("unreachable"));
});

test ("a silent connection (no ping) is dropped and opened again", async () =>
{
    const dir = mkdtempSync (path.join (tmpdir(), "aura-sd-"));
    const file = path.join (dir, "streamdeck.json");
    const aura = fakeAura ("dd".repeat (16));
    const port = await aura.listen();
    writeFileSync (file, JSON.stringify ({ port, token: "dd".repeat (16), pid: process.pid, version: 1 }));
    let opens = 0;
    const bridge = new AuraBridge ({ file, retryMs: [30], silenceMs: 200 });
    bridge.on ("status", (s: BridgeStatus) => { if (s === "online") opens++; });
    bridge.start();
    try
    {
        assert.ok (await until (() => opens >= 2, 3000), "dropped after 200 ms of silence and reconnected");
    }
    finally
    {
        bridge.stop();
        await aura.close();
        rmSync (dir, { recursive: true, force: true });
    }
});

test ("a file left by a crash (gone pid) is not used", async () =>
{
    const dir = mkdtempSync (path.join (tmpdir(), "aura-sd-"));
    const file = path.join (dir, "streamdeck.json");
    writeFileSync (file, JSON.stringify ({ port: 9, token: "ee".repeat (16), pid: 2 ** 22 + 12345, version: 1 }));
    const bridge = new AuraBridge ({ file, retryMs: [30] });
    bridge.start();
    try { assert.ok (await until (() => bridge.status === "unreachable")); }
    finally { bridge.stop(); rmSync (dir, { recursive: true, force: true }); }
});

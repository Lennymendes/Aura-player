// Aura — Copyright (c) 2026 NextDSP. Where to find the local Aura bridge: <Aura data>/streamdeck.json, written by Aura
// while « Pont local Stream Deck » is on ({port, token, pid, version}, readable by this user only).
// The Aura data folder is the one of AppController::defaultDataDir():
//   macOS    ~/Library/Application Support/Aura
//   Windows  %APPDATA%\Aura            (Roaming)
//   Linux    $XDG_CONFIG_HOME/Aura, else ~/.config/Aura
import { readFile } from "node:fs/promises";
import { homedir } from "node:os";
import path from "node:path";

export type Pairing = { port: number; token: string; pid: number; version: number };

/** The streamdeck.json Aura writes, for a platform ("darwin", "win32", "linux"). */
export function pairingFile (platform: string = process.platform, env: NodeJS.ProcessEnv = process.env, home: string = homedir()): string
{
    const p = platform === "win32" ? path.win32 : path.posix;
    if (platform === "darwin") return p.join (home, "Library", "Application Support", "Aura", "streamdeck.json");
    if (platform === "win32") return p.join (env.APPDATA ?? p.join (home, "AppData", "Roaming"), "Aura", "streamdeck.json");
    return p.join (env.XDG_CONFIG_HOME ?? p.join (home, ".config"), "Aura", "streamdeck.json");
}

/** The parsed file, or null when it is missing / unreadable / not what Aura writes. */
export function parsePairing (text: string): Pairing | null
{
    try
    {
        const o = JSON.parse (text) as Record<string, unknown>;
        const port = Number (o.port), pid = Number (o.pid ?? 0), version = Number (o.version ?? 1);
        const token = String (o.token ?? "");
        if (! Number.isInteger (port) || port <= 0 || port > 65535) return null;
        if (! /^[0-9a-f]{16,128}$/i.test (token)) return null;
        return { port, token, pid: Number.isInteger (pid) ? pid : 0, version };
    }
    catch
    {
        return null;
    }
}

export async function readPairing (file: string = pairingFile()): Promise<Pairing | null>
{
    try { return parsePairing (await readFile (file, "utf8")); }
    catch { return null; }
}

/** False when the process that wrote the file is gone (a file left by a crash). Unknown pid: assumed alive. */
export function processAlive (pid: number): boolean
{
    if (! pid) return true;
    try
    {
        process.kill (pid, 0);
        return true;
    }
    catch (e)
    {
        return (e as NodeJS.ErrnoException).code === "EPERM";   // it exists, it is just not ours
    }
}

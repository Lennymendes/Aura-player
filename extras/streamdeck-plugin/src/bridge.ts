// Aura — Copyright (c) 2026 NextDSP. The client of the local Aura bridge (127.0.0.1): one Server-Sent Events stream for
// the state (a full "state" at connection, then "patch" events with the sections that changed), POST for the commands.
// Reconnects by itself (1, 2, 3, 5 s...) when Aura starts, stops or restarts; re-reads streamdeck.json each time (Aura
// writes a new token at every launch). No dependency: Node's fetch.
import { EventEmitter } from "node:events";
import { readPairing, processAlive, pairingFile, type Pairing } from "./pairing.ts";

/** online: streaming; offline: no streamdeck.json (Aura closed or the bridge off); unreachable: a file but no answer
    (Aura starting, or a file left by a crash); unauthorized: the token was refused (a newer file is awaited). */
export type BridgeStatus = "connecting" | "online" | "offline" | "unreachable" | "unauthorized";

export type AuraState = Record<string, Record<string, unknown>>;

export type CommandResult = { status: string; error?: string };

export type BridgeOptions = {
    /** streamdeck.json to read (default: the Aura data folder of this computer). */
    file?: string;
    /** Manual settings from the property inspector: used instead of the file when both are set. */
    manual?: () => { port?: number; token?: string };
    /** Backoff steps (ms) between two attempts. */
    retryMs?: number[];
    /** No byte for this long (Aura pings every 15 s): the connection is dead, start again. */
    silenceMs?: number;
};

export class AuraBridge extends EventEmitter
{
    state: AuraState = {};
    status: BridgeStatus = "connecting";
    /** When the "position" section last arrived (ms): the plugin moves the position on from there while playing. */
    positionAt = 0;
    private pairing: Pairing | null = null;
    private abort: AbortController | null = null;
    private timer: NodeJS.Timeout | null = null;
    private attempt = 0;
    private running = false;
    private readonly file: string;
    private readonly retryMs: number[];
    private readonly silenceMs: number;
    private readonly options: BridgeOptions;

    constructor (options: BridgeOptions = {})
    {
        super();
        this.options = options;
        this.file = options.file ?? pairingFile();
        this.retryMs = options.retryMs ?? [1000, 2000, 3000, 5000];
        this.silenceMs = options.silenceMs ?? 40000;
    }

    start (): void
    {
        if (this.running) return;
        this.running = true;
        void this.connect();
    }

    stop (): void
    {
        this.running = false;
        if (this.timer) clearTimeout (this.timer);
        this.timer = null;
        this.abort?.abort();
        this.abort = null;
    }

    /** Try again now (the user changed the manual settings, or pressed a key while offline). */
    reconnect (): void
    {
        if (! this.running) return;
        if (this.timer) clearTimeout (this.timer);
        this.timer = null;
        this.abort?.abort();
        this.attempt = 0;
        void this.connect();
    }

    get online (): boolean { return this.status === "online"; }

    /** Runs a command in Aura; the state that follows arrives on the stream. */
    async command (c: string, params: Record<string, string | number | boolean> = {}): Promise<CommandResult>
    {
        const target = this.target();
        if (target === null || this.status !== "online") return { status: "offline" };
        try
        {
            const res = await fetch (`http://127.0.0.1:${target.port}/api/streamdeck/cmd`, {
                method: "POST",
                headers: { "Authorization": `Bearer ${target.token}`, "Content-Type": "application/json" },
                body: JSON.stringify ({ c, ...params }),
                signal: AbortSignal.timeout (5000)
            });
            const body = await res.json() as CommandResult;
            return body && typeof body.status === "string" ? body : { status: "bad_request" };
        }
        catch
        {
            return { status: "offline" };
        }
    }

    /** The current cover (JPEG bytes), or null. */
    async cover (size = 144): Promise<Buffer | null>
    {
        const target = this.target();
        if (target === null || this.status !== "online") return null;
        try
        {
            const res = await fetch (`http://127.0.0.1:${target.port}/api/streamdeck/cover?s=${size}`, {
                headers: { "Authorization": `Bearer ${target.token}` }, signal: AbortSignal.timeout (5000)
            });
            return res.ok ? Buffer.from (await res.arrayBuffer()) : null;
        }
        catch
        {
            return null;
        }
    }

    private target (): { port: number; token: string } | null
    {
        const manual = this.options.manual?.();
        if (manual?.port && manual.token) return { port: manual.port, token: manual.token };
        return this.pairing;
    }

    private setStatus (s: BridgeStatus): void
    {
        if (s === this.status) return;
        this.status = s;
        this.emit ("status", s);
    }

    private retry (): void
    {
        if (! this.running) return;
        const delay = this.retryMs[Math.min (this.attempt, this.retryMs.length - 1)];
        this.attempt++;
        this.timer = setTimeout (() => { this.timer = null; void this.connect(); }, delay);
    }

    private async connect (): Promise<void>
    {
        if (! this.running) return;
        const manual = this.options.manual?.();
        this.pairing = manual?.port && manual.token ? null : await readPairing (this.file);
        const target = this.target();
        if (target === null)
        {
            this.setStatus ("offline");
            return this.retry();
        }
        if (this.pairing !== null && ! processAlive (this.pairing.pid))
        {
            this.setStatus ("unreachable");      // a file left by a crash: wait for the next Aura
            return this.retry();
        }
        const abort = new AbortController();
        this.abort = abort;
        let silence: NodeJS.Timeout | null = null;
        const alive = () =>
        {
            if (silence) clearTimeout (silence);
            silence = setTimeout (() => abort.abort(), this.silenceMs);
        };
        try
        {
            alive();
            const res = await fetch (`http://127.0.0.1:${target.port}/api/streamdeck/events`, {
                headers: { "Authorization": `Bearer ${target.token}`, "Accept": "text/event-stream" },
                signal: abort.signal
            });
            if (res.status === 403) { this.setStatus ("unauthorized"); throw new Error ("token"); }
            if (! res.ok || res.body === null) throw new Error (`HTTP ${res.status}`);
            const decoder = new TextDecoder();
            let buffer = "";
            for await (const chunk of res.body as unknown as AsyncIterable<Uint8Array>)
            {
                alive();
                buffer += decoder.decode (chunk, { stream: true });
                let end: number;
                while ((end = buffer.indexOf ("\n\n")) >= 0)
                {
                    this.handleEvent (buffer.slice (0, end));
                    buffer = buffer.slice (end + 2);
                }
            }
            throw new Error ("closed");
        }
        catch
        {
            if (this.abort === abort) this.abort = null;
            if (silence) clearTimeout (silence);
            if (! this.running) return;
            if (this.status !== "unauthorized") this.setStatus ("unreachable");
            this.retry();
        }
    }

    /** One SSE block: "event: x" + "data: {...}" lines (": ping" comments are only keep-alive). */
    private handleEvent (block: string): void
    {
        let event = "message";
        const data: string[] = [];
        for (const line of block.split ("\n"))
        {
            if (line.startsWith (":")) continue;
            if (line.startsWith ("event:")) event = line.slice (6).trim();
            else if (line.startsWith ("data:")) data.push (line.slice (5).trimStart());
        }
        if (data.length === 0) return;
        let payload: AuraState;
        try { payload = JSON.parse (data.join ("\n")) as AuraState; }
        catch { return; }
        if ("position" in payload) this.positionAt = Date.now();
        if (event === "state")
        {
            this.state = payload;
            this.attempt = 0;
            this.setStatus ("online");
            this.emit ("state", this.state, Object.keys (payload));
        }
        else if (event === "patch")
        {
            this.state = { ...this.state, ...payload };
            this.emit ("state", this.state, Object.keys (payload));
        }
    }
}

// Aura — Copyright (c) 2026 NextDSP. Entry of the Stream Deck plugin com.nextdsp.aura (SDK v2, Node 24, Stream Deck 7.1+).
import streamDeck from "@elgato/streamdeck";
import type { JsonObject } from "@elgato/utils";
import { actions, redrawAll, sendInspector, tick } from "./actions.ts";
import { bridge, setManual } from "./connection.ts";

for (const a of actions) streamDeck.actions.registerAction (a);

// manual port / token (inspector › Configuration manuelle), kept in the plugin's global settings
const applyGlobal = (g: JsonObject) =>
{
    setManual (Number (g.port ?? 0) || undefined, typeof g.token === "string" && g.token.trim() !== "" ? g.token.trim() : undefined);
    bridge.reconnect();
};
streamDeck.settings.onDidReceiveGlobalSettings ((ev) => applyGlobal (ev.settings as JsonObject));

bridge.on ("status", (s: string) => { streamDeck.logger.info (`Aura bridge: ${s}`); redrawAll(); void sendInspector(); });
bridge.on ("state", (_s: unknown, sections: string[]) =>
{
    redrawAll();
    if (sections.some ((x) => x === "dsp" || x === "devices" || x === "license" || x === "conversion" || x === "views")) void sendInspector();
});
bridge.start();
setInterval (tick, 1000);

await streamDeck.connect();
applyGlobal (await streamDeck.settings.getGlobalSettings<JsonObject>());

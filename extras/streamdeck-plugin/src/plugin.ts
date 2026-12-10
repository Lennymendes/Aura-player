// Aura — Copyright (c) 2026 NextDSP. Entry of the Stream Deck plugin com.nextdsp.aura (SDK v2, Node 24, Stream Deck 7.1+).
import streamDeck from "@elgato/streamdeck";
import { actions, redrawAll } from "./actions.ts";
import { bridge } from "./connection.ts";

for (const a of actions) streamDeck.actions.registerAction (a);
bridge.on ("status", (s: string) => { streamDeck.logger.info (`Aura bridge: ${s}`); redrawAll(); });
bridge.on ("state", () => redrawAll());
bridge.start();

streamDeck.connect();

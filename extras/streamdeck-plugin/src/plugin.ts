// Aura — Copyright (c) 2026 NextDSP. Entry of the Stream Deck plugin com.nextdsp.aura (SDK v2, Node 24, Stream Deck 7.1+).
import streamDeck from "@elgato/streamdeck";
import { AuraBridge } from "./bridge.ts";

export const bridge = new AuraBridge();
bridge.on ("status", (s: string) => streamDeck.logger.info (`Aura bridge: ${s}`));
bridge.start();

streamDeck.connect();

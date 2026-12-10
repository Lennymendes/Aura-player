// Aura — Copyright (c) 2026 NextDSP. The one connection to the local Aura bridge shared by every action.
import { AuraBridge } from "./bridge.ts";

let manual: { port?: number; token?: string } = {};

/** Port / token typed in the inspector: used instead of streamdeck.json when both are set. */
export function setManual (port: number | undefined, token: string | undefined): void { manual = { port, token }; }

export const bridge = new AuraBridge ({ manual: () => manual });

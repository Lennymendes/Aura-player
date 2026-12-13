// Aura — Copyright (c) 2026 NextDSP. Bundles src/plugin.ts into com.nextdsp.aura.sdPlugin/bin/plugin.js (ESM, Node 24).
// The SDK pulls in CommonJS packages (ws: require ("events")...): in an ESM bundle esbuild's __require has no `require`
// to call ("Dynamic require of "events" is not supported"), so the bundle gets a real one from node:module.
import { build } from "esbuild";
import { fileURLToPath } from "node:url";

await build ({
    entryPoints: [fileURLToPath (new URL ("../src/plugin.ts", import.meta.url))],
    outfile: fileURLToPath (new URL ("../com.nextdsp.aura.sdPlugin/bin/plugin.js", import.meta.url)),
    bundle: true,
    platform: "node",
    format: "esm",
    target: "node24",
    legalComments: "eof",
    banner: { js: 'import { createRequire as __auraCreateRequire } from "node:module"; const require = __auraCreateRequire (import.meta.url);' },
    logLevel: "info"
});

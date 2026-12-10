// Writes the action / plugin icons (SVG) from render.ts: node --experimental-strip-types scripts/icons.ts
import { writeFileSync, mkdirSync } from "node:fs";
import { iconSvg, renderKey, colours, type IconName } from "../src/render.ts";

const dir = new URL ("../com.nextdsp.aura.sdPlugin/imgs/", import.meta.url);
mkdirSync (new URL ("actions/", dir), { recursive: true });
const actions: Record<string, [IconName, string]> = {
    "telemetry": ["wave", "Format"], "dsp-module": ["eq", "DSP"], "monitor": ["monitor", "Écoute"], "dsp-preset": ["stack", "Préréglage"],
    "conversion": ["convert", "Conversion"], "output": ["chip", "Sortie"], "replaygain": ["gain", "ReplayGain"], "sleep": ["moon", "Veille"],
    "volume": ["volume", "Volume"], "transport": ["play", "Lecture"], "loop-lyrics": ["loop", "A-B"], "views": ["view", "Vues"]
};
for (const [id, [icon, label]] of Object.entries (actions))
{
    writeFileSync (new URL (`actions/${id}.svg`, dir), iconSvg (icon, colours.text, 20));          // action list (20 x 20)
    writeFileSync (new URL (`actions/${id}-key.svg`, dir), renderKey ({ value: label, icon, tone: "accent" }));
}
writeFileSync (new URL ("category.svg", dir), iconSvg ("wave", colours.text, 28));
// imgs/plugin.png / plugin@2x.png (Elgato wants PNG for the plugin icon): rsvg-convert of this key at 256 / 512 px
writeFileSync (new URL ("plugin.svg", dir), renderKey ({ value: "Aura", icon: "wave", tone: "accent" }));

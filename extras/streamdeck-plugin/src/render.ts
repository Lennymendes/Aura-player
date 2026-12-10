// Aura — Copyright (c) 2026 NextDSP. Key and dial pictures, drawn as SVG (sharp on every Stream Deck): dark NextDSP
// panel, violet = bit-perfect, green = DSP / processing on, amber = attention, grey = off or offline; a PRO badge on
// what Aura Free does not include.

export type Tone = "accent" | "perfect" | "dsp" | "warn" | "off";

export type KeyView = {
    label?: string;         // small caps line at the top
    value: string;          // the big text
    sub?: string;           // a dim line under it
    icon?: IconName;
    tone?: Tone;
    active?: boolean;       // lit frame (a module on, the mode chosen...)
    pro?: boolean;          // "PRO" badge: needs Aura Premium
    offline?: boolean;      // Aura closed / bridge off: everything dimmed
    progress?: number;      // 0..1: a bar at the bottom (position, volume, timer)
};

export const colours = {
    background: "#0B0D10",
    panel: "#14181D",
    text: "#F2F4F7",
    dim: "#8A94A3",
    accent: "#7C5CFF",
    perfect: "#9B7BFF",
    dsp: "#2FD27A",
    warn: "#FFB020",
    off: "#4A525E"
} as const;

export const toneColour = (t: Tone | undefined): string =>
    t === "perfect" ? colours.perfect : t === "dsp" ? colours.dsp : t === "warn" ? colours.warn : t === "off" ? colours.off : colours.accent;

export function escapeXml (s: string): string
{
    return s.replace (/&/g, "&amp;").replace (/</g, "&lt;").replace (/>/g, "&gt;").replace (/"/g, "&quot;").replace (/'/g, "&apos;");
}

/** Icons on a 24 x 24 grid (stroke or fill paths). */
const icons = {
    play: `<path d="M8 5v14l11-7z" fill="currentColor"/>`,
    pause: `<path d="M7 5h4v14H7zM13 5h4v14h-4z" fill="currentColor"/>`,
    stop: `<rect x="6" y="6" width="12" height="12" rx="1.5" fill="currentColor"/>`,
    next: `<path d="M6 5v14l9-7zM16 5h2.5v14H16z" fill="currentColor"/>`,
    previous: `<path d="M18 5v14L9 12zM5.5 5H8v14H5.5z" fill="currentColor"/>`,
    shuffle: `<path d="M3 7h3.5c2 0 3 1 4.2 2.8l2.6 4.4C14.5 16 15.5 17 17.5 17H21M3 17h3.5c2 0 3-1 4.2-2.8M13.3 9.8C14.5 8 15.5 7 17.5 7H21M18.5 4.5 21 7l-2.5 2.5M18.5 14.5 21 17l-2.5 2.5" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>`,
    repeat: `<path d="M4 11V9a3 3 0 0 1 3-3h12M16.5 3.5 19 6l-2.5 2.5M20 13v2a3 3 0 0 1-3 3H5M7.5 20.5 5 18l2.5-2.5" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>`,
    heart: `<path d="M12 20s-7-4.4-7-10a4 4 0 0 1 7-2.6A4 4 0 0 1 19 10c0 5.6-7 10-7 10z" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round"/>`,
    heartFilled: `<path d="M12 20s-7-4.4-7-10a4 4 0 0 1 7-2.6A4 4 0 0 1 19 10c0 5.6-7 10-7 10z" fill="currentColor"/>`,
    moon: `<path d="M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round"/>`,
    volume: `<path d="M4 9h3.5L12 5v14l-4.5-4H4z" fill="currentColor"/><path d="M15.5 9a4 4 0 0 1 0 6M18 6.5a7.5 7.5 0 0 1 0 11" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"/>`,
    mute: `<path d="M4 9h3.5L12 5v14l-4.5-4H4z" fill="currentColor"/><path d="M16 9.5l5 5M21 9.5l-5 5" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"/>`,
    lock: `<rect x="5.5" y="10.5" width="13" height="9.5" rx="2" fill="currentColor"/><path d="M8.5 10.5V8a3.5 3.5 0 0 1 7 0v2.5" fill="none" stroke="currentColor" stroke-width="1.8"/>`,
    wave: `<path d="M3 12h2l2-6 3 12 3-14 3 12 2-4h3" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>`,
    eq: `<path d="M6 4v16M12 4v16M18 4v16" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" opacity=".45"/><rect x="3.5" y="12" width="5" height="3" rx="1.2" fill="currentColor"/><rect x="9.5" y="6.5" width="5" height="3" rx="1.2" fill="currentColor"/><rect x="15.5" y="14.5" width="5" height="3" rx="1.2" fill="currentColor"/>`,
    headphones: `<path d="M4 15v-3a8 8 0 0 1 16 0v3" fill="none" stroke="currentColor" stroke-width="1.8"/><rect x="3.5" y="14" width="4.5" height="6" rx="1.5" fill="currentColor"/><rect x="16" y="14" width="4.5" height="6" rx="1.5" fill="currentColor"/>`,
    stack: `<path d="M12 4 3 8.5l9 4.5 9-4.5zM3 12.5l9 4.5 9-4.5M3 16.5l9 4.5 9-4.5" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round"/>`,
    chip: `<rect x="6" y="6" width="12" height="12" rx="2" fill="none" stroke="currentColor" stroke-width="1.8"/><path d="M9 3v3M15 3v3M9 18v3M15 18v3M3 9h3M3 15h3M18 9h3M18 15h3" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"/><text x="12" y="14.6" font-size="6" text-anchor="middle" fill="currentColor" font-family="Helvetica, Arial, sans-serif" font-weight="700">DAC</text>`,
    convert: `<path d="M4 8h13l-3-3M20 16H7l3 3" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>`,
    gain: `<path d="M5 19V9M12 19V5M19 19v-7" stroke="currentColor" stroke-width="2.4" stroke-linecap="round"/>`,
    loop: `<path d="M7 7h10a4 4 0 0 1 0 8H9" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"/><path d="M11.5 12.5 9 15l2.5 2.5" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/><text x="4" y="10" font-size="6" fill="currentColor" font-family="Helvetica, Arial, sans-serif" font-weight="700">A</text>`,
    lyrics: `<path d="M4 7h16M4 12h11M4 17h13" stroke="currentColor" stroke-width="2" stroke-linecap="round"/>`,
    view: `<rect x="3" y="5" width="18" height="14" rx="2" fill="none" stroke="currentColor" stroke-width="1.8"/><rect x="5.5" y="7.5" width="6.5" height="6.5" rx="1" fill="currentColor"/><path d="M14 9h4.5M14 12h3" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"/>`,
    monitor: `<circle cx="8.5" cy="12" r="5" fill="none" stroke="currentColor" stroke-width="1.8"/><circle cx="15.5" cy="12" r="5" fill="none" stroke="currentColor" stroke-width="1.8"/>`,
    power: `<path d="M12 3v8M7 6.5a7 7 0 1 0 10 0" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"/>`,
    offline: `<path d="M3 3l18 18M8.5 16.5a5 5 0 0 1 7 0M5 13a10 10 0 0 1 4.5-2.6M19 13a10 10 0 0 0-2.4-1.7M2 9.5a15 15 0 0 1 4.5-2.8M22 9.5a15 15 0 0 0-10-3.5" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round"/><circle cx="12" cy="20" r="1.3" fill="currentColor"/>`
} as const;

export type IconName = keyof typeof icons;
export const iconNames = Object.keys (icons) as IconName[];

/** An icon alone, as an SVG document (dial icons, action list). */
export function iconSvg (name: IconName, colour: string = colours.text, size = 72): string
{
    return `<svg xmlns="http://www.w3.org/2000/svg" width="${size}" height="${size}" viewBox="0 0 24 24" style="color:${colour}" color="${colour}">${icons[name]}</svg>`;
}

function fontSizeFor (text: string): number
{
    const n = [...text].length;
    return n <= 4 ? 34 : n <= 6 ? 28 : n <= 9 ? 22 : n <= 12 ? 18 : 15;
}

const font = `font-family="Helvetica Neue, Helvetica, Arial, sans-serif"`;

/** A 144 x 144 key. */
export function renderKey (v: KeyView): string
{
    const tone = v.offline ? colours.off : toneColour (v.tone);
    const text = v.offline ? colours.dim : colours.text;
    const parts: string[] = [];
    parts.push (`<rect width="144" height="144" rx="18" fill="${colours.background}"/>`);
    parts.push (`<rect x="5" y="5" width="134" height="134" rx="15" fill="${colours.panel}"/>`);
    if (v.active && ! v.offline) parts.push (`<rect x="6.5" y="6.5" width="131" height="131" rx="14" fill="none" stroke="${tone}" stroke-width="3"/>`);
    if (v.label)
    {
        // beside a PRO badge the label moves left and gets smaller
        const at = v.pro ? `x="14" text-anchor="start" font-size="12"` : `x="72" text-anchor="middle" font-size="14"`;
        parts.push (`<text ${at} y="${v.pro ? 24 : 28}" ${font} font-weight="600" letter-spacing="1" fill="${colours.dim}">${escapeXml (v.label.toUpperCase().slice (0, v.pro ? 10 : 14))}</text>`);
    }
    const hasIcon = v.icon !== undefined;
    if (hasIcon) parts.push (`<g transform="translate(52 ${v.label ? 34 : 24}) scale(1.6667)" color="${v.offline ? colours.dim : tone}" style="color:${v.offline ? colours.dim : tone}">${icons[v.icon!]}</g>`);
    const size = fontSizeFor (v.value);
    const valueY = hasIcon ? 104 : v.sub ? 82 : 88;
    parts.push (`<text x="72" y="${valueY}" text-anchor="middle" ${font} font-size="${hasIcon ? Math.min (size, 22) : size}" font-weight="700" fill="${text}">${escapeXml (v.value)}</text>`);
    if (v.sub) parts.push (`<text x="72" y="${hasIcon ? 124 : 110}" text-anchor="middle" ${font} font-size="14" fill="${colours.dim}">${escapeXml (v.sub)}</text>`);
    if (v.progress !== undefined && ! v.offline)
    {
        const w = Math.round (112 * Math.max (0, Math.min (1, v.progress)));
        parts.push (`<rect x="16" y="128" width="112" height="5" rx="2.5" fill="${colours.off}"/>`);
        if (w > 0) parts.push (`<rect x="16" y="128" width="${w}" height="5" rx="2.5" fill="${tone}"/>`);
    }
    if (v.pro) parts.push (`<rect x="98" y="10" width="36" height="18" rx="5" fill="${colours.warn}"/><text x="116" y="23.5" text-anchor="middle" ${font} font-size="11" font-weight="800" fill="${colours.background}">PRO</text>`);
    return `<svg xmlns="http://www.w3.org/2000/svg" width="144" height="144" viewBox="0 0 144 144">${parts.join ("")}</svg>`;
}

/** The cover (JPEG from Aura, base64) as the key, with the play / pause sign and a line of text over a dark fade. */
export function renderCover (jpegBase64: string, icon: IconName, text: string): string
{
    return `<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="144" height="144" viewBox="0 0 144 144">`
         + `<defs><linearGradient id="f" x1="0" y1="0" x2="0" y2="1"><stop offset="0.45" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity="0.85"/></linearGradient>`
         + `<clipPath id="c"><rect width="144" height="144" rx="18"/></clipPath></defs>`
         + `<g clip-path="url(#c)"><image width="144" height="144" preserveAspectRatio="xMidYMid slice" href="data:image/jpeg;base64,${jpegBase64}" xlink:href="data:image/jpeg;base64,${jpegBase64}"/>`
         + `<rect width="144" height="144" fill="url(#f)"/></g>`
         + `<g transform="translate(12 100) scale(1.1)" color="${colours.text}" style="color:${colours.text}">${icons[icon]}</g>`
         + `<text x="44" y="122" ${font} font-size="15" font-weight="700" fill="${colours.text}">${escapeXml ([...text].slice (0, 11).join (""))}</text></svg>`;
}

/** The key shown while Aura cannot be reached: why, and what to do. */
export function renderOffline (status: string, label?: string): string
{
    const why = status === "unauthorized" ? "Jeton refusé" : status === "unreachable" ? "Aura ne répond pas" : "Aura fermé";
    const sub = status === "offline" ? "ou pont désactivé" : status === "connecting" ? "connexion…" : "nouvel essai…";
    return renderKey ({ label, value: why, sub, icon: "offline", offline: true });
}

export function dataUrl (svg: string): string
{
    return "data:image/svg+xml;charset=utf8," + encodeURIComponent (svg);
}

/** 24:15, 1:02:03 */
export function formatTime (seconds: number): string
{
    const s = Math.max (0, Math.floor (seconds));
    const h = Math.floor (s / 3600), m = Math.floor ((s % 3600) / 60), r = s % 60;
    const two = (n: number) => String (n).padStart (2, "0");
    return h > 0 ? `${h}:${two (m)}:${two (r)}` : `${m}:${two (r)}`;
}

/** -3,5 dB / 0 dB / +2 dB (French decimal comma, as in Aura). */
export function formatDb (db: number | null | undefined, digits = 1): string
{
    if (db === null || db === undefined || ! Number.isFinite (db)) return "—";
    const v = Math.abs (db) < 0.05 ? 0 : db;
    const t = (Math.round (v * 10 ** digits) / 10 ** digits).toFixed (v === Math.round (v) ? 0 : digits).replace (".", ",");
    return `${v > 0 ? "+" : ""}${t} dB`;
}

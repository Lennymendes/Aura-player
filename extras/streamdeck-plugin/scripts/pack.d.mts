export function listFiles (dir?: string, prefix?: string): string[];
export function zip (entries: { name: string; data: Buffer }[]): Buffer;
export function pack (output?: string, dir?: string): { output: string; files: string[] };

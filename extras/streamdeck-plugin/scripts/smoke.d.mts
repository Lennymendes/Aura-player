export function readFrames (buf: Buffer): { messages: string[]; rest: Buffer };
export function smoke (options?: { dir?: string; timeoutMs?: number; settleMs?: number }): Promise<{ received: string[]; output: string }>;

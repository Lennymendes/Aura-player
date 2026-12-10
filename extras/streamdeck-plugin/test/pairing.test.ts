import { test } from "node:test";
import assert from "node:assert/strict";
import { pairingFile, parsePairing, processAlive } from "../src/pairing.ts";

test ("streamdeck.json: the Aura data folder of each OS (AppController::defaultDataDir)", () =>
{
    assert.equal (pairingFile ("darwin", {}, "/Users/lea"), "/Users/lea/Library/Application Support/Aura/streamdeck.json");
    assert.equal (pairingFile ("win32", { APPDATA: "C:\\Users\\lea\\AppData\\Roaming" }, "C:\\Users\\lea"), "C:\\Users\\lea\\AppData\\Roaming\\Aura\\streamdeck.json");
    assert.equal (pairingFile ("linux", {}, "/home/lea"), "/home/lea/.config/Aura/streamdeck.json");
    assert.equal (pairingFile ("linux", { XDG_CONFIG_HOME: "/x" }, "/home/lea"), "/x/Aura/streamdeck.json");
});

test ("the file is only trusted when it is what Aura writes", () =>
{
    assert.deepEqual (parsePairing ('{"port":8790,"token":"0123456789abcdef0123456789abcdef","pid":42,"version":1}'),
                      { port: 8790, token: "0123456789abcdef0123456789abcdef", pid: 42, version: 1 });
    assert.equal (parsePairing ("{"), null);
    assert.equal (parsePairing ('{"port":0,"token":"0123456789abcdef"}'), null);
    assert.equal (parsePairing ('{"port":8790,"token":"not hex !"}'), null);
    assert.equal (parsePairing ('{"port":99999,"token":"0123456789abcdef"}'), null);
});

test ("a file left by a crash names a process that is gone", () =>
{
    assert.equal (processAlive (process.pid), true);
    assert.equal (processAlive (0), true);
    assert.equal (processAlive (2 ** 22 + 12345), false);
});

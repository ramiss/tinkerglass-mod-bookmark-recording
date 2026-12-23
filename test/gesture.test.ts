// Button gestures (gesture.h, settings.h): when each one fires, what cancels it, and that the
// choices are mod.json's. Runs from a tinkerglass checkout (mods-external/<this mod>).
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync, rmSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { hostC } from "../../../host/testing.ts";
import { validateManifest } from "../../../host/core/src/mod/manifest.ts";
import { tmpDir } from "../../../host/leftovers.ts";

const { after, before, test } = hostC;

const HERE = dirname(fileURLToPath(import.meta.url));
const TMP = tmpDir("bookmark-gesture-");
const BIN = join(TMP, "gesture");
before(() => {
  execFileSync("cc", ["-O1", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-o", BIN, resolve(HERE, "gesture_driver.c")]);
});
after(() => rmSync(TMP, { recursive: true, force: true }));

/** Run commands (tab-separated fields); returns the answer lines of each. */
function run(...cmds: (string | number)[][]): string[][] {
  const out = execFileSync(BIN, { input: cmds.map((c) => c.join("\t")).join("\n") + "\n" }).toString();
  return out.split("--\n").slice(0, -1).map((b) => b.split("\n").filter(Boolean));
}
/** The fires of a run that starts with `use gesture` */
const fires = (gesture: string, ...events: (string | number)[][]) =>
  run(["use", gesture, 2000, 500], ...events).flat().filter((l) => l.startsWith("fire") || l === "unknown");
const press = (key: string, t: number) => ["key", key, 1, t];
const release = (key: string, t: number) => ["key", key, 0, t];
const repeat = (key: string, t: number) => ["key", key, 2, t];
const tick = (t: number) => ["tick", t];

const manifest = validateManifest(JSON.parse(readFileSync(resolve(HERE, "../mod.json"), "utf8")));

test("the choices are mod.json's options, in order, with its defaults", () => {
  const c = manifest.config!;
  assert.deepEqual(run(["gestures"])[0], c.gesture.options);
  assert.deepEqual(run(["sounds"])[0], c.sound.options);
  assert.deepEqual(run(["positions"])[0], c.flash_pos.options);
  assert.deepEqual(run(["messages"])[0], c.message.options);
  assert.equal(c.gesture.default, "Hold Back");
  assert.equal(c.sound.default, "Double beep");
  assert.equal(c.message.default, "Green dot");
  assert.equal(c.flash_pos.default, "Top");
  assert.deepEqual([c.hold_ms.type, c.hold_ms.min, c.hold_ms.max, c.hold_ms.step, c.hold_ms.default], ["int", 1000, 5000, 250, 2000]);
  for (const k of Object.keys(c)) assert.equal(c[k].live, true, `${k} applies without a UI reload`);
});

test("hold time shows only for the hold gestures, the card position only with a message", () => {
  const c = manifest.config!;
  const holds = (c.gesture.options as string[]).filter((g) => g.startsWith("Hold"));
  assert.deepEqual(c.hold_ms.when, { gesture: holds });
  assert.deepEqual(c.flash_pos.when, { message: (c.message.options as string[]).filter((m) => m !== "Off") });
});

test("the message: while recording only the dot or nothing, since the goggles record the screen", () => {
  const show = (m: string, rec: 0 | 1) => run(["show", m, rec])[0][0];
  assert.deepEqual([show("Green dot", 1), show("Green dot", 0)], ["dot", "card"]);
  assert.deepEqual([show("Card", 1), show("Card", 0)], ["card", "card"]);
  assert.deepEqual([show("Card when not recording", 1), show("Card when not recording", 0)], ["none", "card"]);
  assert.deepEqual([show("Off", 1), show("Off", 0)], ["none", "none"]);
});

test("hold Back fires once, at the hold time, and reports the press", () => {
  assert.deepEqual(fires("Hold Back", press("BACK", 1000), tick(2999), tick(3000), tick(3500), release("BACK", 4000), tick(9000)), ["fire 1000"]);
});

test("hold Back: autorepeats change nothing, and a release before the time cancels", () => {
  assert.deepEqual(fires("Hold Back", press("BACK", 0), repeat("BACK", 500), repeat("BACK", 1500), tick(2000)), ["fire 0"]);
  assert.deepEqual(fires("Hold Back", press("BACK", 0), release("BACK", 1999), tick(2000), tick(5000)), []);
});

test("a hold says when it is due, so the input thread wakes for it", () => {
  assert.deepEqual(run(["use", "Hold OK", 1500, 500], press("OK", 100), tick(200))[2], ["due 1600"]);
  assert.deepEqual(run(["use", "Hold OK", 1500, 500], tick(200))[1], ["idle"]);
});

test("another key pressed during a hold cancels it: Back+OK is not hold Back", () => {
  assert.deepEqual(fires("Hold Back", press("BACK", 0), press("OK", 300), tick(2500)), []);
  assert.deepEqual(fires("Hold Back", press("BACK", 0), press("LEFT", 300), tick(2500)), []);
});

test("each hold gesture listens to its own key", () => {
  for (const [g, key] of [["Hold OK", "OK"], ["Hold joystick up", "UP"], ["Hold joystick down", "DOWN"], ["Hold joystick right", "RIGHT"]]) {
    assert.deepEqual(fires(g, press(key, 0), tick(2000)), ["fire 0"], g);
    assert.deepEqual(fires(g, press("BACK", 0), tick(2000)), [], `${g}: not Back`);
  }
});

test("hold Back + OK: timed from the second key, cancelled by letting go of either", () => {
  assert.deepEqual(fires("Hold Back + OK", press("BACK", 0), press("OK", 400), tick(2399), tick(2400)), ["fire 400"]);
  assert.deepEqual(fires("Hold Back + OK", press("OK", 0), press("BACK", 100), tick(2100)), ["fire 100"]);
  assert.deepEqual(fires("Hold Back + OK", press("BACK", 0), press("OK", 100), release("OK", 1000), tick(5000)), []);
  assert.deepEqual(fires("Hold Back + OK", press("BACK", 0), tick(5000)), [], "Back alone");
});

test("double and triple Back fire on the last press, within the window, from the first", () => {
  const taps = (n: number, gap: number) => Array.from({ length: n }, (_, i) => [press("BACK", i * gap), release("BACK", i * gap + 100)]).flat();
  assert.deepEqual(fires("Double Back", ...taps(2, 300)), ["fire 0"]);
  assert.deepEqual(fires("Triple Back", ...taps(3, 300)), ["fire 0"]);
  assert.deepEqual(fires("Triple Back", ...taps(2, 300)), [], "two presses are not three");
  assert.deepEqual(fires("Double Back", ...taps(2, 501)), [], "too slow");
  assert.deepEqual(fires("Double Back", ...taps(4, 300)), ["fire 0", "fire 600"], "four presses are two doubles");
});

test("a slow press starts the series again; a long press is no tap", () => {
  assert.deepEqual(fires("Double Back", press("BACK", 0), release("BACK", 100), press("BACK", 900), release("BACK", 1000),
    press("BACK", 1300), release("BACK", 1400)), ["fire 900"]);
  assert.deepEqual(fires("Double Back", press("BACK", 0), release("BACK", 800), press("BACK", 900), release("BACK", 1000)), []);
});

test("single Back fires on every press; other keys never do", () => {
  assert.deepEqual(fires("Single Back", press("BACK", 0), release("BACK", 100), press("BACK", 5000)), ["fire 0", "fire 5000"]);
  assert.deepEqual(fires("Single Back", press("OK", 0), press("UP", 10), repeat("BACK", 20)), []);
});

test("an unknown choice falls back to hold Back", () => {
  assert.deepEqual(fires("Wiggle", press("BACK", 0), tick(2000)), ["unknown", "fire 0"]);
});

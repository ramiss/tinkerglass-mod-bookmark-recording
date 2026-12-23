// The on-screen card (card.h) with the mod's fonts (assets/*.bmf): every character has a glyph,
// the card is drawn and placed inside the screen. TG_CARD_PPM=<dir> keeps pictures to look at.
// Runs from a tinkerglass checkout (mods-external/<this mod>).
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { readFileSync, rmSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { hostC } from "../../../host/testing.ts";
import { tmpDir } from "../../../host/leftovers.ts";

const { after, before, test } = hostC;

const HERE = dirname(fileURLToPath(import.meta.url));
const TMP = tmpDir("bookmark-card-");
const BIN = join(TMP, "card");
const PPM = process.env.TG_CARD_PPM;
before(() => {
  execFileSync("cc", ["-O1", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-o", BIN, resolve(HERE, "card_driver.c"), "-lm"]);
});
after(() => rmSync(TMP, { recursive: true, force: true }));

function run(...cmds: (string | number)[][]): string[][] {
  const out = execFileSync(BIN, [resolve(HERE, "../assets")], { input: cmds.map((c) => c.join("\t")).join("\n") + "\n" }).toString();
  return out.split("--\n").slice(0, -1).map((b) => b.split("\n").filter(Boolean));
}
const contract = JSON.parse(readFileSync(resolve(HERE, "../contract.json"), "utf8"));
/** kind: 0 not saved, 1 saved, 2 saved with nothing in a video to point to (card.h BM_CARD_*) */
const card = (kind: 0 | 1 | 2, l1: string, l2: string, ppm?: string) => {
  const lines = run(["card", kind, l1, l2, ...(PPM && ppm ? [join(PPM, ppm)] : [])])[0];
  return Object.fromEntries(lines.map((l) => { const [k, ...v] = l.split(" "); return [k, v]; }));
};

test("the fonts have a glyph with ink for every printable character", () => {
  const [lines] = run(["fonts"]);
  for (const l of lines) {
    const [name, h, count, blank] = l.split(" ");
    const [lo, hi] = name === "label" ? [20, 32] : [30, 60];   /* the label is small, like DJI's clock */
    assert.ok(Number(h) >= lo && Number(h) <= hi, `${name}: ${h} px`);
    assert.equal(Number(count), 95, name);
    assert.equal(Number(blank), 0, `${name}: characters without ink`);
  }
});

test("a saved bookmark: a translucent card with round corners, an accent ribbon and text", () => {
  const c = card(1, "Bookmark saved", "#3  DJI_0042.MOV  03:25", "saved.ppm");
  const [w, h] = c.size.map(Number);
  assert.ok(w > 300 && w <= 1100 && h > 90 && h < 200, `${w} x ${h}`);
  assert.equal(Number(c.corner[0]), 0, "the corner is outside the round");
  assert.ok(Number(c.fill[0]) >= 0xc0 && Number(c.fill[0]) < 0xff, "see-through, but readable");
  assert.equal(c.ribbon[0], "ff5fd4c4");
  assert.ok(Number(c.ink[0]) > 500, "the text is drawn");
});

test("a failure has the fail color's ribbon", () => {
  assert.equal(card(0, "Bookmark not saved", "No SD card", "failed.ppm").ribbon[0], "ffe5534b");
});

test("a test bookmark (not recording) has TinkerGlass' amber ribbon", () => {
  assert.equal(card(2, "Test bookmark", "#4  not recording: no video to mark", "test.ppm").ribbon[0], "ffffb020");
});

test("the dot: DJI's REC dot's size, green when saved, amber or red otherwise, round", () => {
  const dot = (kind: number) => Object.fromEntries(run(["dot", kind, contract.bm_dot.d])[0].map((l) => l.split(" ")));
  assert.equal(contract.bm_dot.d, 16);
  assert.deepEqual([dot(1).center, dot(2).center, dot(0).center], ["ff3ec46d", "ffffb020", "ffe5534b"]);
  assert.equal(Number(dot(1).size), 18);
  assert.equal(Number(dot(1).corner), 0, "round, not square");
  assert.ok(contract.bm_dot.y < 372 - 8 - contract.bm_dot.d / 2, "above DJI's REC dot (16 px at 1600, 372), not on it");
});

test("the dot's word: no taller than DJI's 15 px clock digits, centered on the dot, inside the screen", () => {
  const { x, y, d, label_x, edge_gap } = contract.bm_dot;
  const label = (kind: number, text: string, ppm?: string) => Object.fromEntries(
    run(["label", kind, d, text, label_x - x, ...(PPM && ppm ? [join(PPM, ppm)] : [])])[0]
      .map((l) => { const [k, ...v] = l.split(" "); return [k, v]; }));
  for (const [kind, text] of [[1, "Bookmark"], [2, "Bookmark"], [0, "Not saved"]] as const) {
    const l = label(kind, text, `dot-${kind}.ppm`);
    const [w] = l.size.map(Number);
    assert.ok(Number(l.cap[0]) <= 15, `capitals ${l.cap[0]} px`);
    assert.ok(Math.abs(Number(l.capmid[0]) - Number(l.dotmid[0])) <= 1, `text middle ${l.capmid[0]}, dot middle ${l.dotmid[0]}`);
    assert.ok(x - (d + 2) / 2 + w <= 1920 - edge_gap, `${text} ends at ${x - (d + 2) / 2 + w}`);
    assert.ok(Number(l.inkright[0]) > 0, "the word is drawn");
  }
  assert.equal(label(1, "Bookmark").dot[0], "ff3ec46d");
  assert.equal(label(0, "Not saved").dot[0], "ffe5534b");
  assert.ok(label_x > x + d, "the word starts right of the dot");
});

test("a very long line is cut at the card's width, not past it", () => {
  const c = card(1, "Bookmark saved", "#12345  " + "X".repeat(200));
  assert.equal(Number(c.size[0]), 1100);
});

test("top, middle and bottom keep the card on the screen, clear of DJI's readouts at the bottom", () => {
  const { top_y, bottom_gap } = contract.bm_card;
  const at = (pos: number) => run(["place", pos, 600, 140, top_y, bottom_gap])[0][0].split(" ").slice(1).map(Number);
  assert.deepEqual(at(0), [660, top_y]);
  assert.deepEqual(at(1), [660, 470]);
  assert.deepEqual(at(2), [660, 1080 - bottom_gap - 140]);
  for (const p of [0, 1, 2]) { const [, y] = at(p); assert.ok(y >= 0 && y + 140 <= 1080); }
});

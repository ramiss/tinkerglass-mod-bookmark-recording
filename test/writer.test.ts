// Appending bookmarks to the card (writer.c): the numbering, and a CSV from an older version with
// other columns set aside. Runs from a tinkerglass checkout (mods-external/<this mod>).
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { hostC } from "../../../host/testing.ts";
import { tmpDir } from "../../../host/leftovers.ts";

const { after, before, test } = hostC;

const HERE = dirname(fileURLToPath(import.meta.url));
const TMP = tmpDir("bookmark-writer-");
const BIN = join(TMP, "writer");
const OLD_HEADER = "date,time,utc_offset,number,goggles_recording,goggles_file,file_offset,recording_elapsed,airunit_guess,note\r\n";
before(() => {
  execFileSync("cc", ["-O1", "-Wall", "-Wextra", "-Werror", "-std=gnu11", `-I${resolve(HERE, "../../../device/sdk")}`,
    `-I${resolve(HERE, "../gen")}`, "-o", BIN, resolve(HERE, "writer_driver.c")]);
});
after(() => rmSync(TMP, { recursive: true, force: true }));

let cards = 0;
function card(files: Record<string, string> = {}): string {
  const root = join(TMP, `card${++cards}`);
  mkdirSync(root);
  for (const [name, body] of Object.entries(files)) writeFileSync(join(root, name), body);
  return root;
}

/** appends one bookmark per entry of `recs`; the answer lines of each */
function add(root: string, ...recs: string[]): string[][] {
  const out = execFileSync(BIN, { input: recs.map((r) => `add\t${root}\t${r}\n`).join("") }).toString();
  return out.split("--\n").slice(0, -1).map((b) => b.split("\n").filter(Boolean));
}
const read = (root: string, name: string) => readFileSync(join(root, name), "utf8");
const lines = (root: string, name: string) => read(root, name).split("\r\n").filter(Boolean);

test("a new card: both files made, the CSV with its header, numbered from 1", () => {
  const root = card();
  assert.deepEqual(add(root, "yes", "no"), [["number 1"], ["number 2"]]);
  const csv = lines(root, "bookmarks.csv");
  assert.equal(csv.length, 3);
  assert.ok(csv[0].includes(",airunit_began_by,"));
  assert.ok(csv[1].includes(",2026-12-22 13:59:52,"), csv[1]);
  assert.match(lines(root, "bookmarks.txt")[0], /#1 .*air unit file began at or before 13:59:52\)$/);
  assert.ok(!existsSync(join(root, "bookmarks-old.csv")));
});

test("a CSV with the older columns is renamed to bookmarks-old.csv; numbering goes on from the text file", () => {
  const old = OLD_HEADER + "2026-12-22,13:00:00,+00:00,1,no,,,,,goggles not recording\r\n".repeat(2);
  const text = "2026-12-22 13:00:00  #1  goggles not recording\r\n2026-12-22 13:00:01  #2  goggles not recording\r\n";
  const root = card({ "bookmarks.csv": old, "bookmarks.txt": text });
  const [answer] = add(root, "yes");
  assert.ok(answer.some((l) => l.startsWith("log I bookmarks.csv had older columns: renamed to bookmarks-old.csv")), answer.join("\n"));
  assert.ok(answer.includes("number 3"));
  assert.equal(read(root, "bookmarks-old.csv"), old);
  const csv = lines(root, "bookmarks.csv");
  assert.equal(csv.length, 2);
  assert.ok(csv[0].includes(",airunit_began_by,"));
  assert.ok(csv[1].startsWith("2026-12-22,14:03:17,+00:00,3,yes,"), csv[1]);
  assert.deepEqual(add(root, "no"), [["number 4"]], "the new CSV is kept");
});

test("an older CSV that is already set aside: the next free name", () => {
  const root = card({ "bookmarks.csv": OLD_HEADER, "bookmarks-old.csv": "kept\r\n" });
  const [answer] = add(root, "no");
  assert.ok(answer.some((l) => l.includes("renamed to bookmarks-old-2.csv")), answer.join("\n"));
  assert.equal(read(root, "bookmarks-old.csv"), "kept\r\n");
  assert.equal(read(root, "bookmarks-old-2.csv"), OLD_HEADER);
});

test("the CSV's rows number the bookmark when the text file is missing or behind", () => {
  const root = card();
  add(root, "no", "no", "no");
  rmSync(join(root, "bookmarks.txt"));
  assert.deepEqual(add(root, "no"), [["number 4"]]);
});

test("an empty CSV is not set aside", () => {
  const root = card({ "bookmarks.csv": "" });
  assert.deepEqual(add(root, "no"), [["number 1"]]);
  assert.ok(!existsSync(join(root, "bookmarks-old.csv")));
});

test("a CSV saved again by a spreadsheet with a byte order mark is kept and appended to", () => {
  const root = card();
  add(root, "no", "no");
  const csv = join(root, "bookmarks.csv");
  writeFileSync(csv, "\uFEFF" + readFileSync(csv, "utf8"));
  rmSync(join(root, "bookmarks.txt"));
  assert.deepEqual(add(root, "no"), [["number 3"]], "the header is not counted as a row");
  assert.ok(!existsSync(join(root, "bookmarks-old.csv")));
  assert.equal(lines(root, "bookmarks.csv").length, 4);
});

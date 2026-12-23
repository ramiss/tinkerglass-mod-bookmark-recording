// A bookmark's CSV row, text line and card line (entry.h), and where in DJI's recording a moment
// falls (recseg.h). Runs from a tinkerglass checkout (mods-external/<this mod>).
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { rmSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { hostC } from "../../../host/testing.ts";
import { tmpDir } from "../../../host/leftovers.ts";

const { after, before, test } = hostC;

const HERE = dirname(fileURLToPath(import.meta.url));
const TMP = tmpDir("bookmark-entry-");
const BIN = join(TMP, "entry");
before(() => {
  execFileSync("cc", ["-O1", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-o", BIN, resolve(HERE, "entry_driver.c")]);
});
after(() => rmSync(TMP, { recursive: true, force: true }));

function run(...cmds: (string | number)[][]): string[][] {
  const out = execFileSync(BIN, { input: cmds.map((c) => c.join("\t")).join("\n") + "\n" }).toString();
  return out.split("--\n").slice(0, -1).map((b) => b.split("\n").filter(Boolean));
}

type Entry = { rec: string; file?: string; fileMs?: number; elapsedMs?: number; known?: boolean; n?: number; at?: string; gmtoff?: number; began?: string; air?: string; airMs?: number };
/** { csv, text, card } of one bookmark */
function entry(e: Entry) {
  const [lines] = run(["entry", e.rec, e.file ?? "", e.fileMs ?? -1, e.elapsedMs ?? -1, e.known === false ? 0 : 1, e.n ?? 1,
    e.at ?? "2026-12-22 14:03:17", e.gmtoff ?? 0, e.began ?? "", e.air ?? "unknown", e.airMs ?? -1]);
  const get = (tag: string) => lines.find((l) => l.startsWith(tag + " "))!.slice(tag.length + 1);
  return { csv: get("csv"), text: get("text"), card: get("card"), title: get("title") };
}

test("the CSV header names every column, CRLF ended", () => {
  assert.equal(run(["header"])[0][0],
    "header date,time,utc_offset,number,goggles_recording,goggles_file,file_offset,bookmarked_at,airunit_recording,airunit_began_by,note\\r\\n");
});

test("both recording: the goggles' file, its place, the time since the start and when the air unit's file began by", () => {
  const e = entry({ rec: "yes", file: "DCIM/100MEDIA/DJI_0042.MOV", fileMs: 205_900, elapsedMs: 205_900, n: 3, gmtoff: 3600, began: "2026-12-22 13:59:52", air: "yes" });
  assert.equal(e.csv, "2026-12-22,14:03:17,+01:00,3,yes,DCIM/100MEDIA/DJI_0042.MOV,00:03:25,00:03:25,yes,2026-12-22 13:59:52,\\r\\n");
  assert.equal(e.text, "2026-12-22 14:03:17  #3  DJI_0042.MOV @ 00:03:25  (recording 00:03:25; air unit file began at or before 13:59:52)\\r\\n");
  assert.equal(e.card, "#3  DJI_0042.MOV  03:25");
  assert.equal(e.title, "Bookmark saved|points");
});

test("only the goggles recording: the air unit says so", () => {
  const e = entry({ rec: "yes", file: "DCIM/100MEDIA/DJI_0042.MOV", fileMs: 205_900, elapsedMs: 205_900, n: 3, air: "no" });
  assert.equal(e.csv, "2026-12-22,14:03:17,+00:00,3,yes,DCIM/100MEDIA/DJI_0042.MOV,00:03:25,00:03:25,no,,\\r\\n");
  assert.equal(e.text, "2026-12-22 14:03:17  #3  DJI_0042.MOV @ 00:03:25  (recording 00:03:25; air unit not recording)\\r\\n");
  assert.equal(e.title, "Bookmark saved|points");
});

test("only the air unit recording: a real bookmark, the time into its recording and when its file began by", () => {
  const e = entry({ rec: "no", n: 6, at: "2026-12-22 18:20:31", gmtoff: -5 * 3600, began: "2026-12-22 18:20:03", air: "yes", airMs: 28_400 });
  assert.equal(e.csv, "2026-12-22,18:20:31,-05:00,6,no,,,00:00:28,yes,2026-12-22 18:20:03,only the air unit recording\\r\\n");
  assert.equal(e.text, "2026-12-22 18:20:31  #6  (goggles not recording) (recording @ 00:00:28; air unit file began at or before 18:20:03)\\r\\n");
  assert.equal(e.card, "#6  air unit recording  00:28");
  assert.equal(e.title, "Bookmark saved|points");
});

test("the air unit already recording when the mod started: no time for its file", () => {
  const e = entry({ rec: "no", n: 7, air: "yes" });
  assert.equal(e.csv, "2026-12-22,14:03:17,+00:00,7,no,,,,yes,,only the air unit recording\\r\\n");
  assert.equal(e.text, "2026-12-22 14:03:17  #7  goggles not recording; air unit recording\\r\\n");
  const both = entry({ rec: "yes", file: "DCIM/100MEDIA/DJI_0042.MOV", fileMs: 1000, elapsedMs: 1000, air: "yes" });
  assert.match(both.csv, /,yes,,air unit recording began before the mod started\\r\\n$/);
});

test("the second file of a split recording has its own place and the recording's time", () => {
  const e = entry({ rec: "yes", file: "DCIM/100MEDIA/DJI_0043.MOV", fileMs: 3_725_000, elapsedMs: 5_000_000, n: 9, began: "2026-12-22 12:00:00" });
  assert.equal(e.csv, "2026-12-22,14:03:17,+00:00,9,yes,DCIM/100MEDIA/DJI_0043.MOV,01:02:05,01:23:20,unknown,2026-12-22 12:00:00,\\r\\n");
  assert.equal(e.card, "#9  DJI_0043.MOV  1:02:05");
});

test("nothing recording: a test, the time only, and why", () => {
  const e = entry({ rec: "no", n: 4, at: "2026-12-22 14:20:02", gmtoff: -5 * 3600, air: "no" });
  assert.equal(e.csv, "2026-12-22,14:20:02,-05:00,4,no,,,,no,,nothing recording\\r\\n");
  assert.equal(e.text, "2026-12-22 14:20:02  #4  goggles not recording; air unit not recording\\r\\n");
  assert.equal(e.card, "#4  not recording: no video to mark");
  assert.equal(e.title, "Test bookmark|no video");
  const unknown = entry({ rec: "no", n: 4, at: "2026-12-22 14:20:02" });
  assert.equal(unknown.csv, "2026-12-22,14:20:02,+00:00,4,no,,,,unknown,,goggles not recording\\r\\n");
  assert.equal(unknown.text, "2026-12-22 14:20:02  #4  goggles not recording\\r\\n");
  assert.equal(unknown.title, "Test bookmark|no video");
});

test("without DJI's recorder (another firmware) the state is unknown", () => {
  const e = entry({ rec: "unknown", n: 2 });
  assert.equal(e.csv, "2026-12-22,14:03:17,+00:00,2,unknown,,,,unknown,,recording state unknown\\r\\n");
  assert.equal(e.card, "#2  recording state unknown");
  assert.equal(e.title, "Bookmark saved|no video");
});

test("a recording that began before the mod: lower bounds, and no air-unit time", () => {
  const e = entry({ rec: "yes", file: "DCIM/100MEDIA/DJI_0042.MOV", fileMs: 60_000, elapsedMs: 120_000, known: false, n: 1 });
  assert.equal(e.csv, "2026-12-22,14:03:17,+00:00,1,yes,DCIM/100MEDIA/DJI_0042.MOV,00:01:00,00:02:00,unknown,,recording began before the mod started: times are at least these\\r\\n");
  assert.equal(e.text, "2026-12-22 14:03:17  #1  DJI_0042.MOV @ at least 00:01:00  (recording at least 00:02:00)\\r\\n");
});

test("recording, but its file not on the card yet", () => {
  const e = entry({ rec: "yes", elapsedMs: 10_000, n: 5, began: "2026-12-22 14:03:07" });
  assert.equal(e.csv, "2026-12-22,14:03:17,+00:00,5,yes,,,00:00:10,unknown,2026-12-22 14:03:07,file not found\\r\\n");
  assert.equal(e.text, "2026-12-22 14:03:17  #5  goggles recording, file not found; air unit file began at or before 14:03:07\\r\\n");
  assert.equal(e.card, "#5  file not found");
});

test("a file name with a comma is quoted in the CSV", () => {
  assert.match(entry({ rec: "yes", file: "DCIM/A,B/DJI_1.MOV", fileMs: 0, elapsedMs: 0 }).csv, /,yes,"DCIM\/A,B\/DJI_1\.MOV",00:00:00,/);
});

const poll = (state: number, t: number) => ["poll", state, t];
const seen = (name: string, t: number, latency = 1000) => ["seen", name, t, latency];
const locate = (at: number) => ["locate", at];
const IDLE = 1, STARTING = 2, RECORDING = 3, STOPPING = 4;

test("a recording's files: the first starts with it, a later one when it was first seen, less half a scan", () => {
  const r = run(poll(IDLE, 0), poll(STARTING, 500), poll(RECORDING, 1000),
    locate(1500),                                            // 3: no file yet
    seen("100MEDIA/DJI_0042.MOV", 1800), locate(5000),       // 5
    seen("100MEDIA/DJI_0043.MOV", 60_000), locate(70_000),   // 7: the split, began ~59.5 s
    locate(59_000),                                          // 8: before the split: the first file
    seen("100MEDIA/DJI_0041.MOV", 61_000), locate(70_000),   // 10: an older name changes nothing
    poll(STOPPING, 80_000), locate(80_000),                  // 12: still finishing its file
    poll(IDLE, 81_000), locate(81_000));                     // 14
  assert.deepEqual(r[3], ["- -1 500 1"]);
  assert.deepEqual(r[5], ["100MEDIA/DJI_0042.MOV 4000 4000 1"]);
  assert.deepEqual(r[7], ["100MEDIA/DJI_0043.MOV 10500 69000 1"]);
  assert.deepEqual(r[8], ["100MEDIA/DJI_0042.MOV 58000 58000 1"]);
  assert.deepEqual(r[10], ["100MEDIA/DJI_0043.MOV 10500 69000 1"]);
  assert.deepEqual(r[12], ["100MEDIA/DJI_0043.MOV 20500 79000 1"]);
  assert.deepEqual(r[14], ["off"]);
});

test("a new recording starts afresh; STARTING is not yet one", () => {
  const r = run(poll(IDLE, 0), poll(RECORDING, 100), seen("100MEDIA/DJI_0001.MOV", 200), poll(IDLE, 5000),
    poll(STARTING, 9000), locate(9100), poll(RECORDING, 9500), locate(10_000));
  assert.deepEqual(r[5], ["off"]);
  assert.deepEqual(r[7], ["- -1 500 1"]);
});

test("a recording already running at the first look began at an unknown time", () => {
  assert.deepEqual(run(poll(RECORDING, 1000), locate(2000))[1], ["- -1 1000 0"]);
});

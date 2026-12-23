// The View Bookmarks list (bmlist.h): bookmarks.csv read back, newest first, as rows and details.
// Runs from a tinkerglass checkout (mods-external/<this mod>).
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { rmSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { hostC } from "../../../host/testing.ts";
import { tmpDir } from "../../../host/leftovers.ts";

const { after, before, test } = hostC;

const HERE = dirname(fileURLToPath(import.meta.url));
const TMP = tmpDir("bookmark-list-");
const BIN = join(TMP, "list");
const TINY = join(TMP, "list-tiny");   // a 64-byte read buffer: every refill and look ahead crosses it
before(() => {
  execFileSync("cc", ["-O1", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-o", BIN, resolve(HERE, "list_driver.c")]);
  execFileSync("cc", ["-O1", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-DBL_RDBUF=64", "-o", TINY, resolve(HERE, "list_driver.c")]);
});
after(() => rmSync(TMP, { recursive: true, force: true }));

type Row = { kind: string; label: string; detail: string; title: string; text: string };
let files = 0;
function list(csv: string | Buffer, max = 1000, from = 0): Row[] {
  const out = execFileSync(BIN, [String(max), String(from)], { input: csv }).toString();
  // the same file read from the card through a tiny buffer gives the same list
  const file = join(TMP, `card${++files}.csv`);
  writeFileSync(file, csv);
  assert.equal(execFileSync(TINY, [String(max), String(from), file]).toString(), out, "read from the file in 64-byte pieces");
  return out.split("--\n").slice(0, -1).map((b) => {
    const get = (tag: string) => b.split("\n").find((l) => l.startsWith(tag + " "))!.slice(tag.length + 1);
    return { kind: get("kind"), label: get("label"), detail: get("detail"), title: get("title"), text: get("text") };
  });
}

const HEADER = "date,time,utc_offset,number,goggles_recording,goggles_file,file_offset,bookmarked_at,airunit_recording,airunit_began_by,note\r\n";
const CSV = HEADER +
  "2026-12-22,21:34:31,-05:00,9,yes,DCIM/100MEDIA/DJI_1465.MOV,00:00:06,00:00:06,yes,2026-12-22 21:34:26,\r\n" +
  "2026-12-22,21:35:07,-05:00,10,no,,,00:00:07,yes,2026-12-22 21:35:00,only the air unit recording\r\n" +
  "2026-12-22,21:35:42,-05:00,11,yes,DCIM/100MEDIA/DJI_1466.MOV,00:00:07,00:00:07,no,,\r\n" +
  "2026-12-22,21:40:00,-05:00,12,no,,,,no,,nothing recording\r\n";

test("newest first; a row: the date as MM-DD-YY, the goggles' file and the place in it", () => {
  const r = list(CSV);
  assert.deepEqual(r.map((x) => x.label), [
    "12-22-26  Test bookmark",
    "12-22-26  DJI_1466.MOV  00:00:07",
    "12-22-26  Air unit only  00:00:07",
    "12-22-26  DJI_1465.MOV  00:00:06",
  ]);
  assert.deepEqual(r.map((x) => x.kind), ["test", "video", "air", "video"]);
  assert.equal(r[3].detail, "#9  21:34:31  air unit file began by 21:34:26");
  assert.equal(r[0].detail, "#12  21:40:00  nothing recording");
  assert.equal(r[3].title, "Bookmark #9");
});

test("the detail view has every fact of a bookmark", () => {
  const r = list(CSV);
  assert.equal(r[3].text, "Date: 12-22-26  21:34:31\\nGoggles: DCIM/100MEDIA/DJI_1465.MOV at 00:00:06\\nTime into the recording: 00:00:06\\nAir unit: recording, its file began at or before 21:34:26");
  assert.equal(r[2].text, "Date: 12-22-26  21:35:07\\nGoggles: not recording\\nTime into the recording: 00:00:07\\nAir unit: recording, its file began at or before 21:35:00\\nNote: only the air unit recording");
  assert.equal(r[0].text, "Date: 12-22-26  21:40:00\\nGoggles: not recording\\nAir unit: not recording\\nNote: nothing recording");
});

test("only the newest rows are kept when there are more", () => {
  const r = list(CSV, 2);
  assert.deepEqual(r.map((x) => x.title), ["Bookmark #12", "Bookmark #11"]);
});

test("a file from an older version: its columns found by name", () => {
  const old = "date,time,utc_offset,number,goggles_recording,goggles_file,file_offset,recording_elapsed,airunit_guess,note\r\n" +
    "2026-07-05,19:25:21,-05:00,2,yes,DCIM/100MEDIA/DJI_1459.MOV,00:00:05,00:00:05,DJI_20260705192516*,\r\n" +
    "2026-07-05,19:24:18,-05:00,1,no,,,,,goggles not recording\r\n";
  const r = list(old);
  assert.deepEqual(r.map((x) => x.label), ["07-05-26  Test bookmark", "07-05-26  DJI_1459.MOV  00:00:05"]);
});

test("quoted fields, LF line ends, a header repeated and blank lines are read", () => {
  const csv = HEADER.replace(/\r/g, "") + "\n" +
    '2026-12-22,10:00:00,+00:00,1,yes,"DCIM/A,B/DJI_1.MOV",00:01:02,00:01:02,unknown,,\n' + HEADER.replace(/\r/g, "") +
    "2026-12-22,10:05:00,+00:00,2,unknown,,,,unknown,,recording state unknown\n";
  const r = list(csv);
  assert.deepEqual(r.map((x) => x.label), ["12-22-26  Recording state unknown", "12-22-26  DJI_1.MOV  00:01:02"]);
  assert.ok(r[1].text.includes("Goggles: DCIM/A,B/DJI_1.MOV at 00:01:02"), r[1].text);
});

test("an empty file has no rows", () => {
  assert.deepEqual(list(HEADER), []);
  assert.deepEqual(list(""), []);
});

// Hand-edited or re-saved files: every good line still shows, and each line shows what it holds.
const labels = (csv: string | Buffer) => list(csv).map((x) => x.label);
const GOOD9 = "2026-12-22,21:34:31,-05:00,9,yes,DCIM/100MEDIA/DJI_1465.MOV,00:00:06,00:00:06,yes,2026-12-22 21:34:26,";
const GOOD11 = "2026-12-22,21:35:42,-05:00,11,yes,DCIM/100MEDIA/DJI_1466.MOV,00:00:07,00:00:07,no,,";

test("a spreadsheet's save: a UTF-8 mark, ; between cells, Yes/No, US dates, a header in capitals", () => {
  const csv = "\uFEFF" + HEADER.toUpperCase().replace(/,/g, ";") +
    "12/22/2026;21:34:31;-05:00;9;Yes;DCIM/100MEDIA/DJI_1465.MOV;00:00:06;00:00:06;YES;2026-12-22 21:34:26;\r\n" +
    "22/12/2026;21:40:00;-05:00;12;No;;;;No;;nothing recording\r\n";
  const r = list(csv);
  assert.deepEqual(r.map((x) => x.label), ["12-22-26  Test bookmark", "12-22-26  DJI_1465.MOV  00:00:06"]);
  assert.equal(r[1].detail, "#9  21:34:31  air unit file began by 21:34:26");
});

test("UTF-16 (Notepad's Unicode) and CR alone (old Mac) line ends", () => {
  const utf16 = Buffer.concat([Buffer.from([0xff, 0xfe]), Buffer.from(HEADER + GOOD9 + "\r\n" + GOOD11 + "\r\n", "utf16le")]);
  assert.deepEqual(labels(utf16), ["12-22-26  DJI_1466.MOV  00:00:07", "12-22-26  DJI_1465.MOV  00:00:06"]);
  assert.deepEqual(labels(HEADER.replace("\r\n", "\r") + GOOD9 + "\r" + GOOD11 + "\r"),
    ["12-22-26  DJI_1466.MOV  00:00:07", "12-22-26  DJI_1465.MOV  00:00:06"]);
});

test("the header deleted: the current column order, and the first line is a bookmark", () => {
  assert.deepEqual(labels(GOOD9 + "\r\n" + GOOD11 + "\r\n"), ["12-22-26  DJI_1466.MOV  00:00:07", "12-22-26  DJI_1465.MOV  00:00:06"]);
});

test("a note over two lines is one bookmark; a quote never closed stops at the next bookmark", () => {
  const csv = HEADER +
    '2026-12-22,21:40:00,-05:00,12,no,,,,no,,"first line\r\nsecond line"\r\n' +
    '2026-12-22,21:41:00,-05:00,13,no,,,,no,,"never closed\r\n' + GOOD11 + "\r\n";
  const r = list(csv);
  assert.deepEqual(r.map((x) => x.title), ["Bookmark #11", "Bookmark #13", "Bookmark #12"]);
  assert.ok(r[2].text.endsWith("Note: first line second line"), r[2].text);
});

test("damaged lines show what they hold and never hide the good ones", () => {
  const csv = HEADER + GOOD9 + "\r\n" +
    ",,,,,,,,,,\r\n" +                                     // emptied cells: not a bookmark
    "   \r\n" +
    "2026-12-22,21:35:00\r\n" +                            // cut short
    "x".repeat(5000) + "\r\n" +                            // a very long line of nonsense
    "2026-12-22,21:35:20,-05:00,10,,C:\\clips\\DJI_9.MOV,00:00:03\r\n" +  // state lost, Windows path
    "\x00\x01garbage,\"\"\"\r\n" +
    GOOD11 + "\r\n";
  const r = list(csv);
  assert.deepEqual(r.map((x) => x.label), [
    "12-22-26  DJI_1466.MOV  00:00:07",
    "garbage  Recording state unknown",
    "12-22-26  DJI_9.MOV  00:00:03",
    "x".repeat(47) + "  Recording state unknown",   // cut to fit
    "12-22-26  Recording state unknown",
    "12-22-26  DJI_1465.MOV  00:00:06",
  ]);
});

test("a long file read from part way: the first whole line on, the header still found", () => {
  const csv = HEADER + GOOD9 + "\r\n" + GOOD11 + "\r\n";
  const mid = Buffer.byteLength(HEADER) + 5;                 // inside #9's line
  assert.deepEqual(list(csv, 1000, mid).map((x) => x.title), ["Bookmark #11"]);
});

test("thousands of bookmarks: only the newest are kept, newest first", () => {
  let csv = HEADER;
  for (let i = 1; i <= 3000; i++) csv += `2026-12-22,10:00:00,-05:00,${i},yes,DCIM/100MEDIA/DJI_${i}.MOV,00:00:01,00:00:01,no,,\r\n`;
  const r = list(csv, 3);
  assert.deepEqual(r.map((x) => x.title), ["Bookmark #3000", "Bookmark #2999", "Bookmark #2998"]);
});

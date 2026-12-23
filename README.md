## Bookmark Recording (`ramiss_bookmark_recording`)

A [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) mod for the DJI Goggles 3 by RichardFPV.

If you're like a lot of pilots, you auto record on every arm, do something cool, and then spend the evening searching through the recordings for that moment. It's even worse if you suddenly remember something you did three weeks ago!

Well search no more. This mod allows you to press a quick button combo of your choice (long press back by default) and an entry will be added to a text and csv file on the root of your goggles 3 SDCard.  The entry will include the currently recording file name on the goggles, along with the date, time and recording timestamp (in seconds).  It works whether you record on the goggles, only on the air unit, or both: the mod also notes whether the air unit is recording. Because the goggles do not know the exact recording start time on the air unit, and because the air unit file name is made up of that start time, a best guess of “at or before xx:xx:xx” is listed to help you find the file.

A popup will appear on your OSD when the bookmark is taken (defaults to a small green dot and the word Bookmark above the recording status) or you could choose a larger banner.  Oh and you can also choose to enable a beep when the bookmark is taken and disable the popup.  
  
The mod also has a bookmark viewer so you can see all of the entries in the goggles.  At this time there is no safe way to auto play the media starting at the bookmarked location, but I'm lobbying for that with the Tinkerglass devs.

For testing you can trigger a bookmark while nothing is recording.

![A bookmark in the goggles' recording, and the bookmark files it wrote](screenshots/cover_lg.png)

### The on-screen message

Note that the goggles record what their screen shows, so choose your on screen option wisely:

| On-screen message | While the goggles or the air unit record | While nothing records |
| --- | --- | --- |
| **Green dot** (default) | a 16 px dot and the word "Bookmark" for 1.5 s, just above DJI's REC dot and clock, in the clock's size | the card |
| Card | the card | the card |
| Card when not recording | nothing (the sound still confirms) | the card |
| Off | nothing | nothing |

The dot is green when saved, amber when saved with nothing in a video to point to, and red when not saved. The card says more, and its ribbon has the same meaning:

| Card | Ribbon | When |
| --- | --- | --- |
| Bookmark saved · `#3 DJI_0042.MOV 03:25` | teal (the theme's accent) | saved, pointing into the goggles' recording |
| Bookmark saved · `#6 air unit recording 01:28` | teal | saved while only the air unit records: find its file with [match\_airunit.py](#finding-the-air-units-file) |
| Test bookmark · `#4 not recording: no video to mark` | amber | saved, but neither the goggles nor the air unit were recording: a test. Shown for 3 s, twice as long as the others |
| Bookmark saved · `#5 recording state unknown` | amber | saved, but DJI's recorder or its file was not found |
| Bookmark not saved · `No SD card` | red | nothing was written |

Settings: More → tinkerglass → Mods → Bookmark Recording, or the mod's page in the web app.

| Setting | Choices | Default |
| --- | --- | --- |
| Bookmarks | on / off | on |
| Gesture | Hold Back · Double Back · Triple Back · Single Back · Hold OK · Hold Back + OK · Hold joystick up / down / right | Hold Back |
| Hold time | 1–5 s in steps of 0.25 s (hold gestures only) | 2 s |
| Bookmark when nothing records | on / off (a bookmark is always saved while either records) | on |
| Sound | Click · Double beep · Off | Double beep |
| On-screen message | Green dot · Card · Card when not recording · Off | Green dot |
| Card position | Top · Middle · Bottom | Top |

Every setting applies at once; no restart is needed.

### View Bookmarks

The mod's page (More → tinkerglass → Mods → Bookmark Recording) starts with **View Bookmarks**. It opens a popup listing the bookmarks in `bookmarks.csv`, newest first:

```plaintext
12-22-26  DJI_1467.MOV  00:00:06        #12  21:49:26  air unit file began by 21:49:21
12-22-26  Air unit only  00:00:05       #13  21:49:49  air unit file began by 21:49:44
07-05-26  Test bookmark                 #1  19:24:18
```

Each row shows the date (MM-DD-YY), the goggles' file and the place in it. While only the air unit recorded, it shows "Air unit only" and the time into the recording. Up and down scroll, OK opens a bookmark's details (the full path and the air unit's file start), and Back returns to the console's Mods list, with Bookmark Recording selected: a mod's app closes the console when it starts, and tinkerglass cannot yet reopen it on the mod's own page. The dot is green for a bookmark in a recording, amber for a test bookmark, and grey when the file was not found. The list shows the newest 5000 bookmarks, from `bookmarks.csv` and then from any `bookmarks-old*.csv` set aside.

If the CSV was edited by hand or saved again by a spreadsheet, the list still reads it. It handles a byte order mark, UTF-16, `;` or tab between cells, any line ends, a deleted header, Yes/TRUE/1 for yes, dates such as 12/22/2026, notes over several lines and damaged lines. Each line shows what it still holds and never hides the good ones.

Playing a video from the bookmark is not possible yet: open the file in the goggles' album and seek to the time shown.

## The files

`bookmarks.csv` opens in Excel, LibreOffice or Google Sheets. It has one row per bookmark. If it was written by an older version with other columns, it is renamed to `bookmarks-old.csv` (or `bookmarks-old-2.csv` and so on) and a new one is started; the numbers carry on.

```plaintext
date,time,utc_offset,number,goggles_recording,goggles_file,file_offset,bookmarked_at,airunit_recording,airunit_began_by,note
2026-12-22,14:03:17,+01:00,3,yes,DCIM/100MEDIA/DJI_0042.MOV,00:03:25,00:03:25,yes,2026-12-22 13:59:52,
2026-12-22,14:20:02,+01:00,4,no,,,,no,,nothing recording
2026-12-22,14:31:40,+01:00,5,no,,,00:01:28,yes,2026-12-22 14:30:12,only the air unit recording
```

`bookmarks.txt` has the same bookmarks, one readable line each:

```plaintext
2026-12-22 14:03:17  #3  DJI_0042.MOV @ 00:03:25  (recording 00:03:25; air unit file began at or before 13:59:52)
2026-12-22 14:20:02  #4  goggles not recording; air unit not recording
2026-12-22 14:31:40  #5  (goggles not recording) (recording @ 00:01:28; air unit file began at or before 14:30:12)
```

*   **Which moment is bookmarked.** The time is when the press _began_, not when the hold ended. Of course you're also likely to enable the bookmark after your cool trick, so just know your bookmark is at the end of what you are looking for.
*   **Split recordings.** DJI splits a long recording into several files. `file_offset` is the place in the named file, and `bookmarked_at` is the bookmark's time since the whole recording began. When only the air unit records, `bookmarked_at` is the time since the mod first saw it recording, so its place in the air unit's file is that or a moment more.
*   **Accuracy.** Offsets are counted from when the mod saw the recording start, so expect them to be within about a second.
*   `**airunit_recording**` **column.** Whether the air unit was recording, as DJI's goggles software knows it (`unknown` if the mod can't read that on this firmware).
*   `**airunit_began_by**` **column.** When the mod first saw the air unit recording. Its file began then or a moment earlier (see below). Without the air unit's state, the goggles' own start stands in.
*   `**note**` **column.** It explains a missing file name or time:
    *   only the air unit was recording, or nothing was,
    *   DJI's recorder was not found (`recording state unknown`),
    *   a recording had started before the mod loaded. The times are then lower bounds, and there is no `airunit_began_by`.

## Finding the air unit's file

The goggles cannot ask the O4 air unit for its file name. The air unit names each recording after the time it began, by its own clock: `DJI_<yyyymmddhhmmss>_<nnnn>_D.MP4`. The bookmark says that the file began at or before the moment the mod saw the air unit recording (`airunit_began_by`): it is the newest air-unit file named at or before that time.

What a Goggles 3 with an O4 Pro showed (18 bookmarks over four flying sessions, both cards compared):

*   **The air unit's clock runs a few seconds behind the goggles'.** The difference was 0–1 s in two power-ons and 5–7 s in the others, the same for every recording in a power-on. So a file's name is usually 0–8 s before `airunit_began_by`, and there is no single offset to add.
*   **The recordings start and stop together.** When both record, the air unit's file is as long as the goggles' (within 0.3 s), so the place in the air unit's file is the goggles' `file_offset`. When only the air unit records, it is `bookmarked_at`.
*   **The numbers are independent.** The air unit's `_nnnn` counts its own recordings, one a recording, and has no link to the goggles' `DJI_nnnn`.

To find the exact file and the place in it for every bookmark, including those made while only the air unit recorded, use the script in this repository:

```plaintext
python tools/match_airunit.py bookmarks.csv E:\      # the air unit's card, or a folder of its files
```

It writes `bookmarks_airunit.csv` with added columns:

*   `airunit_file`: the air-unit file that was recording at that moment ("not recording" when the bookmark says the air unit was not),
*   `airunit_offset`: the place in that file, the time into the recording the goggles measured,
*   `airunit_clock_behind`: how many seconds the air unit's clock was behind the goggles' then.

On the cards above it found the right file and place for all 15 bookmarks made while the air unit recorded. `--clock-offset S` adds S seconds to the bookmarks' times, should the air unit's clock ever run ahead. With `ffprobe` installed, the script also reports bookmarks that fall after the end of a file. File names it can't parse are listed, so please report any that appear.

## Known limits

*   **The stock UI still sees the press.** The mod reads the buttons beside DJI's UI and takes nothing away from it. Pick a gesture that does nothing else on your flight screen.
*   **Where the gesture never counts:**
    *   while a DJI menu, panel, quick bar or dialog is open,
    *   while an app owns the screen,
    *   under a tinkerglass popup such as the console.
*   **No shared gesture registry.** tinkerglass has no list of the gestures each mod uses. If another mod uses the same gesture, both react, so choose a different one here. Joystick left isn't offered, because it opens the tinkerglass console.
*   **One overlay at a time.** The on-screen card uses tinkerglass' overlay, which only one mod can show at a time. While another mod has it (for example Analog's reception HUD), the bookmark is still saved and the sound still plays, but no card is shown.
*   **The message is in the goggles' recording.** With Camera View Recording on, the goggles record their screen, so the dot or card is recorded too (see "The on-screen message"). "Card when not recording" or "Off" keeps the video clean; the sound still confirms.
*   **Where the dot goes.** Its place is fixed: 28 px above where DJI's REC dot sits on the Goggles 3 (measured on firmware 01.00.1600). If a DJI update moves the REC dot, the green dot will not follow until contract.json `bm_dot` is updated.
*   **No card or USB connection.** With no SD card, or while the card is lent to a PC over USB, no bookmark can be saved. "Bookmark not saved" and a lower sound tell you so.
*   **The goggles' clock.** Times are only as right as the goggles' clock, which DJI sets from DJI Fly or a linked aircraft. Without either since power-on it can be months off: the bookmarks still match the video files (they share the clock, and DJI dates its files by it), but `airunit_began_by` and the files' dates on a PC are off too, so new videos can sort before older ones. Link the aircraft before flying, or use `--clock-offset` when matching.

## How it works

The mod is a preload library in `dji_glasses`. It hooks nothing, and it starts and stops nothing. Three threads of its own do the work:

*   **Buttons** (`input.c`):
    *   opens the `/dev/input` devices that report the goggles' keys and reads them without a grab, so every other reader still gets every event,
    *   reads with the `read` system call directly, because inside `dji_glasses` the libc `read()` is core.display's key filter,
    *   matches the gesture in [gesture.h](gesture.h),
    *   before counting a press, checks core.display's `run/display/ui_busy`, the GUI lease (`gui_hidden`/`gui_hide`) and the popup lock. The lock is checked through `/proc/locks`, so the mod never takes it itself.
*   **Recorder** (`rec.c`):
    *   polls the state of DJI's `RecordManager` four times a second through the instance DJI made, the same way the Analog mod does,
    *   while a recording runs, looks for its newest `DJI_*` file in `DCIM` every second. A new name marks the next part of a split recording ([recseg.h](recseg.h)),
    *   at the same pace, reads whether the air unit records: DJI's `CameraManager` keeps the air unit camera's status as the goggles receive it, and its own getter `getCameraRecordState()` returns the record state (DJI's UI logs 1 and 2 as "start or starting"). The mod only reads it, through the instance DJI made.
*   **Writing and feedback** (`writer.c`, `feedback.c`):
    *   appends to both files with `fsync`, so a bookmark survives a pulled battery,
    *   **Click** sound: calls DJI's `buzzer_play` for the select click, so the Sounds mod's choice and DJI's mute apply,
    *   **Double beep**: plays through `BuzzerManager::playBack`, which passes through the Sounds mod's volume and Off,
    *   the card ([card.h](card.h)): writes core.display's overlay frames in the theme's colors, with text pre-rendered from tinkerglass' Atkinson Hyperlegible font ([assets/gen\_assets.py](assets/gen_assets.py)),
    *   the green dot: one small overlay frame through the same overlay, with the dot and the word "Bookmark" beside it (`assets/label.bmf`, Atkinson Hyperlegible Bold with capitals 14 px tall, just under the 15 px digits of DJI's recording clock), white on a dark outline like that clock. It is placed by contract.json `bm_dot`, and drawn without the word if the word would not fit.

**View Bookmarks** (`viewer.c`, [bmlist.h](bmlist.h)): a separate program the console starts from the mod's page. It never holds a CSV in memory: one pass through a 16 KiB buffer notes where each bookmark starts (8 bytes apiece), and only the rows around the selection (32 of them) are read again from the card and formatted as you scroll. It finds the columns by name (so older files still show) and draws the list in a popup with tinkerglass' UI toolkit. It only reads the card. On Back it closes its popup and asks core.menu to start the console again (a launch request, as the Analog mod makes).

All paths, symbol names and timings are in [contract.json](contract.json). When a symbol, the buttons or the card are missing, the mod logs why and leaves that feature off. It never fails the session's health check. DJI's symbols are looked up again until found (every 5 s for the recorder, at each bookmark for the sounds), because on the N3 DJI's UI library can load after the mod starts; the recorder warning is logged after a minute without it.

## Hardware validation

| Goggles | Firmware | Status |
| --- | --- | --- |
| Goggles 3 (`zv902`) | 01.00.1600 | **Tried on the goggles:** bookmarks while recording and not, the file and place in it (checked against the videos), the green dot and card, the sound, and the air unit's recording state, with the goggles and the air unit both recording, the air unit only, and the goggles only (DJI's camera record state reads 1 or 2 while the air unit records, 3 as it stops, and stays 0 while only the goggles record). Builds, host tests and `tg dev check --target g3 --strict` pass. |
| Goggles N3 (`zv300`) | 01.00.0900 | **Untested.** The code finds the buttons, the card and DJI's symbols at run time (`tg_sym`), and `tg dev check --target n3 --strict` passes, but `zv300` is only declared in N3 test pre-releases until someone confirms it works. |

This is alpha software. See tinkerglass' [safety notes](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/safety.md) for how the goggles recover from a failing mod: tap Back during power-on to start without mods.

### For an N3 tester

1.  Install the `tinkerglass-mod-zv300.zip` of an N3 test pre-release.
2.  Run `tg logs -f --mod=ramiss_bookmark_recording`.
3.  Report these lines from the log:
    *   `buttons: N input devices`,
    *   any `not found` warning,
    *   the first `bookmark` lines,
    *   where the files landed (the SD card's mount path).
4.  Check the sound, the card's position, and where the green dot lands while recording: it should sit just above DJI's red REC dot (a screenshot or a goggles recording shows it).

## Development

The mod builds and tests from a tinkerglass checkout, with this repository under `mods-external/`:

```plaintext
git clone https://github.com/tinkerglass-org/tinkerglass &amp;&amp; cd tinkerglass &amp;&amp; pnpm install
git clone https://github.com/ramiss/tinkerglass-mod-bookmark-recording mods-external/ramiss_bookmark_recording
pnpm tg dev build --only=ramiss_bookmark_recording        # needs the Android NDK (tg doctor)
pnpm exec tsx --test --import=./host/leftovers.ts "mods-external/ramiss_bookmark_recording/test/*.test.ts"
pnpm tg dev check --dir=mods-external/ramiss_bookmark_recording --target g3 --strict
pnpm tg dev push ramiss_bookmark_recording --preview      # RAM-only try: preview, then
pnpm tg dev push ramiss_bookmark_recording --confirm=<hash>   # the hash the preview printed
pnpm tg logs -f --mod=ramiss_bookmark_recording
pnpm tg dev pack --dir=mods-external/ramiss_bookmark_recording
```

**Goggles tasks (VS Code, Windows).** Terminal → Run Task offers these tasks:

*   **Goggles: Upload (Try)**, a temporary install in RAM,
*   **Goggles: Upload (Install)**, a persistent install on `/vendor` (it ends a running try first, as docs/mods.md requires),
*   **Goggles: End try**,
*   **Goggles: Logs** (end it with Ctrl+C, not the bin icon),
*   **Goggles: Stop adb**, for when a task was ended with the bin icon.

They run [tools/goggles.ps1](tools/goggles.ps1), which checks before it changes anything, and asks Yes/No before any change on the goggles:

*   Node 24, the checkout and that `mods-external` links to this repository,
*   adb and that exactly one device is ready,
*   `tg doctor` (goggles, supported firmware, healthy tinkerglass),
*   GitHub's request limit (every plan downloads the installed mods' releases again; `GITHUB_TOKEN` raises it).

**Fonts.** `python assets/gen_assets.py <tinkerglass checkout="">` renders `assets/*.bmf` again.

**Card pictures.** `TG_CARD_PPM=<dir>` keeps the test's pictures of the card.

**Releases.** CI ([.github/workflows/ci.yml](.github/workflows/ci.yml)) builds every push and publishes a release for a `v*` tag through tinkerglass' reusable workflows. The VS Code task **GitHub: Publish release** ([tools/release.ps1](tools/release.ps1)) runs the whole sequence:

*   it checks that you are on `main` with nothing uncommitted and not behind `origin`,
*   it checks that `v<mod.json version="">` is unused and that the repository is public with the `tinkerglass-mod` topic,
*   it asks before pushing `main` and waits for its CI,
*   it asks before pushing the tag, then follows the release run to the published release.

## License

AGPL-3.0-or-later ([LICENSE](LICENSE)), like tinkerglass. The card's font is Atkinson Hyperlegible, under the SIL Open Font License 1.1 ([assets/OFL.txt](assets/OFL.txt)).\</mod.json>
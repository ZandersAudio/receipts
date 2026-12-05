# ZandersReceipts

[![Quality Gate Status](https://sonarcloud.io/api/project_badges/measure?project=tape-stop_receipts&metric=alert_status)](https://sonarcloud.io/summary/new_code?id=tape-stop_receipts)

Track every sample used in a song and get a licence sheet for it, without keeping a
spreadsheet by hand. One plug-in (VST3 / AU / AAX / Standalone), built with
[JUCE](https://juce.com):

- The **Standalone app** is the library manager. Point it at your sample folders and
  it indexes every sample: its content hash, an acoustic fingerprint, embedded
  metadata, which pack it belongs to and the pack's licence file.
- **In a DAW**, drop Receipts on any track (it passes audio through untouched) and it
  shows that project's sheet: every sample the project uses, where it came from, its
  licence and its status, with a summary such as "2 unknown, 2 royalty-free".
- **Export** the sheet per song as CSV or PDF.

> **Receipts is a record-keeping tool, not legal clearance.** It lists what you
> entered and what it matched. Check each licence yourself before you release. Every
> CSV and PDF export says so in its footer.

Everything stays on your computer in a local SQLite database. Nothing is uploaded.

The user manual is [`docs/manual/index.html`](docs/manual/index.html): open it in a
browser. It covers installing, the library, the sheet, every key and field, exports
and troubleshooting. When you change a control or a default, update the manual in the
same pull request.

## How a sample is matched

```
project file ──► every audio file it uses ──► 1. same content hash?   EXACT
                                              2. same sound?          SOUND
                                              3. neither              NO MATCH (unknown source)
```

1. **Hash.** A SHA-256 of the file. An exact copy (Ableton's *Collect All and Save*,
   a renamed file) matches straight away.
2. **Fingerprint.** If no file has the same bytes, Receipts compares how the sound
   evolves: 16 frequency bands from 40 Hz to 8 kHz, every 23 ms, for up to the first
   12 s, with silence at the start and end trimmed and loudness normalised. A sample
   that was re-exported, resampled, converted to another bit depth, turned down or
   renamed still matches, and so do short one-shots. Two fingerprints match when
   they are within 2.5 dB of each other on average and their lengths are within 25%.
3. Anything else is listed as an **unknown source**, so you can fill it in by hand.

Files the project points to but that no longer exist are listed as **missing**.

The fingerprint is Receipts' own code. [Chromaprint](https://acoustid.org/chromaprint)
was considered and not used: it needs several seconds of audio, so it can't
fingerprint drum hits, and it is LGPL.

## DAW support

None of the hosts tell a plug-in where the project file is, so you choose the project
once (click the window at the top, or drop the project on Receipts). Receipts saves
it in the plug-in's state, so the project remembers it from then on.

| DAW | How Receipts finds the samples |
|---|---|
| **Ableton Live** (`.als`) | Reads the Live set itself: every clip, Simpler, Sampler, Drum Rack and Impulse sample, including Live 10 and older sets. Presets and other non-audio files are skipped. |
| **FL Studio** (`.flp`) | Reads the project itself: every sampler channel and audio clip, including paths under FL's user and factory data folders. Samples loaded inside plug-ins (Slicex, FPC, DirectWave and so on) are not listed; drop those files on the sheet. |
| **Logic Pro** (`.logicx`) | Logic's format is closed, so Receipts lists the audio inside the project package and its `Audio Files` / `Samples` / `Sampler Instruments` folders, plus any file paths it finds in the project data. Samples inside Sampler instruments may be missing unless the project was consolidated (*File > Project Management > Consolidate*). |
| **Pro Tools** (`.ptx`, `.ptf`, `.pts`) | Sessions are encrypted, so Receipts lists the session's `Audio Files` folder, where Pro Tools copies imported audio by default. |
| **Anything else** | Choose the song's folder (every audio file in it is listed) or drop audio files on the sheet. |

The sheet says which method it used, and any warning, in the readout at the bottom.

## The library

Add your sample folders on the **LIBRARY** page and press **SCAN**. A **pack** is each
folder directly inside a library folder (loose files form a pack named after the
library folder). For each pack Receipts:

- guesses the **vendor** from folder names like `Vendor - Pack Name`;
- links its **licence file**: a `.txt`, `.pdf` or `.html` file whose name mentions a
  licence, EULA, terms, agreement, copyright, royalty or rights;
- reads text and HTML licences for wording such as *royalty-free*, *CC0* / *public
  domain* or *requires clearance*, and sets the licence type and status from it.

Embedded metadata (WAV `INFO` / `bext`, AIFF `NAME` / `AUTH` / `(c)` / `ANNO`) is
stored too; a sample's artist is used as its vendor until you set one. FLAC, MP3 and
Ogg files (and on macOS and Windows, M4A and CAF) are decoded for matching.

Rescans are incremental: only new and changed files are analysed again, and files that
were deleted leave the library.

## Fields

| Field | What it holds |
|---|---|
| **File** | The sample's file name (from the project) |
| **Pack** | The library pack it matched, if any |
| **Vendor** | Who made or sells it |
| **Licence** | The licence type, e.g. *Royalty-free* |
| **Licence file** | A link to the licence document |
| **Where from** | Where you got it: a store, a URL, a person |
| **Notes** | Anything else: an order number, a clearance email |
| **Status** | *royalty-free*, *cleared*, *needs clearance* or *unknown* |

Everything is editable. Edit a sample with **THIS SAMPLE** and only it changes; with
**WHOLE PACK**, or when you edit the pack itself, every sample in the pack changes
(and samples that had their own value for that field take the pack's). Edits to files
that matched nothing are kept with the project.

## Controls

| Control | What it does |
|---|---|
| **Project window** | The song this sheet is for. Click it to choose a project file or folder, add audio files, reopen a recent project, show the project or forget it. You can also drop a project, folder or audio files anywhere on Receipts. |
| **Theme switch** | Auto / light / dark, as in every Zanders plug-in. |
| **RESCAN** | Reads the project again and matches every file. While a scan runs it says **STOP**. |
| **Status strip** | How many samples are FREE (royalty-free, green), CLEARED (blue), TO CLEAR (needs clearance, amber), UNKNOWN (red), and how many matched nothing in the library (NO MATCH, red). |
| **SHEET / LIBRARY** | Switch between this project's sheet and your sample library. |
| **EXPORT CSV / EXPORT PDF** | Save the sheet. The PDF is A4 landscape, with the disclaimer and page numbers on every page and the licence files linked. |
| **Sheet** | One row per sample: lamp (status colour), file, pack, vendor, licence, status and match (EXACT, SOUND, NO MATCH or MISSING). Click a row to see and edit its details. A sampled instrument is one row (see below). |
| **FOLDERS** | Your library folders, with **ADD**, **REMOVE** and **SCAN** (**STOP** while scanning). A red lamp means the folder can't be found. |
| **PACKS** | Every pack with its vendor, sample count and status. Click a pack to edit it; double-click it (or press **SAMPLES** in its details) to list its samples, with instruments grouped as on the sheet. **PACKS** goes back. |
| **Details** | A sample's or pack's fields, its status keys, THIS SAMPLE / WHOLE PACK, REVEAL (show the file), REMOVE (for files you added by hand) and DONE. Escape or a click outside also closes it. |
| **Readout** | The DAW and method, the sample count and summary, when it was scanned, or the library totals. Hover it for details and warnings. |

## Instruments

A sampled instrument is stored as one file per note, often per velocity layer and round
robin too, so listing every file buries the sheet. Files in the same folder whose names
differ only by a note (`C1`, `F#3`, `Bb-1`, `G♯2`, also glued on as in `PianoC3v2`) are
grouped as one instrument, shown as a bold row with its name and range (`Grand Piano
C1–C8`). Velocity, round-robin and dynamics tokens (`v2`, `vel127`, `rr1`, `pp`, `mf`)
and folders named after them belong to the same instrument; numbers after the note are
ignored; different articulations (`Strings C3 Sus`, `Strings C3 Stacc`) stay separate.
A group needs at least two different notes, so one-shots such as `Kick 01` are never
grouped.

- The triangle (or the → and ← keys) lists the instrument's files under it, lowest note
  first.
- Clicking the row opens the instrument's details: an edit there changes every file
  (**THIS INSTRUMENT**), or the whole pack. Fields the files disagree on show **MIXED** and
  are left alone unless you type in them.
- The lamp is the most urgent status among its files; a column the files disagree on
  says MIXED.

The CSV and PDF exports still list every file.

## Building

JUCE is pulled automatically via CMake `FetchContent` (pinned to `8.0.4`), as are:

- [SQLite](https://www.sqlite.org) (`3.54.1` amalgamation, public domain), the
  library database;
- [miniz](https://github.com/richgel999/miniz) (`3.1.2`, MIT licence), which
  decompresses Ableton Live sets.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

In locked-down / offline environments, point at a local JUCE checkout instead:

```sh
cmake -B build -DJUCE_PATH=/path/to/JUCE
```

Built plugins land under `build/Receipts_artefacts/`. On macOS, keep the build folder
out of iCloud Drive (for example out of a synced `~/Documents`): iCloud adds
duplicate files such as `PkgInfo 2` inside the bundles, which breaks their signature
and stops the VST3 step from loading the plug-in.

The database lives at:

| OS | Path |
|---|---|
| macOS | `~/Library/Application Support/Zanders/Receipts/receipts.sqlite` |
| Windows | `%APPDATA%\Zanders\Receipts\receipts.sqlite` |
| Linux | `~/.config/Zanders/Receipts/receipts.sqlite` |

Set `RECEIPTS_DATABASE` to a file path to use another one (the tests do).

### AAX (Pro Tools)

On macOS and Windows the build also makes an AAX plug-in,
`build/Receipts_artefacts/Release/AAX/ZandersReceipts.aaxplugin`. Linux has no AAX, so
it builds VST3 and Standalone only. JUCE 8 ships the AAX SDK in its
`juce_audio_plugin_client` module, so there is nothing extra to download.

The AAX offers mono and stereo inserts. Multi-mono and AudioSuite are switched off.

Pro Tools only loads AAX plug-ins signed with PACE's wraptool. An unsigned build
(every local build, and every CI build without the signing secrets) loads only in
**Pro Tools Developer**, which Avid gives to members of its AAX developer programme.
To try it, copy the `.aaxplugin` to `/Library/Application Support/Avid/Audio/Plug-Ins`
(macOS) or `C:\Program Files\Common Files\Avid\Audio\Plug-Ins` (Windows) and open
Pro Tools Developer.

#### Signing

The release workflow signs the AAX with PACE's `wraptool` when these repository
secrets are set, and leaves it unsigned (with a notice in the run) when none are:

| Secret | Used for |
|---|---|
| `PACE_ACCOUNT`, `PACE_PASSWORD` | Your PACE / iLok developer account |
| `PACE_WCGUID` | The wrap configuration GUID PACE gives you for Receipts |
| `APPLE_CERTIFICATE_P12`, `APPLE_CERTIFICATE_PASSWORD` | Base64 of your Developer ID Application certificate (`.p12`) and its password (macOS) |
| `APPLE_SIGN_ID` | That certificate's identity, e.g. `Developer ID Application: Name (TEAMID)` (macOS) |
| `WINDOWS_CERTIFICATE_PFX`, `WINDOWS_CERTIFICATE_PASSWORD` | Base64 of your code-signing certificate (`.pfx`) and its password (Windows) |

If only some of a platform's secrets are set the release fails, rather than quietly
shipping an unsigned AAX. `wraptool` comes with PACE's Eden tools and needs iLok
License Manager, neither of which GitHub's hosted runners have, so signed releases
need a runner where they are installed. The workflow looks for `wraptool` on the
`PATH`, at PACE's default macOS location, or at the path in the `PACE_WRAPTOOL`
repository variable. Signing works the same by hand:

```sh
wraptool sign --verbose --account <account> --password <password> --wcguid <wcguid> \
  --signid "Developer ID Application: Name (TEAMID)" \
  --in ZandersReceipts.aaxplugin --out signed/ZandersReceipts.aaxplugin
```

On Windows, use `--keyfile <cert.pfx> --keypassword <password>` in place of `--signid`.

## Tests

```sh
ctest --test-dir build --output-on-failure
```

- `ReceiptsCoreTests` is headless and framework-free. It runs the core against a
  fixture library and a fixture Ableton project (`Tests/fixtures`): an exact copy
  matched by hash, a renamed, resampled, quieter re-export matched by fingerprint, a
  recording with no match, and a missing file; plus SHA-256, WAV / AIFF decoding,
  FL Studio, Logic and Pro Tools projects, pack edits and the CSV / PDF exports.
- `ReceiptsPluginTests` drives the real processor and editor: bit-exact pass-through,
  the plug-in state, the sheet from the fixture project, editing, exports, and
  offscreen renders of both pages in light and dark at 1x and 2x (on Linux this runs
  under `xvfb-run`). Set `RECEIPTS_RENDER_DIR` to a folder to save the renders as PNGs.

The fixtures are generated by `Tests/fixtures/make_fixtures.py` (Python 3, no
packages needed) and committed.

Two opt-in targets run in CI:

- `rt_check` (`-DRECEIPTS_RT_SANITIZE=ON`, clang 20 or newer) runs the audio callback
  under clang's RealtimeSanitizer, so any allocation, lock or system call on the audio
  thread fails the build.
- `perf_bench` (`-DRECEIPTS_BUILD_BENCH=ON`) measures the audio callback and the cost
  of hashing, fingerprinting and comparing a sample.

## Layout

```
Source/
  Core/                      framework-free core (no JUCE)
    Text.h                   paths, UTF-8 / UTF-16, audio and licence file names
    Sha256.h                 the content hash
    AudioFile.{h,cpp}        WAV / AIFF decoding and metadata, the decoder interface, WAV writing for tests
    Fingerprint.{h,cpp}      the acoustic fingerprint and how two are compared
    Instruments.{h,cpp}      note names, and grouping one-file-per-note instruments into one line
    Database.{h,cpp}         a small SQLite wrapper
    ProjectScan.{h,cpp}      reading Ableton, FL Studio, Logic and Pro Tools projects, folders and dropped files
    Library.{h,cpp}          the library index, packs, licences, matching, project sheets and edits
    Export.{h,cpp}           CSV and PDF export
  Store.{h,cpp}              the shared database, background jobs, and one project's session
  PluginProcessor.{h,cpp}    pass-through audio and the saved project
  PluginEditor.{h,cpp}       the editor: header, status strip, sheet and library pages
  Parts.h                    the status strip, list window, project window and readout
  DetailPanel.h              the details panel for a sample or pack
  Zanders/                   the Zanders design system, copied unchanged from ZandersPreDrop
Tests/
  ReceiptsCoreTests.cpp      framework-free core tests against the fixtures
  PluginTests.cpp            processor + editor: state, sheet, editing, exports, offscreen renders
  rt_check.cpp               RealtimeSanitizer driver
  perf_bench.cpp             nanobench micro-benchmark
  fixtures/                  a sample library and an Ableton project, and the script that makes them
```

## UI

The editor uses the **Zanders Plugins Designs** system through `Source/Zanders`
(copied unchanged from ZandersPreDrop): the brushed faceplate with screws, engraved
legends, push keys with lamps, recessed black windows, LEDs, and the Auto / light /
dark theme switch. Status colours follow the system's rule that colour means signal:
green for royalty-free, blue for cleared, amber for needs clearance and red for
unknown. The face is authored at 640 x 500 px and scales up to 2x (resizable, fixed
aspect ratio).

Typography targets Barlow Condensed (legends) and IBM Plex Mono (readouts), used when
the computer has them, falling back to the platform's faces otherwise.

## CI

When something is pushed or merged into `dev` or `main`, GitHub Actions builds on
Linux/macOS/Windows, runs the tests, and validates the VST3 with
[`pluginval`](https://github.com/Tracktion/pluginval) at strictness level 5. This build
doesn't run on pull requests; start it by hand from the Actions tab to check a branch
before merging.
The macOS and Windows jobs also upload the unsigned AAX as its own artifact
(`Receipts-AAX-macOS` / `Receipts-AAX-Windows`). The other workflows run on
pull requests too: the RealtimeSanitizer gate, the benchmark (published to
[the performance dashboard](https://zandersaudio.github.io/receipts/)) and SonarCloud
with coverage.

When a pull request from `dev` is merged into `main`, the release workflow builds and
tests all three platforms and publishes a GitHub Release containing:

- a Windows x64 ZIP (VST3, AAX and standalone app),
- a Linux x64 tarball (VST3 and standalone app), and
- a universal macOS installer package (Apple Silicon and Intel).

The macOS installer puts the VST3 in `/Library/Audio/Plug-Ins/VST3`, the AU in
`/Library/Audio/Plug-Ins/Components`, the AAX in
`/Library/Application Support/Avid/Audio/Plug-Ins`, and the standalone app in
`/Applications`. On Windows, copy the ZIP's `AAX/ZandersReceipts.aaxplugin` to
`C:\Program Files\Common Files\Avid\Audio\Plug-Ins`. After installation, restart
your DAW so it scans the newly installed plug-in. The AAX is only PACE-signed when
the signing secrets are set (see [Signing](#signing)).

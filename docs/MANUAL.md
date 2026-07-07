**Read this in other languages:** [日本語](MANUAL.ja.md)

# ZooGantt — User Manual

A step-by-step guide to using the ZooGantt plug-in, from install to editing a
schedule to handing a client a PDF. For the complete function reference (every
`options` key, the ExecuteSQL builder, and the write-back script) see
[FUNCTIONS.md](../FUNCTIONS.md); for a short overview see [README.md](../README.md).

**Contents**

1. [What ZooGantt does](#1-what-zoogantt-does)
2. [Requirements & install](#2-requirements--install)
3. [How it fits together](#3-how-it-fits-together)
4. [Using the editor](#4-using-the-editor)
5. [The shape of your task data](#5-the-shape-of-your-task-data)
6. [Wiring it into FileMaker](#6-wiring-it-into-filemaker)
7. [Exporting a PDF or PNG](#7-exporting-a-pdf-or-png)
8. [Options at a glance](#8-options-at-a-glance)
9. [Return values & troubleshooting](#9-return-values--troubleshooting)
10. [Limits](#10-limits)
11. [Related documents](#11-related-documents)

---

## 1. What ZooGantt does

ZooGantt gives FileMaker two calculation functions:

- **`zgt_Edit`** opens your tasks in a **modal Gantt editor** — a native window
  (WKWebView on macOS, WebView2 on Windows) hosting [DHTMLX Gantt](https://dhtmlx.com/docs/products/dhtmlxGantt/)
  Community Edition. You drag bars to reschedule, draw dependency links, add and
  delete tasks, then click **OK**. It hands back the edited tasks as JSON, which
  you write back to your table.
- **`zgt_Export`** renders the same chart **off-screen, with no dialog**, and
  returns it as a **PDF or PNG container** you can store in a field, email, or
  print. Conversion is fully local (WKWebView `createPDF` / WebView2 `PrintToPdf`);
  nothing is sent to any cloud service.

The typical workflow is: manage the schedule internally with `zgt_Edit`, then
hand an exported PDF to a client.

![The Gantt editor with a 50-task sample schedule](images/gantt-50-ja.png)

## 2. Requirements & install

| Platform | Binary | Notes |
|---|---|---|
| macOS (Apple silicon + Intel) | `ZooGantt.fmplugin` | Universal. FileMaker Pro on Mac. |
| Windows x64 (FileMaker 19+) | `ZooGantt.fmx64` | Needs the WebView2 runtime — preinstalled on Windows 11. |
| Windows 32-bit (FileMaker 11–15) | — | Not supported (no WebView2 for that generation). |
| FileMaker Server / WebDirect | — | Headless; the functions return `#NOGUI`. |

Prebuilt binaries are in [`dist/`](../dist/).

**macOS.** Copy `ZooGantt.fmplugin` into
`~/Library/Application Support/FileMaker/Extensions/` and restart FileMaker Pro.
The plug-in is ad-hoc signed, so Gatekeeper may block it the first time. Either
right-click the file → **Open** once, or clear the quarantine flag:

```bash
xattr -dr com.apple.quarantine ZooGantt.fmplugin
```

**Windows.** Copy `ZooGantt.fmx64` into the FileMaker `Extensions` folder
(e.g. `%LOCALAPPDATA%\FileMaker\Extensions`) and restart FileMaker Pro. On the
first load you may see an "unknown publisher" prompt — choose to always load the
plug-in.

**Check it loaded.** Evaluate `zgt_Version` anywhere (e.g. the Data Viewer). It
returns the version string, for example `0.1.0`. If it returns nothing or an
error, the plug-in did not load — recheck the Extensions folder and restart.

## 3. How it fits together

ZooGantt never touches your database directly. It only speaks **JSON in, JSON
(or a container) out**. You are in charge of moving data between your tables and
that JSON.

![Data flow — build task JSON from your tables, edit it in the zgt_Edit modal and write it back, or render it to a PDF/PNG container with zgt_Export](images/flow-en.svg)

The JSON is DHTMLX's standard shape: `{"data":[…tasks…],"links":[…dependencies…]}`.
Section 5 describes the fields; section 6 shows the shortest path to building and
writing it back.

## 4. Using the editor

Call `zgt_Edit ( tasks ; options )`. The chart opens as a **modal** window — the
FileMaker script pauses until you click **OK** or **Cancel**, and the function
returns synchronously.

### Screen layout

- **Toolbar** (top): actions and the scale switch, with **Cancel** / **OK** on
  the right.
- **Grid** (left): the columns `ID`, `Task`, `Start`, `Days` by default. Cells
  are editable inline — click a cell and type.
- **Timeline** (right): the bars. A two-row header shows month over week/day.
- **Footer**: a reminder of the drag gestures, and the task count on the right.

### Toolbar

| Button | What it does |
|---|---|
| **+ Task** | Add a task. If a task is selected, the new one shares its parent and start date; otherwise it starts today with a duration of 1 day. The name field opens for inline editing right away. |
| **Delete** | Delete the selected task. The <kbd>Delete</kbd> / <kbd>Backspace</kbd> keys do the same (except while typing in a field). |
| **Scale — Day / Week / Month** | Switch the timeline zoom. |
| **Today** | Scroll the timeline to today. |
| **Reset** | Revert every change back to the state the editor opened in. Asks *"Revert to the state when opened?"* first. This is the one-step undo. |
| **Cancel** | Close without returning anything. If you made changes it asks *"Discard changes and close?"*. The <kbd>Esc</kbd> key does the same. |
| **OK** | Confirm. Closes the window and returns the edited task JSON. |

### Editing gestures

- **Reschedule** — drag a bar sideways to move it; drag its left or right edge to
  change the duration.
- **Progress** — drag the progress handle on a bar. Progress is stored as `0`–`1`
  (so 40 % comes back as `0.4`).
- **Dependencies** — hover a bar until the round link handles appear, then drag
  from one bar to another to draw a dependency line. Click a line and press
  <kbd>Delete</kbd> to remove it. Four link types are supported (see section 5).
- **Details** — double-click a bar to open the lightbox for full editing (name,
  dates, type, progress).
- **Hierarchy** — a task's `parent` puts it under a summary (project) row.
  Collapse/expand with the triangle in the grid.
- **Milestones** — a zero-duration task of type `milestone` shows as a diamond.

### Read-only viewer

Pass `"readOnly": true` to open the chart as a **viewer**: no editing, no add/
delete, and only **OK** to close. Handy for a quick "show me the schedule"
button.

### Cancel vs OK — what comes back

| You click | Return value |
|---|---|
| **OK** | The edited tasks as JSON, same shape as the input. **New tasks get ids `new_1`, `new_2`…** and new links `new_l_1`, `new_l_2`… so your write-back can tell them apart from existing rows. |
| **Cancel / ✕ / Esc** | *Empty.* Your script should treat empty as "user cancelled — do nothing". |

## 5. The shape of your task data

`tasks` is a JSON string in DHTMLX's standard shape:

```json
{
  "data": [
    { "id": 1, "text": "Design",   "start_date": "2026-07-06", "duration": 5, "progress": 0.4 },
    { "id": 2, "text": "Build",    "start_date": "2026-07-13", "duration": 8, "progress": 0, "parent": 0 },
    { "id": 3, "text": "Ship",     "start_date": "2026-07-27", "duration": 0, "type": "milestone" }
  ],
  "links": [
    { "id": 1, "source": 1, "target": 2, "type": "0" }
  ]
}
```

**Task keys**

| Key | Meaning |
|---|---|
| `id` | Unique id. Existing rows keep their id; the editor returns new tasks as `new_N`. |
| `text` | Task name. |
| `start_date` | `"YYYY-MM-DD"` (no time). |
| `duration` | Length in **calendar days**. |
| `progress` | `0`–`1`. |
| `parent` | Parent task's `id`. `0` or omitted = top level. |
| `type` | `"task"` (default), `"project"` (summary row), or `"milestone"` (diamond, duration 0). |

**Link keys**: `id`, `source` (predecessor id), `target` (successor id), and
`type` — `"0"` finish-to-start, `"1"` start-to-start, `"2"` finish-to-finish,
`"3"` start-to-finish.

Pass empty tasks (`{}` or `{"data":[],"links":[]}`) to start from a blank chart.

> Dates are `"YYYY-MM-DD"` on the way in **and** out. ExecuteSQL already returns
> date fields in that format, so building the JSON needs no date conversion;
> only the write-back converts back to a FileMaker date.

## 6. Wiring it into FileMaker

Three steps: build the JSON, open the editor, write the result back.

**1. Build `tasks` JSON from your table.** Use `JSONSetElement` per row, or —
much faster for many rows — a single `ExecuteSQL` + `While` builder. The
copy-paste builder is in [FUNCTIONS.md § "Assemble"](../FUNCTIONS.md).

**2. Open the editor.**

```
Set Variable [ $result ; Value: zgt_Edit ( $tasksJson ; "{\"scale\":\"week\"}" ) ]
```

**3. Handle the result.** Empty means cancelled; a leading `#` is an error;
anything else is the edited JSON to write back.

```
If [ IsEmpty ( $result ) ]
    # cancelled — do nothing
    Exit Script [ Text Result: "cancelled" ]
End If
If [ Left ( $result ; 1 ) = "#" ]
    Show Custom Dialog [ "ZooGantt error" ; $result ]
    Exit Script [ Text Result: $result ]
End If
# …otherwise loop over data[] / links[] and update your table
```

The write-back has to handle three cases in one pass — **update** existing rows,
**insert** the `new_N` tasks (and remember the real id each was assigned so links
can point at it), and **delete** rows the user removed. A complete, copy-paste
write-back script — plus the `ZGT_DateToISO` / `ZGT_ISOToDate` helper functions —
is in [FUNCTIONS.md § "Write-back"](../FUNCTIONS.md). Start from that template
rather than writing the three-way merge from scratch.

## 7. Exporting a PDF or PNG

`zgt_Export ( tasks ; options )` renders the chart off-screen and returns a
container — **no window opens**. Store it straight into a container field:

```
Set Field [ Project::GanttPDF ;
  zgt_Export ( $tasksJson ; "{\"paper\":\"A3\",\"scale\":\"week\",\"titleText\":\"Project A schedule\"}" ) ]
```

The container holds `gantt.pdf` (or `gantt.png`). It is a normal FileMaker
container from there — insert it in a layout, export it as a file, attach it to
an email.

**Export options** (in addition to `scale` / `range` / `columns` / `workdays` /
`holidays` / `locale`, which behave as in the editor):

| Key | Default | Meaning |
|---|---|---|
| `format` | `"pdf"` | `"pdf"` or `"png"`. |
| `paper` | `"A4"` | `"A4"` or `"A3"`. Landscape, scaled to fit **one page**. Ignored for PNG. |
| `titleText` | — | A title line printed above the chart (project name, date, …). |

PNG comes out at 2× resolution; the pixel size is identical on macOS and Windows.

![An A3 PDF export with a title line](images/gantt-export-a3-v2.png)

> A wide schedule is scaled down to fit a single page. If bars get too small,
> narrow the window with `range`, use a coarser `scale` (`week` / `month`), or
> switch to `paper: "A3"`. Multi-page splitting is a future feature.

## 8. Options at a glance

`options` is an optional JSON string (second argument). Omit it for defaults.
The most common keys:

| Key | Applies to | Default | Meaning |
|---|---|---|---|
| `title` | Edit | `"Gantt"` / `"工程表"` (ja) | Window title. |
| `scale` | Both | `"day"` | Initial zoom: `"day"` / `"week"` / `"month"`. |
| `readOnly` | Edit | `false` | `true` = view-only. |
| `workdays` | Both | `[1,2,3,4,5]` | Working weekdays (0 = Sunday). Non-working days are shaded only. |
| `holidays` | Both | `[]` | `["YYYY-MM-DD", …]`, shaded. |
| `range` | Both | auto | `{"start":"YYYY-MM-DD","end":"YYYY-MM-DD"}` fixes the visible span. |
| `locale` | Both | `"auto"` | `"auto"` (OS language) / `"ja"` / `"en"`. |
| `columns` | Both | id/task/start/days | Custom left-grid columns. |
| `format` | Export | `"pdf"` | `"pdf"` / `"png"`. |
| `paper` | Export | `"A4"` | `"A4"` / `"A3"`. |
| `titleText` | Export | — | Title line above the chart. |

See [FUNCTIONS.md](../FUNCTIONS.md) for the exact shape of `columns` and every
other detail.

## 9. Return values & troubleshooting

Both functions can return a sentinel string instead of their normal result. A
value that starts with `#` is always an error, so `Left ( $result ; 1 ) = "#"`
is a reliable check.

| Value | Meaning | What to do |
|---|---|---|
| *(empty)* | `zgt_Edit`: the user cancelled. | Treat as "do nothing". |
| `#BADJSON` | `tasks` or `options` is not valid JSON. | The modal never opened. Check how you built the JSON (a stray comma, an unescaped quote). |
| `#NOGUI` | Running on a headless host (Server / WebDirect). | These functions need a GUI. Run them on FileMaker Pro. |
| `#NORUNTIME` | Windows: the WebView2 runtime is missing, or rendering/conversion failed. | Install the Microsoft WebView2 runtime (preinstalled on Win 11). If it persists, the render itself failed. |

**Common issues**

- **`zgt_Version` returns nothing** — the plug-in didn't load. Recheck the
  Extensions folder path and restart FileMaker Pro. On macOS, clear the
  quarantine flag (section 2).
- **macOS: "cannot be opened because the developer cannot be verified"** — the
  ad-hoc signature tripped Gatekeeper. Right-click → Open once, or
  `xattr -dr com.apple.quarantine ZooGantt.fmplugin`.
- **The editor reopens by itself after OK** — this happens only inside the
  plugin *test* file, whose input recalculates automatically. It is the test
  file's behaviour, not a plug-in bug. In a real solution `zgt_Edit` is called
  from a script step and opens once.
- **The exported PDF looks cramped** — the whole schedule is scaled to one page.
  Use `range` / a coarser `scale` / `paper: "A3"` (section 7).

## 10. Limits

- **Durations are calendar days.** `workdays` / `holidays` only *shade* the
  timeline; they do not shorten a bar to skip weekends. Working-day duration math
  is a DHTMLX PRO feature and is out of scope.
- **One-step undo.** **Reset** reverts to the state the editor opened in; there
  is no multi-step undo/redo (the Community edition has none).
- **Single-page PDF.** Wide charts are scaled to fit one page; there is no
  multi-page split yet.
- **No Windows 32-bit** (FileMaker 11–15) and **no Server / WebDirect** — see
  section 2.
- Verified up to **500 tasks** (renders in ~2 s, ~56 KB round-trip JSON). The
  slow part of a real workflow is usually the FileMaker write-back loop, not the
  editor.

## 11. Related documents

- [README.md](../README.md) — short overview and feature list.
- [FUNCTIONS.md](../FUNCTIONS.md) — the full function reference: every `options`
  key, the ExecuteSQL builder, and the complete write-back script.
- [SPEC.md](../SPEC.md) — the specification.
- [CHANGELOG.md](../CHANGELOG.md) — version history.
- [LICENSE](../LICENSE) — bundles DHTMLX Gantt Community Edition v10 (MIT).

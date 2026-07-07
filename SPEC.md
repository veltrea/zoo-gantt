**Read this in other languages:** [日本語](SPEC.ja.md)

# ZooGantt — Specification

A Gantt-chart plug-in for FileMaker. Opens a task list (JSON) in a modal DHTMLX Gantt
editor for drag-based scheduling, dependency editing and task add/delete, and returns
the edited task JSON. Also supports **PDF / PNG export of the chart — fully local, no
cloud round-trip**.

Primary use case: in-house project / process management. Editing happens inside the
company only; exported PDFs are handed to other companies.

## 1. Identity

| Item | Value |
|---|---|
| Plug-in name | `ZooGantt` |
| Plug-in ID | `Zgnt` (4 chars; verified unique across zoo-* on 2026-07-05) |
| Function prefix | `zgt_` |
| Initial version | 0.1.0 |
| Gantt engine | [DHTMLX Gantt](https://dhtmlx.com/docs/products/dhtmlxGantt/) **Community edition, v10 line** — **MIT** (npm `dhtmlx-gantt`) |

## 2. License handling

DHTMLX Gantt Community edition **switched to the MIT license in v10** (verified against
the LICENSE.md shipped in npm v10.0.0 on 2026-07-05; © XB Software). Commercial use,
in-house use, distribution and GitHub publication are all handled exactly like every
other MIT-based zoo-* project.

**Only two caveats:**
1. **Never downgrade below v10.** Older Standard-edition releases are GPLv2, so a
   downgrade would reintroduce copyleft obligations. The bundled version and its
   verbatim LICENSE.md live under `third_party/`, with the version recorded in HANDOVER
2. The vendor's export service (cloud calls to export.dhtmlx.com) is **not used**
   (it would send in-house project data to an external service; export is local, §4.2)

Handing generated PDFs / PNGs to other companies is free regardless of license terms
(MIT conditions do not extend to program output; attribution applies only when
redistributing the software itself).

## 3. Target platforms

| Platform | Supported | Notes |
|---|---|---|
| macOS (FMP 19+) | ✅ universal (x86_64 + arm64) | WKWebView modal / offscreen |
| Windows x64 (FMP 19+) | ✅ `.fmx64` | WebView2 modal / offscreen |
| Windows 32-bit / FM11 | ❌ | No WebView2 |
| FileMaker Server / WebDirect | ❌ returns `#NOGUI` | Not built for these |

## 4. Functions

### 4.1 zgt_Edit ( tasks ; options )

Shows the modal Gantt editor and synchronously returns the edited task JSON.

**Parameters**

| Name | Required | Description |
|---|---|---|
| `tasks` | ✅ | DHTMLX-standard data JSON: `{"data":[tasks…],"links":[deps…]}`. `{}` starts blank |
| `options` | — | JSON string. Empty/omitted → defaults |

Main task keys: `id`, `text`, `start_date` (`"YYYY-MM-DD"`), `duration` (days),
`progress` (0–1), `parent` (hierarchy), `type` (`"task"` / `"project"` /
`"milestone"`). Links: `id`, `source`, `target`, `type` (0 = finish-to-start etc.).

**options keys (all optional)**

| Key | Default | Description |
|---|---|---|
| `title` | `"Gantt"` / `"工程表"` on Japanese systems | Dialog title |
| `scale` | `"day"` | Initial zoom scale: `"day"` / `"week"` / `"month"` (switchable in the toolbar) |
| `readOnly` | `false` | true = view mode (no dragging/editing; OK only) |
| `columns` | id/name/start/duration | Left-grid column definitions (subset of DHTMLX columns: `name`,`label`,`width`,`align`) |
| `workdays` | `[1,2,3,4,5]` | Working weekdays (0 = Sun). Non-working days are shaded in the timeline (display only; auto-scheduling is PRO and absent) |
| `holidays` | `[]` | Holiday dates, array of `"YYYY-MM-DD"`. Shaded |
| `range` | auto | `{"start":"YYYY-MM-DD","end":"YYYY-MM-DD"}` pins the visible range |
| `locale` | `"auto"` | `"auto"` = OS locale / `"ja"` / `"en"` |
| `return` | `"json"` | Return shape (json only for now; reserved for extension) |

**Returns**

| Value | Meaning |
|---|---|
| Task JSON | Confirmed with OK. Same shape as input, `{"data":[…],"links":[…]}` (new tasks get `"new_1"`-style sequential ids) |
| *(empty)* | Cancelled (Cancel / window close / ESC) |
| `#NOGUI` / `#NORUNTIME` / `#BADJSON` | Common errors (`#BADJSON` covers both bad `tasks` and bad `options`) |

**Example**

```
// Build JSON from the task table, edit, then write back
Set Variable [ $result ; zgt_Edit ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "holidays" ; $holidaysJson ; JSONArray ]
  )
) ]
// Loop $result tasks back into FM records (boilerplate script in FUNCTIONS)
```

### 4.2 zgt_Export ( tasks ; options )

Renders the chart **without showing a dialog** and returns a PDF or PNG container.
Rendering happens in an offscreen WebView and conversion is **local, via WKWebView
`createPDF` / WebView2 `PrintToPdf`** (no cloud calls).

**options keys** (display keys from §4.1 plus:)

| Key | Default | Description |
|---|---|---|
| `format` | `"pdf"` | `"pdf"` / `"png"` |
| `paper` | `"A4"` | `"A4"` / `"A3"` (landscape fixed). Ignored for png |
| `scale` / `range` / `columns` / `workdays` / `holidays` / `locale` | as zgt_Edit | Output appearance |
| `titleText` | none | Title line at the top of the output (project name, date, …) |

**Returns**: PDF/PNG container (`gantt.pdf` / `gantt.png`) / `#NOGUI` / `#NORUNTIME` /
`#BADJSON`

```
// A3-landscape weekly PDF for external submission
Set Field [ Project::GanttPDF ; zgt_Export ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "format" ; "pdf" ; JSONString ] ;
    [ "paper" ; "A3" ; JSONString ] ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "titleText" ; Project::Name & " — Schedule (as of " & Get(CurrentDate) & ")" ; JSONString ]
  )
) ]
```

### 4.3 zgt_Version

Returns the plug-in version string, e.g. `0.1.0`. Also an "is the plug-in loaded?"
probe.

## 5. Editor UI

```
┌──────────────────────────────────────────────────────────┐
│ [+Task][Delete]  Scale:[Day][Week][Month]  [Today]  [Cancel][OK] │
│ ┌─────────────┬──────────────────────────────────────┐ │
│ │ Name│Start│Dur │  bars (drag to move/resize/progress, links)  │ │
│ │  └ subtask…    │  ◆ milestone                          │ │
│ └─────────────┴──────────────────────────────────────┘ │
└──────────────────────────────────────────────────────────┘
```

- Provided within Community-edition scope: add/delete tasks, double-click (lightbox)
  editing plus inline grid editing, drag to move / resize / set progress, drag-created
  and deletable dependency links (four link types with lag), hierarchy (parent/child),
  milestones, holiday shading
- **Not provided (PRO-only; see RESEARCH §2 feature table)**: auto-scheduling, critical
  path, resource management, baselines, undo/redo (→ we ship a single hand-rolled
  snapshot undo: a "reset to as-opened" button)
- Large window (90% of screen), resizable
- UI strings ship in en + ja, switched by OS locale (DHTMLX locale mechanism + own strings)

## 6. Behavioral details

- **Modal & synchronous** (zgt_Edit). zgt_Export is invisible and synchronous (blocks a
  few hundred ms until rendering completes)
- **Date format**: `"YYYY-MM-DD"` fixed on both input and output (FM conversion
  boilerplate lives in FUNCTIONS)
- **IDs**: existing task ids are preserved on return. Tasks created in the editor come
  back as `"new_1"`-style sequential ids, to be replaced with real primary keys by the
  FM write-back script
- **Scale**: designed for ~500 tasks / 1000 links (DHTMLX handles thousands, but the
  FM JSON round-trip and write-back loop become the bottleneck first)
- **Holidays**: `workdays` / `holidays` only shade the timeline (durations stay
  calendar-day based; workday-based duration math is a PRO work-time feature and out of
  scope — documented)

## 7. Documentation & distribution

- README / FUNCTIONS / CHANGELOG / SPEC are maintained as en + ja pairs
  (per bilingual-root-docs)
- LICENSE includes the DHTMLX Gantt Community (v10, MIT) notice. Distribution follows
  the usual zoo-* pattern (ad-hoc-signed Mac build, Windows `.fmx64`)
- FUNCTIONS must include the task-table ⇄ JSON boilerplate (ExecuteSQL assembly and the
  write-back loop script template)

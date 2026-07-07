**Read this in other languages:** [日本語](README.ja.md)

# ZooGantt

A FileMaker plug-in for Gantt charts. It opens a list of tasks (JSON) in a **modal
DHTMLX Gantt editor** — drag to reschedule, wire up dependencies, add and delete tasks —
and returns the edited task JSON. It also **exports the chart as a PDF or PNG container**,
fully locally, with nothing sent to the cloud.

Built for in-house project and schedule management: edit internally, hand the exported
PDF to a client.

The editor is a self-contained HTML app (powered by an embedded
[DHTMLX Gantt](https://dhtmlx.com/docs/products/dhtmlxGantt/) Community Edition v10, MIT)
hosted in a native window — WKWebView on macOS, WebView2 on Windows. No runtime
dependencies, no external files.

## Features

- **Edit**: drag to move / resize bars, drag the progress handle, add & delete tasks,
  double-click for the lightbox, inline grid editing
- **Dependencies**: draw and delete links (4 link types), parent/child hierarchy,
  milestones
- **Scales**: day / week / month, switchable in the toolbar; "today" jump
- **Working days & holidays** shaded on the timeline (`workdays` / `holidays`)
- **One-step Undo**: a "reset to the state it opened in" button (Community edition has no
  native undo/redo)
- **Local export** to PDF (A4 / A3 landscape, scaled to fit one page, with an optional
  title line) or PNG at 2× resolution — via WKWebView `createPDF` / WebView2 `PrintToPdf`,
  never the DHTMLX cloud export service
- Dates are `"YYYY-MM-DD"` in and out; new task ids come back as `new_1`, `new_2`…
- English / Japanese UI (follows the OS locale)

## Functions

| Function | Description |
|---|---|
| `zgt_Edit ( tasks ; options )` | Open the modal Gantt editor. Returns the edited task JSON (`{"data":[…],"links":[…]}`). Empty on cancel. |
| `zgt_Export ( tasks ; options )` | Render the Gantt off-screen (no dialog) and return it as a PDF/PNG container (`gantt.pdf` / `gantt.png`). |
| `zgt_Version` | Returns the plug-in version. |

Special return values: `#NOGUI` (headless host: Server / WebDirect), `#NORUNTIME`
(Windows without the WebView2 runtime, or a render failure), `#BADJSON` (invalid `tasks`
or `options`).

See [FUNCTIONS.md](FUNCTIONS.md) for the full reference, all `options` keys, and
copy-paste recipes for the Task-table ⇄ JSON round trip (ExecuteSQL builder + a
three-branch write-back script). For a step-by-step walkthrough — install, the
editor, and export — see the [user manual](docs/MANUAL.md).

## Quick start

```
// open the editor on a JSON you built from your tasks table
Set Variable [ $result ; Value: zgt_Edit ( $tasksJson ; "{\"scale\":\"week\"}" ) ]
// $result is {"data":[…],"links":[…]} on OK, empty on cancel
// write it back with the template in FUNCTIONS.md

// export an A3 PDF for a client (no dialog, fully local)
Set Field [ Project::GanttPDF ;
  zgt_Export ( $tasksJson ; "{\"paper\":\"A3\",\"scale\":\"week\",\"titleText\":\"Schedule\"}" ) ]
```

## Platform support

| Platform | Binary | Status |
|---|---|---|
| macOS (Apple silicon + Intel) | `ZooGantt.fmplugin` (universal) | ✅ verified on FileMaker Pro (Mac) |
| Windows x64 (FileMaker 19+) | `ZooGantt.fmx64` | ✅ verified on FileMaker Pro 19 (Windows 11; needs the WebView2 runtime, preinstalled on Win 11) |
| Windows 32-bit (FileMaker 11–15) | — | Not supported (no WebView2 for that generation) |
| FileMaker Server / WebDirect | — | No GUI; the functions return `#NOGUI` |

## Install

- **macOS**: copy `ZooGantt.fmplugin` to `~/Library/Application Support/FileMaker/Extensions/`
  and restart FileMaker Pro. The plug-in is ad-hoc signed; if Gatekeeper complains,
  right-click → Open once, or `xattr -dr com.apple.quarantine ZooGantt.fmplugin`.
- **Windows**: copy `ZooGantt.fmx64` to the FileMaker `Extensions` folder
  (e.g. `%LOCALAPPDATA%\FileMaker\Extensions`) and restart FileMaker Pro.

Prebuilt binaries are in [`dist/`](dist/).

## Build

```bash
# regenerate the embedded HTML (only after editing webview/gantt.html or the vendored gantt files)
python3 tools/embed_gantt.py

# macOS universal + install to Extensions
UNIVERSAL=1 INSTALL=1 ./build-mac.sh

# Windows x64 (Visual Studio Build Tools required)
build-windows.bat
```

## Notes

- `webview/gantt.html` also runs standalone in a browser for testing (a mock bridge and
  sample data appear when no native bridge is present).
- Tested up to 500 tasks (renders in ~2 s, ~56 KB round-trip JSON); on both platforms the
  PDF/PNG output is byte-identical in format and pixel size.
- Working-day duration math (excluding weekends) is a DHTMLX PRO feature and is out of
  scope; `workdays` / `holidays` shade the timeline only. Durations are calendar days.

## License

See [LICENSE](LICENSE). Bundles DHTMLX Gantt Community Edition v10 (MIT). Do not downgrade
the vendored copy below v10 — earlier "Standard" editions were GPLv2.

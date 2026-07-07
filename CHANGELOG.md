**Read this in other languages:** [日本語](CHANGELOG.ja.md)

# Changelog

## 0.1.0 — 2026-07-06

Initial release.

- `zgt_Edit ( tasks ; options )` — modal DHTMLX Gantt editor (Community v10, MIT): drag to move / resize bars and progress, add & delete tasks, lightbox and inline grid editing, dependency links (4 types), parent/child hierarchy, milestones, day/week/month scales, `workdays` / `holidays` timeline shading, one-step "reset to opened state"
- `zgt_Export ( tasks ; options )` — dialog-free off-screen render to a PDF/PNG container; A4/A3 landscape scaled to fit one page with an optional `titleText`, PNG at 2× resolution; fully local (WKWebView `createPDF` / WebView2 `PrintToPdf`), no cloud export service
- `zgt_Version`
- Dates are `"YYYY-MM-DD"` in and out; new tasks come back as `new_N`, new links as `new_l_N`; existing ids preserved; `progress` 0–1
- Editor window at ~90% of the work area, resizable; en/ja UI following the OS locale
- macOS universal (`.fmplugin`, WKWebView) + Windows x64 (`.fmx64`, WebView2, DPI-aware, static WebView2 loader — no extra DLLs)
- Headless hosts return `#NOGUI`; Windows without the WebView2 runtime returns `#NORUNTIME`; invalid `tasks` / `options` returns `#BADJSON`
- FUNCTIONS.md ships copy-paste recipes: ExecuteSQL JSON builder and a three-branch (update / insert / delete) write-back script
- Verified on FileMaker Pro (macOS) and FileMaker Pro 19 (Windows 11): edit round trip incl. drag reschedule / new-id `new_N` / delete / cancel / readOnly, 500-task load (~2 s), and A3 PDF + PNG export (identical format and pixel size on both platforms)

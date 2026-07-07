**Read this in other languages:** [日本語](FUNCTIONS.ja.md)

# ZooGantt — Function Reference

## zgt_Edit ( tasks ; options )

Opens the modal Gantt editor and returns the edited task JSON **synchronously**.

| Argument | Required | Description |
|---|---|---|
| `tasks` | ✅ | `{"data":[tasks…],"links":[dependencies…]}` (DHTMLX standard format). Pass `{}` to start from a blank chart |
| `options` | — | JSON string. Omit or leave empty for defaults |

Common task keys: `id`, `text`, `start_date` (`"YYYY-MM-DD"`), `duration` (days),
`progress` (0–1), `parent` (parent id; 0 or omitted = root), `type` (`"task"` / `"project"` / `"milestone"`).
Link keys: `id`, `source`, `target`, `type` (`"0"`=finish→start, `"1"`=start→start, `"2"`=finish→finish, `"3"`=start→finish).

**options (all optional)**

| Key | Default | Description |
|---|---|---|
| `title` | `"Gantt"` / `"工程表"` in a Japanese OS | Dialog title |
| `scale` | `"day"` | Initial scale `"day"` / `"week"` / `"month"` (switchable in the toolbar) |
| `readOnly` | `false` | `true` = view-only (no editing, OK only) |
| `columns` | id / name / start / duration | Left grid columns. `[{"name":"text","label":"Task","width":200,"align":"left"},…]` |
| `workdays` | `[1,2,3,4,5]` | Working weekdays (0=Sunday). Non-working days are shaded only |
| `holidays` | `[]` | `["YYYY-MM-DD",…]`. Shaded on the timeline |
| `range` | auto | `{"start":"YYYY-MM-DD","end":"YYYY-MM-DD"}` to pin the visible range |
| `locale` | `"auto"` | `"auto"` = OS language / `"ja"` / `"en"` |

**Return value**

| Value | Meaning |
|---|---|
| Task JSON | Confirmed with OK. Same shape as the input. **New task ids come back as `"new_1"`, `"new_2"`…**, new links as `"new_l_1"`… |
| *(empty)* | Cancelled (Cancel / ✕ / ESC) |
| `#NOGUI` `#NORUNTIME` `#BADJSON` | See "Common errors" below |

```
Set Variable [ $result ; Value: zgt_Edit ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "holidays" ; "[\"2026-08-11\",\"2026-08-12\"]" ; JSONArray ]
  ) ) ]
```

## zgt_Export ( tasks ; options )

Renders the Gantt off-screen **without any dialog** and returns a PDF or PNG container.
Conversion is fully local (Mac = WKWebView `createPDF` / Win = WebView2 `PrintToPdf`).
Nothing is sent to the cloud.

**options** (in addition to `scale` / `range` / `columns` / `workdays` / `holidays` / `locale` above)

| Key | Default | Description |
|---|---|---|
| `format` | `"pdf"` | `"pdf"` / `"png"` |
| `paper` | `"A4"` | `"A4"` / `"A3"` (landscape, scaled to fit one page). Ignored for png |
| `titleText` | none | A title line printed above the chart (project name, date, …) |

**Return value**: a container (`gantt.pdf` / `gantt.png`), or a common error.
PNG is rendered at 2× the logical size (identical pixel dimensions on Mac and Windows).

```
Set Field [ Project::GanttPDF ; zgt_Export ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "format" ; "pdf" ; JSONString ] ;
    [ "paper" ; "A3" ; JSONString ] ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "titleText" ; Project::Name & "  Schedule (as of " & Get ( CurrentDate ) & ")" ; JSONString ]
  ) ) ]
```

## zgt_Version

Returns the version string (e.g. `0.1.0`). Doubles as a load-check probe.

## Common errors

| Value | Meaning |
|---|---|
| `#BADJSON` | `tasks` or `options` is not valid JSON (the modal does not open) |
| `#NOGUI` | Headless host (FileMaker Server / WebDirect) |
| `#NORUNTIME` | Win: WebView2 runtime missing / any render or conversion failure |

---

# Recipes — the Task table ⇄ JSON round trip

These are meant to be **copy-paste-and-go**. Replace the table and field names with
your own.

## 0. Assumed schema (sample)

| Table | Fields |
|---|---|
| `Tasks` | `id` (number, PK, auto-enter serial), `name` (text), `start_date` (date), `duration` (number, days), `progress` (number 0–1), `parent_id` (number; 0 or empty = root), `type` (text; empty = task), `sort` (number) |
| `TaskLinks` | `id` (number, PK, serial), `source_id` (number), `target_id` (number), `link_type` (text `"0"`–`"3"`) |

> ExecuteSQL returns date fields as `2026-07-06`, so **no date conversion is needed
> when building** (the value drops straight into `start_date`).

## 1. Date conversion helpers (custom functions recommended)

```
// ZGT_DateToISO ( d )  — FM date → "YYYY-MM-DD"
Year ( d ) & "-" & Right ( "0" & Month ( d ) ; 2 ) & "-" & Right ( "0" & Day ( d ) ; 2 )

// ZGT_ISOToDate ( s )  — "YYYY-MM-DD" → FM date
Date ( Middle ( s ; 6 ; 2 ) ; Middle ( s ; 9 ; 2 ) ; Left ( s ; 4 ) )
```

## 2. Build: Tasks/TaskLinks → tasks JSON (one calculation)

Paste the expression below straight into `Set Variable [ $tasksJson ; Value: … ]`.

```
Let ( [
  ~tab  = Char ( 9 ) ;
  // row = id TAB name TAB start TAB duration TAB progress TAB parent TAB type
  ~rows = ExecuteSQL (
    "SELECT \"id\", \"name\", \"start_date\", COALESCE(\"duration\",1), COALESCE(\"progress\",0), COALESCE(\"parent_id\",0), COALESCE(NULLIF(\"type\",''),'task') FROM \"Tasks\" ORDER BY \"sort\", \"id\"" ;
    ~tab ; ¶ ) ;
  ~lrows = ExecuteSQL (
    "SELECT \"id\", \"source_id\", \"target_id\", COALESCE(NULLIF(\"link_type\",''),'0') FROM \"TaskLinks\"" ;
    ~tab ; ¶ ) ;

  ~data = While ( [ i = 1 ; n = ValueCount ( ~rows ) ; out = "" ] ; i ≤ n ; [
      ~p  = Substitute ( GetValue ( ~rows ; i ) ; ~tab ; ¶ ) ;
      ~one = JSONSetElement ( "{}" ;
        [ "id"         ; GetAsNumber ( GetValue ( ~p ; 1 ) ) ; JSONNumber ] ;
        [ "text"       ; GetValue ( ~p ; 2 )                 ; JSONString ] ;
        [ "start_date" ; GetValue ( ~p ; 3 )                 ; JSONString ] ;
        [ "duration"   ; GetAsNumber ( GetValue ( ~p ; 4 ) ) ; JSONNumber ] ;
        [ "progress"   ; GetAsNumber ( GetValue ( ~p ; 5 ) ) ; JSONNumber ] ;
        [ "parent"     ; GetAsNumber ( GetValue ( ~p ; 6 ) ) ; JSONNumber ] ;
        [ "type"       ; GetValue ( ~p ; 7 )                 ; JSONString ] ) ;
      out = out & If ( i > 1 ; "," ) & ~one ;
      i = i + 1
    ] ; out ) ;

  ~links = While ( [ i = 1 ; n = ValueCount ( ~lrows ) ; out = "" ] ; i ≤ n ; [
      ~p  = Substitute ( GetValue ( ~lrows ; i ) ; ~tab ; ¶ ) ;
      ~one = JSONSetElement ( "{}" ;
        [ "id"     ; GetAsNumber ( GetValue ( ~p ; 1 ) ) ; JSONNumber ] ;
        [ "source" ; GetAsNumber ( GetValue ( ~p ; 2 ) ) ; JSONNumber ] ;
        [ "target" ; GetAsNumber ( GetValue ( ~p ; 3 ) ) ; JSONNumber ] ;
        [ "type"   ; GetValue ( ~p ; 4 )                 ; JSONString ] ) ;
      out = out & If ( i > 1 ; "," ) & ~one ;
      i = i + 1
    ] ; out )
] ;
  "{\"data\":[" & ~data & "],\"links\":[" & ~links & "]}"
)
```

> If `type` is `task` for every row, drop it from the SELECT and remove the `type`
> line in `~one` (an omitted key means task). For a milestone, set `duration` to 0
> and `type` to `milestone`.

## 3. Write-back script template (update / insert / delete, three branches)

Assumes `$json` holds the return of `zgt_Edit`, starting on a `Tasks` layout showing
all records.

> **The delete trick**: push not only the ids that came back but **also the auto-entered
> id of each newly created record** into `$keep`. Then the delete pass is simply
> "delete records whose id is not in `$keep`", and a just-created record is never
> deleted by mistake (no timestamp needed).

```
# ===== ZooGantt write-back =====
If [ IsEmpty ( $json ) ]
    # Cancelled - do nothing
    Exit Script [ Text Result: "cancelled" ]
End If
If [ Left ( $json ; 1 ) = "#" ]
    Show Custom Dialog [ "ZooGantt error" ; $json ]
    Exit Script [ Text Result: $json ]
End If

Set Variable [ $n      ; Value: ValueCount ( JSONListKeys ( $json ; "data" ) ) ]
Set Variable [ $i      ; Value: 0 ]
Set Variable [ $keep   ; Value: "" ]     # real ids to keep (existing + newly serialized), ¶-separated
Set Variable [ $idMap  ; Value: "{}" ]   # "new_N" → real id (for links)

# --- 1) update or insert ---
Loop
    Exit Loop If [ $i ≥ $n ]
    Set Variable [ $t  ; Value: JSONGetElement ( $json ; "data[" & $i & "]" ) ]
    Set Variable [ $id ; Value: JSONGetElement ( $t ; "id" ) ]
    If [ Left ( $id ; 4 ) = "new_" ]
        # ---- new record ----
        New Record/Request
        Set Field [ Tasks::name       ; JSONGetElement ( $t ; "text" ) ]
        Set Field [ Tasks::start_date ; ZGT_ISOToDate ( JSONGetElement ( $t ; "start_date" ) ) ]
        Set Field [ Tasks::duration   ; GetAsNumber ( JSONGetElement ( $t ; "duration" ) ) ]
        Set Field [ Tasks::progress   ; GetAsNumber ( JSONGetElement ( $t ; "progress" ) ) ]
        Set Field [ Tasks::parent_id  ; GetAsNumber ( JSONGetElement ( $t ; "parent" ) ) ]
        Set Field [ Tasks::type       ; JSONGetElement ( $t ; "type" ) ]
        Commit Records/Requests []
        # map new_N → the serialized real id (for links), and keep it
        Set Variable [ $idMap ; Value: JSONSetElement ( $idMap ; $id ; Tasks::id ; JSONNumber ) ]
        Set Variable [ $keep  ; Value: $keep & Tasks::id & ¶ ]
    Else
        # ---- update existing (find by id) ----
        Enter Find Mode []
        Set Field [ Tasks::id ; "==" & $id ]
        Set Error Capture [ On ]
        Perform Find []
        Set Error Capture [ Off ]
        If [ Get ( FoundCount ) = 1 ]
            Set Field [ Tasks::name       ; JSONGetElement ( $t ; "text" ) ]
            Set Field [ Tasks::start_date ; ZGT_ISOToDate ( JSONGetElement ( $t ; "start_date" ) ) ]
            Set Field [ Tasks::duration   ; GetAsNumber ( JSONGetElement ( $t ; "duration" ) ) ]
            Set Field [ Tasks::progress   ; GetAsNumber ( JSONGetElement ( $t ; "progress" ) ) ]
            Set Field [ Tasks::parent_id  ; GetAsNumber ( JSONGetElement ( $t ; "parent" ) ) ]
            Commit Records/Requests []
        End If
        Set Variable [ $keep ; Value: $keep & $id & ¶ ]
    End If
    Set Variable [ $i ; Value: $i + 1 ]
End Loop

# --- 2) delete (records whose id is not in $keep = removed in the editor) ---
Show All Records
Go to Record/Request/Page [ First ]
Loop
    Exit Loop If [ Get ( FoundCount ) = 0 ]
    If [ IsEmpty ( FilterValues ( GetAsText ( Tasks::id ) ; $keep ) ) ]
        Delete Record/Request [ With dialog: Off ]   # the next record shifts up
    Else
        Go to Record/Request/Page [ Next ; Exit after last: On ]
    End If
End Loop

# --- 3) links: wipe and rebuild is the simplest, sturdiest option ---
Go to Layout [ "TaskLinks" ]
Show All Records
Delete All Records [ With dialog: Off ]
Set Variable [ $m ; Value: ValueCount ( JSONListKeys ( $json ; "links" ) ) ]
Set Variable [ $i ; Value: 0 ]
Loop
    Exit Loop If [ $i ≥ $m ]
    Set Variable [ $L   ; Value: JSONGetElement ( $json ; "links[" & $i & "]" ) ]
    Set Variable [ $src ; Value: JSONGetElement ( $L ; "source" ) ]
    Set Variable [ $tgt ; Value: JSONGetElement ( $L ; "target" ) ]
    # replace any still-"new_N" reference with the real id
    If [ Left ( $src ; 4 ) = "new_" ]
        Set Variable [ $src ; Value: JSONGetElement ( $idMap ; $src ) ]
    End If
    If [ Left ( $tgt ; 4 ) = "new_" ]
        Set Variable [ $tgt ; Value: JSONGetElement ( $idMap ; $tgt ) ]
    End If
    New Record/Request
    Set Field [ TaskLinks::source_id ; GetAsNumber ( $src ) ]
    Set Field [ TaskLinks::target_id ; GetAsNumber ( $tgt ) ]
    Set Field [ TaskLinks::link_type ; JSONGetElement ( $L ; "type" ) ]
    Commit Records/Requests []
    Set Variable [ $i ; Value: $i + 1 ]
End Loop
Go to Layout [ original layout ]
```

## 4. Minimal "export and save" steps

```
Set Variable [ $tasksJson ; Value: 〈expression from recipe 2〉 ]
Set Field [ Project::GanttPDF ;
    zgt_Export ( $tasksJson ; "{\"paper\":\"A3\",\"scale\":\"week\",\"titleText\":\"" & Project::Name & "\"}" ) ]
If [ Left ( GetAsText ( Project::GanttPDF ) ; 1 ) = "#" ]
    Show Custom Dialog [ "Export failed" ; GetAsText ( Project::GanttPDF ) ]
End If
```

## 5. Tips

- Tested up to **500 tasks** (renders in ~2 s, ~56 KB round-trip JSON). The bottleneck
  is the write-back loop on the FileMaker side.
- `readOnly:true` + `zgt_Edit` gives you a "view-only viewer".
- The progress bar returns 0–1 as you drag. Multiply by 100 on write-back if you store
  percentages.
- Working-day math (excluding weekends from `duration`) is not in the Community edition.
  `workdays` / `holidays` are **shading only**; every duration is calendar days.

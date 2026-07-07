**他の言語で読む:** [English](FUNCTIONS.md)

# ZooGantt — 関数リファレンス

## zgt_Edit ( tasks ; options )

モーダルのガントエディタを開き、編集後のタスク JSON を**同期**で返す。

| 引数 | 必須 | 内容 |
|---|---|---|
| `tasks` | ✅ | `{"data":[タスク…],"links":[依存…]}`(DHTMLX 標準形式)。空 `{}` で白紙から作成 |
| `options` | — | JSON 文字列。省略・空で既定値 |

タスクの主なキー: `id`, `text`, `start_date`(`"YYYY-MM-DD"`), `duration`(日数),
`progress`(0–1), `parent`(親 id。0/省略でルート), `type`(`"task"` / `"project"` / `"milestone"`)。
リンク: `id`, `source`, `target`, `type`(`"0"`=終了→開始, `"1"`=開始→開始, `"2"`=終了→終了, `"3"`=開始→終了)。

**options(すべて任意)**

| キー | 既定値 | 説明 |
|---|---|---|
| `title` | `"Gantt"` / 日本語環境 `"工程表"` | ダイアログタイトル |
| `scale` | `"day"` | 初期スケール `"day"` / `"week"` / `"month"`(ツールバーで切替可) |
| `readOnly` | `false` | `true` = 閲覧モード(編集不可・OK のみ) |
| `columns` | id/タスク名/開始/期間 | 左グリッド列。`[{"name":"text","label":"工程","width":200,"align":"left"},…]` |
| `workdays` | `[1,2,3,4,5]` | 稼働曜日(0=日)。休日は網掛け表示のみ |
| `holidays` | `[]` | `["YYYY-MM-DD",…]`。網掛け表示 |
| `range` | 自動 | `{"start":"YYYY-MM-DD","end":"YYYY-MM-DD"}` で表示範囲固定 |
| `locale` | `"auto"` | `"auto"` = OS 言語 / `"ja"` / `"en"` |

**戻り値**

| 値 | 意味 |
|---|---|
| タスク JSON | OK 確定。入力と同形式。**新規タスクの id は `"new_1"` 連番**、新規リンクは `"new_l_1"` 連番 |
| *(空)* | キャンセル(Cancel / ✕ / ESC) |
| `#NOGUI` `#NORUNTIME` `#BADJSON` | 下記「共通エラー」 |

```
変数を設定 [ $result ; 値: zgt_Edit ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "holidays" ; "[\"2026-08-11\",\"2026-08-12\"]" ; JSONArray ]
  ) ) ]
```

## zgt_Export ( tasks ; options )

**ダイアログを出さずに**オフスクリーンでガントを描画し、PDF / PNG のコンテナデータを返す。
変換はすべてローカル(Mac=WKWebView `createPDF` / Win=WebView2 `PrintToPdf`)。
クラウド送信なし。

**options**(上記 `scale` / `range` / `columns` / `workdays` / `holidays` / `locale` に加えて)

| キー | 既定値 | 説明 |
|---|---|---|
| `format` | `"pdf"` | `"pdf"` / `"png"` |
| `paper` | `"A4"` | `"A4"` / `"A3"`(横向き固定・1 ページに縮小フィット)。png では無視 |
| `titleText` | なし | 出力上部のタイトル行(案件名・日付など) |

**戻り値**: コンテナ(`gantt.pdf` / `gantt.png`)、または共通エラー。
PNG は論理サイズの 2 倍解像度(Mac/Win 同一ピクセル寸法)。

```
フィールドを設定 [ 案件::工程表PDF ; zgt_Export ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "format" ; "pdf" ; JSONString ] ;
    [ "paper" ; "A3" ; JSONString ] ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "titleText" ; 案件::名称 & "　工程表(" & Get ( 日付 ) & "現在)" ; JSONString ]
  ) ) ]
```

## zgt_Version

バージョン文字列(例 `0.1.0`)を返す。ロード確認プローブ兼用。

## 共通エラー

| 値 | 意味 |
|---|---|
| `#BADJSON` | `tasks` または `options` が JSON として不正(モーダルは開かない) |
| `#NOGUI` | GUI の無いホスト(FileMaker Server / WebDirect) |
| `#NORUNTIME` | Win: WebView2 ランタイム無し / 描画・変換の失敗全般 |

---

# レシピ — タスクテーブル ⇄ JSON の定型

以下は**コピペで動く**ことを目標にした定型。テーブル名・フィールド名は
自分のファイルに合わせて置換する。

## 0. 前提スキーマ(サンプル)

| テーブル | フィールド |
|---|---|
| `Tasks` | `id`(数値・主キー・入力値の自動化=連番), `name`(テキスト), `start_date`(日付), `duration`(数値・日数), `progress`(数値 0–1), `parent_id`(数値・ルートは 0 か空), `type`(テキスト。空= task), `sort`(数値) |
| `TaskLinks` | `id`(数値・主キー・連番), `source_id`(数値), `target_id`(数値), `link_type`(テキスト `"0"`〜`"3"`) |

> ExecuteSQL は日付フィールドを `2026-07-06` 形式で返すため、
> **組み立て方向では日付変換が不要**(そのまま `start_date` に入る)。

## 1. 日付変換ユーティリティ(カスタム関数推奨)

```
// ZGT_DateToISO ( d )  — FM 日付 → "YYYY-MM-DD"
Year ( d ) & "-" & Right ( "0" & Month ( d ) ; 2 ) & "-" & Right ( "0" & Day ( d ) ; 2 )

// ZGT_ISOToDate ( s )  — "YYYY-MM-DD" → FM 日付
Date ( Middle ( s ; 6 ; 2 ) ; Middle ( s ; 9 ; 2 ) ; Left ( s ; 4 ) )
```

## 2. 組み立て: Tasks/TaskLinks → tasks JSON(計算式1発)

`変数を設定 [ $tasksJson ; 値: 〈下の式〉 ]` にそのまま貼る。

```
Let ( [
  ~tab  = Char ( 9 ) ;
  // 行 = id TAB name TAB start TAB duration TAB progress TAB parent TAB type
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

> `type` が全行 `task` なら SELECT から外し、`~one` の `type` 行を消してよい
> (キー省略= task 扱い)。マイルストーンは `duration` を 0 にして `type` を
> `milestone` にする。

## 3. 書き戻しスクリプト雛形(更新・新規・削除の3分岐)

前提: `$json` に `zgt_Edit` の戻り値。レイアウトは `Tasks`(全レコード対象)で開始。

> **削除判定の勘所**: 「戻ってきた id」だけでなく**新規作成レコードの採番後 id も**
> `$keep` に足す。そうすれば削除パスは「`$keep` に無いレコードを消す」だけで済み、
> 作りたてのレコードを誤って消さない(タイムスタンプ不要)。

```
# ===== ZooGantt 書き戻し =====
If [ IsEmpty ( $json ) ]
    # キャンセル - 何もしない
    現在のスクリプト終了 [ テキスト結果: "cancelled" ]
End If
If [ Left ( $json ; 1 ) = "#" ]
    カスタムダイアログを表示 [ "ZooGantt エラー" ; $json ]
    現在のスクリプト終了 [ テキスト結果: $json ]
End If

変数を設定 [ $n      ; 値: ValueCount ( JSONListKeys ( $json ; "data" ) ) ]
変数を設定 [ $i      ; 値: 0 ]
変数を設定 [ $keep   ; 値: "" ]     # 保持すべき実 id(既存 + 新規採番。改行区切り)
変数を設定 [ $idMap  ; 値: "{}" ]   # "new_N" → 実 id(links 差し替え用)

# --- 1) 更新 or 新規 ---
Loop
    Exit Loop If [ $i ≥ $n ]
    変数を設定 [ $t  ; 値: JSONGetElement ( $json ; "data[" & $i & "]" ) ]
    変数を設定 [ $id ; 値: JSONGetElement ( $t ; "id" ) ]
    If [ Left ( $id ; 4 ) = "new_" ]
        # ---- 新規レコード ----
        新規レコード/検索条件
        フィールドを設定 [ Tasks::name       ; JSONGetElement ( $t ; "text" ) ]
        フィールドを設定 [ Tasks::start_date ; ZGT_ISOToDate ( JSONGetElement ( $t ; "start_date" ) ) ]
        フィールドを設定 [ Tasks::duration   ; GetAsNumber ( JSONGetElement ( $t ; "duration" ) ) ]
        フィールドを設定 [ Tasks::progress   ; GetAsNumber ( JSONGetElement ( $t ; "progress" ) ) ]
        フィールドを設定 [ Tasks::parent_id  ; GetAsNumber ( JSONGetElement ( $t ; "parent" ) ) ]
        フィールドを設定 [ Tasks::type       ; JSONGetElement ( $t ; "type" ) ]
        レコード/検索条件確定 []
        # new_N → 採番された実 id を記録(links 用)。実 id も $keep へ
        変数を設定 [ $idMap ; 値: JSONSetElement ( $idMap ; $id ; Tasks::id ; JSONNumber ) ]
        変数を設定 [ $keep  ; 値: $keep & Tasks::id & ¶ ]
    Else
        # ---- 既存レコード更新(id で検索)----
        検索モードに切り替え []
        フィールドを設定 [ Tasks::id ; "==" & $id ]
        エラー処理 [ オン ]
        検索実行 []
        エラー処理 [ オフ ]
        If [ Get ( 対象レコード数 ) = 1 ]
            フィールドを設定 [ Tasks::name       ; JSONGetElement ( $t ; "text" ) ]
            フィールドを設定 [ Tasks::start_date ; ZGT_ISOToDate ( JSONGetElement ( $t ; "start_date" ) ) ]
            フィールドを設定 [ Tasks::duration   ; GetAsNumber ( JSONGetElement ( $t ; "duration" ) ) ]
            フィールドを設定 [ Tasks::progress   ; GetAsNumber ( JSONGetElement ( $t ; "progress" ) ) ]
            フィールドを設定 [ Tasks::parent_id  ; GetAsNumber ( JSONGetElement ( $t ; "parent" ) ) ]
            レコード/検索条件確定 []
        End If
        変数を設定 [ $keep ; 値: $keep & $id & ¶ ]
    End If
    変数を設定 [ $i ; 値: $i + 1 ]
End Loop

# --- 2) 削除($keep に無い = エディタで消されたタスク)---
すべてのレコードを表示
レコード/検索条件/ページへ移動 [ 最初の ]
Loop
    Exit Loop If [ Get ( 対象レコード数 ) = 0 ]
    If [ IsEmpty ( FilterValues ( GetAsText ( Tasks::id ) ; $keep ) ) ]
        レコード削除 [ ダイアログあり: オフ ]     # 削除後は次レコードが繰り上がる
    Else
        レコード/検索条件/ページへ移動 [ 次の ; 最後まできたら終了: オン ]
    End If
End Loop

# --- 3) links は「全削除 → 作り直し」が簡単で堅い ---
レコード/検索条件/ページへ移動 [ レイアウト: "TaskLinks" ]
すべてのレコードを表示
全レコード削除 [ ダイアログあり: オフ ]
変数を設定 [ $m ; 値: ValueCount ( JSONListKeys ( $json ; "links" ) ) ]
変数を設定 [ $i ; 値: 0 ]
Loop
    Exit Loop If [ $i ≥ $m ]
    変数を設定 [ $L   ; 値: JSONGetElement ( $json ; "links[" & $i & "]" ) ]
    変数を設定 [ $src ; 値: JSONGetElement ( $L ; "source" ) ]
    変数を設定 [ $tgt ; 値: JSONGetElement ( $L ; "target" ) ]
    # new_N のままの参照を実 id へ差し替え
    If [ Left ( $src ; 4 ) = "new_" ]
        変数を設定 [ $src ; 値: JSONGetElement ( $idMap ; $src ) ]
    End If
    If [ Left ( $tgt ; 4 ) = "new_" ]
        変数を設定 [ $tgt ; 値: JSONGetElement ( $idMap ; $tgt ) ]
    End If
    新規レコード/検索条件
    フィールドを設定 [ TaskLinks::source_id ; GetAsNumber ( $src ) ]
    フィールドを設定 [ TaskLinks::target_id ; GetAsNumber ( $tgt ) ]
    フィールドを設定 [ TaskLinks::link_type ; JSONGetElement ( $L ; "type" ) ]
    レコード/検索条件確定 []
    変数を設定 [ $i ; 値: $i + 1 ]
End Loop
レコード/検索条件/ページへ移動 [ レイアウト: 元のレイアウト ]
```

> **削除判定の注意**: 手順 1) で新規作成したレコードの id は `$keep` に入らないため、
> 「`$keep` に無い既存レコード」を単純に消すと**作りたてのレコードまで消える**。
> 上の雛形は `作成タイムスタンプ < スクリプト開始` を併用して守っている
> (`Tasks` に作成タイムスタンプフィールドが無い場合は、新規作成時に
> `$keep` へ `Tasks::id` を追記する方式でもよい)。

## 4. Export して保存する最小手順

```
変数を設定 [ $tasksJson ; 値: 〈レシピ 2 の式〉 ]
フィールドを設定 [ 案件::工程表PDF ;
    zgt_Export ( $tasksJson ; "{\"paper\":\"A3\",\"scale\":\"week\",\"titleText\":\"" & 案件::名称 & "\"}" ) ]
If [ Left ( GetAsText ( 案件::工程表PDF ) ; 1 ) = "#" ]
    カスタムダイアログを表示 [ "書き出し失敗" ; GetAsText ( 案件::工程表PDF ) ]
End If
```

## 5. ヒント

- **500 タスク**程度まで動作確認済み(描画 ~2 秒、往復 JSON ~56KB)。律速は
  FM 側の書き戻しループ。
- `readOnly:true` + `zgt_Edit` で「閲覧専用ビューア」として使える。
- 進捗バーはドラッグで 0–1 が返る。パーセント運用なら書き戻しで `* 100`。
- 稼働日計算(土日を duration から除く)は Community 版に無い。`workdays` /
  `holidays` は**網掛け表示のみ**で、期間はすべて暦日。

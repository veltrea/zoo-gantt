**他の言語で読む:** [English](SPEC.md)

# ZooGantt — 仕様設計書

FileMaker 用のガントチャートプラグイン。タスク一覧（JSON）をモーダルの
DHTMLX Gantt エディタで開き、ドラッグでの日程変更・依存関係の編集・タスクの追加削除を
行って、編集後のタスク JSON を返す。ガントチャートの **PDF / PNG 書き出し**
（完全ローカル・クラウド送信なし）にも対応する。

主用途: 社内のプロジェクト・工程管理。編集は社内のみ、書き出した PDF は社外に提出する。

## 1. 識別情報

| 項目 | 値 |
|---|---|
| プラグイン名 | `ZooGantt` |
| プラグイン ID | `Zgnt`（4文字・既存 zoo-* と重複しないことを確認済み 2026-07-05） |
| 関数プレフィックス | `zgt_` |
| 初版バージョン | 0.1.0 |
| ガントエンジン | [DHTMLX Gantt](https://dhtmlx.com/docs/products/dhtmlxGantt/) **Community 版 v10 系** — **MIT**（npm `dhtmlx-gantt`） |

## 2. ライセンス上の取り扱い

DHTMLX Gantt Community 版は **v10 で MIT ライセンスに変更された**（npm v10.0.0 の
LICENSE.md 原文で確認済み 2026-07-05。© XB Software）。商用利用・社内利用・配布・
GitHub 公開のすべてが他の MIT 系 zoo-* と同じ扱いでできる。

**注意点は2つだけ**:
1. **v10 未満に下げない。** 旧バージョンの Standard 版は GPLv2 であり、
   ダウングレードするとコピーレフト義務が復活する。同梱バージョンと LICENSE.md
   原文を `third_party/` に置き、バージョンを HANDOVER に記録する
2. 純正のエクスポートサービス（export.dhtmlx.com へのクラウド送信）は**使わない**
   （社内のプロジェクトデータが外部サービスに送られる。書き出しは §4.2 のローカル方式）

生成した PDF / PNG を社外に提出するのはライセンスと無関係に自由（プログラムの
出力に MIT の条件は及ばない。表記義務もソフト本体の再配布時のみ）。

## 3. 対象プラットフォーム

| プラットフォーム | 対応 | 備考 |
|---|---|---|
| macOS (FMP 19+) | ✅ universal (x86_64 + arm64) | WKWebView モーダル / オフスクリーン |
| Windows x64 (FMP 19+) | ✅ `.fmx64` | WebView2 モーダル / オフスクリーン |
| Windows 32bit / FM11 | ❌ | WebView2 が無い |
| FileMaker Server / WebDirect | ❌ `#NOGUI` を返す | ビルドもしない |

## 4. 関数一覧

### 4.1 zgt_Edit ( tasks ; options )

モーダルのガントエディタを表示し、編集後のタスク JSON を同期で返す。

**パラメータ**

| 名前 | 必須 | 説明 |
|---|---|---|
| `tasks` | ✅ | DHTMLX 標準のデータ形式 JSON: `{"data":[タスク…],"links":[依存…]}`。空 `{}` で白紙から作成 |
| `options` | — | JSON 文字列。省略・空なら既定値 |

タスクの主なキー: `id`, `text`, `start_date`（`"YYYY-MM-DD"`）, `duration`（日数）,
`progress`（0–1）, `parent`（階層）, `type`（`"task"` / `"project"` / `"milestone"`）。
リンク: `id`, `source`, `target`, `type`（0=終了→開始 等）。

**options のキー（すべて任意）**

| キー | 既定値 | 説明 |
|---|---|---|
| `title` | `"Gantt"` / 日本語環境 `"工程表"` | ダイアログタイトル |
| `scale` | `"day"` | 初期表示スケール。`"day"` / `"week"` / `"month"`（ツールバーで切替可） |
| `readOnly` | `false` | true = 閲覧モード（ドラッグ・編集不可、OK のみ） |
| `columns` | id/タスク名/開始日/期間 | 左グリッドの列定義（DHTMLX の columns 形式のサブセット: `name`,`label`,`width`,`align`） |
| `workdays` | `[1,2,3,4,5]` | 稼働曜日（0=日）。休日はタイムラインで網掛け表示（表示のみ。自動スケジューリングは PRO のため無し） |
| `holidays` | `[]` | 祝日・休業日の配列 `"YYYY-MM-DD"`。網掛け表示 |
| `range` | 自動 | `{"start":"YYYY-MM-DD","end":"YYYY-MM-DD"}` で表示範囲固定 |
| `locale` | `"auto"` | `"auto"` = OS ロケール / `"ja"` / `"en"` |
| `return` | `"json"` | 戻り値形式（現状 json のみ。将来拡張枠） |

**戻り値**

| 値 | 意味 |
|---|---|
| タスク JSON | OK で確定。入力と同形式 `{"data":[…],"links":[…]}`（追加タスクの id は `"new_1"` 連番） |
| *(空)* | キャンセル（Cancel / ウインドウクローズ / ESC） |
| `#NOGUI` / `#NORUNTIME` / `#BADJSON` | 共通エラー（`#BADJSON` は tasks・options どちらの不正でも） |

**使用例**

```
// タスクテーブルから JSON を組み立てて編集（組み立ては FUNCTIONS の定型計算式参照）
変数を設定 [ $result ; zgt_Edit ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "holidays" ; $holidaysJson ; JSONArray ]
  )
) ]
// $result のタスクをループで FM レコードへ書き戻す（FUNCTIONS の定型スクリプト参照）
```

### 4.2 zgt_Export ( tasks ; options )

**ダイアログを出さずに**ガントを描画し、PDF または PNG のコンテナデータを返す。
オフスクリーンの WebView でレンダリングし、**WKWebView の `createPDF` /
WebView2 の `PrintToPdf` でローカル変換**する（クラウド送信なし）。

**options のキー**（§4.1 の表示系キーに加えて）

| キー | 既定値 | 説明 |
|---|---|---|
| `format` | `"pdf"` | `"pdf"` / `"png"` |
| `paper` | `"A4"` | `"A4"` / `"A3"`（横向き固定）。png では無視 |
| `scale` / `range` / `columns` / `workdays` / `holidays` / `locale` | zgt_Edit と同じ | 出力の見た目制御 |
| `titleText` | なし | 出力の上部に入れるタイトル行（案件名・日付など） |

**戻り値**: PDF/PNG コンテナ（`gantt.pdf` / `gantt.png`）/ `#NOGUI` / `#NORUNTIME` / `#BADJSON`

```
// 他社提出用の PDF（A3 横・週スケール・タイトル入り）
フィールドを設定 [ 案件::工程表PDF ; zgt_Export ( $tasksJson ;
  JSONSetElement ( "{}" ;
    [ "format" ; "pdf" ; JSONString ] ;
    [ "paper" ; "A3" ; JSONString ] ;
    [ "scale" ; "week" ; JSONString ] ;
    [ "titleText" ; 案件::名称 & "　工程表（" & Get(日付) & "現在）" ; JSONString ]
  )
) ]
```

### 4.3 zgt_Version

バージョン文字列（例 `0.1.0`）を返す。ロード確認プローブ兼用。

## 5. エディタ UI

```
┌──────────────────────────────────────────────────────────┐
│ [＋タスク][削除]  スケール:[日][週][月]  [今日へ]   [キャンセル][OK] │
│ ┌─────────────┬──────────────────────────────────────┐ │
│ │ タスク名│開始│期間 │  ガントバー（ドラッグ移動・伸縮・進捗・依存線） │ │
│ │  └ 子タスク…  │  ◆ マイルストーン                        │ │
│ └─────────────┴──────────────────────────────────────┘ │
└──────────────────────────────────────────────────────────┘
```

- Community 版の範囲で提供: タスクの追加・削除・ダブルクリック編集（lightbox）・
  グリッドのインライン編集、ドラッグでの移動・期間変更・進捗変更、依存線のドラッグ
  作成・削除（4 種のリンクタイプ + ラグ）、階層（親子）、マイルストーン、休日の網掛け
- **PRO 限定のため提供しない**（RESEARCH §2 の機能表参照）: 自動スケジューリング、
  クリティカルパス、リソース管理、ベースライン、Undo/Redo（→ 自作の
  スナップショット Undo を 1 段だけ提供: 「開いた時点に戻す」リセットボタン）
- ウインドウは大きめ（画面の 90%）・リサイズ可
- UI 文字列は en + ja を両方持ち OS ロケールで切替（DHTMLX の locale 機構 + 自前文言）

## 6. 動作仕様の詳細

- **モーダル・同期**（zgt_Edit）。zgt_Export は非表示・同期（レンダリング完了まで数百 ms ブロック）
- **日付の形式**: 入出力とも `"YYYY-MM-DD"` 固定（FM 側の変換式は FUNCTIONS に定型を用意）
- **id の扱い**: 既存タスクの id は保持して返す。エディタ内で新規作成したタスクは
  `"new_1"` からの連番で返し、FM 側で本来の主キーに差し替えてから保存する運用
- **大規模データ**: 500 タスク・1000 リンク程度までを想定（DHTMLX は数千件でも動くが、
  FM との JSON 往復と書き戻しループが先に律速になる）
- **休日表示**: `workdays` / `holidays` はタイムラインの網掛けのみ（期間計算は暦日。
  稼働日ベースの duration 計算は PRO の work time 機能のため対象外と明記）

## 7. ドキュメント・配布

- README / FUNCTIONS / CHANGELOG / SPEC は en + ja のペアで維持（bilingual-root-docs 準拠）
- LICENSE に DHTMLX Gantt Community 版（v10・MIT）の表記を含める。配布形態は
  他の zoo-* と同じ（Mac は ad-hoc 署名済み、Win は `.fmx64`）
- FUNCTIONS には「タスクテーブル ⇄ JSON の定型」（ExecuteSQL での組み立て・
  ループでの書き戻しスクリプト雛形）を必ず載せる

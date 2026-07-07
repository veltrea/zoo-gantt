**他の言語で読む:** [English](README.md)

# ZooGantt

ガントチャート用の FileMaker プラグイン。タスク一覧(JSON)を**モーダルの DHTMLX Gantt
エディタ**で開き、ドラッグでの日程変更・依存関係の編集・タスクの追加削除を行って、
編集後のタスク JSON を返す。さらにチャートを **PDF / PNG のコンテナデータとして書き出す**
——完全ローカルで、クラウドには一切送信しない。

用途は社内のプロジェクト・工程管理。編集は社内で行い、書き出した PDF を社外に提出する。

エディタは自己完結型の HTML アプリ(埋め込み済みの
[DHTMLX Gantt](https://dhtmlx.com/docs/products/dhtmlxGantt/) Community 版 v10・MIT)で、
ネイティブウインドウ(macOS = WKWebView / Windows = WebView2)にホストされる。ランタイム
依存も外部ファイルも無い。

## 特徴

- **編集**: バーのドラッグ移動・伸縮、進捗ハンドルのドラッグ、タスクの追加・削除、
  ダブルクリックの lightbox、グリッドのインライン編集
- **依存関係**: 依存線のドラッグ作成・削除(4 種のリンクタイプ)、親子階層、
  マイルストーン
- **スケール**: 日 / 週 / 月をツールバーで切替、「今日へ」ジャンプ
- **稼働日・祝日**をタイムラインに網掛け表示(`workdays` / `holidays`)
- **1 段の Undo**: 「開いた時点に戻す」リセットボタン(Community 版に undo/redo は無い)
- **ローカル書き出し**: PDF(A4 / A3 横・1 ページ縮小フィット・タイトル行つき)または
  PNG(2 倍解像度)。WKWebView `createPDF` / WebView2 `PrintToPdf` で変換し、DHTMLX の
  クラウド書き出しサービスは使わない
- 日付は入出力とも `"YYYY-MM-DD"`、新規タスクの id は `new_1`, `new_2`… で返る
- 英語 / 日本語 UI(OS ロケールに追従)

## 関数

| 関数 | 説明 |
|---|---|
| `zgt_Edit ( tasks ; options )` | モーダルのガントエディタを開く。編集後のタスク JSON(`{"data":[…],"links":[…]}`)を返す。キャンセルで空。 |
| `zgt_Export ( tasks ; options )` | ダイアログを出さずにガントをオフスクリーン描画し、PDF/PNG コンテナ(`gantt.pdf` / `gantt.png`)で返す。 |
| `zgt_Version` | プラグインのバージョンを返す。 |

特殊な戻り値: `#NOGUI`(GUI の無いホスト: Server / WebDirect)、`#NORUNTIME`
(Windows で WebView2 ランタイム無し、または描画失敗)、`#BADJSON`(`tasks` / `options`
が不正)。

全 `options` キーと、タスクテーブル ⇄ JSON の定型(ExecuteSQL 組み立て + 3 分岐書き戻し
スクリプト)は [FUNCTIONS.ja.md](FUNCTIONS.ja.md) を参照。導入・エディタ操作・書き出しを
順を追って説明する[ユーザーマニュアル](docs/MANUAL.ja.md)もあります。

## クイックスタート

```
// タスクテーブルから組み立てた JSON でエディタを開く
Set Variable [ $result ; Value: zgt_Edit ( $tasksJson ; "{\"scale\":\"week\"}" ) ]
// $result は OK で {"data":[…],"links":[…]}、キャンセルで空
// FUNCTIONS.ja.md の雛形で書き戻す

// 社外提出用の A3 PDF を書き出す(ダイアログ無し・完全ローカル)
Set Field [ Project::GanttPDF ;
  zgt_Export ( $tasksJson ; "{\"paper\":\"A3\",\"scale\":\"week\",\"titleText\":\"Schedule\"}" ) ]
```

## 対応プラットフォーム

| プラットフォーム | バイナリ | 状態 |
|---|---|---|
| macOS(Apple silicon + Intel) | `ZooGantt.fmplugin`(universal) | ✅ FileMaker Pro(Mac)で検証済み |
| Windows x64(FileMaker 19+) | `ZooGantt.fmx64` | ✅ FileMaker Pro 19(Windows 11)で検証済み。WebView2 ランタイム必須(Win 11 は標準搭載) |
| Windows 32bit(FileMaker 11–15) | — | 非対応(この世代に WebView2 が無い) |
| FileMaker Server / WebDirect | — | GUI が無いため関数は `#NOGUI` を返す |

## インストール

- **macOS**: `ZooGantt.fmplugin` を `~/Library/Application Support/FileMaker/Extensions/`
  にコピーして FileMaker Pro を再起動。ad-hoc 署名のため Gatekeeper に止められたら
  右クリック→開くを一度、または `xattr -dr com.apple.quarantine ZooGantt.fmplugin`。
- **Windows**: `ZooGantt.fmx64` を FileMaker の `Extensions` フォルダ
  (例 `%LOCALAPPDATA%\FileMaker\Extensions`)にコピーして FileMaker Pro を再起動。

ビルド済みバイナリは [`dist/`](dist/) にある。

## ビルド

```bash
# 埋め込み HTML を再生成(webview/gantt.html や同梱 gantt ファイルを編集した後だけ)
python3 tools/embed_gantt.py

# macOS universal + Extensions へ導入
UNIVERSAL=1 INSTALL=1 ./build-mac.sh

# Windows x64(Visual Studio Build Tools が必要)
build-windows.bat
```

## メモ

- `webview/gantt.html` はブラウザ単体でもテスト実行できる(ネイティブブリッジが無いとき
  モックブリッジとサンプルデータが出る)。
- 500 タスクまで動作確認済み(描画 ~2 秒、往復 JSON ~56KB)。両プラットフォームで
  PDF/PNG 出力の形式・ピクセル寸法は一致する。
- 稼働日ベースの期間計算(土日除外)は DHTMLX PRO の機能で対象外。`workdays` /
  `holidays` はタイムラインの網掛けのみで、期間はすべて暦日。

## ライセンス

[LICENSE](LICENSE) を参照。DHTMLX Gantt Community 版 v10(MIT)を同梱する。同梱コピーを
v10 未満に下げないこと——旧「Standard」版は GPLv2 だった。

**他の言語で読む:** [English](CHANGELOG.md)

# 変更履歴

## 0.1.0 — 2026-07-06

初版リリース。

- `zgt_Edit ( tasks ; options )` — モーダルの DHTMLX Gantt エディタ(Community 版 v10・MIT): バーのドラッグ移動・伸縮・進捗、タスクの追加・削除、lightbox とグリッドのインライン編集、依存線(4 種)、親子階層、マイルストーン、日/週/月スケール、`workdays` / `holidays` の網掛け、1 段の「開いた時点に戻す」
- `zgt_Export ( tasks ; options )` — ダイアログ無しのオフスクリーン描画で PDF/PNG コンテナを返す。A4/A3 横・1 ページ縮小フィット・`titleText` 任意、PNG は 2 倍解像度。完全ローカル(WKWebView `createPDF` / WebView2 `PrintToPdf`)でクラウド書き出しは不使用
- `zgt_Version`
- 日付は入出力とも `"YYYY-MM-DD"`、新規タスクは `new_N`・新規リンクは `new_l_N` で返り、既存 id は保持、`progress` は 0–1
- エディタウインドウは作業領域の約 90%・リサイズ可、en/ja UI は OS ロケールに追従
- macOS universal(`.fmplugin`, WKWebView)+ Windows x64(`.fmx64`, WebView2, DPI 対応, WebView2 ローダ静的リンク=追加 DLL 不要)
- GUI の無いホストは `#NOGUI`、Windows で WebView2 ランタイム無しは `#NORUNTIME`、`tasks` / `options` が不正なら `#BADJSON`
- FUNCTIONS.ja.md にコピペで動く定型を同梱: ExecuteSQL の JSON 組み立てと、3 分岐(更新 / 新規 / 削除)の書き戻しスクリプト
- FileMaker Pro(macOS)と FileMaker Pro 19(Windows 11)で検証済み: 編集ラウンドトリップ(ドラッグ日程変更 / 新規 id `new_N` / 削除 / キャンセル / readOnly)、500 タスク負荷(~2 秒)、A3 PDF + PNG 書き出し(両プラットフォームで形式・ピクセル寸法が一致)

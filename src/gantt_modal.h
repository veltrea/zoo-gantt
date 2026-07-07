// gantt_modal.h — ネイティブモーダル/オフスクリーン層(gantt_mac.mm / gantt_win.cpp)との受け渡し。
//
// ネイティブ層は「文字列とバイト列を運ぶだけ」に徹する:
//   - Edit  : tasks/options を JSON 文字列で渡し、編集後の tasks JSON を文字列で受ける。
//   - Export: tasks/options を渡してオフスクリーンで描画させ、PDF/PNG のバイト列を受ける。
// JSON 検証・コンテナ化はすべて ZooGantt.cpp 側。ここは薄いブリッジ struct のみ。
#pragma once

#include <string>
#include <vector>

// zgt_Edit の結果(モーダル同期)。
struct ZgtEditOutcome {
    int status = 0;            // 0=キャンセル 1=OK 2=WebView2 ランタイム無し(Win)
    std::string tasksJson;     // OK 時: 正規化済み {"data":[...],"links":[...]}
};

// zgt_Export の結果(オフスクリーン同期・非表示レンダリング)。
struct ZgtExportOutcome {
    int status = 0;            // 0=失敗 1=OK 2=WebView2 ランタイム無し(Win)
    bool isPng = false;        // true=PNG / false=PDF
    std::vector<unsigned char> bytes;   // 生成された PDF/PNG のバイト列
};

#if defined(__APPLE__)
ZgtEditOutcome ZGT_RunEditorMac ( const std::string& tasksJson,
                                  const std::string& optionsJson,
                                  const std::string& locale,
                                  const std::string& title );
ZgtExportOutcome ZGT_RunExportMac ( const std::string& tasksJson,
                                    const std::string& optionsJson,
                                    const std::string& locale );
#elif defined(_WIN32) && defined(_WIN64)
ZgtEditOutcome ZGT_RunEditorWin ( const std::string& tasksJson,
                                  const std::string& optionsJson,
                                  const std::string& locale,
                                  const std::string& title );
ZgtExportOutcome ZGT_RunExportWin ( const std::string& tasksJson,
                                    const std::string& optionsJson,
                                    const std::string& locale );
#endif

//
//  gantt_win.cpp — Windows ネイティブ層(Win32 窓 + WebView2 に gantt.html をホスト)。
//
//  ZooGantt.cpp から呼ばれる 2 経路(Mac の gantt_mac.mm と対):
//   1. ZGT_RunEditorWin — 同期モーダル(所有ウインドウを無効化 + 自前メッセージポンプ)で
//      編集後のタスク JSON を返す(キャンセル/×閉じは status=0)。窓は作業領域の 90%・リサイズ可。
//   2. ZGT_RunExportWin — ダイアログを出さず、画面外の非表示窓で gantt.html(export モード)を
//      レンダリングし、描画完了(ZGT:RENDERED)を受けて PrintToPdf / CapturePreview でローカルに
//      PDF/PNG 化してバイト列を返し、破棄する。
//
//  メッセージ規約(gantt.html の sendToHost / message listener と対。
//  巨大 tasks JSON を native 側でパースしないためのプレフィックス分割):
//    JS → native : "ZGT:READY:" / "ZGT:OK:<tasksJson>" / "ZGT:CANCEL:" /
//                  "ZGT:RENDERED:<format>,<paper>,<w>,<h>" / "ZGT:ERROR:<code>"
//    native → JS : PostWebMessageAsString "ZGTSETUP:<mode>:<locale>:<optionsJson>" /
//                  "ZGTTASKS:<tasksJson>"
//
//  ライフタイム: セッションは shared_ptr で持ち、WebView2 の完了ハンドラにも共有させる。
//  タイムアウトで関数を抜けた後に遅延ハンドラ(PrintToPdf 完了等)が発火しても、
//  セッションが生きているので解放後アクセスにならない。webview/controller の ComPtr は
//  関数末尾で明示 Reset する(handler→session→webview→handler の循環参照を断つ。消すと漏れる)。
//
//  前提: WebView2 ランタイム(Evergreen / Edge)がインストール済み(Win11 は既定で有り)。
//  無い場合は status=2(#NORUNTIME)。ローダは WebView2LoaderStatic.lib を静的リンク(DLL 不要)。
//
// DPI API(GetDpiForWindow / AdjustWindowRectExForDpi)は Windows 10 1607+。
// #define ZGT_EXPORT_DEBUG 1   // Export 段階トレース(%TEMP%\zgt-export.log)。調査時のみ有効化
#if defined(_WIN32_WINNT)
#  undef _WIN32_WINNT
#endif
#define _WIN32_WINNT 0x0A00
#if defined(WINVER)
#  undef WINVER
#endif
#define WINVER 0x0A00

#include <windows.h>
#include <wrl.h>
#include "WebView2.h"

#include "gantt_bundle.h"     // kZgtEditorHTML
#include "gantt_modal.h"
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace Microsoft::WRL;

// ---- UTF-8 <-> UTF-16 --------------------------------------------------------
static std::wstring Widen ( const std::string& s )
{
    if ( s.empty () ) return std::wstring ();
    int n = MultiByteToWideChar ( CP_UTF8, 0, s.c_str (), (int) s.size (), nullptr, 0 );
    std::wstring w ( (size_t) n, 0 );
    MultiByteToWideChar ( CP_UTF8, 0, s.c_str (), (int) s.size (), &w[0], n );
    return w;
}
static std::string Narrow ( const std::wstring& w )
{
    if ( w.empty () ) return std::string ();
    int n = WideCharToMultiByte ( CP_UTF8, 0, w.c_str (), (int) w.size (), nullptr, 0, nullptr, nullptr );
    std::string s ( (size_t) n, 0 );
    WideCharToMultiByte ( CP_UTF8, 0, w.c_str (), (int) w.size (), &s[0], n, nullptr, nullptr );
    return s;
}

// 一時デバッグ: Export の段階トレースを %TEMP%\zgt-export.log に追記(Mac の /tmp/zgt-export.log と対)。
#ifdef ZGT_EXPORT_DEBUG
static void DbgLog ( const char* fmt, ... )
{
    wchar_t dir[MAX_PATH];
    DWORD n = GetTempPathW ( MAX_PATH, dir );
    if ( n == 0 || n >= MAX_PATH ) return;
    std::wstring path = std::wstring ( dir ) + L"zgt-export.log";
    FILE* f = _wfopen ( path.c_str (), L"ab" );
    if ( !f ) return;
    va_list ap;
    va_start ( ap, fmt );
    vfprintf ( f, fmt, ap );
    va_end ( ap );
    fputc ( '\n', f );
    fclose ( f );
}
#else
static inline void DbgLog ( const char*, ... ) {}
#endif

// userDataFolder = %LOCALAPPDATA%\ZooGantt(Program Files 直下の書込不可を回避)。
static std::wstring UserDataFolder ()
{
    wchar_t buf[MAX_PATH];
    if ( GetEnvironmentVariableW ( L"LOCALAPPDATA", buf, MAX_PATH ) )
        return std::wstring ( buf ) + L"\\ZooGantt";
    return std::wstring ();
}

// ============================================================================
//  Edit — 同期モーダル
// ============================================================================

struct EditSession {
    HWND hwnd = nullptr, owner = nullptr;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2>           webview;
    std::wstring setupMsgW;      // "ZGTSETUP:edit:<locale>:<optionsJson>"
    std::wstring tasksMsgW;      // "ZGTTASKS:<tasksJson>"
    std::string  tasksJson;      // ZGT:OK の中身
    int  status = 0;             // 0=キャンセル 1=OK 2=NORUNTIME
    bool done = false;
};

static const DWORD kEditStyle = WS_OVERLAPPEDWINDOW;   // リサイズ可
static const int   kCssMinW = 720;                     // SPEC: 最小 720x480
static const int   kCssMinH = 480;

static LRESULT CALLBACK EditWndProc ( HWND h, UINT m, WPARAM wp, LPARAM lp )
{
    EditSession* s = reinterpret_cast<EditSession*> ( GetWindowLongPtrW ( h, GWLP_USERDATA ) );
    switch ( m ) {
        case WM_SIZE:
            if ( s && s->controller ) { RECT r; GetClientRect ( h, &r ); s->controller->put_Bounds ( r ); }
            return 0;
        case WM_GETMINMAXINFO: {
            UINT dpi = GetDpiForWindow ( h );
            if ( dpi == 0 ) dpi = 96;
            MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*> ( lp );
            RECT cr = { 0, 0, (LONG) ( (long long) kCssMinW * dpi / 96 ),
                              (LONG) ( (long long) kCssMinH * dpi / 96 ) };
            AdjustWindowRectExForDpi ( &cr, kEditStyle, FALSE, 0, dpi );
            mmi->ptMinTrackSize.x = cr.right - cr.left;
            mmi->ptMinTrackSize.y = cr.bottom - cr.top;
            return 0;
        }
        case WM_CLOSE:
            if ( s ) s->done = true;   // × 閉じ = キャンセル(status 0 のまま)
            DestroyWindow ( h );
            return 0;
    }
    return DefWindowProcW ( h, m, wp, lp );
}

ZgtEditOutcome ZGT_RunEditorWin ( const std::string& tasksJson,
                                  const std::string& optionsJson,
                                  const std::string& locale,
                                  const std::string& title )
{
    HRESULT coHr = CoInitializeEx ( nullptr, COINIT_APARTMENTTHREADED );
    bool coInit = SUCCEEDED ( coHr );   // S_OK / S_FALSE

    auto s = std::make_shared<EditSession> ();
    s->setupMsgW = Widen ( "ZGTSETUP:edit:" + locale + ":" + optionsJson );
    s->tasksMsgW = Widen ( "ZGTTASKS:" + tasksJson );
    s->owner = GetActiveWindow ();

    HINSTANCE hInst = GetModuleHandleW ( nullptr );
    static const wchar_t* kClass = L"ZooGanttEditWnd";
    static bool reg = false;
    if ( !reg ) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = EditWndProc; wc.hInstance = hInst; wc.lpszClassName = kClass;
        wc.hCursor = LoadCursorW ( nullptr, reinterpret_cast<LPCWSTR> ( IDC_ARROW ) );
        wc.hbrBackground = (HBRUSH) ( COLOR_WINDOW + 1 );
        RegisterClassW ( &wc ); reg = true;
    }

    s->hwnd = CreateWindowExW ( 0, kClass, Widen ( title ).c_str (),
        kEditStyle, CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, s->owner, nullptr, hInst, nullptr );
    if ( !s->hwnd ) { if ( coInit ) CoUninitialize (); ZgtEditOutcome oc; oc.status = 0; return oc; }
    SetWindowLongPtrW ( s->hwnd, GWLP_USERDATA, (LONG_PTR) s.get () );

    {
        // 初期サイズ: 作業領域の 90% を占めて中央配置(SPEC §5: 大きめ・リサイズ可)。
        RECT wa = { 0, 0, 1280, 800 };
        HMONITOR mon = MonitorFromWindow ( s->hwnd, MONITOR_DEFAULTTONEAREST );
        MONITORINFO mi = { sizeof ( MONITORINFO ) };
        if ( GetMonitorInfoW ( mon, &mi ) ) wa = mi.rcWork;
        int fw = (int) ( ( wa.right - wa.left ) * 0.9 );
        int fh = (int) ( ( wa.bottom - wa.top ) * 0.9 );
        int fx = wa.left + ( ( wa.right - wa.left ) - fw ) / 2;
        int fy = wa.top + ( ( wa.bottom - wa.top ) - fh ) / 2;
        SetWindowPos ( s->hwnd, nullptr, fx, fy, fw, fh, SWP_NOZORDER );
    }

    std::wstring udf = UserDataFolder ();
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions ( nullptr,
        udf.empty () ? nullptr : udf.c_str (), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> (
            [s] ( HRESULT r, ICoreWebView2Environment* env ) -> HRESULT {
                if ( FAILED ( r ) || !env ) { s->status = 2; s->done = true; return S_OK; }
                env->CreateCoreWebView2Controller ( s->hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> (
                        [s] ( HRESULT r2, ICoreWebView2Controller* ctrl ) -> HRESULT {
                            if ( FAILED ( r2 ) || !ctrl ) { s->status = 2; s->done = true; return S_OK; }
                            s->controller = ctrl;
                            ctrl->get_CoreWebView2 ( &s->webview );
                            RECT rc; GetClientRect ( s->hwnd, &rc ); ctrl->put_Bounds ( rc );

                            EventRegistrationToken t1;
                            s->webview->add_WebMessageReceived (
                                Callback<ICoreWebView2WebMessageReceivedEventHandler> (
                                    [s] ( ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a ) -> HRESULT {
                                        LPWSTR m = nullptr;
                                        std::string j;
                                        if ( SUCCEEDED ( a->TryGetWebMessageAsString ( &m ) ) && m ) {
                                            j = Narrow ( std::wstring ( m ) );
                                            CoTaskMemFree ( m );
                                        }
                                        if ( j.compare ( 0, 10, "ZGT:READY:" ) == 0 ) {
                                            // HTML ロード完了 → options/locale → tasks の順で注入
                                            s->webview->PostWebMessageAsString ( s->setupMsgW.c_str () );
                                            s->webview->PostWebMessageAsString ( s->tasksMsgW.c_str () );
                                            return S_OK;
                                        }
                                        if ( j.compare ( 0, 7, "ZGT:OK:" ) == 0 ) {
                                            s->tasksJson = j.substr ( 7 );
                                            s->status = 1;
                                        } else {   // ZGT:CANCEL: / ZGT:ERROR:(parse)ほか
                                            s->status = 0;
                                        }
                                        s->done = true;
                                        PostMessageW ( s->hwnd, WM_APP, 0, 0 );   // ループを起こす
                                        return S_OK;
                                    } ).Get (), &t1 );

                            std::wstring html = Widen ( std::string ( kZgtEditorHTML ) );
                            s->webview->NavigateToString ( html.c_str () );
                            ShowWindow ( s->hwnd, SW_SHOW );
                            SetForegroundWindow ( s->hwnd );
                            return S_OK;
                        } ).Get () );
                return S_OK;
            } ).Get () );

    if ( FAILED ( hr ) ) {
        if ( IsWindow ( s->hwnd ) ) DestroyWindow ( s->hwnd );
        if ( coInit ) CoUninitialize ();
        ZgtEditOutcome oc;
        oc.status = 2;
        return oc;
    }

    if ( s->owner ) EnableWindow ( s->owner, FALSE );   // 所有ウインドウを無効化 = モーダル
    ShowWindow ( s->hwnd, SW_SHOW );

    MSG msg;
    while ( !s->done && GetMessageW ( &msg, nullptr, 0, 0 ) ) {
        TranslateMessage ( &msg );
        DispatchMessageW ( &msg );
    }

    if ( s->owner ) { EnableWindow ( s->owner, TRUE ); SetActiveWindow ( s->owner ); }
    if ( IsWindow ( s->hwnd ) ) SetWindowLongPtrW ( s->hwnd, GWLP_USERDATA, 0 );
    if ( s->controller ) s->controller->Close ();
    s->webview.Reset ();      // 循環参照(webview→handler→session→webview)を断つ。消すと漏れる
    s->controller.Reset ();
    if ( IsWindow ( s->hwnd ) ) DestroyWindow ( s->hwnd );
    if ( coInit ) CoUninitialize ();

    ZgtEditOutcome oc;
    oc.status = s->status;
    if ( s->status == 1 ) oc.tasksJson = s->tasksJson;
    return oc;
}

// ============================================================================
//  Export — 非表示レンダリング → PrintToPdf / CapturePreview
// ============================================================================

static const UINT_PTR kTimerDeadline = 1;   // 500ms 周期でタイムアウト監視
static const UINT_PTR kTimerCapture  = 2;   // リサイズ後のレイアウト確定待ち(one-shot)

struct ExportSession : std::enable_shared_from_this<ExportSession> {
    HWND hwnd = nullptr;
    ComPtr<ICoreWebView2Environment> env;
    ComPtr<ICoreWebView2Controller>  controller;
    ComPtr<ICoreWebView2>            webview;
    std::wstring setupMsgW;      // "ZGTSETUP:export:<locale>:<optionsJson>"
    std::wstring tasksMsgW;      // "ZGTTASKS:<tasksJson>"
    bool   isPng = false;
    std::string paper = "A4";    // "A4" / "A3"(横向き)
    double cw = 0, ch = 0;       // コンテンツ実寸(CSS px)
    std::vector<unsigned char> bytes;
    ULONGLONG deadline = 0;      // GetTickCount64 基準
    int  status = 0;             // 0=失敗 1=OK 2=NORUNTIME
    bool done = false;
};

static void ExportCapture ( const std::shared_ptr<ExportSession>& s );

static LRESULT CALLBACK ExportWndProc ( HWND h, UINT m, WPARAM wp, LPARAM lp )
{
    ExportSession* s = reinterpret_cast<ExportSession*> ( GetWindowLongPtrW ( h, GWLP_USERDATA ) );
    if ( m == WM_TIMER && s ) {
        if ( wp == kTimerCapture ) {
            KillTimer ( h, kTimerCapture );
            ExportCapture ( s->shared_from_this () );
            return 0;
        }
        if ( wp == kTimerDeadline && GetTickCount64 () > s->deadline ) {
            DbgLog ( "[export-win] deadline exceeded" );
            s->status = 0;
            s->done = true;
            PostMessageW ( h, WM_APP, 0, 0 );
            return 0;
        }
    }
    return DefWindowProcW ( h, m, wp, lp );
}

// PrintToPdf の出力先(%TEMP%\zgt_<tick>.pdf)。
static std::wstring TempPdfPath ()
{
    wchar_t dir[MAX_PATH];
    DWORD n = GetTempPathW ( MAX_PATH, dir );
    if ( n == 0 || n >= MAX_PATH ) return std::wstring ();
    wchar_t name[64];
    swprintf_s ( name, L"zgt_%llu.pdf", (unsigned long long) GetTickCount64 () );
    return std::wstring ( dir ) + name;
}

static bool ReadAllBytes ( const std::wstring& path, std::vector<unsigned char>& out )
{
    HANDLE f = CreateFileW ( path.c_str (), GENERIC_READ, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
    if ( f == INVALID_HANDLE_VALUE ) return false;
    LARGE_INTEGER sz = {};
    bool ok = GetFileSizeEx ( f, &sz ) && sz.QuadPart > 0 && sz.QuadPart < ( 256ll << 20 );
    if ( ok ) {
        out.resize ( (size_t) sz.QuadPart );
        DWORD rd = 0;
        ok = ReadFile ( f, out.data (), (DWORD) out.size (), &rd, nullptr ) && rd == out.size ();
    }
    CloseHandle ( f );
    return ok;
}

// IStream(CreateStreamOnHGlobal)の全バイトを vector へ。
static bool ReadStreamBytes ( IStream* st, std::vector<unsigned char>& out )
{
    if ( !st ) return false;
    STATSTG stat = {};
    if ( FAILED ( st->Stat ( &stat, STATFLAG_NONAME ) ) ) return false;
    if ( stat.cbSize.QuadPart == 0 || stat.cbSize.QuadPart > ( 256ull << 20 ) ) return false;
    LARGE_INTEGER zero = {};
    if ( FAILED ( st->Seek ( zero, STREAM_SEEK_SET, nullptr ) ) ) return false;
    out.resize ( (size_t) stat.cbSize.QuadPart );
    ULONG rd = 0;
    return SUCCEEDED ( st->Read ( out.data (), (ULONG) out.size (), &rd ) ) && rd == out.size ();
}

// コンテンツ実寸 (cw x ch CSS px) を用紙(A3/A4 横・余白 0.3in)1 ページに収める縮小率。
static double FitScaleFactor ( double cwCss, double chCss, const std::string& paper )
{
    const double margin = 0.3;
    double pw, ph;   // 横向きの実寸(inch): A4=11.69x8.27, A3=16.54x11.69
    if ( paper == "A3" ) { pw = 16.54; ph = 11.69; }
    else                 { pw = 11.69; ph = 8.27;  }
    double availW = pw - margin * 2, availH = ph - margin * 2;
    double wIn = cwCss / 96.0, hIn = chCss / 96.0;
    double scale = ( availW / wIn < availH / hIn ) ? availW / wIn : availH / hIn;
    if ( scale > 1.0 ) scale = 1.0;    // 小さい表は拡大しない(Mac と同じ)
    if ( scale < 0.1 ) scale = 0.1;    // API 下限
    return scale;
}

static void ExportCapture ( const std::shared_ptr<ExportSession>& s )
{
    DbgLog ( "[export-win] capture begin png=%d rect=%.0fx%.0f paper=%s",
             s->isPng ? 1 : 0, s->cw, s->ch, s->paper.c_str () );

    if ( s->isPng ) {
        // ---- PNG: CapturePreview(2x 物理解像度 = Mac Retina と揃える)------------
        ComPtr<IStream> stream;
        if ( FAILED ( CreateStreamOnHGlobal ( nullptr, TRUE, &stream ) ) ) {
            s->status = 0; s->done = true; PostMessageW ( s->hwnd, WM_APP, 0, 0 ); return;
        }
        std::shared_ptr<ExportSession> sp = s;
        ComPtr<IStream> keep = stream;   // ハンドラ完了まで生存させる
        HRESULT hr = s->webview->CapturePreview (
            COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, stream.Get (),
            Callback<ICoreWebView2CapturePreviewCompletedHandler> (
                [sp, keep] ( HRESULT r ) -> HRESULT {
                    bool ok = SUCCEEDED ( r ) && ReadStreamBytes ( keep.Get (), sp->bytes );
                    DbgLog ( "[export-win] CapturePreview done hr=0x%08lX bytes=%u",
                             (unsigned long) r, (unsigned) sp->bytes.size () );
                    sp->status = ok ? 1 : 0;
                    sp->done = true;
                    PostMessageW ( sp->hwnd, WM_APP, 0, 0 );
                    return S_OK;
                } ).Get () );
        if ( FAILED ( hr ) ) {
            DbgLog ( "[export-win] CapturePreview issue failed hr=0x%08lX", (unsigned long) hr );
            s->status = 0; s->done = true; PostMessageW ( s->hwnd, WM_APP, 0, 0 );
        }
        return;
    }

    // ---- PDF: PrintToPdf(用紙横向き・背景印刷・1 ページ縮小フィット)-------------
    ComPtr<ICoreWebView2_7> wv7;
    if ( FAILED ( s->webview.As ( &wv7 ) ) || !wv7 ) {
        DbgLog ( "[export-win] ICoreWebView2_7 unavailable" );
        s->status = 0; s->done = true; PostMessageW ( s->hwnd, WM_APP, 0, 0 ); return;
    }
    ComPtr<ICoreWebView2Environment6> env6;
    ComPtr<ICoreWebView2PrintSettings> ps;
    if ( SUCCEEDED ( s->env.As ( &env6 ) ) && env6 )
        env6->CreatePrintSettings ( &ps );
    if ( ps ) {
        // PageWidth/Height は縦向き表記 + LANDSCAPE 指定(Letter 既定と同じ流儀)。
        double pw = ( s->paper == "A3" ) ? 11.69 : 8.27;
        double ph = ( s->paper == "A3" ) ? 16.54 : 11.69;
        ps->put_Orientation ( COREWEBVIEW2_PRINT_ORIENTATION_LANDSCAPE );
        ps->put_PageWidth ( pw );
        ps->put_PageHeight ( ph );
        ps->put_MarginTop ( 0.3 );  ps->put_MarginBottom ( 0.3 );
        ps->put_MarginLeft ( 0.3 ); ps->put_MarginRight ( 0.3 );
        ps->put_ShouldPrintBackgrounds ( TRUE );      // 祝日陰影・バー色に必須
        ps->put_ShouldPrintHeaderAndFooter ( FALSE );
        double scale = FitScaleFactor ( s->cw, s->ch, s->paper );
        ps->put_ScaleFactor ( scale );
        DbgLog ( "[export-win] print settings paper=%s scale=%.3f", s->paper.c_str (), scale );
    }

    std::wstring path = TempPdfPath ();
    if ( path.empty () ) {
        s->status = 0; s->done = true; PostMessageW ( s->hwnd, WM_APP, 0, 0 ); return;
    }
    std::shared_ptr<ExportSession> sp = s;
    auto pathKeep = std::make_shared<std::wstring> ( path );
    HRESULT hr = wv7->PrintToPdf ( path.c_str (), ps.Get (),
        Callback<ICoreWebView2PrintToPdfCompletedHandler> (
            [sp, pathKeep] ( HRESULT r, BOOL isSuccessful ) -> HRESULT {
                bool ok = SUCCEEDED ( r ) && isSuccessful && ReadAllBytes ( *pathKeep, sp->bytes );
                DbgLog ( "[export-win] PrintToPdf done hr=0x%08lX ok=%d bytes=%u",
                         (unsigned long) r, isSuccessful ? 1 : 0, (unsigned) sp->bytes.size () );
                DeleteFileW ( pathKeep->c_str () );
                sp->status = ok ? 1 : 0;
                sp->done = true;
                PostMessageW ( sp->hwnd, WM_APP, 0, 0 );
                return S_OK;
            } ).Get () );
    if ( FAILED ( hr ) ) {
        DbgLog ( "[export-win] PrintToPdf issue failed hr=0x%08lX", (unsigned long) hr );
        DeleteFileW ( path.c_str () );
        s->status = 0; s->done = true; PostMessageW ( s->hwnd, WM_APP, 0, 0 );
    }
}

// ZGT:RENDERED 受信 → 窓/コントローラをコンテンツ実寸へ張り替え、確定を待ってキャプチャ。
static void ExportOnRendered ( const std::shared_ptr<ExportSession>& s, const std::string& payload )
{
    char fmt[16] = {}, paper[16] = {};
    double w = 0, h = 0;
    if ( sscanf_s ( payload.c_str (), "%15[^,],%15[^,],%lf,%lf",
                    fmt, (unsigned) _countof ( fmt ),
                    paper, (unsigned) _countof ( paper ), &w, &h ) < 4 ) {
        DbgLog ( "[export-win] RENDERED parse failed: %s", payload.c_str () );
        s->status = 0; s->done = true; PostMessageW ( s->hwnd, WM_APP, 0, 0 ); return;
    }
    s->isPng = ( std::string ( fmt ) == "png" );
    s->paper = paper[0] ? paper : "A4";
    s->cw = ( w > 100.0 ) ? w : 100.0;
    s->ch = ( h > 100.0 ) ? h : 100.0;
    DbgLog ( "[export-win] rendered w=%.0f h=%.0f png=%d paper=%s",
             s->cw, s->ch, s->isPng ? 1 : 0, s->paper.c_str () );

    // rasterizationScale を固定(PNG=2x で Mac Retina と揃え、PDF=1x)し、
    // bounds = CSS 実寸 × scale にする。viewport CSS = bounds / scale なので
    // モニタ DPI に依存せずレイアウトがコンテンツ実寸と一致する。
    double rs = s->isPng ? 2.0 : 1.0;
    LONG bw = (LONG) ( s->cw * rs + 0.5 ), bh = (LONG) ( s->ch * rs + 0.5 );
    ComPtr<ICoreWebView2Controller3> c3;
    if ( SUCCEEDED ( s->controller.As ( &c3 ) ) && c3 ) {
        c3->put_ShouldDetectMonitorScaleChanges ( FALSE );
        c3->put_RasterizationScale ( rs );
    } else {
        // 古いランタイム: DPI 追従のまま。bounds は物理 px として DPI を掛ける。
        UINT dpi = GetDpiForWindow ( s->hwnd );
        if ( dpi == 0 ) dpi = 96;
        bw = (LONG) ( s->cw * dpi / 96.0 + 0.5 );
        bh = (LONG) ( s->ch * dpi / 96.0 + 0.5 );
    }
    SetWindowPos ( s->hwnd, nullptr, -32000, -32000, bw, bh,
                   SWP_NOZORDER | SWP_NOACTIVATE );
    RECT rc = { 0, 0, bw, bh };
    s->controller->put_Bounds ( rc );

    SetTimer ( s->hwnd, kTimerCapture, 350, nullptr );   // レイアウト/再ラスタライズ確定待ち
}

ZgtExportOutcome ZGT_RunExportWin ( const std::string& tasksJson,
                                    const std::string& optionsJson,
                                    const std::string& locale )
{
    HRESULT coHr = CoInitializeEx ( nullptr, COINIT_APARTMENTTHREADED );
    bool coInit = SUCCEEDED ( coHr );

    auto s = std::make_shared<ExportSession> ();
    s->setupMsgW = Widen ( "ZGTSETUP:export:" + locale + ":" + optionsJson );
    s->tasksMsgW = Widen ( "ZGTTASKS:" + tasksJson );
    s->deadline = GetTickCount64 () + 25000;   // Mac と同じ 25 秒

    HINSTANCE hInst = GetModuleHandleW ( nullptr );
    static const wchar_t* kClass = L"ZooGanttExportWnd";
    static bool reg = false;
    if ( !reg ) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = ExportWndProc; wc.hInstance = hInst; wc.lpszClassName = kClass;
        wc.hbrBackground = (HBRUSH) ( COLOR_WINDOW + 1 );
        RegisterClassW ( &wc ); reg = true;
    }

    // 画面外の非表示窓(タスクバー/Alt-Tab に出さない)。表示状態にはする =
    // WebView2 は不可視窓では描画を止めるため(Mac の orderBack と同じ発想)。
    s->hwnd = CreateWindowExW ( WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, L"ZooGantt Export",
        WS_POPUP, -32000, -32000, 1400, 1000, nullptr, nullptr, hInst, nullptr );
    if ( !s->hwnd ) { if ( coInit ) CoUninitialize (); ZgtExportOutcome oc; oc.status = 0; return oc; }
    SetWindowLongPtrW ( s->hwnd, GWLP_USERDATA, (LONG_PTR) s.get () );
    ShowWindow ( s->hwnd, SW_SHOWNOACTIVATE );

    std::wstring udf = UserDataFolder ();
    DbgLog ( "[export-win] RunExport begin" );
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions ( nullptr,
        udf.empty () ? nullptr : udf.c_str (), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> (
            [s] ( HRESULT r, ICoreWebView2Environment* env ) -> HRESULT {
                if ( FAILED ( r ) || !env ) {
                    DbgLog ( "[export-win] env failed hr=0x%08lX", (unsigned long) r );
                    s->status = 2; s->done = true;
                    PostMessageW ( s->hwnd, WM_APP, 0, 0 );
                    return S_OK;
                }
                s->env = env;
                env->CreateCoreWebView2Controller ( s->hwnd,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> (
                        [s] ( HRESULT r2, ICoreWebView2Controller* ctrl ) -> HRESULT {
                            if ( FAILED ( r2 ) || !ctrl ) {
                                DbgLog ( "[export-win] controller failed hr=0x%08lX", (unsigned long) r2 );
                                s->status = 2; s->done = true;
                                PostMessageW ( s->hwnd, WM_APP, 0, 0 );
                                return S_OK;
                            }
                            s->controller = ctrl;
                            ctrl->get_CoreWebView2 ( &s->webview );
                            ctrl->put_IsVisible ( TRUE );
                            RECT rc; GetClientRect ( s->hwnd, &rc ); ctrl->put_Bounds ( rc );

                            EventRegistrationToken t1;
                            s->webview->add_WebMessageReceived (
                                Callback<ICoreWebView2WebMessageReceivedEventHandler> (
                                    [s] ( ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a ) -> HRESULT {
                                        LPWSTR m = nullptr;
                                        std::string j;
                                        if ( SUCCEEDED ( a->TryGetWebMessageAsString ( &m ) ) && m ) {
                                            j = Narrow ( std::wstring ( m ) );
                                            CoTaskMemFree ( m );
                                        }
                                        if ( j.compare ( 0, 10, "ZGT:READY:" ) == 0 ) {
                                            DbgLog ( "[export-win] ready -> inject setup+tasks" );
                                            s->webview->PostWebMessageAsString ( s->setupMsgW.c_str () );
                                            s->webview->PostWebMessageAsString ( s->tasksMsgW.c_str () );
                                            return S_OK;
                                        }
                                        if ( j.compare ( 0, 13, "ZGT:RENDERED:" ) == 0 ) {
                                            ExportOnRendered ( s, j.substr ( 13 ) );
                                            return S_OK;
                                        }
                                        if ( j.compare ( 0, 10, "ZGT:ERROR:" ) == 0 ) {
                                            DbgLog ( "[export-win] js error: %s", j.c_str () );
                                            s->status = 0;
                                            s->done = true;
                                            PostMessageW ( s->hwnd, WM_APP, 0, 0 );
                                        }
                                        return S_OK;
                                    } ).Get (), &t1 );

                            std::wstring html = Widen ( std::string ( kZgtEditorHTML ) );
                            s->webview->NavigateToString ( html.c_str () );
                            DbgLog ( "[export-win] NavigateToString issued" );
                            return S_OK;
                        } ).Get () );
                return S_OK;
            } ).Get () );

    if ( FAILED ( hr ) ) {
        DbgLog ( "[export-win] CreateEnvironment failed hr=0x%08lX", (unsigned long) hr );
        if ( IsWindow ( s->hwnd ) ) DestroyWindow ( s->hwnd );
        if ( coInit ) CoUninitialize ();
        ZgtExportOutcome oc;
        oc.status = 2;
        return oc;
    }

    SetTimer ( s->hwnd, kTimerDeadline, 500, nullptr );

    MSG msg;
    while ( !s->done && GetMessageW ( &msg, nullptr, 0, 0 ) ) {
        TranslateMessage ( &msg );
        DispatchMessageW ( &msg );
    }
    DbgLog ( "[export-win] loop end status=%d bytes=%u", s->status, (unsigned) s->bytes.size () );

    KillTimer ( s->hwnd, kTimerDeadline );
    if ( IsWindow ( s->hwnd ) ) SetWindowLongPtrW ( s->hwnd, GWLP_USERDATA, 0 );
    if ( s->controller ) s->controller->Close ();
    s->webview.Reset ();      // 循環参照(webview→handler→session→webview)を断つ。消すと漏れる
    s->controller.Reset ();
    s->env.Reset ();
    if ( IsWindow ( s->hwnd ) ) DestroyWindow ( s->hwnd );
    if ( coInit ) CoUninitialize ();

    ZgtExportOutcome oc;
    oc.status = s->status;
    oc.isPng = s->isPng;
    if ( s->status == 1 ) oc.bytes.swap ( s->bytes );
    return oc;
}

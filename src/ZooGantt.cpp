//
//  ZooGantt.cpp — ガントチャートのモーダル編集と PDF/PNG 書き出しを提供する FileMaker プラグイン。
//
//  タスク一覧(DHTMLX 形式 JSON: {"data":[...],"links":[...]})をネイティブのモーダル窓
//  (Mac=WKWebView / Win=WebView2)に載せた DHTMLX Gantt(Community v10 / MIT)で開き、
//  ドラッグでの日程変更・依存編集・タスク追加削除を行って、編集後のタスク JSON を同期で返す
//  (zgt_Edit)。加えて、ダイアログを出さずにオフスクリーンでガントを描画し、PDF/PNG の
//  コンテナデータを返す(zgt_Export)。PDF/PNG 化は WKWebView createPDF / WebView2 PrintToPdf
//  によるローカル変換で、クラウド送信は一切しない。
//  主用途: 社内の工程管理と、社外提出用の工程表 PDF 作成。
//
//  対応: macOS(universal)/ Windows x64(WebView2)。
//  Windows 32bit(FM11-15)は WebView2 が無いので対象外、Server/WebDirect は GUI が無いので
//  #NOGUI を返す(ビルド対象も Mac + Win x64 のみ)。
//
#define FMX_USE_UNIQUE_PTR 1

#include "FMWrapper/FMXTypes.h"
#include "FMWrapper/FMXText.h"
#include "FMWrapper/FMXFixPt.h"
#include "FMWrapper/FMXData.h"
#include "FMWrapper/FMXBinaryData.h"
#include "FMWrapper/FMXCalcEngine.h"

#include "gantt_modal.h"

#include <string>
#include <vector>
#include <cstring>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

// ============================================================================
//  プラグイン定義
// ============================================================================

static const char* const kPluginID      = "Zgnt";          // 4 文字・全プラグインで一意
static const char* const kPluginName    = "ZooGantt";
static const char* const kPluginVersion = "0.1.0";

// オプション文字列末尾 7 文字(zoo ファミリー共通規約):
//   idx4='1' idx5='n'(Configure 不要) idx6='n' idx7='Y'(Init/Shutdown)
//   idx8='Y'(Idle = Server ロードに必須) idx9='n'(Session 不要) idx10='n'
static const char* const kOptionsTail = "1nnYYnn";

enum { kErrNone = 0, kErrParam = 960 };

enum { kFnVersion = 100, kFnEdit = 101, kFnExport = 102 };

// ホスト種別(kFMXT_Init の parm1)。GUI = Developer(0)/Pro(1)/Runtime(2) のみモーダル可。
static int gHostApp = -1;
static bool IsGuiHost () { return gHostApp == 0 || gHostApp == 1 || gHostApp == 2; }

// ============================================================================
//  fmx::Text → UTF-8(GetUnicode で UTF-16 を取り自前で UTF-8 化)
// ============================================================================

static void AppendUtf8 ( std::string& out, unsigned int cp )
{
    if ( cp < 0x80 ) {
        out.push_back ( static_cast<char> ( cp ) );
    } else if ( cp < 0x800 ) {
        out.push_back ( static_cast<char> ( 0xC0 | ( cp >> 6 ) ) );
        out.push_back ( static_cast<char> ( 0x80 | ( cp & 0x3F ) ) );
    } else if ( cp < 0x10000 ) {
        out.push_back ( static_cast<char> ( 0xE0 | ( cp >> 12 ) ) );
        out.push_back ( static_cast<char> ( 0x80 | ( ( cp >> 6 ) & 0x3F ) ) );
        out.push_back ( static_cast<char> ( 0x80 | ( cp & 0x3F ) ) );
    } else {
        out.push_back ( static_cast<char> ( 0xF0 | ( cp >> 18 ) ) );
        out.push_back ( static_cast<char> ( 0x80 | ( ( cp >> 12 ) & 0x3F ) ) );
        out.push_back ( static_cast<char> ( 0x80 | ( ( cp >> 6 ) & 0x3F ) ) );
        out.push_back ( static_cast<char> ( 0x80 | ( cp & 0x3F ) ) );
    }
}

static std::string TextToUtf8 ( const fmx::Text& t )
{
    const fmx::uint32 n = t.GetSize ();
    if ( n == 0 ) return std::string ();
    std::vector<fmx::uint16> buf ( n );
    t.GetUnicode ( buf.data (), 0, n );
    std::string out;
    out.reserve ( n );
    for ( fmx::uint32 i = 0; i < n; ++i ) {
        unsigned int u = buf[i];
        if ( u >= 0xD800 && u <= 0xDBFF && i + 1 < n ) {   // サロゲートペア
            unsigned int lo = buf[i + 1];
            if ( lo >= 0xDC00 && lo <= 0xDFFF ) {
                AppendUtf8 ( out, 0x10000 + ( ( u - 0xD800 ) << 10 ) + ( lo - 0xDC00 ) );
                ++i;
                continue;
            }
        }
        AppendUtf8 ( out, u );
    }
    return out;
}

static void SetTextResult ( const std::string& s, const fmx::DataVect& parms, fmx::Data& result )
{
    fmx::LocaleUniquePtr defLoc;
    const fmx::Locale& loc = ( parms.Size () > 0 ) ? parms.At ( 0 ).GetLocale () : *defLoc;
    fmx::TextUniquePtr t;
    t->Assign ( s.c_str (), fmx::Text::kEncoding_UTF8 );
    result.SetAsText ( *t, loc, fmx::Data::kDTText );
}

// ============================================================================
//  最小 JSON パーサ(検証 + トップレベルの string / bool 取り出し)
//  tasks/options の #BADJSON 判定と、native が要る値(title / _passthrough)の抽出専用。
//  UI に効く残りのキーは gantt.html 側の JSON.parse が解釈する。
// ============================================================================

namespace minijson {

struct P {
    const char* p;
    const char* e;
    void ws () { while ( p < e && ( *p==' '||*p=='\t'||*p=='\n'||*p=='\r' ) ) ++p; }
    bool lit ( const char* s ) {
        size_t n = strlen ( s );
        if ( (size_t)( e - p ) < n || strncmp ( p, s, n ) != 0 ) return false;
        p += n;
        return true;
    }
    bool str ( std::string* out ) {
        if ( p >= e || *p != '"' ) return false;
        ++p;
        while ( p < e ) {
            unsigned char c = (unsigned char) *p;
            if ( c == '"' ) { ++p; return true; }
            if ( c == '\\' ) {
                ++p;
                if ( p >= e ) return false;
                char esc = *p++;
                if ( out ) {
                    switch ( esc ) {
                        case '"': out->push_back ( '"' ); break;
                        case '\\': out->push_back ( '\\' ); break;
                        case '/': out->push_back ( '/' ); break;
                        case 'b': out->push_back ( '\b' ); break;
                        case 'f': out->push_back ( '\f' ); break;
                        case 'n': out->push_back ( '\n' ); break;
                        case 'r': out->push_back ( '\r' ); break;
                        case 't': out->push_back ( '\t' ); break;
                        case 'u': break;   // 下で処理
                        default: return false;
                    }
                } else if ( esc != '"' && esc != '\\' && esc != '/' && esc != 'b' &&
                            esc != 'f' && esc != 'n' && esc != 'r' && esc != 't' && esc != 'u' ) {
                    return false;
                }
                if ( esc == 'u' ) {
                    if ( e - p < 4 ) return false;
                    unsigned cp = 0;
                    for ( int i = 0; i < 4; ++i ) {
                        char h = *p++;
                        cp <<= 4;
                        if ( h >= '0' && h <= '9' ) cp |= (unsigned)( h - '0' );
                        else if ( h >= 'a' && h <= 'f' ) cp |= (unsigned)( h - 'a' + 10 );
                        else if ( h >= 'A' && h <= 'F' ) cp |= (unsigned)( h - 'A' + 10 );
                        else return false;
                    }
                    if ( out ) AppendUtf8 ( *out, cp );   // サロゲート合成は title 用途では省略
                }
                continue;
            }
            if ( c < 0x20 ) return false;
            if ( out ) out->push_back ( (char) c );
            ++p;
        }
        return false;
    }
    bool num () {
        const char* s = p;
        if ( p < e && *p == '-' ) ++p;
        while ( p < e && *p >= '0' && *p <= '9' ) ++p;
        if ( p < e && *p == '.' ) { ++p; while ( p < e && *p >= '0' && *p <= '9' ) ++p; }
        if ( p < e && ( *p == 'e' || *p == 'E' ) ) {
            ++p;
            if ( p < e && ( *p == '+' || *p == '-' ) ) ++p;
            while ( p < e && *p >= '0' && *p <= '9' ) ++p;
        }
        return p > s && ( s[0] != '-' || p > s + 1 );
    }
    bool value () {
        ws ();
        if ( p >= e ) return false;
        switch ( *p ) {
            case '{': {
                ++p; ws ();
                if ( p < e && *p == '}' ) { ++p; return true; }
                for ( ;; ) {
                    ws ();
                    if ( !str ( nullptr ) ) return false;
                    ws ();
                    if ( p >= e || *p != ':' ) return false;
                    ++p;
                    if ( !value () ) return false;
                    ws ();
                    if ( p < e && *p == ',' ) { ++p; continue; }
                    if ( p < e && *p == '}' ) { ++p; return true; }
                    return false;
                }
            }
            case '[': {
                ++p; ws ();
                if ( p < e && *p == ']' ) { ++p; return true; }
                for ( ;; ) {
                    if ( !value () ) return false;
                    ws ();
                    if ( p < e && *p == ',' ) { ++p; continue; }
                    if ( p < e && *p == ']' ) { ++p; return true; }
                    return false;
                }
            }
            case '"': return str ( nullptr );
            case 't': return lit ( "true" );
            case 'f': return lit ( "false" );
            case 'n': return lit ( "null" );
            default:  return num ();
        }
    }
};

// JSON 全体が妥当か(前後の空白以外に余りが無いか)。
static bool Validate ( const std::string& j )
{
    P ps { j.c_str (), j.c_str () + j.size () };
    if ( !ps.value () ) return false;
    ps.ws ();
    return ps.p == ps.e;
}

// トップレベルオブジェクトの key の文字列値を取り出す(無ければ false)。
static bool TopString ( const std::string& j, const char* key, std::string& out )
{
    P ps { j.c_str (), j.c_str () + j.size () };
    ps.ws ();
    if ( ps.p >= ps.e || *ps.p != '{' ) return false;
    ++ps.p; ps.ws ();
    if ( ps.p < ps.e && *ps.p == '}' ) return false;
    for ( ;; ) {
        ps.ws ();
        std::string k;
        if ( !ps.str ( &k ) ) return false;
        ps.ws ();
        if ( ps.p >= ps.e || *ps.p != ':' ) return false;
        ++ps.p; ps.ws ();
        if ( k == key && ps.p < ps.e && *ps.p == '"' ) {
            out.clear ();
            return ps.str ( &out );
        }
        if ( !ps.value () ) return false;
        ps.ws ();
        if ( ps.p < ps.e && *ps.p == ',' ) { ++ps.p; continue; }
        return false;
    }
}

// トップレベルオブジェクトの key が true か。
static bool TopBoolTrue ( const std::string& j, const char* key )
{
    P ps { j.c_str (), j.c_str () + j.size () };
    ps.ws ();
    if ( ps.p >= ps.e || *ps.p != '{' ) return false;
    ++ps.p; ps.ws ();
    if ( ps.p < ps.e && *ps.p == '}' ) return false;
    for ( ;; ) {
        ps.ws ();
        std::string k;
        if ( !ps.str ( &k ) ) return false;
        ps.ws ();
        if ( ps.p >= ps.e || *ps.p != ':' ) return false;
        ++ps.p; ps.ws ();
        if ( k == key ) return ps.lit ( "true" );
        if ( !ps.value () ) return false;
        ps.ws ();
        if ( ps.p < ps.e && *ps.p == ',' ) { ++ps.p; continue; }
        return false;
    }
}

} // namespace minijson

// ============================================================================
//  コンテナ出力(PDF / PNG)
// ============================================================================

// PNG の IHDR からピクセル寸法を読む(失敗時 false = SIZE を付けない)。
static bool ParsePngSize ( const unsigned char* d, size_t n, int& w, int& h )
{
    if ( n < 24 || !( d[0] == 0x89 && d[1] == 0x50 && d[2] == 0x4E && d[3] == 0x47 ) )
        return false;
    w = ( d[16] << 24 ) | ( d[17] << 16 ) | ( d[18] << 8 ) | d[19];
    h = ( d[20] << 24 ) | ( d[21] << 16 ) | ( d[22] << 8 ) | d[23];
    return w > 0 && h > 0;
}

// PDF/PNG のバイト列を、FileMaker コンテナ(BinaryData)としてセットする。
//   PNG → 'PNGf' ストリーム + FNAM(gantt.png) + SIZE(IHDR 由来)
//   PDF → 'PDF ' ストリーム + FNAM(gantt.pdf)
static void SetContainerResult ( const std::vector<unsigned char>& bytes, bool isPng, fmx::Data& result )
{
    fmx::BinaryDataUniquePtr bd;

    if ( isPng ) {
        const fmx::QuadCharUniquePtr type ( 'P', 'N', 'G', 'f' );
        bd->Add ( *type, (fmx::uint32) bytes.size (), (void*) bytes.data () );

        fmx::TextUniquePtr fn;
        fn->Assign ( "gantt.png", fmx::Text::kEncoding_UTF8 );
        bd->AddFNAMData ( *fn );

        int w = 0, h = 0;
        if ( ParsePngSize ( bytes.data (), bytes.size (), w, h )
             && w <= 32767 && h <= 32767 ) {
            bd->AddSIZEData ( (short) w, (short) h );
        }
    } else {
        const fmx::QuadCharUniquePtr type ( 'P', 'D', 'F', ' ' );   // FileMaker の PDF ストリーム型
        bd->Add ( *type, (fmx::uint32) bytes.size (), (void*) bytes.data () );

        fmx::TextUniquePtr fn;
        fn->Assign ( "gantt.pdf", fmx::Text::kEncoding_UTF8 );
        bd->AddFNAMData ( *fn );
    }
    result.SetBinaryData ( *bd, true );
}

// ============================================================================
//  ロケール(ウインドウタイトル既定値と UI 言語切替に使う)
// ============================================================================

static std::string GetUILocale ()
{
#if defined(__APPLE__)
    std::string loc = "en";
    CFArrayRef langs = CFLocaleCopyPreferredLanguages ();
    if ( langs && CFArrayGetCount ( langs ) > 0 ) {
        char buf[32] = { 0 };
        CFStringRef s = (CFStringRef) CFArrayGetValueAtIndex ( langs, 0 );
        if ( s && CFStringGetCString ( s, buf, sizeof buf, kCFStringEncodingUTF8 ) ) {
            if ( strncmp ( buf, "ja", 2 ) == 0 ) loc = "ja";
        }
    }
    if ( langs ) CFRelease ( langs );
    return loc;
#elif defined(_WIN32)
    return ( PRIMARYLANGID ( GetUserDefaultUILanguage () ) == LANG_JAPANESE ) ? "ja" : "en";
#else
    return "en";
#endif
}

// options の locale キー("auto"/"ja"/"en")で OS ロケールを上書きする。
static std::string ResolveLocale ( const std::string& optionsJson )
{
    std::string loc;
    if ( !optionsJson.empty () && minijson::TopString ( optionsJson, "locale", loc ) ) {
        std::string l;
        for ( char c : loc ) l.push_back ( (char) tolower ( (unsigned char) c ) );
        if ( l == "ja" || l == "jp" ) return "ja";
        if ( l == "en" ) return "en";
    }
    return GetUILocale ();   // "auto" または未指定
}

// tasks/options を検証し、正規化した UTF-8 文字列を取り出す共通前処理。
//   戻り値: 0=OK / 1=tasks 不正 / 2=options 不正
static int PrepareInputs ( const fmx::DataVect& parms,
                           std::string& tasksJson, std::string& optionsJson )
{
    // tasks(第1引数・必須)
    if ( parms.Size () < 1 || parms.At ( 0 ).IsEmpty () ) return 1;
    tasksJson = TextToUtf8 ( parms.At ( 0 ).GetAsText () );
    {
        size_t a = tasksJson.find_first_not_of ( " \t\r\n" );
        if ( a == std::string::npos ) return 1;   // 空白のみ = 不正
    }
    if ( !minijson::Validate ( tasksJson ) ) return 1;

    // options(第2引数・任意)
    optionsJson.clear ();
    if ( parms.Size () > 1 && !parms.At ( 1 ).IsEmpty () ) {
        optionsJson = TextToUtf8 ( parms.At ( 1 ).GetAsText () );
        if ( optionsJson.find_first_not_of ( " \t\r\n" ) == std::string::npos )
            optionsJson.clear ();   // 空白のみ = 省略扱い
    }
    if ( !optionsJson.empty () && !minijson::Validate ( optionsJson ) ) return 2;

    return 0;
}

// ============================================================================
//  zgt_Version
// ============================================================================

static FMX_PROC(fmx::errcode) Do_Version ( short, const fmx::ExprEnv&,
                                           const fmx::DataVect& parms, fmx::Data& result )
{
    try {
        SetTextResult ( kPluginVersion, parms, result );
        return kErrNone;
    } catch ( ... ) {
        return kErrParam;
    }
}

// ============================================================================
//  zgt_Edit ( tasks ; options )
// ============================================================================

static FMX_PROC(fmx::errcode) Do_Edit ( short, const fmx::ExprEnv&,
                                        const fmx::DataVect& parms, fmx::Data& result )
{
    try {
        std::string tasksJson, optionsJson;
        int pe = PrepareInputs ( parms, tasksJson, optionsJson );
        if ( pe != 0 ) { SetTextResult ( "#BADJSON", parms, result ); return kErrNone; }

        // --- パススルー(診断用・非公開): モーダルを出さず tasks をそのまま返す ---------
        // モーダル無しでの JSON 往復(注入・返却経路)の切り分けに使う(実装計画フェーズ 2)。
        if ( !optionsJson.empty () && minijson::TopBoolTrue ( optionsJson, "_passthrough" ) ) {
            SetTextResult ( tasksJson, parms, result );
            return kErrNone;
        }

        // --- GUI の無いホスト -----------------------------------------------
        if ( !IsGuiHost () ) {
            SetTextResult ( "#NOGUI", parms, result );
            return kErrNone;
        }

        // --- タイトル・ロケール ----------------------------------------------
        const std::string locale = ResolveLocale ( optionsJson );
        std::string title;
        if ( optionsJson.empty () || !minijson::TopString ( optionsJson, "title", title )
             || title.empty () ) {
            title = ( locale == "ja" ) ? "\xe5\xb7\xa5\xe7\xa8\x8b\xe8\xa1\xa8" : "Gantt";   // "工程表"
        }

        // --- モーダル起動 ----------------------------------------------------
        ZgtEditOutcome oc;
#if defined(__APPLE__) && defined(ZGT_HAVE_MAC_MODAL)
        oc = ZGT_RunEditorMac ( tasksJson, optionsJson, locale, title );
#elif defined(_WIN32) && defined(_WIN64)
        oc = ZGT_RunEditorWin ( tasksJson, optionsJson, locale, title );
#else
        oc.status = 0;   // モーダル未リンク(フェーズ 0/2 ビルド)はキャンセル扱い
#endif

        if ( oc.status == 2 ) {
            SetTextResult ( "#NORUNTIME", parms, result );
            return kErrNone;
        }
        if ( oc.status != 1 ) {
            result.Clear ();       // キャンセル = 空
            return kErrNone;
        }
        SetTextResult ( oc.tasksJson, parms, result );
        return kErrNone;
    } catch ( ... ) {
        return kErrParam;
    }
}

// ============================================================================
//  zgt_Export ( tasks ; options )
// ============================================================================

static FMX_PROC(fmx::errcode) Do_Export ( short, const fmx::ExprEnv&,
                                          const fmx::DataVect& parms, fmx::Data& result )
{
    try {
        std::string tasksJson, optionsJson;
        int pe = PrepareInputs ( parms, tasksJson, optionsJson );
        if ( pe != 0 ) { SetTextResult ( "#BADJSON", parms, result ); return kErrNone; }

        // --- GUI(オフスクリーンでも WebView エンジンが要るため GUI ホストのみ)-------
        if ( !IsGuiHost () ) {
            SetTextResult ( "#NOGUI", parms, result );
            return kErrNone;
        }

        const std::string locale = ResolveLocale ( optionsJson );

        // --- オフスクリーン描画 → PDF/PNG バイト列 ---------------------------
        ZgtExportOutcome oc;
#if defined(__APPLE__) && defined(ZGT_HAVE_MAC_MODAL)
        oc = ZGT_RunExportMac ( tasksJson, optionsJson, locale );
#elif defined(_WIN32) && defined(_WIN64)
        oc = ZGT_RunExportWin ( tasksJson, optionsJson, locale );
#else
        oc.status = 0;
#endif

        if ( oc.status == 2 ) {
            SetTextResult ( "#NORUNTIME", parms, result );
            return kErrNone;
        }
        if ( oc.status != 1 || oc.bytes.empty () ) {
            SetTextResult ( "#NORUNTIME", parms, result );   // 生成失敗(環境要因)
            return kErrNone;
        }
        SetContainerResult ( oc.bytes, oc.isPng, result );
        return kErrNone;
    } catch ( ... ) {
        return kErrParam;
    }
}

// ============================================================================
//  登録 / 解除
// ============================================================================

static const fmx::uint32 kFlags =
    fmx::ExprEnv::kDisplayInAllDialogs | fmx::ExprEnv::kFutureCompatible;

static fmx::errcode RegisterOne ( fmx::int16 version, const fmx::QuadChar& id,
                                  short funcId, const char* name, const char* proto,
                                  const char* desc, int minA, int maxA, fmx::ExtPluginType fn )
{
    fmx::TextUniquePtr tName;  tName->Assign ( name,  fmx::Text::kEncoding_UTF8 );
    fmx::TextUniquePtr tProto; tProto->Assign ( proto, fmx::Text::kEncoding_UTF8 );

    if ( version >= k150ExtnVersion ) {
        fmx::TextUniquePtr tDesc; tDesc->Assign ( desc, fmx::Text::kEncoding_UTF8 );
        return fmx::ExprEnv::RegisterExternalFunctionEx (
            id, funcId, *tName, *tProto, *tDesc, minA, maxA, kFlags, fn );
    }
    return fmx::ExprEnv::RegisterExternalFunction (
        id, funcId, *tName, *tProto, minA, maxA, kFlags, fn );
}

static fmx::ptrtype Do_PluginInit ( fmx::int16 version )
{
    if ( version < k140ExtnVersion ) return kDoNotEnable;

    const fmx::QuadCharUniquePtr id ( kPluginID[0], kPluginID[1], kPluginID[2], kPluginID[3] );

    fmx::errcode err = kErrNone;

    err |= RegisterOne ( version, *id, kFnVersion, "zgt_Version",
        "zgt_Version",
        "\xe3\x83\x97\xe3\x83\xa9\xe3\x82\xb0\xe3\x82\xa4\xe3\x83\xb3\xe3\x81\xae"
        "\xe3\x83\x90\xe3\x83\xbc\xe3\x82\xb8\xe3\x83\xa7\xe3\x83\xb3\xe3\x82\x92"
        "\xe8\xbf\x94\xe3\x81\x99\xe3\x80\x82 / Return the plug-in version.",
        0, 0, Do_Version );

    err |= RegisterOne ( version, *id, kFnEdit, "zgt_Edit",
        "zgt_Edit ( tasks ; options )",
        // 「ガントチャートをモーダル表示し、編集後のタスク JSON を返す(キャンセルは空)。」
        "\xe3\x82\xac\xe3\x83\xb3\xe3\x83\x88\xe3\x83\x81\xe3\x83\xa3\xe3\x83\xbc\xe3\x83\x88"
        "\xe3\x82\x92\xe3\x83\xa2\xe3\x83\xbc\xe3\x83\x80\xe3\x83\xab\xe8\xa1\xa8\xe7\xa4\xba"
        "\xe3\x81\x97\xe3\x80\x81\xe7\xb7\xa8\xe9\x9b\x86\xe5\xbe\x8c\xe3\x81\xae\xe3\x82\xbf"
        "\xe3\x82\xb9\xe3\x82\xaf JSON \xe3\x82\x92\xe8\xbf\x94\xe3\x81\x99"
        "\xef\xbc\x88\xe3\x82\xad\xe3\x83\xa3\xe3\x83\xb3\xe3\x82\xbb\xe3\x83\xab\xe3\x81\xaf"
        "\xe7\xa9\xba\xef\xbc\x89\xe3\x80\x82"
        " / Open the modal Gantt editor; returns the edited task JSON (empty on cancel).",
        1, 2, Do_Edit );

    err |= RegisterOne ( version, *id, kFnExport, "zgt_Export",
        "zgt_Export ( tasks ; options )",
        // 「ダイアログを出さずにガントを PDF/PNG のコンテナで返す(完全ローカル)。」
        "\xe3\x83\x80\xe3\x82\xa4\xe3\x82\xa2\xe3\x83\xad\xe3\x82\xb0\xe3\x82\x92\xe5\x87\xba"
        "\xe3\x81\x95\xe3\x81\x9a\xe3\x81\xab\xe3\x82\xac\xe3\x83\xb3\xe3\x83\x88\xe3\x82\x92 "
        "PDF/PNG \xe3\x81\xae\xe3\x82\xb3\xe3\x83\xb3\xe3\x83\x86\xe3\x83\x8a\xe3\x81\xa7"
        "\xe8\xbf\x94\xe3\x81\x99\xef\xbc\x88\xe5\xae\x8c\xe5\x85\xa8\xe3\x83\xad\xe3\x83\xbc"
        "\xe3\x82\xab\xe3\x83\xab\xef\xbc\x89\xe3\x80\x82"
        " / Render the Gantt off-screen and return it as a PDF/PNG container (fully local).",
        1, 2, Do_Export );

    return ( err == kErrNone ) ? kCurrentExtnVersion : kDoNotEnable;
}

static void Do_PluginShutdown ( void )
{
    const fmx::QuadCharUniquePtr id ( kPluginID[0], kPluginID[1], kPluginID[2], kPluginID[3] );
    static_cast<void> ( fmx::ExprEnv::UnRegisterExternalFunction ( *id, kFnVersion ) );
    static_cast<void> ( fmx::ExprEnv::UnRegisterExternalFunction ( *id, kFnEdit ) );
    static_cast<void> ( fmx::ExprEnv::UnRegisterExternalFunction ( *id, kFnExport ) );
}

// ============================================================================
//  GetString
// ============================================================================

static void WriteString ( const char* src, fmx::uint16* buf )
{
    fmx::TextUniquePtr t;
    t->Assign ( src, fmx::Text::kEncoding_UTF8 );
    const fmx::uint32 n ( t->GetSize () );
    t->GetUnicode ( buf, 0, n );
    buf[n] = 0;
}

static void Do_GetString ( fmx::uint32 which, fmx::uint16* buf )
{
    switch ( which ) {
        case kFMXT_NameStr:
        case kFMXT_AppConfigStr:
            WriteString ( kPluginName, buf );
            break;
        case kFMXT_OptionsStr: {
            std::string opts ( kPluginID );
            opts += kOptionsTail;
            WriteString ( opts.c_str (), buf );
            break;
        }
        default:
            buf[0] = 0;
            break;
    }
}

// ============================================================================
//  エントリポイント
// ============================================================================

FMX_ExternCallPtr gFMX_ExternCallPtr ( nullptr );

void FMX_ENTRYPT FMExternCallProc ( FMX_ExternCallPtr pb )
{
    gFMX_ExternCallPtr = pb;

    switch ( pb->whichCall ) {
        case kFMXT_Init:
            gHostApp = static_cast<int> ( pb->parm1 );   // FMX_Application(Pro/Server 判定用)
            pb->result = Do_PluginInit ( pb->extnVersion );
            break;
        case kFMXT_Shutdown:
            Do_PluginShutdown ();
            break;
        case kFMXT_GetString:
            Do_GetString ( static_cast<fmx::uint32> ( pb->parm1 ),
                           reinterpret_cast<fmx::uint16*> ( pb->result ) );
            break;
        default:
            break;
    }
}

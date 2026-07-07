//
//  gantt_mac.mm — macOS ネイティブ層(WKWebView に gantt.html をホスト)。
//
//  ZooGantt.cpp から呼ばれる 2 経路:
//   1. ZGT_RunEditorMac — 計算エンジン(メインスレッド)から同期モーダルを回し、OK で編集後の
//      タスク JSON を返す(キャンセル/×閉じは status=0)。ウインドウは画面の 90%・リサイズ可。
//   2. ZGT_RunExportMac — ダイアログを出さず、画面外の非表示ウインドウで gantt.html(export モード)を
//      レンダリングし、描画完了(rendered)を受けて createPDF / takeSnapshot でローカルに PDF/PNG 化し、
//      バイト列を返して破棄する(モーダルループを回さない新パターン)。
//
//  gantt.html は dhtmlxgantt.js/css inline 済みの自己完結 HTML(gantt_bundle.h)を loadHTMLString で
//  読むので、外部ファイル配置に依存しない。
//
// #define ZGT_EXPORT_DEBUG 1   // Export 段階トレース(/tmp/zgt-export.log)。調査時のみ有効化
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include "gantt_bundle.h"     // kZgtEditorHTML
#include "gantt_modal.h"
#include <string>
#include <vector>

// JS 単一引用符リテラルへ安全に埋め込むエスケープ(JSON / locale 共通)。
static NSString* JsEscape ( const std::string& s )
{
    NSMutableString* out = [NSMutableString stringWithCapacity:s.size ()];
    NSString* src = [NSString stringWithUTF8String:s.c_str ()];
    if ( !src ) return @"";
    NSUInteger n = src.length;
    for ( NSUInteger i = 0; i < n; ++i ) {
        unichar c = [src characterAtIndex:i];
        switch ( c ) {
            case '\\': [out appendString:@"\\\\"]; break;
            case '\'': [out appendString:@"\\'"];  break;
            case '\n': [out appendString:@"\\n"];  break;
            case '\r': [out appendString:@"\\r"];  break;
            case 0x2028: [out appendString:@"\\u2028"]; break;
            case 0x2029: [out appendString:@"\\u2029"]; break;
            default: [out appendFormat:@"%C", c];  break;
        }
    }
    return out;
}

static std::vector<unsigned char> ToVec ( NSData* d )
{
    std::vector<unsigned char> v;
    if ( d.length ) {
        const unsigned char* p = (const unsigned char*) d.bytes;
        v.assign ( p, p + d.length );
    }
    return v;
}

// 一時デバッグ: Export の段階トレースを /tmp/zgt-export.log に追記(フェーズ3 実測用・後で除去)。
#ifdef ZGT_EXPORT_DEBUG
static void DbgLog ( NSString* s )
{
    FILE* f = fopen ( "/tmp/zgt-export.log", "a" );
    if ( f ) { fprintf ( f, "%s\n", s.UTF8String ); fclose ( f ); }
}
#else
static inline void DbgLog ( NSString* ) {}
#endif

// ============================================================================
//  Edit — 同期モーダル
// ============================================================================

@interface ZgtEditorDelegate : NSObject <WKScriptMessageHandler, WKNavigationDelegate, NSWindowDelegate>
@property (nonatomic) int done;                 // 0=実行中 1=OK 2=キャンセル
@property (nonatomic, copy) NSString* tasks;
@property (nonatomic, copy) NSString* jsSetup;
@property (nonatomic, copy) NSString* jsTasks;
@property (nonatomic, assign) WKWebView* webView;
@end

@implementation ZgtEditorDelegate
- (void)userContentController:(WKUserContentController*)ucc
      didReceiveScriptMessage:(WKScriptMessage*)msg
{
    if ( ![msg.body isKindOfClass:[NSDictionary class]] ) return;
    NSDictionary* d = (NSDictionary*)msg.body;
    NSString* action = d[@"action"];

    if ( [action isEqualToString:@"ready"] ) {
        if ( self.jsSetup.length ) [self.webView evaluateJavaScript:self.jsSetup completionHandler:nil];
        if ( self.jsTasks.length ) [self.webView evaluateJavaScript:self.jsTasks completionHandler:nil];
        return;
    }
    if ( [action isEqualToString:@"ok"] ) {
        self.tasks = d[@"tasks"];
        self.done = 1;
    } else {   // cancel / error
        self.done = 2;
    }
    [NSApp stopModal];
}

- (void)windowWillClose:(NSNotification*)note
{
    if ( self.done == 0 ) { self.done = 2; [NSApp stopModal]; }   // × 閉じ = キャンセル
}
@end

static ZgtEditOutcome RunEditor ( const std::string& tasksJson,
                                  const std::string& optionsJson,
                                  const std::string& locale,
                                  const std::string& title )
{
    ZgtEditOutcome oc;
    @autoreleasepool {
        WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
        ZgtEditorDelegate* del = [[ZgtEditorDelegate alloc] init];
        del.done = 0;
        del.jsSetup = [NSString stringWithFormat:@"window.zgtSetup('%@','%@','edit')",
                       JsEscape ( optionsJson ), JsEscape ( locale )];
        del.jsTasks = [NSString stringWithFormat:@"window.zgtSetTasks('%@')",
                       JsEscape ( tasksJson )];
        [cfg.userContentController addScriptMessageHandler:del name:@"zoogantt"];

        // 画面の 90% を初期サイズに(SPEC §5: 大きめ・リサイズ可)。
        NSScreen* scr = [NSScreen mainScreen];
        NSRect vis = scr ? scr.visibleFrame : NSMakeRect ( 0, 0, 1280, 800 );
        CGFloat cw = vis.size.width * 0.9;
        CGFloat chh = vis.size.height * 0.9;
        NSRect frame = NSMakeRect ( 0, 0, cw, chh );

        WKWebView* wv = [[WKWebView alloc] initWithFrame:frame configuration:cfg];
        wv.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        wv.navigationDelegate = del;
        del.webView = wv;

        NSString* html = [NSString stringWithUTF8String:kZgtEditorHTML];
        [wv loadHTMLString:html baseURL:nil];

        NSPanel* panel = [[NSPanel alloc]
            initWithContentRect:frame
                      styleMask:( NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                  | NSWindowStyleMaskResizable )
                        backing:NSBackingStoreBuffered
                          defer:NO];
        panel.title = [NSString stringWithUTF8String:title.c_str ()] ?: @"Gantt";
        panel.minSize = NSMakeSize ( 720, 480 );
        panel.delegate = del;
        [panel.contentView addSubview:wv];
        [panel center];
        [panel makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];

        [NSApp runModalForWindow:panel];   // stopModal まで同期ブロック

        [panel orderOut:nil];
        del.webView = nil;
        [cfg.userContentController removeScriptMessageHandlerForName:@"zoogantt"];

        if ( del.done == 1 && del.tasks.length ) {
            oc.status = 1;
            oc.tasksJson = std::string ( [del.tasks UTF8String] );
        } else {
            oc.status = 0;   // キャンセル
        }
    }
    return oc;
}

ZgtEditOutcome ZGT_RunEditorMac ( const std::string& tasksJson,
                                  const std::string& optionsJson,
                                  const std::string& locale,
                                  const std::string& title )
{
    __block ZgtEditOutcome out;
    if ( [NSThread isMainThread] ) {
        out = RunEditor ( tasksJson, optionsJson, locale, title );
    } else {
        dispatch_sync ( dispatch_get_main_queue (), ^{
            out = RunEditor ( tasksJson, optionsJson, locale, title );
        } );
    }
    return out;
}

// ============================================================================
//  Export — 非表示レンダリング → PDF/PNG(モーダルループを回さない)
// ============================================================================

// コンテンツ実寸 PDF を、用紙(A3/A4・横向き)1 ページに aspect-fit で縮小配置する。
static NSData* ScalePdfToPaper ( NSData* srcData, NSString* paper )
{
    CGDataProviderRef prov = CGDataProviderCreateWithCFData ( (CFDataRef) srcData );
    if ( !prov ) return srcData;
    CGPDFDocumentRef doc = CGPDFDocumentCreateWithProvider ( prov );
    CGDataProviderRelease ( prov );
    if ( !doc || CGPDFDocumentGetNumberOfPages ( doc ) == 0 ) {
        if ( doc ) CGPDFDocumentRelease ( doc );
        return srcData;
    }
    CGPDFPageRef page = CGPDFDocumentGetPage ( doc, 1 );
    CGRect box = CGPDFPageGetBoxRect ( page, kCGPDFMediaBox );

    CGFloat pw, ph;   // 横向き(pt): A4=842x595, A3=1191x842
    if ( [paper isEqualToString:@"A3"] ) { pw = 1190.55; ph = 841.89; }
    else                                 { pw = 841.89;  ph = 595.28; }

    NSMutableData* out = [NSMutableData data];
    CGDataConsumerRef cons = CGDataConsumerCreateWithCFData ( (CFMutableDataRef) out );
    CGRect media = CGRectMake ( 0, 0, pw, ph );
    CGContextRef ctx = CGPDFContextCreate ( cons, &media, NULL );
    CGDataConsumerRelease ( cons );
    if ( !ctx ) { CGPDFDocumentRelease ( doc ); return srcData; }

    CGContextBeginPage ( ctx, &media );
    // 白背景(PDF ビューアの透過対策)
    CGContextSetRGBFillColor ( ctx, 1, 1, 1, 1 );
    CGContextFillRect ( ctx, media );

    const CGFloat margin = 22;
    CGFloat availW = pw - margin * 2, availH = ph - margin * 2;
    CGFloat scale = MIN ( availW / box.size.width, availH / box.size.height );
    if ( scale > 1 ) scale = 1;   // 小さい表は拡大しない
    CGFloat tx = ( pw - box.size.width * scale ) / 2;
    CGFloat ty = ( ph - box.size.height * scale ) / 2;
    CGContextTranslateCTM ( ctx, tx, ty );
    CGContextScaleCTM ( ctx, scale, scale );
    CGContextTranslateCTM ( ctx, -box.origin.x, -box.origin.y );
    CGContextDrawPDFPage ( ctx, page );
    CGContextEndPage ( ctx );
    CGPDFContextClose ( ctx );
    CGContextRelease ( ctx );
    CGPDFDocumentRelease ( doc );
    return out.length ? out : srcData;
}

static NSData* PngFromImage ( NSImage* image )
{
    if ( !image ) return nil;
    CGImageRef cg = [image CGImageForProposedRect:NULL context:nil hints:nil];
    if ( !cg ) return nil;
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithCGImage:cg];
    return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

@interface ZgtExportDelegate : NSObject <WKScriptMessageHandler, WKNavigationDelegate>
@property (nonatomic) BOOL finished;
@property (nonatomic) int status;            // 0=失敗 1=OK
@property (nonatomic) BOOL isPng;
@property (nonatomic, copy) NSString* paper;
@property (nonatomic) CGFloat cw;
@property (nonatomic) CGFloat ch;
@property (nonatomic, strong) NSData* outData;
@property (nonatomic, copy) NSString* jsSetup;
@property (nonatomic, copy) NSString* jsTasks;
@property (nonatomic, assign) WKWebView* webView;
@property (nonatomic, assign) NSWindow* window;
@end

@implementation ZgtExportDelegate
- (void)webView:(WKWebView*)wv didFinishNavigation:(WKNavigation*)nav
{
    DbgLog ( @"[export] didFinishNavigation" );
}
- (void)webView:(WKWebView*)wv didFailNavigation:(WKNavigation*)nav withError:(NSError*)e
{
    DbgLog ( [NSString stringWithFormat:@"[export] didFailNavigation err=%@", e] );
}
- (void)userContentController:(WKUserContentController*)ucc
      didReceiveScriptMessage:(WKScriptMessage*)msg
{
    if ( ![msg.body isKindOfClass:[NSDictionary class]] ) return;
    NSDictionary* d = (NSDictionary*)msg.body;
    NSString* action = d[@"action"];
    DbgLog ( [NSString stringWithFormat:@"[export] msg action=%@", action] );

    if ( [action isEqualToString:@"ready"] ) {
        DbgLog ( @"[export] ready -> inject setup+tasks" );
        if ( self.jsSetup.length ) [self.webView evaluateJavaScript:self.jsSetup
            completionHandler:^(id r, NSError* e){ if(e) DbgLog([NSString stringWithFormat:@"[export] setup err=%@", e]); }];
        if ( self.jsTasks.length ) [self.webView evaluateJavaScript:self.jsTasks
            completionHandler:^(id r, NSError* e){ if(e) DbgLog([NSString stringWithFormat:@"[export] tasks err=%@", e]); }];
        return;
    }
    if ( [action isEqualToString:@"rendered"] ) {
        self.isPng = [d[@"format"] isEqualToString:@"png"];
        self.paper = [d[@"paper"] isKindOfClass:[NSString class]] ? d[@"paper"] : @"A4";
        self.cw = MAX ( 100.0, [d[@"w"] doubleValue] );
        self.ch = MAX ( 100.0, [d[@"h"] doubleValue] );

        // コンテンツ実寸へリサイズ → レイアウト確定を待ってキャプチャ。
        DbgLog ( [NSString stringWithFormat:@"[export] rendered w=%.0f h=%.0f png=%d paper=%@",
                  self.cw, self.ch, self.isPng, self.paper] );
        [self.window setContentSize:NSMakeSize ( self.cw, self.ch )];
        self.webView.frame = NSMakeRect ( 0, 0, self.cw, self.ch );
        __weak ZgtExportDelegate* wself = self;
        dispatch_after ( dispatch_time ( DISPATCH_TIME_NOW, (int64_t)( 0.25 * NSEC_PER_SEC ) ),
                         dispatch_get_main_queue (), ^{ [wself capture]; } );
        return;
    }
    if ( [action isEqualToString:@"error"] ) {
        self.status = 0;
        self.finished = YES;
    }
}

- (void)capture
{
    CGRect rect = NSMakeRect ( 0, 0, self.cw, self.ch );
    DbgLog ( [NSString stringWithFormat:@"[export] capture begin png=%d rect=%.0fx%.0f", self.isPng, self.cw, self.ch] );
    __weak ZgtExportDelegate* wself = self;
    if ( self.isPng ) {
        WKSnapshotConfiguration* cfg = [[WKSnapshotConfiguration alloc] init];
        cfg.rect = rect;
        if ( @available(macOS 10.15, *) ) cfg.afterScreenUpdates = YES;
        [self.webView takeSnapshotWithConfiguration:cfg completionHandler:^(NSImage* image, NSError* err){
            ZgtExportDelegate* s = wself; if ( !s ) return;
            DbgLog ( [NSString stringWithFormat:@"[export] takeSnapshot done img=%d err=%@",
                      image != nil, err ? err.localizedDescription : @"nil"] );
            NSData* png = ( image && !err ) ? PngFromImage ( image ) : nil;
            if ( png.length ) { s.outData = png; s.status = 1; }
            s.finished = YES;
        }];
    } else {
        WKPDFConfiguration* cfg = [[WKPDFConfiguration alloc] init];
        cfg.rect = rect;
        [self.webView createPDFWithConfiguration:cfg completionHandler:^(NSData* pdf, NSError* err){
            ZgtExportDelegate* s = wself; if ( !s ) return;
            DbgLog ( [NSString stringWithFormat:@"[export] createPDF done pdf.len=%lu err=%@",
                      (unsigned long)pdf.length, err ? err.localizedDescription : @"nil"] );
            NSData* fit = ( pdf && !err ) ? ScalePdfToPaper ( pdf, s.paper ) : nil;
            if ( fit.length ) { s.outData = fit; s.status = 1; }
            s.finished = YES;
        }];
    }
}
@end

static ZgtExportOutcome RunExport ( const std::string& tasksJson,
                                    const std::string& optionsJson,
                                    const std::string& locale )
{
    ZgtExportOutcome oc;
    @autoreleasepool {
        WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
        ZgtExportDelegate* del = [[ZgtExportDelegate alloc] init];
        del.jsSetup = [NSString stringWithFormat:@"window.zgtSetup('%@','%@','export')",
                       JsEscape ( optionsJson ), JsEscape ( locale )];
        del.jsTasks = [NSString stringWithFormat:@"window.zgtSetTasks('%@')",
                       JsEscape ( tasksJson )];
        [cfg.userContentController addScriptMessageHandler:del name:@"zoogantt"];

        // 初期サイズは仮(rendered で実寸へ)。画面外の非表示ウインドウに載せてレンダリングさせる。
        NSRect frame = NSMakeRect ( 0, 0, 1400, 1000 );
        WKWebView* wv = [[WKWebView alloc] initWithFrame:frame configuration:cfg];
        wv.navigationDelegate = del;
        del.webView = wv;

        NSWindow* win = [[NSWindow alloc]
            initWithContentRect:frame
                      styleMask:NSWindowStyleMaskBorderless
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.releasedWhenClosed = NO;
        [win setFrameOrigin:NSMakePoint ( -32000, -32000 )];   // 画面外(不可視)
        [win.contentView addSubview:wv];
        del.window = win;
        [win orderBack:nil];   // ウインドウ階層に載せる(WebView のレンダリングに必要)

        NSString* html = [NSString stringWithUTF8String:kZgtEditorHTML];
        [wv loadHTMLString:html baseURL:nil];

        // rendered → capture → finished を最大 25 秒待つ(同期)。
        DbgLog ( @"[export] RunExport loop begin (loadHTMLString issued)" );
        NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:25.0];
        while ( !del.finished && [deadline timeIntervalSinceNow] > 0 ) {
            [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode
                                     beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.03]];
        }
        DbgLog ( [NSString stringWithFormat:@"[export] loop end finished=%d status=%d outLen=%lu",
                  del.finished, del.status, (unsigned long)del.outData.length] );

        [win orderOut:nil];
        [wv removeFromSuperview];
        del.webView = nil;
        del.window = nil;
        [cfg.userContentController removeScriptMessageHandlerForName:@"zoogantt"];

        oc.status = del.status;
        oc.isPng = del.isPng;
        if ( del.status == 1 ) oc.bytes = ToVec ( del.outData );
    }
    return oc;
}

ZgtExportOutcome ZGT_RunExportMac ( const std::string& tasksJson,
                                    const std::string& optionsJson,
                                    const std::string& locale )
{
    __block ZgtExportOutcome out;
    if ( [NSThread isMainThread] ) {
        out = RunExport ( tasksJson, optionsJson, locale );
    } else {
        dispatch_sync ( dispatch_get_main_queue (), ^{
            out = RunExport ( tasksJson, optionsJson, locale );
        } );
    }
    return out;
}

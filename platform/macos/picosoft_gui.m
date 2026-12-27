/* PicoSoft host surface for macOS: Core Text for text, Cocoa windows for --gui. */
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#include <pthread.h>
#include "../picosoft_platform.h"

/* ---- text ---- */
typedef struct FontSlot { PsFont key; CTFontRef font; int ascent, height; } FontSlot;
static FontSlot g_fonts[32];
static int g_fontn;
static pthread_mutex_t g_fm = PTHREAD_MUTEX_INITIALIZER;

static bool font_same(const PsFont *a, const PsFont *b) {
    return a->height == b->height && a->weight == b->weight && a->italic == b->italic && a->fixed == b->fixed && !strcasecmp(a->face, b->face);
}

static CTFontRef font_make(const PsFont *f, CGFloat size) {
    CTFontRef base = NULL;
    bool mono = f->fixed || !strcasecmp(f->face, "Consolas") || !strncasecmp(f->face, "Courier", 7) || !strncasecmp(f->face, "Lucida Console", 14) || !strncasecmp(f->face, "Cascadia", 8);
    if (mono) base = CTFontCreateWithName(CFSTR("Menlo"), size, NULL);
    else if (f->face[0] && strncasecmp(f->face, "Segoe", 5) && strncasecmp(f->face, "MS ", 3) && strcasecmp(f->face, "Tahoma")) {
        CFStringRef n = CFStringCreateWithCString(NULL, f->face, kCFStringEncodingUTF8);
        if (n) { base = CTFontCreateWithName(n, size, NULL); CFRelease(n); }
    }
    if (!base) base = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, size, NULL);
    CTFontSymbolicTraits t = (f->weight >= 600 ? kCTFontTraitBold : 0) | (f->italic ? kCTFontTraitItalic : 0);
    if (t) {
        CTFontRef styled = CTFontCreateCopyWithSymbolicTraits(base, size, NULL, t, t);
        if (styled) { CFRelease(base); base = styled; }
    }
    return base;
}

/* A negative height is the letter size, a positive one the line height. The caller holds g_fm. */
static const FontSlot *font_get(const PsFont *f) {
    for (int i = 0; i < g_fontn; i++) if (font_same(&g_fonts[i].key, f)) return &g_fonts[i];
    if (g_fontn == 32) { for (int i = 0; i < 32; i++) CFRelease(g_fonts[i].font); g_fontn = 0; }
    int h = f->height ? f->height : 16;
    if (h > 2000) h = 2000;
    if (h < -2000) h = -2000;
    CGFloat size = h < 0 ? -h : h;
    CTFontRef font = font_make(f, size);
    if (h > 0) {
        CGFloat line = CTFontGetAscent(font) + CTFontGetDescent(font);
        if (line > 0) { CFRelease(font); font = font_make(f, size * size / line); }
    }
    FontSlot *s = &g_fonts[g_fontn++];
    s->key = *f;
    s->font = font;
    s->ascent = (int)ceil(CTFontGetAscent(font));
    s->height = s->ascent + (int)ceil(CTFontGetDescent(font));
    return s;
}

static CTLineRef line_make(const FontSlot *f, const u16 *s, int n, bool underline) {
    CFStringRef str = CFStringCreateWithCharacters(NULL, s, n);
    if (!str) return NULL;
    int ul = underline ? kCTUnderlineStyleSingle : kCTUnderlineStyleNone;
    CFNumberRef u = CFNumberCreate(NULL, kCFNumberIntType, &ul);
    const void *k[] = {kCTFontAttributeName, kCTForegroundColorFromContextAttributeName, kCTUnderlineStyleAttributeName};
    const void *v[] = {f->font, kCFBooleanTrue, u};
    CFDictionaryRef d = CFDictionaryCreate(NULL, k, v, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef a = CFAttributedStringCreate(NULL, str, d);
    CTLineRef l = CTLineCreateWithAttributedString(a);
    CFRelease(a); CFRelease(d); CFRelease(u); CFRelease(str);
    return l;
}

void ps_text_size(const PsFont *f, const u16 *s, int n, int *w, int *h, int *ascent) {
    pthread_mutex_lock(&g_fm);
    const FontSlot *k = font_get(f);
    int wide = 0;
    if (n > 0) {
        CTLineRef l = line_make(k, s, n, false);
        if (l) { wide = (int)ceil(CTLineGetTypographicBounds(l, NULL, NULL, NULL)); CFRelease(l); }
    }
    int a = k->ascent, t = k->height;
    pthread_mutex_unlock(&g_fm);
    *w = wide;
    *h = t;
    *ascent = a;
}

void ps_text_draw(PsBitmap *bm, const PsFont *f, const u16 *s, int n, int x, int y, u32 color, PsClip clip) {
    if (n <= 0) return;
    pthread_mutex_lock(&g_fm);
    const FontSlot *k = font_get(f);
    CTLineRef l = line_make(k, s, n, f->underline);
    if (!l) { pthread_mutex_unlock(&g_fm); return; }
    /* Letters may reach a little outside their box, so the mask has a margin. */
    const int pad = 4;
    int w = (int)ceil(CTLineGetTypographicBounds(l, NULL, NULL, NULL)) + 2 * pad, h = k->height + 2 * pad, asc = k->ascent;
    if (w > 16384) w = 16384;
    u8 *mask = calloc((size_t)w, (size_t)h);
    CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
    CGContextRef g = mask ? CGBitmapContextCreate(mask, (size_t)w, (size_t)h, 8, (size_t)w, gray, (CGBitmapInfo)kCGImageAlphaNone) : NULL;
    if (g) {
        CGContextSetGrayFillColor(g, 1, 1);
        CGContextSetGrayStrokeColor(g, 1, 1);
        CGContextSetTextPosition(g, pad, h - pad - asc);
        CTLineDraw(l, g);
        CGContextRelease(g);
    }
    CGColorSpaceRelease(gray);
    CFRelease(l);
    pthread_mutex_unlock(&g_fm);
    if (!g) { free(mask); return; }
    for (int j = 0; j < h; j++) {
        int py = y - pad + j;
        if (py < clip.t || py >= clip.b) continue;
        for (int i = 0; i < w; i++) {
            int px = x - pad + i;
            u32 a = mask[(size_t)j * (size_t)w + (size_t)i];
            if (!a || px < clip.l || px >= clip.r) continue;
            u32 *p = &bm->px[(i64)py * bm->stride + px], o = *p, r = 0xFF000000u;
            for (int sh = 0; sh < 24; sh += 8) r |= (((color >> sh & 255) * a + (o >> sh & 255) * (255 - a) + 127) / 255) << sh;
            *p = r;
        }
    }
    free(mask);
}

/* ---- windows ---- */
@interface PsView : NSView
@property(nonatomic) u64 hwnd;
@property(nonatomic) CGImageRef image;
@property(nonatomic) NSEventModifierFlags lastMods;
@end
@interface PsHostWindow : NSObject <NSWindowDelegate>
@property(nonatomic, strong) NSWindow *window;
@property(nonatomic, strong) PsView *view;
@end

static NSMutableDictionary<NSNumber *, PsHostWindow *> *g_host;

/* Virtual key codes by macOS key code. */
static u32 vk_of(NSEvent *e) {
    static const u8 t[128] = {
        [0x24] = 0x0D, [0x4C] = 0x0D, [0x30] = 0x09, [0x31] = 0x20, [0x33] = 0x08, [0x35] = 0x1B, [0x75] = 0x2E, [0x73] = 0x24, [0x77] = 0x23, [0x74] = 0x21, [0x79] = 0x22,
        [0x7B] = 0x25, [0x7E] = 0x26, [0x7C] = 0x27, [0x7D] = 0x28, [0x7A] = 0x70, [0x78] = 0x71, [0x63] = 0x72, [0x76] = 0x73, [0x60] = 0x74, [0x61] = 0x75, [0x62] = 0x76, [0x64] = 0x77,
        [0x65] = 0x78, [0x6D] = 0x79, [0x67] = 0x7A, [0x6F] = 0x7B, [0x29] = 0xBA, [0x18] = 0xBB, [0x2B] = 0xBC, [0x1B] = 0xBD, [0x2F] = 0xBE, [0x2C] = 0xBF, [0x32] = 0xC0, [0x21] = 0xDB, [0x2A] = 0xDC, [0x1E] = 0xDD, [0x27] = 0xDE,
    };
    if (e.keyCode < 128 && t[e.keyCode]) return t[e.keyCode];
    NSString *s = e.charactersIgnoringModifiers.uppercaseString;
    unichar c = s.length ? [s characterAtIndex:0] : 0;
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ? c : 0;
}

@implementation PsView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (void)dealloc { CGImageRelease(_image); }
- (void)drawRect:(NSRect)r {
    (void)r;
    if (!_image) return;
    CGContextRef g = NSGraphicsContext.currentContext.CGContext;
    CGFloat h = CGImageGetHeight(_image);
    CGContextSetInterpolationQuality(g, kCGInterpolationNone);
    CGContextTranslateCTM(g, 0, h);
    CGContextScaleCTM(g, 1, -1);
    CGContextDrawImage(g, CGRectMake(0, 0, CGImageGetWidth(_image), h), _image);
}
- (void)mouse:(NSEvent *)e message:(u32)m wheel:(int)wheel {
    NSPoint p;
    if (m == 0x20A) {
        NSPoint sp = [self.window convertPointToScreen:e.locationInWindow];
        CGFloat sh = NSScreen.screens.count ? NSScreen.screens[0].frame.size.height : 0;
        p = NSMakePoint(sp.x, sh - sp.y);
    } else {
        p = [self convertPoint:e.locationInWindow fromView:nil];
    }
    NSUInteger b = NSEvent.pressedMouseButtons;
    u64 w = (b & 1 ? 1 : 0) | (b & 2 ? 2 : 0) | (b & 4 ? 16 : 0) | (e.modifierFlags & NSEventModifierFlagShift ? 4 : 0) | (e.modifierFlags & NSEventModifierFlagControl ? 8 : 0);
    ps_gui_event(_hwnd, m, w | (u64)(u16)wheel << 16, (u64)(u16)(int)p.x | (u64)(u16)(int)p.y << 16);
}
- (void)mouseDown:(NSEvent *)e { [self mouse:e message:e.clickCount == 2 ? 0x203 : 0x201 wheel:0]; }
- (void)mouseUp:(NSEvent *)e { [self mouse:e message:0x202 wheel:0]; }
- (void)rightMouseDown:(NSEvent *)e { [self mouse:e message:0x204 wheel:0]; }
- (void)rightMouseUp:(NSEvent *)e { [self mouse:e message:0x205 wheel:0]; }
- (void)otherMouseDown:(NSEvent *)e { if (e.buttonNumber == 2) [self mouse:e message:e.clickCount == 2 ? 0x209 : 0x207 wheel:0]; }
- (void)otherMouseUp:(NSEvent *)e { if (e.buttonNumber == 2) [self mouse:e message:0x208 wheel:0]; }
- (void)otherMouseDragged:(NSEvent *)e { if (e.buttonNumber == 2) [self mouse:e message:0x200 wheel:0]; }
- (void)mouseMoved:(NSEvent *)e { [self mouse:e message:0x200 wheel:0]; }
- (void)mouseDragged:(NSEvent *)e { [self mouse:e message:0x200 wheel:0]; }
- (void)rightMouseDragged:(NSEvent *)e { [self mouse:e message:0x200 wheel:0]; }
- (void)scrollWheel:(NSEvent *)e {
    int d = (int)(e.scrollingDeltaY * (e.hasPreciseScrollingDeltas ? 4 : 120));
    if (d) [self mouse:e message:0x20A wheel:d > 32000 ? 32000 : d < -32000 ? -32000 : d];
}
- (void)flagsChanged:(NSEvent *)e {
    NSEventModifierFlags cur = e.modifierFlags, diff = cur ^ _lastMods;
    _lastMods = cur;
    static const struct { NSEventModifierFlags mask; u32 vk; } map[] = {
        {NSEventModifierFlagShift, 0x10},
        {NSEventModifierFlagControl, 0x11},
        {NSEventModifierFlagOption, 0x12},
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) {
        if (!(diff & map[i].mask)) continue;
        BOOL down = (cur & map[i].mask) != 0;
        ps_gui_event(_hwnd, down ? 0x100 : 0x101, map[i].vk, down ? (1 | (u64)e.keyCode << 16) : (0xC0000001u | (u64)e.keyCode << 16));
    }
}
- (void)keyDown:(NSEvent *)e {
    u32 v = vk_of(e);
    if (v) ps_gui_event(_hwnd, 0x100, v, 1 | (u64)e.keyCode << 16);
    /* The Win32 layer turns WM_KEYDOWN into WM_CHAR in TranslateMessage only for plain keys, so text comes from here. */
    NSString *s = e.characters;
    if (!(e.modifierFlags & NSEventModifierFlagCommand)) for (NSUInteger i = 0; i < s.length; i++) {
        unichar c = [s characterAtIndex:i];
        if (c == 0x7F) c = 8;
        if (c < 0xF700 || c > 0xF8FF) ps_gui_event(_hwnd, 0x102, c, 1);
    }
}
- (void)keyUp:(NSEvent *)e { u32 v = vk_of(e); if (v) ps_gui_event(_hwnd, 0x101, v, 0xC0000001u); }
@end

@implementation PsHostWindow
- (BOOL)windowShouldClose:(NSWindow *)w { (void)w; ps_gui_event(_view.hwnd, 0x10, 0, 0); return NO; }
- (void)windowDidResize:(NSNotification *)n {
    (void)n;
    NSSize s = _view.bounds.size;
    ps_gui_event(_view.hwnd, 5, 0, (u64)(u16)s.width | (u64)(u16)s.height << 16);
}
@end

bool ps_gui_available(void) { return true; }

static PsHostWindow *host_of(u64 h) { return g_host[@(h)]; }

void ps_gui_open(u64 hwnd, int x, int y, int w, int h, u32 style, const char *title) {
    @autoreleasepool {
        NSString *t = [NSString stringWithUTF8String:title ? title : ""];
        dispatch_async(dispatch_get_main_queue(), ^{
            PsHostWindow *o = [PsHostWindow new];
            NSRect r = NSMakeRect(0, 0, w > 0 ? w : 1, h > 0 ? h : 1);
            NSWindowStyleMask mask;
            if ((style & 0x80000000u) && !(style & 0x00C00000u)) {
                mask = NSWindowStyleMaskBorderless;
            } else {
                mask = NSWindowStyleMaskTitled;
                if (style & 0x00080000u) mask |= NSWindowStyleMaskClosable;
                if (style & 0x00020000u) mask |= NSWindowStyleMaskMiniaturizable;
                if (style & 0x00040000u) mask |= NSWindowStyleMaskResizable;
                if (!(style & 0x00CE0000u)) mask = NSWindowStyleMaskBorderless;
            }
            o.window = [[NSWindow alloc] initWithContentRect:r styleMask:mask backing:NSBackingStoreBuffered defer:YES];
            o.window.releasedWhenClosed = NO;
            o.window.title = t ? t : @"";
            o.view = [[PsView alloc] initWithFrame:r];
            o.view.hwnd = hwnd;
            o.window.contentView = o.view;
            o.window.acceptsMouseMovedEvents = YES;
            o.window.delegate = o;
            if (x != INT32_MIN) {
                NSRect s = NSScreen.mainScreen.visibleFrame;
                int py = y == INT32_MIN ? 0 : y;
                [o.window setFrameTopLeftPoint:NSMakePoint(NSMinX(s) + x, NSMaxY(s) - py)];
            } else [o.window center];
            g_host[@(hwnd)] = o;
        });
    }
}

void ps_gui_close(u64 hwnd) {
    @autoreleasepool {
        dispatch_async(dispatch_get_main_queue(), ^{
            PsHostWindow *o = host_of(hwnd);
            o.window.delegate = nil;
            [o.window close];
            [g_host removeObjectForKey:@(hwnd)];
        });
    }
}

void ps_gui_title(u64 hwnd, const char *title) {
    @autoreleasepool {
        NSString *t = [NSString stringWithUTF8String:title ? title : ""];
        dispatch_async(dispatch_get_main_queue(), ^{ host_of(hwnd).window.title = t ? t : @""; });
    }
}

void ps_gui_show(u64 hwnd, bool on) {
    @autoreleasepool {
        dispatch_async(dispatch_get_main_queue(), ^{
            PsHostWindow *o = host_of(hwnd);
            if (!on) { [o.window orderOut:nil]; return; }
            [o.window makeKeyAndOrderFront:nil];
            [o.window makeFirstResponder:o.view];
            [NSApp activateIgnoringOtherApps:YES];
        });
    }
}

void ps_gui_blit(u64 hwnd, const u32 *px, int w, int h) {
    if (w < 1 || h < 1) return;
    @autoreleasepool {
        CFDataRef d = CFDataCreate(NULL, (const UInt8 *)px, (CFIndex)w * h * 4);
        if (!d) return;
        CGDataProviderRef p = CGDataProviderCreateWithCFData(d);
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
        CGImageRef im = CGImageCreate((size_t)w, (size_t)h, 8, 32, (size_t)w * 4, rgb, (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGImageByteOrder32Little, p, NULL, false, kCGRenderingIntentDefault);
        CGColorSpaceRelease(rgb);
        CGDataProviderRelease(p);
        CFRelease(d);
        dispatch_async(dispatch_get_main_queue(), ^{
            PsView *v = host_of(hwnd).view;
            if (!v) { CGImageRelease(im); return; }
            CGImageRelease(v.image);
            v.image = im;
            v.needsDisplay = YES;
        });
    }
}

int ps_gui_message_box(const char *text, const char *title, u32 type) {
    @autoreleasepool {
        NSString *t = [NSString stringWithUTF8String:text ? text : ""];
        NSString *k = [NSString stringWithUTF8String:title ? title : ""];
        static const struct { const char *b[3]; int r[3]; } sets[6] = {
            {{"OK"}, {1}}, {{"OK", "Cancel"}, {1, 2}}, {{"Abort", "Retry", "Ignore"}, {3, 4, 5}},
            {{"Yes", "No", "Cancel"}, {6, 7, 2}}, {{"Yes", "No"}, {6, 7}}, {{"Retry", "Cancel"}, {4, 2}},
        };
        u32 set = (type & 15) < 6 ? type & 15 : 0;
        __block int got = 1;
        void (^ask)(void) = ^{
            NSAlert *a = [NSAlert new];
            a.messageText = k ? k : @"";
            a.informativeText = t ? t : @"";
            a.alertStyle = (type & 0xF0) == 0x10 ? NSAlertStyleCritical : NSAlertStyleInformational;
            for (int i = 0; i < 3 && sets[set].b[i]; i++) [a addButtonWithTitle:[NSString stringWithUTF8String:sets[set].b[i]]];
            [NSApp activateIgnoringOtherApps:YES];
            NSInteger i = [a runModal] - NSAlertFirstButtonReturn;
            got = i >= 0 && i < 3 && sets[set].b[i] ? sets[set].r[i] : 1;
        };
        if ([NSThread isMainThread]) ask(); else dispatch_sync(dispatch_get_main_queue(), ask);
        return got;
    }
}

int ps_gui_loop(void) {
    @autoreleasepool {
        g_host = [NSMutableDictionary new];
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSMenu *bar = [NSMenu new], *app = [NSMenu new];
        NSMenuItem *it = [NSMenuItem new];
        [bar addItem:it];
        [app addItemWithTitle:@"Hide" action:@selector(hide:) keyEquivalent:@"h"];
        [app addItemWithTitle:@"Quit" action:@selector(terminate:) keyEquivalent:@"q"];
        it.submenu = app;
        NSApp.mainMenu = bar;
        [NSApp run];
    }
    return 0;
}

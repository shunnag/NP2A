// Small macOS front end for the private DOS compatibility test only.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
@import AppKit;
@import QuartzCore;
#include <time.h>

// Physical Mac keys to NEC key numbers. io.inc supplies the AT side.
static const uint8_t codes[128] = {
    [0x00]=0x1d, [0x01]=0x1e, [0x02]=0x1f, [0x03]=0x20, [0x04]=0x22, // ASDFH
    [0x05]=0x21, [0x06]=0x29, [0x07]=0x2a, [0x08]=0x2b, [0x09]=0x2c, // GZXCV
    [0x0b]=0x2d, [0x0c]=0x10, [0x0d]=0x11, [0x0e]=0x12, [0x0f]=0x13, // BQWER
    [0x10]=0x15, [0x11]=0x14, [0x12]=1, [0x13]=2, [0x14]=3, [0x15]=4,
    [0x16]=6, [0x17]=5, [0x19]=9, [0x1a]=7, [0x1c]=8, [0x1d]=10,
    [0x1f]=0x18, [0x20]=0x16, [0x22]=0x17, [0x23]=0x19, [0x24]=0x1c, // OUIP Return
    [0x25]=0x25, [0x26]=0x23, [0x28]=0x24, [0x2d]=0x2e, [0x2e]=0x2f, // LJK NM
    [0x31]=0x34, [0x33]=0x0e, [0x35]=0xff, // Space, Backspace, Escape (NEC 00)
    [0x7b]=0x3b, [0x7c]=0x3c, [0x7d]=0x3d, [0x7e]=0x3a
};

@interface GlidePreview : NSView <NSWindowDelegate, NSApplicationDelegate> {
    bool held[128];
}
@property BOOL finished;
@end

@implementation GlidePreview
- (BOOL)acceptsFirstResponder { return YES; }
- (void)key:(unsigned)key pressed:(BOOL)down
{
    if (key >= 128 || !codes[key] || held[key] == !!down) return;
    held[key] = down;
    uint8_t code = codes[key] == 0xff ? 0 : codes[key];
    if (down) api->key_down(code);
    else api->key_up(code);
}
- (BOOL)performKeyEquivalent:(NSEvent *)event
{
    if ((event.modifierFlags & NSEventModifierFlagCommand) && (event.keyCode == 12 || event.keyCode == 13)) {
        [self.window performClose:nil];
        return YES;
    }
    return [super performKeyEquivalent:event];
}
- (void)keyDown:(NSEvent *)event
{
    if (!event.isARepeat && !(event.modifierFlags & NSEventModifierFlagCommand))
        [self key:event.keyCode pressed:YES];
}
- (void)keyUp:(NSEvent *)event { [self key:event.keyCode pressed:NO]; }
- (void)windowDidResignKey:(NSNotification *)note
{
    for (unsigned i = 0; i < 128; ++i) [self key:i pressed:NO];
}
- (void)windowWillClose:(NSNotification *)note { self.finished = YES; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
    self.finished = YES;
    return NSTerminateCancel;
}
- (void)present:(np2a_framebuffer)f
{
    // AppKit may consume the layer after run_frame has replaced the pixels.
    CHECK(f.format == NP2A_PIXEL_FORMAT_BGRX8888 && f.pixels && f.width > 0 && f.height > 0 &&
          f.bytes_per_row >= 4 * f.width);
    CFDataRef data = CFDataCreate(NULL, f.pixels, (CFIndex)f.height * f.bytes_per_row);
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGImageRef img = CGImageCreate(f.width, f.height, 8, 32, f.bytes_per_row, rgb,
                                   kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst,
                                   provider, NULL, false, kCGRenderingIntentDefault);
    CHECK(img);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    self.layer.contents = (__bridge id)img;
    [CATransaction commit];
    CGImageRelease(img);
    CGColorSpaceRelease(rgb);
    CGDataProviderRelease(provider);
    CFRelease(data);
}
@end

static GlidePreview *preview;
static NSWindow *window;

static void open_preview(bool live)
{
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:live ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory];
    NSRect area = NSMakeRect(0, 0, 960, 720);
    preview = [[GlidePreview alloc] initWithFrame:area];
    preview.layer = [CALayer layer];
    preview.wantsLayer = YES;
    preview.layer.backgroundColor = NSColor.blackColor.CGColor;
    preview.layer.contentsGravity = kCAGravityResizeAspect;
    preview.layer.magnificationFilter = kCAFilterNearest;
    NSApp.delegate = preview;
    [NSApp finishLaunching];
    window = [[NSWindow alloc] initWithContentRect:area
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                  NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    window.title = @"NP2A-RS  ·  DOS Glide     ⏎ 決定     T 加速     Z / X 左右";
    window.releasedWhenClosed = NO;
    window.contentView = preview;
    window.delegate = preview;
    [window center];
    [window makeFirstResponder:preview];
    if (live) {
        [window makeKeyAndOrderFront:nil];
        [NSApp activate];
    }
}

static void play(bool live)
{
    // Pace the visible frames from the emulated clock. Never
    // accumulate a backlog while the window is idle.
    unsigned remaining = 5;
    uint64_t next = 0;
    while (!preview.finished) @autoreleasepool {
        uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        double wait = live && !window.keyWindow ? 0.1 : next > now ? (next-now) * 1e-9 : 0;
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
           untilDate:[NSDate dateWithTimeIntervalSinceNow:wait] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (event) {
            [NSApp sendEvent:event];
            continue;
        }
        if (live && !window.keyWindow) continue;
        now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        if (now > next + 50000000) next = now;
        uint64_t before = api->emulated_time_ns();
        run(1);
        next += api->emulated_time_ns() - before;
        np2a_framebuffer f;
        CHECK(api->get_framebuffer(&f) == NP2A_OK);
        at_display(&f);
        [preview present:f];
        [NSApp updateWindows];
        if (!live && !--remaining) [window close];
    }
}

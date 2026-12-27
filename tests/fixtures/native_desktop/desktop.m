/* Test-only ARC presenter. Do not activate the app or request keyboard focus. */
#import <AppKit/AppKit.h>

@interface PanelView : NSView
@property(nonatomic, strong) NSBitmapImageRep *bitmap;
@property(nonatomic) BOOL drew;
@end
@implementation PanelView
- (void)drawRect:(NSRect)rect {
    self.drew = [self.bitmap drawInRect:self.bounds];
}
@end

int main(int argc, char **argv) {
    if (argc != 4) return 1;
    int width = atoi(argv[2]), height = atoi(argv[3]);
    if (width <= 0 || width > 4096 || height <= 0 || height > 4096) return 1;
    __weak PanelView *releasedView;
    __weak NSWindow *releasedWindow;
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        NSData *rgb = [NSData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]];
        if (rgb.length != width * height * 3) return 2;
        NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc]
            initWithBitmapDataPlanes:NULL pixelsWide:width pixelsHigh:height bitsPerSample:8
            samplesPerPixel:3 hasAlpha:NO isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
            bytesPerRow:width * 3 bitsPerPixel:24];
        if (!bitmap.bitmapData) return 3;
        memcpy(bitmap.bitmapData, rgb.bytes, rgb.length);
        NSRect rect = NSMakeRect(0, 0, width, height);
        NSWindow *window = [[NSWindow alloc] initWithContentRect:rect
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        PanelView *view = [[PanelView alloc] initWithFrame:rect];
        releasedWindow = window;
        releasedView = view;
        view.bitmap = bitmap;
        window.contentView = view;
        window.title = @"Meo panel";
        BOOL painted = NO;
        @try {
            [window center];
            [window orderFrontRegardless];
            [window display];
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.35]];
            painted = window.visible && view.drew;
        } @finally {
            [window orderOut:nil];
            window.contentView = nil;
            [window close];
        }
        if (!painted) return 4;
    }
    @autoreleasepool {
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        if (releasedView || releasedWindow) return 5;
    }
    puts("displayed");
    return 0;
}

/* MRC package implementation. The adapter owns all AppKit state.
   Native callbacks only copy small values. No managed reentry. */
#import <AppKit/AppKit.h>
#import "widget.h"
#include <pthread.h>
#include "events.h"

static long windows, registrations, views;
@interface MeoCanvas : NSView {
@public
    Events *events;
    long draws;
}
@end
@implementation MeoCanvas
- (BOOL)acceptsFirstResponder { return YES; }
- (void)keyDown:(NSEvent *)event {
    if (events && event.characters.length == 1)
        widget_post(events, events->id, [event.characters characterAtIndex:0]);
}
- (void)drawRect:(NSRect)rect {
    if (!events || events->closed) return;
    ++draws;
    [[NSColor whiteColor] setFill];
    NSRectFill(rect);
    [[NSColor redColor] setFill];
    NSRectFill(NSMakeRect(16, 16, 32, 32));
    if (events->drawing) {
        if (widget_next_event(events) != -5) abort();
        if (events->cancel) widget_revoke(events);
    }
}
- (void)dealloc { --views; [super dealloc]; }
@end

@implementation Desk {
    Events events;
    NSWindow *window;
    MeoCanvas *canvas;
    NSButton *button;
    BOOL observing, visible;
}
+ (long)live { return owners + windows + registrations + views; }
- (void)clicked:(id)sender {
    if (sender == button && pthread_main_np()) {
        widget_click(&events);
        button.title = [NSString stringWithFormat:@"Count %d", events.clicks];
    }
}
- (void)closing:(NSNotification *)note {
    if (note.object == window) widget_revoke(&events);
}
- (void)detach {
    widget_revoke(&events);
    if (observing) {
        [[NSNotificationCenter defaultCenter] removeObserver:self name:NSWindowWillCloseNotification object:window];
        observing = NO;
        --registrations;
    }
    button.target = nil;
    button.action = NULL;
    if (canvas) canvas->events = NULL;
    [button removeFromSuperview];
    [button release];
    button = nil;
    if (window) {
        [window orderOut:nil];
        window.contentView = nil;
        [window close];
        [window release];
        --windows;
        window = nil;
    }
    [canvas release];
    canvas = nil;
}
- (void)dealloc {
    if (!pthread_main_np()) abort();
    @autoreleasepool {
        [self detach];
        if (events.id) --owners;
    }
    [super dealloc];
}
+ (instancetype)newWindow:(long)mode {
    if (!pthread_main_np() || (mode != 0 && mode != 1 && (mode < 10 || mode > 14))) return nil;
    [NSApplication sharedApplication];
    Desk *desk = [Desk new];
    BOOL committed = NO;
    @try {
        if (!desk || !widget_begin(&desk->events) || mode == 10) return nil;
        desk->visible = mode == 1;
        if (desk->visible) {
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            [NSApp finishLaunching];
        }
        desk->window = [[NSWindow alloc] initWithContentRect:NSMakeRect(120,180,300,180)
                styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable
                backing:NSBackingStoreBuffered defer:NO];
        if (!desk->window) return nil;
        ++windows;
        desk->window.releasedWhenClosed = NO;
        if (mode == 11) return nil;
        desk->window.title = @"Meo widget";
        desk->canvas = [[MeoCanvas alloc] initWithFrame:NSMakeRect(0,0,300,180)];
        if (!desk->canvas) return nil;
        ++views;
        desk->canvas->events = &desk->events;
        desk->window.contentView = desk->canvas;
        if (mode == 12) return nil;
        desk->button = [[NSButton alloc] initWithFrame:NSMakeRect(70,60,160,36)];
        if (!desk->button) return nil;
        desk->button.title = @"Count 0";
        desk->button.target = desk;
        desk->button.action = @selector(clicked:);
        [desk->canvas addSubview:desk->button];
        if (mode == 13) return nil;
        [[NSNotificationCenter defaultCenter] addObserver:desk selector:@selector(closing:)
              name:NSWindowWillCloseNotification object:desk->window];
        desk->observing = YES;
        ++registrations;
        if (mode == 14) return nil;
        if (desk->visible) {
            [desk->window makeKeyAndOrderFront:nil];
            if (@available(macOS 14.0, *)) [NSApp activate];
            else return nil;
            for (int i=0; i<80 && !desk->window.isKeyWindow; i++) {
                NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                    untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]
                    inMode:NSDefaultRunLoopMode dequeue:YES];
                if (event) [NSApp sendEvent:event];
            }
            if (!desk->window.isKeyWindow || !desk->window.isVisible) return nil;
        }
        if (![desk->window makeFirstResponder:desk->canvas]) return nil;
        committed = YES;
        return desk;
    } @finally {
        if (!committed) [desk release];
    }
}
- (long)ticket { return events.id; }
- (long)draw {
    if (events.closed || !canvas) return -2;
    if (events.drawing) return -5;
    events.drawing = 1;
    events.reentry = 0;
    long before = canvas->draws;
    @try {
        [canvas setNeedsDisplay:YES];
        if (visible) {
            [window display];
            if (!window.isVisible || !window.isKeyWindow) return -6;
        }
        NSBitmapImageRep *bitmap = [canvas bitmapImageRepForCachingDisplayInRect:canvas.bounds];
        if (!bitmap) return -3;
        [canvas cacheDisplayInRect:canvas.bounds toBitmapImageRep:bitmap];
        if (events.closed) return -2;
        if (canvas->draws <= before || !events.reentry) return -4;
        int red = 0;
        for (int y=0; y<4; y++) for (int x=0; x<4; x++) {
            NSInteger px = (8+16*x)*bitmap.pixelsWide/canvas.bounds.size.width;
            // The unflipped view starts at bottom left, bitmap scanlines at the top.
            NSInteger py = bitmap.pixelsHigh - 1 - (8+16*y)*bitmap.pixelsHigh/canvas.bounds.size.height;
            NSColor *c = [[bitmap colorAtX:px y:py] colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
            BOOL hit = c && c.redComponent > 0.8 && c.greenComponent < 0.3 && c.blueComponent < 0.3;
            if (hit != (x>=1 && x<=2 && y>=1 && y<=2)) return -7;
            red += hit;
        }
        return red + (int64_t)events.clicks;
    } @finally {
        events.drawing = 0;
        if (events.closed) [self detach];
    }
}
- (long)poll {
    if (visible && !events.closed && !events.drawing) {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate distantPast]
                                                inMode:NSDefaultRunLoopMode dequeue:YES];
        if (event) [NSApp sendEvent:event];
    }
    return widget_next_event(&events);
}
- (void)perform:(long)op {
    if (events.closed || events.drawing) return;
    if (op == 1) [button performClick:nil];
    else if (op == 2) {
        NSEvent *key = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
              timestamp:0 windowNumber:window.windowNumber context:nil characters:@"A"
              charactersIgnoringModifiers:@"a" isARepeat:NO keyCode:0];
        if (visible) [window sendEvent:key];
        else [canvas keyDown:key];
    } else if (op == 3) {
        [window setContentSize:NSMakeSize(340,210)];
        if (canvas.bounds.size.width == 340 && canvas.bounds.size.height == 210)
            widget_post(&events, events.id, 3);
    } else widget_inject(&events, op);
}
@end

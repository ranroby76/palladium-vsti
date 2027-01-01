#import <AppKit/AppKit.h>
void palladiumMouse(int x,int y,int button);
void pumpEvents(int ms)
{
    [NSApplication sharedApplication];      // without it NSApp is nil and nothing is delivered
    const auto end=[[NSProcessInfo processInfo] systemUptime]+ms*.001;
    while([[NSProcessInfo processInfo] systemUptime]<end)
    {
        @autoreleasepool
        {
            NSEvent* e=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.002]
                                             inMode:NSDefaultRunLoopMode dequeue:YES];
            if(e) [NSApp sendEvent:e];
        }
    }
}
bool testMouseInUse() {return false;}
// Palladium sends its presses to the plugin without moving the cursor, so move it here as well.
void testMouse(int x,int y,int button)
{
    CGWarpMouseCursorPosition(CGPointMake(x+.5,y+.5));
    palladiumMouse(x,y,button);
}

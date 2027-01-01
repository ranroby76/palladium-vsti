#import <AppKit/AppKit.h>

// The Mac version of Press.cpp. Positions are points from the top left of the main screen. Real
// mouse input would need the Accessibility permission for the whole DAW, so the presses are sent
// through the DAW's own event queue, straight to the plugin's window.
static double screenHeight()
{
    NSArray<NSScreen*>* all=[NSScreen screens];
    return [all count]>0?NSMaxY([[all objectAtIndex:0] frame]):0;
}
static NSPoint toCocoa(int x,int y) {return NSMakePoint(x+.5,screenHeight()-y-.5);}
static NSInteger windowAt(int x,int y) {return [NSWindow windowNumberAtPoint:toCocoa(x,y) belowWindowWithWindowNumber:0];}

bool palladiumCursor(int& x,int& y)
{
    const NSPoint p=[NSEvent mouseLocation];
    x=(int)floor(p.x); y=(int)floor(screenHeight()-p.y);
    return true;
}
bool palladiumIsOnTop(void* view,int x,int y)
{
    NSWindow* window=[static_cast<NSView*>(view) window];
    return window!=nil && [window windowNumber]==windowAt(x,y);
}
bool palladiumFloatAbove(void*,void*) {return true;}    // JUCE keeps it there as a child window

void palladiumMouse(int x,int y,int button)
{
    static NSInteger pressed=0, count=0;        // a number, because the window may close meanwhile
    if(button>0){pressed=windowAt(x,y);++count;}
    NSWindow* window=pressed!=0?[NSApp windowWithWindowNumber:pressed]:nil;
    if(window!=nil)
    {
        // Some controls ignore the click that first brings their window to the front.
        if(button>0) [window makeKeyWindow];
        NSEvent* event=[NSEvent mouseEventWithType:button>0?NSEventTypeLeftMouseDown:button<0?NSEventTypeLeftMouseUp:NSEventTypeLeftMouseDragged
                                          location:[window convertPointFromScreen:toCocoa(x,y)]
                                     modifierFlags:0
                                         timestamp:[[NSProcessInfo processInfo] systemUptime]
                                      windowNumber:pressed
                                           context:nil
                                       eventNumber:count
                                        clickCount:1
                                          pressure:button<0?0.f:1.f];
        [NSApp postEvent:event atStart:NO];
    }
    if(button<0) pressed=0;
}

// In-memory test with a synthetic 2x screen. No screen access or pasteboard writes.
#include <cassert>
@implementation Canvas (Tests)
- (void)checkRendering {
    [self crop:NSMakeRect(20,20,600,300)];
    assert(self.window && model && model->canFinish());
    assert(model->selectTool(Tool::Move));
    assert(model->addBox({40,70,185,120}).accepted);
    assert(!model->canFinish());
    assert(model->addBox({345,70,490,120}).accepted);
    assert(model->canFinish());
    assert(model->selectTool(Tool::Delete));
    assert(model->addBox({40,205,190,250}).accepted);
    assert(model->editNote(2,L"旧入口 · Legacy"));
    [self refresh];
    NSBitmapImageRep *result = [self render];
    assert(result.pixelsWide == 1200 && result.pixelsHigh == 600);
    assert([result colorAtX:10 y:10].blueComponent > 0.9);
    assert([result colorAtX:10 y:590].blueComponent < 0.9);
    assert([result colorAtX:82 y:180].redComponent < 0.4);
    assert(labels.size() == 3);
    NSPasteboard *board = [NSPasteboard pasteboardWithUniqueName];
    assert([self writeToBoard:board]);
    NSData *png = [board dataForType:NSPasteboardTypePNG];
    assert([NSBitmapImageRep imageRepWithData:png].pixelsWide == 1200);
    [board releaseGlobally];
    assert([png writeToFile:@"build/example.png" atomically:YES]);
}
@end

int main() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSBitmapImageRep *screen = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
            pixelsWide:1280 pixelsHigh:680 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
            colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:screen];
        [NSColor.whiteColor setFill];
        NSRectFill(NSMakeRect(0,0,1280,680));
        [[NSColor colorWithWhite:0.8 alpha:1] setFill];
        NSRectFill(NSMakeRect(0,0,1280,340));
        [NSGraphicsContext restoreGraphicsState];
        NSImage *image = [[NSImage alloc] initWithCGImage:screen.CGImage size:NSMakeSize(640,340)];
        CaptureWindow *window = [[CaptureWindow alloc] initWithContentRect:NSMakeRect(0,0,640,340)
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        Canvas *canvas = [[Canvas alloc] initWithImage:image];
        window.contentView = canvas;
        [canvas checkRendering];
        [window close];
    }
}

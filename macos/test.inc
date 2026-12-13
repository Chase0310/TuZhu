// In-memory test with a synthetic 2x screen. No screen access or pasteboard writes.
#include <cassert>
@implementation Canvas (Tests)
- (void)checkRendering {
    [self crop:NSMakeRect(20,20,600,300)];
    assert(self.window && model && model->canFinish());
    assert(self.window.hasShadow && !self.window.opaque);
    assert(!(self.window.styleMask & NSWindowStyleMaskTitled));
    assert(tools.segmentCount == 6 && tools.selectedSegment == 0);
    [self.window setContentSize:NSMakeSize(self.window.contentMinSize.width,388)];
    [self.window.contentView layoutSubtreeIfNeeded];
    assert(tools.frame.size.width >= tools.intrinsicContentSize.width - 1);
    for (NSInteger index : {1, 2, 4, 5, 0, 3}) {
        tools.selectedSegment = index;
        [tools sendAction:tools.action to:tools.target];
        assert(tools.selectedSegment == index);
        if (index >= 4) assert(model->addMode() == (index == 4 ? AddMode::Blank : AddMode::Reference));
    }
    assert(model->tool() == Tool::Move);
    assert(model->addBox({40,70,185,120}).accepted);
    assert(!model->canFinish());
    [self refresh];
    assert(!finish.enabled && tools.selectedSegment == 3);
    assert(model->addBox({345,70,490,120}).accepted);
    assert(model->canFinish());
    assert(model->selectTool(Tool::Delete));
    assert(model->addBox({40,205,190,250}).accepted);
    assert(model->editNote(2,L"旧入口 · Legacy"));
    [self refresh];
    NSView *root = self.window.contentView;
    [root layoutSubtreeIfNeeded];
    NSBitmapImageRep *preview = [root bitmapImageRepForCachingDisplayInRect:root.bounds];
    [root cacheDisplayInRect:root.bounds toBitmapImageRep:preview];
    [[preview representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[NSString stringWithFormat:@"build/editor-%d.png",int(ui())] atomically:YES];
    NSBitmapImageRep *result = [self render];
    assert(result.pixelsWide == 1200 && result.pixelsHigh == 600);
    assert([result colorAtX:10 y:10].blueComponent > 0.9);
    assert([result colorAtX:10 y:590].blueComponent < 0.9);
    assert([result colorAtX:82 y:180].redComponent < 0.4);
    assert(labels.size() == 3);
    assert([accent(*model,0) isEqual:accent(*model,1)]);
    assert(![accent(*model,0) isEqual:accent(*model,2)]);
    assert(NSHeight(labels[2]) > NSHeight(labels[0]));
    for (const auto &label : labels) assert(NSContainsRect(self.bounds,label));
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

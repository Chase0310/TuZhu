// In-memory test with a synthetic 2x screen. No screen access or pasteboard writes.
#include <cassert>
@implementation Canvas (Tests)
- (void)checkRendering {
    NSRect area = NSMakeRect(60,50,600,300);
    [self crop:area];
    assert(self.window.contentView == self && model && model->canFinish());
    assert(tools.count == 6 && tools[0].state == NSControlStateValueOn);
    assert(NSMinY(palette.frame) > NSMaxY(selection));
    for (int edge : handles) {
        resizing = edge;
        NSPoint point = handleCenter(area,edge);
        [self resizeTo:NSMakePoint(point.x+8,point.y+8)];
        assert(!NSEqualRects(selection,area));
        [self resizeTo:point];
        assert(NSEqualRects(selection,area));
    }
    resizing = Right|Bottom;
    [self resizeTo:NSMakePoint(700,465)];
    [self placePalette];
    assert(NSContainsRect(self.bounds,palette.frame));
    [self resizeTo:NSMakePoint(660,350)];
    resizing = 0;
    [self placePalette];
    assert(NSEqualRects(area,selection));
    auto first = model->addBox({120,130,250,180});
    assert(first.editIndex);
    [self edit:*first.editIndex];
    assert(noteField.currentEditor && self.window.firstResponder == noteField.currentEditor);
    assert(NSContainsRect(self.bounds,notePanel.frame));
    [noteField.currentEditor setString:@"第一处"];
    assert([self control:noteField textView:(NSTextView *)noteField.currentEditor doCommandBySelector:@selector(insertNewline:)]);
    assert(model->noteFor(0) == L"第一处" && !noteField);
    auto second = model->addBox({340,130,475,180});
    assert(second.editIndex);
    [self edit:*second.editIndex];
    assert(noteField.currentEditor && self.window.firstResponder == noteField.currentEditor);
    [noteField.currentEditor setString:@"discard"];
    assert([self control:noteField textView:(NSTextView *)noteField.currentEditor doCommandBySelector:@selector(cancelOperation:)]);
    assert(model->noteFor(1).empty() && !notePanel);
    while (model->canUndo()) model->undo();
    for (NSInteger index : {1, 2, 4, 5, 0, 3}) {
        NSButton *button = tools[index];
        assert(button.image && button.title.length && button.trackingAreas.count);
        [button sendAction:button.action to:button.target];
        assert(button.state == NSControlStateValueOn);
        if (index >= 4) assert(model->addMode() == (index == 4 ? AddMode::Blank : AddMode::Reference));
    }
    assert(model->tool() == Tool::Move);
    assert(model->addBox({100,120,245,170}).accepted);
    assert(!model->canFinish());
    [self refresh];
    assert(!finish.enabled && tools[3].state == NSControlStateValueOn);
    assert(model->addBox({405,120,550,170}).accepted);
    assert(model->canFinish());
    assert(model->selectTool(Tool::Delete));
    assert(model->addBox({100,255,250,300}).accepted);
    assert(model->editNote(2,L"旧入口 · Legacy"));
    [self refresh];
    resizing = Left|Top;
    [self resizeTo:NSMakePoint(200,200)];
    assert(NSMinX(selection) == 100 && NSMinY(selection) == 120);
    [self resizeTo:area.origin];
    resizing = 0;
    NSView *root = self.window.contentView;
    [root layoutSubtreeIfNeeded];
    NSBitmapImageRep *preview = [root bitmapImageRepForCachingDisplayInRect:root.bounds];
    [root cacheDisplayInRect:root.bounds toBitmapImageRep:preview];
    [[preview representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[NSString stringWithFormat:@"build/editor-%d.png",int(ui())] atomically:YES];
    NSBitmapImageRep *result = [self render];
    assert(result.pixelsWide == 1200 && result.pixelsHigh == 600);
    // The selection outline, handles and palette must never reach the PNG.
    assert([result colorAtX:0 y:0].redComponent > 0.95);
    assert([result colorAtX:10 y:10].blueComponent > 0.9);
    assert([result colorAtX:10 y:369].redComponent > 0.95);
    assert([result colorAtX:10 y:370].redComponent < 0.9);
    assert([result colorAtX:10 y:590].blueComponent < 0.9);
    assert([result colorAtX:82 y:180].redComponent < 0.4);
    assert(labels.size() == 3);
    assert([accent(*model,0) isEqual:accent(*model,1)]);
    assert(![accent(*model,0) isEqual:accent(*model,2)]);
    assert(NSHeight(labels[2]) > NSHeight(labels[0]));
    for (const auto &label : labels) assert(NSContainsRect(selection,label));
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
            pixelsWide:1440 pixelsHigh:940 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
            colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:screen];
        [NSColor.whiteColor setFill];
        NSRectFill(NSMakeRect(0,0,1440,940));
        [[NSColor colorWithWhite:0.8 alpha:1] setFill];
        NSRectFill(NSMakeRect(0,0,1440,470));
        [NSGraphicsContext restoreGraphicsState];
        NSImage *image = [[NSImage alloc] initWithCGImage:screen.CGImage size:NSMakeSize(720,470)];
        CaptureWindow *window = [[CaptureWindow alloc] initWithContentRect:NSMakeRect(0,0,720,470)
            styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        Canvas *canvas = [[Canvas alloc] initWithImage:image];
        window.contentView = canvas;
        [canvas checkRendering];
        [window close];
    }
}

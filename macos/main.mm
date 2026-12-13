#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "model.h"
#include <memory>

using namespace imglable;

static NSString *text(const wchar_t *s) {
    return [[NSString alloc] initWithBytes:s length:wcslen(s) * sizeof(wchar_t)
                                 encoding:NSUTF32LittleEndianStringEncoding];
}

static Language language(NSString *key, Language fallback) {
    return resolveLanguage(languagePreference([NSUserDefaults.standardUserDefaults integerForKey:key]), fallback);
}

static Language ui() {
    return language(@"interface", [NSLocale.preferredLanguages.firstObject hasPrefix:@"zh"]
        ? Language::SimplifiedChinese : Language::English);
}

static NSString *tr(LocalizedText s) { return text(s.in(ui())); }

static NSRect rect(NSPoint a, NSPoint b) {
    return NSMakeRect(MIN(a.x,b.x), MIN(a.y,b.y), fabs(a.x-b.x), fabs(a.y-b.y));
}

static NSColor *rgb(unsigned hex) {
    return [NSColor colorWithSRGBRed:(hex >> 16)/255.0 green:((hex >> 8)&255)/255.0
                                blue:(hex&255)/255.0 alpha:1];
}

static NSColor *accent(const Model &model, size_t index) {
    const auto &items = model.annotations();
    const auto &item = items[index];
    switch (item.role) {
        case Role::Reference:
            if (index+1 < items.size() && items[index+1].role == Role::AddTarget &&
                items[index+1].number == item.number) return rgb(0xA24A17);
            if (index+1 == items.size() && model.tool() == Tool::Add) return rgb(0xA24A17);
            return rgb(0x087569);
        case Role::Modify: return rgb(0x087569);
        case Role::Delete: return rgb(0xB33050);
        case Role::MoveSource:
        case Role::MoveTarget: return rgb(0x2263AC);
        case Role::AddTarget: return rgb(0xA24A17);
        case Role::Design: return rgb(0x5A4FCA);
    }
}

static void rounded(NSRect r, CGFloat radius, NSColor *color) {
    [color setFill];
    [[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] fill];
}

@interface CaptureWindow : NSWindow
@end
@implementation CaptureWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == kVK_Escape) [self close];
    else [super keyDown:event];
}
@end

// A floating palette can be moved out of the way on full-screen selections.
@interface Palette : NSView {
    NSPoint offset;
}
@end
@implementation Palette
- (void)drawRect:(NSRect)dirty {
    [rgb(0xA5A8AE) setFill];
    for (int x : {7,11}) for (int y : {17,22,27})
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x-1,y-1,2,2)] fill];
}
- (void)mouseDown:(NSEvent *)event {
    NSPoint p = [self.superview convertPoint:event.locationInWindow fromView:nil];
    offset = NSMakePoint(p.x-NSMinX(self.frame),p.y-NSMinY(self.frame));
}
- (void)mouseDragged:(NSEvent *)event {
    NSPoint p = [self.superview convertPoint:event.locationInWindow fromView:nil];
    self.superview.needsDisplay = YES;
    [self setFrameOrigin:NSMakePoint(MAX(0,MIN(p.x-offset.x,NSWidth(self.superview.bounds)-NSWidth(self.frame))),
                                     MAX(0,MIN(p.y-offset.y,NSHeight(self.superview.bounds)-NSHeight(self.frame))))];
}
@end

enum Edge { Left=1, Right=2, Top=4, Bottom=8 };
static const int handles[] = {Left|Top,Top,Right|Top,Left,Right,Left|Bottom,Bottom,Right|Bottom};

static NSPoint handleCenter(NSRect r, int edge) {
    return NSMakePoint(edge&Left ? NSMinX(r) : edge&Right ? NSMaxX(r) : NSMidX(r),
                       edge&Top ? NSMinY(r) : edge&Bottom ? NSMaxY(r) : NSMidY(r));
}

@interface Canvas : NSView <NSTextFieldDelegate> {
    std::unique_ptr<Model> model;
    NSImage *image;
    NSPoint start, current;
    BOOL dragging;
    std::vector<NSRect> labels;
    NSInteger moving;
    NSRect selection;
    int resizing;
    Palette *palette;
    NSMutableArray<NSButton *> *tools;
    NSButton *finish, *undo;
    NSView *notePanel;
    NSTextField *noteField;
    size_t editingIndex;
    NSButton *hovered;
    NSString *nextStep;
}
- (instancetype)initWithImage:(NSImage *)source;
@end

@implementation Canvas
- (instancetype)initWithImage:(NSImage *)source {
    self = [super initWithFrame:NSMakeRect(0,0,source.size.width,source.size.height)];
    if (self) {
        image = source;
        moving = -1;
    }
    return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }

- (void)refresh {
    finish.enabled = model->canFinish() || noteField != nil;
    finish.keyEquivalent = noteField ? @"" : @"\r";
    undo.keyEquivalent = noteField ? @"" : @"z";

    undo.enabled = model->canUndo();
    NSInteger active = int(model->tool()) +
        (model->tool() == Tool::Add && model->addMode() == AddMode::Reference);
    for (NSButton *button in tools) {
        BOOL selected = button.tag == active+1;
        button.contentTintColor = selected ? rgb(0x0066FF) : rgb(0x191D22);
        button.layer.backgroundColor = (selected ? rgb(0xE6EDFF) : NSColor.clearColor).CGColor;
        button.state = selected ? NSControlStateValueOn : NSControlStateValueOff;
        if (selected) nextStep = [NSString stringWithFormat:@"%@ · %@",button.title,text(model->hint())];
    }
    self.needsDisplay = YES;
}

- (void)mouseEntered:(NSEvent *)event {
    hovered = (NSButton *)[palette viewWithTag:[event.trackingArea.userInfo[@"tag"] integerValue]];
    self.needsDisplay = YES;
}
- (void)mouseExited:(NSEvent *)event {
    if (hovered.tag == [event.trackingArea.userInfo[@"tag"] integerValue]) hovered = nil;
    self.needsDisplay = YES;
}

- (void)endNote:(BOOL)save {
    if (!noteField) return;
    NSString *value = [(noteField.currentEditor.string ?: noteField.stringValue) copy];
    noteField.delegate = nil;
    [self.window makeFirstResponder:self];
    [notePanel removeFromSuperview];
    noteField = nil;
    notePanel = nil;
    if (save) {
        NSData *data = [value dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
        std::wstring note(data.length / sizeof(wchar_t), 0);
        if (data.length) [data getBytes:note.data() length:data.length];
        model->editNote(editingIndex, std::move(note));
    }
    [self refresh];
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)view doCommandBySelector:(SEL)command {
    if (control != noteField || view.hasMarkedText) return NO;
    if (command == @selector(insertNewline:) || command == @selector(cancelOperation:)) {
        [self endNote:command == @selector(insertNewline:)];
        return YES;
    }
    return NO;
}

- (void)acceptNote:(id)sender { [self endNote:YES]; }
- (void)choose:(NSButton *)sender {
    [self endNote:YES];
    NSInteger index = sender.tag-1;
    if (index < 4) model->selectTool(Tool(index));
    else model->selectAddMode(index == 4 ? AddMode::Blank : AddMode::Reference);
    [self refresh];
}
- (void)cancelEditor:(id)sender { [self.window close]; }
- (void)undoBox:(id)sender {
    [self endNote:NO];
    model->undo();
    [self refresh];
}
- (void)rightMouseDown:(NSEvent *)event {
    if (model) {
        [self endNote:YES];
        model->endGroup();
        [self refresh];
    }
}
- (void)edit:(size_t)i {
    [self endNote:YES];
    editingIndex = i;
    const auto &item = model->annotations()[i];
    CGFloat width = MIN(330, NSWidth(self.bounds)-16);
    CGFloat x = MAX(8,MIN(item.box.left, NSWidth(self.bounds)-width-8));
    CGFloat y = item.box.bottom+8;
    if (y+44 > NSHeight(self.bounds) || NSIntersectsRect(NSMakeRect(x,y,width,44),palette.frame))
        y = MAX(8,item.box.top-82);
    notePanel = [[NSView alloc] initWithFrame:NSMakeRect(x,y,width,44)];
    notePanel.wantsLayer = YES;
    notePanel.layer.backgroundColor = rgb(0xF9FAFC).CGColor;
    notePanel.layer.cornerRadius = 9;
    notePanel.layer.shadowOpacity = 0.2;
    notePanel.layer.shadowRadius = 5;
    noteField = [[NSTextField alloc] initWithFrame:NSMakeRect(8,9,width-48,26)];
    noteField.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    noteField.bezelStyle = NSTextFieldRoundedBezel;
    noteField.usesSingleLineMode = YES;
    noteField.placeholderString = tr({L"输入说明 · 回车保存，Esc 取消",L"Note · Return to save, Esc to cancel"});
    [noteField setAccessibilityLabel:tr({L"编辑说明",L"Edit note"})];
    noteField.stringValue = text(model->noteFor(i).c_str());
    noteField.delegate = self;
    [notePanel addSubview:noteField];
    NSButton *save = [NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"checkmark.circle.fill"
        accessibilityDescription:tr({L"保存说明",L"Save note"})] target:self action:@selector(acceptNote:)];
    save.frame = NSMakeRect(width-36,7,30,30);
    save.bordered = NO;
    save.contentTintColor = rgb(0x0066FF);
    [notePanel addSubview:save];
    [self addSubview:notePanel];
    [self refresh];
    [self.window makeKeyWindow];
    [self.window makeFirstResponder:noteField];
    [noteField selectText:nil];
}

- (void)mouseDown:(NSEvent *)event {
    [self endNote:YES];
    current = start = [self convertPoint:event.locationInWindow fromView:nil];
    moving = -1;
    if (model) {
        for (int edge : handles) {
            NSPoint p = handleCenter(selection,edge);
            if (hypot(start.x-p.x,start.y-p.y) <= 7) {
                resizing = edge;
                dragging = YES;
                palette.hidden = YES;
                return;
            }
        }
        if (!NSPointInRect(start,selection)) return;
    }
    for (NSInteger i = NSInteger(labels.size()) - 1; i >= 0; --i) {
        if (!NSPointInRect(start, labels[i])) continue;
        if (event.clickCount == 2) { [self edit:i]; return; }
        moving = i;
        break;
    }
    dragging = YES;
}
- (void)mouseDragged:(NSEvent *)event {
    current = [self convertPoint:event.locationInWindow fromView:nil];
    if (resizing) [self resizeTo:current];
    self.needsDisplay = YES;
}
- (void)mouseUp:(NSEvent *)event {
    if (!dragging) return;
    dragging = NO;
    current = [self convertPoint:event.locationInWindow fromView:nil];
    if (resizing) {
        [self resizeTo:current];
        resizing = 0;
        palette.hidden = NO;
        [self placePalette];
        return;
    }
    NSRect r = NSIntersectionRect(NSIntegralRect(rect(start,current)), model ? selection : self.bounds);
    self.needsDisplay = YES;
    if (moving >= 0) {
        NSPoint p = labels[moving].origin;
        if (hypot(current.x-start.x,current.y-start.y) > 2)
            model->moveLabel(moving, {int(p.x+current.x-start.x), int(p.y+current.y-start.y)});
        moving = -1;
    } else if (r.size.width < 3 || r.size.height < 3) return;
    else if (!model) { [self crop:r]; return; }
    else {
        auto result = model->addBox({int(NSMinX(r)),int(NSMinY(r)),int(NSMaxX(r)),int(NSMaxY(r))});
        if (result.editIndex) [self edit:*result.editIndex];
        if (!result.accepted && !model->annotations().empty()) [self edit:model->annotations().size()-1];
    }
    [self refresh];
}

// Store annotations in screen coordinates so resizing never invalidates undo history.
- (void)resizeTo:(NSPoint)p {
    CGFloat l = NSMinX(selection), r = NSMaxX(selection), t = NSMinY(selection), b = NSMaxY(selection);
    CGFloat minX = r-3, maxX = l+3, minY = b-3, maxY = t+3;
    for (const auto &a : model->annotations()) {
        minX = MIN(minX,a.box.left);
        maxX = MAX(maxX,a.box.right);
        minY = MIN(minY,a.box.top);
        maxY = MAX(maxY,a.box.bottom);
    }
    if (resizing&Left) l = MAX(0,MIN(round(p.x),minX));
    if (resizing&Right) r = MIN(NSWidth(self.bounds),MAX(round(p.x),maxX));
    if (resizing&Top) t = MAX(0,MIN(round(p.y),minY));
    if (resizing&Bottom) b = MIN(NSHeight(self.bounds),MAX(round(p.y),maxY));
    selection = NSMakeRect(l,t,r-l,b-t);
    self.needsDisplay = YES;
}

- (void)placePalette {
    CGFloat w = NSWidth(palette.frame), h = NSHeight(palette.frame);
    CGFloat x = MIN(NSWidth(self.bounds)-w-8,NSMaxX(selection)-w);
    CGFloat y = NSMaxY(selection)+12;
    if (y+h+8 > NSHeight(self.bounds)) {
        y = NSMinY(selection)-h-12;
        if (y < 8) y = NSHeight(self.bounds)-h-12;
    }
    [palette setFrameOrigin:NSMakePoint(MAX(8,x),MAX(8,y))];
}

- (void)crop:(NSRect)r {
    selection = r;
    model = std::make_unique<Model>(imglable::Size{int(NSWidth(self.bounds)),int(NSHeight(self.bounds))},
                                    ui(),language(@"annotations",ui()));
    self.window.title = tr(strings::ScreenshotAnnotation);
    NSArray *titles = @[tr(strings::DesignMismatch),tr(strings::ReferenceTool),tr(strings::Delete),
        tr(strings::Move),tr(strings::BlankAdd),tr(strings::ReferenceAdd),tr(strings::Undo),
        tr({L"取消",L"Cancel"}),tr({L"复制并完成",L"Copy & Finish"})];
    NSArray *icons = @[@"square.dashed",@"square.on.square",@"trash",@"arrow.up.and.down.and.arrow.left.and.right",
                       @"plus.square",@"plus.square.on.square",@"arrow.uturn.backward",@"xmark",@"checkmark"];
    palette = [Palette new];
    palette.wantsLayer = YES;
    palette.toolTip = tr({L"拖动工具栏",L"Drag toolbar"});
    palette.layer.backgroundColor = [NSColor colorWithWhite:0.98 alpha:0.97].CGColor;
    palette.layer.cornerRadius = 9;
    palette.layer.shadowOpacity = 0.18;
    palette.layer.shadowRadius = 6;
    palette.layer.shadowOffset = CGSizeMake(0,-2);
    tools = [NSMutableArray array];
    CGFloat x = 18;
    for (NSInteger i = 0; i < titles.count; ++i) {
        if (i == 6) {
            NSBox *line = [[NSBox alloc] initWithFrame:NSMakeRect(x+5,10,1,24)];
            line.boxType = NSBoxSeparator;
            [palette addSubview:line];
            x += 12;
        }
        SEL action = i < 6 ? @selector(choose:) : i == 6 ? @selector(undoBox:) :
                     i == 7 ? @selector(cancelEditor:) : @selector(copyImage:);
        NSButton *button = [NSButton buttonWithTitle:titles[i] target:self action:action];
        button.tag = i + 1;
        button.bordered = NO;
        button.imagePosition = NSImageOnly;
        button.image = [[NSImage imageWithSystemSymbolName:icons[i] accessibilityDescription:titles[i]]
            imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:17 weight:NSFontWeightMedium]];
        button.contentTintColor = rgb(0x191D22);

        [button setAccessibilityLabel:titles[i]];
        button.frame = NSMakeRect(x,5,34,34);
        button.wantsLayer = YES;
        button.layer.cornerRadius = 7;
        if (i < 6) {
            [button setButtonType:NSButtonTypeToggle];
            [tools addObject:button];
        } else if (i == 6) undo = button;
        else if (i == 8) finish = button;
        [palette addSubview:button];
        [button addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
            options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect
            owner:self userInfo:@{@"tag":@(button.tag)}]];
        x += 39;
    }
    undo.keyEquivalent = @"z";
    finish.keyEquivalent = @"\r";
    [palette setFrameSize:NSMakeSize(x+3,44)];
    [self addSubview:palette];
    [self placePalette];
    [self refresh];
}

- (void)paint {
    [image drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationCopy
             fraction:1 respectFlipped:YES hints:nil];
    if (!model) return;
    [NSGraphicsContext saveGraphicsState];
    NSRectClip(selection);
    labels.clear();
    for (const auto &a : model->annotations()) {
        NSColor *color = accent(*model, labels.size());
        [color set];
        NSRect box = NSMakeRect(a.box.left,a.box.top,a.box.width(),a.box.height());
        NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(box,1,1) xRadius:3 yRadius:3];
        path.lineWidth = 2;
        CGFloat dash[] = {5,3};
        if (isDashed(a.role)) [path setLineDash:dash count:2 phase:0];
        [path stroke];

        NSString *number = [NSString stringWithFormat:@"%d",a.number];
        NSString *title = text(roleLabel(a.role,model->annotationLanguage()));
        NSDictionary *attrs = @{NSFontAttributeName:[NSFont boldSystemFontOfSize:13],
                                NSForegroundColorAttributeName:NSColor.whiteColor};
        NSDictionary *body = @{NSFontAttributeName:[NSFont systemFontOfSize:12],
                               NSForegroundColorAttributeName:rgb(0xE5EBF5)};
        CGFloat badge = MAX(18,ceil([number sizeWithAttributes:attrs].width)+8);
        CGFloat width = MAX(1,MIN(420,NSWidth(selection)-14));
        NSString *note = text(a.note.c_str());
        NSInteger options = NSStringDrawingUsesLineFragmentOrigin;
        NSSize detail = [note boundingRectWithSize:NSMakeSize(width,CGFLOAT_MAX)
                                           options:options attributes:body].size;
        CGFloat header = badge + 6 + ceil([title sizeWithAttributes:attrs].width);
        NSRect label = NSMakeRect(a.box.left,0,MAX(header,ceil(detail.width))+14,
                                  28+(note.length ? ceil(detail.height)+4 : 0));
        label.origin.y = a.box.top-NSMinY(selection) >= label.size.height+4 ? a.box.top-label.size.height-4 : a.box.bottom+4;
        if (a.labelPosition) label.origin = NSMakePoint(a.labelPosition->x,a.labelPosition->y);
        if (dragging && moving == NSInteger(labels.size()))
            label = NSOffsetRect(label,current.x-start.x,current.y-start.y);
        label.origin.x = MAX(NSMinX(selection),MIN(label.origin.x,NSMaxX(selection)-label.size.width));
        label.origin.y = MAX(NSMinY(selection),MIN(label.origin.y,NSMaxY(selection)-label.size.height));
        labels.push_back(label);
        rounded(label,5,rgb(0x191F31));
        CGFloat x = NSMinX(label)+7, y = NSMinY(label)+5;
        rounded(NSMakeRect(x,y,badge,18),4,color);
        [number drawAtPoint:NSMakePoint(x+(badge-[number sizeWithAttributes:attrs].width)/2,y+1)
             withAttributes:attrs];
        [title drawAtPoint:NSMakePoint(x+badge+6,y) withAttributes:attrs];
        [note drawWithRect:NSMakeRect(x,y+21,width,ceil(detail.height)) options:options attributes:body];
    }
    [NSGraphicsContext restoreGraphicsState];
}

- (CGFloat)pixelScale {
    CGImageRef source = [image CGImageForProposedRect:nullptr context:nil hints:nil];
    return CGImageGetWidth(source)/image.size.width;
}

- (void)drawRect:(NSRect)dirty {
    [self paint];
    NSRect r = model ? selection : NSIntersectionRect(NSIntegralRect(rect(start,current)),self.bounds);
    NSBezierPath *shade = [NSBezierPath bezierPathWithRect:self.bounds];
    if (model || dragging) [shade appendBezierPathWithRect:r];
    shade.windingRule = NSWindingRuleEvenOdd;
    [[NSColor colorWithWhite:0 alpha:0.38] setFill];
    [shade fill];
    BOOL selecting = model || dragging;
    NSColor *blue = rgb(0x0066FF);
    if (selecting) {
        [blue setStroke];
        NSBezierPath *outline = [NSBezierPath bezierPathWithRect:r];
        outline.lineWidth = 1.5;
        [outline stroke];
        for (int edge : handles) {
            NSPoint p = handleCenter(r,edge);
            NSBezierPath *dot = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x-3.5,p.y-3.5,7,7)];
            [blue setFill];
            [dot fill];
            [NSColor.whiteColor setStroke];
            [dot stroke];
        }
    }
    NSString *tip = selecting ? [NSString stringWithFormat:@"%.0f  ×  %.0f",NSWidth(r)*self.pixelScale,NSHeight(r)*self.pixelScale]
        : tr({L"拖动框选截图区域     ·     Esc 取消",L"Drag to select an area     ·     Esc to cancel"});
    NSDictionary *attrs = @{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium],
                            NSForegroundColorAttributeName:rgb(0x191D22)};
    CGFloat w = ceil([tip sizeWithAttributes:attrs].width)+22;
    CGFloat x = selecting ? MIN(NSMinX(r),NSWidth(self.bounds)-w-6) : (NSWidth(self.bounds)-w)/2;
    CGFloat y = selecting ? NSMinY(r)-32 : 52;
    if (y < 4) y = NSMinY(r)+7;
    NSRect badge = NSMakeRect(x,y,w,26);
    if (!model || !NSIntersectsRect(badge,palette.frame)) {
        rounded(badge,4,rgb(0xF6F6F6));
        [tip drawAtPoint:NSMakePoint(x+11,y+5) withAttributes:attrs];
    }
    if (model && !noteField && !dragging) {
        NSString *hint = hovered ? hovered.title : nextStep;
        CGFloat width = ceil([hint sizeWithAttributes:attrs].width)+22;
        CGFloat left = MAX(6,MIN(NSMaxX(palette.frame)-width,NSWidth(self.bounds)-width-6));
        if (hovered) {
            NSRect button = [self convertRect:hovered.bounds fromView:hovered];
            left = MAX(6,MIN(NSMidX(button)-width/2,NSWidth(self.bounds)-width-6));
        }
        CGFloat top = NSMaxY(palette.frame)+6;
        if (top+26 > NSHeight(self.bounds) || NSMaxY(palette.frame) < NSMinY(selection)) top = NSMinY(palette.frame)-32;
        if (top < 0) top = NSMaxY(palette.frame)+6;
        NSRect help = NSMakeRect(left,top,width,26);
        if (top >= 0) {
            rounded(help,6,rgb(0xF6F6F6));
            [hint drawAtPoint:NSMakePoint(left+11,top+5) withAttributes:attrs];
        }
    }
    if (model && dragging && !resizing && moving < 0) {
        [blue setStroke];
        [NSBezierPath strokeRect:NSIntersectionRect(selection,rect(start,current))];
    }
}

- (NSBitmapImageRep *)render {
    CGFloat scale = self.pixelScale;
    NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nil pixelsWide:lround(NSWidth(selection)*scale) pixelsHigh:lround(NSHeight(selection)*scale)
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:0 bitsPerPixel:0];
    if (!bitmap) return nil;
    bitmap.size = selection.size;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext *context = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
    CGContextRef cg = context.CGContext;
    CGContextTranslateCTM(cg,-NSMinX(selection),NSMaxY(selection));
    CGContextScaleCTM(cg,1,-1);
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:YES];
    [self paint];
    [NSGraphicsContext restoreGraphicsState];
    return bitmap;
}
- (BOOL)writeToBoard:(NSPasteboard *)board {
    NSData *png = [[self render] representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (!png) return NO;
    [board clearContents];
    return [board setData:png forType:NSPasteboardTypePNG];
}
- (void)copyImage:(id)sender {
    [self endNote:YES];
    if (dragging || !model->canFinish()) return;
    if ([self writeToBoard:NSPasteboard.generalPasteboard]) [self.window close];
    else NSBeep();
}
@end

@interface App : NSObject <NSApplicationDelegate,NSWindowDelegate> {
    NSStatusItem *status;
    NSWindow *launcher;
    NSButton *startCapture;
    CaptureWindow *window;
    BOOL pending;
    EventHotKeyRef shortcut;
}
- (void)capture:(id)sender;
@end

static OSStatus hotkey(EventHandlerCallRef, EventRef, void *context) {
    [(__bridge App *)context capture:nil];
    return noErr;
}

@implementation App
- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    // Provide standard field-editor shortcuts in the note dialog.
    NSMenu *main = [NSMenu new];
    [main addItemWithTitle:@"TuZhu" action:nil keyEquivalent:@""];
    NSMenu *edit = [[NSMenu alloc] initWithTitle:tr({L"编辑",L"Edit"})];
    [main addItemWithTitle:edit.title action:nil keyEquivalent:@""].submenu = edit;
    [edit addItemWithTitle:tr({L"剪切",L"Cut"}) action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:tr({L"复制",L"Copy"}) action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:tr({L"粘贴",L"Paste"}) action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:tr({L"全选",L"Select All"}) action:@selector(selectAll:) keyEquivalent:@"a"];
    NSApp.mainMenu = main;
    status = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    status.button.image = [NSImage imageWithSystemSymbolName:@"viewfinder" accessibilityDescription:@"TuZhu"];
    EventTypeSpec type = {kEventClassKeyboard,kEventHotKeyPressed};
    if (InstallApplicationEventHandler(hotkey,1,&type,(__bridge void *)self,nullptr) == noErr)
        RegisterEventHotKey(kVK_ANSI_X,cmdKey|optionKey,{'TuZh',1},GetApplicationEventTarget(),0,&shortcut);
    launcher = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,360,210)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    launcher.releasedWhenClosed = NO;
    launcher.title = @"TuZhu";
    launcher.titleVisibility = NSWindowTitleHidden;
    launcher.titlebarAppearsTransparent = YES;
    launcher.movableByWindowBackground = YES;
    NSImageView *logo = [NSImageView imageViewWithImage:NSApp.applicationIconImage];
    logo.frame = NSMakeRect(26,132,58,58);
    [launcher.contentView addSubview:logo];
    NSTextField *name = [NSTextField labelWithString:@"图注  TuZhu"];
    name.font = [NSFont systemFontOfSize:21 weight:NSFontWeightBold];
    name.frame = NSMakeRect(96,161,244,28);
    [launcher.contentView addSubview:name];
    NSTextField *intro = [NSTextField labelWithString:tr({L"框选、标注，粘贴给 AI",L"Capture, annotate and paste into AI"})];
    intro.textColor = NSColor.secondaryLabelColor;
    intro.frame = NSMakeRect(96,138,256,20);
    [launcher.contentView addSubview:intro];
    NSTextField *keys = [NSTextField labelWithString:shortcut ?
        tr({L"随时按  ⌥ ⌘ X  截图",L"Capture anytime with  ⌥ ⌘ X"}) :
        tr({L"快捷键已被占用，可从菜单栏截图",L"Shortcut unavailable. Use the menu bar."})];
    keys.alignment = NSTextAlignmentCenter;
    keys.font = [NSFont systemFontOfSize:12];
    keys.textColor = NSColor.secondaryLabelColor;
    keys.frame = NSMakeRect(10,22,340,20);
    [launcher.contentView addSubview:keys];
    startCapture = [NSButton buttonWithTitle:@"" target:self action:@selector(capture:)];
    startCapture.controlSize = NSControlSizeLarge;
    startCapture.keyEquivalent = @"\r";
    startCapture.frame = NSMakeRect(26,58,308,48);
    [launcher.contentView addSubview:startCapture];
    [launcher center];
    [self rebuild];
    [launcher makeKeyAndOrderFront:nil];
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible {
    if (!pending && !app.modalWindow) [(window ?: launcher) makeKeyAndOrderFront:nil];
    return NO;
}
- (void)rebuild {
    NSMenu *menu = [NSMenu new];
    NSString *title = tr(strings::CaptureNow);
    if (shortcut) title = [title stringByAppendingString:@"    ⌥⌘X"];
    [menu addItemWithTitle:title action:@selector(capture:) keyEquivalent:@""].target = self;
    for (NSString *key in @[@"interface",@"annotations"]) {
        BOOL interface = [key isEqual:@"interface"];
        NSMenuItem *item = [menu addItemWithTitle:tr(interface ? strings::InterfaceLanguage :
            strings::AnnotationLanguage) action:nil keyEquivalent:@""];
        item.submenu = [NSMenu new];
        NSArray *names = @[interface ? tr({L"跟随系统",L"System"}) : tr({L"跟随界面",L"Interface"}),
                            @"简体中文",@"English"];
        for (NSInteger i = 0; i < 3; ++i) {
            NSMenuItem *choice = [item.submenu addItemWithTitle:names[i] action:@selector(change:) keyEquivalent:@""];
            choice.representedObject = key;
            choice.target = self;
            choice.tag = i;
            choice.state = [NSUserDefaults.standardUserDefaults integerForKey:key] == i ?
                NSControlStateValueOn : NSControlStateValueOff;
        }
    }
    [menu addItemWithTitle:tr(strings::Exit) action:@selector(terminate:) keyEquivalent:@"q"];
    status.menu = menu;
    NSApp.mainMenu.itemArray.firstObject.submenu = [menu copy];
    startCapture.title = tr(strings::CaptureNow);
    startCapture.bezelColor = rgb(0x574BD7);
    startCapture.image = [NSImage imageWithSystemSymbolName:@"viewfinder" accessibilityDescription:nil];
    startCapture.imagePosition = NSImageLeading;
}
- (void)change:(NSMenuItem *)item {
    [NSUserDefaults.standardUserDefaults setInteger:item.tag forKey:item.representedObject];
    [self rebuild];
}
- (void)windowWillClose:(NSNotification *)notification {
    window = nil;
}
- (void)show:(NSImage *)image screen:(NSScreen *)screen {
    pending = NO;
    [NSApp activate];
    if (!image) {
        NSAlert *alert = [NSAlert new];
        alert.messageText = tr({L"无法截图",L"Capture failed"});
        alert.informativeText = tr({L"请在系统设置的隐私与安全性中允许图注录制屏幕，然后重新启动图注。",
            L"Allow TuZhu to record the screen in System Settings → Privacy & Security, then restart TuZhu."});
        [alert runModal];
        [launcher makeKeyAndOrderFront:nil];
        return;
    }
    window = [[CaptureWindow alloc] initWithContentRect:screen.frame styleMask:NSWindowStyleMaskBorderless
                                               backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed = NO;
    window.delegate = self;
    window.hasShadow = NO;
    window.level = NSScreenSaverWindowLevel;
    window.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorMoveToActiveSpace;
    window.contentView = [[Canvas alloc] initWithImage:image];
    [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:window.contentView];
}
- (void)capture:(id)sender {
    if (pending || NSApp.modalWindow) return;
    if (window) { [NSApp activate]; [window makeKeyAndOrderFront:nil]; return; }
    [launcher orderOut:nil];
    pending = YES;
    NSScreen *screen = NSScreen.mainScreen;
    for (NSScreen *candidate in NSScreen.screens)
        if (NSMouseInRect(NSEvent.mouseLocation,candidate.frame,NO)) screen = candidate;
    CGDirectDisplayID displayID = [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    NSSize size = screen.frame.size;
    CGFloat scale = screen.backingScaleFactor;
    [SCShareableContent getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:YES
        completionHandler:^(SCShareableContent *content, NSError *error) {
        SCDisplay *display = nil;
        for (SCDisplay *candidate in content.displays)
            if (candidate.displayID == displayID) display = candidate;
        if (!display) {
            dispatch_async(dispatch_get_main_queue(), ^{ [self show:nil screen:screen]; });
            return;
        }
        SCContentFilter *filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]];
        SCStreamConfiguration *config = [SCStreamConfiguration new];
        config.width = size.width * scale;
        config.height = size.height * scale;
        config.showsCursor = NO;
        [SCScreenshotManager captureImageWithFilter:filter configuration:config
            completionHandler:^(CGImageRef frame, NSError *failure) {
            NSImage *shot = frame ? [[NSImage alloc] initWithCGImage:frame size:size] : nil;
            dispatch_async(dispatch_get_main_queue(), ^{ [self show:shot screen:screen]; });
        }];
    }];
}
@end

#ifdef TUZHU_TEST
#include "test.inc"
#else
int main(int argc, const char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        __attribute__((objc_precise_lifetime)) App *delegate = [App new];
        NSApp.delegate = delegate;
        [NSApp run];
    }
}
#endif

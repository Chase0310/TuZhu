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

@interface CaptureWindow : NSWindow
@end
@implementation CaptureWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == kVK_Escape) [self close];
    else [super keyDown:event];
}
@end

// Drag only the toolbar background. Canvas drags always draw annotations.
@interface EditorSurface : NSVisualEffectView
@end
@implementation EditorSurface
- (void)mouseDown:(NSEvent *)event { [self.window performWindowDragWithEvent:event]; }
@end

@interface Canvas : NSView {
    std::unique_ptr<Model> model;
    NSImage *image;
    NSPoint start, current;
    BOOL dragging;
    std::vector<NSRect> labels;
    NSInteger moving;
    NSTextField *hint;
    NSSegmentedControl *tools;
    NSButton *finish, *undo;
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
    hint.stringValue = text(model->hint());
    finish.enabled = model->canFinish();
    undo.enabled = model->canUndo();
    tools.selectedSegment = int(model->tool()) +
        (model->tool() == Tool::Add && model->addMode() == AddMode::Reference);
    self.needsDisplay = YES;
}

- (void)choose:(NSSegmentedControl *)sender {
    NSInteger index = sender.selectedSegment;
    bool ok = index < 4 ? model->selectTool(Tool(index))
                        : model->selectAddMode(index == 4 ? AddMode::Blank : AddMode::Reference);
    if (!ok) NSBeep();
    [self refresh];
}
- (void)cancelEditor:(id)sender { [self.window close]; }
- (void)undoBox:(id)sender {
    model->undo();
    [self refresh];
}
- (void)rightMouseDown:(NSEvent *)event {
    if (model) {
        model->endGroup();
        [self refresh];
    }
}
- (void)edit:(size_t)i {
    NSAlert *alert = [NSAlert new];
    alert.messageText = tr({L"编辑说明", L"Edit note"});
    NSTextField *field = [[NSTextField alloc] initWithFrame:NSMakeRect(0,0,360,26)];
    field.stringValue = text(model->noteFor(i).c_str());
    alert.accessoryView = field;
    alert.window.initialFirstResponder = field;
    [alert addButtonWithTitle:tr({L"确定", L"OK"})];
    [alert addButtonWithTitle:tr({L"取消", L"Cancel"})];
    if ([alert runModal] == NSAlertFirstButtonReturn) {
        NSData *data = [field.stringValue dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
        std::wstring note(data.length / sizeof(wchar_t), 0);
        [data getBytes:note.data() length:data.length];
        model->editNote(i, note);
    }
    [self refresh];
}

- (void)mouseDown:(NSEvent *)event {
    current = start = [self convertPoint:event.locationInWindow fromView:nil];
    moving = -1;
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
    if (model) [self autoscroll:event];
    self.needsDisplay = YES;
}
- (void)mouseUp:(NSEvent *)event {
    if (!dragging) return;
    dragging = NO;
    current = [self convertPoint:event.locationInWindow fromView:nil];
    NSRect r = NSIntersectionRect(NSIntegralRect(rect(start,current)), self.bounds);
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
        if (!result.accepted) NSBeep();
    }
    [self refresh];
}

// The canvas uses top-left points. Core Graphics crops in top-left pixels.
- (void)crop:(NSRect)r {
    CGImageRef source = [image CGImageForProposedRect:nullptr context:nil hints:nil];
    CGFloat scale = CGImageGetWidth(source) / image.size.width;
    CGImageRef part = CGImageCreateWithImageInRect(source,
        CGRectApplyAffineTransform(r, CGAffineTransformMakeScale(scale,scale)));
    if (!part) return;
    image = [[NSImage alloc] initWithCGImage:part size:r.size];
    CGImageRelease(part);
    model = std::make_unique<Model>(imglable::Size{int(r.size.width),int(r.size.height)},
                                    ui(), language(@"annotations",ui()));
    NSWindow *window = self.window;
    NSRect area = window.screen.visibleFrame;
    [window orderOut:nil];
    window.level = NSNormalWindowLevel;
    window.styleMask = NSWindowStyleMaskBorderless | NSWindowStyleMaskResizable;
    window.title = tr(strings::ScreenshotAnnotation);
    window.opaque = NO;
    window.backgroundColor = NSColor.clearColor;
    window.hasShadow = YES;
    EditorSurface *root = [EditorSurface new];
    root.material = NSVisualEffectMaterialHeaderView;
    root.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    root.wantsLayer = YES;
    root.layer.cornerRadius = 14;
    root.layer.masksToBounds = YES;
    NSView * __attribute__((objc_precise_lifetime)) canvas = self;
    window.contentView = root;
    self.frame = NSMakeRect(0,0,r.size.width,r.size.height);
    NSScrollView *scroll = [NSScrollView new];
    scroll.hasHorizontalScroller = scroll.hasVerticalScroller = YES;
    scroll.backgroundColor = NSColor.underPageBackgroundColor;
    scroll.documentView = canvas;
    NSArray *titles = @[tr(strings::DesignMismatch), tr(strings::ReferenceTool),
                        tr(strings::Delete), tr(strings::Move),
                        tr(strings::BlankAdd), tr(strings::ReferenceAdd)];
    tools = [NSSegmentedControl segmentedControlWithLabels:titles
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(choose:)];
    tools.segmentStyle = NSSegmentStyleRounded;
    tools.segmentDistribution = NSSegmentDistributionFillProportionally;
    CGFloat minimumWidth = MAX(540, ceil(tools.intrinsicContentSize.width) + 24);
    window.contentMinSize = NSMakeSize(minimumWidth,200);
    [window setContentSize:NSMakeSize(MAX(minimumWidth,MIN(MAX(640,r.size.width),area.size.width-40)),
                                      MIN(MAX(300,r.size.height+88),area.size.height-80))];
    [window setFrameOrigin:NSMakePoint(NSMidX(area)-window.frame.size.width/2,
                                       NSMidY(area)-window.frame.size.height/2)];
    undo = [NSButton buttonWithTitle:tr(strings::Undo) target:self action:@selector(undoBox:)];
    undo.keyEquivalent = @"z";
    finish = [NSButton buttonWithTitle:tr({L"复制并完成",L"Copy & Finish"}) target:self action:@selector(copyImage:)];
    finish.keyEquivalent = @"\r";
    NSButton *cancel = [NSButton buttonWithTitle:tr({L"取消",L"Cancel"}) target:self action:@selector(cancelEditor:)];
    NSStackView *bar = [NSStackView stackViewWithViews:@[undo,cancel,finish]];
    [bar setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    hint = [NSTextField labelWithString:@""];
    [hint setContentHuggingPriority:NSLayoutPriorityDefaultLow - 1
                     forOrientation:NSLayoutConstraintOrientationHorizontal];
    hint.font = [NSFont systemFontOfSize:12];
    hint.textColor = NSColor.secondaryLabelColor;
    hint.maximumNumberOfLines = 2;
    hint.lineBreakMode = NSLineBreakByWordWrapping;
    [hint setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                  forOrientation:NSLayoutConstraintOrientationHorizontal];
    for (NSView *v in @[tools,bar,hint,scroll]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [root addSubview:v];
    }
    [NSLayoutConstraint activateConstraints:@[
        [tools.topAnchor constraintEqualToAnchor:root.topAnchor constant:12],
        [tools.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:12],
        [tools.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-12],
        [bar.topAnchor constraintEqualToAnchor:tools.bottomAnchor constant:10],
        [bar.trailingAnchor constraintEqualToAnchor:tools.trailingAnchor],
        [hint.centerYAnchor constraintEqualToAnchor:bar.centerYAnchor],
        [hint.leadingAnchor constraintEqualToAnchor:tools.leadingAnchor constant:4],
        [hint.trailingAnchor constraintEqualToAnchor:bar.leadingAnchor constant:-12],
        [scroll.topAnchor constraintEqualToAnchor:bar.bottomAnchor constant:12],
        [scroll.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
        [scroll.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
        [scroll.bottomAnchor constraintEqualToAnchor:root.bottomAnchor]
    ]];
    [self refresh];
    [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:self];
    [window invalidateShadow];
}

- (void)paint {
    [image drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationCopy
             fraction:1 respectFlipped:YES hints:nil];
    if (!model) return;
    labels.clear();
    for (const auto &a : model->annotations()) {
        NSColor *color = [NSColor colorWithSRGBRed:0.82 green:0.12 blue:0.20 alpha:1];
        if (a.role == Role::Reference || a.role == Role::MoveSource)
            color = [NSColor colorWithSRGBRed:0.05 green:0.33 blue:0.77 alpha:1];
        [color set];
        NSRect box = NSMakeRect(a.box.left,a.box.top,a.box.width(),a.box.height());
        NSBezierPath *path = [NSBezierPath bezierPathWithRect:NSInsetRect(box,1,1)];
        path.lineWidth = 2;
        CGFloat dash[] = {5,3};
        if (isDashed(a.role)) [path setLineDash:dash count:2 phase:0];
        [path stroke];

        NSString *title = [NSString stringWithFormat:@"%d  %@",a.number,
                            text(roleLabel(a.role,model->annotationLanguage()))];
        if (!a.note.empty()) title = [title stringByAppendingFormat:@" · %@",text(a.note.c_str())];
        NSDictionary *attrs = @{NSFontAttributeName:[NSFont boldSystemFontOfSize:13],
                                NSForegroundColorAttributeName:NSColor.whiteColor};
        CGFloat width = MAX(1,MIN(420,image.size.width-10));
        NSInteger options = NSStringDrawingUsesLineFragmentOrigin;
        NSRect measured = [title boundingRectWithSize:NSMakeSize(width,CGFLOAT_MAX)
                                              options:options attributes:attrs];
        NSRect label = NSMakeRect(a.box.left,0,ceil(measured.size.width)+10,ceil(measured.size.height)+6);
        label.origin.y = a.box.top >= label.size.height ? a.box.top-label.size.height : a.box.bottom;
        if (a.labelPosition) label.origin = NSMakePoint(a.labelPosition->x,a.labelPosition->y);
        if (dragging && moving == NSInteger(labels.size()))
            label = NSOffsetRect(label,current.x-start.x,current.y-start.y);
        label.origin.x = MAX(0,MIN(label.origin.x,image.size.width-label.size.width));
        label.origin.y = MAX(0,MIN(label.origin.y,image.size.height-label.size.height));
        labels.push_back(label);
        [color setFill];
        [[NSBezierPath bezierPathWithRoundedRect:label xRadius:4 yRadius:4] fill];
        [title drawWithRect:NSInsetRect(label,5,3) options:options attributes:attrs];
    }
}

- (void)drawRect:(NSRect)dirty {
    [self paint];
    NSRect r = rect(start,current);
    if (!model) {
        NSBezierPath *shade = [NSBezierPath bezierPathWithRect:self.bounds];
        if (dragging) [shade appendBezierPathWithRect:r];
        shade.windingRule = NSWindingRuleEvenOdd;
        [[NSColor colorWithWhite:0 alpha:0.38] setFill];
        [shade fill];
        if (!dragging) {
            [tr({L"拖动选择截图区域 · Esc 取消",L"Drag to capture · Esc to cancel"})
                drawAtPoint:NSMakePoint(30,50) withAttributes:@{
                    NSFontAttributeName:[NSFont boldSystemFontOfSize:18],
                    NSForegroundColorAttributeName:NSColor.whiteColor,
                    NSBackgroundColorAttributeName:NSColor.blackColor}];
        }
    }
    if (dragging && moving < 0) {
        [NSColor.systemBlueColor setStroke];
        [NSBezierPath strokeRect:r];
    }
}

- (NSBitmapImageRep *)render {
    CGImageRef source = [image CGImageForProposedRect:nullptr context:nil hints:nil];
    NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:nil pixelsWide:CGImageGetWidth(source) pixelsHigh:CGImageGetHeight(source)
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:0 bitsPerPixel:0];
    if (!bitmap) return nil;
    bitmap.size = image.size;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext *context = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
    CGContextRef cg = context.CGContext;
    CGContextTranslateCTM(cg,0,image.size.height);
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
    launcher = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,340,130)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    launcher.releasedWhenClosed = NO;
    launcher.title = @"TuZhu";
    startCapture = [NSButton buttonWithTitle:@"" target:self action:@selector(capture:)];
    startCapture.controlSize = NSControlSizeLarge;
    startCapture.keyEquivalent = @"\r";
    startCapture.frame = NSMakeRect(44,44,252,42);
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
    startCapture.title = title;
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

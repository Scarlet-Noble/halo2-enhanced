/* port/macos/app/options.m: the options window that launch.sh opens before the game (Contents/MacOS/options).

       options FILE                 shows the window; status 0: play, 1: the player quit
       options FILE --draw PICTURE  writes a picture of the window (PNG) and shows nothing, for tests

   FILE is options.txt, a NAME=VALUE on each line. Only the lines of the settings in this window are changed, and only
   when the player presses Play. The preset "OG Xbox" is kept by launch.sh, which then leaves out every setting that
   would make the game differ from the console's. */
#import <Cocoa/Cocoa.h>

#define PRESET @"HALO2_PORT_PRESET"
#define PICTURE @"HALO2_PORT_PICTURE"
#define FRAME_RATE @"HALO2_PORT_FRAME_RATE"
#define DETAIL @"HALO2_PORT_SPLIT_SCREEN_DETAIL"
#define SHADOWS @"HALO2_PORT_STENCIL_SHADOWS"
#define LIGHTS @"HALO2_PORT_MUZZLE_LIGHT"
#define DISTANCE @"HALO2_PORT_DRAW_DISTANCE"
/* what the box for a longer draw distance stands for */
#define FAR_DISTANCE @"4"
#define LEAN @"HALO2_PORT_LEAN"
#define RIFLE @"HALO2_PORT_RIFLE"
/* the earlier Master Chiefs, whose packs port/tools/chief_models.py makes into the folder "models" of the saves */
#define CHIEF @"HALO2_PORT_CHIEF"
#define CHIEF_FOLDER @"HALO2_PORT_DRIVE_M"
/* a setting of the console's own, so every preset leaves it to the player */
#define WIDESCREEN @"HALO2_PORT_WIDESCREEN"
#define FULL_SCREEN @"HALO2_PORT_WINDOW_FULLSCREEN"
#define ASK @"HALO2_PORT_ASK_OPTIONS"
#define FOV_SLIDER @"HALO2_PORT_FOV_SLIDER"
#define GUN @"HALO2_PORT_GUN_FIELD_OF_VIEW"

enum preset { XBOX, SHARPER, CUSTOM };
static NSString *const preset_names[] = {@"xbox", @"sharper", @"custom"};
/* the values of the two lists, in their order. The first is the console's, for which the file has no line */
static NSString *const pictures[] = {nil, @"1080", @"1440", @"2160"};
static NSString *const rates[] = {nil, @"60", @"120"};
static NSString *const chiefs[] = {nil, @"markv", @"2003"};
static NSString *const guns[] = {nil, @"60", @"80", @"90", @"same"};
#define COUNT(list) ((NSInteger)(sizeof(list) / sizeof(*(list))))
/* what "Sharper" chooses */
#define SHARPER_PICTURE 2
#define SHARPER_RATE 1
/* 120 a second */
#define FASTEST_RATE 2

/* the name a line of the file sets, or nil for a remark or an empty line */
static NSString *name_of(NSString *line)
{
    NSRange equals = [line rangeOfString:@"="];
    if ([line hasPrefix:@"#"] || equals.location == NSNotFound)
        return nil;
    return [line substringToIndex:equals.location];
}

/* the value of NAME, or nil. The last line of a name counts, as in launch.sh */
static NSString *value_of(NSArray<NSString *> *lines, NSString *name)
{
    NSString *value = nil;
    for (NSString *line in lines)
        if ([name_of(line) isEqual:name])
            value = [[line substringFromIndex:name.length + 1]
                stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    return value;
}

/* gives NAME the value VALUE; with nil its lines go */
static void set_value(NSMutableArray<NSString *> *lines, NSString *name, NSString *value)
{
    for (NSUInteger i = lines.count; i-- > 0;)
        if ([name_of(lines[i]) isEqual:name])
            [lines removeObjectAtIndex:i];
    if (value)
        [lines addObject:[NSString stringWithFormat:@"%@=%@", name, value]];
}

/* where VALUE stands in LIST; 0, the console's, when it is not there */
static NSInteger place_of(NSString *value, NSString *const *list, NSInteger count)
{
    for (NSInteger i = 1; i < count; ++i)
        if ([list[i] isEqual:value])
            return i;
    return 0;
}

@interface Options : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(copy) NSString *file;
@property NSMutableArray<NSString *> *lines;
@property NSWindow *window;
@property NSSegmentedControl *preset;
@property NSPopUpButton *picture, *rate;
@property NSButton *detail, *shadows, *lights, *distance, *widescreen, *fullScreen, *ask;
@property NSTextField *note;
@property NSButton *fov, *lean, *rifle;
@property NSPopUpButton *chief, *gun;
@end

@implementation Options

- (void)read
{
    NSString *text = [NSString stringWithContentsOfFile:self.file encoding:NSUTF8StringEncoding error:NULL] ?: @"";
    text = [text stringByReplacingOccurrencesOfString:@"\r" withString:@""];
    self.lines = [[text componentsSeparatedByString:@"\n"] mutableCopy];
    while ([self.lines.lastObject isEqual:@""])
        [self.lines removeLastObject];

    [self.picture selectItemAtIndex:place_of(value_of(self.lines, PICTURE), pictures, COUNT(pictures))];
    [self.rate selectItemAtIndex:place_of(value_of(self.lines, FRAME_RATE), rates, COUNT(rates))];
    self.detail.state = [value_of(self.lines, DETAIL) isEqual:@"1"];
    self.shadows.state = [value_of(self.lines, SHADOWS) isEqual:@"1"];
    self.lights.state = [value_of(self.lines, LIGHTS) isEqual:@"1"];
    self.distance.state = value_of(self.lines, DISTANCE).intValue > 1;
    self.lean.state = [value_of(self.lines, LEAN) isEqual:@"1"];
    self.rifle.state = [value_of(self.lines, RIFLE) isEqual:@"single"];
    NSInteger chief = place_of(value_of(self.lines, CHIEF), chiefs, COUNT(chiefs));
    for (NSInteger i = 1; i < COUNT(chiefs); ++i)
        [self.chief itemAtIndex:i].enabled = [self hasPack:i];
    [self.chief selectItemAtIndex:chief && [self hasPack:chief] ? chief : 0];
    self.widescreen.state = [value_of(self.lines, WIDESCREEN) isEqual:@"1"];
    self.fullScreen.state = [value_of(self.lines, FULL_SCREEN) isEqual:@"1"];
    self.ask.state = ![value_of(self.lines, ASK) isEqual:@"0"];
    self.fov.state = ![value_of(self.lines, FOV_SLIDER) isEqual:@"0"];
    [self.gun selectItemAtIndex:place_of(value_of(self.lines, GUN), guns, COUNT(guns))];
    if ([value_of(self.lines, PRESET) isEqual:preset_names[XBOX]])
        [self choose:XBOX];
    else
        [self choiceChanged:nil];
}

- (BOOL)write
{
    enum preset chosen = (enum preset)self.preset.selectedSegment;
    set_value(self.lines, PRESET, preset_names[chosen]);
    set_value(self.lines, PICTURE, pictures[self.picture.indexOfSelectedItem]);
    set_value(self.lines, FRAME_RATE, rates[self.rate.indexOfSelectedItem]);
    set_value(self.lines, DETAIL, self.detail.state ? @"1" : nil);
    set_value(self.lines, SHADOWS, self.shadows.state ? @"1" : nil);
    set_value(self.lines, LIGHTS, self.lights.state ? @"1" : nil);
    set_value(self.lines, LEAN, self.lean.state ? @"1" : nil);
    set_value(self.lines, RIFLE, self.rifle.state ? @"single" : nil);
    /* (without any pack there is nothing to choose, and a line written by hand stays) */
    if ([self hasPack:1] || [self hasPack:2])
        set_value(self.lines, CHIEF, chiefs[self.chief.indexOfSelectedItem]);
    /* (a number the player wrote in the file by hand stays) */
    if (self.distance.state != (value_of(self.lines, DISTANCE).intValue > 1))
        set_value(self.lines, DISTANCE, self.distance.state ? FAR_DISTANCE : nil);
    /* (a number written in the file by hand stays) */
    if (self.gun.indexOfSelectedItem != place_of(value_of(self.lines, GUN), guns, COUNT(guns)))
        set_value(self.lines, GUN, guns[self.gun.indexOfSelectedItem]);
    set_value(self.lines, WIDESCREEN, self.widescreen.state ? @"1" : nil);
    set_value(self.lines, FULL_SCREEN, self.fullScreen.state ? @"1" : nil);
    set_value(self.lines, ASK, self.ask.state ? nil : @"0");
    /* (with "OG Xbox" there is no row whatever the file says, so the player's choice is kept for later) */
    if (chosen != XBOX)
        set_value(self.lines, FOV_SLIDER, self.fov.state ? nil : @"0");
    NSString *text = [[self.lines componentsJoinedByString:@"\n"] stringByAppendingString:@"\n"];
    NSError *error = nil;
    if ([text writeToFile:self.file atomically:YES encoding:NSUTF8StringEncoding error:&error])
        return YES;
    [[NSAlert alertWithError:error] runModal];
    return NO;
}

/* sets the choices to what a preset stands for */
- (void)choose:(enum preset)preset
{
    if (preset != CUSTOM) {
        [self.picture selectItemAtIndex:preset == SHARPER ? SHARPER_PICTURE : 0];
        [self.rate selectItemAtIndex:preset == SHARPER ? SHARPER_RATE : 0];
        self.detail.state = NSControlStateValueOff;
        self.shadows.state = NSControlStateValueOff;
        self.lights.state = NSControlStateValueOff;
        self.distance.state = NSControlStateValueOff;
        self.lean.state = NSControlStateValueOff;
        self.rifle.state = NSControlStateValueOff;
        [self.chief selectItemAtIndex:0];
        self.fov.state = NSControlStateValueOff;
        [self.gun selectItemAtIndex:0];
    }
    self.preset.selectedSegment = preset;
    self.note.stringValue = preset == XBOX
        ? @"The game as the Xbox showed it: its picture, its 30 frames a second, its exact shading."
        : self.rate.indexOfSelectedItem == FASTEST_RATE && NSScreen.mainScreen.maximumFramesPerSecond < 120
        ? @"This display shows fewer than 120 frames a second, so the game will run at 60."
        : self.rate.indexOfSelectedItem == FASTEST_RATE
        ? @"120 frames a second needs a fast Mac. If it stutters, choose a smaller picture or 60. "
          @"The menus stay at 60, and network games at 30."
        : self.picture.indexOfSelectedItem
        ? @"A larger picture has smoother edges. It is shaded in a faster way, so it can differ slightly from the Xbox. "
          @"The game's rules and speed stay the same."
        : @"The game's rules and speed stay the same. Network games run at 30 frames a second.";
}

- (void)presetChanged:(id)sender
{
    [self choose:(enum preset)self.preset.selectedSegment];
}

/* a choice was made by hand, or read from the file (SENDER is nil): shows which preset that is, if any */
- (void)choiceChanged:(id)sender
{
    NSInteger picture = self.picture.indexOfSelectedItem, rate = self.rate.indexOfSelectedItem;
    BOOL plain = !self.detail.state && !self.shadows.state && !self.lights.state && !self.distance.state  && !self.fov.state && !self.lean.state && !self.rifle.state && !self.chief.indexOfSelectedItem && !self.gun.indexOfSelectedItem;
    if (plain && !picture && !rate)
        [self choose:XBOX];
    else if (plain && picture == SHARPER_PICTURE && rate == SHARPER_RATE)
        [self choose:SHARPER];
    else
        [self choose:CUSTOM];
}

- (BOOL)hasPack:(NSInteger)chief
{
    NSString *folder = value_of(self.lines, CHIEF_FOLDER)
        ?: [self.file.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"saves/models"];
    NSString *pack = [NSString stringWithFormat:@"chief%@.h2lm", chiefs[chief]];
    return [NSFileManager.defaultManager fileExistsAtPath:[folder stringByAppendingPathComponent:pack]];
}

- (void)play:(id)sender
{
    if ([self write])
        exit(0);
}

- (void)quit:(id)sender
{
    exit(1);
}

- (void)windowWillClose:(NSNotification *)notification
{
    exit(1);
}

- (NSPopUpButton *)list:(NSArray<NSString *> *)titles
{
    NSPopUpButton *list = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [list addItemsWithTitles:titles];
    list.target = self;
    list.action = @selector(choiceChanged:);
    return list;
}

- (void)build
{
    self.preset = [NSSegmentedControl segmentedControlWithLabels:@[ @"OG Xbox", @"Sharper", @"Custom" ]
                                                    trackingMode:NSSegmentSwitchTrackingSelectOne
                                                          target:self
                                                          action:@selector(presetChanged:)];
    self.picture = [self list:@[ @"Xbox (640 × 480)", @"1080p (1440 × 1080)", @"1440p (1920 × 1440)", @"4K (2880 × 2160)" ]];
    self.rate = [self list:@[ @"Xbox (30 a second)", @"60 a second", @"120 a second" ]];
    self.detail = [NSButton checkboxWithTitle:@"Full detail in split screen" target:self action:@selector(choiceChanged:)];
    self.shadows = [NSButton checkboxWithTitle:@"Stencil shadows: sharp, and on characters too"
                                        target:self
                                        action:@selector(choiceChanged:)];
    self.lights = [NSButton checkboxWithTitle:@"Gunfire and plasma light up more around them"
                                       target:self
                                       action:@selector(choiceChanged:)];
    self.distance = [NSButton checkboxWithTitle:@"See objects and their shadows from further away"
                                         target:self
                                         action:@selector(choiceChanged:)];
    self.widescreen = [NSButton checkboxWithTitle:@"Widescreen, 16:9 (the Xbox had this setting too)" target:nil action:nil];
    self.fullScreen = [NSButton checkboxWithTitle:@"Start in full screen" target:nil action:nil];
    self.ask = [NSButton checkboxWithTitle:@"Show this window before the game" target:nil action:nil];
    self.fov = [NSButton checkboxWithTitle:@"FOV slider, in the campaign's pause menu" target:self
                                    action:@selector(choiceChanged:)];
    self.gun = [self list:@[ @"70, as on the Xbox", @"60 (larger)", @"80 (smaller)", @"90 (smallest)", @"The same as the view" ]];
    self.gun.toolTip = @"How the gun and arms are drawn, whatever the field of view of the world.";
    self.lean = [NSButton checkboxWithTitle:@"Lean round corners with D-pad left and right"
                                     target:self
                                     action:@selector(choiceChanged:)];
    self.rifle = [NSButton checkboxWithTitle:@"Single-shot battle rifle, in the campaign"
                                      target:self
                                      action:@selector(choiceChanged:)];
    self.chief = [self list:@[ @"The finished game's", @"Mark V (2003 build)", @"Mark VI (E3 demo)" ]];
    self.chief.autoenablesItems = NO;
    self.chief.toolTip = @"The earlier ones are made from your own E3 demo and 2003 build: see chief_models.py, "
                         @"in the app's Resources.";
    self.note = [NSTextField wrappingLabelWithString:@""];
    self.note.textColor = NSColor.secondaryLabelColor;
    self.note.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];

    NSButton *play = [NSButton buttonWithTitle:@"Play" target:self action:@selector(play:)];
    play.keyEquivalent = @"\r";
    NSButton *quit = [NSButton buttonWithTitle:@"Quit" target:self action:@selector(quit:)];
    quit.keyEquivalent = @"\033";
    NSStackView *buttons = [NSStackView stackViewWithViews:@[ quit, play ]];

    NSView *none = NSGridCell.emptyContentView;
    NSGridView *grid = [NSGridView gridViewWithViews:@[
        @[ [NSTextField labelWithString:@"Preset:"], self.preset ],
        @[ [NSTextField labelWithString:@"Picture:"], self.picture ],
        @[ [NSTextField labelWithString:@"Frames:"], self.rate ],
        @[ [NSTextField labelWithString:@"Master Chief:"], self.chief ],
        @[ none, self.detail ],
        @[ none, self.shadows ],
        @[ none, self.lights ],
        @[ none, self.distance ],
        @[ none, self.fov ],
        @[ [NSTextField labelWithString:@"Gun FOV:"], self.gun ],
        @[ none, self.lean ],
        @[ none, self.rifle ],
        @[ none, self.note ],
        @[ none, self.widescreen ],
        @[ none, self.fullScreen ],
        @[ none, self.ask ],
        @[ none, buttons ],
    ]];
    grid.rowSpacing = 12;
    grid.columnSpacing = 10;
    grid.rowAlignment = NSGridRowAlignmentFirstBaseline;
    [grid columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;
    [grid cellForView:buttons].xPlacement = NSGridCellPlacementTrailing;
    grid.translatesAutoresizingMaskIntoConstraints = NO;

    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 440, 330)
                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                backing:NSBackingStoreBuffered
                                                  defer:YES];
    self.window.title = @"Halo 2 Enhanced";
    self.window.releasedWhenClosed = NO;
    NSView *content = self.window.contentView;
    [content addSubview:grid];
    [NSLayoutConstraint activateConstraints:@[
        [grid.topAnchor constraintEqualToAnchor:content.topAnchor constant:20],
        [grid.bottomAnchor constraintEqualToAnchor:content.bottomAnchor constant:-20],
        [grid.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:24],
        [grid.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-24],
        [self.note.widthAnchor constraintEqualToConstant:310],
        /* (room for the longest note, so that the window keeps its size) */
        [self.note.heightAnchor constraintEqualToConstant:44],
    ]];
    [self.window setContentSize:content.fittingSize];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification
{
    [self.window center];
    self.window.delegate = self;
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)draw:(NSString *)path
{
    NSView *content = self.window.contentView;
    [content layoutSubtreeIfNeeded];
    NSBitmapImageRep *picture = [content bitmapImageRepForCachingDisplayInRect:content.bounds];
    /* (the background is the window's and not the view's) */
    [NSApp.effectiveAppearance performAsCurrentDrawingAppearance:^{
      NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:picture];
      [NSColor.windowBackgroundColor setFill];
      NSRectFill(content.bounds);
    }];
    [content cacheDisplayInRect:content.bounds toBitmapImageRep:picture];
    return [[picture representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
}

@end

int main(int argc, char **argv)
{
    @autoreleasepool {
        BOOL draws = argc == 4 && !strcmp(argv[2], "--draw");
        if (argc != 2 && !draws) {
            fprintf(stderr, "options: options FILE [--draw PICTURE]\n");
            return 2;
        }
        [NSApplication sharedApplication];
        Options *options = [Options new];
        options.file = @(argv[1]);
        [options build];
        [options read];
        if (draws)
            return [options draw:@(argv[3])] ? 0 : 1;
        NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
        NSApp.delegate = options;
        [NSApp run];
    }
    return 1;
}

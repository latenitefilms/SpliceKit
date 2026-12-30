// Included by the standalone native bridge harness. Model effective ranges,
// object identity and selection independently of action dispatch.
static NSURL *timelineMedia;
static NSSet *fixtureClipMarkers(id clip);
@interface FixtureAnchoredClip : TestClip
@property double left, length, trim;
@property BOOL retimed, reversed;
@property BOOL selectedEffectsOff, allColorCorrectionOff;
@property (copy) NSString *missingMetadata;
@property (copy) NSArray *anchoredItems;
@property (copy) NSURL *fileURL, *originalMediaURL;
@end
@implementation FixtureAnchoredClip
- (BOOL)respondsToSelector:(SEL)selector {
    return ![self.missingMetadata isEqual:NSStringFromSelector(selector)] && [super respondsToSelector:selector];
}
- (BOOL)isReversed { return self.reversed; }
- (NSInteger)anchoredLane { return 0; }
- (id)media { return self; }
- (id)originalMediaRep { return self; }
- (BOOL)hasArtisticRetime { return self.retimed; }
- (CMTimeRange)mediaRange { return CMTimeRangeMake(CMTimeMake(100, 1), CMTimeMake(60, 1)); }
- (CMTimeRange)clippedRange {
    // Whole ticks, like the effective range, so fractional blades are not truncated.
    return CMTimeRangeMake(CMTimeMake(llround((100 + self.trim) * 24000), 24000), CMTimeMake(llround(self.length * 24000), 24000));
}
// A clip's own time starts at its trimmed media timecode, not at zero.
- (CMTime)localOffset { return CMTimeMake(llround((100 + self.trim - self.left) * 24000), 24000); }
- (CMTimeRange)containerToLocalTimeRange:(CMTimeRange)range container:(id)primary {
    if (!primary || self.invalidTime) return kCMTimeRangeInvalid;
    return CMTimeRangeMake(CMTimeAdd(range.start, [self localOffset]), range.duration);
}
- (NSSet *)markerAnchoredItems { return fixtureClipMarkers(self); }
@end

static FixtureAnchoredClip *piece(double left, double length, double trim) {
    FixtureAnchoredClip *clip = [FixtureAnchoredClip new];
    clip.left = left;
    clip.length = length;
    clip.trim = trim;
    clip.anchoredItems = @[];
    clip.fileURL = timelineMedia;
    return clip;
}

@interface FFAnchoredTimeMarker : NSObject
@end
@implementation FFAnchoredTimeMarker
@end

@interface FixtureMarker : FFAnchoredTimeMarker
@property (strong) id anchoredObject;
@property (copy) NSString *displayName;
@property CMTimeRange local;
@property BOOL todo, chapter, completed;
@end
@implementation FixtureMarker
- (CMTimeRange)clippedRangeInContainerSpace:(id)primary {
    return CMTimeRangeMake(CMTimeSubtract(self.local.start, [self.anchoredObject localOffset]), self.local.duration);
}
@end

// The marker's primary storyline time, as Final Cut Pro would draw it.
static double markerSeconds(FixtureMarker *marker) {
    return CMTimeGetSeconds([marker clippedRangeInContainerSpace:timeline].start);
}

@interface FixtureTimeline : TestTimeline
@property BOOL ignoreSeek, clamp, switchProject, ignoreBlade, ignoreSelection, delayMarker, nilBaseline, ignoreRename, misplaceMarker, failAction, refuseQuietly, rollBack;
@property NSUInteger openActions, undoSteps;
@property (strong) id module;
@property (strong) NSMutableArray *dialogs;
@property (strong) id hovered;
@property NSUInteger reads, ignoreDeleteNumber, audioTracks, loseMarkerReceiptOnCall, mismatchSplit, expireSplit;
@property (strong) SKTimelineRequest *bladeRequest;
@property int32_t fps;
@property NSInteger changeCount;
@property BOOL ignoreCopy, ignorePaste, ignoreRestore, replaceOnSelect;
@property BOOL ignoreBypass, changeBypassSelection;
@property NSUInteger skimmingChanges;
@property (strong) id library;
@property (copy) NSString *mediaIdentifier;
@property (strong) FixtureAnchoredClip *copied;
@property (strong) NSMutableArray *deletions;
@property (copy) NSString *missing;
@property (strong) id otherSequence;
@property (strong) NSMutableArray *splits;
@end
@implementation FixtureTimeline
- (BOOL)respondsToSelector:(SEL)selector {
    return ![self.missing isEqual:NSStringFromSelector(selector)] && [super respondsToSelector:selector];
}
- (void)setSelectedItems:(NSArray *)items {
    if (self.ignoreRestore && self.blades && items.firstObject == self.clips.lastObject) return;
    [super setSelectedItems:items];
}
- (void)pasteSomeAttributes:(id)sender { CHECK(NSThread.isMainThread); [self.dialogs addObject:@"pasteSomeAttributes:"]; }
- (void)removeAttributes:(id)sender { CHECK(NSThread.isMainThread); [self.dialogs addObject:@"removeAttributes:"]; }
- (NSArray *)selectedItems:(BOOL)unused includeItemBeforePlayheadIfLast:(BOOL)include { return self.selectedItems; }
- (id)timelineModule { return self.module ?: self; }
- (id)sequence { return self.otherSequence ?: self; }
- (CMTime)duration { return CMTimeMake(60, 1); }
- (NSArray *)tracksWithMediaType:(NSString *)type { return self.audioTracks == 1 ? @[@1] : @[@1, @2]; }
- (NSArray *)types { return @[@"com.apple.flexo.proFFPasteboardUTI"]; }
- (void)copy:(id)sender {
    if (self.ignoreCopy) return;
    self.copied = self.selectedItems.firstObject;
    self.changeCount++;
}
- (void)paste:(id)sender {
    if (self.ignorePaste) return;
    CHECK(self.copied && !self.selectedItems.count);
    double t = SpliceKit_secondsFromTime(self.playhead);
    NSMutableArray *clips = [self.clips mutableCopy];
    NSUInteger index = 0;
    for (FixtureAnchoredClip *c in clips) {
        if (c.left < t) ++index;
        else c.left += self.copied.length;
    }
    [clips insertObject:piece(t, self.copied.length, self.copied.trim) atIndex:index];
    self.clips = clips;
}
- (void)delete:(id)sender {
    FixtureAnchoredClip *c = self.selectedItems.firstObject;
    CHECK(self.selectedItems.count == 1 && c && c.trim != 20);
    [self.deletions addObject:@[@(c.left), @(c.left + c.length)]];
    if (self.ignoreDeleteNumber == self.deletions.count) return;
    NSMutableArray *clips = [self.clips mutableCopy];
    [clips removeObjectIdenticalTo:c];
    for (FixtureAnchoredClip *other in clips) if (other.left > c.left) other.left -= c.length;
    self.clips = clips;
    self.selectedItems = @[];
}
- (SpliceKit_CMTime)frameDuration { return (SpliceKit_CMTime){1, self.fps ?: 24, 1, 0}; }
- (void)setPlayheadTime:(SpliceKit_CMTime)time {
    if (self.ignoreSeek) return;
    if (self.clamp) time.value--;
    [super setPlayheadTime:time];
    if (self.switchProject) self.otherSequence = [NSObject new];
}
- (SpliceKit_CMTimeRange)effectiveRangeOfObject:(TestClip *)item {
    FixtureAnchoredClip *c = (id)item;
    int32_t rate = self.fps ?: 24;
    return (SpliceKit_CMTimeRange){{llround(c.left * rate), rate, 1, 0}, {llround(c.length * 24000), 24000, 1, 0}};
}
- (void)blade:(id)sender {
    self.blades++;
    if (self.ignoreBlade) return;
    double t = SpliceKit_secondsFromTime(self.playhead);
    FixtureAnchoredClip *c = self.selectedItems.firstObject;
    CHECK(self.selectedItems.count == 1 && c.left < t && t < c.left + c.length);
    NSMutableArray *clips = [self.clips mutableCopy];
    FixtureAnchoredClip *right = piece(t, c.left + c.length - t, c.trim + t - c.left);
    right.fileURL = c.fileURL;
    right.originalMediaURL = c.originalMediaURL;
    [clips insertObject:right atIndex:[clips indexOfObjectIdenticalTo:c] + 1];
    c.length = t - c.left;
    self.clips = clips;
    [self.splits addObject:@(t)];
    if (self.mismatchSplit == self.blades || self.expireSplit == self.blades) {
        NSDictionary *pending = self.bladeRequest.progress;
        CHECK([pending[@"uncertainIndices"] isEqual:@[@(self.blades - 1)]]);
        CHECK([pending[@"verifiedChanges"] count] == self.blades - 1);
        CHECK([pending[@"attemptedChange"][@"stage"] isEqual:@"split"]);
        if (self.expireSplit) self.bladeRequest.deadline = 0;
        else {
            FixtureAnchoredClip *sibling = self.clips.lastObject;
            sibling.trim += 1;
        }
    }
}
- (void)selectClipAtPlayhead:(id)sender {
    if (self.ignoreSelection) return;
    if (self.replaceOnSelect) CHECK([@"changed" writeToURL:timelineMedia atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    if (self.hovered) {
        self.selectedItems = @[self.hovered];
        return;
    }
    double t = SpliceKit_secondsFromTime(self.playhead);
    for (FixtureAnchoredClip *c in self.clips)
        if (t >= c.left && t < c.left + c.length) self.selectedItems = @[c];
}
- (BOOL)performActionWithName:(NSString *)name error:(NSError **)error usingBlock:(void (^)(id))block {
    NSArray *before = [self.markers copy];
    self.openActions++;
    block(self);
    self.openActions--;
    if (self.rollBack) [self.markers setArray:before];
    self.undoSteps++;
    if (self.failAction && error) *error = [NSError errorWithDomain:@"fixture" code:1 userInfo:nil];
    return !self.failAction && !self.refuseQuietly;
}
- (BOOL)actionAddMarkerToAnchoredObject:(id)target isToDo:(BOOL)todo isChapter:(BOOL)chapter
                              withRange:(SpliceKit_CMTimeRange)range error:(NSError **)error {
    if (!self.openActions) self.undoSteps++;
    [self.targets addObject:target];
    FixtureMarker *m = [FixtureMarker new];
    m.anchoredObject = target;
    m.todo = todo;
    m.chapter = chapter;
    m.local = CMTimeRangeMake(CMTimeMake(range.start.value + (self.misplaceMarker ? range.start.timescale : 0),
        range.start.timescale), CMTimeMake(range.duration.value, range.duration.timescale));
    if (!self.delayMarker) [self.markers insertObject:m atIndex:0];
    if (self.loseMarkerReceiptOnCall == self.targets.count)
        [NSException raise:@"fixture" format:@"marker acknowledgement lost"];
    self.lastRange = range;
    return YES;
}
- (void)actionChangeMarkerDisplayName:(NSString *)name marker:(id)marker error:(NSError **)error {
    if (!self.openActions) self.undoSteps++;
    self.renamed = marker;
    if (!self.ignoreRename) [marker setDisplayName:name];
}
- (void)actionMarkMarkerAsCompleted:(BOOL)completed marker:(id)marker error:(NSError **)error {
    [marker setCompleted:completed];
}
- (void)actionChangeMarkerTypeToChapter:(id)marker error:(NSError **)error { [marker setChapter:YES]; }
- (void)actionRemoveMarker:(id)marker error:(NSError **)error { [self.markers removeObjectIdenticalTo:marker]; }
@end

// The other fixtures use one object as both timeline module and sequence. In
// Final Cut Pro only the sequence has the marker commands.
@interface FixtureModule : NSObject
@property (weak) FixtureTimeline *host;
@end
@implementation FixtureModule
- (id)sequence { return self.host; }
- (SpliceKit_CMTime)playheadTime { return self.host.playhead; }
- (NSArray *)selectedItems { return self.host.selectedItems; }
@end

static NSSet *fixtureClipMarkers(id clip) {
    FixtureTimeline *host = (id)timeline;
    if (host.nilBaseline && host.reads++ == 0) return (id)NSNull.null;
    return [NSSet setWithArray:[host.markers filteredArrayUsingPredicate:
        [NSPredicate predicateWithFormat:@"anchoredObject == %@", clip]]];
}

@interface FixtureEdit : SpliceKitEditSession @end
@implementation FixtureEdit
- (AVAsset *)assetForPath:(NSString *)path { return (id)self.timeline; }
- (NSPasteboard *)pasteboardForMove { return (id)self.timeline; }
@end

static FixtureTimeline *editFixture(void) {
    FixtureTimeline *host = [FixtureTimeline new];
    timeline = host;
    host.clips = @[piece(0, 12, 0), piece(12, 3, 20)];
    host.selectedItems = @[host.clips.lastObject];
    host.playhead = (SpliceKit_CMTime){3, 1, 1, 0};
    host.targets = [NSMutableArray array];
    host.dialogs = [NSMutableArray array];
    host.markers = [NSMutableArray array];
    host.splits = [NSMutableArray array];
    host.deletions = [NSMutableArray array];
    host.audioTracks = 1;
    return host;
}

static void checkTranscriptEdits(void) {
    CHECK(SpliceKit_handleTranscriptDeleteWords(@{@"count":@1})[@"error"]);
    CHECK(SpliceKit_handleTranscriptMoveWords(@{@"startIndex":@1, @"count":@1, @"destIndex":@0.5})[@"error"]);
    for (id invalid in @[@"all", @YES, NSNull.null, @(-1), @(NAN)])
        CHECK(SpliceKit_handleTranscriptDeleteSilences(@{@"minDuration":invalid})[@"error"]);
    NSArray *pauses = @[@{@"start":@2, @"end":@3}, @{@"start":@8, @"end":@10},
                        @{@"start":@8, @"end":@9}];
    FixtureTimeline *host = editFixture();
    id protected = host.clips.firstObject, prior = host.clips.lastObject;
    NSDictionary *removed = [[FixtureEdit capture] removePauses:pauses];
    CHECK([removed[@"status"] isEqual:@"ok"] && [removed[@"timeRemoved"] isEqual:@3]);
    CHECK([host.splits isEqual:@[@10,@8,@3,@2]] && [host.deletions isEqual:@[@[@8,@10],@[@2,@3]]]);
    CHECK(host.clips.firstObject == protected && [(FixtureAnchoredClip *)protected length] == 2);
    CHECK(host.selectedItems.firstObject == prior && [(FixtureAnchoredClip *)prior left] == 9);
    CHECK(SKEditRippleTime(0.5, removed[@"removed"]) == 0.5);
    CHECK(SKEditRippleTime(4, removed[@"removed"]) == 3 && SKEditRippleTime(11, removed[@"removed"]) == 8);
    host = editFixture();
    host.ignoreDeleteNumber = 2;
    removed = [[FixtureEdit capture] removePauses:pauses];
    CHECK([removed[@"status"] isEqual:@"partial"] && [removed[@"deletedCount"] isEqual:@1]);
    CHECK(SKEditRippleTime(4, removed[@"removed"]) == 4 && SKEditRippleTime(11, removed[@"removed"]) == 9);
    host = editFixture();
    host.ignoreDeleteNumber = 1;
    CHECK([[[FixtureEdit capture] removePauses:pauses][@"deletedCount"] isEqual:@0] && host.deletions.count == 1);
    for (NSString *missing in @[@"delete:", @"blade:", @"selectClipAtPlayhead:", @"setPlayheadTime:"]) {
        host = editFixture();
        host.missing = missing;
        CHECK([[[FixtureEdit capture] removePauses:pauses][@"status"] isEqual:@"error"]);
        CHECK(!host.blades && !host.deletions.count);
    }
    for (NSString *mode in @[@"ignoreSeek", @"ignoreBlade", @"ignoreSelection", @"switchProject"]) {
        host = editFixture();
        [host setValue:@YES forKey:mode];
        prior = host.clips.lastObject;
        CHECK([[[FixtureEdit capture] removePauses:pauses][@"deletedCount"] isEqual:@0]);
        CHECK(!host.deletions.count && host.selectedItems.firstObject == prior);
    }
    host = editFixture();
    FixtureEdit *stale = [FixtureEdit capture];
    [(FixtureAnchoredClip *)host.clips.firstObject setTrim:1];
    CHECK([stale editFrom:2 to:3 moveTo:nil] && !host.blades);
    host = editFixture();
    host.audioTracks = 2;
    CHECK([[FixtureEdit capture] editFrom:2 to:3 moveTo:nil] && !host.blades);
    host = editFixture();
    [(FixtureAnchoredClip *)host.clips.firstObject setRetimed:YES];
    CHECK([[FixtureEdit capture] editFrom:2 to:3 moveTo:nil] && !host.blades);
    host = editFixture();
    [(FixtureAnchoredClip *)host.clips.firstObject setReversed:YES];
    CHECK([[FixtureEdit capture] editFrom:2 to:3 moveTo:nil] && !host.blades);
    for (NSString *metadata in @[@"anchoredLane", @"hasArtisticRetime", @"mediaRange", @"clippedRange"]) {
        host = editFixture();
        [(FixtureAnchoredClip *)host.clips.firstObject setMissingMetadata:metadata];
        CHECK([[FixtureEdit capture] editFrom:2 to:3 moveTo:nil] && !host.blades);
    }
    host = editFixture();
    [(FixtureAnchoredClip *)host.clips.firstObject setAnchoredItems:@[[NSObject new]]];
    CHECK([[FixtureEdit capture] editFrom:2 to:3 moveTo:nil] && !host.blades);
    for (NSString *mode in @[@"ignoreCopy", @"ignorePaste"]) {
        host = editFixture();
        [host setValue:@YES forKey:mode];
        CHECK([[FixtureEdit capture] editFrom:2 to:3 moveTo:@8] && !host.deletions.count);
        CHECK([(FixtureAnchoredClip *)host.clips.lastObject left] == 12);
    }
    host = editFixture();
    FixtureEdit *move = [FixtureEdit capture];
    CHECK(![move editFrom:2 to:3 moveTo:@8] && host.deletions.count == 1);
    CHECK([[move rowAt:7][@"source"][@"trim"] isEqual:@2] && [(FixtureAnchoredClip *)host.clips.lastObject left] == 12);
    puts("PASS original descending intervals, protected dialogue, selection, source, partial ripple and move checks");
    host = editFixture();
    NSMutableArray *longStory = [NSMutableArray array];
    for (NSUInteger i = 0; i < 501; i++) [longStory addObject:piece(i, 1, 0)];
    host.clips = longStory;
    FixtureEdit *longEdit = [FixtureEdit capture];
    CHECK(longEdit.rows.count == 501 && [longEdit matches]);
    [longStory.lastObject setFileURL:nil];
    CHECK(![longEdit matches] && ![[FixtureEdit capture].rows.lastObject[@"source"][@"linear"] boolValue]);
    puts("PASS analysis and revision check include item 501 and offline media");
}

static void checkSceneEdits(void) {
    CHECK(0.20 > SpliceKit_sceneThreshold(@{@"threshold":@0}));
    CHECK(0.20 < SpliceKit_sceneThreshold(@{}) && SpliceKit_sceneThreshold(@{@"threshold":@1}) == 1);
    for (id invalid in @[@YES, @(-0.1), @1.01, @(NAN), @"0"]) {
        CHECK(SpliceKit_detectScenes(@{@"threshold":invalid}, nil)[@"error"]);
    }
    FixtureTimeline *host = editFixture();
    FixtureAnchoredClip *title = piece(0, 5, 0);
    title.fileURL = nil;
    host.clips = @[title, piece(5, 10, 10)];
    host.selectedItems = @[];
    FixtureEdit *edit = [FixtureEdit capture];
    NSDictionary *row = SpliceKit_sceneTarget(edit, nil);
    CHECK(!SpliceKit_sceneTarget(edit, @"/Test/Other.mov"));
    CHECK(row == SpliceKit_sceneTarget(edit, timelineMedia.path));
    NSArray *changes = @[@{@"time":@9, @"score":@1}, @{@"time":@12, @"score":@1}, @{@"time":@20, @"score":@1}];
    NSArray *revision = edit.sourceRevision;
    host.otherSequence = [NSObject new];
    CHECK(SpliceKit_applyScenes(edit, revision, row, changes, @"blade")[@"error"] && !host.blades);
    host.otherSequence = nil;
    [(FixtureAnchoredClip *)host.clips.lastObject setTrim:11];
    CHECK(SpliceKit_applyScenes(edit, revision, row, changes, @"markers")[@"error"] && !host.targets.count);
    [(FixtureAnchoredClip *)host.clips.lastObject setTrim:10];
    NSDictionary *excluded = SpliceKit_applyScenes(edit, revision, row, @[changes[0], changes[2]], @"markers");
    CHECK([excluded[@"detectedCount"] isEqual:@2] && [excluded[@"excludedCount"] isEqual:@2] &&
          [excluded[@"applied"] isEqual:@0] && !host.targets.count);
    NSDictionary *marked = SpliceKit_applyScenes(edit, revision, row, changes, @"markers");
    CHECK([marked[@"applied"] isEqual:@1] && host.targets.firstObject == host.clips.lastObject);
    CHECK(markerSeconds(host.markers.firstObject) == 7);
    NSDictionary *cut = SpliceKit_applyScenes(edit, revision, row, changes, @"blade");
    CHECK([cut[@"applied"] isEqual:@1] && [cut[@"excludedCount"] isEqual:@2] && [host.splits isEqual:@[@7]]);
    CHECK(!SpliceKit_sceneTarget(edit, timelineMedia.path));
    host = editFixture();
    host.clips = @[piece(3600, 6, 0)];
    host.playhead = (SpliceKit_CMTime){3601, 1, 1, 0};
    host.selectedItems = @[];
    NSDictionary *position = SpliceKit_handlePlaybackGetPosition(@{});
    CHECK([position[@"startSeconds"] isEqual:@3600] && [position[@"endSeconds"] isEqual:@3606]);
    NSString *handle = position[@"sequenceHandle"];
    CHECK(handle && [position[@"frameRate"] isEqual:@24]);
    CHECK(SpliceKit_handleBladeAtTimes(@{@"times":@[@2], @"expectedSequenceHandle":handle,
                                         @"expectedFrameRate":@25})[@"error"] && !host.blades);
    NSDictionary *markers = SpliceKit_handleBatchAddMarkers(@{@"markers":@[@{@"time":@2}]});
    NSDictionary *relative = SpliceKit_handleBladeAtTimes(@{@"times":@[@2], @"expectedSequenceHandle":handle,
                                                           @"expectedFrameRate":@24});
    CHECK([markers[@"markers"][0][@"timelineTime"] isEqual:@3602] && [host.splits isEqual:@[@3602]]);
    CHECK([relative[@"cuts"][0][@"time"] isEqual:@2] && [relative[@"cuts"][0][@"timelineTime"] isEqual:@3602]);
    CHECK([SpliceKit_repeatOnTimeline([FixtureEdit capture], @"blade", 4)[@"status"] isEqual:@"ok"]);
    CHECK([host.splits isEqual:@[@3602, @3604]]);
    host = editFixture();
    host.clips = @[piece(3600, 6, 0)];
    host.selectedItems = @[];
    CHECK(SpliceKit_handleBladeAtTimes(@{@"times":@[@2], @"expectedSequenceHandle":handle,
                                         @"expectedFrameRate":@24})[@"error"] && !host.blades);
    edit = [FixtureEdit capture];
    CHECK([SpliceKit_applyScenes(edit, edit.sourceRevision, edit.rows.firstObject, @[@{@"time":@2, @"score":@1}],
                                @"blade")[@"applied"] isEqual:@1] && [host.splits isEqual:@[@3602]]);
    for (NSString *event in @[@"project", @"layout", @"rate", @"expired", @"ok"]) {
        for (NSNumber *time in @[@2, @2.5]) {
            host = editFixture();
            host.clips = @[piece(3600, 6, 0)];
            host.selectedItems = @[];
            NSDictionary *capture = SpliceKit_handleRequest(@{@"method":@"timeline.captureBladeTarget"})[@"result"];
            CHECK([capture[@"startSeconds"] isEqual:@3600] && [capture[@"endSeconds"] isEqual:@3606]);
            CHECK([capture[@"frameRate"] isEqual:@24] && [capture[@"status"] isEqual:@"ok"]);
            NSDictionary *params = @{@"times":@[time], @"expectedSequenceHandle":capture[@"sequenceHandle"],
                @"expectedFrameRate":capture[@"frameRate"], @"expectedRevision":capture[@"revision"]};
            if ([event isEqual:@"project"]) host.otherSequence = [NSObject new];
            if ([event isEqual:@"layout"]) host.clips = @[piece(3600, 6, 1)];
            if ([event isEqual:@"rate"]) host.fps = 25;
            if ([event isEqual:@"expired"]) [SKBladeTargets() removeObjectForKey:capture[@"revision"]];
            BOOL ok = [event isEqual:@"ok"];
            CHECK([SpliceKit_handleBladeAtTimes(params)[@"status"] isEqual:@"ok"] == ok);
            CHECK(SpliceKit_handleBladeAtTimes(params)[@"error"] && host.blades == (ok ? 1 : 0));
            if (ok) CHECK([host.splits isEqual:@[@(3600 + time.doubleValue)]]);
        }
    }
    puts("PASS source, trim, threshold zero, excluded scenes, nonzero origin and guarded offsets");
}

// First clip, later clip and a trimmed clip, with the project at 0 and at 01:00:00:00.
static void checkMarkerPlacement(void) {
    for (NSNumber *origin in @[@0, @3600]) {
        double start = origin.doubleValue;
        FixtureTimeline *host = editFixture();
        host.clips = @[piece(start, 6, 0), piece(start + 6, 6, 0), piece(start + 12, 6, 20)];
        FixtureModule *module = [FixtureModule new];
        module.host = host;
        host.module = module;
        NSArray *markers = @[@{@"time":@1, @"name":@"one"}, @{@"time":@7, @"name":@"two", @"kind":@"todo"},
                             @{@"time":@13, @"name":@"three", @"kind":@"chapter"}];
        NSDictionary *result = SpliceKit_handleBatchAddMarkers(@{@"markers":markers});
        CHECK([result[@"status"] isEqual:@"ok"] && [result[@"applied"] isEqual:@3] && host.undoSteps == 3);
        for (NSUInteger i = 0; i < 3; i++) {
            FixtureMarker *marker = host.markers[2 - i];
            CHECK(marker.anchoredObject == host.clips[i] && [marker.displayName isEqual:markers[i][@"name"]]);
            CHECK(markerSeconds(marker) == start + [markers[i][@"time"] doubleValue]);
            CHECK(marker.todo == (i == 1) && marker.chapter == (i == 2));
        }
        host.playhead = (SpliceKit_CMTime){(int64_t)start + 14, 1, 1, 0};
        CHECK([SpliceKit_handleTimelineAction(@{@"action":@"addTodoMarker"})[@"status"] isEqual:@"ok"]);
        FixtureMarker *todo = host.markers.firstObject;
        CHECK(todo.todo && todo.anchoredObject == host.clips.lastObject && markerSeconds(todo) == start + 14);
        NSString *handle = SpliceKit_storeHandle(todo);
        // A clip must never reach these commands, whether selected or passed.
        for (NSString *name in @[@"changeMarkerType", @"changeMarkerName", @"markMarkerCompleted", @"removeMarker"]) {
            NSUInteger steps = host.undoSteps;
            for (NSString *target in @[@"", SpliceKit_storeHandle(host.clips[0]), @"obj_missing"]) {
                NSMutableDictionary *params = [@{@"action":name, @"name":@"clip", @"type":@"chapter"} mutableCopy];
                if (target.length) params[@"marker"] = target;
                CHECK([SpliceKit_handleDirectTimelineAction(params)[@"error"] containsString:@"marker"]);
            }
            CHECK(host.undoSteps == steps && host.markers.count == 4);
        }
        for (NSDictionary *step in @[@{@"action":@"changeMarkerName", @"name":@"renamed"},
                                     @{@"action":@"markMarkerCompleted", @"completed":@YES},
                                     @{@"action":@"changeMarkerType", @"type":@"chapter"}, @{@"action":@"removeMarker"}]) {
            NSMutableDictionary *params = [step mutableCopy];
            params[@"marker"] = handle;
            CHECK([SpliceKit_handleDirectTimelineAction(params)[@"status"] isEqual:@"ok"]);
        }
        CHECK([todo.displayName isEqual:@"renamed"] && todo.completed && todo.chapter && host.markers.count == 3);

        host.misplaceMarker = YES;
        result = SpliceKit_handleBatchAddMarkers(@{@"markers":@[@{@"time":@2}]});
        CHECK([result[@"status"] isEqual:@"partial"] && [result[@"lastError"] containsString:@"landed at"]);
        CHECK([SpliceKit_handleTimelineAction(@{@"action":@"addTodoMarker"})[@"error"] containsString:@"landed at"]);
        host.misplaceMarker = NO;
        host.failAction = YES;
        CHECK([SpliceKit_handleBatchAddMarkers(@{@"markers":@[@{@"time":@2}]})[@"status"] isEqual:@"partial"]);
        host.failAction = NO;
        // Refused with no reason given, with the marker left behind or taken back out.
        host.refuseQuietly = YES;
        for (NSNumber *rollBack in @[@NO, @YES]) {
            BOOL gone = host.rollBack = rollBack.boolValue;
            NSUInteger count = host.markers.count;
            result = SpliceKit_handleBatchAddMarkers(@{@"markers":@[@{@"time":@2, @"name":@"refused"}, @{@"time":@3}]});
            CHECK([result[@"status"] isEqual:gone ? @"error" : @"partial"]);
            CHECK([result[@"applied"] isEqual:gone ? @0 : @1] && host.markers.count == count + (gone ? 0 : 1));
            CHECK([result[@"markers"] count] == 1 && [result[@"markers"][0][@"success"] boolValue] == !gone);
            CHECK([result[@"lastError"] containsString:@"did not confirm"]);
            CHECK([SpliceKit_handleTimelineAction(@{@"action":@"addTodoMarker"})[@"error"] containsString:@"did not confirm"]);
        }
        host.refuseQuietly = host.rollBack = NO;
        NSUInteger added = host.targets.count;
        [host.clips.firstObject setInvalidTime:YES];
        CHECK([SpliceKit_handleBatchAddMarkers(@{@"markers":@[@{@"time":@2}]})[@"status"] isEqual:@"error"]);
        CHECK(host.targets.count == added);
    }
    puts("PASS markers land in clip time, keep their names, undo once and report a misplaced or unconvertible time");
}

// The handler must return while the action is still inside its modal loop.
// Like a modal command: the action returns only after its dialog closes.
@interface FixtureDialogWindow : NSWindow
@property (strong) NSWindow *fixtureDialog;
@property BOOL closed, finished;
@end
@implementation FixtureDialogWindow
- (NSWindow *)attachedSheet { return self.fixtureDialog; }
- (void)openDialog:(id)sender {
    self.fixtureDialog = [NSWindow new];
    self.fixtureDialog.title = @"Fixture Dialog";
    for (int i = 0; i < 200 && !self.closed; i++) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
    self.fixtureDialog = nil;
    self.finished = YES;
}
@end

static void checkMenuDialog(void) {
    NSApplication *app = NSApplication.sharedApplication;
    NSMenu *previous = app.mainMenu, *main = [NSMenu new], *edit = [[NSMenu alloc] initWithTitle:@"Edit"];
    FixtureDialogWindow *window = [[FixtureDialogWindow alloc] initWithContentRect:NSMakeRect(0, 0, 10, 10)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed = NO;
    edit.autoenablesItems = NO;
    [edit addItemWithTitle:@"Fixture…" action:@selector(openDialog:) keyEquivalent:@""].target = window;
    [main addItemWithTitle:@"Edit" action:nil keyEquivalent:@""].submenu = edit;
    app.mainMenu = main;
    __block NSDictionary *result = nil;
    __block BOOL finishedFirst = NO;
    useMainQueue = YES;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
        NSDictionary *reply = SpliceKit_handleMenuExecute(@{@"menuPath":@[@"Edit", @"Fixture…"]});
        CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopDefaultMode, ^{
            finishedFirst = window.finished;
            result = reply;
            window.closed = YES;
        });
        CFRunLoopWakeUp(CFRunLoopGetMain());
    });
    for (int i = 0; i < 300 && !(result && window.finished); i++) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
    CHECK([result[@"dialog"] isEqual:@"open"] && [result[@"dialogTitle"] isEqual:@"Fixture Dialog"] && !finishedFirst);
    useMainQueue = NO;
    app.mainMenu = previous;
    [window close];
    puts("PASS a menu command that opens a dialog replies while the dialog is open");
}

static void checkAttributeDialogs(void) {
    for (NSArray *names in @[@[@"pasteAttributes", @"pasteSomeAttributes:"], @[@"removeAttributes", @"removeAttributes:"]]) {
        for (NSString *missing in @[@"", names[1]]) {
            FixtureTimeline *host = editFixture();
            host.missing = missing;
            __block NSDictionary *result = nil;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
                NSDictionary *reply = SpliceKit_handleTimelineAction(@{@"action":names[0]});
                CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopDefaultMode, ^{ result = reply; });
                CFRunLoopWakeUp(CFRunLoopGetMain());
            });
            for (int i = 0; i < 100 && !result; i++) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
            CHECK(result && !result[@"error"] == !missing.length);
            CHECK([host.dialogs isEqual:missing.length ? @[] : @[names[1]]]);
        }
    }
    puts("PASS paste and remove attributes use Final Cut Pro's commands on the main run loop and report refusal");
}

static void checkSelectedClips(void) {
    FixtureTimeline *host = editFixture();
    NSDictionary *(^selected)(void) = ^{ return SpliceKit_handleRequest(@{@"method":@"timeline.getSelectedClips"})[@"result"]; };
    CHECK([selected()[@"selectedCount"] isEqual:@1] && [selected()[@"items"][0][@"index"] isEqual:@1]);
    host.selectedItems = @[];
    CHECK([selected()[@"selectedCount"] isEqual:@0] && [selected()[@"items"] isEqual:@[]]);
    // A connected clip is not in the storyline and a marker is not a clip.
    FixtureAnchoredClip *title = piece(1, 2, 0);
    host.selectedItems = @[title, [FFAnchoredTimeMarker new], host.clips.lastObject];
    NSArray *items = selected()[@"items"];
    CHECK(items.count == 2 && [items[0][@"index"] isEqual:@(host.clips.count - 1)] && !items[1][@"index"]);
    CHECK(SpliceKit_resolveHandle(items[1][@"handle"]) == title && [items[1][@"selected"] isEqual:@YES]);
    // Connected clips come back in timeline order, whatever order they were selected in.
    NSArray *titles = @[piece(1, 1, 0), piece(4, 1, 0), piece(6, 1, 0), piece(9, 1, 0)];
    for (NSArray *order in @[@[@2, @0, @3, @1], @[@3, @2, @1, @0]]) {
        NSMutableArray *chosen = [NSMutableArray arrayWithObject:host.clips.lastObject];
        for (NSNumber *i in order) [chosen insertObject:titles[i.unsignedIntegerValue] atIndex:0];
        host.selectedItems = chosen;
        items = selected()[@"items"];
        CHECK(items.count == 5 && items[0][@"index"]);
        for (NSUInteger i = 0; i < 4; i++) CHECK(SpliceKit_resolveHandle(items[i + 1][@"handle"]) == titles[i]);
    }
    // Far past any page size, with every handle still valid.
    NSMutableArray *many = [NSMutableArray array];
    for (NSUInteger i = 0; i < 10050; i++) [many addObject:piece(i, 1, 0)];
    host.clips = many;
    host.selectedItems = @[many.firstObject, many.lastObject];
    items = selected()[@"items"];
    CHECK(items.count == 2 && [items[1][@"index"] isEqual:@10049]);
    CHECK(SpliceKit_resolveHandle(items[0][@"handle"]) == many.firstObject);
    host.missing = @"selectedItems:includeItemBeforePlayheadIfLast:";
    CHECK(!selected() && SpliceKit_handleRequest(@{@"method":@"timeline.getSelectedClips"})[@"error"]);
    puts("PASS selected clips include connected clips, in timeline order, and the end of a long storyline");
}

// The pointer rests over another storyline clip, then over a connected clip.
static void checkHoveredSelection(void) {
    for (NSNumber *connected in @[@NO, @YES]) {
        FixtureTimeline *host = editFixture();
        host.hovered = connected.boolValue ? piece(0, 12, 0) : host.clips.lastObject;
        CHECK([SpliceKit_handleTimelineAction(@{@"action":@"selectClipAtPlayhead"})[@"status"] isEqual:@"ok"]);
        CHECK([host.selectedItems isEqual:@[host.clips.firstObject]]);
        host.ignoreSelection = YES;
        host.selectedItems = @[host.clips.lastObject];
        CHECK(SpliceKit_handleTimelineAction(@{@"action":@"selectClipAtPlayhead"})[@"error"]);
        CHECK([host.selectedItems isEqual:@[host.clips.lastObject]]);
    }
    puts("PASS select at playhead ignores the clip under the pointer and still reports a refused selection");
}

static void checkTimedEdits(void) {
    checkAttributeDialogs();
    checkMenuDialog();
    checkHoveredSelection();
    checkSelectedClips();
    checkTranscriptEdits();
    checkSceneEdits();
    FixtureTimeline *host = editFixture();
    host.clips = @[piece(3600, 3, 0), piece(3603, 3, 3)];
    FixtureMarker *old = [FixtureMarker new];
    old.displayName = @"protected";
    old.anchoredObject = host.clips.lastObject;
    [host.markers addObject:old];
    NSArray *markers = @[@{@"time":@3, @"name":@"incoming"}, @{@"time":@6}, @{@"time":@0}];
    NSDictionary *result = SpliceKit_handleBatchAddMarkers(@{@"markers":markers});
    CHECK([result[@"applied"] isEqual:@1] && [host.targets isEqual:@[host.clips.lastObject]]);
    CHECK(markerSeconds(host.markers.firstObject) == 3603);
    CHECK(SpliceKit_secondsFromTime(host.lastRange.start) == 103 && host.lastRange.duration.value == 1);
    CHECK(host.renamed == host.markers.firstObject && [old.displayName isEqual:@"protected"]);
    CHECK([result[@"status"] isEqual:@"partial"] && [result[@"completedIndices"] isEqual:@[@0]]);
    CHECK([result[@"failedIndex"] isEqual:@1] && [result[@"skippedIndices"] isEqual:@[@2]]);
    for (NSString *mode in @[@"nilBaseline", @"delayMarker", @"ignoreRename"]) {
        host = editFixture();
        [host setValue:@YES forKey:mode];
        old.anchoredObject = host.clips.firstObject;
        [host.markers addObject:old];
        result = SpliceKit_handleBatchAddMarkers(@{@"markers":markers});
        CHECK([result[@"status"] isEqual:@"partial"] && result[@"markers"][0][@"warning"]);
        CHECK([result[@"completedIndices"] count] == 0 && [result[@"applied"] isEqual:@1]);
        CHECK(host.renamed != old && [old.displayName isEqual:@"protected"]);
    }
    puts("PASS incoming marker, project offset, nil and delayed lists, ignored rename and partial indices");
    checkMarkerPlacement();

    host = editFixture();
    for (id bad in @[NSNull.null, @"no", @YES, @(-1), @(NAN), @(DBL_MAX)]) {
        NSArray *batch = @[@{@"time":@1}, @{@"time":bad}];
        CHECK(SpliceKit_handleBatchAddMarkers(@{@"markers":batch})[@"error"]);
        CHECK(SpliceKit_handleBladeAtTimes(@{@"times":@[@1, bad]})[@"error"]);
    }
    CHECK(SpliceKit_handleSetRange(@{@"startSeconds":@3, @"endSeconds":@2})[@"error"]);
    CHECK(!host.seeks && !host.blades && !host.targets.count);

    NSArray *batch = @[@{@"type":@"seek", @"seconds":@2}, @{@"action":@"blade"}];
    for (NSString *mode in @[@"refuseSeek", @"ignoreSeek", @"clamp", @"switchProject", @"ignoreBlade"]) {
        host = editFixture();
        [host setValue:@YES forKey:mode];
        NSDictionary *cut = SpliceKit_handleBladeAtTimes(@{@"times":@[@8, @2]});
        CHECK([cut[@"applied"] isEqual:@0] && cut[@"cuts"][0][@"error"]);
        CHECK([cut[@"failedIndex"] isEqual:@1] && [cut[@"skippedIndices"] isEqual:@[@0]]);
        CHECK([cut[@"status"] isEqual:(host.ignoreBlade ? @"partial" : @"error")] && host.clips.count == 2);
        CHECK([cut[@"attemptedIndices"] isEqual:(host.ignoreBlade ? @[@1] : @[])]);
        CHECK(host.blades == (host.ignoreBlade ? 1 : 0));
        host = editFixture();
        [host setValue:@YES forKey:mode];
        NSDictionary *stopped = SpliceKit_handleBatchActions(@{@"actions":batch});
        CHECK(stopped[@"lastError"] && !stopped[@"error"] && ![stopped[@"status"] isEqual:@"ok"] && host.clips.count == 2);
    }
    for (NSString *failure in @[@"mismatchSplit", @"expireSplit"]) {
        for (NSUInteger split = 1; split <= 2; ++split) {
            host = editFixture();
            [host setValue:@(split) forKey:failure];
            host.bladeRequest = [SKTimelineRequest new];
            NSDictionary *report = SKBladeForEdit(@{@"times":@[@2,@4,@6]}, nil, host.bladeRequest);
            CHECK([report[@"status"] isEqual:@"partial"] && host.blades == split && host.clips.count == 2 + split);
            CHECK([report[@"applied"] isEqual:@(split - 1)] && [report[@"verifiedChanges"] count] == split - 1);
            CHECK([report[@"attemptedChange"][@"stage"] isEqual:@"split"] && [report[@"uncertain"] boolValue]);
            CHECK([report[@"completedIndices"] isEqual:(split == 1 ? @[] : @[@0])]);
            CHECK([report[@"attemptedIndices"] isEqual:(split == 1 ? @[@0] : @[@0,@1])]);
            CHECK([report[@"uncertainIndices"] isEqual:@[@(split - 1)]] && [report[@"failedIndex"] isEqual:@(split - 1)]);
            CHECK([report[@"skippedIndices"] isEqual:(split == 1 ? @[@1,@2] : @[@2])]);
        }
    }
    host = editFixture();
    timeoutMain = YES;
    CHECK(SpliceKit_handleBladeAtTimes(@{@"times":@[@2]})[@"error"]);
    timeoutMain = NO;
    deferredMain();
    deferredMain = nil;
    CHECK(!host.blades);
    CHECK([SpliceKit_handleBatchActions(@{@"actions":batch})[@"executed"] isEqual:@2]);
    CHECK(host.blades == 1 && host.playhead.value == 48 && host.clips.count == 3);
    CHECK(host.selectedItems.firstObject == host.clips.lastObject);
    NSDictionary *cuts = SpliceKit_handleBladeAtTimes(@{@"times":@[@14,@8,@15]});
    CHECK([cuts[@"completedIndices"] isEqual:@[@1,@0]] && [cuts[@"failedIndex"] isEqual:@2]);
    host = editFixture();
    host.ignoreRestore = YES;
    NSDictionary *warning = SpliceKit_handleBladeAtTimes(@{@"times":@[@2, @4]});
    CHECK([warning[@"status"] isEqual:@"partial"] && [warning[@"applied"] isEqual:@1]);
    CHECK(warning[@"cuts"][0][@"warning"] && [warning[@"skippedIndices"] isEqual:@[@1]]);
    host = editFixture();
    host.ignoreSeek = YES;
    NSDictionary *repeat = SpliceKit_repeatOnTimeline([FixtureEdit capture], @"blade", 4);
    CHECK([repeat[@"status"] isEqual:@"error"] && host.blades == 0);
    host.ignoreSeek = NO;
    repeat = SpliceKit_repeatOnTimeline([FixtureEdit capture], @"blade", 5);
    CHECK([repeat[@"status"] isEqual:@"ok"] && [host.splits isEqual:@[@5,@10]]);
    timeline = [TestTimeline new];
    NSDictionary *seek = SpliceKit_handlePlaybackSeek(@{@"seconds":@(1000.999999 / 24000)});
    CHECK([seek[@"verified"] boolValue] && [seek[@"time"][@"seconds"] isEqual:seek[@"actualTime"]]);
    CHECK(timeline.playhead.value == 1001 && timeline.playhead.timescale == 24000);
    puts("PASS thrown, ignored, clamped and switched seeks, ignored split and verified fractional ticks");
}

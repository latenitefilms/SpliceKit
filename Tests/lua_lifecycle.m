// Use the embedded Lua VM with scripts and watchers isolated in temporary folders.
#import <Foundation/Foundation.h>
#import <CoreServices/CoreServices.h>
static BOOL failCreate, failStart;
#define FSEventStreamCreate(...) (failCreate ? NULL : FSEventStreamCreate(__VA_ARGS__))
#define FSEventStreamStart(stream) (!failStart && FSEventStreamStart(stream))
#import "../Sources/SpliceKitLua.m"
#undef FSEventStreamStart
#undef FSEventStreamCreate
#import "../Sources/SpliceKitLuaPanel.m"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d failed: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static NSMutableDictionary<NSString *, SpliceKitMethodHandler> *methods;
static NSDictionary *lastRequest;
static dispatch_semaphore_t entered, resume;
static NSUInteger startupCallbacks;
static void waitFor(BOOL (^condition)(void)) {
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:5];
    while (!condition()) {
        CHECK(deadline.timeIntervalSinceNow > 0);
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    }
}

// Exercise the real panel queue without a window or saved input history.
@interface TestInput : NSObject
@property (copy) NSString *stringValue;
@property (copy) NSString *placeholderString;
@end
@implementation TestInput
@end
@interface TestPanel : SpliceKitLuaPanel
@property BOOL resetFinished;
@property NSUInteger submissions;
@end
@implementation TestPanel
- (void)appendOutput:(NSString *)text color:(NSColor *)color {
    CHECK(NSThread.isMainThread);
    if ([text containsString:@"VM reset ---"]) self.resetFinished = YES;
}
- (BOOL)isComplete:(NSString *)code {
    CHECK(!NSThread.isMainThread);
    return [super isComplete:code];
}
- (void)recordSubmission:(NSString *)code {
    (void)code;
    CHECK(NSThread.isMainThread);
    self.submissions++;
}
@end

void SpliceKit_log(NSString *format, ...) {}
void SpliceKit_executeOnMainThread(dispatch_block_t block) {
    if (NSThread.isMainThread) block();
    else dispatch_sync(dispatch_get_main_queue(), block);
}
void SpliceKit_broadcastEvent(NSDictionary *event) {
    CHECK([event[@"type"] isEqual:@"lua.fileExecuted"] && !event[@"result"][@"error"]);
}
void SpliceKit_registerPluginMethod(NSString *method, SpliceKitMethodHandler handler, NSDictionary *metadata) {
    methods[method] = handler;
}
void SpliceKit_unregisterPluginMethod(NSString *method) { [methods removeObjectForKey:method]; }
NSDictionary *SpliceKit_handleRequest(NSDictionary *request) {
    NSString *method = request[@"method"];
    NSDictionary *params = request[@"params"], *result = nil;
    if ([method isEqual:@"lua.execute"]) result = SpliceKit_handleLuaExecute(params);
    if ([method isEqual:@"lua.executeFile"]) result = SpliceKit_handleLuaExecuteFile(params);
    if ([method isEqual:@"lua.reset"]) result = SpliceKit_handleLuaReset(params);
    if ([method isEqual:@"lua.getState"]) result = SpliceKit_handleLuaGetState(params);
    if (result[@"error"]) return @{@"error": @{@"code": @(-32000), @"message": result[@"error"]}};
    if (result) return @{@"result": result};
    if ([method isEqual:@"test.main"]) {
        CHECK(!NSThread.isMainThread);
        SpliceKit_executeOnMainThread(^{ startupCallbacks++; });
        return @{@"result": @YES};
    }
    if ([method isEqual:@"test.wait"]) {
        dispatch_semaphore_signal(entered);
        CHECK(!dispatch_semaphore_wait(resume, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)));
        return @{@"result": @YES};
    }
    if ([method isEqual:@"test.throw"]) [NSException raise:@"fixture" format:@"handler failed"];
    lastRequest = request;
    return @{@"result": @{@"atPlayhead": @YES}};
}

static void checkLuaQueue(void) {
    for (NSString *method in @[@"lua.execute", @"lua.executeFile", @"lua.reset", @"lua.getState"]) {
        NSString *code = [NSString stringWithFormat:
            @"local r = sk.rpc('%@', {code='1', path='unused.lua'}); "
             "assert(r.error.code == -32000); return r.error.message", method];
        CHECK([SpliceKitLua_execute(code)[@"result"] isEqual:@"Lua is already running."]);
        CHECK([SpliceKitLua_execute(@"6 * 7")[@"result"] isEqual:@"42"]);
    }
    puts("PASS nested Lua RPC calls return errors without stopping the VM");

    TestPanel *panel = [TestPanel new];
    TestInput *input = [TestInput new];
    panel.inputField = (id)input;
    entered = dispatch_semaphore_create(0);
    resume = dispatch_semaphore_create(0);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
        CHECK([SpliceKitLua_execute(@"busy = true; sk.rpc('test.wait')")[@"ok"] boolValue]);
    });
    CHECK(!dispatch_semaphore_wait(entered, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)));
    [panel resetClicked:nil];
    input.stringValue = @"for i=1,2 do";
    [panel inputSubmitted:nil];
    input.stringValue = @"duplicate";
    [panel inputSubmitted:nil];
    CHECK(panel.checkingInput && [input.stringValue isEqual:@"duplicate"] && !panel.resetFinished);
    dispatch_semaphore_signal(resume);
    waitFor(^BOOL{ return panel.resetFinished && !panel.checkingInput; });
    CHECK([panel.multilineBuffer isEqual:@"for i=1,2 do"]);
    CHECK([SpliceKitLua_execute(@"busy == nil")[@"result"] isEqual:@"true"]);
    puts("PASS panel reset and syntax check keep main free, ignore duplicate submit and detect incomplete input");

    __block BOOL checked = NO;
    dispatch_async(panel.submissionQueue, ^{
        for (NSString *code in @[@"math.pi", @"variable", @"1 + 2", @"x = 1", @"if t[1] then end"])
            CHECK([panel isComplete:code]);
        for (NSString *code in @[@"if t[1]", @"for i=1,2 do", @"if t[1] -- comment"])
            CHECK(![panel isComplete:code]);
        CHECK([[panel luaQuote:@"a]]b]="] isEqual:@"[==[a]]b]=]==]"]);
        dispatch_async(dispatch_get_main_queue(), ^{ checked = YES; });
    });
    waitFor(^BOOL{ return checked; });
    puts("PASS expression-first syntax checks and trailing long-string delimiter prefixes");

    for (NSString *line in @[@"cancelled = true end", @"cancelled = true"]) {
        entered = dispatch_semaphore_create(0);
        resume = dispatch_semaphore_create(0);
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
            CHECK([SpliceKitLua_execute(@"sk.rpc('test.wait')")[@"ok"] boolValue]);
        });
        CHECK(!dispatch_semaphore_wait(entered, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)));
        panel.multilineBuffer = @"if true then";
        input.stringValue = line;
        [panel inputSubmitted:nil];
        CHECK(panel.checkingInput);
        CHECK([panel control:(id)input textView:(id)input doCommandBySelector:@selector(cancelOperation:)]);
        CHECK(!panel.checkingInput && !panel.multilineBuffer);
        __block BOOL drained = NO;
        dispatch_async(panel.submissionQueue, ^{
            dispatch_async(dispatch_get_main_queue(), ^{ drained = YES; });
        });
        dispatch_semaphore_signal(resume);
        waitFor(^BOOL{ return drained; });
        CHECK(!panel.multilineBuffer && !panel.submissions);
        CHECK([SpliceKitLua_execute(@"cancelled == nil")[@"result"] isEqual:@"true"]);
    }
    puts("PASS Escape cancels queued complete and incomplete continuations without execution or history");
}

static void checkStartup(NSString *folder) {
    sScriptsDir = [folder stringByAppendingPathComponent:@"startup"];
    NSString *autoDir = [sScriptsDir stringByAppendingPathComponent:@"auto"];
    CHECK([NSFileManager.defaultManager createDirectoryAtPath:autoDir withIntermediateDirectories:YES attributes:nil error:nil]);
    NSString *plugin = [sScriptsDir stringByAppendingPathComponent:@"init.lua"];
    NSString *script = [autoDir stringByAppendingPathComponent:@"probe.lua"];
    CHECK([@"sk.rpc('test.main'); loadedID = _PLUGIN_ID" writeToFile:plugin atomically:NO encoding:NSUTF8StringEncoding error:nil]);
    CHECK([@"assert(loadedID == 'startup.plugin' and _PLUGIN_ID == nil); ranAuto = sk.rpc('test.main')"
           writeToFile:script atomically:NO encoding:NSUTF8StringEncoding error:nil]);
    SpliceKitLua_startScripts(^{
        CHECK(!NSThread.isMainThread);
        CHECK([SpliceKitLua_executePluginFile(plugin, @"startup.plugin")[@"ok"] boolValue]);
    });
    waitFor(^BOOL{ return startupCallbacks == 2; });
    CHECK([SpliceKitLua_execute(@"ranAuto")[@"result"] isEqual:@"true"]);
    sScriptsDir = nil;
    puts("PASS startup loads plug-ins before auto scripts and services main-thread RPCs from both");
}

static void checkFormatterFailure(NSString *folder) {
    NSString *code = @"print('before'); return 1, setmetatable({}, {__tostring = function() error('boom') end})";
    NSString *path = [folder stringByAppendingPathComponent:@"formatter.lua"];
    CHECK([code writeToFile:path atomically:NO encoding:NSUTF8StringEncoding error:nil]);
    for (NSNumber *file in @[@NO, @YES]) {
        NSDictionary *failure = file.boolValue ? SpliceKitLua_executeFile(path) : SpliceKitLua_execute(code);
        CHECK(failure[@"ok"] == (__bridge id)kCFBooleanFalse && [failure[@"error"] containsString:@"boom"]);
        CHECK(!failure[@"result"] && [failure[@"output"] isEqual:@"before\n"]);
        dispatch_sync(sLuaQueue, ^{ CHECK(!lua_gettop(sLuaState) && !sExecutionStartTime && !sPrintBuffer); });
        NSDictionary *next = SpliceKitLua_execute(@"return 42, 'ok'");
        CHECK([next[@"result"] isEqual:@"42\tok"] && ![next[@"output"] length]);
    }
    CHECK([SpliceKitLua_execute(@"return setmetatable({}, {__tostring = function() return {} end})")[@"error"] length]);
    CHECK([SpliceKitLua_execute(@"6 * 7")[@"result"] isEqual:@"42"]);
    puts("PASS thrown __tostring in a chunk or file reports an error and leaves the VM usable");
}

static void checkFileWatcher(NSString *folder) {
    NSFileManager *files = NSFileManager.defaultManager;
    sScriptsDir = [folder stringByAppendingPathComponent:@"default"];
    NSString *added = [folder stringByAppendingPathComponent:@"extra"];
    NSString *autoDir = [added stringByAppendingPathComponent:@"auto"];
    CHECK([files createDirectoryAtPath:sScriptsDir withIntermediateDirectories:YES attributes:nil error:nil]);
    CHECK([files createDirectoryAtPath:autoDir withIntermediateDirectories:YES attributes:nil error:nil]);
    sWatchedPaths = [NSMutableSet setWithObject:sScriptsDir];
    sDebounceTimers = [NSMutableDictionary dictionary];
    __block BOOL watching = NO;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
        CHECK([SpliceKitLua_watchAction(@"add", added)[@"status"] isEqual:@"added"]);
        dispatch_async(dispatch_get_main_queue(), ^{ watching = YES; });
    });
    waitFor(^BOOL{ return watching; });
    CHECK([SpliceKitLua_getState()[@"watched_paths"] count] == 2);
    FSEventStreamRef live = sEventStream;
    NSSet *original = [sWatchedPaths copy];
    failCreate = YES;
    CHECK(SpliceKitLua_watchAction(@"add", folder)[@"error"]);
    CHECK(live && sEventStream == live && [sWatchedPaths isEqual:original]);
    failCreate = NO;
    failStart = YES;
    CHECK(SpliceKitLua_watchAction(@"remove", added)[@"error"]);
    CHECK(sEventStream == live && [sWatchedPaths isEqual:original]);
    failStart = NO;
    NSString *path = [autoDir stringByAppendingPathComponent:@"change.lua"];
    CHECK([@"watched = 1" writeToFile:path atomically:NO encoding:NSUTF8StringEncoding error:nil]);
    FSEventStreamFlushAsync(sEventStream);
    waitFor(^BOOL{ return [SpliceKitLua_execute(@"watched")[@"result"] isEqual:@"1"]; });
    CHECK([SpliceKitLua_watchAction(@"remove", added)[@"watched_paths"] isEqual:@[sScriptsDir]]);
    CHECK([@"watched = 2" writeToFile:path atomically:NO encoding:NSUTF8StringEncoding error:nil]);
    FSEventStreamFlushAsync(sEventStream);
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.7]];
    CHECK([SpliceKitLua_execute(@"watched")[@"result"] isEqual:@"1"]);
    failCreate = YES;
    CHECK([SpliceKitLua_watchAction(@"remove", sScriptsDir)[@"status"] isEqual:@"removed"]);
    CHECK(!sEventStream && !sWatchedPaths.count);
    failCreate = NO;
    CHECK([SpliceKitLua_watchAction(@"add", added)[@"watched_paths"] isEqual:@[added]]);
    CHECK(![SpliceKitLua_watchAction(@"remove", added)[@"watched_paths"] count] && !sEventStream);
    sScriptsDir = nil;
    puts("PASS FSEvents keeps live watches on create/start failure and stops on last removal");
}

static void checkPluginID(NSString *folder) {
    NSString *path = [folder stringByAppendingPathComponent:@"init.lua"];
    CHECK([@"sk.rpc('test.wait'); return _PLUGIN_ID" writeToFile:path atomically:NO encoding:NSUTF8StringEncoding error:nil]);
    entered = dispatch_semaphore_create(0);
    resume = dispatch_semaphore_create(0);
    dispatch_group_t group = dispatch_group_create();
    dispatch_group_async(group, dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
        NSDictionary *result = SpliceKitLua_executePluginFile(path, @"test.plugin");
        CHECK([result[@"result"] isEqual:@"test.plugin"]);
    });
    CHECK(!dispatch_semaphore_wait(entered, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)));
    // Queue a second script behind the blocked init before allowing it to return.
    dispatch_group_async(group, sLuaQueue, ^{
        CHECK(luaL_dostring(sLuaState, "assert(_PLUGIN_ID == nil)") == LUA_OK);
    });
    dispatch_semaphore_signal(resume);
    CHECK(!dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)));
    for (NSString *code in @[@"error(_PLUGIN_ID)", @"local ="]) {
        CHECK([code writeToFile:path atomically:NO encoding:NSUTF8StringEncoding error:nil]);
        CHECK(SpliceKitLua_executePluginFile(path, @"failed.plugin")[@"error"]);
        CHECK([SpliceKitLua_execute(@"_PLUGIN_ID == nil")[@"result"] isEqual:@"true"]);
    }
    puts("PASS plug-in ID is scoped to init across queued scripts and load/runtime errors");
}

int main(void) {
    @autoreleasepool {
        void *ptr = SpliceKitLua_alloc(NULL, NULL, LUA_TSTRING, 8);
        CHECK(ptr && sLuaMemoryUsed == 8);
        CHECK(!SpliceKitLua_alloc(NULL, ptr, 8, SIZE_MAX) && sLuaMemoryUsed == 8);
        SpliceKitLua_alloc(NULL, ptr, 8, 0);
        CHECK(sLuaMemoryUsed == 0);
        puts("PASS Lua allocator accounts for first allocations and failed resizes");

        methods = [NSMutableDictionary dictionary];
        sLuaQueue = dispatch_queue_create("test.lua", DISPATCH_QUEUE_SERIAL);
        dispatch_sync(sLuaQueue, ^{ SpliceKitLua_createVM(); });
        NSDictionary *response = SpliceKitLua_execute(@"sk.rpc('inspector.set', {property='volume', "
            "atPlayhead=true, value=0.25, flag=false}).atPlayhead");
        CHECK((__bridge CFTypeRef)response[@"ok"] == kCFBooleanTrue && [response[@"result"] isEqual:@"true"]);
        CHECK((__bridge CFTypeRef)lastRequest[@"params"][@"atPlayhead"] == kCFBooleanTrue &&
              (__bridge CFTypeRef)lastRequest[@"params"][@"flag"] == kCFBooleanFalse);
        CHECK([lastRequest[@"params"][@"value"] isEqual:@0.25]);
        puts("PASS Lua RPC preserves Boolean flags and linear gain");
        response = SpliceKitLua_execute(@"local r = sk.rpc('test.throw'); assert(r.error.code == -32603); return r.error.message");
        CHECK([response[@"result"] containsString:@"handler failed"]);
        CHECK([SpliceKitLua_execute(@"sk.selected()")[@"ok"] boolValue] &&
              [lastRequest[@"method"] isEqual:@"timeline.getSelectedClips"]);
        puts("PASS a throwing RPC handler returns an error and sk.selected uses the selection method");

        NSString *longLine = [@"--" stringByPaddingToLength:100 withString:@"日本語" startingAtIndex:0];
        CHECK([SpliceKitLua_execute([longLine stringByAppendingString:@"\nlocal ="])[@"error"] length]);
        NSDictionary *failure = SpliceKitLua_execute(@"error('\\xff')");
        CHECK((__bridge CFTypeRef)failure[@"ok"] == kCFBooleanFalse && [failure[@"error"] length]);
        NSString *invalid = SpliceKitLua_execute(@"return '\\xff'")[@"result"];
        CHECK(invalid.length);
        CHECK([SpliceKitLua_execute(@"sk.rpc('\\xff', {})")[@"ok"] boolValue]);
        CHECK([lastRequest[@"method"] isEqual:invalid]);
        CHECK([SpliceKitLua_execute(@"_G['\\xff'] = 42")[@"ok"] boolValue]);
        CHECK([[SpliceKit_handleLuaGetState(@{})[@"globals"] valueForKey:@"name"] containsObject:invalid]);
        CHECK([SpliceKitLua_execute(@"print('café')")[@"output"] isEqual:@"café\n"]);
        CHECK([SpliceKitLua_execute(@"return 'a\\0b'")[@"result"] length] == 3);
        CHECK([SpliceKitLua_execute(@"sk.register('bad', function() error('\\xff') end)")[@"ok"] boolValue]);
        CHECK([methods[@"bad"](@{})[@"error"] length]);
        puts("PASS Lua byte strings, truncated chunk names, embedded NUL and UTF-8 output");

        checkLuaQueue();

        // Keep the 4.0.1 calling pattern, including a customized level. The
        // first timeline query must stop before the script can select or edit.
        NSString *legacy = @"local DUCK_AMOUNT = -9\nlocal pt = {volume=0}\n"
            "sk.rpc('timeline.getDetailedState', {})\nsk.timeline('addKeyframe')\n"
            "sk.rpc('inspector.set', {property='volume', value = pt.volume})";
        NSString *folder = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        NSFileManager *files = NSFileManager.defaultManager;
        CHECK([files createDirectoryAtPath:folder withIntermediateDirectories:NO attributes:nil error:nil]);
        NSString *script = [folder stringByAppendingPathComponent:@"01_My_Ducking.lua"];
        CHECK([legacy writeToFile:script atomically:NO encoding:NSUTF8StringEncoding error:nil]);
        dispatch_sync(sLuaQueue, ^{
            lua_pushstring(sLuaState, script.UTF8String);
            lua_setglobal(sLuaState, "fixturePath");
        });
        lastRequest = nil;
        CHECK([SpliceKitLua_execute(legacy)[@"error"] containsString:@"audio_ducking_4_1.lua"]);
        CHECK([SpliceKitLua_executeFile(script)[@"error"] containsString:@"audio_ducking_4_1.lua"]);
        CHECK([SpliceKitLua_execute(@"dofile(fixturePath)")[@"error"] containsString:@"audio_ducking_4_1.lua"]);
        CHECK(!lastRequest && [[NSString stringWithContentsOfFile:script encoding:NSUTF8StringEncoding error:nil] isEqual:legacy]);
        checkFormatterFailure(folder);
        checkStartup(folder);
        checkFileWatcher(folder);
        checkPluginID(folder);
        CHECK([files removeItemAtPath:folder error:nil]);
        CHECK([SpliceKitLua_execute(@"sk.rpc('inspector.set', {property='volume', value=0})")[@"ok"] boolValue]);
        CHECK([lastRequest[@"params"][@"value"] isEqual:@0] && !lastRequest[@"params"][@"atPlayhead"]);
        puts("PASS legacy ducking stops in pasted code, renamed files and dofile while deliberate silence remains available");

        CHECK([SpliceKitLua_execute(@"sk.register('gain', function(p) return p.value end)")[@"ok"] boolValue]);
        SpliceKitMethodHandler handler = methods[@"gain"];
        CHECK(handler && (__bridge CFTypeRef)handler(@{@"value": @YES})[@"result"] == kCFBooleanTrue);
        CHECK([handler(@{@"value": @0.25})[@"result"] isEqual:@0.25]);
        CHECK(lua_gethook(sLuaState) == SpliceKitLua_timeoutHook);
        dispatch_sync(sLuaQueue, ^{ CHECK(handler(@{})[@"error"]); });
        puts("PASS Lua method types, timeout hook and nested dispatch guard");

        SpliceKitLua_reset();
        CHECK(!methods.count);
        CHECK([SpliceKitLua_execute(@"sk.register('gain', function() return 9 end)")[@"ok"] boolValue]);
        CHECK(handler(@{})[@"error"] && [methods[@"gain"](@{})[@"result"] isEqual:@9]);
        lua_close(sLuaState);
        CHECK(!sLuaMemoryUsed);
        puts("PASS reset invalidates old callbacks even with a reused registry slot");
    }
}

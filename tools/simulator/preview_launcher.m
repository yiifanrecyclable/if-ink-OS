// 中文：通过应用身份访问外置项目磁盘并托管预览看守进程。 / English: Host the preview watchdog with an app identity for external-volume access.
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <signal.h>

static NSTask *watchdog;
static dispatch_source_t stopSource;

int main(void) {
    @autoreleasepool {
        NSBundle *bundle = [NSBundle mainBundle];
        NSString *script = [bundle objectForInfoDictionaryKey:@"PicoWatchdogPath"];
        NSString *python = [bundle objectForInfoDictionaryKey:@"PicoPythonPath"];
        NSString *logPath = [bundle objectForInfoDictionaryKey:@"PicoLogPath"];
        NSFileHandle *log = [NSFileHandle fileHandleForWritingAtPath:logPath];
        [log seekToEndOfFile];
        if (!script || !python || ![NSData dataWithContentsOfFile:script]) {
            [log writeData:[@"Cannot read the project watchdog. Check external disk access.\n" dataUsingEncoding:NSUTF8StringEncoding]];
            return 1;
        }
        [NSApplication sharedApplication];
        watchdog = [[NSTask alloc] init];
        watchdog.executableURL = [NSURL fileURLWithPath:python];
        watchdog.arguments = @[@"-u", script];
        watchdog.standardOutput = log;
        watchdog.standardError = log;
        watchdog.terminationHandler = ^(NSTask *task) {
            dispatch_async(dispatch_get_main_queue(), ^{ [NSApp terminate:nil]; });
        };
        signal(SIGTERM, SIG_IGN);
        stopSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, SIGTERM, 0, dispatch_get_main_queue());
        dispatch_source_set_event_handler(stopSource, ^{
            if (watchdog.isRunning) {
                [watchdog terminate];
                [watchdog waitUntilExit];
            }
            [NSApp terminate:nil];
        });
        dispatch_resume(stopSource);
        NSError *error = nil;
        if (![watchdog launchAndReturnError:&error]) {
            NSString *message = [NSString stringWithFormat:@"Cannot start watchdog: %@\n", error];
            [log writeData:[message dataUsingEncoding:NSUTF8StringEncoding]];
            return 1;
        }
        [NSApp run];
    }
    return 0;
}

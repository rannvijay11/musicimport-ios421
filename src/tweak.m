#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>

#include "importer.h"

/* MobileSubstrate hooking API (available in libsubstrate on iOS 4.2.1). */
extern void MSHookMessageEx(Class cls, SEL sel, IMP replacement, IMP *result);

@interface MIImportJob : NSObject {
    NSString *_path;
}
- (id)initWithPath:(NSString *)path;
- (void)run:(id)unused;
- (void)report:(MIResult *)result;
@end

@implementation MIImportJob

- (id)initWithPath:(NSString *)path
{
    self = [super init];
    if (self)
        _path = [path copy];
    return self;
}

- (void)dealloc
{
    [_path release];
    [super dealloc];
}

- (void)run:(id)unused
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    MIResult *result;
    /* Serialize imports: ML3MusicLibrary expects transactions to be
     * performed one at a time within a process. */
    @synchronized([MIImportJob class]) {
        result = [MIImportFile(_path) retain];
    }
    [self performSelectorOnMainThread:@selector(report:)
                           withObject:result
                        waitUntilDone:NO];
    [result release];
    [pool drain];
}

- (void)report:(MIResult *)result
{
    NSString *title = [result success] ? @"Import Complete" : @"Import Failed";
    NSString *message = result ? [result message] : @"Unknown error";
    UIAlertView *alert = [[UIAlertView alloc] initWithTitle:title
                                                    message:message
                                                   delegate:nil
                                          cancelButtonTitle:@"OK"
                                          otherButtonTitles:nil];
    [alert show];
    [alert release];
}

@end

static BOOL (*orig_existsGremlin)(id, SEL) = NULL;
static void (*orig_importFileToIPodLib)(id, SEL, id) = NULL;

static BOOL replaced_existsGremlin(id self, SEL _cmd)
{
    (void)self;
    (void)_cmd;
    return YES;
}

static void replaced_importFileToIPodLib(id self, SEL _cmd, id path)
{
    MIImportJob *job;
    (void)self;
    (void)_cmd;
    if ([path isKindOfClass:[NSURL class]])
        path = [(NSURL *)path path];
    if (![path isKindOfClass:[NSString class]] || [(NSString *)path length] == 0) {
        UIAlertView *alert = [[UIAlertView alloc] initWithTitle:@"Import Failed"
                                                        message:@"No file path was provided."
                                                       delegate:nil
                                              cancelButtonTitle:@"OK"
                                              otherButtonTitles:nil];
        [alert show];
        [alert release];
        return;
    }
    job = [[MIImportJob alloc] initWithPath:(NSString *)path];
    [NSThread detachNewThreadSelector:@selector(run:) toTarget:job withObject:nil];
    [job release];
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wcast-function-type-mismatch"
__attribute__((constructor))
static void musicimport_init(void)
{
    Class appDelegate = objc_getClass("AppDelegate");
    if (!appDelegate) {
        NSLog(@"[MusicImport] AppDelegate class not found");
        return;
    }
    MSHookMessageEx(appDelegate, sel_registerName("existsGremlin"),
                    (IMP)replaced_existsGremlin, (IMP *)&orig_existsGremlin);
    MSHookMessageEx(appDelegate, sel_registerName("importFileToIPodLib:"),
                    (IMP)replaced_importFileToIPodLib, (IMP *)&orig_importFileToIPodLib);
    NSLog(@"[MusicImport] iFile hooks installed");
}
#pragma clang diagnostic pop

#ifndef MI_IMPORTER_H
#define MI_IMPORTER_H

#import <Foundation/Foundation.h>

@interface MIResult : NSObject {
    BOOL _success;
    int _itemId;
    long long _persistentId;
    NSString *_message;
}
- (id)initWithSuccess:(BOOL)success
               itemId:(int)itemId
         persistentId:(long long)persistentId
              message:(NSString *)message;
- (BOOL)success;
- (int)itemId;
- (long long)persistentId;
- (NSString *)message;
@end

/* Runtime-resolved MusicLibrary private APIs (declared for type checking only;
 * no MusicLibrary class symbols are linked). */
@interface NSObject (MIPrivateMusicLibrary)
+ (id)sharedLibrary;
+ (NSString *)mainLibraryPath;
- (id)initWithPath:(NSString *)path enableWrites:(BOOL)enable;
- (BOOL)canWriteToDatabase;
- (void)performTransactionWithBlock:(BOOL (^)(void))block;
- (id)insertItemFromPurchaseFolder:(NSString *)folder
                withItemProperties:(NSDictionary *)properties;
- (void)notifyContentsDidChange;
+ (NSString *)pathForResourceFileOrFolder:(int)folder;
@end

/* Imports one MP3/M4A file into the stock iPod library. The returned object is
 * autoreleased; the caller must retain it if it needs to outlive the current
 * autorelease pool. */
MIResult *MIImportFile(NSString *path);

#endif

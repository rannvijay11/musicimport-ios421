#import "importer.h"

#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#import <dlfcn.h>
#import <stdlib.h>
#import <string.h>

#include "metadata.h"

/* POSIX ownership helpers (declared directly to avoid extra SDK headers). */
extern unsigned int geteuid(void);
extern int chown(const char *path, unsigned int owner, unsigned int group);

/* Files created by a root shell must belong to the mobile user (501:501) so
 * that MobileMusicPlayer and ArtworkCache can update them later. */
static void MIChownMobile(NSString *path)
{
    if (!path || geteuid() != 0)
        return;
    chown([path fileSystemRepresentation], 501, 501);
}

static void MIChownMobileTree(NSString *path, NSFileManager *fm)
{
    NSArray *subpaths;
    NSUInteger i, count;

    if (!path || geteuid() != 0)
        return;
    MIChownMobile(path);
    subpaths = [fm subpathsAtPath:path];
    count = [subpaths count];
    for (i = 0; i < count; i++) {
        NSString *rel = (NSString *)[subpaths objectAtIndex:i];
        MIChownMobile([path stringByAppendingPathComponent:rel]);
    }
}

static NSString *const kMIArtworkCachePath =
    @"/System/Library/PrivateFrameworks/ArtworkCache.framework/ArtworkCache";
static NSString *const kMIMusicLibraryPath =
    @"/System/Library/PrivateFrameworks/MusicLibrary.framework/MusicLibrary";
static NSString *const kMIDefaultMediaPath = @"/var/mobile/Media";

@implementation MIResult

- (id)initWithSuccess:(BOOL)success
               itemId:(int)itemId
         persistentId:(long long)persistentId
              message:(NSString *)message
{
    self = [super init];
    if (self) {
        _success = success;
        _itemId = itemId;
        _persistentId = persistentId;
        _message = [message copy];
    }
    return self;
}

- (void)dealloc
{
    [_message release];
    [super dealloc];
}

- (BOOL)success
{
    return _success;
}

- (int)itemId
{
    return _itemId;
}

- (long long)persistentId
{
    return _persistentId;
}

- (NSString *)message
{
    return _message;
}

@end

static MIResult *MIFailure(NSString *message)
{
    MIResult *r = [[MIResult alloc] initWithSuccess:NO
                                            itemId:0
                                      persistentId:0
                                           message:message ? message : @"Unknown error"];
    return [r autorelease];
}

static NSString *MICString(const char *s)
{
    NSString *str;
    if (!s || !*s)
        return nil;
    str = [NSString stringWithUTF8String:s];
    if (!str || [str length] == 0)
        return nil;
    return str;
}

static NSString *MIMediaDirectory(void)
{
    id musicLibrary;
    dlopen([kMIMusicLibraryPath UTF8String], RTLD_NOW);
    musicLibrary = (id)NSClassFromString(@"MusicLibrary");
    if (musicLibrary && [musicLibrary respondsToSelector:@selector(pathForResourceFileOrFolder:)]) {
        id path = [musicLibrary pathForResourceFileOrFolder:20];
        if (path && [path isKindOfClass:[NSString class]] && [path length] > 0)
            return (NSString *)path;
    }
    return kMIDefaultMediaPath;
}

/* Returns a process-wide library instance, or nil. The returned object is
 * retained by the cache and must not be released by the caller. */
static id MIOpenLibrary(void)
{
    static id sLibrary = nil;
    id cls;
    id lib = nil;

    if (sLibrary)
        return sLibrary;

    dlopen([kMIMusicLibraryPath UTF8String], RTLD_NOW);
    cls = (id)NSClassFromString(@"ML3MusicLibrary");
    if (!cls)
        cls = (id)objc_getClass("ML3MusicLibrary");
    if (!cls)
        return nil;

    if ([cls respondsToSelector:@selector(sharedLibrary)])
        lib = [cls sharedLibrary];

    if (lib && [lib respondsToSelector:@selector(canWriteToDatabase)] &&
        [lib canWriteToDatabase]) {
        sLibrary = [lib retain];
        return sLibrary;
    }

    if ([cls respondsToSelector:@selector(mainLibraryPath)]) {
        NSString *mainPath = [cls mainLibraryPath];
        if (mainPath && [mainPath isKindOfClass:[NSString class]] && [mainPath length] > 0) {
            id writable = [[cls alloc] initWithPath:mainPath enableWrites:YES];
            if (writable) {
                sLibrary = writable;
                return sLibrary;
            }
        }
    }
    return nil;
}

static BOOL MIDoInsert(id lib, NSDictionary *itemProperties, id *outInserted)
{
    id inserted = nil;
    id *outPtr = &inserted;
    NSString *folder = @"Purchases";

    if ([lib respondsToSelector:@selector(performTransactionWithBlock:)]) {
        [lib performTransactionWithBlock:^BOOL{
            id r = [lib insertItemFromPurchaseFolder:folder
                                   withItemProperties:itemProperties];
            if (r)
                *outPtr = [r retain];
            return r != nil;
        }];
    } else {
        id r = [lib insertItemFromPurchaseFolder:folder
                               withItemProperties:itemProperties];
        if (r)
            inserted = [r retain];
    }

    if (outInserted)
        *outInserted = inserted;
    else if (inserted)
        [inserted release];
    return inserted != nil;
}

static BOOL MIProcessArtwork(NSString *purchasesDir, int itemId,
                             const unsigned char *artwork, size_t artworkSize,
                             NSFileManager *fm)
{
    NSString *artDir;
    NSURL *folderURL;
    NSData *imageData;
    NSString *key;
    void *handle;
    BOOL (*processFn)(id, id, id, id);
    BOOL ok;

    if (!artwork || artworkSize == 0)
        return NO;

    artDir = [purchasesDir stringByAppendingPathComponent:@"MobileArtworkDB"];
    if (![fm fileExistsAtPath:artDir]) {
        [fm createDirectoryAtPath:artDir
      withIntermediateDirectories:YES
                       attributes:nil
                            error:NULL];
        MIChownMobile(artDir);
    }

    handle = dlopen([kMIArtworkCachePath UTF8String], RTLD_NOW);
    if (!handle) {
        NSLog(@"[MusicImport] could not dlopen ArtworkCache");
        return NO;
    }
    processFn = (BOOL (*)(id, id, id, id))dlsym(handle, "ArtworkCache_ProcessArtworkData");
    if (!processFn) {
        NSLog(@"[MusicImport] ArtworkCache_ProcessArtworkData not found");
        return NO;
    }

    folderURL = [NSURL fileURLWithPath:artDir isDirectory:YES];
    imageData = [NSData dataWithBytes:artwork length:(NSUInteger)artworkSize];
    key = [NSString stringWithFormat:@"%d", itemId];
    ok = processFn(folderURL, key, @"AlbumArt", imageData);
    if (!ok)
        NSLog(@"[MusicImport] ArtworkCache_ProcessArtworkData failed for key %@", key);
    else
        MIChownMobileTree(artDir, fm);
    return ok;
}

MIResult *MIImportFile(NSString *path)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    MIResult *result = nil;
    NSFileManager *fm = [NSFileManager defaultManager];
    NSData *fileData = nil;
    mi_metadata meta;
    BOOL haveMeta = NO;
    NSString *ext = nil;
    const char *extC = NULL;
    NSString *message = nil;
    NSString *mediaDir = nil;
    NSString *purchasesDir = nil;
    NSString *artDir = nil;
    NSString *assetFilename = nil;
    NSString *destPath = nil;
    NSMutableDictionary *props = nil;
    NSMutableDictionary *downloadInfo = nil;
    id lib = nil;
    BOOL copied = NO;
    id inserted = nil;
    int itemId = 0;
    long long persistentId = 0;
    BOOL artworkOK = NO;
    NSString *title = nil;
    NSString *album = nil;
    NSString *artist = nil;
    NSString *albumArtist = nil;
    NSString *composer = nil;
    NSString *genre = nil;

    memset(&meta, 0, sizeof(meta));

    if (!path || ![path isKindOfClass:[NSString class]] || [path length] == 0) {
        result = MIFailure(@"No file path was provided.");
        goto done;
    }
    if (![fm fileExistsAtPath:path]) {
        result = MIFailure([NSString stringWithFormat:@"File not found: %@", path]);
        goto done;
    }

    ext = [[path pathExtension] lowercaseString];
    if (!ext || [ext length] == 0) {
        result = MIFailure(@"Unsupported file type. Only .mp3 and .m4a files can be imported.");
        goto done;
    }
    if (![ext isEqualToString:@"mp3"] && ![ext isEqualToString:@"m4a"]) {
        result = MIFailure([NSString stringWithFormat:
            @"Unsupported file type \"%@\". Only .mp3 and .m4a files can be imported.", ext]);
        goto done;
    }

    fileData = [[NSData alloc] initWithContentsOfMappedFile:path];
    if (!fileData)
        fileData = [[NSData alloc] initWithContentsOfFile:path];
    if (!fileData || [fileData length] == 0) {
        result = MIFailure([NSString stringWithFormat:@"Could not read file: %@", path]);
        goto done;
    }

    extC = [ext UTF8String];
    if (mi_parse_metadata((const unsigned char *)[fileData bytes],
                          (size_t)[fileData length], extC, &meta) != 0) {
        result = MIFailure(@"Could not parse audio metadata. The file is not a valid MP3 or M4A file.");
        goto done;
    }
    haveMeta = YES;
    [fileData release];
    fileData = nil;

    if (strcmp(meta.format, "mp3") != 0 && strcmp(meta.format, "m4a") != 0) {
        result = MIFailure(@"Unsupported audio format.");
        goto done;
    }

    mediaDir = MIMediaDirectory();
    if (!mediaDir || [mediaDir length] == 0) {
        result = MIFailure(@"Could not determine the Media directory.");
        goto done;
    }
    purchasesDir = [mediaDir stringByAppendingPathComponent:@"Purchases"];
    if (![fm fileExistsAtPath:purchasesDir]) {
        if (![fm createDirectoryAtPath:purchasesDir
           withIntermediateDirectories:YES
                            attributes:nil
                                 error:NULL]) {
            result = MIFailure([NSString stringWithFormat:
                @"Could not create directory: %@", purchasesDir]);
            goto done;
        }
        MIChownMobile(purchasesDir);
    }

    /* Pick a positive 31-bit item id that is unique among existing assets. */
    {
        int attempt;
        for (attempt = 0; attempt < 32; attempt++) {
            unsigned int r = arc4random() & 0x7fffffffU;
            if (r == 0)
                r = 1;
            itemId = (int)r;
            assetFilename = [NSString stringWithFormat:@"mi-%d.%s", itemId, meta.format];
            destPath = [purchasesDir stringByAppendingPathComponent:assetFilename];
            if (![fm fileExistsAtPath:destPath])
                break;
            assetFilename = nil;
            destPath = nil;
        }
    }
    if (!assetFilename || !destPath) {
        result = MIFailure(@"Could not allocate a unique media filename.");
        goto done;
    }

    if (![fm copyItemAtPath:path toPath:destPath error:NULL]) {
        result = MIFailure([NSString stringWithFormat:
            @"Could not copy the file to %@", destPath]);
        goto done;
    }
    copied = YES;
    MIChownMobile(destPath);

    title = MICString(meta.title);
    if (!title)
        title = [[path lastPathComponent] stringByDeletingPathExtension];
    if (!title || [title length] == 0)
        title = @"Untitled";
    album = MICString(meta.album);
    artist = MICString(meta.artist);
    albumArtist = MICString(meta.album_artist);
    if (!albumArtist)
        albumArtist = artist;
    composer = MICString(meta.composer);
    genre = MICString(meta.genre);

    props = [NSMutableDictionary dictionary];
    [props setObject:[NSNumber numberWithInt:itemId] forKey:@"itemId"];
    [props setObject:@"song" forKey:@"kind"];
    [props setObject:title forKey:@"itemName"];
    if (album)
        [props setObject:album forKey:@"playlistName"];
    if (artist)
        [props setObject:artist forKey:@"artistName"];
    if (albumArtist)
        [props setObject:albumArtist forKey:@"playlistArtistName"];
    if (composer)
        [props setObject:composer forKey:@"composerName"];
    if (genre)
        [props setObject:genre forKey:@"genre"];
    if (meta.duration_ms > 0) {
        [props setObject:[NSNumber numberWithUnsignedLongLong:
                          (unsigned long long)meta.duration_ms]
                  forKey:@"duration"];
    }
    if (meta.track_number > 0)
        [props setObject:[NSNumber numberWithInt:meta.track_number] forKey:@"trackNumber"];
    if (meta.track_count > 0)
        [props setObject:[NSNumber numberWithInt:meta.track_count] forKey:@"trackCount"];
    if (meta.disc_number > 0)
        [props setObject:[NSNumber numberWithInt:meta.disc_number] forKey:@"discNumber"];
    if (meta.disc_count > 0)
        [props setObject:[NSNumber numberWithInt:meta.disc_count] forKey:@"discCount"];
    [props setObject:[NSNumber numberWithInt:(meta.compilation ? 1 : 0)]
              forKey:@"compilation"];
    if (meta.year > 0)
        [props setObject:[NSNumber numberWithInt:meta.year] forKey:@"year"];
    if (meta.explicit_rating == 4)
        [props setObject:[NSNumber numberWithInt:4] forKey:@"explicit"];

    downloadInfo = [NSMutableDictionary dictionary];
    [downloadInfo setObject:assetFilename forKey:@"mediaAssetFilename"];
    [props setObject:downloadInfo forKey:@"com.apple.iTunesStore.downloadInfo"];

    lib = MIOpenLibrary();
    if (!lib) {
        result = MIFailure(@"Could not open the iPod music library for writing.");
        goto done;
    }

    if (!MIDoInsert(lib, props, &inserted)) {
        result = MIFailure(@"The music library rejected the import. Check the system log for details.");
        goto done;
    }

    if (inserted && [inserted respondsToSelector:@selector(objectForKey:)]) {
        id dinfo = [inserted objectForKey:@"com.apple.iTunesStore.downloadInfo"];
        if (dinfo && [dinfo respondsToSelector:@selector(objectForKey:)]) {
            id pidObj = [dinfo objectForKey:@"trackPersistentID"];
            if (pidObj && [pidObj respondsToSelector:@selector(longLongValue)])
                persistentId = [pidObj longLongValue];
        }
        if (persistentId == 0) {
            id pidObj = [inserted objectForKey:@"trackPersistentID"];
            if (pidObj && [pidObj respondsToSelector:@selector(longLongValue)])
                persistentId = [pidObj longLongValue];
        }
    }
    NSLog(@"[MusicImport] inserted itemId=%d persistentId=%lld title=%@ dest=%@",
          itemId, persistentId, title, assetFilename);

    if (meta.artwork && meta.artwork_size > 0) {
        artDir = [purchasesDir stringByAppendingPathComponent:@"MobileArtworkDB"];
        artworkOK = MIProcessArtwork(purchasesDir, itemId, meta.artwork,
                                     meta.artwork_size, fm);
        NSLog(@"[MusicImport] artwork %@ (dir=%@, %lu bytes)",
              artworkOK ? @"ok" : @"failed", artDir,
              (unsigned long)meta.artwork_size);
    }

    if ([lib respondsToSelector:@selector(notifyContentsDidChange)])
        [lib notifyContentsDidChange];

    message = [NSString stringWithFormat:@"Imported \"%@\".\nFile: %@\nItem ID: %d\nPersistent ID: %lld%@",
               title, assetFilename, itemId, persistentId,
               (meta.artwork && meta.artwork_size > 0)
                   ? (artworkOK ? @"\nArtwork: imported" : @"\nArtwork: could not be imported")
                   : @""];
    result = [[MIResult alloc] initWithSuccess:YES
                                        itemId:itemId
                                  persistentId:persistentId
                                       message:message];
    [result autorelease];

done:
    if (result && ![result success]) {
        if (inserted) {
            [inserted release];
            inserted = nil;
        }
        if (copied && destPath)
            [fm removeItemAtPath:destPath error:NULL];
    }
    if (inserted)
        [inserted release];
    if (haveMeta)
        mi_metadata_free(&meta);
    if (fileData)
        [fileData release];

    if (result) {
        /* Keep the result alive across the inner pool, then hand an
         * autoreleased reference to the caller's pool. */
        [result retain];
        [pool drain];
        return [result autorelease];
    }
    [pool drain];
    return nil;
}

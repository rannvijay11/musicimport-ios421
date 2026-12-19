#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#import <dlfcn.h>

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "metadata.h"
#include "importer.h"

static void print_usage(void)
{
    printf("musicimport - import MP3/M4A files into the iPod library on iOS 4.2.1\n\n");
    printf("Usage:\n");
    printf("  musicimport info <file.mp3|file.m4a>     Show parsed tags and cover art (no write)\n");
    printf("  musicimport import <file.mp3|file.m4a>   Import the file into the iPod library\n");
    printf("  musicimport <file.mp3|file.m4a>          Same as 'import'\n");
    printf("  musicimport check                        Check library and tweak installation paths\n");
    printf("  musicimport help                         Show this help\n");
}

static void print_string_field(const char *label, const char *value)
{
    printf("%s: %s\n", label, (value && *value) ? value : "(none)");
}

static int cmd_info(const char *path)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    NSString *nsPath = [NSString stringWithUTF8String:path];
    NSData *data;
    mi_metadata m;
    const char *extC;
    int rc = 1;

    if (!nsPath) {
        printf("error: invalid path\n");
        [pool drain];
        return 1;
    }
    data = [[NSData alloc] initWithContentsOfMappedFile:nsPath];
    if (!data)
        data = [[NSData alloc] initWithContentsOfFile:nsPath];
    if (!data || [data length] == 0) {
        printf("error: cannot read %s\n", path);
        [data release];
        [pool drain];
        return 1;
    }
    extC = [[[nsPath pathExtension] lowercaseString] UTF8String];
    if (mi_parse_metadata((const unsigned char *)[data bytes],
                          (size_t)[data length], extC, &m) != 0) {
        printf("error: not a valid MP3 or M4A file: %s\n", path);
        [data release];
        [pool drain];
        return 1;
    }

    printf("File: %s\n", path);
    printf("Format: %s\n", m.format);
    print_string_field("Title", m.title);
    print_string_field("Artist", m.artist);
    print_string_field("Album Artist", m.album_artist);
    print_string_field("Album", m.album);
    print_string_field("Composer", m.composer);
    print_string_field("Genre", m.genre);
    printf("Track: %d/%d\n", m.track_number, m.track_count);
    printf("Disc: %d/%d\n", m.disc_number, m.disc_count);
    printf("Year: %d\n", m.year);
    printf("Compilation: %s\n", m.compilation ? "yes" : "no");
    printf("Explicit rating: %d\n", m.explicit_rating);
    printf("Duration: %llu ms\n", (unsigned long long)m.duration_ms);
    if (m.artwork && m.artwork_size > 0)
        printf("Artwork: %s, %lu bytes\n",
               m.artwork_type == 'p' ? "PNG" : (m.artwork_type == 'j' ? "JPEG" : "unknown"),
               (unsigned long)m.artwork_size);
    else
        printf("Artwork: (none)\n");

    rc = 0;
    mi_metadata_free(&m);
    [data release];
    [pool drain];
    return rc;
}

static int cmd_import(const char *path)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    NSString *nsPath = [NSString stringWithUTF8String:path];
    MIResult *result;
    int rc;

    if (!nsPath) {
        printf("error: invalid path\n");
        [pool drain];
        return 1;
    }
    result = MIImportFile(nsPath);
    if (result && [result success]) {
        printf("OK\n%s\n", [[result message] UTF8String]);
        rc = 0;
    } else {
        printf("FAILED\n%s\n", result ? [[result message] UTF8String] : "Unknown error");
        rc = 1;
    }
    [pool drain];
    return rc;
}

static int cmd_check(void)
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    NSFileManager *fm = [NSFileManager defaultManager];
    id musicLibrary;
    id ml3;
    NSString *mainPath = nil;
    NSString *mediaPath = nil;

    dlopen("/System/Library/PrivateFrameworks/MusicLibrary.framework/MusicLibrary", RTLD_NOW);
    ml3 = (id)NSClassFromString(@"ML3MusicLibrary");
    musicLibrary = (id)NSClassFromString(@"MusicLibrary");

    printf("MusicLibrary class: %s\n", musicLibrary ? "found" : "missing");
    printf("ML3MusicLibrary class: %s\n", ml3 ? "found" : "missing");

    if (ml3 && [ml3 respondsToSelector:@selector(mainLibraryPath)])
        mainPath = [ml3 mainLibraryPath];
    if (musicLibrary && [musicLibrary respondsToSelector:@selector(pathForResourceFileOrFolder:)])
        mediaPath = [musicLibrary pathForResourceFileOrFolder:20];

    printf("mainLibraryPath: %s\n",
           mainPath ? [mainPath UTF8String] : (ml3 ? "(none)" : "(unavailable)"));
    printf("Media directory: %s\n",
           mediaPath ? [mediaPath UTF8String] : (musicLibrary ? "(none)" : "(unavailable)"));

    if (mainPath)
        printf("Library.itdb: %s\n",
               [fm fileExistsAtPath:mainPath] ? "exists" : "missing");
    if (mediaPath) {
        NSString *purchases = [mediaPath stringByAppendingPathComponent:@"Purchases"];
        printf("Purchases directory (%s): %s\n", [purchases UTF8String],
               [fm fileExistsAtPath:purchases] ? "exists" : "missing");
    }
    printf("CLI: /usr/bin/musicimport\n");
    printf("Tweak dylib: %s\n",
           [fm fileExistsAtPath:@"/Library/MobileSubstrate/DynamicLibraries/musicimport.dylib"]
               ? "exists" : "missing");
    printf("Tweak plist: %s\n",
           [fm fileExistsAtPath:@"/Library/MobileSubstrate/DynamicLibraries/musicimport.plist"]
               ? "exists" : "missing");
    printf("iFile binary: %s\n",
           [fm fileExistsAtPath:@"/Applications/iFile.app/iFile4"]
               ? "exists" : "missing");

    [pool drain];
    return 0;
}

int main(int argc, char **argv)
{
    const char *cmd;
    const char *path;

    if (argc < 2) {
        print_usage();
        return 1;
    }
    cmd = argv[1];

    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "--help") == 0 ||
        strcmp(cmd, "-h") == 0) {
        print_usage();
        return 0;
    }
    if (strcmp(cmd, "check") == 0 || strcmp(cmd, "--check") == 0) {
        return cmd_check();
    }
    if (strcmp(cmd, "info") == 0 || strcmp(cmd, "--info") == 0 ||
        strcmp(cmd, "-i") == 0 || strcmp(cmd, "--dry-run") == 0) {
        if (argc < 3) {
            printf("error: missing file path\n");
            return 1;
        }
        return cmd_info(argv[2]);
    }
    if (strcmp(cmd, "import") == 0 || strcmp(cmd, "--import") == 0) {
        if (argc < 3) {
            printf("error: missing file path\n");
            return 1;
        }
        return cmd_import(argv[2]);
    }
    if (cmd[0] == '-') {
        printf("error: unknown option %s\n", cmd);
        print_usage();
        return 1;
    }
    path = cmd;
    return cmd_import(path);
}

#ifndef _MI_FOUNDATION_H
#define _MI_FOUNDATION_H

#include <stddef.h>
#include <objc/runtime.h>

typedef long NSInteger;
typedef unsigned long NSUInteger;
typedef double NSTimeInterval;

@class NSString;
@class NSArray;
@class NSMutableArray;
@class NSDictionary;
@class NSMutableDictionary;
@class NSData;
@class NSDate;
@class NSNumber;
@class NSError;
@class NSURL;

@protocol NSObject
- (BOOL)isEqual:(id)object;
- (NSUInteger)hash;
- (Class)class;
- (BOOL)isKindOfClass:(Class)aClass;
- (BOOL)respondsToSelector:(SEL)aSelector;
- (id)retain;
- (void)release;
- (id)autorelease;
@end

__attribute__((objc_root_class))
@interface NSObject <NSObject> {
    Class isa;
}
+ (id)alloc;
+ (id)new;
+ (Class)class;
- (id)init;
- (void)dealloc;
- (id)copy;
- (id)mutableCopy;
- (id)performSelector:(SEL)aSelector;
- (id)performSelector:(SEL)aSelector withObject:(id)object;
- (void)performSelectorOnMainThread:(SEL)aSelector withObject:(id)arg waitUntilDone:(BOOL)wait;
- (void)performSelectorInBackground:(SEL)aSelector withObject:(id)arg;
@end

@interface NSAutoreleasePool : NSObject
+ (void)addObject:(id)anObject;
- (void)addObject:(id)anObject;
- (void)drain;
@end

@interface NSString : NSObject
+ (id)string;
+ (id)stringWithUTF8String:(const char *)nullTerminatedCString;
+ (id)stringWithFormat:(NSString *)format, ...;
- (id)initWithUTF8String:(const char *)nullTerminatedCString;
- (id)initWithFormat:(NSString *)format, ...;
- (const char *)UTF8String;
- (const char *)fileSystemRepresentation;
- (NSUInteger)length;
- (BOOL)isEqualToString:(NSString *)aString;
- (NSString *)stringByAppendingPathComponent:(NSString *)str;
- (NSString *)stringByAppendingPathExtension:(NSString *)str;
- (NSString *)stringByAppendingString:(NSString *)aString;
- (NSString *)lastPathComponent;
- (NSString *)pathExtension;
- (NSString *)stringByDeletingPathExtension;
- (NSString *)stringByDeletingLastPathComponent;
- (NSString *)uppercaseString;
- (NSString *)lowercaseString;
- (NSString *)stringByExpandingTildeInPath;
- (BOOL)hasPrefix:(NSString *)aString;
- (BOOL)hasSuffix:(NSString *)aString;
- (NSArray *)pathComponents;
@end

@interface NSMutableString : NSString
+ (id)string;
+ (id)stringWithString:(NSString *)aString;
- (void)appendString:(NSString *)aString;
- (void)appendFormat:(NSString *)format, ...;
@end

@interface NSArray : NSObject
+ (id)array;
+ (id)arrayWithObject:(id)anObject;
+ (id)arrayWithObjects:(id)firstObj, ...;
- (NSUInteger)count;
- (id)objectAtIndex:(NSUInteger)index;
- (BOOL)containsObject:(id)anObject;
- (id)lastObject;
@end

@interface NSMutableArray : NSArray
+ (id)array;
+ (id)arrayWithCapacity:(NSUInteger)numItems;
- (void)addObject:(id)anObject;
- (void)addObjectsFromArray:(NSArray *)otherArray;
- (void)removeObject:(id)anObject;
- (void)removeAllObjects;
@end

@interface NSDictionary : NSObject
+ (id)dictionary;
+ (id)dictionaryWithObject:(id)object forKey:(id)key;
+ (id)dictionaryWithDictionary:(NSDictionary *)dict;
- (NSUInteger)count;
- (id)objectForKey:(id)aKey;
- (NSArray *)allKeys;
- (id)valueForKey:(NSString *)key;
@end

@interface NSMutableDictionary : NSDictionary
+ (id)dictionary;
+ (id)dictionaryWithCapacity:(NSUInteger)numItems;
- (void)setObject:(id)anObject forKey:(id)aKey;
- (void)removeObjectForKey:(id)aKey;
- (void)setValue:(id)value forKey:(NSString *)key;
@end

@interface NSNumber : NSObject
+ (NSNumber *)numberWithInt:(int)value;
+ (NSNumber *)numberWithUnsignedInt:(unsigned int)value;
+ (NSNumber *)numberWithLongLong:(long long)value;
+ (NSNumber *)numberWithUnsignedLongLong:(unsigned long long)value;
+ (NSNumber *)numberWithDouble:(double)value;
+ (NSNumber *)numberWithBool:(BOOL)value;
- (int)intValue;
- (unsigned int)unsignedIntValue;
- (long long)longLongValue;
- (double)doubleValue;
- (BOOL)boolValue;
- (NSString *)stringValue;
@end

@interface NSData : NSObject
+ (id)data;
+ (id)dataWithBytes:(const void *)bytes length:(NSUInteger)length;
+ (id)dataWithData:(NSData *)data;
+ (id)dataWithContentsOfFile:(NSString *)path;
+ (id)dataWithContentsOfMappedFile:(NSString *)path;
- (id)initWithContentsOfFile:(NSString *)path;
- (id)initWithContentsOfMappedFile:(NSString *)path;
- (const void *)bytes;
- (NSUInteger)length;
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)useAuxiliaryFile;
@end

@interface NSDate : NSObject
+ (id)date;
- (NSTimeInterval)timeIntervalSinceReferenceDate;
@end

@interface NSError : NSObject
- (NSInteger)code;
- (NSString *)domain;
- (NSString *)localizedDescription;
@end

@interface NSURL : NSObject
+ (id)fileURLWithPath:(NSString *)path;
+ (id)fileURLWithPath:(NSString *)path isDirectory:(BOOL)isDir;
- (NSString *)path;
@end

@interface NSFileManager : NSObject
+ (NSFileManager *)defaultManager;
- (BOOL)fileExistsAtPath:(NSString *)path;
- (BOOL)fileExistsAtPath:(NSString *)path isDirectory:(BOOL *)isDirectory;
- (BOOL)createDirectoryAtPath:(NSString *)path withIntermediateDirectories:(BOOL)createIntermediates attributes:(NSDictionary *)attributes error:(NSError **)error;
- (BOOL)copyItemAtPath:(NSString *)srcPath toPath:(NSString *)dstPath error:(NSError **)error;
- (BOOL)removeItemAtPath:(NSString *)path error:(NSError **)error;
- (NSDictionary *)attributesOfItemAtPath:(NSString *)path error:(NSError **)error;
- (NSArray *)subpathsAtPath:(NSString *)path;
@end

@interface NSThread : NSObject
+ (void)detachNewThreadSelector:(SEL)selector toTarget:(id)target withObject:(id)argument;
+ (void)sleepForTimeInterval:(NSTimeInterval)ti;
+ (NSThread *)currentThread;
@end

/* Core Foundation toll-free bridge helper symbols used by some APIs. */
extern const void *kCFBooleanTrue;

NSString *NSHomeDirectory(void);
NSString *NSTemporaryDirectory(void);
Class NSClassFromString(NSString *aClassName);
NSString *NSStringFromClass(Class aClass);
NSString *NSStringFromSelector(SEL aSelector);
SEL NSSelectorFromString(NSString *aSelectorName);
void NSLog(NSString *format, ...);

#endif

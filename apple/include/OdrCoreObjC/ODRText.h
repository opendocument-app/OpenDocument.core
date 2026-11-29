#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@class ODRDecodedFile;
@class ODRDocument;
@class ODRLogger;

/// Translating to plain text — `odr::text`: the text in reading order, for
/// speech or search. `ODRFileTypeCapabilities.translateText` says which file
/// types write any.
NS_SWIFT_NAME(TextTranslator)
@interface ODRTextTranslator : NSObject

/// The text of a decoded file, dispatching on what it decoded to.
+ (nullable NSString *)translateFile:(ODRDecodedFile *)file
                               error:(NSError **)error
    NS_SWIFT_NAME(translate(file:));
+ (nullable NSString *)translateFile:(ODRDecodedFile *)file
                              logger:(ODRLogger *)logger
                               error:(NSError **)error
    NS_SWIFT_NAME(translate(file:logger:));

/// The text of an already-decoded document.
+ (nullable NSString *)translateDocument:(ODRDocument *)document
                                   error:(NSError **)error
    NS_SWIFT_NAME(translate(document:));

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

@end

NS_ASSUME_NONNULL_END

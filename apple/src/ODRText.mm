#import <OdrCoreObjC/ODRText.h>

#import <OdrCoreObjC/ODRDocument.h>
#import <OdrCoreObjC/ODRFile.h>
#import <OdrCoreObjC/ODRLogger.h>

#import "ODRInternal.h"
#import "ODRPrivate.h"

#include <odr/text.hpp>

using odr::apple::guarded;
using odr::apple::to_nsstring;

@implementation ODRTextTranslator

+ (nullable NSString *)translateFile:(ODRDecodedFile *)file
                               error:(NSError **)error {
  return [ODRTextTranslator translateFile:file
                                   logger:ODRLogger.null
                                    error:error];
}

+ (nullable NSString *)translateFile:(ODRDecodedFile *)file
                              logger:(ODRLogger *)logger
                               error:(NSError **)error {
  return guarded(error, [&]() -> NSString * {
    return to_nsstring(odr::text::translate(file.handle, logger.handle));
  });
}

+ (nullable NSString *)translateDocument:(ODRDocument *)document
                                   error:(NSError **)error {
  return guarded(error, [&]() -> NSString * {
    return to_nsstring(odr::text::translate(document.handle));
  });
}

@end

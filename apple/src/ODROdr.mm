#import <OdrCoreObjC/ODROdr.h>

#import "ODRInternal.h"
#import "ODRPrivate.h"

#include <odr/odr.hpp>
#include <odr/pdf.hpp>

#include <span>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

using odr::apple::guarded;
using odr::apple::guarded_value;
using odr::apple::to_nsdata;
using odr::apple::to_nsstring;
using odr::apple::to_string;

namespace {

NSArray<NSString *> *to_nsarray(std::span<const std::string_view> strings) {
  NSMutableArray<NSString *> *const result =
      [NSMutableArray arrayWithCapacity:strings.size()];
  for (const std::string_view string : strings) {
    [result addObject:to_nsstring(string)];
  }
  return result;
}

} // namespace

@implementation ODROdr

+ (NSString *)libraryVersion {
  return guarded_value([&] { return odr::apple::to_nsstring(odr::version()); },
                       @"");
}

+ (NSString *)commitHash {
  return guarded_value(
      [&] { return odr::apple::to_nsstring(odr::commit_hash()); }, @"");
}

+ (BOOL)isDirty {
  return odr::is_dirty() ? YES : NO;
}

+ (BOOL)isDebug {
  return odr::is_debug() ? YES : NO;
}

+ (NSString *)identification {
  return guarded_value([&] { return odr::apple::to_nsstring(odr::identify()); },
                       @"");
}

+ (NSArray<NSNumber *> *)allFileTypes {
  return guarded_value(
      [&]() -> NSArray<NSNumber *> * {
        const std::span<const odr::FileType> types = odr::all_file_types();
        NSMutableArray<NSNumber *> *const result =
            [NSMutableArray arrayWithCapacity:types.size()];
        for (const odr::FileType type : types) {
          [result addObject:@(static_cast<NSInteger>(type))];
        }
        return result;
      },
      @[]);
}

+ (ODRFileType)fileTypeForExtension:(NSString *)extension {
  return guarded_value(
      [&] {
        return static_cast<ODRFileType>(
            odr::file_type_by_file_extension(to_string(extension)));
      },
      ODRFileTypeUnknown);
}

+ (NSArray<NSString *> *)extensionsForFileType:(ODRFileType)type {
  return guarded_value(
      [&] {
        return to_nsarray(odr::file_extensions_by_file_type(
            static_cast<odr::FileType>(type)));
      },
      @[]);
}

+ (nullable NSString *)extensionForFileType:(ODRFileType)type
                                      error:(NSError **)error {
  return guarded(error, [&]() -> NSString * {
    return to_nsstring(
        odr::file_extension_by_file_type(static_cast<odr::FileType>(type)));
  });
}

+ (ODRFileType)fileTypeForMimetype:(NSString *)mimetype {
  return guarded_value(
      [&] {
        return static_cast<ODRFileType>(
            odr::file_type_by_mimetype(to_string(mimetype)));
      },
      ODRFileTypeUnknown);
}

+ (NSArray<NSString *> *)mimetypesForFileType:(ODRFileType)type {
  return guarded_value(
      [&] {
        return to_nsarray(
            odr::mimetypes_by_file_type(static_cast<odr::FileType>(type)));
      },
      @[]);
}

+ (nullable NSString *)mimetypeForFileType:(ODRFileType)type
                                     error:(NSError **)error {
  return guarded(error, [&]() -> NSString * {
    return to_nsstring(
        odr::mimetype_by_file_type(static_cast<odr::FileType>(type)));
  });
}

+ (ODRFileCategory)fileCategoryForFileType:(ODRFileType)type {
  return guarded_value(
      [&] {
        return static_cast<ODRFileCategory>(
            odr::file_category_by_file_type(static_cast<odr::FileType>(type)));
      },
      ODRFileCategoryUnknown);
}

+ (ODRDocumentType)documentTypeForFileType:(ODRFileType)type {
  return guarded_value(
      [&] {
        return static_cast<ODRDocumentType>(
            odr::document_type_by_file_type(static_cast<odr::FileType>(type)));
      },
      ODRDocumentTypeUnknown);
}

+ (ODRFileTypeCapabilities *)capabilitiesForFileType:(ODRFileType)type {
  return guarded_value(
      [&]() -> ODRFileTypeCapabilities * {
        return [ODRFileTypeCapabilities
            capabilitiesWithHandle:odr::capabilities_by_file_type(
                                       static_cast<odr::FileType>(type))];
      },
      nil);
}

+ (NSArray<NSNumber *> *)allTextEncodings {
  return guarded_value(
      [&]() -> NSArray<NSNumber *> * {
        const std::span<const odr::TextEncoding> encodings =
            odr::all_text_encodings();
        NSMutableArray<NSNumber *> *const result =
            [NSMutableArray arrayWithCapacity:encodings.size()];
        for (const odr::TextEncoding encoding : encodings) {
          [result addObject:@(static_cast<NSInteger>(encoding))];
        }
        return result;
      },
      @[]);
}

+ (nullable NSString *)stringForTextEncoding:(ODRTextEncoding)encoding {
  // throws for `unknown`, which has no name; nil says so without an NSError
  return guarded_value(
      [&]() -> NSString * {
        return to_nsstring(std::string(odr::text_encoding_to_string(
            static_cast<odr::TextEncoding>(encoding))));
      },
      nil);
}

+ (ODRTextEncoding)textEncodingForName:(NSString *)name {
  return guarded_value(
      [&] {
        return static_cast<ODRTextEncoding>(
            odr::text_encoding_by_name(to_string(name)));
      },
      ODRTextEncodingUnknown);
}

+ (NSArray<NSString *> *)namesForTextEncoding:(ODRTextEncoding)encoding {
  return guarded_value(
      [&] {
        return to_nsarray(
            odr::text_encoding_names(static_cast<odr::TextEncoding>(encoding)));
      },
      @[]);
}

+ (BOOL)isDecodableTextEncoding:(ODRTextEncoding)encoding {
  return guarded_value(
      [&] {
        return odr::text_encoding_is_decodable(
                   static_cast<odr::TextEncoding>(encoding))
                   ? YES
                   : NO;
      },
      NO);
}

+ (NSString *)stringForFileType:(ODRFileType)type {
  return guarded_value(
      [&] {
        return to_nsstring(
            odr::file_type_to_string(static_cast<odr::FileType>(type)));
      },
      @"");
}

+ (NSString *)stringForFileCategory:(ODRFileCategory)category {
  return guarded_value(
      [&] {
        return to_nsstring(odr::file_category_to_string(
            static_cast<odr::FileCategory>(category)));
      },
      @"");
}

+ (NSString *)stringForDocumentType:(ODRDocumentType)type {
  return guarded_value(
      [&] {
        return to_nsstring(
            odr::document_type_to_string(static_cast<odr::DocumentType>(type)));
      },
      @"");
}

+ (nullable NSData *)writePdf:(NSArray<ODRPdfPageEdit *> *)pages
                        error:(NSError **)error {
  return guarded(error, [&]() -> NSData * {
    std::vector<odr::PdfPageEdit> edits;
    edits.reserve(pages.count);
    for (ODRPdfPageEdit *const page in pages) {
      edits.push_back(page.handle);
    }
    std::ostringstream out;
    odr::write_pdf(edits, out);
    return to_nsdata(std::move(out).str());
  });
}

@end

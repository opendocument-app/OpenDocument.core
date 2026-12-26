#import <OdrCoreObjC/ODRPdf.h>

#import "ODRInternal.h"
#import "ODRPrivate.h"

#include <odr/pdf.hpp>

#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

using odr::apple::guarded;
using odr::apple::guarded_value;
using odr::apple::to_nsdata;
using odr::apple::to_nsstring;
using odr::apple::to_string;

ODR_SAME_ENUM(ODRPdfObjectTypeNull, odr::PdfObjectType::null);
ODR_SAME_ENUM(ODRPdfObjectTypeBoolean, odr::PdfObjectType::boolean);
ODR_SAME_ENUM(ODRPdfObjectTypeInteger, odr::PdfObjectType::integer);
ODR_SAME_ENUM(ODRPdfObjectTypeReal, odr::PdfObjectType::real);
ODR_SAME_ENUM(ODRPdfObjectTypeString, odr::PdfObjectType::string);
ODR_SAME_ENUM(ODRPdfObjectTypeName, odr::PdfObjectType::name);
ODR_SAME_ENUM(ODRPdfObjectTypeArray, odr::PdfObjectType::array);
ODR_SAME_ENUM(ODRPdfObjectTypeDictionary, odr::PdfObjectType::dictionary);
ODR_SAME_ENUM(ODRPdfObjectTypeReference, odr::PdfObjectType::reference);
ODR_SAME_ENUM(ODRPdfTextRenderingModeFill, odr::PdfTextRenderingMode::fill);
ODR_SAME_ENUM(ODRPdfTextRenderingModeStroke, odr::PdfTextRenderingMode::stroke);
ODR_SAME_ENUM(ODRPdfTextRenderingModeFillStroke,
              odr::PdfTextRenderingMode::fill_stroke);
ODR_SAME_ENUM(ODRPdfTextRenderingModeInvisible,
              odr::PdfTextRenderingMode::invisible);
ODR_SAME_ENUM(ODRPdfTextRenderingModeFillClip,
              odr::PdfTextRenderingMode::fill_clip);
ODR_SAME_ENUM(ODRPdfTextRenderingModeStrokeClip,
              odr::PdfTextRenderingMode::stroke_clip);
ODR_SAME_ENUM(ODRPdfTextRenderingModeFillStrokeClip,
              odr::PdfTextRenderingMode::fill_stroke_clip);
ODR_SAME_ENUM(ODRPdfTextRenderingModeClip, odr::PdfTextRenderingMode::clip);
ODR_SAME_ENUM(ODRPdfLineCapButt, odr::PdfLineCap::butt);
ODR_SAME_ENUM(ODRPdfLineCapRound, odr::PdfLineCap::round);
ODR_SAME_ENUM(ODRPdfLineCapProjectingSquare,
              odr::PdfLineCap::projecting_square);
ODR_SAME_ENUM(ODRPdfLineJoinMiter, odr::PdfLineJoin::miter);
ODR_SAME_ENUM(ODRPdfLineJoinRound, odr::PdfLineJoin::round);
ODR_SAME_ENUM(ODRPdfLineJoinBevel, odr::PdfLineJoin::bevel);
ODR_SAME_ENUM(ODRPdfPathSegmentTypeLine, odr::PdfPathSegmentType::line);
ODR_SAME_ENUM(ODRPdfPathSegmentTypeCubic, odr::PdfPathSegmentType::cubic);

@interface ODRPdfSubpath ()
+ (instancetype)subpathWithHandle:(const odr::PdfSubpath &)handle;
@end

@interface ODRPdfObject ()
+ (instancetype)objectWithHandle:(odr::PdfObject)handle;
@end

@interface ODRPdfFont ()
+ (instancetype)fontWithHandle:(odr::PdfFont)handle;
@end

@interface ODRPdfImage ()
+ (instancetype)imageWithHandle:(odr::PdfImage)handle;
@end

@interface ODRPdfContent ()
+ (instancetype)contentWithHandle:(odr::PdfContent)handle;
- (const odr::PdfContent &)handle;
@end

@interface ODRPdfAnnotation ()
+ (instancetype)annotationWithHandle:(odr::PdfAnnotation)handle;
@end

@interface ODRPdfPage ()
+ (instancetype)pageWithHandle:(odr::PdfPage)handle;
- (const odr::PdfPage &)handle;
@end

@interface ODRPdfPageEdit ()
+ (instancetype)editWithHandle:(odr::PdfPageEdit)handle;
@end

namespace {

ODRPdfObjectReference make_reference(const odr::PdfObjectReference &value) {
  return ODRPdfObjectReference{.objectId = value.id,
                               .generation = value.generation};
}

ODRPdfRect make_rect(const odr::PdfRect &value) {
  return ODRPdfRect{
      .x1 = value.x1, .y1 = value.y1, .x2 = value.x2, .y2 = value.y2};
}

ODRPdfMatrix make_matrix(const odr::PdfMatrix &value) {
  return ODRPdfMatrix{.a = value.a,
                      .b = value.b,
                      .c = value.c,
                      .d = value.d,
                      .e = value.e,
                      .f = value.f};
}

ODRPdfPoint make_point(const odr::PdfPoint &value) {
  return ODRPdfPoint{.x = value.x, .y = value.y};
}

ODRColor make_color(const odr::Color &color) {
  return ODRColorMake(color.red, color.green, color.blue, color.alpha);
}

template <typename T> NSValue *box(const T &value) {
  return [NSValue valueWithBytes:&value objCType:@encode(T)];
}

NSArray<ODRPdfContent *> *wrap_contents(std::vector<odr::PdfContent> content);

} // namespace

#pragma mark - ODRPdfSubpath

@implementation ODRPdfSubpath {
  ODRPdfPoint _start;
  NSArray<NSValue *> *_segments;
  BOOL _closed;
}

+ (instancetype)subpathWithHandle:(const odr::PdfSubpath &)handle {
  ODRPdfSubpath *const result = [[ODRPdfSubpath alloc] init];
  result->_start = make_point(handle.start);
  NSMutableArray<NSValue *> *const segments =
      [NSMutableArray arrayWithCapacity:handle.segments.size()];
  for (const odr::PdfPathSegment &segment : handle.segments) {
    const ODRPdfPathSegment value{
        .type = static_cast<ODRPdfPathSegmentType>(segment.type),
        .control1 = make_point(segment.control1),
        .control2 = make_point(segment.control2),
        .end = make_point(segment.end)};
    [segments addObject:box(value)];
  }
  result->_segments = segments;
  result->_closed = handle.closed ? YES : NO;
  return result;
}

- (ODRPdfPoint)start {
  return _start;
}
- (NSArray<NSValue *> *)segments {
  return _segments;
}
- (BOOL)closed {
  return _closed;
}

@end

#pragma mark - ODRPdfObject

@implementation ODRPdfObject {
  std::optional<odr::PdfObject> _handle;
}

+ (instancetype)objectWithHandle:(odr::PdfObject)handle {
  ODRPdfObject *const result = [[ODRPdfObject alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (ODRPdfObjectType)type {
  return guarded_value(
      [&] { return static_cast<ODRPdfObjectType>(_handle->type()); },
      ODRPdfObjectTypeNull);
}

- (BOOL)isNull {
  return guarded_value([&] { return _handle->is_null() ? YES : NO; }, YES);
}

- (BOOL)asBooleanWithError:(NSError **)error {
  return guarded(error, [&] { return _handle->as_boolean() ? YES : NO; });
}

- (int64_t)asIntegerWithError:(NSError **)error {
  return guarded(error, [&] { return _handle->as_integer(); });
}

- (double)asRealWithError:(NSError **)error {
  return guarded(error, [&] { return _handle->as_real(); });
}

- (nullable NSData *)asStringWithError:(NSError **)error {
  return guarded(error, [&] { return to_nsdata(_handle->as_string()); });
}

- (nullable NSString *)asNameWithError:(NSError **)error {
  return guarded(error, [&] { return to_nsstring(_handle->as_name()); });
}

- (ODRPdfObjectReference)asReferenceWithError:(NSError **)error {
  return guarded(error,
                 [&] { return make_reference(_handle->as_reference()); });
}

- (NSInteger)sizeWithError:(NSError **)error {
  return guarded(error,
                 [&] { return static_cast<NSInteger>(_handle->size()); });
}

- (nullable ODRPdfObject *)atIndex:(NSInteger)index error:(NSError **)error {
  return guarded(error, [&]() -> ODRPdfObject * {
    if (index < 0) {
      throw std::out_of_range("negative array index");
    }
    return [ODRPdfObject
        objectWithHandle:_handle->at(static_cast<std::size_t>(index))];
  });
}

- (nullable NSArray<NSString *> *)keysWithError:(NSError **)error {
  return guarded(error, [&]() -> NSArray<NSString *> * {
    NSMutableArray<NSString *> *const result = [NSMutableArray array];
    for (const std::string &key : _handle->keys()) {
      [result addObject:to_nsstring(key)];
    }
    return result;
  });
}

- (BOOL)hasKey:(NSString *)key error:(NSError **)error {
  return guarded(error,
                 [&] { return _handle->has_key(to_string(key)) ? YES : NO; });
}

- (nullable ODRPdfObject *)get:(NSString *)key error:(NSError **)error {
  return guarded(error, [&] {
    return [ODRPdfObject objectWithHandle:_handle->get(to_string(key))];
  });
}

- (nullable ODRPdfObject *)resolveWithError:(NSError **)error {
  return guarded(error, [&] {
    return [ODRPdfObject objectWithHandle:_handle->resolve()];
  });
}

@end

#pragma mark - ODRPdfFont

@implementation ODRPdfFont {
  std::optional<odr::PdfFont> _handle;
}

+ (instancetype)fontWithHandle:(odr::PdfFont)handle {
  ODRPdfFont *const result = [[ODRPdfFont alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (BOOL)isEqual:(id)other {
  return [other isKindOfClass:[ODRPdfFont class]] &&
         *_handle == *static_cast<ODRPdfFont *>(other)->_handle;
}

- (NSUInteger)hash {
  return guarded_value(
      [&]() -> NSUInteger {
        return _handle->has_reference() ? _handle->reference().hash() : 0;
      },
      0);
}

- (nullable NSValue *)reference {
  return guarded_value(
      [&]() -> NSValue * {
        return _handle->has_reference()
                   ? box(make_reference(_handle->reference()))
                   : nil;
      },
      nil);
}

- (NSString *)subtype {
  return guarded_value([&] { return to_nsstring(_handle->subtype()); }, @"");
}

- (nullable NSString *)name {
  return guarded_value(
      [&]() -> NSString * {
        return _handle->has_name() ? to_nsstring(_handle->name()) : nil;
      },
      nil);
}

- (BOOL)isEmbedded {
  return _handle->is_embedded() ? YES : NO;
}

- (nullable ODRPdfObject *)objectWithError:(NSError **)error {
  return guarded(
      error, [&] { return [ODRPdfObject objectWithHandle:_handle->object()]; });
}

@end

#pragma mark - ODRPdfImage

@implementation ODRPdfImage {
  std::optional<odr::PdfImage> _handle;
}

+ (instancetype)imageWithHandle:(odr::PdfImage)handle {
  ODRPdfImage *const result = [[ODRPdfImage alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (BOOL)isEqual:(id)other {
  return [other isKindOfClass:[ODRPdfImage class]] &&
         *_handle == *static_cast<ODRPdfImage *>(other)->_handle;
}

- (NSUInteger)hash {
  return _handle->reference().hash();
}

- (ODRPdfObjectReference)reference {
  return make_reference(_handle->reference());
}

- (int64_t)width {
  return guarded_value([&] { return _handle->width(); }, int64_t{0});
}

- (int64_t)height {
  return guarded_value([&] { return _handle->height(); }, int64_t{0});
}

- (NSData *)data {
  return guarded_value([&] { return to_nsdata(_handle->data()); },
                       [NSData data]);
}

- (NSString *)mimeType {
  return guarded_value([&] { return to_nsstring(_handle->mime_type()); }, @"");
}

- (nullable ODRPdfObject *)objectWithError:(NSError **)error {
  return guarded(
      error, [&] { return [ODRPdfObject objectWithHandle:_handle->object()]; });
}

@end

#pragma mark - ODRPdfContent

@implementation ODRPdfContent {
  std::optional<odr::PdfContent> _handle;
}

+ (instancetype)contentWithHandle:(odr::PdfContent)handle {
  struct Kind {
    Class operator()(const odr::PdfText &) const { return [ODRPdfText class]; }
    Class operator()(const odr::PdfPath &) const { return [ODRPdfPath class]; }
    Class operator()(const odr::PdfImageDraw &) const {
      return [ODRPdfImageDraw class];
    }
    Class operator()(const odr::PdfShadingFill &) const {
      return [ODRPdfShadingFill class];
    }
    Class operator()(const odr::PdfGroup &) const {
      return [ODRPdfGroup class];
    }
  };
  ODRPdfContent *const result = [[std::visit(Kind{}, handle) alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (const odr::PdfContent &)handle {
  return *_handle;
}

@end

namespace {

template <typename T> const T &content_of(ODRPdfContent *content) {
  return std::get<T>([content handle]);
}

NSArray<ODRPdfContent *> *wrap_contents(std::vector<odr::PdfContent> content) {
  NSMutableArray<ODRPdfContent *> *const result =
      [NSMutableArray arrayWithCapacity:content.size()];
  for (odr::PdfContent &item : content) {
    [result addObject:[ODRPdfContent contentWithHandle:std::move(item)]];
  }
  return result;
}

} // namespace

@implementation ODRPdfText

- (const odr::PdfText &)text_ {
  return content_of<odr::PdfText>(self);
}

- (ODRPdfMatrix)transform {
  return make_matrix(self.text_.transform());
}
- (nullable ODRPdfFont *)font {
  return guarded_value(
      [&]() -> ODRPdfFont * {
        return self.text_.has_font()
                   ? [ODRPdfFont fontWithHandle:self.text_.font()]
                   : nil;
      },
      nil);
}
- (double)size {
  return self.text_.size();
}
- (NSString *)text {
  return to_nsstring(self.text_.text());
}
- (double)width {
  return self.text_.width();
}
- (ODRPdfTextRenderingMode)renderingMode {
  return static_cast<ODRPdfTextRenderingMode>(self.text_.rendering_mode());
}
- (ODRColor)fillColor {
  return make_color(self.text_.fill_color());
}
- (ODRColor)strokeColor {
  return make_color(self.text_.stroke_color());
}
- (double)fillAlpha {
  return self.text_.fill_alpha();
}
- (double)strokeAlpha {
  return self.text_.stroke_alpha();
}

@end

@implementation ODRPdfPath

- (const odr::PdfPath &)path_ {
  return content_of<odr::PdfPath>(self);
}

- (NSArray<ODRPdfSubpath *> *)subpaths {
  NSMutableArray<ODRPdfSubpath *> *const result = [NSMutableArray array];
  for (const odr::PdfSubpath &subpath : self.path_.subpaths()) {
    [result addObject:[ODRPdfSubpath subpathWithHandle:subpath]];
  }
  return result;
}
- (BOOL)fill {
  return self.path_.fill() ? YES : NO;
}
- (BOOL)stroke {
  return self.path_.stroke() ? YES : NO;
}
- (BOOL)evenOdd {
  return self.path_.even_odd() ? YES : NO;
}
- (BOOL)hasFillPattern {
  return self.path_.has_fill_pattern() ? YES : NO;
}
- (ODRColor)fillColor {
  return make_color(self.path_.fill_color());
}
- (ODRColor)strokeColor {
  return make_color(self.path_.stroke_color());
}
- (double)fillAlpha {
  return self.path_.fill_alpha();
}
- (double)strokeAlpha {
  return self.path_.stroke_alpha();
}
- (double)lineWidth {
  return self.path_.line_width();
}
- (ODRPdfLineCap)lineCap {
  return static_cast<ODRPdfLineCap>(self.path_.line_cap());
}
- (ODRPdfLineJoin)lineJoin {
  return static_cast<ODRPdfLineJoin>(self.path_.line_join());
}
- (double)miterLimit {
  return self.path_.miter_limit();
}
- (NSArray<NSNumber *> *)dashArray {
  NSMutableArray<NSNumber *> *const result = [NSMutableArray array];
  for (const double dash : self.path_.dash_array()) {
    [result addObject:@(dash)];
  }
  return result;
}
- (double)dashPhase {
  return self.path_.dash_phase();
}

@end

@implementation ODRPdfImageDraw

- (const odr::PdfImageDraw &)draw_ {
  return content_of<odr::PdfImageDraw>(self);
}

- (ODRPdfMatrix)transform {
  return make_matrix(self.draw_.transform());
}
- (double)alpha {
  return self.draw_.alpha();
}
- (NSData *)data {
  return to_nsdata(self.draw_.data());
}
- (NSString *)mimeType {
  return to_nsstring(self.draw_.mime_type());
}
- (nullable ODRPdfImage *)image {
  return guarded_value(
      [&]() -> ODRPdfImage * {
        return self.draw_.has_image()
                   ? [ODRPdfImage imageWithHandle:self.draw_.image()]
                   : nil;
      },
      nil);
}

@end

@implementation ODRPdfShadingFill

- (ODRPdfMatrix)transform {
  return make_matrix(content_of<odr::PdfShadingFill>(self).transform());
}
- (double)alpha {
  return content_of<odr::PdfShadingFill>(self).alpha();
}

@end

@implementation ODRPdfGroup

- (NSArray<ODRPdfContent *> *)content {
  return wrap_contents(content_of<odr::PdfGroup>(self).content());
}
- (double)alpha {
  return content_of<odr::PdfGroup>(self).alpha();
}

@end

#pragma mark - ODRPdfAnnotation

@implementation ODRPdfAnnotation {
  std::optional<odr::PdfAnnotation> _handle;
}

+ (instancetype)annotationWithHandle:(odr::PdfAnnotation)handle {
  ODRPdfAnnotation *const result = [[ODRPdfAnnotation alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (BOOL)isEqual:(id)other {
  return [other isKindOfClass:[ODRPdfAnnotation class]] &&
         *_handle == *static_cast<ODRPdfAnnotation *>(other)->_handle;
}

- (NSUInteger)hash {
  return guarded_value(
      [&]() -> NSUInteger {
        return _handle->has_reference() ? _handle->reference().hash() : 0;
      },
      0);
}

- (nullable NSValue *)reference {
  return guarded_value(
      [&]() -> NSValue * {
        return _handle->has_reference()
                   ? box(make_reference(_handle->reference()))
                   : nil;
      },
      nil);
}

- (NSString *)subtype {
  return guarded_value([&] { return to_nsstring(_handle->subtype()); }, @"");
}

- (nullable NSValue *)rect {
  return guarded_value(
      [&]() -> NSValue * {
        return _handle->has_rect() ? box(make_rect(_handle->rect())) : nil;
      },
      nil);
}

- (nullable NSString *)contents {
  return guarded_value(
      [&]() -> NSString * {
        return _handle->has_contents() ? to_nsstring(_handle->contents()) : nil;
      },
      nil);
}

- (nullable NSValue *)color {
  return guarded_value(
      [&]() -> NSValue * {
        return _handle->has_color() ? box(make_color(_handle->color())) : nil;
      },
      nil);
}

- (nullable NSArray<ODRPdfContent *> *)contentWithError:(NSError **)error {
  return guarded(error, [&] { return wrap_contents(_handle->content()); });
}

- (nullable ODRPdfObject *)objectWithError:(NSError **)error {
  return guarded(
      error, [&] { return [ODRPdfObject objectWithHandle:_handle->object()]; });
}

@end

#pragma mark - ODRPdfPage

@implementation ODRPdfPage {
  std::optional<odr::PdfPage> _handle;
}

+ (instancetype)pageWithHandle:(odr::PdfPage)handle {
  ODRPdfPage *const result = [[ODRPdfPage alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (const odr::PdfPage &)handle {
  return *_handle;
}

- (BOOL)isEqual:(id)other {
  return [other isKindOfClass:[ODRPdfPage class]] &&
         *_handle == *static_cast<ODRPdfPage *>(other)->_handle;
}

- (NSUInteger)hash {
  return _handle->index();
}

- (NSInteger)index {
  return static_cast<NSInteger>(_handle->index());
}

- (ODRPdfObjectReference)reference {
  return make_reference(_handle->reference());
}

- (ODRPdfRect)mediaBox {
  return make_rect(_handle->media_box());
}

- (ODRPdfRect)cropBox {
  return make_rect(_handle->crop_box());
}

- (int32_t)rotation {
  return _handle->rotation();
}

- (nullable NSArray<ODRPdfAnnotation *> *)annotationsWithError:
    (NSError **)error {
  return guarded(error, [&]() -> NSArray<ODRPdfAnnotation *> * {
    NSMutableArray<ODRPdfAnnotation *> *const result = [NSMutableArray array];
    for (odr::PdfAnnotation &annotation : _handle->annotations()) {
      [result addObject:[ODRPdfAnnotation
                            annotationWithHandle:std::move(annotation)]];
    }
    return result;
  });
}

- (nullable NSArray<ODRPdfFont *> *)fontsWithError:(NSError **)error {
  return guarded(error, [&]() -> NSArray<ODRPdfFont *> * {
    NSMutableArray<ODRPdfFont *> *const result = [NSMutableArray array];
    for (odr::PdfFont &font : _handle->fonts()) {
      [result addObject:[ODRPdfFont fontWithHandle:std::move(font)]];
    }
    return result;
  });
}

- (nullable NSArray<ODRPdfImage *> *)imagesWithError:(NSError **)error {
  return guarded(error, [&]() -> NSArray<ODRPdfImage *> * {
    NSMutableArray<ODRPdfImage *> *const result = [NSMutableArray array];
    for (odr::PdfImage &image : _handle->images()) {
      [result addObject:[ODRPdfImage imageWithHandle:std::move(image)]];
    }
    return result;
  });
}

- (nullable NSArray<ODRPdfContent *> *)contentWithError:(NSError **)error {
  return guarded(error, [&] { return wrap_contents(_handle->content()); });
}

- (nullable ODRPdfObject *)objectWithError:(NSError **)error {
  return guarded(
      error, [&] { return [ODRPdfObject objectWithHandle:_handle->object()]; });
}

@end

#pragma mark - ODRPdfDocument

@implementation ODRPdfDocument {
  std::optional<odr::PdfDocument> _handle;
}

+ (instancetype)documentWithHandle:(odr::PdfDocument)handle {
  ODRPdfDocument *const result = [[ODRPdfDocument alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (NSInteger)pageCount {
  return static_cast<NSInteger>(_handle->page_count());
}

- (nullable ODRPdfPage *)pageAtIndex:(NSInteger)index error:(NSError **)error {
  return guarded(error, [&]() -> ODRPdfPage * {
    if (index < 0) {
      throw std::out_of_range("negative page index");
    }
    return [ODRPdfPage
        pageWithHandle:_handle->page(static_cast<std::size_t>(index))];
  });
}

- (nullable NSArray<ODRPdfPage *> *)pagesWithError:(NSError **)error {
  return guarded(error, [&]() -> NSArray<ODRPdfPage *> * {
    NSMutableArray<ODRPdfPage *> *const result = [NSMutableArray array];
    for (odr::PdfPage &page : _handle->pages()) {
      [result addObject:[ODRPdfPage pageWithHandle:std::move(page)]];
    }
    return result;
  });
}

- (nullable ODRPdfObject *)trailerWithError:(NSError **)error {
  return guarded(error, [&] {
    return [ODRPdfObject objectWithHandle:_handle->trailer()];
  });
}

- (nullable ODRPdfObject *)catalogWithError:(NSError **)error {
  return guarded(error, [&] {
    return [ODRPdfObject objectWithHandle:_handle->catalog()];
  });
}

- (nullable ODRPdfObject *)object:(ODRPdfObjectReference)reference
                            error:(NSError **)error {
  return guarded(error, [&] {
    return [ODRPdfObject
        objectWithHandle:_handle->object(odr::PdfObjectReference(
                             reference.objectId, reference.generation))];
  });
}

@end

#pragma mark - ODRPdfPageEdit

@implementation ODRPdfPageEdit {
  std::optional<odr::PdfPageEdit> _handle;
}

+ (instancetype)editWithHandle:(odr::PdfPageEdit)handle {
  ODRPdfPageEdit *const result = [[ODRPdfPageEdit alloc] init];
  result->_handle = std::move(handle);
  return result;
}

+ (instancetype)editWithPage:(ODRPdfPage *)page {
  return [ODRPdfPageEdit editWithHandle:odr::PdfPageEdit::of(page.handle)];
}

+ (instancetype)blank {
  return [ODRPdfPageEdit editWithHandle:odr::PdfPageEdit::blank()];
}

- (const odr::PdfPageEdit &)handle {
  return *_handle;
}

- (instancetype)rotated:(int32_t)degrees {
  return [ODRPdfPageEdit editWithHandle:_handle->rotated(degrees)];
}

- (nullable ODRPdfPage *)page {
  return _handle->is_blank() ? nil
                             : [ODRPdfPage pageWithHandle:_handle->page()];
}

- (int32_t)rotation {
  return _handle->rotation();
}

@end

#import <OdrCoreObjC/ODRDocument.h>

#import "ODRInternal.h"
#import "ODRPrivate.h"

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/odr.hpp>

#include <optional>
#include <sstream>
#include <string>
#include <vector>

using odr::apple::guarded;
using odr::apple::guarded_value;
using odr::apple::to_string;

namespace {

std::string bytes_of(NSData *data) {
  return {static_cast<const char *>(data.bytes), data.length};
}

std::vector<double> doubles_of(NSArray<NSNumber *> *values) {
  std::vector<double> result;
  result.reserve(values.count);
  for (NSNumber *const value in values) {
    result.push_back(value.doubleValue);
  }
  return result;
}

} // namespace

@implementation ODRSheetPosition

- (instancetype)initWithSheet:(uint32_t)sheet
                       column:(uint32_t)column
                          row:(uint32_t)row {
  if ((self = [super init])) {
    _sheet = sheet;
    _column = column;
    _row = row;
  }
  return self;
}

- (BOOL)isEqual:(id)other {
  if (![other isKindOfClass:[ODRSheetPosition class]]) {
    return NO;
  }
  ODRSheetPosition *const position = other;
  return _sheet == position.sheet && _column == position.column &&
         _row == position.row;
}

- (NSUInteger)hash {
  return (_sheet * 31u + _column) * 31u + _row;
}

- (NSString *)description {
  return
      [NSString stringWithFormat:@"SheetPosition(sheet=%u, column=%u, row=%u)",
                                 _sheet, _column, _row];
}

@end

@interface ODRRefusedEdit ()
- (instancetype)initWithEdit:(const odr::RefusedEdit &)edit;
@end

@implementation ODRRefusedEdit

- (instancetype)initWithEdit:(const odr::RefusedEdit &)edit {
  if ((self = [super init])) {
    _index = edit.index();
    _op = odr::apple::to_nsstring(edit.op());
    _message = odr::apple::to_nsstring(edit.message());
  }
  return self;
}

@end

@interface ODRRecalculation ()
- (instancetype)initWithResult:(const odr::Recalculation &)result;
@end

@implementation ODRRecalculation

- (instancetype)initWithResult:(const odr::Recalculation &)result {
  if ((self = [super init])) {
    const auto list = [](const std::vector<odr::SheetPosition> &positions) {
      NSMutableArray<ODRSheetPosition *> *const array =
          [NSMutableArray arrayWithCapacity:positions.size()];
      for (const odr::SheetPosition &position : positions) {
        [array addObject:[[ODRSheetPosition alloc]
                             initWithSheet:position.sheet
                                    column:position.cell.column
                                       row:position.cell.row]];
      }
      return [array copy];
    };
    _changed = list(result.changed());
    _circular = list(result.circular());
    _unevaluated = list(result.unevaluated());
  }
  return self;
}

@end

@interface ODRDocument ()
- (nullable ODRText *)wrapText:(odr::Text)handle;
- (nullable ODRParagraph *)wrapParagraph:(odr::Paragraph)handle;
- (nullable ODRFrame *)wrapFrame:(odr::Frame)handle;
- (nullable ODRAnnotation *)wrapAnnotation:(odr::Annotation)handle;
@end

@implementation ODRDocument {
  std::optional<odr::Document> _handle;
}

+ (instancetype)documentWithHandle:(odr::Document)handle {
  ODRDocument *const result = [[self alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (const odr::Document &)handle {
  return *_handle;
}

+ (nullable ODRDocument *)createWithFileType:(ODRFileType)type
                                       error:(NSError **)error {
  return guarded(error, [&]() -> ODRDocument * {
    return
        [ODRDocument documentWithHandle:odr::create_document(
                                            static_cast<odr::FileType>(type))];
  });
}

- (nullable ODRTextDocument *)asTextDocumentWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRTextDocument * {
    return [ODRTextDocument
        documentWithHandle:odr::Document(_handle->as_text_document())];
  });
}

- (nullable ODRSpreadsheet *)asSpreadsheetWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRSpreadsheet * {
    return [ODRSpreadsheet
        documentWithHandle:odr::Document(_handle->as_spreadsheet())];
  });
}

- (nullable ODRPresentation *)asPresentationWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRPresentation * {
    return [ODRPresentation
        documentWithHandle:odr::Document(_handle->as_presentation())];
  });
}

- (nullable ODRDrawing *)asDrawingWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRDrawing * {
    return [ODRDrawing documentWithHandle:odr::Document(_handle->as_drawing())];
  });
}

- (ODRFileType)fileType {
  return static_cast<ODRFileType>(_handle->file_type());
}

- (ODRDocumentType)documentType {
  return static_cast<ODRDocumentType>(_handle->document_type());
}

- (NSString *)locale {
  return guarded_value(
      [&]() -> NSString * {
        const std::optional<std::string> locale = _handle->locale();
        return locale.has_value() ? odr::apple::to_nsstring(*locale) : nil;
      },
      nil);
}

- (BOOL)isEditable {
  return guarded_value([&] { return _handle->is_editable() ? YES : NO; }, NO);
}

- (BOOL)edit:(NSString *)operations error:(NSError **)error {
  return guarded(error, [&] {
    _handle->edit(to_string(operations));
    return YES;
  });
}

- (nullable NSArray<ODRRefusedEdit *> *)editFitting:(NSString *)operations
                                              error:(NSError **)error {
  return guarded(error, [&]() -> NSArray<ODRRefusedEdit *> * {
    NSMutableArray<ODRRefusedEdit *> *const array = [NSMutableArray array];
    for (const odr::RefusedEdit &edit :
         _handle->edit_fitting(to_string(operations))) {
      [array addObject:[[ODRRefusedEdit alloc] initWithEdit:edit]];
    }
    return [array copy];
  });
}

- (BOOL)isSavable {
  return guarded_value([&] { return _handle->is_savable(false) ? YES : NO; },
                       NO);
}

- (BOOL)isSavableEncrypted {
  return guarded_value([&] { return _handle->is_savable(true) ? YES : NO; },
                       NO);
}

- (void)removePassword {
  _handle->remove_password();
}

- (BOOL)saveTo:(NSString *)path error:(NSError **)error {
  return guarded(error, [&] {
    _handle->save(to_string(path));
    return YES;
  });
}

- (BOOL)saveTo:(NSString *)path
      password:(NSString *)password
         error:(NSError **)error {
  return guarded(error, [&] {
    _handle->save(to_string(path), to_string(password));
    return YES;
  });
}

- (nullable NSData *)saveToMemoryWithError:(NSError **)error {
  return guarded(error, [&]() -> NSData * {
    std::ostringstream out;
    _handle->save(out);
    const std::string bytes = out.str();
    return [NSData dataWithBytes:bytes.data() length:bytes.size()];
  });
}

- (nullable NSData *)saveToMemoryWithPassword:(NSString *)password
                                        error:(NSError **)error {
  return guarded(error, [&]() -> NSData * {
    std::ostringstream out;
    _handle->save(out, to_string(password));
    const std::string bytes = out.str();
    return [NSData dataWithBytes:bytes.data() length:bytes.size()];
  });
}

- (nullable ODRRecalculation *)recalculateWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRRecalculation * {
    return [[ODRRecalculation alloc]
        initWithResult:_handle->document_type() ==
                               odr::DocumentType::spreadsheet
                           ? _handle->as_spreadsheet().recalculate()
                           : odr::Recalculation()];
  });
}

- (nullable ODRElement *)rootElementWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRElement * {
    return [ODRElement elementWithHandle:_handle->root_element() owner:self];
  });
}

- (nullable ODRElement *)elementWithIdentifier:(uint64_t)identifier {
  return guarded_value(
      [&]() -> ODRElement * {
        return [ODRElement elementWithHandle:_handle->element_by_id(identifier)
                                       owner:self];
      },
      nil);
}

#pragma mark - Structural edits

- (BOOL)removeElement:(ODRElement *)element error:(NSError **)error {
  return guarded(error, [&] {
    _handle->remove(element.handle);
    return YES;
  });
}

/// The run the structural edits hand back, wrapped in the class the picker
/// gives it — `ODRText` for every one of them.
- (nullable ODRText *)wrapText:(odr::Text)handle {
  return static_cast<ODRText *>([ODRElement elementWithHandle:std::move(handle)
                                                        owner:self]);
}

- (nullable ODRParagraph *)wrapParagraph:(odr::Paragraph)handle {
  return static_cast<ODRParagraph *>(
      [ODRElement elementWithHandle:std::move(handle) owner:self]);
}

- (nullable ODRText *)insertTextBefore:(ODRText *)anchor
                                  text:(NSString *)text
                                 error:(NSError **)error {
  return guarded(error, [&]() -> ODRText * {
    return [self wrapText:_handle->insert_text_before(anchor.handle.as_text(),
                                                      to_string(text))];
  });
}

- (nullable ODRText *)insertTextAfter:(ODRText *)anchor
                                 text:(NSString *)text
                                error:(NSError **)error {
  return guarded(error, [&]() -> ODRText * {
    return [self wrapText:_handle->insert_text_after(anchor.handle.as_text(),
                                                     to_string(text))];
  });
}

- (nullable ODRText *)appendTextTo:(ODRElement *)parent
                              text:(NSString *)text
                             error:(NSError **)error {
  return guarded(error, [&]() -> ODRText * {
    return [self wrapText:_handle->append_text(parent.handle, to_string(text))];
  });
}

- (nullable ODRFrame *)insertImageBefore:(ODRText *)anchor
                                    data:(NSData *)data
                               mediaType:(NSString *)mediaType
                                   width:(ODRMeasure *)width
                                  height:(ODRMeasure *)height
                                   error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:_handle->insert_image_before(
                               anchor.handle.as_text(), bytes_of(data),
                               to_string(mediaType), width.handle.value(),
                               height.handle.value())];
  });
}

- (nullable ODRFrame *)insertImageAfter:(ODRText *)anchor
                                   data:(NSData *)data
                              mediaType:(NSString *)mediaType
                                  width:(ODRMeasure *)width
                                 height:(ODRMeasure *)height
                                  error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:_handle->insert_image_after(
                               anchor.handle.as_text(), bytes_of(data),
                               to_string(mediaType), width.handle.value(),
                               height.handle.value())];
  });
}

- (nullable ODRFrame *)appendImageTo:(ODRParagraph *)paragraph
                                data:(NSData *)data
                           mediaType:(NSString *)mediaType
                               width:(ODRMeasure *)width
                              height:(ODRMeasure *)height
                               error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:_handle->append_image(
                               paragraph.handle.as_paragraph(), bytes_of(data),
                               to_string(mediaType), width.handle.value(),
                               height.handle.value())];
  });
}

- (nullable ODRFrame *)insertStrokeInParagraph:(ODRParagraph *)paragraph
                                        points:(NSArray<NSNumber *> *)points
                                         color:(ODRColor)color
                                         width:(ODRMeasure *)width
                                         error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self
        wrapFrame:_handle->insert_stroke(paragraph.handle.as_paragraph(),
                                         doubles_of(points),
                                         odr::Color(color.red, color.green,
                                                    color.blue, color.alpha),
                                         width.handle.value())];
  });
}

- (nullable ODRAnnotation *)insertAnnotationBefore:(ODRText *)anchor
                                            author:(NSString *)author
                                              date:(NSString *)date
                                              text:(NSString *)text
                                             error:(NSError **)error {
  return guarded(error, [&]() -> ODRAnnotation * {
    return [self wrapAnnotation:_handle->insert_annotation_before(
                                    anchor.handle.as_text(), to_string(author),
                                    to_string(date), to_string(text))];
  });
}

- (nullable ODRAnnotation *)insertAnnotationAfter:(ODRText *)anchor
                                           author:(NSString *)author
                                             date:(NSString *)date
                                             text:(NSString *)text
                                            error:(NSError **)error {
  return guarded(error, [&]() -> ODRAnnotation * {
    return [self wrapAnnotation:_handle->insert_annotation_after(
                                    anchor.handle.as_text(), to_string(author),
                                    to_string(date), to_string(text))];
  });
}

- (nullable ODRAnnotation *)appendAnnotationTo:(ODRParagraph *)paragraph
                                        author:(NSString *)author
                                          date:(NSString *)date
                                          text:(NSString *)text
                                         error:(NSError **)error {
  return guarded(error, [&]() -> ODRAnnotation * {
    return [self
        wrapAnnotation:_handle->append_annotation(
                           paragraph.handle.as_paragraph(), to_string(author),
                           to_string(date), to_string(text))];
  });
}

- (nullable ODRAnnotation *)wrapAnnotation:(odr::Annotation)handle {
  return static_cast<ODRAnnotation *>(
      [ODRElement elementWithHandle:std::move(handle) owner:self]);
}

- (nullable ODRFrame *)wrapFrame:(odr::Frame)handle {
  return static_cast<ODRFrame *>([ODRElement elementWithHandle:std::move(handle)
                                                         owner:self]);
}

- (nullable ODRParagraph *)splitParagraph:(ODRParagraph *)paragraph
                                    after:(nullable ODRElement *)after
                                    error:(NSError **)error {
  return guarded(error, [&]() -> ODRParagraph * {
    return
        [self wrapParagraph:_handle->split_paragraph(
                                paragraph.handle.as_paragraph(),
                                after == nil ? odr::Element() : after.handle)];
  });
}

- (BOOL)mergeParagraphWithNext:(ODRParagraph *)paragraph
                         error:(NSError **)error {
  return guarded(error, [&] {
    _handle->merge_paragraph_with_next(paragraph.handle.as_paragraph());
    return YES;
  });
}

- (nullable ODRParagraph *)insertParagraphAfter:(ODRParagraph *)paragraph
                                          error:(NSError **)error {
  return guarded(error, [&]() -> ODRParagraph * {
    return [self wrapParagraph:_handle->insert_paragraph_after(
                                   paragraph.handle.as_paragraph())];
  });
}

- (nullable ODRTable *)insertTableBefore:(ODRParagraph *)paragraph
                                    rows:(uint32_t)rows
                                 columns:(uint32_t)columns
                                   error:(NSError **)error {
  return guarded(error, [&]() -> ODRTable * {
    return static_cast<ODRTable *>([ODRElement
        elementWithHandle:_handle->insert_table_before(
                              paragraph.handle.as_paragraph(), rows, columns)
                    owner:self]);
  });
}

- (nullable ODRFilesystem *)filesystemWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRFilesystem * {
    return [ODRFilesystem filesystemWithHandle:_handle->as_filesystem()];
  });
}

@end

@implementation ODRTextDocument
@end

@implementation ODRSpreadsheet

- (nullable ODRSheet *)insertSheetAtIndex:(uint32_t)index
                                     name:(NSString *)name
                                    error:(NSError **)error {
  return guarded(error, [&]() -> ODRSheet * {
    return static_cast<ODRSheet *>([ODRElement
        elementWithHandle:self.handle.as_spreadsheet().insert_sheet(
                              index, to_string(name))
                    owner:self]);
  });
}

- (BOOL)moveSheet:(ODRSheet *)sheet
          toIndex:(uint32_t)index
            error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_spreadsheet().move_sheet(sheet.handle.as_sheet(), index);
    return YES;
  });
}

- (nullable ODRFrame *)insertStrokeOnSheet:(ODRSheet *)sheet
                                    points:(NSArray<NSNumber *> *)points
                                     color:(ODRColor)color
                                     width:(ODRMeasure *)width
                                     error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:self.handle.as_spreadsheet().insert_stroke(
                               sheet.handle.as_sheet(), doubles_of(points),
                               odr::Color(color.red, color.green, color.blue,
                                          color.alpha),
                               width.handle.value())];
  });
}

@end

@implementation ODRPresentation

- (nullable NSArray<ODRSlide *> *)slideLayoutsWithError:(NSError **)error {
  return guarded(error, [&]() -> NSArray<ODRSlide *> * {
    const std::vector<odr::Slide> layouts =
        self.handle.as_presentation().slide_layouts();
    NSMutableArray<ODRSlide *> *const result =
        [NSMutableArray arrayWithCapacity:layouts.size()];
    for (const odr::Slide &layout : layouts) {
      [result addObject:static_cast<ODRSlide *>(
                            [ODRElement elementWithHandle:layout owner:self])];
    }
    return [result copy];
  });
}

- (nullable ODRSlide *)insertSlideAtIndex:(uint32_t)index
                                   layout:(uint32_t)layout
                                    error:(NSError **)error {
  return guarded(error, [&]() -> ODRSlide * {
    return static_cast<ODRSlide *>([ODRElement
        elementWithHandle:self.handle.as_presentation().insert_slide(index,
                                                                     layout)
                    owner:self]);
  });
}

- (BOOL)moveSlide:(ODRSlide *)slide
          toIndex:(uint32_t)index
            error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_presentation().move_slide(slide.handle.as_slide(), index);
    return YES;
  });
}

- (nullable ODRFrame *)insertTextBoxOnPage:(ODRElement *)page
                                         x:(ODRMeasure *)x
                                         y:(ODRMeasure *)y
                                     width:(ODRMeasure *)width
                                    height:(ODRMeasure *)height
                                     error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return static_cast<ODRFrame *>([ODRElement
        elementWithHandle:self.handle.as_presentation().insert_text_box(
                              page.handle, x.handle.value(), y.handle.value(),
                              width.handle.value(), height.handle.value())
                    owner:self]);
  });
}

- (nullable ODRFrame *)insertImageOnPage:(ODRElement *)page
                                       x:(ODRMeasure *)x
                                       y:(ODRMeasure *)y
                                   width:(ODRMeasure *)width
                                  height:(ODRMeasure *)height
                                    data:(NSData *)data
                               mediaType:(NSString *)mediaType
                                   error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:self.handle.as_presentation().insert_image(
                               page.handle, x.handle.value(), y.handle.value(),
                               width.handle.value(), height.handle.value(),
                               bytes_of(data), to_string(mediaType))];
  });
}

- (nullable ODRFrame *)insertStrokeOnPage:(ODRElement *)page
                                   points:(NSArray<NSNumber *> *)points
                                    color:(ODRColor)color
                                    width:(ODRMeasure *)width
                                    error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:self.handle.as_presentation().insert_stroke(
                               page.handle, doubles_of(points),
                               odr::Color(color.red, color.green, color.blue,
                                          color.alpha),
                               width.handle.value())];
  });
}

@end

@implementation ODRDrawing

- (nullable ODRFrame *)insertTextBoxOnPage:(ODRElement *)page
                                         x:(ODRMeasure *)x
                                         y:(ODRMeasure *)y
                                     width:(ODRMeasure *)width
                                    height:(ODRMeasure *)height
                                     error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return static_cast<ODRFrame *>([ODRElement
        elementWithHandle:self.handle.as_drawing().insert_text_box(
                              page.handle, x.handle.value(), y.handle.value(),
                              width.handle.value(), height.handle.value())
                    owner:self]);
  });
}

- (nullable ODRFrame *)insertImageOnPage:(ODRElement *)page
                                       x:(ODRMeasure *)x
                                       y:(ODRMeasure *)y
                                   width:(ODRMeasure *)width
                                  height:(ODRMeasure *)height
                                    data:(NSData *)data
                               mediaType:(NSString *)mediaType
                                   error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:self.handle.as_drawing().insert_image(
                               page.handle, x.handle.value(), y.handle.value(),
                               width.handle.value(), height.handle.value(),
                               bytes_of(data), to_string(mediaType))];
  });
}

- (nullable ODRFrame *)insertStrokeOnPage:(ODRElement *)page
                                   points:(NSArray<NSNumber *> *)points
                                    color:(ODRColor)color
                                    width:(ODRMeasure *)width
                                    error:(NSError **)error {
  return guarded(error, [&]() -> ODRFrame * {
    return [self wrapFrame:self.handle.as_drawing().insert_stroke(
                               page.handle, doubles_of(points),
                               odr::Color(color.red, color.green, color.blue,
                                          color.alpha),
                               width.handle.value())];
  });
}

@end

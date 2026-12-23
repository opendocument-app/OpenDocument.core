#import <OdrCoreObjC/ODRDocumentElement.h>

#import "ODRInternal.h"
#import "ODRPrivate.h"

#include <odr/document_element.hpp>
#include <odr/style.hpp>
#include <odr/table_dimension.hpp>
#include <odr/table_position.hpp>

#include <algorithm>
#include <optional>

using odr::apple::box;
using odr::apple::guarded;
using odr::apple::guarded_value;
using odr::apple::to_nsstring;
using odr::apple::to_string;

ODR_SAME_ENUM(ODRElementTypeNone, odr::ElementType::none);
ODR_SAME_ENUM(ODRElementTypeRoot, odr::ElementType::root);
ODR_SAME_ENUM(ODRElementTypeSlide, odr::ElementType::slide);
ODR_SAME_ENUM(ODRElementTypeSheet, odr::ElementType::sheet);
ODR_SAME_ENUM(ODRElementTypePage, odr::ElementType::page);
ODR_SAME_ENUM(ODRElementTypeMasterPage, odr::ElementType::master_page);
ODR_SAME_ENUM(ODRElementTypeSheetCell, odr::ElementType::sheet_cell);
ODR_SAME_ENUM(ODRElementTypeText, odr::ElementType::text);
ODR_SAME_ENUM(ODRElementTypeLineBreak, odr::ElementType::line_break);
ODR_SAME_ENUM(ODRElementTypePageBreak, odr::ElementType::page_break);
ODR_SAME_ENUM(ODRElementTypeParagraph, odr::ElementType::paragraph);
ODR_SAME_ENUM(ODRElementTypeSpan, odr::ElementType::span);
ODR_SAME_ENUM(ODRElementTypeLink, odr::ElementType::link);
ODR_SAME_ENUM(ODRElementTypeBookmark, odr::ElementType::bookmark);
ODR_SAME_ENUM(ODRListTypeUnordered, odr::ListType::unordered);
ODR_SAME_ENUM(ODRListTypeOrdered, odr::ListType::ordered);

ODR_SAME_ENUM(ODRElementTypeList, odr::ElementType::list);
ODR_SAME_ENUM(ODRElementTypeListItem, odr::ElementType::list_item);
ODR_SAME_ENUM(ODRElementTypeTable, odr::ElementType::table);
ODR_SAME_ENUM(ODRElementTypeTableColumn, odr::ElementType::table_column);
ODR_SAME_ENUM(ODRElementTypeTableRow, odr::ElementType::table_row);
ODR_SAME_ENUM(ODRElementTypeTableCell, odr::ElementType::table_cell);
ODR_SAME_ENUM(ODRElementTypeFrame, odr::ElementType::frame);
ODR_SAME_ENUM(ODRElementTypeImage, odr::ElementType::image);
ODR_SAME_ENUM(ODRElementTypeGroup, odr::ElementType::group);
ODR_SAME_ENUM(ODRElementTypeAnnotation, odr::ElementType::annotation);

ODR_SAME_ENUM(ODRShapeTypeNone, odr::ShapeType::none);
ODR_SAME_ENUM(ODRShapeTypeRect, odr::ShapeType::rect);
ODR_SAME_ENUM(ODRShapeTypeEllipse, odr::ShapeType::ellipse);
ODR_SAME_ENUM(ODRShapeTypeLine, odr::ShapeType::line);
ODR_SAME_ENUM(ODRShapeTypeCustom, odr::ShapeType::custom);
ODR_SAME_ENUM(ODRTextPathModeNormal, odr::TextPathMode::normal);
ODR_SAME_ENUM(ODRTextPathModePath, odr::TextPathMode::path);
ODR_SAME_ENUM(ODRTextPathModeShape, odr::TextPathMode::shape);

ODR_SAME_ENUM(ODRAnchorTypeNone, odr::AnchorType::none);
ODR_SAME_ENUM(ODRAnchorTypeAsChar, odr::AnchorType::as_char);
ODR_SAME_ENUM(ODRAnchorTypeAtChar, odr::AnchorType::at_char);
ODR_SAME_ENUM(ODRAnchorTypeAtFrame, odr::AnchorType::at_frame);
ODR_SAME_ENUM(ODRAnchorTypeAtPage, odr::AnchorType::at_page);
ODR_SAME_ENUM(ODRAnchorTypeAtParagraph, odr::AnchorType::at_paragraph);

ODR_SAME_ENUM(ODRValueTypeUnknown, odr::ValueType::unknown);
ODR_SAME_ENUM(ODRValueTypeString, odr::ValueType::string);
ODR_SAME_ENUM(ODRValueTypeFloatNumber, odr::ValueType::float_number);
ODR_SAME_ENUM(ODRValueTypeBoolean, odr::ValueType::boolean);
ODR_SAME_ENUM(ODRValueTypeDate, odr::ValueType::date);
ODR_SAME_ENUM(ODRValueTypeTime, odr::ValueType::time);
ODR_SAME_ENUM(ODRValueTypeError, odr::ValueType::error);
ODR_SAME_ENUM(ODRListNumberFormatNone, odr::ListNumberFormat::none);
ODR_SAME_ENUM(ODRListNumberFormatBullet, odr::ListNumberFormat::bullet);
ODR_SAME_ENUM(ODRListNumberFormatDecimal, odr::ListNumberFormat::decimal);
ODR_SAME_ENUM(ODRListNumberFormatDecimalZero,
              odr::ListNumberFormat::decimal_zero);
ODR_SAME_ENUM(ODRListNumberFormatLetterLower,
              odr::ListNumberFormat::letter_lower);
ODR_SAME_ENUM(ODRListNumberFormatLetterUpper,
              odr::ListNumberFormat::letter_upper);
ODR_SAME_ENUM(ODRListNumberFormatRomanLower,
              odr::ListNumberFormat::roman_lower);
ODR_SAME_ENUM(ODRListNumberFormatRomanUpper,
              odr::ListNumberFormat::roman_upper);

@interface ODRListLabel ()
- (instancetype)initWithFormat:(ODRListNumberFormat)format
                        bullet:(nullable NSString *)bullet;
@end

namespace {

ODRTableDimensions to_dimensions(const odr::TableDimensions &value) {
  return ODRTableDimensionsMake(value.rows, value.columns);
}

/// Wraps a range through `-derive:`, so `source`'s owner is carried along.
NSArray<ODRElement *> *to_nsarray(ODRElement *const source,
                                  const odr::ElementRange &range) {
  NSMutableArray<ODRElement *> *const result = [NSMutableArray array];
  for (const odr::Element element : range) {
    if (ODRElement *const wrapped = [source derive:element]; wrapped != nil) {
      [result addObject:wrapped];
    }
  }
  return result;
}

} // namespace

@implementation ODRElement {
  odr::Element _handle;
  // `odr::Element` holds a bare pointer into the document's adapter, so the
  // tree has to keep the document alive itself.
  id _owner;
}

+ (nullable ODRElement *)elementWithHandle:(odr::Element)handle
                                     owner:(id)owner {
  if (!handle) {
    return nil;
  }

  // The most derived class the node qualifies for, so a caller never downcasts
  // something the type already tells it.
  Class klass = [ODRElement class];
  switch (handle.type()) {
  case odr::ElementType::root:
    if (handle.as_text_root()) {
      klass = [ODRTextRoot class];
    }
    break;
  case odr::ElementType::slide:
    klass = [ODRSlide class];
    break;
  case odr::ElementType::sheet:
    klass = [ODRSheet class];
    break;
  case odr::ElementType::page:
    klass = [ODRPage class];
    break;
  case odr::ElementType::master_page:
    klass = [ODRMasterPage class];
    break;
  case odr::ElementType::sheet_cell:
    klass = [ODRSheetCell class];
    break;
  case odr::ElementType::text:
    klass = [ODRText class];
    break;
  case odr::ElementType::line_break:
    klass = [ODRLineBreak class];
    break;
  case odr::ElementType::paragraph:
    klass = [ODRParagraph class];
    break;
  case odr::ElementType::span:
    klass = [ODRSpan class];
    break;
  case odr::ElementType::link:
    klass = [ODRLink class];
    break;
  case odr::ElementType::bookmark:
    klass = [ODRBookmark class];
    break;
  case odr::ElementType::annotation:
    klass = [ODRAnnotation class];
    break;
  case odr::ElementType::list:
    klass = [ODRList class];
    break;
  case odr::ElementType::list_item:
    klass = [ODRListItem class];
    break;
  case odr::ElementType::table:
    klass = [ODRTable class];
    break;
  case odr::ElementType::table_column:
    klass = [ODRTableColumn class];
    break;
  case odr::ElementType::table_row:
    klass = [ODRTableRow class];
    break;
  case odr::ElementType::table_cell:
    klass = [ODRTableCell class];
    break;
  case odr::ElementType::frame:
    klass = [ODRFrame class];
    break;
  case odr::ElementType::image:
    klass = [ODRImage class];
    break;
  // page_break, list and group have no typed C++ view of their own
  default:
    break;
  }

  ODRElement *const result = [[klass alloc] init];
  result->_handle = std::move(handle);
  result->_owner = owner;
  return result;
}

- (const odr::Element &)handle {
  return _handle;
}

- (id)owner {
  return _owner;
}

/// Every navigation goes through here, so the owner is carried along by
/// construction rather than by remembering to pass it.
- (nullable ODRElement *)derive:(odr::Element)handle {
  return [ODRElement elementWithHandle:std::move(handle) owner:_owner];
}

- (ODRElementType)type {
  return guarded_value(
      [&] { return static_cast<ODRElementType>(_handle.type()); },
      ODRElementTypeNone);
}

- (BOOL)exists {
  return _handle ? YES : NO;
}

- (nullable ODRElement *)parent {
  return guarded_value(
      [&]() -> ODRElement * { return [self derive:_handle.parent()]; }, nil);
}

- (nullable ODRElement *)firstChild {
  return guarded_value(
      [&]() -> ODRElement * { return [self derive:_handle.first_child()]; },
      nil);
}

- (nullable ODRElement *)previousSibling {
  return guarded_value(
      [&]() -> ODRElement * {
        return [self derive:_handle.previous_sibling()];
      },
      nil);
}

- (nullable ODRElement *)nextSibling {
  return guarded_value(
      [&]() -> ODRElement * { return [self derive:_handle.next_sibling()]; },
      nil);
}

- (NSArray<ODRElement *> *)children {
  return guarded_value(
      [&]() -> NSArray<ODRElement *> * {
        return to_nsarray(self, _handle.children());
      },
      @[]);
}

- (BOOL)isUnique {
  return guarded_value([&] { return _handle.is_unique() ? YES : NO; }, NO);
}

- (BOOL)isSelfLocatable {
  return guarded_value([&] { return _handle.is_self_locatable() ? YES : NO; },
                       NO);
}

- (BOOL)isEditable {
  return guarded_value([&] { return _handle.is_editable() ? YES : NO; }, NO);
}

- (uint64_t)identifier {
  return guarded_value([&] { return _handle.identifier(); }, 0);
}

@end

#pragma mark - typed views

// Each typed view re-derives from the base handle per call rather than storing
// a derived subobject, as in the JNI bindings.

@implementation ODRTextRoot

- (ODRPageLayout *)pageLayout {
  return guarded_value(
      [&]() -> ODRPageLayout * {
        return [ODRPageLayout
            layoutWithHandle:self.handle.as_text_root().page_layout()];
      },
      nil);
}

- (nullable ODRElement *)firstMasterPage {
  return guarded_value(
      [&]() -> ODRElement * {
        return [self derive:self.handle.as_text_root().first_master_page()];
      },
      nil);
}

@end

@implementation ODRSlide

- (NSString *)name {
  return guarded_value(
      [&] { return to_nsstring(self.handle.as_slide().name()); }, @"");
}

- (ODRPageLayout *)pageLayout {
  return guarded_value(
      [&]() -> ODRPageLayout * {
        return [ODRPageLayout
            layoutWithHandle:self.handle.as_slide().page_layout()];
      },
      nil);
}

- (nullable ODRElement *)masterPage {
  return guarded_value(
      [&]() -> ODRElement * {
        return [self derive:self.handle.as_slide().master_page()];
      },
      nil);
}

- (ODRGraphicStyle *)background {
  return guarded_value(
      [&]() -> ODRGraphicStyle * {
        return [ODRGraphicStyle
            styleWithHandle:self.handle.as_slide().background()];
      },
      nil);
}

@end

@implementation ODRSheet

- (NSString *)name {
  return guarded_value(
      [&] { return to_nsstring(self.handle.as_sheet().name()); }, @"");
}

- (ODRPageLayout *)pageLayout {
  return guarded_value(
      [&]() -> ODRPageLayout * {
        return [ODRPageLayout
            layoutWithHandle:self.handle.as_sheet().page_layout()];
      },
      nil);
}

- (ODRTableDimensions)dimensions {
  return guarded_value(
      [&] { return to_dimensions(self.handle.as_sheet().dimensions()); },
      ODRTableDimensionsMake(0, 0));
}

- (ODRTableDimensions)contentDimensions {
  return guarded_value(
      [&] {
        return to_dimensions(self.handle.as_sheet().content(std::nullopt));
      },
      ODRTableDimensionsMake(0, 0));
}

- (ODRTableDimensions)contentDimensionsInRange:(ODRTableDimensions)range {
  return guarded_value(
      [&] {
        return to_dimensions(self.handle.as_sheet().content(
            odr::TableDimensions(range.rows, range.columns)));
      },
      ODRTableDimensionsMake(0, 0));
}

- (nullable ODRElement *)cellAtColumn:(uint32_t)column row:(uint32_t)row {
  return guarded_value(
      [&]() -> ODRElement * {
        return [self derive:self.handle.as_sheet().cell(column, row)];
      },
      nil);
}

- (NSArray<ODRElement *> *)shapes {
  return guarded_value(
      [&]() -> NSArray<ODRElement *> * {
        return to_nsarray(self, self.handle.as_sheet().shapes());
      },
      @[]);
}

- (ODRTableStyle *)style {
  return guarded_value(
      [&]() -> ODRTableStyle * {
        return [ODRTableStyle styleWithHandle:self.handle.as_sheet().style()];
      },
      nil);
}

- (ODRTableColumnStyle *)styleForColumn:(uint32_t)column {
  return guarded_value(
      [&]() -> ODRTableColumnStyle * {
        return [ODRTableColumnStyle
            styleWithHandle:self.handle.as_sheet().column_style(column)];
      },
      nil);
}

- (ODRTableRowStyle *)styleForRow:(uint32_t)row {
  return guarded_value(
      [&]() -> ODRTableRowStyle * {
        return [ODRTableRowStyle
            styleWithHandle:self.handle.as_sheet().row_style(row)];
      },
      nil);
}

- (ODRTableCellStyle *)styleForCellAtColumn:(uint32_t)column row:(uint32_t)row {
  return guarded_value(
      [&]() -> ODRTableCellStyle * {
        return [ODRTableCellStyle
            styleWithHandle:self.handle.as_sheet().cell_style(column, row)];
      },
      nil);
}

- (BOOL)setCellStyle:(ODRTableCellStyle *)cellStyle
           textStyle:(ODRTextStyle *)textStyle
            atColumn:(uint32_t)column
                 row:(uint32_t)row
               error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_sheet().set_cell_style(column, row, [cellStyle handle],
                                          [textStyle handle]);
    return YES;
  });
}

- (BOOL)setRowStyle:(ODRTableCellStyle *)cellStyle
          textStyle:(ODRTextStyle *)textStyle
              atRow:(uint32_t)row
              error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_sheet().set_row_style(row, [cellStyle handle],
                                         [textStyle handle]);
    return YES;
  });
}

- (BOOL)setColumnStyle:(ODRTableCellStyle *)cellStyle
             textStyle:(ODRTextStyle *)textStyle
              atColumn:(uint32_t)column
                 error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_sheet().set_column_style(column, [cellStyle handle],
                                            [textStyle handle]);
    return YES;
  });
}

- (BOOL)insertRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_sheet().insert_rows(row, count);
    return YES;
  });
}

- (BOOL)deleteRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_sheet().delete_rows(row, count);
    return YES;
  });
}

- (BOOL)insertColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_sheet().insert_columns(column, count);
    return YES;
  });
}

- (BOOL)deleteColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_sheet().delete_columns(column, count);
    return YES;
  });
}

@end

@implementation ODRSheetCell

- (ODRTablePosition)position {
  return guarded_value(
      [&] {
        const odr::TablePosition position =
            self.handle.as_sheet_cell().position();
        return ODRTablePositionMake(position.column, position.row);
      },
      ODRTablePositionMake(0, 0));
}

- (BOOL)isCovered {
  return guarded_value(
      [&] { return self.handle.as_sheet_cell().is_covered() ? YES : NO; }, NO);
}

- (ODRTableDimensions)span {
  return guarded_value(
      [&] { return to_dimensions(self.handle.as_sheet_cell().span()); },
      ODRTableDimensionsMake(0, 0));
}

- (ODRValueType)valueType {
  return guarded_value(
      [&] {
        return static_cast<ODRValueType>(
            self.handle.as_sheet_cell().value_type());
      },
      ODRValueTypeUnknown);
}

@end

@implementation ODRPage

- (NSString *)name {
  return guarded_value(
      [&] { return to_nsstring(self.handle.as_page().name()); }, @"");
}

- (ODRPageLayout *)pageLayout {
  return guarded_value(
      [&]() -> ODRPageLayout * {
        return [ODRPageLayout
            layoutWithHandle:self.handle.as_page().page_layout()];
      },
      nil);
}

- (nullable ODRElement *)masterPage {
  return guarded_value(
      [&]() -> ODRElement * {
        return [self derive:self.handle.as_page().master_page()];
      },
      nil);
}

- (ODRGraphicStyle *)background {
  return guarded_value(
      [&]() -> ODRGraphicStyle * {
        return [ODRGraphicStyle
            styleWithHandle:self.handle.as_page().background()];
      },
      nil);
}

@end

@implementation ODRMasterPage

- (ODRPageLayout *)pageLayout {
  return guarded_value(
      [&]() -> ODRPageLayout * {
        return [ODRPageLayout
            layoutWithHandle:self.handle.as_master_page().page_layout()];
      },
      nil);
}

@end

@implementation ODRLineBreak

- (ODRTextStyle *)style {
  return guarded_value(
      [&]() -> ODRTextStyle * {
        return
            [ODRTextStyle styleWithHandle:self.handle.as_line_break().style()];
      },
      nil);
}

@end

@implementation ODRParagraph

- (ODRParagraphStyle *)style {
  return guarded_value(
      [&]() -> ODRParagraphStyle * {
        return [ODRParagraphStyle
            styleWithHandle:self.handle.as_paragraph().style()];
      },
      nil);
}

- (ODRTextStyle *)textStyle {
  return guarded_value(
      [&]() -> ODRTextStyle * {
        return [ODRTextStyle
            styleWithHandle:self.handle.as_paragraph().text_style()];
      },
      nil);
}

- (NSString *)marker {
  return guarded_value(
      [&]() -> NSString * {
        return to_nsstring(self.handle.as_paragraph().marker());
      },
      @"");
}

- (BOOL)setStyle:(ODRParagraphStyle *)style error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_paragraph().set_style([style handle]);
    return YES;
  });
}

- (BOOL)removeIndent:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_paragraph().remove_indent();
    return YES;
  });
}

- (BOOL)removeTextIndent:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_paragraph().remove_text_indent();
    return YES;
  });
}

- (nullable ODRParagraphList *)list {
  return guarded_value(
      [&]() -> ODRParagraphList * {
        const std::optional<odr::ParagraphList> list =
            self.handle.as_paragraph().list();
        if (!list.has_value()) {
          return nil;
        }
        ODRParagraphList *const result = [[ODRParagraphList alloc]
            initWithType:static_cast<ODRListType>(list->type())
                   level:list->level()];
        return list->has_style() ? [result withStyle:to_nsstring(list->style())]
                                 : result;
      },
      nil);
}

- (BOOL)setList:(ODRParagraphList *)list error:(NSError **)error {
  return guarded(error, [&] {
    odr::ParagraphList handle(static_cast<odr::ListType>(list.type),
                              static_cast<std::uint32_t>(list.level));
    if (list.style != nil) {
      handle = handle.with_style(to_string(list.style));
    }
    if (list.indent != nil) {
      handle =
          handle.with_indent(odr::Measure(to_string(list.indent.stringValue)));
    }
    self.handle.as_paragraph().set_list(handle);
    return YES;
  });
}

- (BOOL)removeList:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_paragraph().remove_list();
    return YES;
  });
}

- (nullable NSNumber *)listStart {
  return guarded_value(
      [&]() -> NSNumber * {
        const odr::Paragraph paragraph = self.handle.as_paragraph();
        if (!paragraph.list().has_value()) {
          return nil;
        }
        const std::optional<std::uint32_t> start = paragraph.list_start();
        return start.has_value() ? @(*start) : nil;
      },
      nil);
}

- (BOOL)setListStart:(nullable NSNumber *)start error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_paragraph().set_list_start(
        start == nil ? std::nullopt
                     // a negative start reaches the core as 0, which it refuses
                     : std::optional(static_cast<std::uint32_t>(
                           std::max(start.longLongValue, 0LL))));
    return YES;
  });
}

- (nullable ODRListLabel *)listLabel {
  return guarded_value(
      [&]() -> ODRListLabel * {
        const odr::Paragraph paragraph = self.handle.as_paragraph();
        if (!paragraph.list().has_value()) {
          return nil;
        }
        const odr::ListLabel label = paragraph.list_label();
        // not the checked factories: a level may state no label at all
        return [[ODRListLabel alloc]
            initWithFormat:static_cast<ODRListNumberFormat>(
                               label.number_format())
                    bullet:label.is_bulleted() ? to_nsstring(label.bullet())
                                               : nil];
      },
      nil);
}

- (BOOL)setListLabel:(ODRListLabel *)label error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_paragraph().set_list_label(
        label.format == ODRListNumberFormatBullet
            ? odr::ListLabel::bulleted(to_string(label.bullet))
            : odr::ListLabel::numbered(
                  static_cast<odr::ListNumberFormat>(label.format)));
    return YES;
  });
}

@end

@implementation ODRListLabel

- (instancetype)initWithFormat:(ODRListNumberFormat)format
                        bullet:(nullable NSString *)bullet {
  if ((self = [super init]) != nil) {
    _format = format;
    _bullet = [bullet copy];
  }
  return self;
}

+ (nullable instancetype)numberedWithFormat:(ODRListNumberFormat)format {
  if (format == ODRListNumberFormatNone ||
      format == ODRListNumberFormatBullet) {
    return nil;
  }
  return [[ODRListLabel alloc] initWithFormat:format bullet:nil];
}

+ (nullable instancetype)bulletedWithGlyph:(NSString *)glyph {
  if (glyph.length == 0) {
    return nil;
  }
  return [[ODRListLabel alloc] initWithFormat:ODRListNumberFormatBullet
                                       bullet:glyph];
}

- (BOOL)isEqual:(id)object {
  if (![object isKindOfClass:[ODRListLabel class]]) {
    return NO;
  }
  ODRListLabel *const other = object;
  return _format == other.format &&
         (_bullet == other.bullet || [_bullet isEqualToString:other.bullet]);
}

- (NSUInteger)hash {
  return static_cast<NSUInteger>(_format) ^ _bullet.hash;
}

@end

@implementation ODRParagraphList

- (instancetype)initWithType:(ODRListType)type level:(NSUInteger)level {
  if ((self = [super init]) != nil) {
    _type = type;
    _level = level;
  }
  return self;
}

- (ODRParagraphList *)withStyle:(NSString *)style {
  ODRParagraphList *const result =
      [[ODRParagraphList alloc] initWithType:_type level:_level];
  result->_style = [style copy];
  result->_indent = _indent;
  return result;
}

- (ODRParagraphList *)withIndent:(ODRMeasure *)indent {
  ODRParagraphList *const result =
      [[ODRParagraphList alloc] initWithType:_type level:_level];
  result->_style = _style;
  result->_indent = indent;
  return result;
}

- (BOOL)isEqual:(id)object {
  if (![object isKindOfClass:[ODRParagraphList class]]) {
    return NO;
  }
  ODRParagraphList *const other = object;
  return _type == other.type && _level == other.level &&
         (_style == other.style || [_style isEqualToString:other.style]) &&
         (_indent == other.indent || [_indent isEqual:other.indent]);
}

- (NSUInteger)hash {
  return static_cast<NSUInteger>(_type) ^ (_level << 1) ^ _style.hash;
}

@end

@implementation ODRSpan

- (ODRTextStyle *)style {
  return guarded_value(
      [&]() -> ODRTextStyle * {
        return [ODRTextStyle styleWithHandle:self.handle.as_span().style()];
      },
      nil);
}

@end

@implementation ODRText

- (NSString *)content {
  return guarded_value(
      [&] { return to_nsstring(self.handle.as_text().content()); }, @"");
}

- (BOOL)setContent:(NSString *)content error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_text().set_content(to_string(content));
    return YES;
  });
}

- (BOOL)setStyle:(ODRTextStyle *)style error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_text().set_style([style handle]);
    return YES;
  });
}

- (ODRTextStyle *)style {
  return guarded_value(
      [&]() -> ODRTextStyle * {
        return [ODRTextStyle styleWithHandle:self.handle.as_text().style()];
      },
      nil);
}

@end

@implementation ODRLink

- (NSString *)href {
  return guarded_value(
      [&] { return to_nsstring(self.handle.as_link().href()); }, @"");
}

@end

@implementation ODRBookmark

- (NSString *)name {
  return guarded_value(
      [&] { return to_nsstring(self.handle.as_bookmark().name()); }, @"");
}

@end

@implementation ODRAnnotation

- (nullable NSString *)author {
  return guarded_value(
      [&]() -> NSString * {
        const std::optional<std::string> author =
            self.handle.as_annotation().author();
        return author.has_value() ? to_nsstring(*author) : nil;
      },
      nil);
}

- (nullable NSString *)date {
  return guarded_value(
      [&]() -> NSString * {
        const std::optional<std::string> date =
            self.handle.as_annotation().date();
        return date.has_value() ? to_nsstring(*date) : nil;
      },
      nil);
}

@end

@implementation ODRList

- (ODRListType)listType {
  return guarded_value(
      [&] { return static_cast<ODRListType>(self.handle.as_list().type()); },
      ODRListTypeUnordered);
}

- (nullable ODRListDefinition *)definition {
  return guarded_value(
      [&]() -> ODRListDefinition * {
        const std::optional<odr::ListDefinition> definition =
            self.handle.as_list().definition();
        return definition.has_value()
                   ? [[ODRListDefinition alloc] initWithHandle:*definition]
                   : nil;
      },
      nil);
}

@end

@implementation ODRListItem

- (ODRTextStyle *)style {
  return guarded_value(
      [&]() -> ODRTextStyle * {
        return
            [ODRTextStyle styleWithHandle:self.handle.as_list_item().style()];
      },
      nil);
}

- (NSString *)marker {
  return guarded_value(
      [&]() -> NSString * {
        return to_nsstring(self.handle.as_list_item().marker());
      },
      @"");
}

- (nullable NSNumber *)number {
  return guarded_value(
      [&]() -> NSNumber * {
        const std::optional<std::uint32_t> number =
            self.handle.as_list_item().number();
        return number.has_value() ? @(*number) : nil;
      },
      nil);
}

- (nullable ODRListCount *)count {
  return guarded_value(
      [&]() -> ODRListCount * {
        const std::optional<odr::ListCount> count =
            self.handle.as_list_item().count();
        return count.has_value() ? [[ODRListCount alloc] initWithHandle:*count]
                                 : nil;
      },
      nil);
}

@end

@implementation ODRListLevel

- (instancetype)initWithHandle:(const odr::ListLevel &)level {
  if ((self = [super init]) != nil) {
    _format = static_cast<ODRListNumberFormat>(level.format());
    _label = to_nsstring(level.label());
    _start = level.start();
  }
  return self;
}

@end

namespace {

NSArray<ODRListLevel *> *
list_levels(const std::vector<odr::ListLevel> &levels) {
  NSMutableArray<ODRListLevel *> *const result =
      [NSMutableArray arrayWithCapacity:levels.size()];
  for (const odr::ListLevel &level : levels) {
    [result addObject:[[ODRListLevel alloc] initWithHandle:level]];
  }
  return result;
}

} // namespace

@implementation ODRListCount

- (instancetype)initWithHandle:(const odr::ListCount &)count {
  if ((self = [super init]) != nil) {
    _counter = to_nsstring(count.counter());
    _level = count.level();
    _definition = [[ODRListLevel alloc] initWithHandle:count.definition()];
    _restarts = count.restarts();
    _above = list_levels(count.above());
  }
  return self;
}

@end

@implementation ODRListDefinition

- (instancetype)initWithHandle:(const odr::ListDefinition &)definition {
  if ((self = [super init]) != nil) {
    _style = to_nsstring(definition.style());
    _family = definition.has_family() ? to_nsstring(definition.family()) : nil;
    _levels = list_levels(definition.levels());
    _canRestart = definition.can_restart();
    _numbersHeadings = definition.numbers_headings();
    _indent = definition.has_indent()
                  ? [ODRMeasure measureWithHandle:definition.indent()]
                  : nil;
  }
  return self;
}

@end

@implementation ODRTable

- (nullable ODRElement *)firstRow {
  return guarded_value(
      [&]() -> ODRElement * {
        return [self derive:self.handle.as_table().first_row()];
      },
      nil);
}

- (nullable ODRElement *)firstColumn {
  return guarded_value(
      [&]() -> ODRElement * {
        return [self derive:self.handle.as_table().first_column()];
      },
      nil);
}

- (NSArray<ODRElement *> *)columns {
  return guarded_value(
      [&]() -> NSArray<ODRElement *> * {
        return to_nsarray(self, self.handle.as_table().columns());
      },
      @[]);
}

- (NSArray<ODRElement *> *)rows {
  return guarded_value(
      [&]() -> NSArray<ODRElement *> * {
        return to_nsarray(self, self.handle.as_table().rows());
      },
      @[]);
}

- (ODRTableDimensions)dimensions {
  return guarded_value(
      [&] { return to_dimensions(self.handle.as_table().dimensions()); },
      ODRTableDimensionsMake(0, 0));
}

- (ODRTableStyle *)style {
  return guarded_value(
      [&]() -> ODRTableStyle * {
        return [ODRTableStyle styleWithHandle:self.handle.as_table().style()];
      },
      nil);
}

- (BOOL)insertRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_table().insert_rows(row, count);
    return YES;
  });
}

- (BOOL)deleteRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_table().delete_rows(row, count);
    return YES;
  });
}

- (BOOL)insertColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_table().insert_columns(column, count);
    return YES;
  });
}

- (BOOL)deleteColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_table().delete_columns(column, count);
    return YES;
  });
}

@end

@implementation ODRTableColumn

- (ODRTableColumnStyle *)style {
  return guarded_value(
      [&]() -> ODRTableColumnStyle * {
        return [ODRTableColumnStyle
            styleWithHandle:self.handle.as_table_column().style()];
      },
      nil);
}

@end

@implementation ODRTableRow

- (ODRTableRowStyle *)style {
  return guarded_value(
      [&]() -> ODRTableRowStyle * {
        return [ODRTableRowStyle
            styleWithHandle:self.handle.as_table_row().style()];
      },
      nil);
}

@end

@implementation ODRTableCell

- (BOOL)isCovered {
  return guarded_value(
      [&] { return self.handle.as_table_cell().is_covered() ? YES : NO; }, NO);
}

- (ODRTableDimensions)span {
  return guarded_value(
      [&] { return to_dimensions(self.handle.as_table_cell().span()); },
      ODRTableDimensionsMake(0, 0));
}

- (ODRValueType)valueType {
  return guarded_value(
      [&] {
        return static_cast<ODRValueType>(
            self.handle.as_table_cell().value_type());
      },
      ODRValueTypeUnknown);
}

- (ODRTableCellStyle *)style {
  return guarded_value(
      [&]() -> ODRTableCellStyle * {
        return [ODRTableCellStyle
            styleWithHandle:self.handle.as_table_cell().style()];
      },
      nil);
}

@end

@implementation ODRFrame

- (BOOL)moveToX:(ODRMeasure *)x y:(ODRMeasure *)y error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_frame().move_to(x.handle.value(), y.handle.value());
    return YES;
  });
}

- (BOOL)resizeToWidth:(ODRMeasure *)width
               height:(ODRMeasure *)height
                error:(NSError **)error {
  return guarded(error, [&] {
    self.handle.as_frame().resize(width.handle.value(), height.handle.value());
    return YES;
  });
}

- (ODRShapeType)shapeType {
  return guarded_value(
      [&] {
        return static_cast<ODRShapeType>(self.handle.as_frame().shape_type());
      },
      ODRShapeTypeNone);
}

- (ODRAnchorType)anchorType {
  return guarded_value(
      [&] {
        return static_cast<ODRAnchorType>(self.handle.as_frame().anchor_type());
      },
      ODRAnchorTypeAsChar);
}

- (nullable ODRMeasure *)x {
  return guarded_value([&] { return box(self.handle.as_frame().x()); }, nil);
}

- (nullable ODRMeasure *)y {
  return guarded_value([&] { return box(self.handle.as_frame().y()); }, nil);
}

- (nullable ODRMeasure *)width {
  return guarded_value([&] { return box(self.handle.as_frame().width()); },
                       nil);
}

- (nullable ODRMeasure *)height {
  return guarded_value([&] { return box(self.handle.as_frame().height()); },
                       nil);
}

- (nullable NSNumber *)zIndex {
  return guarded_value(
      [&]() -> NSNumber * {
        const std::optional<std::int32_t> z = self.handle.as_frame().z_index();
        return z.has_value() ? @(*z) : nil;
      },
      nil);
}

- (nullable ODRDrawingTransform *)transform {
  return guarded_value(
      [&]() -> ODRDrawingTransform * {
        return [ODRDrawingTransform
            transformWithHandle:self.handle.as_frame().transform()];
      },
      nil);
}

- (nullable ODRDrawingPath *)path {
  return guarded_value(
      [&]() -> ODRDrawingPath * {
        return [ODRDrawingPath pathWithHandle:self.handle.as_frame().path()];
      },
      nil);
}

- (nullable ODRDrawingLine *)line {
  return guarded_value(
      [&]() -> ODRDrawingLine * {
        return [ODRDrawingLine lineWithHandle:self.handle.as_frame().line()];
      },
      nil);
}

- (nullable NSNumber *)textPath {
  return guarded_value(
      [&]() -> NSNumber * {
        const std::optional<odr::TextPathMode> mode =
            self.handle.as_frame().text_path();
        return mode.has_value() ? @(static_cast<NSInteger>(*mode)) : nil;
      },
      nil);
}

- (ODRGraphicStyle *)style {
  return guarded_value(
      [&]() -> ODRGraphicStyle * {
        return [ODRGraphicStyle styleWithHandle:self.handle.as_frame().style()];
      },
      nil);
}

@end

@implementation ODRDrawingPath

+ (nullable instancetype)pathWithHandle:
    (const std::optional<odr::DrawingPath> &)handle {
  if (!handle.has_value()) {
    return nil;
  }
  ODRDrawingPath *const result = [[ODRDrawingPath alloc] init];
  result->_data = to_nsstring(handle->data);
  result->_x = handle->x;
  result->_y = handle->y;
  result->_width = handle->width;
  result->_height = handle->height;
  return result;
}

@end

@implementation ODRDrawingLine

+ (nullable instancetype)lineWithHandle:
    (const std::optional<odr::DrawingLine> &)handle {
  if (!handle.has_value()) {
    return nil;
  }
  ODRDrawingLine *const result = [[ODRDrawingLine alloc] init];
  result->_x1 = [ODRMeasure measureWithHandle:handle->x1];
  result->_y1 = [ODRMeasure measureWithHandle:handle->y1];
  result->_x2 = [ODRMeasure measureWithHandle:handle->x2];
  result->_y2 = [ODRMeasure measureWithHandle:handle->y2];
  return result;
}

@end

@implementation ODRDrawingTransform

+ (nullable instancetype)transformWithHandle:
    (const std::optional<odr::DrawingTransform> &)handle {
  if (!handle.has_value()) {
    return nil;
  }
  ODRDrawingTransform *const result = [[ODRDrawingTransform alloc] init];
  result->_a = handle->a;
  result->_b = handle->b;
  result->_c = handle->c;
  result->_d = handle->d;
  result->_e = [ODRMeasure measureWithHandle:handle->e];
  result->_f = [ODRMeasure measureWithHandle:handle->f];
  return result;
}

@end

@implementation ODRImage

- (BOOL)isInternal {
  return guarded_value(
      [&] { return self.handle.as_image().is_internal() ? YES : NO; }, NO);
}

- (nullable ODRFile *)file {
  return guarded_value(
      [&]() -> ODRFile * {
        const std::optional<odr::File> file = self.handle.as_image().file();
        return file.has_value() ? [ODRFile fileWithHandle:*file] : nil;
      },
      nil);
}

- (NSString *)href {
  return guarded_value(
      [&] { return to_nsstring(self.handle.as_image().href()); }, @"");
}

- (nullable NSString *)imageDescription {
  return guarded_value(
      [&]() -> NSString * {
        const std::optional<std::string> description =
            self.handle.as_image().description();
        return description.has_value() ? to_nsstring(*description) : nil;
      },
      nil);
}

@end

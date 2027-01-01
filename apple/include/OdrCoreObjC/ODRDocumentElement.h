#import <Foundation/Foundation.h>

#import <OdrCoreObjC/ODRStyle.h>
#import <OdrCoreObjC/ODRTable.h>

NS_ASSUME_NONNULL_BEGIN

@class ODRFile;

typedef NS_ENUM(NSInteger, ODRListType) {
  ODRListTypeUnordered,
  ODRListTypeOrdered,
} NS_SWIFT_NAME(ListType);

/// `odr::ListNumberFormat`; constant order must match the C++ declaration.
typedef NS_ENUM(NSInteger, ODRListNumberFormat) {
  ODRListNumberFormatNone,
  ODRListNumberFormatBullet,
  ODRListNumberFormatDecimal,
  ODRListNumberFormatDecimalZero,
  ODRListNumberFormatLetterLower,
  ODRListNumberFormatLetterUpper,
  ODRListNumberFormatRomanLower,
  ODRListNumberFormatRomanUpper,
} NS_SWIFT_NAME(ListNumberFormat);

/// One level of a list style — `odr::ListLevel`. In `label`, `%N`, or U+0001
/// and a character of code N, stands for the counter of level N.
NS_SWIFT_NAME(ListLevel)
@interface ODRListLevel : NSObject
@property(nonatomic, readonly) ODRListNumberFormat format;
@property(nonatomic, readonly, copy) NSString *label;
/// The number the first item on this level counts as.
@property(nonatomic, readonly) NSUInteger start;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// How a list item was counted — `odr::ListCount`: items naming the same
/// `counter` count together, this one on `level` as `definition` says, below
/// the levels `above`.
NS_SWIFT_NAME(ListCount)
@interface ODRListCount : NSObject
@property(nonatomic, readonly, copy) NSString *counter;
@property(nonatomic, readonly) NSUInteger level;
@property(nonatomic, readonly) ODRListLevel *definition;
/// Whether the counter starts again here, at `definition.start`.
@property(nonatomic, readonly) BOOL restarts;
@property(nonatomic, readonly, copy) NSArray<ODRListLevel *> *above;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// A list style and every level of it — `odr::ListDefinition`.
NS_SWIFT_NAME(ListDefinition)
@interface ODRListDefinition : NSObject
/// An ODF list style's name, a docx `w:numId` or a pptx text body.
@property(nonatomic, readonly, copy) NSString *style;
/// Where a change of a level's label reaches more lists than those of
/// `style`: in docx, every `w:numId` of one `w:abstractNum`; nil where it
/// reaches no more.
@property(nonatomic, readonly, copy, nullable) NSString *family;
/// From level 0.
@property(nonatomic, readonly, copy) NSArray<ODRListLevel *> *levels;
/// Whether an item of the list can start its numbering again, as
/// `setListStart` does; a pptx list cannot.
@property(nonatomic, readonly) BOOL canRestart;
/// Whether the items of the list are all headings, as docx states them.
@property(nonatomic, readonly) BOOL numbersHeadings;
/// What every level is moved in by, as `ParagraphList.withIndent` made it; nil
/// where that is not known.
@property(nonatomic, readonly, nullable) ODRMeasure *indent;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Where a paragraph sits in a list: the kind, the level counted from 0, and
/// the list style that numbers it — `odr::ParagraphList`.
NS_SWIFT_NAME(ParagraphList)
@interface ODRParagraphList : NSObject
@property(nonatomic, readonly) ODRListType type;
@property(nonatomic, readonly) NSUInteger level;
/// An ODF list style's name or a docx `w:numId`; nil where none is stated.
@property(nonatomic, readonly, copy, nullable) NSString *style;
/// What `withIndent` stated; `Paragraph.list` never states it.
@property(nonatomic, readonly, nullable) ODRMeasure *indent;

- (instancetype)initWithType:(ODRListType)type level:(NSUInteger)level;
/// A copy in the list style `style`.
- (ODRParagraphList *)withStyle:(NSString *)style;
/// A copy that moves every level in by `indent`, a length in a fixed unit,
/// where a new list is made for it. Text documents and odp only.
- (ODRParagraphList *)withIndent:(ODRMeasure *)indent;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// How a list level marks its items: a number in a format, or a bullet —
/// `odr::ListLabel`.
NS_SWIFT_NAME(ListLabel)
@interface ODRListLabel : NSObject
/// `ODRListNumberFormatBullet` where bulleted.
@property(nonatomic, readonly) ODRListNumberFormat format;
/// The glyph; nil where numbered.
@property(nonatomic, readonly, copy, nullable) NSString *bullet;

/// nil for `ODRListNumberFormatNone` and `ODRListNumberFormatBullet`.
+ (nullable instancetype)numberedWithFormat:(ODRListNumberFormat)format
    NS_SWIFT_NAME(numbered(_:));
/// nil for an empty glyph.
+ (nullable instancetype)bulletedWithGlyph:(NSString *)glyph
    NS_SWIFT_NAME(bulleted(_:));

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

typedef NS_ENUM(NSInteger, ODRElementType) {
  ODRElementTypeNone = 0,

  ODRElementTypeRoot,
  ODRElementTypeSlide,
  ODRElementTypeSheet,
  ODRElementTypePage,

  ODRElementTypeMasterPage,

  ODRElementTypeSheetCell,

  ODRElementTypeText,
  ODRElementTypeLineBreak,
  ODRElementTypePageBreak,
  ODRElementTypeParagraph,
  ODRElementTypeSpan,
  ODRElementTypeLink,
  ODRElementTypeBookmark,

  ODRElementTypeList,
  ODRElementTypeListItem,

  ODRElementTypeTable,
  ODRElementTypeTableColumn,
  ODRElementTypeTableRow,
  ODRElementTypeTableCell,

  ODRElementTypeFrame,
  ODRElementTypeImage,
  ODRElementTypeGroup,

  ODRElementTypeAnnotation,
} NS_SWIFT_NAME(ElementType);

typedef NS_ENUM(NSInteger, ODRShapeType) {
  ODRShapeTypeNone = 0,
  ODRShapeTypeRect,
  ODRShapeTypeEllipse,
  ODRShapeTypeLine,
  ODRShapeTypeCustom,
} NS_SWIFT_NAME(ShapeType);

/// How a Fontwork shape fits its text — `odr::TextPathMode`.
typedef NS_ENUM(NSInteger, ODRTextPathMode) {
  ODRTextPathModeNormal = 0,
  ODRTextPathModePath,
  ODRTextPathModeShape,
} NS_SWIFT_NAME(TextPathMode);

typedef NS_ENUM(NSInteger, ODRAnchorType) {
  /// The frame does not exist, so it is anchored nowhere.
  ODRAnchorTypeNone = 0,
  ODRAnchorTypeAsChar,
  ODRAnchorTypeAtChar,
  ODRAnchorTypeAtFrame,
  ODRAnchorTypeAtPage,
  ODRAnchorTypeAtParagraph,
} NS_SWIFT_NAME(AnchorType);

typedef NS_ENUM(NSInteger, ODRValueType) {
  ODRValueTypeUnknown = 0,
  ODRValueTypeString,
  ODRValueTypeFloatNumber,
  ODRValueTypeBoolean,
  ODRValueTypeDate,
  ODRValueTypeTime,
  ODRValueTypeError,
} NS_SWIFT_NAME(ValueType);

/// A node in a document's element tree — `odr::Element`.
///
/// Navigation returns the most derived class the node qualifies for, so a
/// `first(where: { $0 is Paragraph })` gives you something you can use without
/// casting.
///
/// An element does **not** own the document it came from — `odr::Element` holds
/// a bare pointer into the document's adapter. Every element therefore keeps a
/// strong reference to its document, and navigating from one element to another
/// carries that reference along, so the tree cannot outlive what it points
/// into.
NS_SWIFT_NAME(Element)
@interface ODRElement : NSObject

@property(nonatomic, readonly) ODRElementType type;
/// The address an edit operation names this element by.
@property(nonatomic, readonly) uint64_t identifier;
/// `NO` for the element you get past the end of the tree.
@property(nonatomic, readonly) BOOL exists;

@property(nonatomic, readonly, nullable) ODRElement *parent;
@property(nonatomic, readonly, nullable) ODRElement *firstChild;
@property(nonatomic, readonly, nullable) ODRElement *previousSibling;
@property(nonatomic, readonly, nullable) ODRElement *nextSibling;
/// Every child, in order.
@property(nonatomic, readonly) NSArray<ODRElement *> *children;

@property(nonatomic, readonly) BOOL isUnique;
@property(nonatomic, readonly) BOOL isSelfLocatable;
@property(nonatomic, readonly) BOOL isEditable;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

@end

/// The root of a text document — `odr::TextRoot`.
NS_SWIFT_NAME(TextRoot)
@interface ODRTextRoot : ODRElement
@property(nonatomic, readonly) ODRPageLayout *pageLayout;
@property(nonatomic, readonly, nullable) ODRElement *firstMasterPage;
@end

/// `odr::Slide`.
NS_SWIFT_NAME(Slide)
@interface ODRSlide : ODRElement
@property(nonatomic, readonly, copy) NSString *name;
@property(nonatomic, readonly) ODRPageLayout *pageLayout;
@property(nonatomic, readonly, nullable) ODRElement *masterPage;
/// The fill the page shows: its own, else its master page's.
@property(nonatomic, readonly) ODRGraphicStyle *background;
@end

/// `odr::Sheet`.
NS_SWIFT_NAME(Sheet)
@interface ODRSheet : ODRElement
@property(nonatomic, readonly, copy) NSString *name;
/// The paper the sheet is printed on, where the file states one.
@property(nonatomic, readonly) ODRPageLayout *pageLayout;
@property(nonatomic, readonly) ODRTableDimensions dimensions;
/// The dimensions actually filled with content, optionally within `range`.
- (ODRTableDimensions)contentDimensions NS_SWIFT_NAME(contentDimensions());
- (ODRTableDimensions)contentDimensionsInRange:(ODRTableDimensions)range
    NS_SWIFT_NAME(contentDimensions(in:));
- (nullable ODRElement *)cellAtColumn:(uint32_t)column
                                  row:(uint32_t)row
    NS_SWIFT_NAME(cell(column:row:));
/// The floating shapes on the sheet, which are not part of the cell grid.
@property(nonatomic, readonly) NSArray<ODRElement *> *shapes;
@property(nonatomic, readonly) ODRTableStyle *style;
- (ODRTableColumnStyle *)styleForColumn:(uint32_t)column
    NS_SWIFT_NAME(style(column:));
- (ODRTableRowStyle *)styleForRow:(uint32_t)row NS_SWIFT_NAME(style(row:));
- (ODRTableCellStyle *)styleForCellAtColumn:(uint32_t)column
                                        row:(uint32_t)row
    NS_SWIFT_NAME(style(column:row:));
/// States the non-nil properties of both styles on the cell and leaves the
/// rest: the fill, the horizontal alignment and the text properties
/// `-[ODRText setStyle:error:]` takes. Any other refuses with
/// `ODRErrorUnsupportedOperation`.
- (BOOL)setCellStyle:(ODRTableCellStyle *)cellStyle
           textStyle:(ODRTextStyle *)textStyle
            atColumn:(uint32_t)column
                 row:(uint32_t)row
               error:(NSError **)error
    NS_SWIFT_NAME(setStyle(_:textStyle:column:row:));
/// `setCellStyle` on every cell of the row, also past what the file states.
- (BOOL)setRowStyle:(ODRTableCellStyle *)cellStyle
          textStyle:(ODRTextStyle *)textStyle
              atRow:(uint32_t)row
              error:(NSError **)error NS_SWIFT_NAME(setStyle(_:textStyle:row:));
/// `setCellStyle` on every cell of the column, also past what the file
/// states.
- (BOOL)setColumnStyle:(ODRTableCellStyle *)cellStyle
             textStyle:(ODRTextStyle *)textStyle
              atColumn:(uint32_t)column
                 error:(NSError **)error
    NS_SWIFT_NAME(setStyle(_:textStyle:column:));
/// Inserts `count` empty rows at `row`, shifting cells and references.
- (BOOL)insertRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error NS_SWIFT_NAME(insertRows(at:count:));
/// Deletes `count` rows at `row`, shifting cells and references up. Deleted
/// references become `#REF!`.
- (BOOL)deleteRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error NS_SWIFT_NAME(deleteRows(at:count:));
/// Inserts `count` empty columns at `column`, shifting cells and references.
- (BOOL)insertColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error
    NS_SWIFT_NAME(insertColumns(at:count:));
/// Deletes `count` columns at `column`, shifting cells and references left.
/// Deleted references become `#REF!`.
- (BOOL)deleteColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error
    NS_SWIFT_NAME(deleteColumns(at:count:));
@end

/// `odr::SheetCell`.
NS_SWIFT_NAME(SheetCell)
@interface ODRSheetCell : ODRElement
@property(nonatomic, readonly) ODRTablePosition position;
/// Covered by another cell's span.
@property(nonatomic, readonly) BOOL isCovered;
@property(nonatomic, readonly) ODRTableDimensions span;
@property(nonatomic, readonly) ODRValueType valueType;
@end

/// `odr::Page`.
NS_SWIFT_NAME(Page)
@interface ODRPage : ODRElement
@property(nonatomic, readonly, copy) NSString *name;
@property(nonatomic, readonly) ODRPageLayout *pageLayout;
@property(nonatomic, readonly, nullable) ODRElement *masterPage;
/// The fill the page shows: its own, else its master page's.
@property(nonatomic, readonly) ODRGraphicStyle *background;
@end

/// `odr::MasterPage`.
NS_SWIFT_NAME(MasterPage)
@interface ODRMasterPage : ODRElement
@property(nonatomic, readonly) ODRPageLayout *pageLayout;
@end

/// `odr::LineBreak`.
NS_SWIFT_NAME(LineBreak)
@interface ODRLineBreak : ODRElement
@property(nonatomic, readonly) ODRTextStyle *style;
@end

/// `odr::Paragraph`.
NS_SWIFT_NAME(Paragraph)
@interface ODRParagraph : ODRElement
@property(nonatomic, readonly) ODRParagraphStyle *style;
@property(nonatomic, readonly) ODRTextStyle *textStyle;
/// A heading's number in a numbered outline, or empty for any other
/// paragraph.
@property(nonatomic, readonly, copy) NSString *marker;
/// States the non-nil properties of `style` on the paragraph and leaves the
/// rest. Only `textAlign`, `margin.left` and `textIndent`, lengths in a fixed
/// unit, are written; any other refuses with `ODRErrorUnsupportedOperation`.
- (BOOL)setStyle:(ODRParagraphStyle *)style error:(NSError **)error;
/// Takes away the left indent the paragraph states itself, for that of its
/// style or list level to show.
- (BOOL)removeIndent:(NSError **)error;
/// As `removeIndent`, for the first line's.
- (BOOL)removeTextIndent:(NSError **)error;
/// The list the paragraph is an item of; nil where it is in none.
@property(nonatomic, readonly, nullable) ODRParagraphList *list;
/// Makes the paragraph an item of a list at `list`'s level: of the list
/// before it where that has the style, else of the one after, else of a new
/// one. Without a style a neighbour's of the same kind serves, else the
/// document's default for the kind. Indents the paragraph states itself stay
/// and win over the level's in a text document.
- (BOOL)setList:(ODRParagraphList *)list error:(NSError **)error;
/// Takes the paragraph out of its list; the items after it count on.
- (BOOL)removeList:(NSError **)error;
/// The number the paragraph's item starts its list's numbering at: the first
/// item of a list that continues no other, and one given a start; nil where it
/// counts on or is in no list.
@property(nonatomic, readonly, nullable) NSNumber *listStart;
/// Starts the numbering again at `start`, from 1, at the paragraph's item, or
/// lets it count on where nil; on the first item of a list, nil continues the
/// nearest numbered list before it. A nested item, a bulleted level and a
/// paragraph in no list refuse with `ODRErrorUnsupportedOperation`.
- (BOOL)setListStart:(nullable NSNumber *)start error:(NSError **)error;
/// How the paragraph's level of its list marks its items; nil where it is in
/// no list.
@property(nonatomic, readonly, nullable) ODRListLabel *listLabel;
/// Marks the items at the paragraph's level, in every list of its list's
/// style, with `label`: another number format for a numbered level, another
/// glyph for a bulleted one. Switching between the two, which is `setList`'s,
/// and a paragraph in no list refuse with `ODRErrorUnsupportedOperation`.
- (BOOL)setListLabel:(ODRListLabel *)label error:(NSError **)error;
@end

/// `odr::Span`.
NS_SWIFT_NAME(Span)
@interface ODRSpan : ODRElement
@property(nonatomic, readonly) ODRTextStyle *style;
@end

/// A run of text — `odr::Text`.
NS_SWIFT_NAME(Text)
@interface ODRText : ODRElement
@property(nonatomic, readonly, copy) NSString *content;
/// Replaces the text. Only meaningful on an editable document.
- (BOOL)setContent:(NSString *)content error:(NSError **)error;
@property(nonatomic, readonly) ODRTextStyle *style;
/// States the non-nil properties of `style` on the run and leaves the rest;
/// a `backgroundColor` with alpha 0 removes a highlight, a `fontColor` with
/// alpha 0 is automatic. `fontShadow` and `hidden` refuse with
/// `ODRErrorUnsupportedOperation`.
- (BOOL)setStyle:(ODRTextStyle *)style error:(NSError **)error;
@end

/// `odr::Link`.
NS_SWIFT_NAME(Link)
@interface ODRLink : ODRElement
@property(nonatomic, readonly, copy) NSString *href;
@end

/// `odr::Bookmark`.
NS_SWIFT_NAME(Bookmark)
@interface ODRBookmark : ODRElement
@property(nonatomic, readonly, copy) NSString *name;
@end

/// `odr::Annotation`: a comment on the text, its paragraphs as children.
NS_SWIFT_NAME(Annotation)
@interface ODRAnnotation : ODRElement
/// Who wrote it, nil where the file does not say.
@property(nonatomic, readonly, copy, nullable) NSString *author;
/// When, as the file writes it, nil where it does not say.
@property(nonatomic, readonly, copy, nullable) NSString *date;
@end

/// `odr::List`.
NS_SWIFT_NAME(List)
@interface ODRList : ODRElement
/// Named apart from `ODRElement.type`, which every element answers.
@property(nonatomic, readonly) ODRListType listType;
/// The style the list numbers with and its levels; `nil` where the engine
/// states none.
@property(nonatomic, readonly, nullable) ODRListDefinition *definition;
@end

/// `odr::ListItem`.
NS_SWIFT_NAME(ListItem)
@interface ODRListItem : ODRElement
@property(nonatomic, readonly) ODRTextStyle *style;
/// The resolved label, or empty where the list style asks for none.
@property(nonatomic, readonly, copy) NSString *marker;
/// The counter behind `marker`, `nil` for an unordered item.
@property(nonatomic, readonly, nullable) NSNumber *number;
/// How `marker` was counted; `nil` where the engine states none.
@property(nonatomic, readonly, nullable) ODRListCount *count;
@end

/// `odr::Table`.
NS_SWIFT_NAME(Table)
@interface ODRTable : ODRElement
@property(nonatomic, readonly, nullable) ODRElement *firstRow;
@property(nonatomic, readonly, nullable) ODRElement *firstColumn;
@property(nonatomic, readonly) NSArray<ODRElement *> *columns;
@property(nonatomic, readonly) NSArray<ODRElement *> *rows;
@property(nonatomic, readonly) ODRTableDimensions dimensions;
@property(nonatomic, readonly) ODRTableStyle *style;
/// Inserts `count` rows at `row`, each with an empty paragraph per cell. A
/// merge the new rows fall into grows over them.
- (BOOL)insertRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error NS_SWIFT_NAME(insertRows(at:count:));
/// Removes `count` rows from `row` on; a merge that starts above them shrinks.
- (BOOL)deleteRowsAt:(uint32_t)row
               count:(uint32_t)count
               error:(NSError **)error NS_SWIFT_NAME(deleteRows(at:count:));
/// `insertRowsAt:` for columns, each as wide as the column there.
- (BOOL)insertColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error
    NS_SWIFT_NAME(insertColumns(at:count:));
/// `deleteRowsAt:` for columns.
- (BOOL)deleteColumnsAt:(uint32_t)column
                  count:(uint32_t)count
                  error:(NSError **)error
    NS_SWIFT_NAME(deleteColumns(at:count:));
@end

/// `odr::TableColumn`.
NS_SWIFT_NAME(TableColumn)
@interface ODRTableColumn : ODRElement
@property(nonatomic, readonly) ODRTableColumnStyle *style;
@end

/// `odr::TableRow`.
NS_SWIFT_NAME(TableRow)
@interface ODRTableRow : ODRElement
@property(nonatomic, readonly) ODRTableRowStyle *style;
@end

/// `odr::TableCell`.
NS_SWIFT_NAME(TableCell)
@interface ODRTableCell : ODRElement
@property(nonatomic, readonly) BOOL isCovered;
@property(nonatomic, readonly) ODRTableDimensions span;
@property(nonatomic, readonly) ODRValueType valueType;
@property(nonatomic, readonly) ODRTableCellStyle *style;
@end

/// `odr::DrawingPath`: an outline, in the user-space box `x`/`y`/`width`/
/// `height` that the shape's own box stretches to.
NS_SWIFT_NAME(DrawingPath)
@interface ODRDrawingPath : NSObject
@property(nonatomic, readonly, copy) NSString *data;
@property(nonatomic, readonly) double x;
@property(nonatomic, readonly) double y;
@property(nonatomic, readonly) double width;
@property(nonatomic, readonly) double height;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// `odr::DrawingLine`: the two ends of a line shape, in the parent's space.
NS_SWIFT_NAME(DrawingLine)
@interface ODRDrawingLine : NSObject
@property(nonatomic, readonly) ODRMeasure *x1;
@property(nonatomic, readonly) ODRMeasure *y1;
@property(nonatomic, readonly) ODRMeasure *x2;
@property(nonatomic, readonly) ODRMeasure *y2;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// `odr::DrawingTransform`.
NS_SWIFT_NAME(DrawingTransform)
@interface ODRDrawingTransform : NSObject
@property(nonatomic, readonly) double a;
@property(nonatomic, readonly) double b;
@property(nonatomic, readonly) double c;
@property(nonatomic, readonly) double d;
@property(nonatomic, readonly) ODRMeasure *e;
@property(nonatomic, readonly) ODRMeasure *f;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// `odr::Frame`.
NS_SWIFT_NAME(Frame)
@interface ODRFrame : ODRElement
@property(nonatomic, readonly) ODRShapeType shapeType;
@property(nonatomic, readonly) ODRAnchorType anchorType;
@property(nonatomic, readonly, nullable) ODRMeasure *x;
@property(nonatomic, readonly, nullable) ODRMeasure *y;
@property(nonatomic, readonly, nullable) ODRMeasure *width;
@property(nonatomic, readonly, nullable) ODRMeasure *height;
/// `int32_t`, boxed; `nil` when the document did not set one.
@property(nonatomic, readonly, nullable) NSNumber *zIndex;
@property(nonatomic, readonly, nullable) ODRDrawingTransform *transform;
/// `nil` for a shape whose geometry we cannot read, leaving its box.
@property(nonatomic, readonly, nullable) ODRDrawingPath *path;
/// The ends of an `ODRShapeTypeLine`, which states them instead of a box.
@property(nonatomic, readonly, nullable) ODRDrawingLine *line;
/// `ODRTextPathMode`, boxed; `nil` for any frame but a Fontwork shape, whose
/// path guides the text and is not drawn.
@property(nonatomic, readonly, nullable) NSNumber *textPath;
@property(nonatomic, readonly) ODRGraphicStyle *style;
/// Puts the box at `x` and `y`, measured as `x` and `y` are read.
- (BOOL)moveToX:(ODRMeasure *)x
              y:(ODRMeasure *)y
          error:(NSError **)error NS_SWIFT_NAME(move(x:y:));
/// Makes the box `width` by `height`, a positive size.
- (BOOL)resizeToWidth:(ODRMeasure *)width
               height:(ODRMeasure *)height
                error:(NSError **)error NS_SWIFT_NAME(resize(width:height:));
@end

/// `odr::Image`.
NS_SWIFT_NAME(Image)
@interface ODRImage : ODRElement
/// Stored inside the document rather than referenced from outside.
@property(nonatomic, readonly) BOOL isInternal;
/// The backing file for an internal image.
@property(nonatomic, readonly, nullable) ODRFile *file;
@property(nonatomic, readonly, copy) NSString *href;
/// The text alternative its author gave the picture, nil without one.
/// `odr::Image::description`, renamed clear of `NSObject.description`.
@property(nonatomic, readonly, copy, nullable) NSString *imageDescription;
@end

NS_ASSUME_NONNULL_END

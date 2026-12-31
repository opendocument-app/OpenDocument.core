#import <Foundation/Foundation.h>

#import <OdrCoreObjC/ODRDocumentElement.h>
#import <OdrCoreObjC/ODRFile.h>
#import <OdrCoreObjC/ODRFilesystem.h>
#import <OdrCoreObjC/ODRStyle.h>

NS_ASSUME_NONNULL_BEGIN

/// A cell of a sheet, by the sheet's ordinal — `odr::SheetPosition`.
NS_SWIFT_NAME(SheetPosition)
@interface ODRSheetPosition : NSObject

- (instancetype)initWithSheet:(uint32_t)sheet
                       column:(uint32_t)column
                          row:(uint32_t)row NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

@property(nonatomic, readonly) uint32_t sheet;
@property(nonatomic, readonly) uint32_t column;
@property(nonatomic, readonly) uint32_t row;

@end

/// An operation that `-[ODRDocument editFitting:error:]` left out —
/// `odr::RefusedEdit`.
NS_SWIFT_NAME(RefusedEdit)
@interface ODRRefusedEdit : NSObject

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

/// Its place among the operations.
@property(nonatomic, readonly) uint32_t index;
/// Its name, such as `setCell`; empty where it states none.
@property(nonatomic, readonly) NSString *op;
/// Why, in English, for a log.
@property(nonatomic, readonly) NSString *message;

@end

/// What `-[ODRDocument recalculateWithError:]` did — `odr::Recalculation`.
/// Each list is in reading order.
NS_SWIFT_NAME(Recalculation)
@interface ODRRecalculation : NSObject

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

/// The formula cells whose result changed, or that had none before.
@property(nonatomic, readonly) NSArray<ODRSheetPosition *> *changed;
/// The cells of a cycle, which have no result.
@property(nonatomic, readonly) NSArray<ODRSheetPosition *> *circular;
/// Stale formula cells the evaluator cannot resolve.
@property(nonatomic, readonly) NSArray<ODRSheetPosition *> *unevaluated;

@end

@class ODRTextDocument;
@class ODRSpreadsheet;
@class ODRPresentation;
@class ODRDrawing;

/// A decoded document — `odr::Document`. Obtained from `ODRDocumentFile`.
/// What only one `ODRDocumentType` answers is on its handle: `asSpreadsheet`,
/// `asPresentation`, `asDrawing` and `asTextDocument`.
NS_SWIFT_NAME(Document)
@interface ODRDocument : NSObject

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

/// A new document of `type`, with one empty paragraph or one empty sheet.
/// Fails for a type whose capabilities do not state `create`.
+ (nullable ODRDocument *)createWithFileType:(ODRFileType)type
                                       error:(NSError **)error
    NS_SWIFT_NAME(create(fileType:));

/// Each fails unless `documentType` matches.
- (nullable ODRTextDocument *)asTextDocumentWithError:(NSError **)error
    NS_SWIFT_NAME(asTextDocument());
- (nullable ODRSpreadsheet *)asSpreadsheetWithError:(NSError **)error
    NS_SWIFT_NAME(asSpreadsheet());
- (nullable ODRPresentation *)asPresentationWithError:(NSError **)error
    NS_SWIFT_NAME(asPresentation());
- (nullable ODRDrawing *)asDrawingWithError:(NSError **)error
    NS_SWIFT_NAME(asDrawing());

@property(nonatomic, readonly) ODRFileType fileType;
@property(nonatomic, readonly) ODRDocumentType documentType;
/// The language the document states for its content, as a BCP 47 tag such as
/// `de-DE`; nil where it states none.
@property(nonatomic, readonly, nullable) NSString *locale;

/// Whether edits can be applied back to this document.
@property(nonatomic, readonly) BOOL isEditable;
/// Whether `saveTo:` works. Ask separately for the encrypted case.
@property(nonatomic, readonly) BOOL isSavable;
/// Whether `saveTo:password:` works.
@property(nonatomic, readonly) BOOL isSavableEncrypted;
/// Lets a document that was decrypted be saved without a password, which
/// writes its content in the clear.
- (void)removePassword;

/// Applies the operations our browser-side editor produces, in order.
///
/// Editing a single element in process is `ODRText.setContent:` and needs none
/// of this.
- (BOOL)edit:(NSString *)operations
       error:(NSError **)error NS_SWIFT_NAME(edit(operations:));
/// Applies what it can of operations that `edit` refuses, and answers the ones
/// it left out. It skips a refused operation that only sets a property or a
/// cell, and leaves out all that follow any other.
- (nullable NSArray<ODRRefusedEdit *> *)editFitting:(NSString *)operations
                                              error:(NSError **)error
    NS_SWIFT_NAME(editFitting(operations:));

/// Recalculates stale formulas and stores their results; save does this after
/// edits. Empty for a document that is no spreadsheet.
- (nullable ODRRecalculation *)recalculateWithError:(NSError **)error
    NS_SWIFT_NAME(recalculate());

- (BOOL)saveTo:(NSString *)path error:(NSError **)error;
/// Encrypts the file. Fails for a password that is empty or holds a NUL.
- (BOOL)saveTo:(NSString *)path
      password:(NSString *)password
         error:(NSError **)error;

/// The saved document as bytes.
- (nullable NSData *)saveToMemoryWithError:(NSError **)error
    NS_SWIFT_NAME(saveToMemory());
- (nullable NSData *)saveToMemoryWithPassword:(NSString *)password
                                        error:(NSError **)error
    NS_SWIFT_NAME(saveToMemory(password:));

/// The document's parts as a filesystem.
- (nullable ODRFilesystem *)filesystemWithError:(NSError **)error
    NS_SWIFT_NAME(filesystem());

/// The root of the element tree. Elements keep this document alive.
- (nullable ODRElement *)rootElementWithError:(NSError **)error
    NS_SWIFT_NAME(rootElement());

/// The element `ODRElement.identifier` handed out, or `nil` where this
/// document holds no such id. Not an error, so it does not throw — an id that
/// is gone is the ordinary answer.
- (nullable ODRElement *)elementWithIdentifier:(uint64_t)identifier
    NS_SWIFT_NAME(element(identifier:));

#pragma mark - Structural edits

/// Each fails where the engine cannot write, and for an element of another
/// document.

/// Removes an element and its subtree; its identifier stays taken. A sheet or
/// a slide goes with what the format keeps for it; a reference to a removed
/// sheet becomes `#REF!`, and the last sheet of a workbook fails.
- (BOOL)removeElement:(ODRElement *)element
                error:(NSError **)error NS_SWIFT_NAME(remove(_:));

/// A run before `anchor`, in the same parent, so it takes the same style.
- (nullable ODRText *)insertTextBefore:(ODRText *)anchor
                                  text:(NSString *)text
                                 error:(NSError **)error
    NS_SWIFT_NAME(insertText(before:text:));

/// A run after `anchor`, in the same parent.
- (nullable ODRText *)insertTextAfter:(ODRText *)anchor
                                 text:(NSString *)text
                                error:(NSError **)error
    NS_SWIFT_NAME(insertText(after:text:));

/// A run as the last child of `parent`.
- (nullable ODRText *)appendTextTo:(ODRElement *)parent
                              text:(NSString *)text
                             error:(NSError **)error
    NS_SWIFT_NAME(appendText(to:text:));

/// A picture frame before `anchor`, as a character: `data`, a PNG, JPEG or
/// GIF image of `mediaType`, `width` by `height` in a fixed unit.
- (nullable ODRFrame *)insertImageBefore:(ODRText *)anchor
                                    data:(NSData *)data
                               mediaType:(NSString *)mediaType
                                   width:(ODRMeasure *)width
                                  height:(ODRMeasure *)height
                                   error:(NSError **)error
    NS_SWIFT_NAME(insertImage(before:data:mediaType:width:height:));

/// A picture frame after `anchor`, as `insertImage(before:)`.
- (nullable ODRFrame *)insertImageAfter:(ODRText *)anchor
                                   data:(NSData *)data
                              mediaType:(NSString *)mediaType
                                  width:(ODRMeasure *)width
                                 height:(ODRMeasure *)height
                                  error:(NSError **)error
    NS_SWIFT_NAME(insertImage(after:data:mediaType:width:height:));

/// A picture frame as the last child of `paragraph`, as
/// `insertImage(before:)`.
- (nullable ODRFrame *)appendImageTo:(ODRParagraph *)paragraph
                                data:(NSData *)data
                           mediaType:(NSString *)mediaType
                               width:(ODRMeasure *)width
                              height:(ODRMeasure *)height
                               error:(NSError **)error
    NS_SWIFT_NAME(appendImage(to:data:mediaType:width:height:));

/// A freehand stroke over the text, anchored to `paragraph`: `points` is x0,
/// y0, x1, y1, ... in points from the top left of its text area, y down. The
/// color is opaque, the width in a fixed unit.
- (nullable ODRFrame *)insertStrokeInParagraph:(ODRParagraph *)paragraph
                                        points:(NSArray<NSNumber *> *)points
                                         color:(ODRColor)color
                                         width:(ODRMeasure *)width
                                         error:(NSError **)error
    NS_SWIFT_NAME(insertStroke(in:points:color:width:));

/// A comment before `anchor` by `author` at `date` (ISO 8601), holding one
/// paragraph of `text`.
- (nullable ODRAnnotation *)insertAnnotationBefore:(ODRText *)anchor
                                            author:(NSString *)author
                                              date:(NSString *)date
                                              text:(NSString *)text
                                             error:(NSError **)error
    NS_SWIFT_NAME(insertAnnotation(before:author:date:text:));

/// A comment after `anchor`, as `insertAnnotation(before:)`.
- (nullable ODRAnnotation *)insertAnnotationAfter:(ODRText *)anchor
                                           author:(NSString *)author
                                             date:(NSString *)date
                                             text:(NSString *)text
                                            error:(NSError **)error
    NS_SWIFT_NAME(insertAnnotation(after:author:date:text:));

/// A comment as the last child of `paragraph`, as
/// `insertAnnotation(before:)`.
- (nullable ODRAnnotation *)appendAnnotationTo:(ODRParagraph *)paragraph
                                        author:(NSString *)author
                                          date:(NSString *)date
                                          text:(NSString *)text
                                         error:(NSError **)error
    NS_SWIFT_NAME(appendAnnotation(to:author:date:text:));

/// Splits `paragraph` after `after` — one of its descendants — into a new
/// paragraph of the same style. A `nil` `after` moves every child.
- (nullable ODRParagraph *)splitParagraph:(ODRParagraph *)paragraph
                                    after:(nullable ODRElement *)after
                                    error:(NSError **)error
    NS_SWIFT_NAME(splitParagraph(_:after:));

/// `paragraph` takes the children of the paragraph after it, which then goes.
- (BOOL)mergeParagraphWithNext:(ODRParagraph *)paragraph
                         error:(NSError **)error
    NS_SWIFT_NAME(mergeParagraphWithNext(_:));

/// An empty paragraph after `paragraph`, of the same style.
- (nullable ODRParagraph *)insertParagraphAfter:(ODRParagraph *)paragraph
                                          error:(NSError **)error
    NS_SWIFT_NAME(insertParagraph(after:));

/// A table of `rows` by `columns` before `paragraph`, a paragraph of the body:
/// as wide as the text, with plain borders and an empty paragraph in each
/// cell.
- (nullable ODRTable *)insertTableBefore:(ODRParagraph *)paragraph
                                    rows:(uint32_t)rows
                                 columns:(uint32_t)columns
                                   error:(NSError **)error
    NS_SWIFT_NAME(insertTable(before:rows:columns:));

@end

/// A text document — `odr::TextDocument`.
NS_SWIFT_NAME(TextDocument)
@interface ODRTextDocument : ODRDocument
@end

/// A spreadsheet: its sheets — `odr::Spreadsheet`.
NS_SWIFT_NAME(Spreadsheet)
@interface ODRSpreadsheet : ODRDocument

/// An empty sheet at `index` among the sheets. An empty `name` takes the
/// first free `SheetN`; a name another sheet has, ignoring case, fails.
- (nullable ODRSheet *)insertSheetAtIndex:(uint32_t)index
                                     name:(NSString *)name
                                    error:(NSError **)error
    NS_SWIFT_NAME(insertSheet(at:name:));

/// Puts `sheet` at `index` among the sheets, counted after the move.
- (BOOL)moveSheet:(ODRSheet *)sheet
          toIndex:(uint32_t)index
            error:(NSError **)error NS_SWIFT_NAME(moveSheet(_:to:));

/// A freehand stroke on the sheet: `points` is x0, y0, x1, y1, ... in points
/// from the top left of A1, y down. The color is opaque, the width in a fixed
/// unit.
- (nullable ODRFrame *)insertStrokeOnSheet:(ODRSheet *)sheet
                                    points:(NSArray<NSNumber *> *)points
                                     color:(ODRColor)color
                                     width:(ODRMeasure *)width
                                     error:(NSError **)error
    NS_SWIFT_NAME(insertStroke(on:points:color:width:));

@end

/// A presentation: its slides — `odr::Presentation`.
NS_SWIFT_NAME(Presentation)
@interface ODRPresentation : ODRDocument

/// The layouts `insertSlide` starts a slide from, each the empty slide it
/// makes, outside the document and refusing edits; empty where the engine
/// cannot insert a slide.
- (nullable NSArray<ODRSlide *> *)slideLayoutsWithError:(NSError **)error
    NS_SWIFT_NAME(slideLayouts());

/// An empty slide at `index` among the slides, as the `layout`-th of
/// `slideLayouts`.
- (nullable ODRSlide *)insertSlideAtIndex:(uint32_t)index
                                   layout:(uint32_t)layout
                                    error:(NSError **)error
    NS_SWIFT_NAME(insertSlide(at:layout:));

/// Puts `slide` at `index` among the slides, counted after the move.
- (BOOL)moveSlide:(ODRSlide *)slide
          toIndex:(uint32_t)index
            error:(NSError **)error NS_SWIFT_NAME(moveSlide(_:to:));

/// A text box with one empty paragraph on a slide, drawing no fill and no
/// outline. Every length needs a fixed unit, and the size must be positive.
- (nullable ODRFrame *)insertTextBoxOnPage:(ODRElement *)page
                                         x:(ODRMeasure *)x
                                         y:(ODRMeasure *)y
                                     width:(ODRMeasure *)width
                                    height:(ODRMeasure *)height
                                     error:(NSError **)error
    NS_SWIFT_NAME(insertTextBox(on:x:y:width:height:));

/// A picture frame on the page: `data`, a PNG, JPEG or GIF image of
/// `mediaType`. Every length needs a fixed unit, and the size must be
/// positive.
- (nullable ODRFrame *)insertImageOnPage:(ODRElement *)page
                                       x:(ODRMeasure *)x
                                       y:(ODRMeasure *)y
                                   width:(ODRMeasure *)width
                                  height:(ODRMeasure *)height
                                    data:(NSData *)data
                               mediaType:(NSString *)mediaType
                                   error:(NSError **)error
    NS_SWIFT_NAME(insertImage(on:x:y:width:height:data:mediaType:));

/// A freehand stroke on the page: `points` is x0, y0, x1, y1, ... in points
/// from its top left, y down. The color is opaque, the width in a fixed unit.
- (nullable ODRFrame *)insertStrokeOnPage:(ODRElement *)page
                                   points:(NSArray<NSNumber *> *)points
                                    color:(ODRColor)color
                                    width:(ODRMeasure *)width
                                    error:(NSError **)error
    NS_SWIFT_NAME(insertStroke(on:points:color:width:));

@end

/// A drawing: its pages — `odr::Drawing`.
NS_SWIFT_NAME(Drawing)
@interface ODRDrawing : ODRDocument

/// A text box with one empty paragraph on a drawing page, drawing no fill and
/// no outline. Every length needs a fixed unit, and the size must be positive.
- (nullable ODRFrame *)insertTextBoxOnPage:(ODRElement *)page
                                         x:(ODRMeasure *)x
                                         y:(ODRMeasure *)y
                                     width:(ODRMeasure *)width
                                    height:(ODRMeasure *)height
                                     error:(NSError **)error
    NS_SWIFT_NAME(insertTextBox(on:x:y:width:height:));

/// A picture frame on the page: `data`, a PNG, JPEG or GIF image of
/// `mediaType`. Every length needs a fixed unit, and the size must be
/// positive.
- (nullable ODRFrame *)insertImageOnPage:(ODRElement *)page
                                       x:(ODRMeasure *)x
                                       y:(ODRMeasure *)y
                                   width:(ODRMeasure *)width
                                  height:(ODRMeasure *)height
                                    data:(NSData *)data
                               mediaType:(NSString *)mediaType
                                   error:(NSError **)error
    NS_SWIFT_NAME(insertImage(on:x:y:width:height:data:mediaType:));

/// A freehand stroke on the page: `points` is x0, y0, x1, y1, ... in points
/// from its top left, y down. The color is opaque, the width in a fixed unit.
- (nullable ODRFrame *)insertStrokeOnPage:(ODRElement *)page
                                   points:(NSArray<NSNumber *> *)points
                                    color:(ODRColor)color
                                    width:(ODRMeasure *)width
                                    error:(NSError **)error
    NS_SWIFT_NAME(insertStroke(on:points:color:width:));

@end

NS_ASSUME_NONNULL_END

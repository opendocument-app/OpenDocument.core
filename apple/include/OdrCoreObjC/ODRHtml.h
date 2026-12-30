#import <Foundation/Foundation.h>

#import <OdrCoreObjC/ODRFilesystem.h>
#import <OdrCoreObjC/ODRStyle.h>
#import <OdrCoreObjC/ODRTable.h>

NS_ASSUME_NONNULL_BEGIN

@class ODRDecodedFile;
@class ODRDocument;
@class ODRFile;
@class ODRLogger;

typedef NS_ENUM(NSInteger, ODRHtmlResourceType) {
  ODRHtmlResourceTypeHtmlFragment = 0,
  ODRHtmlResourceTypeCss,
  ODRHtmlResourceTypeJs,
  ODRHtmlResourceTypeImage,
  ODRHtmlResourceTypeFont,
  ODRHtmlResourceTypeMedia,
  ODRHtmlResourceTypeFile,
} NS_SWIFT_NAME(HtmlResourceType);

typedef NS_ENUM(NSInteger, ODRHtmlTableGridlines) {
  ODRHtmlTableGridlinesNone = 0,
  ODRHtmlTableGridlinesSoft,
  ODRHtmlTableGridlinesHard,
} NS_SWIFT_NAME(HtmlTableGridlines);

/// The colors the emitted HTML renders against. `ODRFileTypeCapabilities`
/// says which views honor it.
typedef NS_ENUM(NSInteger, ODRHtmlColorScheme) {
  /// A white page, carrying the colors the document gives its content.
  ODRHtmlColorSchemeLight = 0,
  /// A dark page, which the document's own text and fill colors give way to.
  ODRHtmlColorSchemeDark,
  /// Light or dark, by the reader's `prefers-color-scheme`.
  ODRHtmlColorSchemeSystem,
} NS_SWIFT_NAME(HtmlColorScheme);

/// The zoom a view opens at, and who fits it: the browser through the viewport
/// meta tag, which desktop browsers ignore, or the view itself.
typedef NS_ENUM(NSInteger, ODRHtmlViewportMode) {
  /// Fixed-size paged content fits the width; reflowing content is actual size.
  ODRHtmlViewportModeAutomatic = 0,
  ODRHtmlViewportModeFitWidth,
  ODRHtmlViewportModeActualSize,
  /// No viewport meta tag at all.
  ODRHtmlViewportModeNone,
  /// The view measures and applies the fit itself, and keeps it current.
  ODRHtmlViewportModeFitWidthByView,
} NS_SWIFT_NAME(HtmlViewportMode);

/// What one view shows — `odr::HtmlViewKind`.
typedef NS_ENUM(NSInteger, ODRHtmlViewKind) {
  /// All of it, also of a file that is no document.
  ODRHtmlViewKindDocument = 0,
  ODRHtmlViewKindSlide,
  ODRHtmlViewKindSheet,
  /// Of a drawing or a pdf.
  ODRHtmlViewKindPage,
} NS_SWIFT_NAME(HtmlViewKind);

/// How a view of sheets, slides, drawing pages or pdf pages lays them out —
/// `odr::HtmlPageLayout`.
typedef NS_ENUM(NSInteger, ODRHtmlPageLayout) {
  /// Every page in one column.
  ODRHtmlPageLayoutContinuous = 0,
  /// One page shown at a time; the page script switches.
  ODRHtmlPageLayoutSingle,
} NS_SWIFT_NAME(HtmlPageLayout);

/// How far an edit in a document view may reach. Host policy, not an engine
/// fact.
typedef NS_ENUM(NSInteger, ODRHtmlEditingScope) {
  /// Inside one paragraph: no split and no merge; in a sheet, no formula input
  /// and no results before a save.
  ODRHtmlEditingScopeParagraph = 0,
  /// Across paragraphs: every operation.
  ODRHtmlEditingScopeDocument,
} NS_SWIFT_NAME(HtmlEditingScope);

/// How text is emitted in PDF→HTML output.
typedef NS_ENUM(NSInteger, ODRPdfTextMode) {
  /// A visual layer plus a transparent selection layer, like pdf.js.
  ODRPdfTextModeDualLayer = 0,
  /// One combined layer with glyphs mapped to Unicode, like pdf2htmlEX.
  ODRPdfTextModeSingleLayer,
} NS_SWIFT_NAME(PdfTextMode);

typedef NS_ENUM(NSInteger, ODRHtmlFontSourceType) {
  ODRHtmlFontSourceTypeDocument = 0,
  ODRHtmlFontSourceTypeDirectory,
  ODRHtmlFontSourceTypeFaces,
  ODRHtmlFontSourceTypeSystem,
} NS_SWIFT_NAME(HtmlFontSourceType);

/// One face of a family, in a file or at a url. `odr::HtmlFontFace`.
NS_SWIFT_NAME(HtmlFontFace)
@interface ODRHtmlFontFace : NSObject
@property(nonatomic, readonly, copy) NSString *family;
@property(nonatomic, readonly) ODRFontWeight weight;
@property(nonatomic, readonly) ODRFontStyle style;
/// The path or url, as `isURL` says.
@property(nonatomic, readonly, copy) NSString *location;
@property(nonatomic, readonly) BOOL isURL;

/// A face read from `path` and written into the page or next to it.
+ (instancetype)faceWithFamily:(NSString *)family
                          path:(NSString *)path
                        weight:(ODRFontWeight)weight
                         style:(ODRFontStyle)style
    NS_SWIFT_NAME(file(family:path:weight:style:));
/// A face the page loads from `url` itself.
+ (instancetype)faceWithFamily:(NSString *)family
                           url:(NSString *)url
                        weight:(ODRFontWeight)weight
                         style:(ODRFontStyle)style
    NS_SWIFT_NAME(url(family:url:weight:style:));

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Where the fonts a document names come from. `odr::HtmlFontSource`.
NS_SWIFT_NAME(HtmlFontSource)
@interface ODRHtmlFontSource : NSObject
@property(nonatomic, readonly) ODRHtmlFontSourceType type;
/// The directory of a directory source, else `nil`.
@property(nonatomic, readonly, copy, nullable) NSString *path;
/// The faces of a faces source, else `nil`.
@property(nonatomic, readonly, copy, nullable)
    NSArray<ODRHtmlFontFace *> *faces;

/// The fonts the document embeds.
+ (instancetype)documentSource NS_SWIFT_NAME(document());
/// The font files under `path`, by the family each names.
+ (instancetype)directorySourceWithPath:(NSString *)path
    NS_SWIFT_NAME(directory(_:));
/// Faces the host names one by one, such as ones it downloaded.
+ (instancetype)facesSourceWithFaces:(NSArray<ODRHtmlFontFace *> *)faces
    NS_SWIFT_NAME(faces(_:));
/// The fonts installed where the page is shown.
+ (instancetype)systemSource NS_SWIFT_NAME(system());

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// How to render — `odr::HtmlConfig`. Every property starts at the C++ default.
NS_SWIFT_NAME(HtmlConfig)
@interface ODRHtmlConfig : NSObject

/// The defaults, including the odr core data path resolved at construction.
- (instancetype)init;
/// The defaults, with `outputPath` set.
- (instancetype)initWithOutputPath:(NSString *)outputPath;

@property(nonatomic, copy) NSString *documentOutputFileName;
@property(nonatomic, copy) NSString *slideOutputFileName;
@property(nonatomic, copy) NSString *sheetOutputFileName;
@property(nonatomic, copy) NSString *pageOutputFileName;

@property(nonatomic) BOOL embedImages;
/// Embed every font file `fontSources` offers as data urls too; linked
/// otherwise.
@property(nonatomic) BOOL embedFonts;
/// Load the images a document names outside itself, and keep its relative
/// links. Off, only a navigable scheme leaves the view, in a new window.
@property(nonatomic) BOOL allowExternalContent;
@property(nonatomic) BOOL embedShippedResources;

/// Where the shipped css/js live. `nil` keeps odrcore's own data path, which is
/// what the framework's bootstrap already points at — do not set it to the
/// empty string.
@property(nonatomic, copy, nullable) NSString *resourcePath;
@property(nonatomic) BOOL relativeResourcePaths;

@property(nonatomic) BOOL editable;
/// How much of the document editor the page offers; it refuses the rest with
/// `ODRErrorCode` 1010, `outOfScope`.
@property(nonatomic) ODRHtmlEditingScope editingScope;
/// What an empty frame on a slide or drawing page shows while editing; `nil`
/// shows "Add text", empty shows nothing.
@property(nonatomic, copy, nullable) NSString *editingFramePrompt;
/// Whether the page carries the module that takes another participant's
/// edits past its own unanswered ones, about 730 KB. Needs `editable`.
@property(nonatomic) BOOL collaborativeEditing;
/// Whether the view's scripts take the keys that move the selection.
@property(nonatomic) BOOL keyboardNavigation;
/// Whether the view's scripts take the editing chords: undo and redo.
@property(nonatomic) BOOL keyboardShortcuts;
/// Whether a click opens the sheet editor; `nil` asks the pointer.
@property(nonatomic, strong, nullable)
    NSNumber *sheetEditOnClick NS_REFINED_FOR_SWIFT;
/// The function, as a path from `window`, that takes every `odr.on*` callback
/// as a JSON string. Empty sends nothing.
@property(nonatomic, copy) NSString *hostMessageHandler;
/// The origin of the page that embeds the view in a frame, which may then call
/// the page's API with `postMessage`. Empty takes no calls.
@property(nonatomic, copy) NSString *hostOrigin;
@property(nonatomic) BOOL textDocumentMargin;
@property(nonatomic) BOOL textDocumentPagination;
@property(nonatomic) BOOL textDocumentPageBreaks;
@property(nonatomic) BOOL textDocumentPageBorders;
@property(nonatomic) BOOL textDocumentPageAnimation;
/// The size the text of a text document opens at, 1 being the size it states.
@property(nonatomic) double textScale;

@property(nonatomic) ODRHtmlColorScheme colorScheme;

/// `nil` for no limit.
@property(nonatomic, strong, nullable)
    NSValue *spreadsheetLimit NS_REFINED_FOR_SWIFT;
/// Most cells written for one sheet; bounds the rows by the sheet's width.
/// `nil` for no budget.
@property(nonatomic, strong, nullable)
    NSNumber *spreadsheetCellLimit NS_REFINED_FOR_SWIFT;
@property(nonatomic) BOOL spreadsheetLimitByContent;
/// Whether the page draws the empty grid past a sheet's content.
@property(nonatomic) BOOL spreadsheetGrid;
@property(nonatomic) ODRHtmlTableGridlines spreadsheetGridlines;
/// How much of a sheet's body is held back while `<head>` collects the classes
/// its cells name.
@property(nonatomic) unsigned long long spreadsheetStyleBuffer;

@property(nonatomic) ODRHtmlViewportMode viewportMode;
/// Overrides `viewportMode` for spreadsheets when set.
@property(nonatomic, strong, nullable)
    NSNumber *spreadsheetViewportMode NS_REFINED_FOR_SWIFT;
/// How a view of sheets, slides, drawing pages or pdf pages lays them out.
@property(nonatomic) ODRHtmlPageLayout pageLayout;
/// Draw each slide, drawing page and pdf page as a sheet on a backdrop; off,
/// edge to edge.
@property(nonatomic) BOOL pageBorders;
/// Raw `content` for the viewport meta tag; overrides the modes above.
@property(nonatomic, copy, nullable) NSString *viewportContent;
/// The width the output is shown at, in css pixels; fits paged content to it.
@property(nonatomic, strong, nullable)
    NSNumber *viewportWidth NS_REFINED_FOR_SWIFT;
/// The zoom the view opens at, 1 being actual size; `nil` follows the fit.
@property(nonatomic, strong, nullable)
    NSNumber *initialZoom NS_REFINED_FOR_SWIFT;
/// Lay out only the lines, rows, pages and slides near the viewport.
@property(nonatomic) BOOL lazyLayout;
/// Load the chunks of a text file, a sheet and a pdf after the first as the
/// reader comes near, and write a search index of their text beside them.
@property(nonatomic) BOOL lazyLoading;

/// The least distance the generated content keeps from the view's border. A
/// set side raises the inset the view already has, never lowers it.
@property(nonatomic, strong) ODRDirectionalMeasure *minContentMargin;

/// Ends the class names, the ids and the pdf fonts the renderer makes up, so
/// that views of several files fit into one page. A `-`, then letters, digits,
/// `-` and `_`.
@property(nonatomic, copy) NSString *nameSuffix;

/// Write a view as an element to put into another page: its styles and its
/// content, without `<html>`, `<head>` and scripts.
@property(nonatomic) BOOL fragment;

@property(nonatomic) BOOL formatHtml;
/// Repeated `htmlIndentString` per nesting level; 0 disables indentation.
@property(nonatomic) uint8_t htmlIndent;
@property(nonatomic, copy) NSString *htmlIndentString;

/// Render only pages `[begin, end)`, 0-based. `nil` end means to the last page.
@property(nonatomic) uint32_t pageRangeBegin;
@property(nonatomic, strong, nullable)
    NSNumber *pageRangeEnd NS_REFINED_FOR_SWIFT;

@property(nonatomic) ODRPdfTextMode pdfTextMode;
@property(nonatomic, copy) NSArray<NSString *> *pdfDualLayerFallbackFonts;
/// Where the fonts a document names come from, asked in order.
@property(nonatomic, copy) NSArray<ODRHtmlFontSource *> *fontSources;
@property(nonatomic) double pdfDualLayerFallbackFontSizeAdjust;
/// Whether an armed annotation tool marks each selection as it is made.
@property(nonatomic) BOOL pdfAnnotationMarkOnSelection;
/// Honor `ODRPdfFile.permissions`, as pdf.js `enablePermissions` does.
@property(nonatomic) BOOL pdfEnforcePermissions;

@property(nonatomic, copy, nullable) NSString *outputPath;

@end

/// A file the rendered HTML refers to — `odr::HtmlResource`.
NS_SWIFT_NAME(HtmlResource)
@interface ODRHtmlResource : NSObject
@property(nonatomic, readonly) ODRHtmlResourceType type;
@property(nonatomic, readonly, copy) NSString *mimeType;
@property(nonatomic, readonly, copy) NSString *name;
@property(nonatomic, readonly, copy) NSString *path;
/// The backing file, when the resource has one.
@property(nonatomic, readonly, nullable) ODRFile *file;
/// Shipped with odrcore rather than extracted from the document.
@property(nonatomic, readonly) BOOL isShipped;
@property(nonatomic, readonly) BOOL isExternal;
@property(nonatomic, readonly) BOOL isAccessible;
/// Where the renderer decided to put it; `nil` if it was not relocated.
@property(nonatomic, readonly, nullable, copy) NSString *location;

/// The resource bytes.
- (nullable NSData *)dataWithError:(NSError **)error NS_SWIFT_NAME(data());

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// One emitted HTML file — `odr::HtmlPage`.
NS_SWIFT_NAME(HtmlPage)
@interface ODRHtmlPage : NSObject
@property(nonatomic, readonly, copy) NSString *name;
@property(nonatomic, readonly, copy) NSString *path;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Materialised HTML output — `odr::Html`.
NS_SWIFT_NAME(Html)
@interface ODRHtml : NSObject
@property(nonatomic, readonly) NSArray<ODRHtmlPage *> *pages;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// What a view leaves out of the sheet it renders. `odr::HtmlSheetCut`.
NS_SWIFT_NAME(HtmlSheetCut)
@interface ODRHtmlSheetCut : NSObject
/// The extent the sheet's cells span.
@property(nonatomic, readonly) ODRTableDimensions content;
/// The extent the markup carries.
@property(nonatomic, readonly) ODRTableDimensions rendered;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// The size of a page as shown, in points. `odr::HtmlPageSize`.
NS_SWIFT_NAME(HtmlPageSize)
@interface ODRHtmlPageSize : NSObject
@property(nonatomic, readonly) double width;
@property(nonatomic, readonly) double height;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// One renderable view of a document — a slide, a sheet, a page, or the whole
/// thing. `odr::HtmlView`.
NS_SWIFT_NAME(HtmlView)
@interface ODRHtmlView : NSObject
@property(nonatomic, readonly, copy) NSString *name;
@property(nonatomic, readonly) NSUInteger index;
/// The path this view is served at.
@property(nonatomic, readonly, copy) NSString *path;
@property(nonatomic, readonly) ODRHtmlViewKind kind;
/// The size of the first page this view shows, such as for the paper of a
/// print, or `nil` for a sheet and for what has no pages or states no size.
@property(nonatomic, readonly, nullable) ODRHtmlPageSize *pageSize;

/// The sheet this view cuts down to `spreadsheetLimit` and
/// `spreadsheetCellLimit`, or `nil` where it writes every cell.
@property(nonatomic, readonly, nullable) ODRHtmlSheetCut *sheetCut;

/// Renders the view. The resources it refers to come back alongside it.
- (nullable NSString *)writeHtmlWithResources:
                           (NSArray<ODRHtmlResource *> *_Nullable *_Nullable)
                               resources
                                        error:(NSError **)error
    NS_SWIFT_NAME(writeHtml(resources:));

/// Writes this view and everything it needs below `outputPath`.
- (nullable ODRHtml *)bringOfflineTo:(NSString *)outputPath
                               error:(NSError **)error
    NS_SWIFT_NAME(bringOffline(to:));

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Edits what a service renders, one transaction at a time —
/// `odr::HtmlEditSession`. It outlives the service.
///
/// Not safe beside a render of the same service: the caller serialises the two.
NS_SWIFT_NAME(HtmlEditSession)
@interface ODRHtmlEditSession : NSObject

/// Applies what `odr.onTransaction` reported, rolling back reversible edits on
/// failure. A failed rollback invalidates the session: this and every later
/// call fail with `ODRErrorEditRollbackFailed`; reload the document. Answers
/// JSON with the `revision` for the page's `ack`. Fails with
/// `ODRErrorEditConflict` if it cannot run after what was applied since its
/// base.
- (nullable NSString *)applyTransaction:(NSString *)transaction
                                  error:(NSError **)error
    NS_SWIFT_NAME(apply(_:));
/// The transactions applied so far.
@property(nonatomic, readonly) uint64_t revision;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// The result of translating a file — `odr::HtmlService`.
///
/// Renders on demand: nothing is produced until a view is written or the
/// service is asked for a path, which is what makes serving it over HTTP cheap.
NS_SWIFT_NAME(HtmlService)
@interface ODRHtmlService : NSObject

@property(nonatomic, readonly) NSArray<ODRHtmlView *> *views;

/// Does the up-front work now instead of on the first request.
- (BOOL)warmupWithError:(NSError **)error NS_SWIFT_NAME(warmup());

- (BOOL)existsAtPath:(NSString *)path NS_SWIFT_NAME(exists(path:));
- (nullable NSString *)mimetypeAtPath:(NSString *)path
                                error:(NSError **)error
    NS_SWIFT_NAME(mimetype(path:));

/// The bytes served at `path` — HTML, an image, a font, whatever it is.
- (nullable NSData *)dataAtPath:(NSString *)path
                          error:(NSError **)error NS_SWIFT_NAME(data(path:));

/// Writes every view and its resources below `outputPath`.
- (nullable ODRHtml *)bringOfflineTo:(NSString *)outputPath
                               error:(NSError **)error
    NS_SWIFT_NAME(bringOffline(to:));
/// The same, for a subset of the views.
- (nullable ODRHtml *)bringOfflineTo:(NSString *)outputPath
                               views:(NSArray<ODRHtmlView *> *)views
                               error:(NSError **)error
    NS_SWIFT_NAME(bringOffline(to:views:));

/// Whether `editSession()` has one to hand out: the service renders an editable
/// document.
@property(nonatomic, readonly) BOOL isEditable;
/// The one session that edits what this service renders. Fails where
/// `isEditable` is false.
- (nullable ODRHtmlEditSession *)editSessionWithError:(NSError **)error
    NS_SWIFT_NAME(editSession());

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Translating to HTML — `odr::html`.
NS_SWIFT_NAME(HtmlTranslator)
@interface ODRHtmlTranslator : NSObject

/// Translates a decoded file, dispatching on what it decoded to.
+ (nullable ODRHtmlService *)translateFile:(ODRDecodedFile *)file
                                    config:(ODRHtmlConfig *)config
                                     error:(NSError **)error
    NS_SWIFT_NAME(translate(file:config:));
+ (nullable ODRHtmlService *)translateFile:(ODRDecodedFile *)file
                                    config:(ODRHtmlConfig *)config
                                    logger:(ODRLogger *)logger
                                     error:(NSError **)error
    NS_SWIFT_NAME(translate(file:config:logger:));

/// Translates an already-decoded document.
+ (nullable ODRHtmlService *)translateDocument:(ODRDocument *)document
                                        config:(ODRHtmlConfig *)config
                                         error:(NSError **)error
    NS_SWIFT_NAME(translate(document:config:));

/// Translates a filesystem — a document's parts, or an archive's contents.
+ (nullable ODRHtmlService *)translateFilesystem:(ODRFilesystem *)filesystem
                                          config:(ODRHtmlConfig *)config
                                           error:(NSError **)error
    NS_SWIFT_NAME(translate(filesystem:config:));

/// Translates an archive.
+ (nullable ODRHtmlService *)translateArchive:(ODRArchive *)archive
                                       config:(ODRHtmlConfig *)config
                                        error:(NSError **)error
    NS_SWIFT_NAME(translate(archive:config:));

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

@end

NS_ASSUME_NONNULL_END

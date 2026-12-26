#import <Foundation/Foundation.h>

#import <OdrCoreObjC/ODRStyle.h>

NS_ASSUME_NONNULL_BEGIN

/// A scalar getter that fails: Swift imports it as `throws` all the same.
#define ODR_SWIFT_THROWS __attribute__((swift_error(nonnull_error)))

typedef NS_ENUM(NSInteger, ODRPdfObjectType) {
  ODRPdfObjectTypeNull = 0,
  ODRPdfObjectTypeBoolean,
  ODRPdfObjectTypeInteger,
  ODRPdfObjectTypeReal,
  /// Literal or hexadecimal; the file's spelling is not kept.
  ODRPdfObjectTypeString,
  ODRPdfObjectTypeName,
  ODRPdfObjectTypeArray,
  /// A stream too: its dictionary.
  ODRPdfObjectTypeDictionary,
  ODRPdfObjectTypeReference,
} NS_SWIFT_NAME(PdfObjectType);

/// `Tr`.
typedef NS_ENUM(NSInteger, ODRPdfTextRenderingMode) {
  ODRPdfTextRenderingModeFill = 0,
  ODRPdfTextRenderingModeStroke,
  ODRPdfTextRenderingModeFillStroke,
  ODRPdfTextRenderingModeInvisible,
  ODRPdfTextRenderingModeFillClip,
  ODRPdfTextRenderingModeStrokeClip,
  ODRPdfTextRenderingModeFillStrokeClip,
  ODRPdfTextRenderingModeClip,
} NS_SWIFT_NAME(PdfTextRenderingMode);

/// `J`.
typedef NS_ENUM(NSInteger, ODRPdfLineCap) {
  ODRPdfLineCapButt = 0,
  ODRPdfLineCapRound,
  ODRPdfLineCapProjectingSquare,
} NS_SWIFT_NAME(PdfLineCap);

/// `j`.
typedef NS_ENUM(NSInteger, ODRPdfLineJoin) {
  ODRPdfLineJoinMiter = 0,
  ODRPdfLineJoinRound,
  ODRPdfLineJoinBevel,
} NS_SWIFT_NAME(PdfLineJoin);

typedef NS_ENUM(NSInteger, ODRPdfPathSegmentType) {
  ODRPdfPathSegmentTypeLine = 0,
  ODRPdfPathSegmentTypeCubic,
} NS_SWIFT_NAME(PdfPathSegmentType);

/// An indirect object's number and generation — `odr::PdfObjectReference`,
/// whose `id` is `objectId` here.
typedef struct ODRPdfObjectReference {
  uint32_t objectId;
  uint16_t generation;
} ODRPdfObjectReference;

/// A rectangle in user space, its corners normalized so that `x1 <= x2` and
/// `y1 <= y2` — `odr::PdfRect`.
typedef struct ODRPdfRect {
  double x1;
  double y1;
  double x2;
  double y2;
} ODRPdfRect;

/// A transformation matrix `[a b c d e f]`, mapping a point `(x, y)` to
/// `(a x + c y + e, b x + d y + f)` — `odr::PdfMatrix`.
typedef struct ODRPdfMatrix {
  double a;
  double b;
  double c;
  double d;
  double e;
  double f;
} ODRPdfMatrix;

typedef struct ODRPdfPoint {
  double x;
  double y;
} ODRPdfPoint;

/// One segment of a subpath, in user space — `odr::PdfPathSegment`.
typedef struct ODRPdfPathSegment {
  ODRPdfPathSegmentType type;
  /// A cubic's first control point.
  ODRPdfPoint control1;
  /// A cubic's second control point.
  ODRPdfPoint control2;
  ODRPdfPoint end;
} ODRPdfPathSegment;

/// A subpath, in user space — `odr::PdfSubpath`.
NS_SWIFT_NAME(PdfSubpath)
@interface ODRPdfSubpath : NSObject
@property(nonatomic, readonly) ODRPdfPoint start;
/// `ODRPdfPathSegment`s, boxed.
@property(nonatomic, readonly)
    NSArray<NSValue *> *segments NS_REFINED_FOR_SWIFT;
@property(nonatomic, readonly) BOOL closed;
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// An object of a pdf, as the parsed file holds it — `odr::PdfObject`. A
/// reference stays a reference until resolved. Every `as…` fails with
/// `ODRErrorValueNotStated` unless `type` matches.
NS_SWIFT_NAME(PdfObject)
@interface ODRPdfObject : NSObject
@property(nonatomic, readonly) ODRPdfObjectType type;
@property(nonatomic, readonly) BOOL isNull;

- (BOOL)asBooleanWithError:(NSError **)error ODR_SWIFT_THROWS
    NS_SWIFT_NAME(asBoolean());
- (int64_t)asIntegerWithError:(NSError **)error ODR_SWIFT_THROWS
    NS_SWIFT_NAME(asInteger());
/// An integer as well.
- (double)asRealWithError:(NSError **)error ODR_SWIFT_THROWS
    NS_SWIFT_NAME(asReal());
/// The bytes, decrypted.
- (nullable NSData *)asStringWithError:(NSError **)error
    NS_SWIFT_NAME(asString());
- (nullable NSString *)asNameWithError:(NSError **)error
    NS_SWIFT_NAME(asName());
- (ODRPdfObjectReference)asReferenceWithError:(NSError **)error ODR_SWIFT_THROWS
    NS_SWIFT_NAME(asReference());

/// The entries of an array or dictionary.
- (NSInteger)sizeWithError:(NSError **)error ODR_SWIFT_THROWS
    NS_SWIFT_NAME(size());
/// Fails past the end of the array.
- (nullable ODRPdfObject *)atIndex:(NSInteger)index
                             error:(NSError **)error NS_SWIFT_NAME(at(_:));
/// In sorted order.
- (nullable NSArray<NSString *> *)keysWithError:(NSError **)error
    NS_SWIFT_NAME(keys());
- (BOOL)hasKey:(NSString *)key
         error:(NSError **)error ODR_SWIFT_THROWS NS_SWIFT_NAME(hasKey(_:));
/// A null object where the dictionary has no `key`.
- (nullable ODRPdfObject *)get:(NSString *)key
                         error:(NSError **)error NS_SWIFT_NAME(get(_:));
/// The object a reference points to; any other object unchanged.
- (nullable ODRPdfObject *)resolveWithError:(NSError **)error
    NS_SWIFT_NAME(resolve());

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// A font a page names in its resources — `odr::PdfFont`.
NS_SWIFT_NAME(PdfFont)
@interface ODRPdfFont : NSObject
/// `ODRPdfObjectReference`, boxed; `nil` for a font written directly into its
/// resource dictionary.
@property(nonatomic, readonly, nullable)
    NSValue *reference NS_REFINED_FOR_SWIFT;
/// `/Subtype`: `Type1`, `TrueType`, `Type0`, `Type3`, ...
@property(nonatomic, readonly, copy) NSString *subtype;
/// `/BaseFont`, with a subset's tag; `nil` where the font states none.
@property(nonatomic, readonly, nullable, copy) NSString *name;
/// Whether the file carries the font program, or a Type3 font its glyphs.
@property(nonatomic, readonly) BOOL isEmbedded;
- (nullable ODRPdfObject *)objectWithError:(NSError **)error
    NS_SWIFT_NAME(object());
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// An image XObject — `odr::PdfImage`.
NS_SWIFT_NAME(PdfImage)
@interface ODRPdfImage : NSObject
@property(nonatomic, readonly) ODRPdfObjectReference reference;
/// In samples, `/Width`; 0 where the file states none.
@property(nonatomic, readonly) int64_t width;
/// In samples, `/Height`; 0 where the file states none.
@property(nonatomic, readonly) int64_t height;
/// The image as a browser shows it: a jpeg, converted to rgb where needed,
/// without its soft mask, or a png with its mask applied. Empty for a stencil
/// mask and where the image cannot be decoded.
@property(nonatomic, readonly) NSData *data;
/// `image/jpeg` or `image/png`; empty with `data`.
@property(nonatomic, readonly, copy) NSString *mimeType;
- (nullable ODRPdfObject *)objectWithError:(NSError **)error
    NS_SWIFT_NAME(object());
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// One thing a page paints, in paint order — `odr::PdfContent`. It is an
/// `ODRPdfText`, `ODRPdfPath`, `ODRPdfImageDraw`, `ODRPdfShadingFill` or
/// `ODRPdfGroup`.
NS_SWIFT_NAME(PdfContent)
@interface ODRPdfContent : NSObject
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// A run of text one show-text operator paints — `odr::PdfText`.
NS_SWIFT_NAME(PdfText)
@interface ODRPdfText : ODRPdfContent
/// Text space to user space, without the font size.
@property(nonatomic, readonly) ODRPdfMatrix transform;
/// `nil` where the font the run names is not in the resources.
@property(nonatomic, readonly, nullable) ODRPdfFont *font;
@property(nonatomic, readonly) double size;
/// Empty where the file maps the codes to no Unicode.
@property(nonatomic, readonly, copy) NSString *text;
/// The advance in text space.
@property(nonatomic, readonly) double width;
@property(nonatomic, readonly) ODRPdfTextRenderingMode renderingMode;
@property(nonatomic, readonly) ODRColor fillColor;
@property(nonatomic, readonly) ODRColor strokeColor;
@property(nonatomic, readonly) double fillAlpha;
@property(nonatomic, readonly) double strokeAlpha;
@end

/// A path one painting operator paints — `odr::PdfPath`.
NS_SWIFT_NAME(PdfPath)
@interface ODRPdfPath : ODRPdfContent
@property(nonatomic, readonly) NSArray<ODRPdfSubpath *> *subpaths;
@property(nonatomic, readonly) BOOL fill;
@property(nonatomic, readonly) BOOL stroke;
/// The even-odd rule fills, else the nonzero winding number rule.
@property(nonatomic, readonly) BOOL evenOdd;
/// Whether a pattern fills, which `fillColor` does not describe.
@property(nonatomic, readonly) BOOL hasFillPattern;
@property(nonatomic, readonly) ODRColor fillColor;
@property(nonatomic, readonly) ODRColor strokeColor;
@property(nonatomic, readonly) double fillAlpha;
@property(nonatomic, readonly) double strokeAlpha;
/// In user space; 0 is the thinnest line a device draws.
@property(nonatomic, readonly) double lineWidth;
@property(nonatomic, readonly) ODRPdfLineCap lineCap;
@property(nonatomic, readonly) ODRPdfLineJoin lineJoin;
@property(nonatomic, readonly) double miterLimit;
/// In user space; empty for a solid line.
@property(nonatomic, readonly) NSArray<NSNumber *> *dashArray;
@property(nonatomic, readonly) double dashPhase;
@end

/// An image painted by `Do` or written inline — `odr::PdfImageDraw`.
NS_SWIFT_NAME(PdfImageDraw)
@interface ODRPdfImageDraw : ODRPdfContent
/// The image's unit square to user space.
@property(nonatomic, readonly) ODRPdfMatrix transform;
@property(nonatomic, readonly) double alpha;
/// As `ODRPdfImage.data`, with a stencil mask painted in its colour.
@property(nonatomic, readonly) NSData *data;
@property(nonatomic, readonly, copy) NSString *mimeType;
/// `nil` for an inline image and a stencil mask.
@property(nonatomic, readonly, nullable) ODRPdfImage *image;
@end

/// A shading painted over the clip by `sh` — `odr::PdfShadingFill`.
NS_SWIFT_NAME(PdfShadingFill)
@interface ODRPdfShadingFill : ODRPdfContent
/// Shading space to user space.
@property(nonatomic, readonly) ODRPdfMatrix transform;
@property(nonatomic, readonly) double alpha;
@end

/// A transparency group, painted as a unit — `odr::PdfGroup`.
NS_SWIFT_NAME(PdfGroup)
@interface ODRPdfGroup : ODRPdfContent
@property(nonatomic, readonly) NSArray<ODRPdfContent *> *content;
@property(nonatomic, readonly) double alpha;
@end

/// An annotation of a page — `odr::PdfAnnotation`.
NS_SWIFT_NAME(PdfAnnotation)
@interface ODRPdfAnnotation : NSObject
/// `ODRPdfObjectReference`, boxed; `nil` for an annotation written directly
/// into the page's `/Annots`.
@property(nonatomic, readonly, nullable)
    NSValue *reference NS_REFINED_FOR_SWIFT;
/// `/Subtype`; empty where the file states none.
@property(nonatomic, readonly, copy) NSString *subtype;
/// `ODRPdfRect`, boxed; `nil` where the file states none.
@property(nonatomic, readonly, nullable) NSValue *rect NS_REFINED_FOR_SWIFT;
/// `/Contents`; `nil` where the file states none.
@property(nonatomic, readonly, nullable, copy) NSString *contents;
/// `ODRColor`, boxed; `nil` where `/C` is absent or empty, which means
/// transparent.
@property(nonatomic, readonly, nullable) NSValue *color NS_REFINED_FOR_SWIFT;
/// What its normal appearance paints, in the page's user space.
- (nullable NSArray<ODRPdfContent *> *)contentWithError:(NSError **)error
    NS_SWIFT_NAME(content());
- (nullable ODRPdfObject *)objectWithError:(NSError **)error
    NS_SWIFT_NAME(object());
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// A page — `odr::PdfPage`.
NS_SWIFT_NAME(PdfPage)
@interface ODRPdfPage : NSObject
/// Its place in the document, from 0.
@property(nonatomic, readonly) NSInteger index;
@property(nonatomic, readonly) ODRPdfObjectReference reference;
/// Inherited where the page states none; US Letter where no ancestor does.
@property(nonatomic, readonly) ODRPdfRect mediaBox;
/// What a viewer shows; the media box where the page states none.
@property(nonatomic, readonly) ODRPdfRect cropBox;
/// Clockwise, as displayed: 0, 90, 180 or 270.
@property(nonatomic, readonly) int32_t rotation;
- (nullable NSArray<ODRPdfAnnotation *> *)annotationsWithError:(NSError **)error
    NS_SWIFT_NAME(annotations());
/// The fonts its resources name, by resource name.
- (nullable NSArray<ODRPdfFont *> *)fontsWithError:(NSError **)error
    NS_SWIFT_NAME(fonts());
/// The images its resources name, by resource name.
- (nullable NSArray<ODRPdfImage *> *)imagesWithError:(NSError **)error
    NS_SWIFT_NAME(images());
/// What its content stream paints, in paint order. Extracted on each call.
- (nullable NSArray<ODRPdfContent *> *)contentWithError:(NSError **)error
    NS_SWIFT_NAME(content());
- (nullable ODRPdfObject *)objectWithError:(NSError **)error
    NS_SWIFT_NAME(object());
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// A parsed pdf, read-only — `odr::PdfDocument`. Its handles share the parse,
/// so each outlives this object; one document and its handles are used from
/// one thread at a time.
NS_SWIFT_NAME(PdfDocument)
@interface ODRPdfDocument : NSObject
@property(nonatomic, readonly) NSInteger pageCount;
/// Fails past the last page.
- (nullable ODRPdfPage *)pageAtIndex:(NSInteger)index
                               error:(NSError **)error NS_SWIFT_NAME(page(_:));
- (nullable NSArray<ODRPdfPage *> *)pagesWithError:(NSError **)error
    NS_SWIFT_NAME(pages());
- (nullable ODRPdfObject *)trailerWithError:(NSError **)error
    NS_SWIFT_NAME(trailer());
- (nullable ODRPdfObject *)catalogWithError:(NSError **)error
    NS_SWIFT_NAME(catalog());
/// A null object for a free or absent reference.
- (nullable ODRPdfObject *)object:(ODRPdfObjectReference)reference
                            error:(NSError **)error NS_SWIFT_NAME(object(_:));
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// A page for `Odr.writePdf` to write — `odr::PdfPageEdit`.
NS_SWIFT_NAME(PdfPageEdit)
@interface ODRPdfPageEdit : NSObject
+ (instancetype)editWithPage:(ODRPdfPage *)page NS_SWIFT_NAME(of(_:));
/// In the size and rotation of the page before it, or of the first that is not
/// blank.
+ (instancetype)blank;
/// Turned clockwise by `degrees` more, a multiple of 90.
- (instancetype)rotated:(int32_t)degrees;
/// `nil` for a blank page.
@property(nonatomic, readonly, nullable) ODRPdfPage *page;
/// What is added to the rotation of the page, less than a full turn.
@property(nonatomic, readonly) int32_t rotation;
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END

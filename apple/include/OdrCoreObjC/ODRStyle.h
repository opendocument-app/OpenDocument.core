#import <Foundation/Foundation.h>

@class ODRFile;

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, ODRFontWeight) {
  ODRFontWeightNormal = 0,
  ODRFontWeightBold,
} NS_SWIFT_NAME(FontWeight);

typedef NS_ENUM(NSInteger, ODRFontStyle) {
  ODRFontStyleNormal = 0,
  ODRFontStyleItalic,
} NS_SWIFT_NAME(FontStyle);

/// Vertical font position — sub/superscript.
typedef NS_ENUM(NSInteger, ODRFontPosition) {
  ODRFontPositionNormal = 0,
  ODRFontPositionSuper,
  ODRFontPositionSub,
} NS_SWIFT_NAME(FontPosition);

/// A manual break, `ODRBreakTypeNone` being one the document turns off.
typedef NS_ENUM(NSInteger, ODRBreakType) {
  ODRBreakTypeNone = 0,
  ODRBreakTypePage,
  ODRBreakTypeColumn,
} NS_SWIFT_NAME(BreakType);

/// `Start`/`End` name the edge `ODRTextDirection` decides.
typedef NS_ENUM(NSInteger, ODRTextAlign) {
  ODRTextAlignLeft = 0,
  ODRTextAlignRight,
  ODRTextAlignCenter,
  ODRTextAlignJustify,
  ODRTextAlignStart,
  ODRTextAlignEnd,
} NS_SWIFT_NAME(TextAlign);

/// The base direction a line of text runs in.
typedef NS_ENUM(NSInteger, ODRTextDirection) {
  ODRTextDirectionLeftToRight = 0,
  ODRTextDirectionRightToLeft,
} NS_SWIFT_NAME(TextDirection);

typedef NS_ENUM(NSInteger, ODRHorizontalAlign) {
  ODRHorizontalAlignLeft = 0,
  ODRHorizontalAlignCenter,
  ODRHorizontalAlignRight,
  ODRHorizontalAlignGeneral,
  ODRHorizontalAlignJustify,
} NS_SWIFT_NAME(HorizontalAlign);

typedef NS_ENUM(NSInteger, ODRLineCap) {
  ODRLineCapButt = 0,
  ODRLineCapRound,
  ODRLineCapSquare,
} NS_SWIFT_NAME(LineCap);

typedef NS_ENUM(NSInteger, ODRVerticalAlign) {
  ODRVerticalAlignTop = 0,
  ODRVerticalAlignMiddle,
  ODRVerticalAlignBottom,
} NS_SWIFT_NAME(VerticalAlign);

typedef NS_ENUM(NSInteger, ODRPrintOrientation) {
  ODRPrintOrientationPortrait = 0,
  ODRPrintOrientationLandscape,
} NS_SWIFT_NAME(PrintOrientation);

typedef NS_ENUM(NSInteger, ODRTableLayout) {
  ODRTableLayoutAutomatic = 0,
  ODRTableLayoutFixed,
} NS_SWIFT_NAME(TableLayout);

typedef NS_ENUM(NSInteger, ODRTextWrap) {
  ODRTextWrapNone = 0,
  ODRTextWrapBefore,
  ODRTextWrapAfter,
  ODRTextWrapRunThrough,
} NS_SWIFT_NAME(TextWrap);

/// The shape of a gradient — `odr::GradientStyle`.
typedef NS_ENUM(NSInteger, ODRGradientStyle) {
  ODRGradientStyleLinear = 0,
  ODRGradientStyleAxial,
  ODRGradientStyleRadial,
  ODRGradientStyleEllipsoid,
  ODRGradientStyleSquare,
  ODRGradientStyleRectangular,
} NS_SWIFT_NAME(GradientStyle);

/// The pattern of a hatch — `odr::HatchStyle`.
typedef NS_ENUM(NSInteger, ODRHatchStyle) {
  ODRHatchStyleSingle = 0,
  ODRHatchStyleCrossed,
  ODRHatchStyleTriple,
} NS_SWIFT_NAME(HatchStyle);

/// How a bitmap fills its area — `odr::BitmapRepeat`.
typedef NS_ENUM(NSInteger, ODRBitmapRepeat) {
  ODRBitmapRepeatRepeat = 0,
  ODRBitmapRepeatStretch,
  ODRBitmapRepeatNoRepeat,
} NS_SWIFT_NAME(BitmapRepeat);

/// An RGBA colour — `odr::Color`.
///
/// Swift sees `ODRColor`; see the note in ODRTable.h.
typedef struct ODRColor {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
  uint8_t alpha;
} ODRColor;

/// For ObjC callers; Swift has the synthesised memberwise initialiser.
NS_INLINE ODRColor ODRColorMake(uint8_t red, uint8_t green, uint8_t blue,
                                uint8_t alpha) {
  return (ODRColor){.red = red, .green = green, .blue = blue, .alpha = alpha};
}

/// A magnitude with a unit — `odr::Measure`, e.g. `12pt`, `2.5cm`.
///
/// A class rather than a struct because it is almost always optional in a
/// style, and `nil` says "the document did not specify this" far more clearly
/// than a sentinel magnitude would.
NS_SWIFT_NAME(Measure)
@interface ODRMeasure : NSObject
@property(nonatomic, readonly) double magnitude;
/// The unit's name, e.g. `pt`. Empty when the quantity is unitless.
@property(nonatomic, readonly, copy) NSString *unit;
/// Magnitude and unit as odrcore writes them, e.g. `12pt`.
@property(nonatomic, readonly, copy) NSString *stringValue;

/// Parses a length such as `3mm` or a unitless magnitude; returns nil on
/// failure.
- (nullable instancetype)initWithString:(NSString *)string;
- (instancetype)initWithMagnitude:(double)magnitude unit:(NSString *)unit;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Four optional measures — `odr::DirectionalStyle<Measure>`. A `nil` side is
/// one the document did not specify.
NS_SWIFT_NAME(DirectionalMeasure)
@interface ODRDirectionalMeasure : NSObject
@property(nonatomic, readonly, nullable) ODRMeasure *right;
@property(nonatomic, readonly, nullable) ODRMeasure *top;
@property(nonatomic, readonly, nullable) ODRMeasure *left;
@property(nonatomic, readonly, nullable) ODRMeasure *bottom;

/// For the sides a caller states itself, e.g. `ODRHtmlConfig.minContentMargin`.
- (instancetype)initWithRight:(nullable ODRMeasure *)right
                          top:(nullable ODRMeasure *)top
                         left:(nullable ODRMeasure *)left
                       bottom:(nullable ODRMeasure *)bottom;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// The same for strings — `odr::DirectionalStyle<std::string>`, used for
/// borders.
NS_SWIFT_NAME(DirectionalString)
@interface ODRDirectionalString : NSObject
@property(nonatomic, readonly, nullable, copy) NSString *right;
@property(nonatomic, readonly, nullable, copy) NSString *top;
@property(nonatomic, readonly, nullable, copy) NSString *left;
@property(nonatomic, readonly, nullable, copy) NSString *bottom;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Text style — `odr::TextStyle`.
///
/// Every property is optional, and `nil` means the document did not specify it
/// rather than that it is off. The enum-valued ones are boxed in `NSNumber`
/// for that reason; unbox with `ODRFontWeight(rawValue:)`.
///
/// A caller builds one for `-[ODRText setStyle:error:]`: `init` leaves every
/// property `nil`, and a `nil` property is left alone on the run.
NS_SWIFT_NAME(TextStyle)
@interface ODRTextStyle : NSObject
@property(nonatomic, nullable, copy) NSString *fontName;
@property(nonatomic, nullable) ODRMeasure *fontSize;
/// `ODRFontWeight`, boxed.
@property(nonatomic, nullable) NSNumber *fontWeight;
/// `ODRFontStyle`, boxed.
@property(nonatomic, nullable) NSNumber *fontStyle;
/// `BOOL`, boxed.
@property(nonatomic, nullable) NSNumber *fontUnderline;
/// `BOOL`, boxed.
@property(nonatomic, nullable) NSNumber *fontLineThrough;
@property(nonatomic, nullable, copy) NSString *fontShadow;
/// `ODRColor`, boxed in an `NSValue`.
@property(nonatomic, nullable) NSValue *fontColor;
/// `ODRColor`, boxed in an `NSValue`; an alpha of 0 takes a highlight away.
@property(nonatomic, nullable) NSValue *backgroundColor;
/// `ODRFontPosition`, boxed.
@property(nonatomic, nullable) NSNumber *fontPosition;
/// `BOOL`, boxed: whether the document hides the text. Read only: `setStyle:`
/// refuses it.
@property(nonatomic, nullable) NSNumber *hidden;

/// Every property `nil`.
- (instancetype)init;
@end

/// Paragraph style — `odr::ParagraphStyle`.
NS_SWIFT_NAME(ParagraphStyle)
@interface ODRParagraphStyle : NSObject
/// `ODRTextAlign`, boxed.
@property(nonatomic, nullable) NSNumber *textAlign;
/// `ODRTextDirection`, boxed; `nil` where the style says nothing.
@property(nonatomic, nullable) NSNumber *direction;
@property(nonatomic, readonly) ODRDirectionalMeasure *margin;
@property(nonatomic, nullable) ODRMeasure *lineHeight;
@property(nonatomic, nullable) ODRMeasure *textIndent;
/// `ODRBreakType`, boxed; `nil` where the style says nothing.
@property(nonatomic, nullable) NSNumber *breakBefore;
/// `ODRBreakType`, boxed; `nil` where the style says nothing.
@property(nonatomic, nullable) NSNumber *breakAfter;

/// Every property `nil`, and no side of `margin` stated.
- (instancetype)init;
@end

/// Table style — `odr::TableStyle`.
NS_SWIFT_NAME(TableStyle)
@interface ODRTableStyle : NSObject
@property(nonatomic, readonly, nullable) ODRMeasure *width;
/// `ODRTableLayout`, boxed.
@property(nonatomic, readonly, nullable) NSNumber *layout;
@property(nonatomic, readonly) ODRDirectionalString *border;
@property(nonatomic, readonly, nullable, copy) NSString *borderInsideHorizontal;
@property(nonatomic, readonly, nullable, copy) NSString *borderInsideVertical;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Table column style — `odr::TableColumnStyle`.
NS_SWIFT_NAME(TableColumnStyle)
@interface ODRTableColumnStyle : NSObject
@property(nonatomic, readonly, nullable) ODRMeasure *width;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Table row style — `odr::TableRowStyle`.
NS_SWIFT_NAME(TableRowStyle)
@interface ODRTableRowStyle : NSObject
@property(nonatomic, readonly, nullable) ODRMeasure *height;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Table cell style — `odr::TableCellStyle`.
NS_SWIFT_NAME(TableCellStyle)
@interface ODRTableCellStyle : NSObject
/// `ODRHorizontalAlign`, boxed.
@property(nonatomic, nullable) NSNumber *horizontalAlign;
/// `ODRVerticalAlign`, boxed.
@property(nonatomic, nullable) NSNumber *verticalAlign;
/// `ODRColor`, boxed in an `NSValue`; an alpha of 0 takes a fill away.
@property(nonatomic, nullable) NSValue *backgroundColor;
@property(nonatomic, readonly) ODRDirectionalMeasure *padding;
@property(nonatomic, readonly) ODRDirectionalString *border;
/// `double`, boxed.
@property(nonatomic, nullable) NSNumber *textRotation;
/// `BOOL`, boxed.
@property(nonatomic, nullable) NSNumber *wrapText;

/// Every property `nil`, and no side of `padding` or `border` stated.
- (instancetype)init;
@end

/// Gradient fill — `odr::GradientFill`.
NS_SWIFT_NAME(GradientFill)
@interface ODRGradientFill : NSObject
@property(nonatomic, readonly) ODRGradientStyle style;
/// The colors with their intensities applied.
@property(nonatomic, readonly) ODRColor startColor;
@property(nonatomic, readonly) ODRColor endColor;
/// Degrees, counterclockwise. At 0 a linear gradient runs from the start
/// color at the top to the end color at the bottom.
@property(nonatomic, readonly) double angle;
/// The fraction of the gradient painted in the start color only.
@property(nonatomic, readonly) double border;
/// The center as fractions of the width and height.
@property(nonatomic, readonly) double centerX;
@property(nonatomic, readonly) double centerY;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Hatch fill — `odr::HatchFill`.
NS_SWIFT_NAME(HatchFill)
@interface ODRHatchFill : NSObject
@property(nonatomic, readonly) ODRHatchStyle style;
@property(nonatomic, readonly) ODRColor color;
/// The distance between two lines.
@property(nonatomic, readonly) ODRMeasure *distance;
/// Degrees, counterclockwise. At 0 the lines run horizontally.
@property(nonatomic, readonly) double rotation;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Bitmap fill — `odr::BitmapFill`.
NS_SWIFT_NAME(BitmapFill)
@interface ODRBitmapFill : NSObject
@property(nonatomic, readonly) ODRFile *file;
/// Where the document holds the image; empty where it is embedded.
@property(nonatomic, readonly, copy) NSString *href;
@property(nonatomic, readonly) ODRBitmapRepeat repeat;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// The shadow a shape casts — `odr::Shadow`.
NS_SWIFT_NAME(Shadow)
@interface ODRShadow : NSObject
@property(nonatomic, readonly) ODRMeasure *offsetX;
@property(nonatomic, readonly) ODRMeasure *offsetY;
/// The color, with the opacity in its alpha.
@property(nonatomic, readonly) ODRColor color;
@property(nonatomic, readonly) ODRMeasure *blur;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Graphic style — `odr::GraphicStyle`.
NS_SWIFT_NAME(GraphicStyle)
@interface ODRGraphicStyle : NSObject
@property(nonatomic, readonly, nullable) ODRMeasure *strokeWidth;
/// `ODRColor`, boxed in an `NSValue`.
@property(nonatomic, readonly, nullable) NSValue *strokeColor;
/// `ODRLineCap`, boxed.
@property(nonatomic, readonly, nullable) NSNumber *strokeCap;
/// `ODRColor`, boxed in an `NSValue`.
@property(nonatomic, readonly, nullable) NSValue *fillColor;
/// `ODRVerticalAlign`, boxed.
@property(nonatomic, readonly, nullable) NSNumber *verticalAlign;
/// `ODRTextWrap`, boxed.
@property(nonatomic, readonly, nullable) NSNumber *textWrap;
/// `ODRHorizontalAlign`, boxed.
@property(nonatomic, readonly, nullable) NSNumber *horizontalPosition;
/// Paints over `fillColor`.
@property(nonatomic, readonly, nullable) ODRGradientFill *fillGradient;
@property(nonatomic, readonly, nullable) ODRHatchFill *fillHatch;
@property(nonatomic, readonly, nullable) ODRBitmapFill *fillBitmap;
/// `nil` where the shape casts none.
@property(nonatomic, readonly, nullable) ODRShadow *shadow;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

/// Page layout — `odr::PageLayout`.
NS_SWIFT_NAME(PageLayout)
@interface ODRPageLayout : NSObject
@property(nonatomic, readonly, nullable) ODRMeasure *width;
@property(nonatomic, readonly, nullable) ODRMeasure *height;
/// `ODRPrintOrientation`, boxed.
@property(nonatomic, readonly, nullable) NSNumber *printOrientation;
@property(nonatomic, readonly) ODRDirectionalMeasure *margin;
/// `ODRColor`, boxed in an `NSValue`.
@property(nonatomic, readonly, nullable) NSValue *backgroundColor;
/// `ODRTextDirection`, boxed; `nil` where the layout says nothing.
@property(nonatomic, readonly, nullable) NSNumber *direction;

- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END

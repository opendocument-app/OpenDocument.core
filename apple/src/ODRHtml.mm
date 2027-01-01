#import <OdrCoreObjC/ODRHtml.h>

#import "ODRInternal.h"
#import "ODRPrivate.h"

#include <odr/html.hpp>

#include <optional>
#include <sstream>
#include <vector>

using odr::apple::guarded;
using odr::apple::guarded_value;
using odr::apple::to_nsstring;
using odr::apple::to_string;

ODR_SAME_ENUM(ODRHtmlResourceTypeHtmlFragment,
              odr::HtmlResourceType::html_fragment);
ODR_SAME_ENUM(ODRHtmlResourceTypeCss, odr::HtmlResourceType::css);
ODR_SAME_ENUM(ODRHtmlResourceTypeJs, odr::HtmlResourceType::js);
ODR_SAME_ENUM(ODRHtmlResourceTypeImage, odr::HtmlResourceType::image);
ODR_SAME_ENUM(ODRHtmlResourceTypeFont, odr::HtmlResourceType::font);
ODR_SAME_ENUM(ODRHtmlResourceTypeMedia, odr::HtmlResourceType::media);
ODR_SAME_ENUM(ODRHtmlResourceTypeFile, odr::HtmlResourceType::file);

ODR_SAME_ENUM(ODRHtmlTableGridlinesNone, odr::HtmlTableGridlines::none);
ODR_SAME_ENUM(ODRHtmlTableGridlinesSoft, odr::HtmlTableGridlines::soft);
ODR_SAME_ENUM(ODRHtmlTableGridlinesHard, odr::HtmlTableGridlines::hard);

ODR_SAME_ENUM(ODRHtmlColorSchemeLight, odr::HtmlColorScheme::light);
ODR_SAME_ENUM(ODRHtmlColorSchemeDark, odr::HtmlColorScheme::dark);
ODR_SAME_ENUM(ODRHtmlColorSchemeSystem, odr::HtmlColorScheme::system);

ODR_SAME_ENUM(ODRHtmlViewportModeAutomatic, odr::HtmlViewportMode::automatic);
ODR_SAME_ENUM(ODRHtmlViewportModeFitWidth, odr::HtmlViewportMode::fit_width);
ODR_SAME_ENUM(ODRHtmlViewportModeActualSize,
              odr::HtmlViewportMode::actual_size);
ODR_SAME_ENUM(ODRHtmlViewportModeNone, odr::HtmlViewportMode::none);
ODR_SAME_ENUM(ODRHtmlViewportModeFitWidthByView,
              odr::HtmlViewportMode::fit_width_by_view);
ODR_SAME_ENUM(ODRHtmlViewKindDocument, odr::HtmlViewKind::document);
ODR_SAME_ENUM(ODRHtmlViewKindSlide, odr::HtmlViewKind::slide);
ODR_SAME_ENUM(ODRHtmlViewKindSheet, odr::HtmlViewKind::sheet);
ODR_SAME_ENUM(ODRHtmlViewKindPage, odr::HtmlViewKind::page);
ODR_SAME_ENUM(ODRHtmlPageLayoutContinuous, odr::HtmlPageLayout::continuous);
ODR_SAME_ENUM(ODRHtmlPageLayoutSingle, odr::HtmlPageLayout::single);

ODR_SAME_ENUM(ODRHtmlEditingScopeParagraph, odr::HtmlEditingScope::paragraph);
ODR_SAME_ENUM(ODRHtmlEditingScopeDocument, odr::HtmlEditingScope::document);

ODR_SAME_ENUM(ODRPdfTextModeDualLayer, odr::PdfTextMode::dual_layer);
ODR_SAME_ENUM(ODRPdfTextModeSingleLayer, odr::PdfTextMode::single_layer);

namespace {

NSArray<NSString *> *to_nsarray(const std::vector<std::string> &strings) {
  NSMutableArray<NSString *> *const result =
      [NSMutableArray arrayWithCapacity:strings.size()];
  for (const std::string &string : strings) {
    [result addObject:to_nsstring(string)];
  }
  return result;
}

std::vector<std::string> to_strings(NSArray<NSString *> *strings) {
  std::vector<std::string> result;
  result.reserve(strings.count);
  for (NSString *const string in strings) {
    result.push_back(to_string(string));
  }
  return result;
}

} // namespace

#pragma mark - ODRHtmlFontFace

ODR_SAME_ENUM(ODRHtmlFontSourceTypeDocument,
              odr::HtmlFontSource::Type::document);
ODR_SAME_ENUM(ODRHtmlFontSourceTypeDirectory,
              odr::HtmlFontSource::Type::directory);
ODR_SAME_ENUM(ODRHtmlFontSourceTypeFaces, odr::HtmlFontSource::Type::faces);
ODR_SAME_ENUM(ODRHtmlFontSourceTypeSystem, odr::HtmlFontSource::Type::system);

@implementation ODRHtmlFontFace

+ (instancetype)faceWithFamily:(NSString *)family
                      location:(NSString *)location
                           url:(BOOL)url
                        weight:(ODRFontWeight)weight
                         style:(ODRFontStyle)style {
  ODRHtmlFontFace *const result = [[ODRHtmlFontFace alloc] init];
  result->_family = [family copy];
  result->_location = [location copy];
  result->_isURL = url;
  result->_weight = weight;
  result->_style = style;
  return result;
}

+ (instancetype)faceWithFamily:(NSString *)family
                          path:(NSString *)path
                        weight:(ODRFontWeight)weight
                         style:(ODRFontStyle)style {
  return [self faceWithFamily:family
                     location:path
                          url:NO
                       weight:weight
                        style:style];
}

+ (instancetype)faceWithFamily:(NSString *)family
                           url:(NSString *)url
                        weight:(ODRFontWeight)weight
                         style:(ODRFontStyle)style {
  return [self faceWithFamily:family
                     location:url
                          url:YES
                       weight:weight
                        style:style];
}

@end

@implementation ODRHtmlFontSource

+ (instancetype)sourceWithType:(ODRHtmlFontSourceType)type
                          path:(nullable NSString *)path
                         faces:(nullable NSArray<ODRHtmlFontFace *> *)faces {
  ODRHtmlFontSource *const result = [[ODRHtmlFontSource alloc] init];
  result->_type = type;
  result->_path = [path copy];
  result->_faces = [faces copy];
  return result;
}

+ (instancetype)documentSource {
  return [self sourceWithType:ODRHtmlFontSourceTypeDocument path:nil faces:nil];
}

+ (instancetype)directorySourceWithPath:(NSString *)path {
  return [self sourceWithType:ODRHtmlFontSourceTypeDirectory
                         path:path
                        faces:nil];
}

+ (instancetype)facesSourceWithFaces:(NSArray<ODRHtmlFontFace *> *)faces {
  return [self sourceWithType:ODRHtmlFontSourceTypeFaces path:nil faces:faces];
}

+ (instancetype)systemSource {
  return [self sourceWithType:ODRHtmlFontSourceTypeSystem path:nil faces:nil];
}

@end

namespace {

NSArray<ODRHtmlFontSource *> *
to_nsarray(const std::vector<odr::HtmlFontSource> &sources) {
  NSMutableArray<ODRHtmlFontSource *> *const result =
      [NSMutableArray arrayWithCapacity:sources.size()];
  for (const odr::HtmlFontSource &source : sources) {
    switch (source.type()) {
    case odr::HtmlFontSource::Type::document:
      [result addObject:[ODRHtmlFontSource documentSource]];
      break;
    case odr::HtmlFontSource::Type::directory:
      [result
          addObject:[ODRHtmlFontSource
                        directorySourceWithPath:to_nsstring(source.path())]];
      break;
    case odr::HtmlFontSource::Type::faces: {
      NSMutableArray<ODRHtmlFontFace *> *const faces =
          [NSMutableArray arrayWithCapacity:source.faces().size()];
      for (const odr::HtmlFontFace &face : source.faces()) {
        const auto weight = static_cast<ODRFontWeight>(face.weight());
        const auto style = static_cast<ODRFontStyle>(face.style());
        [faces addObject:face.is_url()
                             ? [ODRHtmlFontFace
                                   faceWithFamily:to_nsstring(face.family())
                                              url:to_nsstring(face.location())
                                           weight:weight
                                            style:style]
                             : [ODRHtmlFontFace
                                   faceWithFamily:to_nsstring(face.family())
                                             path:to_nsstring(face.location())
                                           weight:weight
                                            style:style]];
      }
      [result addObject:[ODRHtmlFontSource facesSourceWithFaces:faces]];
      break;
    }
    case odr::HtmlFontSource::Type::system:
      [result addObject:[ODRHtmlFontSource systemSource]];
      break;
    }
  }
  return result;
}

std::vector<odr::HtmlFontSource>
to_font_sources(NSArray<ODRHtmlFontSource *> *sources) {
  std::vector<odr::HtmlFontSource> result;
  result.reserve(sources.count);
  for (ODRHtmlFontSource *const source in sources) {
    switch (source.type) {
    case ODRHtmlFontSourceTypeDocument:
      result.push_back(odr::HtmlFontSource::document());
      break;
    case ODRHtmlFontSourceTypeDirectory:
      result.push_back(odr::HtmlFontSource::directory(
          to_string(source.path != nil ? source.path : @"")));
      break;
    case ODRHtmlFontSourceTypeFaces: {
      std::vector<odr::HtmlFontFace> faces;
      faces.reserve(source.faces.count);
      for (ODRHtmlFontFace *const face in source.faces) {
        const auto weight = static_cast<odr::FontWeight>(face.weight);
        const auto style = static_cast<odr::FontStyle>(face.style);
        faces.push_back(face.isURL
                            ? odr::HtmlFontFace::url(to_string(face.family),
                                                     to_string(face.location),
                                                     weight, style)
                            : odr::HtmlFontFace::file(to_string(face.family),
                                                      to_string(face.location),
                                                      weight, style));
      }
      result.push_back(odr::HtmlFontSource::faces(std::move(faces)));
      break;
    }
    case ODRHtmlFontSourceTypeSystem:
      result.push_back(odr::HtmlFontSource::system());
      break;
    }
  }
  return result;
}

} // namespace

#pragma mark - ODRHtmlConfig

@implementation ODRHtmlConfig

- (instancetype)init {
  return [self initWithNativeConfig:odr::HtmlConfig()];
}

- (instancetype)initWithOutputPath:(NSString *)outputPath {
  return [self
      initWithNativeConfig:guarded_value(
                               [&] {
                                 return odr::HtmlConfig(to_string(outputPath));
                               },
                               odr::HtmlConfig())];
}

- (instancetype)initWithNativeConfig:(const odr::HtmlConfig &)config {
  if ((self = [super init]) == nil) {
    return nil;
  }
  _documentOutputFileName = to_nsstring(config.document_output_file_name);
  _slideOutputFileName = to_nsstring(config.slide_output_file_name);
  _sheetOutputFileName = to_nsstring(config.sheet_output_file_name);
  _pageOutputFileName = to_nsstring(config.page_output_file_name);
  _embedImages = config.embed_images ? YES : NO;
  _embedFonts = config.embed_fonts ? YES : NO;
  _allowExternalContent = config.allow_external_content ? YES : NO;
  _embedShippedResources = config.embed_shipped_resources ? YES : NO;
  _resourcePath = to_nsstring(config.resource_path);
  _relativeResourcePaths = config.relative_resource_paths ? YES : NO;
  _editable = config.editable ? YES : NO;
  _editingScope = static_cast<ODRHtmlEditingScope>(config.editing_scope);
  _editingFramePrompt = config.editing_frame_prompt.has_value()
                            ? to_nsstring(*config.editing_frame_prompt)
                            : nil;
  _keyboardNavigation = config.keyboard_navigation ? YES : NO;
  _keyboardShortcuts = config.keyboard_shortcuts ? YES : NO;
  _collaborativeEditing = config.collaborative_editing ? YES : NO;
  _sheetEditOnClick = config.sheet_edit_on_click.has_value()
                          ? @(*config.sheet_edit_on_click)
                          : nil;
  _hostMessageHandler = to_nsstring(config.host_message_handler);
  _hostOrigin = to_nsstring(config.host_origin);
  _textDocumentMargin = config.text_document_margin ? YES : NO;
  _textDocumentPagination = config.text_document_pagination ? YES : NO;
  _textDocumentPageBreaks = config.text_document_page_breaks ? YES : NO;
  _textDocumentPageBorders = config.text_document_page_borders ? YES : NO;
  _textDocumentPageAnimation = config.text_document_page_animation ? YES : NO;
  _textScale = config.text_scale;
  _colorScheme = static_cast<ODRHtmlColorScheme>(config.color_scheme);
  if (config.spreadsheet_limit.has_value()) {
    const ODRTableDimensions limit = ODRTableDimensionsMake(
        config.spreadsheet_limit->rows, config.spreadsheet_limit->columns);
    _spreadsheetLimit = [NSValue valueWithBytes:&limit
                                       objCType:@encode(ODRTableDimensions)];
  }
  _spreadsheetCellLimit =
      config.spreadsheet_cell_limit.has_value()
          ? @(static_cast<unsigned long long>(*config.spreadsheet_cell_limit))
          : nil;
  _spreadsheetLimitByContent = config.spreadsheet_limit_by_content ? YES : NO;
  _spreadsheetGrid = config.spreadsheet_grid ? YES : NO;
  _spreadsheetGridlines =
      static_cast<ODRHtmlTableGridlines>(config.spreadsheet_gridlines);
  _spreadsheetStyleBuffer =
      static_cast<unsigned long long>(config.spreadsheet_style_buffer);
  _viewportMode = static_cast<ODRHtmlViewportMode>(config.viewport_mode);
  _spreadsheetViewportMode =
      config.spreadsheet_viewport_mode.has_value()
          ? @(static_cast<NSInteger>(*config.spreadsheet_viewport_mode))
          : nil;
  _pageLayout = static_cast<ODRHtmlPageLayout>(config.page_layout);
  _pageBorders = config.page_borders ? YES : NO;
  _viewportContent = config.viewport_content.has_value()
                         ? to_nsstring(*config.viewport_content)
                         : nil;
  _minContentMargin =
      [ODRDirectionalMeasure directionalWithHandle:config.min_content_margin];
  _viewportWidth = config.viewport_width.has_value()
                       ? @(static_cast<unsigned int>(*config.viewport_width))
                       : nil;
  _initialZoom =
      config.initial_zoom.has_value() ? @(*config.initial_zoom) : nil;
  _lazyLayout = config.lazy_layout ? YES : NO;
  _lazyLoading = config.lazy_loading ? YES : NO;
  _nameSuffix = to_nsstring(config.name_suffix);
  _fragment = config.fragment ? YES : NO;
  _formatHtml = config.format_html ? YES : NO;
  _htmlIndent = config.html_indent;
  _htmlIndentString = to_nsstring(config.html_indent_string);
  _pageRangeBegin = config.page_range_begin;
  _pageRangeEnd = config.page_range_end.has_value()
                      ? @(static_cast<unsigned int>(*config.page_range_end))
                      : nil;
  _pdfTextMode = static_cast<ODRPdfTextMode>(config.pdf_text_mode);
  _pdfDualLayerFallbackFonts = to_nsarray(config.pdf_dual_layer_fallback_fonts);
  _fontSources = to_nsarray(config.font_sources);
  _pdfDualLayerFallbackFontSizeAdjust =
      config.pdf_dual_layer_fallback_font_size_adjust;
  _pdfAnnotationMarkOnSelection =
      config.pdf_annotation_mark_on_selection ? YES : NO;
  _pdfEnforcePermissions = config.pdf_enforce_permissions ? YES : NO;
  _outputPath =
      config.output_path.has_value() ? to_nsstring(*config.output_path) : nil;
  return self;
}

- (odr::HtmlConfig)nativeConfig {
  // Starts from a default-constructed config so anything not bound here — the
  // resource locator, which is a function pointer we deliberately do not carry
  // across, as in the JNI bindings — keeps odrcore's own value.
  odr::HtmlConfig config;
  config.document_output_file_name = to_string(_documentOutputFileName);
  config.slide_output_file_name = to_string(_slideOutputFileName);
  config.sheet_output_file_name = to_string(_sheetOutputFileName);
  config.page_output_file_name = to_string(_pageOutputFileName);
  config.embed_images = _embedImages == YES;
  config.embed_fonts = _embedFonts == YES;
  config.allow_external_content = _allowExternalContent == YES;
  config.embed_shipped_resources = _embedShippedResources == YES;
  // A nil resource path means "keep odrcore's default", which is what the
  // framework's bootstrap already set — writing an empty string here would
  // silently unset it.
  if (_resourcePath != nil) {
    config.resource_path = to_string(_resourcePath);
  }
  config.relative_resource_paths = _relativeResourcePaths == YES;
  config.editable = _editable == YES;
  config.editing_scope = static_cast<odr::HtmlEditingScope>(_editingScope);
  if (_editingFramePrompt != nil) {
    config.editing_frame_prompt = to_string(_editingFramePrompt);
  } else {
    config.editing_frame_prompt.reset();
  }
  config.keyboard_navigation = _keyboardNavigation == YES;
  config.keyboard_shortcuts = _keyboardShortcuts == YES;
  config.collaborative_editing = _collaborativeEditing == YES;
  if (_sheetEditOnClick != nil) {
    config.sheet_edit_on_click = _sheetEditOnClick.boolValue == YES;
  } else {
    config.sheet_edit_on_click.reset();
  }
  config.host_message_handler = to_string(_hostMessageHandler);
  config.host_origin = to_string(_hostOrigin);
  config.text_document_margin = _textDocumentMargin == YES;
  config.text_document_pagination = _textDocumentPagination == YES;
  config.text_document_page_breaks = _textDocumentPageBreaks == YES;
  config.text_document_page_borders = _textDocumentPageBorders == YES;
  config.text_document_page_animation = _textDocumentPageAnimation == YES;
  config.text_scale = _textScale;
  config.color_scheme = static_cast<odr::HtmlColorScheme>(_colorScheme);
  if (_spreadsheetLimit != nil) {
    ODRTableDimensions limit{};
    [_spreadsheetLimit getValue:&limit size:sizeof(limit)];
    config.spreadsheet_limit = odr::TableDimensions(limit.rows, limit.columns);
  } else {
    config.spreadsheet_limit.reset();
  }
  if (_spreadsheetCellLimit != nil) {
    config.spreadsheet_cell_limit =
        static_cast<std::uint64_t>(_spreadsheetCellLimit.unsignedLongLongValue);
  } else {
    config.spreadsheet_cell_limit.reset();
  }
  config.spreadsheet_limit_by_content = _spreadsheetLimitByContent == YES;
  config.spreadsheet_grid = _spreadsheetGrid == YES;
  config.spreadsheet_gridlines =
      static_cast<odr::HtmlTableGridlines>(_spreadsheetGridlines);
  config.spreadsheet_style_buffer =
      static_cast<std::uint64_t>(_spreadsheetStyleBuffer);
  config.viewport_mode = static_cast<odr::HtmlViewportMode>(_viewportMode);
  if (_spreadsheetViewportMode != nil) {
    config.spreadsheet_viewport_mode = static_cast<odr::HtmlViewportMode>(
        _spreadsheetViewportMode.integerValue);
  } else {
    config.spreadsheet_viewport_mode.reset();
  }
  config.page_layout = static_cast<odr::HtmlPageLayout>(_pageLayout);
  config.page_borders = _pageBorders == YES;
  if (_viewportContent != nil) {
    config.viewport_content = to_string(_viewportContent);
  } else {
    config.viewport_content.reset();
  }
  if (_viewportWidth != nil) {
    config.viewport_width =
        static_cast<std::uint32_t>(_viewportWidth.unsignedIntValue);
  } else {
    config.viewport_width.reset();
  }
  if (_initialZoom != nil) {
    config.initial_zoom = _initialZoom.doubleValue;
  } else {
    config.initial_zoom.reset();
  }
  config.lazy_layout = _lazyLayout == YES;
  config.lazy_loading = _lazyLoading == YES;
  if (_minContentMargin != nil) {
    config.min_content_margin = _minContentMargin.handle;
  } else {
    config.min_content_margin = odr::DirectionalStyle<odr::Measure>();
  }
  config.name_suffix = to_string(_nameSuffix);
  config.fragment = _fragment == YES;
  config.format_html = _formatHtml == YES;
  config.html_indent = _htmlIndent;
  config.html_indent_string = to_string(_htmlIndentString);
  config.page_range_begin = _pageRangeBegin;
  if (_pageRangeEnd != nil) {
    config.page_range_end =
        static_cast<std::uint32_t>(_pageRangeEnd.unsignedIntValue);
  } else {
    config.page_range_end.reset();
  }
  config.pdf_text_mode = static_cast<odr::PdfTextMode>(_pdfTextMode);
  config.pdf_dual_layer_fallback_fonts = to_strings(_pdfDualLayerFallbackFonts);
  config.font_sources = to_font_sources(_fontSources);
  config.pdf_dual_layer_fallback_font_size_adjust =
      _pdfDualLayerFallbackFontSizeAdjust;
  config.pdf_annotation_mark_on_selection =
      _pdfAnnotationMarkOnSelection == YES;
  config.pdf_enforce_permissions = _pdfEnforcePermissions == YES;
  if (_outputPath != nil) {
    config.output_path = to_string(_outputPath);
  } else {
    config.output_path.reset();
  }
  return config;
}

@end

#pragma mark - ODRHtmlResource

@implementation ODRHtmlResource {
  std::optional<odr::HtmlResource> _handle;
  // `HtmlResourceLocation` is itself a `std::optional`, so it needs no wrapper
  odr::HtmlResourceLocation _location;
}

+ (instancetype)resourceWithHandle:(odr::HtmlResource)handle
                          location:(odr::HtmlResourceLocation)location {
  ODRHtmlResource *const result = [[ODRHtmlResource alloc] init];
  result->_handle = std::move(handle);
  result->_location = std::move(location);
  return result;
}

- (ODRHtmlResourceType)type {
  return guarded_value(
      [&] { return static_cast<ODRHtmlResourceType>(_handle->type()); },
      ODRHtmlResourceTypeHtmlFragment);
}

- (NSString *)mimeType {
  return guarded_value([&] { return to_nsstring(_handle->mime_type()); }, @"");
}

- (NSString *)name {
  return guarded_value([&] { return to_nsstring(_handle->name()); }, @"");
}

- (NSString *)path {
  return guarded_value([&] { return to_nsstring(_handle->path()); }, @"");
}

- (nullable ODRFile *)file {
  return guarded_value(
      [&]() -> ODRFile * {
        const std::optional<odr::File> &file = _handle->file();
        return file.has_value() ? [ODRFile fileWithHandle:*file] : nil;
      },
      nil);
}

- (BOOL)isShipped {
  return guarded_value([&] { return _handle->is_shipped() ? YES : NO; }, NO);
}

- (BOOL)isExternal {
  return guarded_value([&] { return _handle->is_external() ? YES : NO; }, NO);
}

- (BOOL)isAccessible {
  return guarded_value([&] { return _handle->is_accessible() ? YES : NO; }, NO);
}

- (nullable NSString *)location {
  return _location.has_value() ? to_nsstring(*_location) : nil;
}

- (nullable NSData *)dataWithError:(NSError **)error {
  return guarded(error, [&]() -> NSData * {
    std::ostringstream out;
    _handle->write_resource(out);
    const std::string bytes = out.str();
    return [NSData dataWithBytes:bytes.data() length:bytes.size()];
  });
}

@end

#pragma mark - ODRHtmlPage / ODRHtml

@implementation ODRHtmlPage

+ (instancetype)pageWithHandle:(const odr::HtmlPage &)handle {
  ODRHtmlPage *const result = [[ODRHtmlPage alloc] init];
  result->_name = to_nsstring(handle.name);
  result->_path = to_nsstring(handle.path);
  return result;
}

@end

@implementation ODRHtml

+ (instancetype)htmlWithHandle:(const odr::Html &)handle {
  ODRHtml *const result = [[ODRHtml alloc] init];
  NSMutableArray<ODRHtmlPage *> *const pages =
      [NSMutableArray arrayWithCapacity:handle.pages().size()];
  for (const odr::HtmlPage &page : handle.pages()) {
    [pages addObject:[ODRHtmlPage pageWithHandle:page]];
  }
  result->_pages = pages;
  return result;
}

@end

#pragma mark - ODRHtmlView

namespace {

NSArray<ODRHtmlResource *> *to_nsarray(const odr::HtmlResources &resources) {
  NSMutableArray<ODRHtmlResource *> *const result =
      [NSMutableArray arrayWithCapacity:resources.size()];
  for (const auto &[resource, location] : resources) {
    [result addObject:[ODRHtmlResource resourceWithHandle:resource
                                                 location:location]];
  }
  return result;
}

} // namespace

@implementation ODRHtmlSheetCut

+ (instancetype)cutWithHandle:(const odr::HtmlSheetCut &)handle {
  ODRHtmlSheetCut *const result = [[ODRHtmlSheetCut alloc] init];
  result->_content =
      ODRTableDimensionsMake(handle.content.rows, handle.content.columns);
  result->_rendered =
      ODRTableDimensionsMake(handle.rendered.rows, handle.rendered.columns);
  return result;
}

@end

@implementation ODRHtmlPageSize

+ (instancetype)sizeWithHandle:(const odr::HtmlPageSize &)handle {
  ODRHtmlPageSize *const result = [[ODRHtmlPageSize alloc] init];
  result->_width = handle.width;
  result->_height = handle.height;
  return result;
}

@end

@implementation ODRHtmlView {
  std::optional<odr::HtmlView> _handle;
  // The view's impl holds a bare pointer to its service, so the view has to
  // keep the service alive itself — as `ODRElement` does its document.
  id _owner;
}

+ (instancetype)viewWithHandle:(odr::HtmlView)handle owner:(id)owner {
  ODRHtmlView *const result = [[ODRHtmlView alloc] init];
  result->_handle = std::move(handle);
  result->_owner = owner;
  return result;
}

- (const odr::HtmlView &)handle {
  return *_handle;
}

- (NSString *)name {
  return guarded_value([&] { return to_nsstring(_handle->name()); }, @"");
}

- (NSUInteger)index {
  return guarded_value(
      [&] { return static_cast<NSUInteger>(_handle->index()); }, NSUInteger{0});
}

- (NSString *)path {
  return guarded_value([&] { return to_nsstring(_handle->path()); }, @"");
}

- (ODRHtmlViewKind)kind {
  return guarded_value(
      [&] { return static_cast<ODRHtmlViewKind>(_handle->kind()); },
      ODRHtmlViewKindDocument);
}

- (ODRHtmlPageSize *)pageSize {
  return guarded_value(
      [&]() -> ODRHtmlPageSize * {
        const std::optional<odr::HtmlPageSize> size = _handle->page_size();
        return size.has_value() ? [ODRHtmlPageSize sizeWithHandle:*size] : nil;
      },
      static_cast<ODRHtmlPageSize *>(nil));
}

- (ODRHtmlSheetCut *)sheetCut {
  return guarded_value(
      [&]() -> ODRHtmlSheetCut * {
        const std::optional<odr::HtmlSheetCut> &cut = _handle->sheet_cut();
        return cut.has_value() ? [ODRHtmlSheetCut cutWithHandle:*cut] : nil;
      },
      static_cast<ODRHtmlSheetCut *>(nil));
}

- (nullable NSString *)writeHtmlWithResources:
                           (NSArray<ODRHtmlResource *> **)resources
                                        error:(NSError **)error {
  return guarded(error, [&]() -> NSString * {
    std::ostringstream out;
    const odr::HtmlResources used = _handle->write_html(out);
    if (resources != nullptr) {
      *resources = to_nsarray(used);
    }
    return to_nsstring(out.str());
  });
}

- (nullable ODRHtml *)bringOfflineTo:(NSString *)outputPath
                               error:(NSError **)error {
  return guarded(error, [&]() -> ODRHtml * {
    return
        [ODRHtml htmlWithHandle:_handle->bring_offline(to_string(outputPath))];
  });
}

@end

#pragma mark - ODRHtmlEditSession

@implementation ODRHtmlEditSession {
  std::optional<odr::HtmlEditSession> _handle;
}

+ (instancetype)sessionWithHandle:(odr::HtmlEditSession)handle {
  ODRHtmlEditSession *const result = [[ODRHtmlEditSession alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (nullable NSString *)applyTransaction:(NSString *)transaction
                                  error:(NSError **)error {
  return guarded(error, [&]() -> NSString * {
    return to_nsstring(_handle->apply(to_string(transaction)));
  });
}

- (uint64_t)revision {
  return guarded_value([&] { return _handle->revision(); }, std::uint64_t{0});
}

@end

#pragma mark - ODRHtmlService

@implementation ODRHtmlService {
  std::optional<odr::HtmlService> _handle;
}

+ (instancetype)serviceWithHandle:(odr::HtmlService)handle {
  ODRHtmlService *const result = [[ODRHtmlService alloc] init];
  result->_handle = std::move(handle);
  return result;
}

- (const odr::HtmlService &)handle {
  return *_handle;
}

- (NSArray<ODRHtmlView *> *)views {
  return guarded_value(
      [&]() -> NSArray<ODRHtmlView *> * {
        const odr::HtmlViews &views = _handle->list_views();
        NSMutableArray<ODRHtmlView *> *const result =
            [NSMutableArray arrayWithCapacity:views.size()];
        for (const odr::HtmlView &view : views) {
          [result addObject:[ODRHtmlView viewWithHandle:view owner:self]];
        }
        return result;
      },
      @[]);
}

- (BOOL)warmupWithError:(NSError **)error {
  return guarded(error, [&] {
    _handle->warmup();
    return YES;
  });
}

- (BOOL)existsAtPath:(NSString *)path {
  return guarded_value(
      [&] { return _handle->exists(to_string(path)) ? YES : NO; }, NO);
}

- (nullable NSString *)mimetypeAtPath:(NSString *)path error:(NSError **)error {
  return guarded(error, [&]() -> NSString * {
    return to_nsstring(_handle->mimetype(to_string(path)));
  });
}

- (nullable NSData *)dataAtPath:(NSString *)path error:(NSError **)error {
  return guarded(error, [&]() -> NSData * {
    std::ostringstream out;
    _handle->write(to_string(path), out);
    const std::string bytes = out.str();
    return [NSData dataWithBytes:bytes.data() length:bytes.size()];
  });
}

- (nullable ODRHtml *)bringOfflineTo:(NSString *)outputPath
                               error:(NSError **)error {
  return guarded(error, [&]() -> ODRHtml * {
    return
        [ODRHtml htmlWithHandle:_handle->bring_offline(to_string(outputPath))];
  });
}

- (nullable ODRHtml *)bringOfflineTo:(NSString *)outputPath
                               views:(NSArray<ODRHtmlView *> *)views
                               error:(NSError **)error {
  return guarded(error, [&]() -> ODRHtml * {
    std::vector<odr::HtmlView> native;
    native.reserve(views.count);
    for (ODRHtmlView *const view in views) {
      native.push_back(view.handle);
    }
    return [ODRHtml
        htmlWithHandle:_handle->bring_offline(to_string(outputPath), native)];
  });
}

- (BOOL)isEditable {
  return guarded_value([&] { return _handle->is_editable() ? YES : NO; }, NO);
}

- (nullable ODRHtmlEditSession *)editSessionWithError:(NSError **)error {
  return guarded(error, [&]() -> ODRHtmlEditSession * {
    return [ODRHtmlEditSession sessionWithHandle:_handle->edit_session()];
  });
}

@end

#pragma mark - ODRHtmlTranslator

@implementation ODRHtmlTranslator

+ (nullable ODRHtmlService *)translateFile:(ODRDecodedFile *)file
                                    config:(ODRHtmlConfig *)config
                                     error:(NSError **)error {
  return [ODRHtmlTranslator translateFile:file
                                   config:config
                                   logger:ODRLogger.null
                                    error:error];
}

+ (nullable ODRHtmlService *)translateFile:(ODRDecodedFile *)file
                                    config:(ODRHtmlConfig *)config
                                    logger:(ODRLogger *)logger
                                     error:(NSError **)error {
  return guarded(error, [&]() -> ODRHtmlService * {
    return [ODRHtmlService
        serviceWithHandle:odr::html::translate(file.handle, config.nativeConfig,
                                               logger.handle)];
  });
}

+ (nullable ODRHtmlService *)translateDocument:(ODRDocument *)document
                                        config:(ODRHtmlConfig *)config
                                         error:(NSError **)error {
  return guarded(error, [&]() -> ODRHtmlService * {
    return [ODRHtmlService
        serviceWithHandle:odr::html::translate(document.handle,
                                               config.nativeConfig)];
  });
}

+ (nullable ODRHtmlService *)translateFilesystem:(ODRFilesystem *)filesystem
                                          config:(ODRHtmlConfig *)config
                                           error:(NSError **)error {
  return guarded(error, [&]() -> ODRHtmlService * {
    return [ODRHtmlService
        serviceWithHandle:odr::html::translate(filesystem.handle,
                                               config.nativeConfig)];
  });
}

+ (nullable ODRHtmlService *)translateArchive:(ODRArchive *)archive
                                       config:(ODRHtmlConfig *)config
                                        error:(NSError **)error {
  return guarded(error, [&]() -> ODRHtmlService * {
    return [ODRHtmlService
        serviceWithHandle:odr::html::translate(archive.handle,
                                               config.nativeConfig)];
  });
}

@end

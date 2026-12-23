#pragma once

#include <odr/file.hpp>
#include <odr/html.hpp>

#include <odr/internal/html/html_writer.hpp>

#include <cstdint>
#include <string_view>

namespace odr::internal::html {

struct WritingState;

/// Each of these writes one complete `<style>`/`<script>` element, or links it
/// as a shipped @ref odr::HtmlResource when the config asks for that.

/// Each `write_*_dark_style` follows the style it restates and writes nothing
/// for @ref odr::HtmlColorScheme::light.

void write_document_style(const WritingState &state);
void write_document_dark_style(const WritingState &state);
/// Written in addition to the document style.
void write_spreadsheet_style(const WritingState &state);
void write_spreadsheet_dark_style(const WritingState &state);
void write_text_style(const WritingState &state);
void write_text_dark_style(const WritingState &state);
void write_xml_style(const WritingState &state);
void write_xml_dark_style(const WritingState &state);
void write_filesystem_style(const WritingState &state);
void write_filesystem_dark_style(const WritingState &state);
/// Black in every scheme, so no dark style.
void write_media_style(const WritingState &state);
/// Written by every view that writes the search script.
void write_search_style(const WritingState &state);
void write_search_dark_style(const WritingState &state);
/// The browser lays out an `odr-chunk` only where `viewport.js` marks it near
/// the viewport. Inline, because a chunk must start hidden on the first frame.
/// Nothing where `HtmlConfig::lazy_layout` is off.
void write_chunk_style(const WritingState &state);
/// Under `HtmlPageLayout::single`, hides every `odr-page` but the current one
/// once `viewport.js` names it. Before the script, and without it, every page
/// shows. Nothing under `continuous`.
void write_page_layout_style(const WritingState &state);
/// Without `HtmlConfig::page_borders`, the pages in @p column edge to edge on
/// screen, keeping only `min_content_margin`. Nothing with them.
void write_borderless_page_style(const WritingState &state,
                                 std::string_view column);
/// `data-odr-page-layout` on the body of a paged view, if the layout is not
/// the default.
void write_page_layout_attribute(const HtmlConfig &config,
                                 const HtmlAttributeWriterCallback &clb);
/// The classes that make an element a chunk, each with a space before it, and
/// @p near where it is near the viewport before the script runs. Empty where
/// `HtmlConfig::lazy_layout` is off.
[[nodiscard]] std::string chunk_classes(const HtmlConfig &config, bool near);
/// The chunks that one script of a search index holds the text of, in every
/// view (`lazy-loading.md` decision 4).
constexpr std::uint32_t chunks_per_index = 64;
/// A json string that cannot end the `<script>` it sits in.
[[nodiscard]] std::string script_string(const std::string &value);

/// For a view writing its style inline: whether to write a dark one, and the
/// `media` gating it. A print stays light, so the query names `screen`.
bool writes_dark_style(const HtmlConfig &config);
std::string_view dark_style_media(const HtmlConfig &config);

/// `odr.editing`, `odr.onError`, `odr.takesKeys` and `odr.generateDiff`.
/// Written by every document view, and **first**: the scripts below read
/// `odr.takesKeys`.
void write_editing_script(const WritingState &state);
/// Source/view mapping for text renderers.
void write_document_view_script(const WritingState &state);
/// The text editor, attached to the mode. Written where the config edits, but
/// not for a sheet, whose editor is @ref write_sheet_editing_script.
void write_document_script(const WritingState &state);
/// Progressive text pagination and its runtime options.
void write_pagination_script(const WritingState &state);
/// `odr.presentation`: the slides shown one by one, fitted to the window.
void write_presentation_script(const WritingState &state);
/// `odr.fonts`: the families a view cannot draw, and faces added late.
void write_fonts_script(const WritingState &state);
/// `odr.setTextScale`, the text of a text document larger or smaller.
void write_text_scale_script(const WritingState &state);
/// Written in addition to the editing script.
void write_spreadsheet_script(const WritingState &state);
/// The sheet's editor, attached to the mode. Written where the config edits.
void write_sheet_editing_script(const WritingState &state);
/// Whether the build embeds the module of `wasm/page`, so a sheet's
/// editor takes formula input.
bool carries_page_module();
/// `createOdrPage`, the module of `wasm/page`: the formula evaluator a
/// sheet's editor computes with, and the transform a connected page keeps
/// its edits with. Written ahead of the editors, and nothing where the build
/// has no module.
void write_page_script(const WritingState &state);
void write_text_script(const WritingState &state);
/// `odr.search()`, `searchNext()`, `searchPrevious()`, `resetSearch()`,
/// `searchDone()` and the `onSearchChange` callback — the rest of that object,
/// for every view rendering text, whatever the format.
void write_search_script(const WritingState &state);
/// `odr.readAloud` and the `onReadAloud` callback: what a host's voice reads
/// next, and where it is. After the search script, whose walker it shares.
void write_read_aloud_script(const WritingState &state);

/// `odr.annotation`: the pending markup a viewer draws on a pdf page, and
/// `getAnnotations()`, the payload @ref odr::PdfFile::annotate takes.
void write_pdf_annotation_style(const WritingState &state);
void write_pdf_annotation_script(const WritingState &state);

/// `odr.getZoom()`, `setZoom(value, focus)`, `adjustZoom(factor, focus)`,
/// `resetZoom(focus)`, `isZoomFitted()`, `getViewportRect(element)`,
/// `onZoomChange`, plus the fit @ref write_zoom_style left to be measured.
/// Holds the reading position, and has the calls for pages, chunks, print,
/// positions, links and `odr.getCapabilities()`.
void write_viewport_script(const WritingState &state);
/// Last in the body, after every script that sets an `odr.on*` default.
/// Nothing unless `HtmlConfig::host_message_handler` or `host_origin` is set.
void write_host_bridge_script(const WritingState &state);

/// What the corresponding `write_*` calls would link, without writing anything:
/// a service has to answer for these paths as well as for its views. Every
/// entry is located `nullopt` when the config embeds them.
HtmlResources locate_document_resources(const HtmlConfig &config,
                                        DocumentType type);
HtmlResources locate_filesystem_resources(const HtmlConfig &config);
HtmlResources locate_text_resources(const HtmlConfig &config);
HtmlResources locate_xml_resources(const HtmlConfig &config);
HtmlResources locate_media_resources(const HtmlConfig &config);
HtmlResources locate_search_resources(const HtmlConfig &config);
HtmlResources locate_read_aloud_resources(const HtmlConfig &config);
HtmlResources locate_viewport_resources(const HtmlConfig &config);
HtmlResources locate_pdf_annotation_resources(const HtmlConfig &config);

} // namespace odr::internal::html

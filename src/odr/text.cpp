#include <odr/text.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_file.hpp>
#include <odr/internal/pdf/pdf_text.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace odr {

namespace {

/// Writes text with the line breaks the blocks around it ask for, so no
/// output starts, ends or doubles up on an empty line.
class TextWriter final {
public:
  explicit TextWriter(std::ostream &out) : m_out{&out} {}

  void write(const std::string_view text) {
    if (text.empty()) {
      return;
    }
    if (m_written) {
      for (std::uint8_t i = 0; i < m_breaks; ++i) {
        *m_out << '\n';
      }
    }
    m_breaks = 0;
    m_written = true;
    *m_out << m_prefix << text;
    m_prefix.clear();
  }

  /// Written before the next text, after the line breaks it asks for.
  void prefix(std::string prefix) { m_prefix = std::move(prefix); }

  /// Ends the current line, and with @p lines of two leaves an empty line.
  void line_break(const std::uint8_t lines = 1) {
    m_breaks = std::max(m_breaks, lines);
  }

  /// Ends the output with a line break if it wrote anything.
  void finish() const {
    if (m_written) {
      *m_out << '\n';
    }
  }

private:
  std::ostream *m_out{nullptr};
  std::uint8_t m_breaks{0};
  bool m_written{false};
  std::string m_prefix;
};

void write_element(const Element &element, TextWriter &out);

void write_children(const Element &element, TextWriter &out) {
  for (const Element child : element.children()) {
    write_element(child, out);
  }
}

/// @p element on lines of its own, its first led by @p marker.
void write_block(const Element &element, const std::string &marker,
                 TextWriter &out) {
  out.line_break();
  if (!marker.empty()) {
    out.prefix(marker + " ");
  }
  write_children(element, out);
  if (!marker.empty()) {
    // an empty block leaves its marker unused
    out.prefix({});
  }
  out.line_break();
}

void write_element(const Element &element, TextWriter &out) {
  switch (element.type()) {
  case ElementType::text:
    out.write(element.as_text().content());
    break;
  case ElementType::line_break:
    out.line_break();
    break;
  case ElementType::paragraph:
    write_block(element, element.as_paragraph().marker(), out);
    break;
  case ElementType::list_item: {
    // the marker a reader says aloud: a number, never a bullet
    const ListItem list_item = element.as_list_item();
    write_block(element,
                list_item.number().has_value() ? list_item.marker() : "", out);
    break;
  }
  case ElementType::image:
  case ElementType::bookmark:
  case ElementType::annotation:
  case ElementType::master_page:
    break;
  case ElementType::page_break:
  case ElementType::table:
  case ElementType::table_row:
  case ElementType::table_cell:
  case ElementType::frame:
  case ElementType::group:
    write_block(element, "", out);
    break;
  default:
    write_children(element, out);
    break;
  }
}

/// The text of a cell on one line, without its anchored drawings: its
/// paragraphs and line breaks become spaces, a tab too, as one ends the cell.
std::string cell_text(const SheetCell &cell) {
  std::ostringstream text;
  TextWriter out(text);
  for (const Element child : cell.children()) {
    if (child.type() != ElementType::frame) {
      write_element(child, out);
    }
  }
  std::string result = text.str();
  if (result.empty()) {
    const CellValue value = cell.value();
    if (value.has_text()) {
      result = value.text();
    }
  }
  std::ranges::replace(result, '\n', ' ');
  std::ranges::replace(result, '\t', ' ');
  return result;
}

void write_sheet(const Sheet &sheet, TextWriter &out) {
  const TableDimensions content = sheet.content(std::nullopt);
  for (std::uint32_t row = 0; row < content.rows; ++row) {
    out.line_break();
    bool row_written = false;
    for (std::uint32_t column = 0; column < content.columns; ++column) {
      const SheetCell cell = sheet.cell(column, row);
      if (cell.is_covered()) {
        continue;
      }
      const std::string text = cell_text(cell);
      if (text.empty()) {
        continue;
      }
      if (row_written) {
        out.write("\t");
      }
      out.write(text);
      row_written = true;
    }
  }
  out.line_break();
  for (const Element shape : sheet.shapes()) {
    write_element(shape, out);
  }
}

void write_document(const Document &document, TextWriter &out) {
  const Element root = document.root_element();
  if (document.document_type() == DocumentType::text) {
    write_children(root, out);
    return;
  }
  for (const Element child : root.children()) {
    out.line_break(2);
    if (child.type() == ElementType::sheet) {
      write_sheet(child.as_sheet(), out);
    } else {
      write_children(child, out);
    }
  }
}

void write_pdf(const PdfFile &pdf_file, TextWriter &out, const Logger &logger) {
  const auto &impl =
      dynamic_cast<const internal::pdf::PdfFile &>(*pdf_file.impl());
  internal::pdf::DocumentParser parser = impl.create_parser(logger);
  const std::unique_ptr<internal::pdf::Document> document =
      parser.parse_document();
  for (const internal::pdf::Page *page : document->collect_pages()) {
    out.line_break(2);
    out.write(internal::pdf::page_text(parser, *page, logger));
  }
}

void write_text_file(const TextFile &text_file, std::ostream &out) {
  if (!text_encoding_is_decodable(text_file.encoding())) {
    throw UnsupportedTextEncoding(text_file.encoding());
  }
  out << text_file.text();
}

} // namespace

void text::translate(const DecodedFile &file, std::ostream &out,
                     const Logger &logger) {
  // the declared support, so an encrypted file fails as its engine says
  if (!capabilities_by_file_type(file.file_type()).translate_text) {
    throw UnsupportedFileType(file.file_type());
  }
  if (file.is_csv_file()) {
    translate(file.as_csv_file().document(), out, logger);
    return;
  }
  if (file.is_markdown_file()) {
    translate(file.as_markdown_file().document(), out, logger);
    return;
  }
  if (file.is_text_file()) {
    write_text_file(file.as_text_file(), out);
    return;
  }
  if (file.is_document_file()) {
    translate(file.as_document_file().document(), out, logger);
    return;
  }
  if (file.is_pdf_file()) {
    TextWriter writer(out);
    write_pdf(file.as_pdf_file(), writer, logger);
    writer.finish();
    return;
  }
  throw UnsupportedFileType(file.file_type());
}

void text::translate(const Document &document, std::ostream &out,
                     const Logger & /*logger*/) {
  TextWriter writer(out);
  write_document(document, writer);
  writer.finish();
}

std::string text::translate(const DecodedFile &file, const Logger &logger) {
  std::ostringstream out;
  translate(file, out, logger);
  return out.str();
}

std::string text::translate(const Document &document, const Logger &logger) {
  std::ostringstream out;
  translate(document, out, logger);
  return out.str();
}

} // namespace odr

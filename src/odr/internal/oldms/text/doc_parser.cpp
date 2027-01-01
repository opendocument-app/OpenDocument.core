#include <odr/internal/oldms/text/doc_parser.hpp>

#include <odr/internal/common/path.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/oldms/text/doc_element_registry.hpp>
#include <odr/internal/oldms/text/doc_helper.hpp>
#include <odr/internal/oldms/text/doc_io.hpp>
#include <odr/internal/oldms/text/doc_structs.hpp>
#include <odr/internal/oldms/text/doc_style.hpp>
#include <odr/internal/util/byte_stream_util.hpp>
#include <odr/internal/util/byte_util.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <cstdint>
#include <istream>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace odr::internal::oldms {

namespace {

// Paragraph mark (end of paragraph).
constexpr char paragraph_mark = '\r'; // 0x0D
// End of a table cell and of a table row ([MS-DOC] 2.4.3); each ends a
// paragraph.
constexpr char cell_mark = '\x07';
// Manual line break (Shift+Enter); a vertical tab in the .doc text stream.
constexpr char line_break_mark = '\x0B';
// End-of-section / manual page break ([MS-DOC] 2.8.26); surfaced as page_break.
constexpr char page_break_mark = '\x0C';

/// Drops control/anchor characters and hides field instructions ([MS-DOC]
/// 2.8.25). Stateful — a field can span style runs and paragraphs, so one
/// cleaner must process the whole body in order.
class TextCleaner {
public:
  std::string clean(const std::string_view in) {
    std::string out;
    out.reserve(in.size());

    for (const char c : in) {
      switch (c) {
      case '\x13': // field begin: a new field opens in its instruction part
        m_field_in_instruction.push_back(true);
        ++m_instruction_depth;
        continue;
      case '\x14': // field separator: the innermost field's instruction ends
        if (!m_field_in_instruction.empty() && m_field_in_instruction.back()) {
          m_field_in_instruction.back() = false;
          --m_instruction_depth;
        }
        continue;
      case '\x15': // field end: close the innermost field
        if (!m_field_in_instruction.empty()) {
          if (m_field_in_instruction.back()) {
            // separator-less field: its instruction part ends here, not
            // earlier
            --m_instruction_depth;
          }
          m_field_in_instruction.pop_back();
        }
        continue;
      default:
        break;
      }

      if (m_instruction_depth > 0) {
        continue; // drop the hidden field instruction
      }

      switch (c) {
      case '\x09': // tab: keep as real text
        out.push_back(c);
        break;
      case '\x1E': // non-breaking hyphen
        out.push_back('-');
        break;
      case '\x1F': // optional hyphen: drop
        break;
      default:
        if (static_cast<std::uint8_t>(c) >= 0x20) {
          out.push_back(c);
        }
        break;
      }
    }

    return out;
  }

private:
  // Open fields; entry is true while still in that field's instruction part.
  // m_instruction_depth counts those; text is hidden whenever it is > 0.
  std::vector<bool> m_field_in_instruction;
  std::int32_t m_instruction_depth{0};
};

/// A maximal piece of body text with uniform direct character formatting.
struct StyledRun {
  std::string text;
  std::uint32_t chpx_index{0};
};

struct DecodedBody {
  std::vector<StyledRun> runs;
  /// The fc of each paragraph or section mark, in order: the paragraph's
  /// properties are those of its mark ([MS-DOC] 2.4.6.1).
  std::vector<std::uint32_t> paragraph_end_fcs;
};

/// Decodes the main-body pieces (the first `ccp_text` CPs), split further at
/// every character-formatting boundary.
DecodedBody decode_body(std::istream &document_stream,
                        const text::CharacterIndex &character_index,
                        const text::FormattingRuns &character_runs,
                        const std::size_t ccp_text) {
  if (character_index.last_cp() < ccp_text) {
    throw std::runtime_error("doc: piece table does not cover the body");
  }
  DecodedBody result;
  std::size_t consumed_cp = 0;

  for (const auto &entry : character_index) {
    if (consumed_cp >= ccp_text) {
      break;
    }
    const std::size_t take = std::min(entry.length_cp, ccp_text - consumed_cp);
    const std::size_t bytes_per_cp = entry.is_compressed ? 1 : 2;

    std::size_t cp = 0;
    while (cp < take) {
      const auto fc =
          static_cast<std::uint32_t>(entry.data_offset + cp * bytes_per_cp);
      const std::uint32_t chpx_index = character_runs.index_at(fc);

      // CPs of this piece still in the same run; a boundary that falls inside
      // a 2-byte CP is pushed past it.
      const std::uint32_t chunk_end_fc = character_runs.chunk_end(fc);
      std::size_t chunk_cp = take - cp;
      if (chunk_end_fc != std::numeric_limits<std::uint32_t>::max()) {
        chunk_cp = std::min<std::size_t>(
            chunk_cp,
            std::max<std::size_t>(1, (chunk_end_fc - fc + bytes_per_cp - 1) /
                                         bytes_per_cp));
      }

      document_stream.seekg(fc);
      const std::u16string units = text::read_string_utf16(
          document_stream, chunk_cp, entry.is_compressed);
      for (std::size_t i = 0; i < units.size(); ++i) {
        if (units[i] == paragraph_mark || units[i] == page_break_mark ||
            units[i] == cell_mark) {
          result.paragraph_end_fcs.push_back(
              fc + static_cast<std::uint32_t>(i * bytes_per_cp));
        }
      }
      std::string chunk_text = util::string::u16string_to_string(units);
      if (!result.runs.empty() && result.runs.back().chpx_index == chpx_index) {
        result.runs.back().text += chunk_text;
      } else {
        result.runs.emplace_back(std::move(chunk_text), chpx_index);
      }
      cp += chunk_cp;
    }

    consumed_cp += take;
  }

  return result;
}

/// Resolves paragraph and character formatting into the styles of the
/// document's `StyleRegistry`, one per distinct combination: a paragraph's
/// PAPX on its style ([MS-DOC] 2.4.6.1), and a run's CHPX on the style of
/// the paragraph it is in ([MS-DOC] 2.4.6.2).
class StyleResolver {
public:
  struct Paragraph {
    std::uint16_t istd{0};
    std::uint32_t style_index{0};
  };

  StyleResolver(const text::StyleSheet &style_sheet,
                std::span<const std::string> papxs,
                std::span<const std::string> chpxs,
                std::span<const std::string> font_names)
      : m_style_sheet(&style_sheet), m_papxs(papxs), m_chpxs(chpxs),
        m_font_names(font_names), m_paragraphs(papxs.size()) {
    const text::StyleSheet::Entry &normal = style_sheet.paragraph_style(0);
    m_text_styles.push_back(normal.text);
    m_text_style_indices.emplace(std::pair<std::uint16_t, std::uint32_t>{}, 0);
    m_paragraph_styles.push_back(normal.paragraph);
    m_paragraphs[0] = Paragraph{};
  }

  /// The paragraph a PAPX index describes.
  Paragraph paragraph(const std::uint32_t papx_index) {
    std::optional<Paragraph> &result = m_paragraphs.at(papx_index);
    if (!result.has_value()) {
      // GrpPrlAndIstd ([MS-DOC] 2.9.114): the istd, then the grpprl.
      const std::string_view papx = m_papxs[papx_index];
      const auto istd = util::byte::from_little_endian<std::uint16_t>(papx);
      m_paragraph_styles.push_back(text::apply_paragraph_sprms(
          m_style_sheet->paragraph_style(istd).paragraph, papx.substr(2)));
      result = Paragraph{.istd = istd,
                         .style_index = last_index(m_paragraph_styles)};
    }
    return *result;
  }

  /// The character style of a run in a paragraph of style `istd`.
  std::uint32_t text_style_index(const std::uint16_t istd,
                                 const std::uint32_t chpx_index) {
    const auto [it, inserted] =
        m_text_style_indices.try_emplace({istd, chpx_index}, 0);
    if (inserted) {
      m_text_styles.push_back(
          text::apply_character_sprms(m_style_sheet->paragraph_style(istd).text,
                                      m_chpxs[chpx_index], m_font_names));
      it->second = last_index(m_text_styles);
    }
    return it->second;
  }

  [[nodiscard]] std::vector<TextStyle> take_text_styles() {
    return std::move(m_text_styles);
  }
  [[nodiscard]] std::vector<ParagraphStyle> take_paragraph_styles() {
    return std::move(m_paragraph_styles);
  }

private:
  const text::StyleSheet *m_style_sheet{nullptr};
  std::span<const std::string> m_papxs;
  std::span<const std::string> m_chpxs;
  std::span<const std::string> m_font_names;
  std::vector<std::optional<Paragraph>> m_paragraphs;
  std::map<std::pair<std::uint16_t, std::uint32_t>, std::uint32_t>
      m_text_style_indices;
  std::vector<TextStyle> m_text_styles;
  std::vector<ParagraphStyle> m_paragraph_styles;

  template <typename T>
  static std::uint32_t last_index(const std::vector<T> &styles) {
    if (!std::in_range<std::uint32_t>(styles.size() - 1)) {
      throw std::length_error("doc: too many styles");
    }
    return static_cast<std::uint32_t>(styles.size() - 1);
  }
};

} // namespace

ElementIdentifier text::parse_tree(ElementRegistry &registry,
                                   StyleRegistry &style_registry,
                                   const abstract::ReadableFilesystem &files) {
  auto [root_id, _] = registry.create_element(ElementType::root);

  const auto document_file = files.open(AbsPath("/WordDocument"));
  if (document_file == nullptr) {
    throw std::runtime_error("doc: missing WordDocument stream");
  }
  const auto document_stream = document_file->stream();
  ParsedFib fib;
  read(*document_stream, fib);

  // The table stream ([MS-DOC] 1.4) is required; which one is in fWhichTblStm.
  const auto table_file =
      files.open(AbsPath(fib.base.fWhichTblStm == 1 ? "/1Table" : "/0Table"));
  if (table_file == nullptr) {
    throw std::runtime_error("doc: missing table stream");
  }
  const auto table_stream = table_file->stream();

  const std::vector<std::string> font_names =
      read_font_names(*table_stream, fib.fibRgFcLcb.sttbfFfn);

  std::vector<std::string> chpxs{""};
  const FormattingRuns character_runs = read_character_runs(
      *document_stream, *table_stream, fib.fibRgFcLcb.plcfBteChpx, chpxs);

  // The style sheet, the paragraph properties and the sections only refine
  // the layout: where one is malformed its defaults stand in, and the text
  // still reads.
  const auto or_default = [&](const auto &read, const auto &fallback) {
    try {
      return read();
    } catch (const std::runtime_error &) {
      document_stream->clear();
      table_stream->clear();
      return fallback();
    }
  };
  const StyleSheet style_sheet = or_default(
      [&] {
        return read_style_sheet(*table_stream, fib.fibRgFcLcb.stshf,
                                font_names);
      },
      [&] { return read_style_sheet(*table_stream, {}, font_names); });
  std::vector<std::string> papxs{""};
  const FormattingRuns paragraph_runs = or_default(
      [&] {
        return read_paragraph_runs(*document_stream, *table_stream,
                                   fib.fibRgFcLcb.plcfBtePapx, papxs);
      },
      [&] {
        papxs.resize(1);
        return FormattingRuns();
      });
  const PageLayout page_layout = or_default(
      [&] {
        return read_page_layout(*document_stream, *table_stream,
                                fib.fibRgFcLcb.plcfSed);
      },
      default_page_layout);

  table_stream->seekg(fib.fibRgFcLcb.clx.fc);
  const std::string clx_bytes =
      util::byte_stream::read_u8s(*table_stream, fib.fibRgFcLcb.clx.lcb);
  util::stream::ViewStream clx_stream(clx_bytes);
  const CharacterIndex character_index = read_character_index(clx_stream);

  const auto ccp_text = static_cast<std::size_t>(fib.ccpText());
  const DecodedBody body =
      decode_body(*document_stream, character_index, character_runs, ccp_text);

  StyleResolver styles(style_sheet, papxs, chpxs, font_names);

  // Paragraphs open lazily, so the trailing paragraph mark adds no empty one.
  TextCleaner cleaner;
  ElementIdentifier paragraph_id = null_element_id;
  std::uint16_t paragraph_istd = 0;
  std::size_t paragraph_number = 0;

  const auto ensure_paragraph = [&](const std::uint32_t chpx_index) {
    if (paragraph_id != null_element_id) {
      return;
    }
    const std::uint32_t papx_index =
        paragraph_number < body.paragraph_end_fcs.size()
            ? paragraph_runs.index_at(body.paragraph_end_fcs[paragraph_number])
            : 0;
    const StyleResolver::Paragraph paragraph = styles.paragraph(papx_index);
    paragraph_istd = paragraph.istd;

    auto [id, element] = registry.create_element(ElementType::paragraph);
    registry.append_child(root_id, id);
    registry.set_paragraph_style_index(id, paragraph.style_index);
    registry.set_element_style_index(
        id, styles.text_style_index(paragraph_istd, chpx_index));
    paragraph_id = id;
  };
  const auto end_paragraph = [&](const std::uint32_t chpx_index) {
    ensure_paragraph(chpx_index);
    paragraph_id = null_element_id;
    ++paragraph_number;
  };

  for (const StyledRun &run : body.runs) {
    std::size_t at = 0;
    while (at <= run.text.size()) {
      const std::size_t control = run.text.find_first_of("\a\r\x0B\x0C", at);
      const std::size_t segment_end =
          control == std::string::npos ? run.text.size() : control;

      if (std::string cleaned = cleaner.clean(
              std::string_view(run.text).substr(at, segment_end - at));
          !cleaned.empty()) {
        ensure_paragraph(run.chpx_index);
        auto [span_id, span] = registry.create_element(ElementType::span);
        registry.set_element_style_index(
            span_id, styles.text_style_index(paragraph_istd, run.chpx_index));
        registry.append_child(paragraph_id, span_id);

        auto [text_id, text_element, text_entry] =
            registry.create_text_element();
        text_entry.text = std::move(cleaned);
        registry.append_child(span_id, text_id);
      }

      if (control == std::string::npos) {
        break;
      }
      switch (run.text[control]) {
      case paragraph_mark:
        end_paragraph(run.chpx_index);
        break;
      // one without text, as the one that ends a row, shows nothing
      case cell_mark:
        paragraph_id = null_element_id;
        ++paragraph_number;
        break;
      case page_break_mark: {
        end_paragraph(run.chpx_index);
        auto [page_break_id, page_break] =
            registry.create_element(ElementType::page_break);
        registry.append_child(root_id, page_break_id);
      } break;
      case line_break_mark: {
        ensure_paragraph(run.chpx_index);
        auto [line_id, line] = registry.create_element(ElementType::line_break);
        registry.append_child(paragraph_id, line_id);
      } break;
      default:
        break;
      }
      at = control + 1;
    }
  }

  style_registry = StyleRegistry(styles.take_text_styles(),
                                 styles.take_paragraph_styles(), page_layout);
  return root_id;
}

std::optional<bool>
text::password_encrypted(const abstract::ReadableFilesystem &files) {
  const std::shared_ptr<abstract::File> file =
      files.open(AbsPath("/WordDocument"));
  if (file == nullptr) {
    return {};
  }

  const std::unique_ptr<std::istream> stream = file->stream();
  FibBase base{};
  stream->read(reinterpret_cast<char *>(&base), sizeof(base));
  if (stream->gcount() != sizeof(base) || base.wIdent != fib_wIdent) {
    return {};
  }

  return base.fEncrypted != 0;
}

} // namespace odr::internal::oldms

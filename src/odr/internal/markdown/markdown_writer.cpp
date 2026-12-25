#include <odr/internal/markdown/markdown_writer.hpp>

#include <odr/document_element.hpp>
#include <odr/style.hpp>

#include <odr/internal/markdown/markdown_element_registry.hpp>
#include <odr/internal/markdown/markdown_style.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace odr::internal::markdown {

namespace {

using Lines = std::vector<std::string>;

/// The longest run of @p character in @p text.
std::size_t longest_run(const std::string_view text, const char character) {
  std::size_t longest = 0;
  std::size_t run = 0;
  for (const char c : text) {
    run = c == character ? run + 1 : 0;
    longest = std::max(longest, run);
  }
  return longest;
}

bool is_space(const char c) { return c == ' ' || c == '\t'; }

/// What emphasis sees beside a delimiter: CommonMark's flanking rules tell a
/// letter from whitespace and punctuation, and the edge of the line or of a
/// bracket or delimiter around counts as neither letter.
enum class Flank : std::uint8_t { edge, space, punctuation, letter };

/// The code point of UTF-8 @p text at @p at, and its length in bytes.
std::pair<char32_t, std::size_t> code_point(const std::string_view text,
                                            const std::size_t at) {
  const auto byte = static_cast<unsigned char>(text[at]);
  const std::size_t length = byte < 0x80   ? 1
                             : byte < 0xE0 ? 2
                             : byte < 0xF0 ? 3
                                           : 4;
  if (length == 1 || at + length > text.size()) {
    return {byte, 1};
  }
  char32_t result = byte & (0xFF >> (length + 1));
  for (std::size_t i = 1; i < length; ++i) {
    result = (result << 6) | (static_cast<unsigned char>(text[at + i]) & 0x3F);
  }
  return {result, length};
}

/// The start of the code point that ends before @p end.
std::size_t code_point_before(const std::string_view text, std::size_t end) {
  do {
    --end;
  } while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80);
  return end;
}

/// Over Unicode, the blocks of punctuation and symbols, as md4c counts both.
Flank flank_of(const char32_t c) {
  if (c == ' ' || c == '\t' || c == '\n' || c == 0xA0 || c == 0x1680 ||
      (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F ||
      c == 0x3000) {
    return Flank::space;
  }
  if ((c < 0x80 && std::ispunct(static_cast<int>(c)) != 0) ||
      (c >= 0xA1 && c <= 0xBF) || c == 0xD7 || c == 0xF7 ||
      (c >= 0x2010 && c <= 0x2BFF) || (c >= 0x2E00 && c <= 0x2E7F) ||
      (c >= 0x3001 && c <= 0x303F) || (c >= 0xFE10 && c <= 0xFE6F) ||
      (c >= 0xFF01 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20)) {
    return Flank::punctuation;
  }
  return Flank::letter;
}

/// How long the text a delimiter may move over is at @p at: whitespace, an
/// escaped character or punctuation that is no markup; 0 for anything else.
std::size_t movable_at(const std::string_view text, const std::size_t at) {
  if (text[at] == '\\') {
    return at + 1 < text.size() && text[at + 1] != '\n' ? 2 : 0;
  }
  if (std::string_view("*_~`[]<>|\n").contains(text[at])) {
    return 0;
  }
  const auto [c, length] = code_point(text, at);
  return flank_of(c) == Flank::letter ? 0 : length;
}

/// Whether the character before @p end is escaped by a backslash of its own.
bool escaped_before(const std::string_view text, const std::size_t end) {
  std::size_t backslashes = 0;
  for (std::size_t i = code_point_before(text, end);
       i > 0 && text[i - 1] == '\\'; --i) {
    ++backslashes;
  }
  return backslashes % 2 == 1;
}

/// `&name;` or `&#123;`, which reads as a character reference.
bool starts_entity(const std::string_view text) {
  if (text.size() < 3 || text.front() != '&') {
    return false;
  }
  const std::size_t semicolon = text.find(';');
  if (semicolon == std::string_view::npos || semicolon < 2) {
    return false;
  }
  return std::all_of(text.begin() + 1, text.begin() + semicolon,
                     [](const char c) {
                       return c == '#' || (c >= '0' && c <= '9') ||
                              (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
                     });
}

/// @p text escaped wherever it would read as inline syntax, and at the start
/// of a line wherever it would read as the start of a block. In the text of a
/// link, what would read as a link of its own too: a link cannot hold one, so
/// the outer one would fall apart.
std::string escape(const std::string_view text, const bool line_start,
                   const bool in_link) {
  std::string result;
  std::size_t i = 0;
  if (line_start) {
    while (i < text.size() && is_space(text[i])) {
      result += text[i++];
    }
    if (i < text.size() && std::string_view("#>-+=").contains(text[i])) {
      result += '\\';
      result += text[i++];
    } else {
      std::size_t digits = i;
      while (digits < text.size() && text[digits] >= '0' &&
             text[digits] <= '9') {
        ++digits;
      }
      if (digits > i && digits < text.size() &&
          (text[digits] == '.' || text[digits] == ')')) {
        result.append(text.substr(i, digits - i));
        result += '\\';
        i = digits;
      }
    }
  }
  for (; i < text.size(); ++i) {
    const char c = text[i];
    const bool links =
        in_link &&
        (c == '@' || (c == ':' && text.substr(i + 1).starts_with("//")) ||
         (c == '.' && result.size() >= 3 &&
          std::ranges::equal(std::string_view(result).substr(result.size() - 3),
                             std::string_view("www"), [](char a, char b) {
                               return std::tolower(
                                          static_cast<unsigned char>(a)) == b;
                             })));
    if (std::string_view("\\`*_[]<>~|").contains(c) ||
        (c == '&' && starts_entity(text.substr(i))) || links) {
      result += '\\';
    }
    result += c;
  }
  return result;
}

/// A scheme and a colon, as an autolink in angle brackets has to start.
bool is_absolute_uri(const std::string_view href) {
  const std::size_t colon = href.find(':');
  if (colon < 2 || colon > 32 || colon == std::string_view::npos ||
      !std::isalpha(static_cast<unsigned char>(href.front()))) {
    return false;
  }
  return std::all_of(href.begin(), href.begin() + colon, [](const char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '+' ||
           c == '.' || c == '-';
  });
}

/// Whether @p text starts as the rest of an entity reference: `amp;`, `#38;`.
bool entity_at(const std::string_view text) {
  const std::size_t end = text.find(';');
  const std::string_view name = text.substr(0, end);
  const std::string_view digits = name.starts_with('#') ? name.substr(1) : name;
  return end != std::string_view::npos && !digits.empty() &&
         std::ranges::all_of(digits, [](const char c) {
           return std::isalnum(static_cast<unsigned char>(c)) != 0;
         });
}

/// A link destination, in angle brackets where it would end early otherwise.
std::string destination(const std::string_view href) {
  const bool plain =
      !href.empty() && std::none_of(href.begin(), href.end(), [](const char c) {
        return c == ' ' || c == '(' || c == ')' || c == '<' || c == '>' ||
               static_cast<unsigned char>(c) < 0x20;
      });
  std::string result = plain ? "" : "<";
  for (std::size_t i = 0; i < href.size(); ++i) {
    const char c = href[i];
    // only what reads as an entity reference would be decoded
    if (c == '&' && entity_at(href.substr(i + 1))) {
      result += "&amp;";
      continue;
    }
    if (c == '<' || c == '>' || c == '\\') {
      result += '\\';
    }
    result += c;
  }
  return plain ? result : result + ">";
}

/// @p text, written inline, with a character reference for each tab, and for
/// each space at the start of a line: markdown drops those or reads code.
std::string keep_spaces(const std::string_view text) {
  std::string result;
  bool line_start = true;
  for (std::size_t i = 0; i < text.size();) {
    std::size_t end = i + 1;
    if (text[i] == '\\') {
      end = std::min(i + 2, text.size());
    } else if (text[i] == '`') {
      // a code span holds no reference
      end = std::min(text.find_first_not_of('`', i), text.size());
      const std::string_view fence = text.substr(i, end - i);
      for (std::size_t at = end; at < text.size();) {
        const std::size_t from = std::min(text.find('`', at), text.size());
        at = std::min(text.find_first_not_of('`', from), text.size());
        if (at - from == fence.size()) {
          end = at;
          break;
        }
      }
    }
    if (text[i] == '\t') {
      result += "&#9;";
    } else if (text[i] == ' ' && line_start) {
      result += "&#32;";
    } else {
      result += text.substr(i, end - i);
      line_start = text[end - 1] == '\n';
    }
    i = end;
  }
  return result;
}

/// @p text on one line, as a heading or a table cell has to be: a hard break
/// is a space.
std::string one_line(std::string text) {
  for (std::size_t at = text.find("\\\n"); at != std::string::npos;
       at = text.find("\\\n", at)) {
    text.replace(at, 2, " ");
  }
  std::ranges::replace(text, '\n', ' ');
  return text;
}

/// Whether the save keeps text between blocks @p before and @p after of
/// @p source: text in it that no block of it holds.
bool parted(const ElementRegistry &registry, const std::string_view source,
            const ElementIdentifier before, const ElementIdentifier after) {
  const ElementRegistry::Source *from = registry.source(before);
  const ElementRegistry::Source *to = registry.source(after);
  if (from == nullptr || to == nullptr || from->end > to->begin) {
    return false;
  }
  std::vector<ElementRegistry::Source> blocks;
  for (ElementIdentifier id = 1; id <= registry.size(); ++id) {
    if (const ElementRegistry::Source *block = registry.source(id);
        block != nullptr && block->begin >= from->end &&
        block->end <= to->begin) {
      blocks.push_back(*block);
    }
  }
  std::ranges::sort(blocks, {}, &ElementRegistry::Source::begin);
  const auto text = [&](const std::size_t begin, const std::size_t end) {
    return source.substr(begin, end - begin).find_first_not_of(" \t\r\n") !=
           std::string_view::npos;
  };
  std::size_t at = from->end;
  for (const ElementRegistry::Source &block : blocks) {
    if (text(at, block.begin)) {
      return true;
    }
    at = std::max(at, block.end);
  }
  return text(at, to->begin);
}

/// The list's marker, or another where the list right before it has the
/// same one, as markdown would read the two as one list.
char mark_of(const ElementRegistry &registry, const std::string_view source,
             const ElementIdentifier id) {
  const ElementRegistry::List &list = registry.list_element_at(id);
  const ElementIdentifier previous =
      registry.element_at(id).previous_sibling_id;
  if (previous == null_element_id ||
      registry.element_at(previous).type != ElementType::list ||
      registry.list_element_at(previous).type != list.type ||
      mark_of(registry, source, previous) != list.mark ||
      parted(registry, source, previous, id)) {
    return list.mark;
  }
  switch (list.mark) {
  case '.':
    return ')';
  case ')':
    return '.';
  case '-':
    return '*';
  default:
    return '-';
  }
}

class Writer final {
public:
  Writer(const ElementRegistry &registry, const StyleRegistry &style_registry,
         const std::string_view source)
      : m_registry{&registry}, m_style_registry{&style_registry},
        m_source{source} {}

  [[nodiscard]] Lines block(const ElementIdentifier id) const {
    const auto &element = m_registry->element_at(id);
    switch (element.type) {
    case ElementType::paragraph:
      return paragraph(id);
    case ElementType::group:
      return m_registry->code_block_element(id) != nullptr ? code_block(id)
                                                           : quote(id);
    case ElementType::list:
      return list(id);
    case ElementType::table:
      return table(id);
    default:
      return {};
    }
  }

private:
  const ElementRegistry *m_registry{nullptr};
  const StyleRegistry *m_style_registry{nullptr};
  std::string_view m_source;
  /// Whether the text written is a link's.
  bool m_in_link{false};

  /// This writer, for the text of a link.
  [[nodiscard]] Writer in_link() const {
    Writer result = *this;
    result.m_in_link = true;
    return result;
  }

  [[nodiscard]] ElementIdentifier
  first_child(const ElementIdentifier id) const {
    return m_registry->element_at(id).first_child_id;
  }
  [[nodiscard]] ElementIdentifier next(const ElementIdentifier id) const {
    return m_registry->element_at(id).next_sibling_id;
  }

  [[nodiscard]] Lines paragraph(const ElementIdentifier id) const {
    const std::optional<std::uint32_t> level = m_style_registry->heading_level(
        m_registry->element_text_style_index(id));
    if (level) {
      // the bold the parser adds to a heading is the heading's own
      std::string text = one_line(inline_text(id, true, false));
      text.resize(text.find_last_not_of(" \t") + 1);
      // trailing `#` after a space would read as the closing sequence
      if (const std::size_t last = text.find_last_not_of('#');
          text.ends_with('#') &&
          (last == std::string::npos || is_space(text[last]))) {
        text.insert(text.size() - 1, 1, '\\');
      }
      std::string result(*level, '#');
      if (!text.empty()) {
        result += ' ' + keep_spaces(text);
      }
      return {result};
    }
    // a break at the end of a paragraph is no break in markdown
    std::string text = inline_text(id, false, true);
    while (text.ends_with("\\\n")) {
      text.resize(text.size() - 2);
    }
    return split_lines(keep_spaces(text));
  }

  [[nodiscard]] Lines code_block(const ElementIdentifier id) const {
    const std::string &info = m_registry->code_block_element(id)->info;
    // the info string after backticks holds none
    const char character = info.contains('`') ? '~' : '`';
    Lines content;
    std::size_t fence = 3;
    for (ElementIdentifier line = first_child(id); line != null_element_id;
         line = next(line)) {
      for (std::string &text : split_lines(plain_text(line))) {
        fence = std::max(fence, longest_run(text, character) + 1);
        content.push_back(std::move(text));
      }
    }
    const std::string marker(fence, character);
    Lines result{marker + info};
    result.insert(result.end(), content.begin(), content.end());
    result.push_back(marker);
    return result;
  }

  [[nodiscard]] Lines quote(const ElementIdentifier id) const {
    Lines result;
    for (ElementIdentifier child = first_child(id); child != null_element_id;
         child = next(child)) {
      if (!result.empty()) {
        result.emplace_back(">");
      }
      for (const std::string &line : block(child)) {
        result.push_back(line.empty() ? ">" : "> " + line);
      }
    }
    return result;
  }

  [[nodiscard]] bool is_text(const ElementIdentifier id) const {
    return m_registry->element_at(id).type == ElementType::paragraph &&
           !m_style_registry
                ->heading_level(m_registry->element_text_style_index(id))
                .has_value();
  }

  [[nodiscard]] bool is_quote(const ElementIdentifier id) const {
    return m_registry->element_at(id).type == ElementType::group &&
           m_registry->code_block_element(id) == nullptr;
  }

  /// Whether text right below @p id would read as more of it: of the paragraph
  /// it ends with, whatever holds that, or as a row of a table.
  [[nodiscard]] bool takes_text(const ElementIdentifier id) const {
    const auto &element = m_registry->element_at(id);
    if (is_quote(id) || element.type == ElementType::list ||
        element.type == ElementType::list_item) {
      return element.last_child_id != null_element_id &&
             takes_text(element.last_child_id);
    }
    return is_text(id) || element.type == ElementType::table;
  }

  /// Whether @p after, right below @p before, would read as more of it.
  [[nodiscard]] bool runs_together(const ElementIdentifier before,
                                   const ElementIdentifier after) const {
    if (is_quote(after)) {
      return is_quote(before);
    }
    if (m_registry->element_at(after).type != ElementType::list) {
      // md4c reads any line below a table as a row, a heading too
      return m_registry->element_at(before).type == ElementType::table ||
             ((is_text(after) ||
               m_registry->element_at(after).type == ElementType::table) &&
              takes_text(before));
    }
    if (!is_text(before)) {
      return false;
    }
    // a list no line of a paragraph can open
    const ElementRegistry::List &list = m_registry->list_element_at(after);
    const ElementIdentifier item = first_child(after);
    if ((list.type == ListType::ordered && list.start != 1) ||
        item == null_element_id || first_child(item) == null_element_id) {
      return true;
    }
    // an empty quote writes no line
    const Lines lines = block(first_child(item));
    return lines.empty() || lines.front().empty();
  }

  [[nodiscard]] Lines list(const ElementIdentifier id) const {
    const ElementRegistry::List &list = m_registry->list_element_at(id);
    // paragraphs side by side in an item are only apart in a loose list
    bool tight = list.tight;
    for (ElementIdentifier item = first_child(id); item != null_element_id;
         item = next(item)) {
      for (ElementIdentifier child = first_child(item);
           child != null_element_id && next(child) != null_element_id;
           child = next(child)) {
        tight = tight && !runs_together(child, next(child));
      }
    }
    Lines result;
    std::uint32_t number = list.start;
    for (ElementIdentifier item = first_child(id); item != null_element_id;
         item = next(item), ++number) {
      if (!result.empty() && !tight) {
        result.emplace_back();
      }
      std::string marker =
          list.type == ListType::ordered
              ? std::to_string(number) + mark_of(*m_registry, m_source, id)
              : std::string(1, mark_of(*m_registry, m_source, id));
      const std::string indent(marker.size() + 1, ' ');
      if (const std::optional<bool> checked =
              m_registry->list_item_element_at(item).checked;
          checked.has_value() &&
          (first_child(item) == null_element_id ||
           m_registry->element_at(first_child(item)).type ==
               ElementType::paragraph)) {
        marker += *checked ? " [x]" : " [ ]";
      }
      Lines content;
      for (ElementIdentifier child = first_child(item);
           child != null_element_id; child = next(child)) {
        if (!content.empty() && !tight) {
          content.emplace_back();
        }
        const Lines lines = block(child);
        content.insert(content.end(), lines.begin(), lines.end());
      }
      if (content.empty()) {
        result.push_back(marker);
        continue;
      }
      result.push_back(marker + ' ' + content.front());
      for (std::size_t i = 1; i < content.size(); ++i) {
        result.push_back(content[i].empty() ? "" : indent + content[i]);
      }
    }
    return result;
  }

  [[nodiscard]] Lines table(const ElementIdentifier id) const {
    Lines result;
    for (ElementIdentifier row = first_child(id); row != null_element_id;
         row = next(row)) {
      const bool head = result.empty();
      std::string line = "|";
      std::string rule = "|";
      for (ElementIdentifier cell = first_child(row); cell != null_element_id;
           cell = next(cell)) {
        std::string text;
        for (ElementIdentifier child = first_child(cell);
             child != null_element_id; child = next(child)) {
          text += (text.empty() ? "" : " ") + inline_text(child, head, false);
        }
        line += ' ' + keep_spaces(one_line(text)) + " |";
        const std::optional<HorizontalAlign> align =
            m_registry->table_cell_element_at(cell).horizontal_align;
        rule += align == HorizontalAlign::center  ? " :---: |"
                : align == HorizontalAlign::right ? " ---: |"
                : align == HorizontalAlign::left  ? " :--- |"
                                                  : " --- |";
      }
      result.push_back(line);
      if (head) {
        result.push_back(rule);
      }
    }
    return result;
  }

  [[nodiscard]] static Lines split_lines(const std::string_view text) {
    Lines result;
    std::size_t begin = 0;
    while (true) {
      const std::size_t newline = text.find('\n', begin);
      result.emplace_back(text.substr(begin, newline - begin));
      if (newline == std::string_view::npos) {
        return result;
      }
      begin = newline + 1;
    }
  }

  /// The text under @p id, as it is: what a code block or span holds.
  [[nodiscard]] std::string plain_text(const ElementIdentifier id) const {
    const auto &element = m_registry->element_at(id);
    if (element.type == ElementType::text) {
      return m_registry->text_element_at(id).text;
    }
    if (element.type == ElementType::line_break) {
      return "\n";
    }
    std::string result;
    for (ElementIdentifier child = element.first_child_id;
         child != null_element_id; child = next(child)) {
      result += plain_text(child);
    }
    return result;
  }

  /// The inline content of @p id, a hard break as `\` and a newline. With
  /// @p own_strong, a bold span at its top is the block's own, as a heading's.
  [[nodiscard]] std::string inline_text(const ElementIdentifier id,
                                        const bool own_strong,
                                        const bool line_start) const {
    // a span's delimiters go in once what is beside them is known
    struct Piece final {
      std::string text;
      std::optional<std::uint32_t> style;
      std::string inner;
    };
    std::vector<Piece> pieces;
    std::string result;
    bool at_line_start = line_start;
    for (ElementIdentifier child = first_child(id); child != null_element_id;) {
      // spans of one style side by side are one, or their delimiters would
      // run together
      const auto &element = m_registry->element_at(child);
      if (element.type == ElementType::span) {
        const std::uint32_t style = m_registry->element_text_style_index(child);
        std::string inner;
        ElementIdentifier end = child;
        for (; end != null_element_id &&
               m_registry->element_at(end).type == ElementType::span &&
               m_registry->element_text_style_index(end) == style;
             end = next(end)) {
          inner += style == m_style_registry->monospace_style()
                       ? one_line(plain_text(end))
                       : inline_text(end, false, false);
        }
        if (own_strong && style == m_style_registry->strong_style()) {
          pieces.push_back({inner, std::nullopt, {}});
        } else {
          pieces.push_back(
              {span(style, inner, Flank::edge, Flank::edge), style, inner});
        }
        child = end;
      } else {
        if (element.type == ElementType::text) {
          // runs side by side are one text to the escaping
          std::string text;
          for (; child != null_element_id &&
                 m_registry->element_at(child).type == ElementType::text;
               child = next(child)) {
            text += m_registry->text_element_at(child).text;
          }
          pieces.push_back({escape(text, at_line_start, m_in_link), {}, {}});
        } else {
          pieces.push_back({inline_element(child, at_line_start), {}, {}});
          child = next(child);
        }
      }
      result += pieces.back().text;
      at_line_start = result.empty() ? line_start : result.back() == '\n';
    }

    result.clear();
    for (std::size_t i = 0; i < pieces.size(); ++i) {
      const Piece &piece = pieces[i];
      if (!piece.style.has_value()) {
        // `![` opens an image
        if (piece.text.starts_with('[') && result.ends_with('!') &&
            !escaped_before(result, result.size())) {
          result.insert(result.size() - 1, 1, '\\');
        }
        result += piece.text;
        continue;
      }
      Flank after = Flank::edge;
      for (std::size_t j = i + 1; j < pieces.size(); ++j) {
        if (!pieces[j].text.empty()) {
          after = flank_of(code_point(pieces[j].text, 0).first);
          break;
        }
      }
      const Flank before =
          result.empty()
              ? Flank::edge
              : flank_of(
                    code_point(result, code_point_before(result, result.size()))
                        .first);
      result += span(*piece.style, piece.inner, before, after);
    }
    return result;
  }

  [[nodiscard]] std::string inline_element(const ElementIdentifier id,
                                           const bool line_start) const {
    switch (m_registry->element_at(id).type) {
    case ElementType::text:
      return escape(m_registry->text_element_at(id).text, line_start,
                    m_in_link);
    case ElementType::line_break:
      return "\\\n";
    case ElementType::link:
      return link(id);
    default:
      return inline_text(id, false, line_start);
    }
  }

  /// An autolink as one, since its text in brackets would link again.
  [[nodiscard]] std::string link(const ElementIdentifier id) const {
    // md4c links a url in a link's text again, which markdown cannot write
    if (m_in_link) {
      return inline_text(id, false, false);
    }
    const std::string &href = m_registry->link_element_at(id).href;
    const ElementIdentifier only = first_child(id);
    const bool plain = only != null_element_id &&
                       next(only) == null_element_id &&
                       m_registry->element_at(only).type == ElementType::text &&
                       href.find_first_of(" <>") == std::string::npos;
    std::string text = plain ? plain_text(id) : std::string();
    if (plain &&
        ((text == href && is_absolute_uri(href)) || "mailto:" + text == href)) {
      return "<" + text + ">";
    }
    if (plain && text.starts_with("www.") && "http://" + text == href) {
      return text;
    }
    const std::string inner = in_link().inline_text(id, false, false);
    return "[" + inner + "](" + destination(href) + ")";
  }

  /// @p inner between the delimiters of @p style, with @p before and
  /// @p after beside it. A delimiter goes in past the whitespace and
  /// punctuation at its end where emphasis would not open or close on it
  /// there; with no letter to reach, the span is written without it.
  [[nodiscard]] std::string span(const std::uint32_t style,
                                 const std::string &inner, const Flank before,
                                 const Flank after) const {
    if (style == m_style_registry->monospace_style()) {
      if (inner.empty()) {
        return {};
      }
      const std::string fence(longest_run(inner, '`') + 1, '`');
      const bool pad = inner.front() == '`' || inner.back() == '`' ||
                       (inner.front() == ' ' && inner.back() == ' ' &&
                        inner.find_first_not_of(' ') != std::string::npos);
      return pad ? fence + ' ' + inner + ' ' + fence : fence + inner + fence;
    }
    std::string_view delimiter;
    if (style == m_style_registry->strong_style()) {
      delimiter = "**";
    } else if (style == m_style_registry->emphasis_style()) {
      delimiter = "*";
    } else if (style == m_style_registry->strikethrough_style()) {
      delimiter = "~~";
    }
    // whitespace and line breaks at its ends stay outside
    std::size_t begin_at = 0;
    while (begin_at < inner.size()) {
      if (is_space(inner[begin_at]) || inner[begin_at] == '\n') {
        ++begin_at;
      } else if (inner.substr(begin_at).starts_with("\\\n")) {
        begin_at += 2;
      } else {
        break;
      }
    }
    if (delimiter.empty() || begin_at == inner.size()) {
      return inner;
    }
    std::size_t end = inner.size();
    while (is_space(inner[end - 1]) || inner[end - 1] == '\n') {
      --end;
      // the backslash of a hard break goes with it
      if (inner[end] == '\n' && inner[end - 1] == '\\' &&
          !escaped_before(inner, end)) {
        --end;
      }
    }
    const Flank first = flank_of(code_point(inner, begin_at).first);
    if (first == Flank::space ||
        (first == Flank::punctuation && before == Flank::letter)) {
      while (begin_at < end &&
             flank_of(code_point(inner, begin_at).first) != Flank::letter) {
        const std::size_t length = movable_at(inner, begin_at);
        if (length == 0) {
          return inner;
        }
        begin_at += length;
      }
    }
    const std::size_t last_at = code_point_before(inner, end);
    const Flank last = escaped_before(inner, end)
                           ? Flank::punctuation
                           : flank_of(code_point(inner, last_at).first);
    if (last == Flank::space ||
        (last == Flank::punctuation && after == Flank::letter)) {
      while (end > begin_at) {
        const bool escaped = escaped_before(inner, end);
        const std::size_t at =
            code_point_before(inner, end) - (escaped ? 1 : 0);
        if (!escaped &&
            flank_of(code_point(inner, at).first) == Flank::letter) {
          break;
        }
        if (movable_at(inner, at) != end - at) {
          return inner;
        }
        end = at;
      }
    }
    if (begin_at >= end) {
      return inner;
    }
    return inner.substr(0, begin_at) + std::string(delimiter) +
           inner.substr(begin_at, end - begin_at) + std::string(delimiter) +
           inner.substr(end);
  }
};

/// The start of the line @p position is on.
std::size_t line_begin(const std::string_view text,
                       const std::size_t position) {
  const std::size_t newline =
      position == 0 ? std::string_view::npos : text.rfind('\n', position - 1);
  return newline == std::string_view::npos ? 0 : newline + 1;
}

/// Whether @p text holds a line with nothing but whitespace on it.
bool has_blank_line(const std::string_view text) {
  std::size_t begin = 0;
  while (begin < text.size()) {
    const std::size_t newline = text.find('\n', begin);
    if (newline == std::string_view::npos) {
      return false;
    }
    if (text.substr(begin, newline - begin).find_first_not_of(" \t\r") ==
        std::string_view::npos) {
      return true;
    }
    begin = newline + 1;
  }
  return false;
}

} // namespace

std::string write_block(const ElementRegistry &registry,
                        const StyleRegistry &style_registry,
                        const ElementIdentifier block,
                        const std::string_view source,
                        const std::string_view eol) {
  std::string result;
  for (const std::string &line :
       Writer(registry, style_registry, source).block(block)) {
    result += line;
    result += eol;
  }
  return result;
}

std::string write(const ElementRegistry &registry,
                  const StyleRegistry &style_registry,
                  const ElementIdentifier root, const std::string_view source) {
  const std::string_view eol = source.contains("\r\n") ? "\r\n" : "\n";

  // the blocks the source has, in its order, each with what follows it
  struct Original final {
    ElementIdentifier id{null_element_id};
    ElementRegistry::Source source;
    std::size_t gap_end{0};
  };
  std::vector<Original> originals;
  // a removed block keeps its source too, so it is looked for among them all
  for (ElementIdentifier id = 1; id <= registry.size(); ++id) {
    if (const ElementRegistry::Source *block_source = registry.source(id)) {
      originals.push_back({id, *block_source, 0});
    }
  }
  std::ranges::sort(originals, {}, [](const Original &original) {
    return original.source.begin;
  });
  for (std::size_t i = 0; i < originals.size(); ++i) {
    originals[i].gap_end = i + 1 < originals.size()
                               ? originals[i + 1].source.begin
                               : source.size();
  }
  const auto index_of = [&](const ElementIdentifier id) {
    const auto it = std::ranges::find(originals, id, &Original::id);
    return it == originals.end()
               ? std::nullopt
               : std::optional<std::size_t>(it - originals.begin());
  };
  const auto gap = [&](const std::size_t i) {
    return source.substr(originals[i].source.end,
                         originals[i].gap_end - originals[i].source.end);
  };

  std::string result(source.substr(
      0, originals.empty() ? source.size() : originals.front().source.begin));
  // what lies between the last block put and the next: the gap after it, and
  // what the blocks taken out since had after them, but for blank lines
  std::string between;
  bool any = false;
  bool previous_anew = false;
  std::optional<std::size_t> last;
  const auto take_out = [&](const std::size_t from, const std::size_t to) {
    for (std::size_t i = from; i < to; ++i) {
      // from its first line that is not blank: the gap before it parts it
      const std::string_view taken = gap(i);
      if (const std::size_t text = taken.find_first_not_of(" \t\r\n");
          text != std::string_view::npos) {
        between += taken.substr(line_begin(taken, text));
      }
    }
  };

  for (ElementIdentifier child = registry.element_at(root).first_child_id;
       child != null_element_id;
       child = registry.element_at(child).next_sibling_id) {
    const std::optional<std::size_t> index = index_of(child);
    // a block of the source with no text of its own, an empty heading say, is
    // in the gap before it already
    if (!index.has_value() && registry.is_lossy(child)) {
      continue;
    }
    const bool in_order =
        index.has_value() && (!last.has_value() || *index > *last);
    if (!result.empty() && result.back() != '\n') {
      result += eol;
    }
    if (!in_order) {
      // a block the source does not have here follows the one before it, and
      // what lay after that one waits for the next block it does have
      if (any && !result.ends_with(std::string(eol) + std::string(eol))) {
        result += eol;
      }
      result += write_block(registry, style_registry, child, source, eol);
      any = true;
      previous_anew = true;
      continue;
    }
    take_out(last.has_value() ? *last + 1 : 0, *index);
    // a list the one now before it would run into takes another marker, and
    // an indented block an edit put after a list, which would take it in as
    // it does code, is written unindented
    const ElementIdentifier previous =
        registry.element_at(child).previous_sibling_id;
    const ElementRegistry::Source &kept = originals[*index].source;
    const bool anew =
        registry.is_edited(child) ||
        (registry.element_at(child).type == ElementType::list &&
         mark_of(registry, source, child) !=
             registry.list_element_at(child).mark) ||
        (previous != null_element_id &&
         registry.element_at(previous).type == ElementType::list &&
         (previous_anew || !last.has_value() || *last + 1 != *index ||
          originals[*last].id != previous) &&
         kept.begin < source.size() &&
         (source[kept.begin] == ' ' || source[kept.begin] == '\t') &&
         !parted(registry, source, previous, child));
    // a block written anew does not run into the one before it
    if (any && (anew || previous_anew) && !has_blank_line(between)) {
      between.insert(0, eol);
    }
    result += between;
    if (!result.empty() && result.back() != '\n') {
      result += eol;
    }
    if (anew) {
      result += write_block(registry, style_registry, child, source, eol);
    } else {
      const ElementRegistry::Source &block = originals[*index].source;
      result += source.substr(block.begin, block.end - block.begin);
    }
    between = gap(*index);
    last = index;
    any = true;
    previous_anew = anew;
  }
  take_out(last.has_value() ? *last + 1 : 0, originals.size());
  const bool trailing_text =
      between.find_first_not_of(" \t\r\n") != std::string::npos;
  // blank lines that parted a block from one gone since end nothing
  if ((last.has_value() && *last + 1 == originals.size()) || trailing_text) {
    // nor does text after a block written anew run into it
    if (trailing_text && previous_anew && !has_blank_line(between)) {
      if (!result.empty() && result.back() != '\n') {
        result += eol;
      }
      result += eol;
    }
    result += between;
  }
  return result;
}

} // namespace odr::internal::markdown

#include <odr/internal/markdown/markdown_parser.hpp>

#include <odr/document_element.hpp>
#include <odr/style.hpp>
#include <odr/table_dimension.hpp>

#include <odr/internal/markdown/markdown_element_registry.hpp>
#include <odr/internal/markdown/markdown_style.hpp>
#include <odr/internal/util/number_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <md4c.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace odr::internal::markdown {

namespace {

/// U+FFFD, the replacement CommonMark prescribes for a NULL character.
constexpr std::string_view replacement_character = "�";

/// A numeric character reference, or the five predefined XML entities plus
/// `&nbsp;`. md4c matches anything entity-shaped and exports no lookup table,
/// so everything else stays literal.
std::string resolve_entity(const std::string_view entity) {
  if (entity.size() < 3 || entity.front() != '&' || entity.back() != ';') {
    return std::string(entity);
  }
  const std::string_view name = entity.substr(1, entity.size() - 2);

  if (name.front() == '#') {
    const bool hexadecimal =
        name.size() > 1 && (name[1] == 'x' || name[1] == 'X');
    const std::string_view digits = name.substr(hexadecimal ? 2 : 1);
    const auto code_point = util::number::parse_integer<std::uint32_t>(
        digits, {.base = hexadecimal ? 16 : 10});
    if (!code_point.has_value()) {
      return std::string(entity);
    }
    // an unpaired surrogate or an out-of-range value is not a character
    if (*code_point == 0 || *code_point > 0x10FFFF ||
        (*code_point >= 0xD800 && *code_point <= 0xDFFF)) {
      return std::string(replacement_character);
    }
    std::string result;
    util::string::append_c32(static_cast<char32_t>(*code_point), result);
    return result;
  }

  if (name == "amp") {
    return "&";
  }
  if (name == "lt") {
    return "<";
  }
  if (name == "gt") {
    return ">";
  }
  if (name == "quot") {
    return "\"";
  }
  if (name == "apos") {
    return "'";
  }
  if (name == "nbsp") {
    return " ";
  }
  return std::string(entity);
}

/// The text of an `MD_ATTRIBUTE` — a link href or an image source — with its
/// entity substrings resolved.
std::string attribute_to_string(const MD_ATTRIBUTE &attribute) {
  std::string result;
  if (attribute.text == nullptr) {
    return result;
  }
  for (std::size_t i = 0; attribute.substr_offsets[i] < attribute.size; ++i) {
    const MD_OFFSET begin = attribute.substr_offsets[i];
    const MD_OFFSET end = attribute.substr_offsets[i + 1];
    const std::string_view part(attribute.text + begin, end - begin);

    switch (attribute.substr_types[i]) {
    case MD_TEXT_ENTITY:
      result.append(resolve_entity(part));
      break;
    case MD_TEXT_NULLCHAR:
      result.append(replacement_character);
      break;
    default:
      result.append(part);
      break;
    }
  }
  return result;
}

std::optional<HorizontalAlign> horizontal_align(const MD_ALIGN align) {
  switch (align) {
  case MD_ALIGN_LEFT:
    return HorizontalAlign::left;
  case MD_ALIGN_CENTER:
    return HorizontalAlign::center;
  case MD_ALIGN_RIGHT:
    return HorizontalAlign::right;
  case MD_ALIGN_DEFAULT:
  default:
    return {};
  }
}

/// Where the text of a top-level block is in the source, and whether its
/// first and last text are lines of a fenced code block.
struct Extent final {
  std::size_t first{0};
  std::size_t last{0};
  bool first_fenced{false};
  bool last_fenced{false};
};

/// A line of nothing but the markers of the blocks it opens: quotes, list
/// items, a code fence with its info string, and the empty head of a table
/// with its delimiter row.
bool opens_blocks(std::string_view line) {
  if (line.contains('|') &&
      line.find_first_not_of("|-: \t\r\n") == std::string_view::npos) {
    return true;
  }
  // a thematic break is three or more of one of these, and nothing it opens
  for (const char rule : {'-', '*', '_'}) {
    if (std::ranges::count(line, rule) >= 3 &&
        line.find_first_not_of(std::string{rule, ' ', '\t', '\r', '\n'}) ==
            std::string_view::npos) {
      return false;
    }
  }
  while (!line.empty()) {
    const char c = line.front();
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '>' ||
        c == '-' || c == '+' || c == '*') {
      line.remove_prefix(1);
      continue;
    }
    const std::size_t digits = line.find_first_not_of("0123456789");
    if (digits != 0 && digits != std::string_view::npos &&
        (line[digits] == '.' || line[digits] == ')')) {
      line.remove_prefix(digits + 1);
      continue;
    }
    return line.starts_with("```") || line.starts_with("~~~");
  }
  return true;
}

/// The start of the line @p position is on.
std::size_t line_begin(const std::string_view source,
                       const std::size_t position) {
  if (position == 0) {
    return 0;
  }
  const std::size_t newline = source.rfind('\n', position - 1);
  return newline == std::string_view::npos ? 0 : newline + 1;
}

/// Past the end of the line @p position is on, its newline included.
std::size_t line_end(const std::string_view source,
                     const std::size_t position) {
  const std::size_t newline = source.find('\n', position);
  return newline == std::string_view::npos ? source.size() : newline + 1;
}

/// Where the items or rows that hold no text end, right below a block.
struct TextlessTail final {
  std::size_t end{0};
  /// What follows may be the block's or another's.
  bool ambiguous{false};
};

/// The @ref TextlessTail of a table whose last text ends at @p begin, the start
/// of a line.
TextlessTail table_tail(const std::string_view source,
                        const std::size_t begin) {
  std::size_t end = begin;
  while (end < source.size()) {
    const std::size_t next = line_end(source, end);
    const std::string_view line = source.substr(end, next - end);
    if (!line.contains('|') || !opens_blocks(line)) {
      break;
    }
    end = next;
  }
  return {.end = end};
}

/// Whether @p line, with no text, is an item of a list with @p mark or of one
/// in it, whose content starts at @p column.
bool is_own_item(const std::string_view line, const char mark,
                 const std::size_t column) {
  const std::size_t indent = line.find_first_not_of(" \t");
  if (indent >= column || line.starts_with('\t')) {
    return true;
  }
  const std::size_t at = line.find_first_not_of("0123456789", indent);
  return at != std::string_view::npos && line[at] == mark;
}

/// As @ref table_tail, of a list with @p mark whose items start at @p column.
TextlessTail list_tail(const std::string_view source, const std::size_t begin,
                       const char mark, const std::size_t column) {
  TextlessTail result{.end = begin};
  bool apart = false;
  for (std::size_t at = begin; at < source.size();) {
    const std::size_t next = line_end(source, at);
    const std::string_view line = source.substr(at, next - at);
    at = next;
    if (util::string::trim_view(line).empty()) {
      apart = true;
      continue;
    }
    if (!opens_blocks(line) || line.contains("```") || line.contains("~~~") ||
        line.contains('|') || line.contains('>') ||
        !is_own_item(line, mark, column)) {
      break;
    }
    if (apart) {
      result.ambiguous = true;
      break;
    }
    result.end = next;
  }
  return result;
}

/// As @ref table_tail, of a quote.
TextlessTail quote_tail(const std::string_view source,
                        const std::size_t begin) {
  // how deep a line is quoted, and what it says
  const auto unquote = [](const std::string_view line) {
    const std::size_t at = line.find_first_not_of("> \t\r\n");
    const std::string_view prefix = line.substr(0, at);
    return std::pair(std::ranges::count(prefix, '>'),
                     at == std::string_view::npos
                         ? std::string_view()
                         : util::string::trim_view(line.substr(at)));
  };
  const std::size_t above = line_begin(source, begin - 1);
  const auto [depth, text] = unquote(source.substr(above, begin - above));
  TextlessTail result{.end = begin};
  while (result.end < source.size()) {
    const std::size_t next = line_end(source, result.end);
    const std::string_view line = source.substr(result.end, next - result.end);
    if (!util::string::trim_view(line).starts_with('>')) {
      break;
    }
    const auto [line_depth, rest] = unquote(line);
    // an item beside the last one of a list in the quote
    const bool item =
        (rest == "-" || rest == "+" || rest == "*") && text.starts_with(rest);
    if (line_depth > depth || (!rest.empty() && !item)) {
      // a line of only `>` stays too: it sets the two apart
      return {.end = begin, .ambiguous = true};
    }
    result.end = next;
  }
  return result;
}

/// The source each top-level block takes: whole lines, the fences of a code
/// block it starts or ends with, and a setext underline. A block with no text
/// in the source has none, and is not written anew.
void assign_sources(ElementRegistry &registry,
                    const StyleRegistry &style_registry,
                    const ElementIdentifier root, const std::string_view source,
                    const std::map<ElementIdentifier, Extent> &extents) {
  std::size_t previous_end = 0;
  for (ElementIdentifier child = registry.element_at(root).first_child_id;
       child != null_element_id;
       child = registry.element_at(child).next_sibling_id) {
    const auto it = extents.find(child);
    if (it == extents.end()) {
      registry.set_lossy(child);
      continue;
    }
    const Extent &extent = it->second;
    std::size_t begin = line_begin(source, extent.first);
    std::size_t end = line_end(source, extent.last - 1);
    // the lines above that only open it: a fence, past the empty lines at
    // the start of the code, or an empty first item line
    bool code_start = extent.first_fenced;
    for (std::size_t at = begin; at > previous_end;) {
      const std::size_t above = line_begin(source, at - 1);
      const std::string_view line = source.substr(above, at - above);
      if (line.find_first_not_of(" \t\r\n") == std::string_view::npos) {
        if (!code_start) {
          break;
        }
        at = above;
        continue;
      }
      if (!opens_blocks(line)) {
        break;
      }
      begin = above;
      at = above;
      code_start = false;
    }
    // the lines of a paragraph that hold only the brackets of a link
    if (registry.element_at(child).type == ElementType::paragraph) {
      while (begin > previous_end) {
        const std::size_t above = line_begin(source, begin - 1);
        if (const std::string_view line =
                util::string::trim_view(source.substr(above, begin - above));
            line != "[" && line != "![") {
          break;
        }
        begin = above;
      }
      while (end < source.size() &&
             util::string::trim_view(
                 source.substr(end, line_end(source, end) - end))
                 .starts_with(']')) {
        end = line_end(source, end);
      }
    }
    const bool setext =
        registry.element_at(child).type == ElementType::paragraph &&
        style_registry.heading_level(registry.element_text_style_index(child))
            .has_value() &&
        source[source.find_first_not_of(' ', begin)] != '#';
    if (setext && end < source.size()) {
      end = line_end(source, end);
    }
    // the closing fence, past the empty lines at the end of the code
    for (std::size_t below = end;
         extent.last_fenced && below < source.size();) {
      const std::size_t next = line_end(source, below);
      const std::string_view line = source.substr(below, next - below);
      const std::size_t mark = line.find_first_not_of(" \t>");
      if (mark == std::string_view::npos || line[mark] == '\r' ||
          line[mark] == '\n') {
        below = next;
        continue;
      }
      if (line.substr(mark).starts_with("```") ||
          line.substr(mark).starts_with("~~~")) {
        end = next;
      }
      break;
    }
    std::optional<TextlessTail> tail;
    if (const ElementType type = registry.element_at(child).type;
        type == ElementType::table) {
      tail = table_tail(source, end);
    } else if (type == ElementType::list && !extent.last_fenced) {
      const ElementRegistry::List &list = registry.list_element_at(child);
      const std::size_t column =
          list.type == ListType::ordered
              ? registry.list_item_element_at(
                            registry.element_at(child).last_child_id)
                        .marker.size() +
                    1
              : 2;
      tail = list_tail(source, end, list.mark, column);
    } else if (type == ElementType::group && !extent.last_fenced) {
      tail = quote_tail(source, end);
    }
    if (tail.has_value()) {
      end = tail->end;
      if (tail->ambiguous) {
        registry.set_lossy(child);
      }
    }
    registry.set_source(child, {begin, end});
    previous_end = end;
  }
}

/// md4c's callbacks against one element stack: a block or span that has an
/// element pushes it, and its `leave` pops it again.
class Parser final {
public:
  Parser(ElementRegistry &registry, StyleRegistry &style_registry,
         const std::string_view source)
      : m_registry{&registry}, m_style_registry{&style_registry},
        m_source{source} {}

  [[nodiscard]] ElementIdentifier root() const noexcept { return m_root; }

  [[nodiscard]] const std::map<ElementIdentifier, Extent> &
  extents() const noexcept {
    return m_extents;
  }

  void enter_block(const MD_BLOCKTYPE type, const void *detail) {
    close_implicit_paragraph_();
    const std::size_t depth = m_stack.size();

    switch (type) {
    case MD_BLOCK_DOC: {
      const auto &[element_id, element] =
          m_registry->create_element(ElementType::root);
      m_root = element_id;
      push_(element_id);
    } break;
    case MD_BLOCK_QUOTE: {
      const auto &[element_id, element] =
          m_registry->create_element(ElementType::group);
      push_(element_id);
      ++m_quote_depth;
    } break;
    case MD_BLOCK_UL: {
      const auto *ul = static_cast<const MD_BLOCK_UL_DETAIL *>(detail);
      auto [element_id, element, list] = m_registry->create_list_element();
      list.type = ListType::unordered;
      list.mark = static_cast<char>(ul->mark);
      list.tight = ul->is_tight != 0;
      push_(element_id);
      m_lists.push_back({});
    } break;
    case MD_BLOCK_OL: {
      const auto *ol = static_cast<const MD_BLOCK_OL_DETAIL *>(detail);
      auto [element_id, element, list] = m_registry->create_list_element();
      list.type = ListType::ordered;
      list.mark = static_cast<char>(ol->mark_delimiter);
      list.start = ol->start;
      list.tight = ol->is_tight != 0;
      push_(element_id);
      m_lists.push_back({ListType::ordered, ol->start,
                         static_cast<char>(ol->mark_delimiter)});
    } break;
    case MD_BLOCK_LI: {
      const auto *li = static_cast<const MD_BLOCK_LI_DETAIL *>(detail);
      if (m_lists.empty()) {
        throw std::runtime_error("markdown: list item outside a list");
      }
      ListState &list = m_lists.back();

      auto [element_id, element, item] = m_registry->create_list_item_element();
      if (list.type == ListType::ordered) {
        // the ordinal is the element api's own, independent of the marker
        item.number = list.next_number;
        item.marker = std::to_string(list.next_number) + list.delimiter;
        ++list.next_number;
      } else {
        item.marker = "•";
      }
      if (li->is_task != 0) {
        // The model has no checkbox, so the box replaces the item's marker.
        item.checked = li->task_mark == 'x' || li->task_mark == 'X';
        item.marker = *item.checked ? "☑" : "☐";
      }
      push_(element_id);
    } break;
    case MD_BLOCK_HR:
      lose_(); // nothing in the model
      break;
    case MD_BLOCK_H: {
      const auto *heading = static_cast<const MD_BLOCK_H_DETAIL *>(detail);
      push_paragraph_(m_style_registry->heading_style(heading->level));
      // The renderer takes only font family and size from a paragraph's text
      // style, so the weight has to ride on a span — and only the weight: the
      // heading's `em` size is already the span's font size to be relative to.
      push_span_(m_style_registry->strong_style());
    } break;
    case MD_BLOCK_CODE: {
      const auto *code = static_cast<const MD_BLOCK_CODE_DETAIL *>(detail);
      auto [element_id, element, code_block] =
          m_registry->create_code_block_element();
      code_block.info = attribute_to_string(code->info);
      push_(element_id);
      m_in_code_block = true;
      m_in_fence = code->fence_char != 0;
      m_code.clear();
    } break;
    case MD_BLOCK_HTML:
      m_in_html_block = true;
      lose_();
      break; // dropped, see `AGENTS.md`
    case MD_BLOCK_P:
      push_paragraph_(0);
      break;
    case MD_BLOCK_TABLE: {
      const auto *table_detail =
          static_cast<const MD_BLOCK_TABLE_DETAIL *>(detail);
      auto [element_id, element, table] = m_registry->create_table_element();
      table.dimensions = TableDimensions(table_detail->head_row_count +
                                             table_detail->body_row_count,
                                         table_detail->col_count);
      push_(element_id);

      for (std::size_t i = 0; i < table_detail->col_count; ++i) {
        const auto &[column_id, column] =
            m_registry->create_element(ElementType::table_column);
        m_registry->append_column(element_id, column_id);
      }
    } break;
    case MD_BLOCK_THEAD:
    case MD_BLOCK_TBODY:
      break; // the rows hang off the table itself
    case MD_BLOCK_TR: {
      const auto &[element_id, element] =
          m_registry->create_element(ElementType::table_row);
      push_(element_id);
    } break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD: {
      const auto *cell_detail = static_cast<const MD_BLOCK_TD_DETAIL *>(detail);
      auto [element_id, element, cell] =
          m_registry->create_table_cell_element();
      cell.horizontal_align = horizontal_align(cell_detail->align);
      push_(element_id);
      // A cell holds blocks; md4c hands its content over as inline text.
      push_paragraph_(0);
      if (type == MD_BLOCK_TH) {
        push_span_(m_style_registry->strong_style());
      }
    } break;
    }

    m_block_pushes.push_back(m_stack.size() - depth);
  }

  void leave_block(const MD_BLOCKTYPE type) {
    close_implicit_paragraph_();

    switch (type) {
    case MD_BLOCK_QUOTE:
      --m_quote_depth;
      break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
      m_lists.pop_back();
      break;
    case MD_BLOCK_CODE:
      m_in_code_block = false;
      flush_code_();
      break;
    case MD_BLOCK_HTML:
      m_in_html_block = false;
      break;
    default:
      break;
    }

    if (m_block_pushes.empty()) {
      throw std::runtime_error("markdown: unbalanced md4c callbacks");
    }
    for (std::size_t i = 0; i < m_block_pushes.back(); ++i) {
      pop_();
    }
    m_block_pushes.pop_back();
  }

  void enter_span(const MD_SPANTYPE type, const void *detail) {
    switch (type) {
    case MD_SPAN_EM:
      push_span_(m_style_registry->emphasis_style());
      break;
    case MD_SPAN_STRONG:
      push_span_(m_style_registry->strong_style());
      break;
    case MD_SPAN_DEL:
      push_span_(m_style_registry->strikethrough_style());
      break;
    case MD_SPAN_CODE:
      push_span_(m_style_registry->monospace_style());
      break;
    case MD_SPAN_A: {
      const auto *link_detail = static_cast<const MD_SPAN_A_DETAIL *>(detail);
      if (link_detail->title.size != 0) {
        lose_();
      }
      open_implicit_paragraph_();
      auto [element_id, element, link] = m_registry->create_link_element();
      link.href = attribute_to_string(link_detail->href);
      push_(element_id);
    } break;
    case MD_SPAN_IMG:
      lose_();
      break; // its alt text passes through as text, see `AGENTS.md`
    default:
      break;
    }
  }

  void leave_span(const MD_SPANTYPE type) {
    switch (type) {
    case MD_SPAN_EM:
    case MD_SPAN_STRONG:
    case MD_SPAN_DEL:
    case MD_SPAN_CODE:
    case MD_SPAN_A:
      pop_();
      break;
    default:
      break;
    }
  }

  void text(const MD_TEXTTYPE type, const std::string_view text) {
    extend_(text);
    switch (type) {
    case MD_TEXT_NULLCHAR:
      // md4c reports a NUL out of a verbatim block too, so it goes where that
      // block's own text goes rather than straight into the tree
      if (m_in_code_block) {
        m_code.append(replacement_character);
      } else if (!m_in_html_block) {
        append_text_(replacement_character);
      }
      break;
    case MD_TEXT_BR: {
      open_implicit_paragraph_();
      const auto &[element_id, element] =
          m_registry->create_element(ElementType::line_break);
      m_registry->append_child(current_(), element_id);
      m_open_text = null_element_id;
    } break;
    case MD_TEXT_SOFTBR:
      append_text_(" ");
      break;
    case MD_TEXT_ENTITY:
      append_text_(resolve_entity(text));
      break;
    case MD_TEXT_CODE:
      if (m_in_code_block) {
        // md4c reports a NUL in a verbatim block as `MD_TEXT_NULLCHAR` and then
        // re-sends the byte itself at the head of the next chunk
        for (const char character : text) {
          if (character != '\0') {
            m_code.push_back(character);
          }
        }
      } else {
        // Inline code delivers NUL bytes without a separate NULLCHAR callback.
        std::string_view remaining = text;
        for (auto pos = remaining.find('\0'); pos != std::string_view::npos;
             pos = remaining.find('\0')) {
          append_text_(remaining.substr(0, pos));
          append_text_(replacement_character);
          remaining.remove_prefix(pos + 1);
        }
        append_text_(remaining);
      }
      break;
    case MD_TEXT_HTML:
      lose_();
      break; // dropped, see `AGENTS.md`
    default:
      append_text_(text);
      break;
    }
  }

  /// A callback cannot throw through md4c's C frames, so the exception is
  /// parked here and rethrown once `md_parse` has returned.
  void fail(const std::exception_ptr &error) noexcept { m_error = error; }
  void rethrow() const {
    if (m_error) {
      std::rethrow_exception(m_error);
    }
  }

private:
  struct ListState final {
    ListType type{ListType::unordered};
    std::uint32_t next_number{1};
    char delimiter{'.'};
  };

  ElementRegistry *m_registry{nullptr};
  StyleRegistry *m_style_registry{nullptr};

  ElementIdentifier m_root{null_element_id};
  std::vector<ElementIdentifier> m_stack;
  /// The text element further text is appended to, while one is open.
  ElementIdentifier m_open_text{null_element_id};

  std::vector<ListState> m_lists;
  /// How many elements each open block pushed, so its `leave` pops as many.
  std::vector<std::size_t> m_block_pushes;
  /// A tight list item holds its text with no `MD_BLOCK_P` around it, but the
  /// renderer writes the marker into the item's first paragraph — so open one.
  ElementIdentifier m_implicit_paragraph{null_element_id};

  std::uint32_t m_quote_depth{0};
  /// A code block becomes one paragraph per line, so its text is buffered.
  bool m_in_code_block{false};
  std::string m_code;
  /// So the NUL bytes md4c reports out of a dropped html block go with it.
  bool m_in_html_block{false};
  bool m_in_fence{false};

  std::string_view m_source;
  std::map<ElementIdentifier, Extent> m_extents;

  std::exception_ptr m_error;

  /// md4c bounds nesting nowhere and `html::translate_element` recurses. Same
  /// order as `rtf::State::max_depth`.
  static constexpr std::size_t max_depth = 1024;

  /// The top-level block being parsed; null outside of one.
  [[nodiscard]] ElementIdentifier top_() const {
    return m_stack.size() >= 2 ? m_stack[1] : null_element_id;
  }

  /// The block being parsed holds what the model does not. One at the top
  /// level is not in the model at all, and stays as the source has it.
  void lose_() {
    if (const ElementIdentifier top = top_(); top != null_element_id) {
      m_registry->set_lossy(top);
    }
  }

  /// md4c hands text over as pointers into the source, except for a few
  /// replacements of its own.
  void extend_(const std::string_view text) {
    const ElementIdentifier top = top_();
    if (top == null_element_id || text.empty() ||
        text.data() < m_source.data() ||
        text.data() + text.size() > m_source.data() + m_source.size()) {
      return;
    }
    const auto first = static_cast<std::size_t>(text.data() - m_source.data());
    const std::size_t last = first + text.size();
    const bool fenced = m_in_code_block && m_in_fence;
    const auto [entry, inserted] =
        m_extents.try_emplace(top, Extent{first, last, fenced, fenced});
    if (!inserted && last >= entry->second.last) {
      entry->second.last = last;
      entry->second.last_fenced = fenced;
    }
  }

  [[nodiscard]] ElementIdentifier current_() const {
    if (m_stack.empty()) {
      throw std::runtime_error("markdown: content outside the document block");
    }
    return m_stack.back();
  }

  void push_(const ElementIdentifier element_id) {
    if (m_stack.size() >= max_depth) {
      throw std::runtime_error("markdown: block nesting too deep");
    }
    if (!m_stack.empty()) {
      m_registry->append_child(m_stack.back(), element_id);
    }
    m_stack.push_back(element_id);
    m_open_text = null_element_id;
  }

  void pop_() {
    if (m_stack.empty()) {
      throw std::runtime_error("markdown: unbalanced md4c callbacks");
    }
    m_stack.pop_back();
    m_open_text = null_element_id;
  }

  void push_paragraph_(const std::uint32_t text_style_index) {
    const auto &[element_id, element] =
        m_registry->create_element(ElementType::paragraph);
    if (text_style_index != 0) {
      m_registry->set_element_text_style_index(element_id, text_style_index);
    }
    if (const std::uint32_t paragraph_style_index =
            m_style_registry->quote_style(m_quote_depth);
        paragraph_style_index != 0) {
      m_registry->set_element_paragraph_style_index(element_id,
                                                    paragraph_style_index);
    }
    push_(element_id);
  }

  void push_span_(const std::uint32_t text_style_index) {
    open_implicit_paragraph_();
    const auto &[element_id, element] =
        m_registry->create_element(ElementType::span);
    m_registry->set_element_text_style_index(element_id, text_style_index);
    push_(element_id);
  }

  void open_implicit_paragraph_() {
    if (m_registry->element_at(current_()).type != ElementType::list_item) {
      return;
    }
    push_paragraph_(0);
    m_implicit_paragraph = m_stack.back();
  }

  void close_implicit_paragraph_() {
    if (m_implicit_paragraph == null_element_id || m_stack.empty() ||
        m_stack.back() != m_implicit_paragraph) {
      return;
    }
    pop_();
    m_implicit_paragraph = null_element_id;
  }

  void append_text_(const std::string_view text) {
    if (text.empty()) {
      return;
    }
    open_implicit_paragraph_();
    if (m_open_text == null_element_id) {
      auto [element_id, element, payload] = m_registry->create_text_element();
      m_registry->append_child(current_(), element_id);
      m_open_text = element_id;
      payload.text.append(text);
      return;
    }
    m_registry->text_element_at(m_open_text).text.append(text);
  }

  void flush_code_() {
    // md4c terminates every code line with '\n', the last one included
    if (m_code.ends_with('\n')) {
      m_code.pop_back();
    }

    util::string::split(m_code, "\n", [this](const std::string &line) {
      push_paragraph_(m_style_registry->monospace_style());
      append_text_(line);
      pop_();
    });

    m_code.clear();
  }
};

/// Runs one callback body, parking anything it throws: an exception must not
/// unwind through md4c's C frames.
template <typename Callback> int invoke(void *userdata, Callback &&callback) {
  auto *parser = static_cast<Parser *>(userdata);
  try {
    callback(*parser);
  } catch (...) {
    parser->fail(std::current_exception());
    return 1;
  }
  return 0;
}

} // namespace
} // namespace odr::internal::markdown

namespace odr::internal {

ElementIdentifier markdown::parse_tree(ElementRegistry &registry,
                                       StyleRegistry &style_registry,
                                       const std::string_view text) {
  if (!std::in_range<MD_SIZE>(text.size())) {
    throw std::length_error("markdown: input exceeds md4c's size limit");
  }
  Parser parser(registry, style_registry, text);

  MD_PARSER md_parser{};
  md_parser.flags = MD_DIALECT_GITHUB | MD_FLAG_COLLAPSEWHITESPACE;
  md_parser.enter_block = [](const MD_BLOCKTYPE type, void *detail,
                             void *userdata) {
    return invoke(userdata,
                  [&](Parser &parser) { parser.enter_block(type, detail); });
  };
  md_parser.leave_block = [](const MD_BLOCKTYPE type, void *, void *userdata) {
    return invoke(userdata, [&](Parser &parser) { parser.leave_block(type); });
  };
  md_parser.enter_span = [](const MD_SPANTYPE type, void *detail,
                            void *userdata) {
    return invoke(userdata,
                  [&](Parser &parser) { parser.enter_span(type, detail); });
  };
  md_parser.leave_span = [](const MD_SPANTYPE type, void *, void *userdata) {
    return invoke(userdata, [&](Parser &parser) { parser.leave_span(type); });
  };
  md_parser.text = [](const MD_TEXTTYPE type, const MD_CHAR *text,
                      const MD_SIZE size, void *userdata) {
    return invoke(userdata, [&](Parser &parser) {
      parser.text(type, std::string_view(text, size));
    });
  };

  // `md_parse` dereferences the pointer even for an empty document
  const int result =
      md_parse(text.empty() ? "" : text.data(),
               static_cast<MD_SIZE>(text.size()), &md_parser, &parser);
  parser.rethrow();
  if (result != 0) {
    throw std::runtime_error("markdown: md4c failed to parse the document");
  }

  const ElementIdentifier root = parser.root();
  assign_sources(registry, style_registry, root, text, parser.extents());
  return root;
}

} // namespace odr::internal

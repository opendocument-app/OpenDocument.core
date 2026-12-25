#include <odr/internal/html/html_writer.hpp>

#include <odr/internal/html/common.hpp>
#include <odr/internal/html/style_registry.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace odr::internal::html {

namespace {

template <class... Ts> struct overloaded : Ts... {
  using Ts::operator()...;
};
template <class... Ts> overloaded(Ts...) -> overloaded<Ts...>;

bool is_empty(const HtmlWritable &writable) {
  return std::visit(
      overloaded{
          [](const char *str) { return std::strcmp(str, "") == 0; },
          [](const std::string &str) { return str.empty(); },
          [](const HtmlWriteCallback &) { return false; },
      },
      writable);
}

void write_writable(std::ostream &out, const HtmlWritable &writable) {
  std::visit(overloaded{
                 [&out](const char *str) { out << str; },
                 [&out](const std::string &str) { out << str; },
                 [&out](const HtmlWriteCallback &clb) { clb(out); },
             },
             writable);
}

void write_key_value(std::ostream &out, const HtmlWritable &key,
                     const HtmlWritable &value) {
  out << " ";
  write_writable(out, key);
  out << "=\"";
  write_writable(out, value);
  out << "\"";
}

void write_attributes(std::ostream &out, const HtmlAttributes &attributes) {
  std::visit(overloaded{
                 [&out](const HtmlAttributesVector &vector) {
                   for (const auto &[key, value] : vector) {
                     write_key_value(out, key, value);
                   }
                 },
                 [&out](const HtmlAttributeCallback &callback) {
                   callback([&out](const HtmlWritable &key,
                                   const HtmlWritable &value) {
                     write_key_value(out, key, value);
                   });
                 },
             },
             attributes);
}

void write_element_options(std::ostream &out,
                           const HtmlElementOptions &options) {
  const bool has_clazz = options.clazz.has_value() && !is_empty(*options.clazz);
  if (has_clazz || options.style_class.has_value()) {
    out << " class=\"";
    if (has_clazz) {
      write_writable(out, *options.clazz);
    }
    if (options.style_class.has_value()) {
      if (has_clazz) {
        out << " ";
      }
      out << *options.style_class;
    }
    out << "\"";
  }
  if (options.style.has_value() && !is_empty(*options.style)) {
    out << " style=\"";
    write_writable(out, *options.style);
    out << "\"";
  }
  if (options.attributes.has_value()) {
    write_attributes(out, *options.attributes);
  }
  if (options.extra.has_value() && !is_empty(*options.extra)) {
    out << " ";
    write_writable(out, *options.extra);
  }
}

} // namespace

HtmlElementOptions &HtmlElementOptions::set_inline(const bool is_inline) {
  inline_element = is_inline;
  return *this;
}

HtmlElementOptions &
HtmlElementOptions::set_close_type(const HtmlCloseType _close_type) {
  close_type = _close_type;
  return *this;
}

HtmlElementOptions &
HtmlElementOptions::set_attributes(std::optional<HtmlAttributes> _attributes) {
  attributes = std::move(_attributes);
  return *this;
}

HtmlElementOptions &
HtmlElementOptions::set_style(std::optional<HtmlWritable> _style) {
  style = std::move(_style);
  return *this;
}

HtmlElementOptions &HtmlElementOptions::set_style(std::string _style,
                                                  StyleRegistry *registry) {
  if (registry != nullptr) {
    if (const std::string &name = registry->intern("c", _style);
        !name.empty()) {
      style_class = name;
      return *this;
    }
  }
  if (!_style.empty()) {
    style = std::move(_style);
  }
  return *this;
}

HtmlElementOptions &
HtmlElementOptions::set_class(std::optional<HtmlWritable> _class) {
  clazz = std::move(_class);
  return *this;
}

HtmlElementOptions &
HtmlElementOptions::set_extra(std::optional<HtmlWritable> _extra) {
  extra = std::move(_extra);
  return *this;
}

std::string scope_rules(const std::string_view css,
                        const std::string_view suffix) {
  static constexpr std::string_view root = ".odr-document";
  std::string result;
  result.reserve(css.size());
  for (std::size_t i = 0; i < css.size(); ++i) {
    if (css[i] != '.') {
      result += css[i];
      continue;
    }
    if (css.substr(i).starts_with(root)) {
      result += root;
      result += suffix;
      i += root.size() - 1;
      continue;
    }
    // not `.5`, and not a second class of a selector
    if (i + 1 < css.size() && util::string::is_ascii_letter(css[i + 1]) &&
        (i == 0 || std::string_view("{},\n").contains(css[i - 1]))) {
      result += root;
      result += suffix;
      result += ' ';
    }
    result += '.';
  }
  return result;
}

HtmlWriter::HtmlWriter(std::ostream &out, const bool format, std::string indent,
                       const std::uint32_t current_indent)
    : m_out{&out}, m_format{format}, m_indent(std::move(indent)),
      m_current_indent{current_indent} {}

HtmlWriter::HtmlWriter(std::ostream &out, const HtmlConfig &config)
    : HtmlWriter{
          out, config.format_html,
          util::string::repeat(config.html_indent_string, config.html_indent)} {
  m_fragment = config.fragment;
  m_suffix = config.name_suffix;
}

void HtmlWriter::write_begin(const HtmlElementOptions &options) {
  if (m_fragment) {
    out() << R"(<div class="odr-fragment")";
  } else {
    out() << "<!DOCTYPE html>\n";
    out() << R"(<html class="odr-root")";
  }
  write_element_options(out(), options);
  out() << ">";
}

void HtmlWriter::write_end() {
  write_new_line();

  out() << (m_fragment ? "</div>" : "</html>");
}

void HtmlWriter::write_header_begin() {
  if (m_fragment) {
    // first, for the rules of the view to override; what a page would inherit
    // from the browser, and not from its host
    write_new_line();
    out() << "<style>.odr-fragment:not([dir]){direction:ltr}.odr-document"
          << m_suffix
          << "{color-scheme:light;color:initial;font:initial;"
             "letter-spacing:initial;word-spacing:initial;"
             "text-align:initial;text-align-last:initial;text-indent:initial;"
             "text-transform:initial;text-shadow:initial;"
             "white-space:initial;text-wrap:initial;word-break:initial;"
             "overflow-wrap:initial;line-break:initial;hyphens:initial;"
             "tab-size:initial;list-style:initial;quotes:initial;"
             "border-collapse:initial;border-spacing:initial;"
             "writing-mode:initial;text-orientation:initial;"
             "text-rendering:initial;orphans:initial;widows:initial;"
             "-webkit-text-fill-color:initial;"
             "-webkit-text-stroke:initial}</style>";
    return;
  }
  write_new_line();
  ++m_current_indent;

  out() << "<head>";
}

void HtmlWriter::write_header_end() {
  if (m_fragment) {
    return;
  }
  --m_current_indent;
  write_new_line();

  out() << "</head>";
}

void HtmlWriter::write_header_title(const std::string &title) {
  if (m_fragment) {
    return;
  }
  write_new_line();

  out() << "<title>" << title << "</title>";
}

void HtmlWriter::write_header_meta(const std::string &name,
                                   const std::string &content) {
  if (m_fragment) {
    return;
  }
  write_new_line();

  out() << R"(<meta name=")";
  out() << name;
  out() << R"(" content=")";
  out() << content;
  out() << R"("/>)";
}

void HtmlWriter::write_header_viewport(const std::string &viewport) {
  write_header_meta("viewport", viewport);
}

void HtmlWriter::write_header_charset(const std::string &charset) {
  if (m_fragment) {
    return;
  }
  write_new_line();

  out() << "<meta charset=\"";
  out() << charset;
  out() << "\"/>";
}

void HtmlWriter::write_header_style(const std::string &href,
                                    const std::string_view media) {
  write_new_line();

  out() << R"(<link rel="stylesheet" href=")";
  out() << href;
  out() << "\"";
  if (!media.empty()) {
    out() << R"( media=")" << media << "\"";
  }
  out() << "/>";
}

void HtmlWriter::write_header_style_begin(const std::string_view media) {
  write_new_line();
  ++m_current_indent;

  out() << "<style";
  if (!media.empty()) {
    out() << R"( media=")" << media << "\"";
  }
  out() << ">";
  m_in_rules = m_fragment;
}

void HtmlWriter::write_header_style_end() {
  if (m_in_rules) {
    m_in_rules = false;
    out() << scope_rules(std::move(m_rules).str(), m_suffix);
    m_rules = {};
  }
  --m_current_indent;
  write_new_line();

  out() << "</style>";
}

void HtmlWriter::write_script(const std::string &src) {
  write_new_line();

  out() << R"(<script type="text/javascript" src=")" << src << "\"></script>";
}

void HtmlWriter::write_script_begin() {
  write_new_line();
  ++m_current_indent;

  out() << "<script>";
}

void HtmlWriter::write_script_end() {
  --m_current_indent;
  write_new_line();

  out() << "</script>";
}

void HtmlWriter::write_body_begin(const std::string &clazz,
                                  HtmlElementOptions options) {
  std::string classes = "odr-document";
  if (m_fragment && !m_suffix.empty()) {
    classes += " odr-document" + m_suffix;
  }
  if (!clazz.empty()) {
    classes += " " + clazz;
  }
  options.set_class(std::move(classes));

  write_new_line();
  ++m_current_indent;

  out() << (m_fragment ? "<div" : "<body");
  write_element_options(out(), options);
  out() << ">";
}

void HtmlWriter::write_body_end() {
  --m_current_indent;
  write_new_line();

  out() << (m_fragment ? "</div>" : "</body>");
}

void HtmlWriter::write_element_begin(const std::string &name,
                                     const HtmlElementOptions &options) {
  write_new_line();
  if (options.close_type == HtmlCloseType::standard) {
    ++m_current_indent;
    m_stack.push_back({name, options.inline_element});
  }

  out() << "<" << name;
  write_element_options(out(), options);
  if (options.close_type == HtmlCloseType::trailing) {
    out() << "/>";
  } else {
    out() << ">";
  }
}

void HtmlWriter::write_element_end(const std::string &name) {
  --m_current_indent;
  write_new_line();

  if (m_stack.empty()) {
    throw std::logic_error("stack is empty");
  }
  if (m_stack.back().name != name) {
    throw std::invalid_argument("names do not match");
  }
  m_stack.pop_back();

  out() << "</" << name << ">";
}

bool HtmlWriter::is_inline_mode() const {
  return std::ranges::any_of(m_stack, [](const StackElement &element) {
    return element.inline_element;
  });
}

void HtmlWriter::write_new_line() {
  if (!m_format) {
    return;
  }
  if (is_inline_mode()) {
    return;
  }

  out() << '\n';
  for (std::uint32_t i = 0; i < m_current_indent; ++i) {
    out() << m_indent;
  }
}

void HtmlWriter::write_raw(const HtmlWritable &writable, const bool new_line) {
  if (new_line) {
    write_new_line();
  }

  write_writable(out(), writable);
}

std::ostream &HtmlWriter::out() { return m_in_rules ? m_rules : *m_out; }

} // namespace odr::internal::html

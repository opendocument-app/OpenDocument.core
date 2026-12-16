#include <odr/internal/pdf/pdf_file_parser.hpp>

#include <odr/internal/pdf/pdf_file_object.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace odr::internal::pdf {

namespace {

std::uint64_t stream_size(std::istream &in) {
  const std::streampos position = in.tellg();
  if (position == std::streampos(-1)) {
    throw std::runtime_error("cannot determine PDF stream position");
  }
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  in.seekg(position);
  if (!in || size < 0) {
    throw std::runtime_error("cannot determine PDF stream size");
  }
  return static_cast<std::uint64_t>(size);
}

// `line` is `keyword`, or starts with it and whitespace: some writers put what
// follows `xref` or `startxref` on the same line
bool is_keyword_line(const std::string_view line,
                     const std::string_view keyword) {
  return line.starts_with(keyword) &&
         (line.size() == keyword.size() ||
          ObjectParser::is_whitespace(line[keyword.size()]));
}

} // namespace

FileParser::FileParser(std::istream &in, const Logger &logger)
    : m_parser(in, logger), m_logger{logger} {}

std::istream &FileParser::in() { return m_parser.in(); }

std::streambuf &FileParser::sb() { return m_parser.sb(); }

ObjectParser &FileParser::parser() { return m_parser; }

IndirectObject FileParser::read_indirect_object() {
  IndirectObject result;

  result.reference.id = checked_file_index(m_parser.read_unsigned_integer());
  m_parser.skip_whitespace_and_comments();
  result.reference.generation = static_cast<std::uint16_t>(
      checked_file_index(m_parser.read_unsigned_integer(), 65535));
  m_parser.skip_whitespace_and_comments();
  // `obj` is not necessarily followed by a newline; some producers keep the
  // object on the same line
  m_parser.expect_characters("obj");
  // A comment is white space in the gaps around the body (7.2.4).
  m_parser.skip_whitespace_and_comments();

  result.object = m_parser.read_object();
  m_parser.skip_whitespace_and_comments();
  // an indirect object whose body is itself a reference (`5 0 obj 12 0 R
  // endobj`): the body is followed by `endobj`/`stream`, so a digit here can
  // only be the generation of an `n g R`
  // or the next object's number, where this one is an integer with no `endobj`
  if (const std::streamoff position = in().tellg();
      result.object.is_integer() && m_parser.peek_unsigned_integer() &&
      take_object_end_()) {
    in().clear();
    in().seekg(position);
  } else {
    m_parser.promote_indirect_reference(result.object);
  }

  // TXT2PDF omits `endobj` before the next `n g obj`; qpdf and Ghostscript
  // accept it
  if (m_parser.peek_unsigned_integer()) {
    ODR_WARNING(m_logger,
                "pdf: object " << result.reference << " has no endobj");
    return result;
  }

  // a token, not a line: some producers start the next keyword on the same
  // line (`endobj xref`)
  const std::streamoff next_position = in().tellg();
  const std::string next = m_parser.read_keyword();

  // the cross-reference section after a last object without `endobj`
  if (next == "xref" || next == "trailer" || next == "startxref") {
    ODR_WARNING(m_logger,
                "pdf: object " << result.reference << " has no endobj");
    in().clear();
    in().seekg(next_position);
    return result;
  }
  if (next == "endobj") {
    m_parser.skip_whitespace();
    return result;
  }
  if (next == "stream") {
    // the payload starts after the line ending, which may carry trailing
    // whitespace before it (`stream \r\n`)
    m_parser.skip_line();
    result.has_stream = true;
    result.stream_position =
        checked_file_index(static_cast<std::streamoff>(in().tellg()));

    m_parser.skip_whitespace();
    return result;
  }

  throw std::runtime_error("expected stream");
}

Trailer FileParser::read_trailer() {
  m_parser.expect_characters("trailer");
  m_parser.skip_whitespace_and_comments();

  Trailer result;

  result.dictionary = m_parser.read_dictionary();
  result.size = checked_file_index(result.dictionary["Size"].as_integer());

  m_parser.skip_line();
  m_parser.skip_whitespace();

  return result;
}

Xref FileParser::read_xref() {
  m_parser.expect_characters("xref");
  if (!ObjectParser::is_whitespace(m_parser.getc())) {
    throw std::runtime_error("expected xref");
  }
  m_parser.skip_whitespace();

  Xref result;

  while (true) {
    if (!m_parser.peek_number()) {
      m_parser.skip_whitespace();
      return result;
    }

    const std::uint32_t first_id = checked_file_index(m_parser.read_integer());
    m_parser.skip_whitespace();
    const std::uint32_t entry_count =
        checked_file_index(m_parser.read_integer());
    if (entry_count != 0) {
      (void)checked_file_index(static_cast<std::uint64_t>(first_id) +
                               entry_count - 1);
    }
    m_parser.skip_line();

    for (std::uint32_t i = 0; i < entry_count; ++i) {
      const std::uint32_t field1 =
          checked_file_index(m_parser.read_unsigned_integer());
      m_parser.skip_whitespace();
      const std::uint32_t field2 =
          checked_file_index(m_parser.read_unsigned_integer());
      m_parser.skip_whitespace();
      const std::string line = m_parser.read_line();
      const auto flag =
          util::string::trim_view(line, &ObjectParser::is_whitespace);
      if (flag != "n" && flag != "f") {
        throw std::runtime_error("invalid PDF cross-reference entry flag");
      }
      const bool in_use = flag == "n";
      // the free-list head is written `65536 f` by some producers; a free
      // entry's generation is never read back as a reference
      const auto generation = static_cast<std::uint16_t>(
          in_use ? checked_file_index(field2, 65535)
                 : std::min<std::uint32_t>(field2, 65535));

      const Xref::Entry entry =
          in_use ? Xref::Entry(Xref::UsedEntry{field1})
                 : Xref::Entry(Xref::FreeEntry{field1, generation});
      result.table.emplace(ObjectReference(first_id + i, generation), entry);
    }
  }
}

StartXref FileParser::read_start_xref() {
  m_parser.expect_characters("startxref");
  if (!ObjectParser::is_whitespace(m_parser.getc())) {
    throw std::runtime_error("expected startxref");
  }
  m_parser.skip_whitespace();

  StartXref result;

  result.start = checked_file_index(m_parser.read_unsigned_integer());
  m_parser.skip_line();
  m_parser.skip_whitespace();

  return result;
}

bool FileParser::take_object_end_() {
  // a payload can hold `endstream` many times, so each look ahead is bounded
  constexpr std::size_t max_ahead = 256;
  const std::streamoff before = in().tellg();
  m_parser.skip_whitespace();
  in().clear();
  const std::streamoff start = in().tellg();
  const std::string ahead = util::stream::read(in(), max_ahead);
  in().clear();
  in().seekg(before);

  std::size_t at = 0;
  const auto skip_white_space = [&] {
    // a comment is white space (7.2.4)
    for (bool comment = false; at < ahead.size(); ++at) {
      const char c = ahead[at];
      if (comment) {
        comment = c != '\n' && c != '\r';
      } else if (c == '%') {
        comment = true;
      } else if (!ObjectParser::is_whitespace(c)) {
        return;
      }
    }
  };
  const auto read_word = [&] {
    skip_white_space();
    const std::size_t begin = at;
    while (at < ahead.size() && !ObjectParser::is_whitespace(ahead[at]) &&
           !ObjectParser::is_delimiter(ahead[at])) {
      ++at;
    }
    return std::string_view(ahead).substr(begin, at - begin);
  };
  const auto is_number = [](const std::string_view word) {
    return !word.empty() &&
           word.find_first_not_of("0123456789") == std::string_view::npos;
  };

  const std::string_view word = read_word();
  if (word.empty() && at == ahead.size()) {
    return ahead.size() < max_ahead;
  }
  if (constexpr std::string_view end_obj = "endobj";
      word.starts_with(end_obj)) {
    in().seekg(start +
               static_cast<std::streamoff>(at - word.size() + end_obj.size()));
    m_parser.skip_whitespace();
    return true;
  }
  // some producers leave `endobj` out; the next object or section tells
  return word == "xref" || word == "trailer" || word == "startxref" ||
         (is_number(word) && is_number(read_word()) &&
          read_word().starts_with("obj"));
}

std::string FileParser::read_stream(const std::uint32_t size) {
  constexpr std::string_view end_stream = "endstream";

  const std::streamoff start = in().tellg();
  if (const std::uint64_t remaining = stream_size(in()) - start;
      std::uint64_t{size} + end_stream.size() > remaining) {
    ODR_WARNING(m_logger,
                "pdf: stream /Length " << size << " runs past the file");
    return read_stream();
  }

  std::string result = util::stream::read(in(), size);

  // The EOL before `endstream` is recommended but not counted in the stream
  // length, and some producers omit it entirely (7.3.8.1) — so skip optional
  // whitespace rather than assuming a whole line precedes the keyword.
  m_parser.skip_whitespace();
  const std::streamoff keyword_start = in().tellg();
  const std::string keyword = util::stream::read(in(), end_stream.size());
  if (keyword != end_stream) {
    // `endstrea`: a writer that drops the last letter, which pdf.js accepts
    // where the length lands on it
    const std::string_view truncated =
        end_stream.substr(0, end_stream.size() - 1);
    if (!keyword.starts_with(truncated) ||
        (keyword.size() != truncated.size() &&
         !ObjectParser::is_whitespace(keyword.back()))) {
      ODR_WARNING(m_logger, "pdf: stream /Length "
                                << size << " does not end at endstream");
      in().clear();
      in().seekg(start);
      return read_stream();
    }
    ODR_WARNING(m_logger, "pdf: stream ends at " << truncated);
    in().clear();
    in().seekg(keyword_start + static_cast<std::streamoff>(truncated.size()));
  }
  if (!take_object_end_()) {
    ODR_WARNING(m_logger, "pdf: no endobj after endstream");
  }
  return result;
}

std::string FileParser::read_stream() {
  // Length unknown (recovery path), so scan for the terminator (7.3.8.1). The
  // object has to end there: a bare `endstream` also occurs inside binary
  // payload, and stopping there would truncate the stream.
  static const std::string end_stream = "endstream";

  std::string result;
  while (true) {
    result.push_back(m_parser.bumpc());
    if (!util::string::ends_with(result, end_stream)) {
      continue;
    }

    if (!take_object_end_()) {
      continue;
    }

    // Drop the `endstream` keyword and the single EOL that delimits it from the
    // data (7.3.8.1) — one CRLF / LF / CR.
    result.erase(result.size() - end_stream.size());
    if (!result.empty() && result.back() == '\n') {
      result.pop_back();
    }
    if (!result.empty() && result.back() == '\r') {
      result.pop_back();
    }
    return result;
  }
}

ObjectStream FileParser::read_object_stream(const std::uint32_t n,
                                            const std::uint32_t first) {
  const std::uint64_t size = stream_size(in());
  if (first > size || n > first / 3) {
    throw std::runtime_error("invalid PDF object stream header bounds");
  }
  std::vector<std::pair<std::uint32_t, std::uint32_t>> offsets;
  offsets.reserve(n);
  {
    for (std::uint32_t i = 0; i < n; ++i) {
      parser().skip_whitespace_and_comments();
      const std::uint32_t id =
          checked_file_index(parser().read_unsigned_integer());
      parser().skip_whitespace_and_comments();
      const std::uint64_t offset = parser().read_unsigned_integer();
      if (offset >= size - first) {
        throw std::runtime_error("PDF object stream offset out of bounds");
      }
      offsets.emplace_back(id, checked_file_index(first + offset));
    }
  }

  if (checked_file_index(static_cast<std::streamoff>(in().tellg())) > first) {
    throw std::runtime_error("PDF object stream header overlaps its payload");
  }
  ObjectStream members;
  members.reserve(n);
  for (const auto &[id, position] : offsets) {
    in().clear();
    in().seekg(position);
    parser().skip_whitespace_and_comments();
    members.push_back({id, parser().read_object()});
  }

  return members;
}

void FileParser::read_header() {
  if (!m_parser.read_line().starts_with("%PDF-")) {
    throw std::runtime_error("illegal header");
  }
  m_parser.skip_whitespace_and_comments();
}

Entry FileParser::read_entry() {
  const std::uint32_t position =
      checked_file_index(static_cast<std::streamoff>(in().tellg()));
  const std::string entry_header = m_parser.read_line();
  in().clear();
  in().seekg(position);

  if (m_parser.peek_number()) {
    return {read_indirect_object(), position};
  }
  if (is_keyword_line(entry_header, "xref")) {
    return {read_xref(), position};
  }
  if (entry_header == "trailer") {
    return {read_trailer(), position};
  }
  if (is_keyword_line(entry_header, "startxref")) {
    return {read_start_xref(), position};
  }
  if (entry_header.starts_with("%PDF-")) {
    read_header();
    return {Header{}, position};
  }
  if (entry_header == "%%EOF") {
    m_parser.skip_line();
    return {Eof{}, position};
  }

  throw std::runtime_error("unknown entry");
}

void FileParser::seek_start_xref(const std::uint32_t margin) {
  in().clear();
  in().seekg(0, std::ios::end);
  const std::streamoff size = in().tellg();
  if (size < 0) {
    throw std::runtime_error("cannot seek PDF trailer");
  }
  const std::streamoff start = std::max(std::streamoff{0}, size - margin);
  in().seekg(start > 0 ? start - 1 : start, std::ios::beg);
  if (start > 0) {
    const char previous = m_parser.bumpc();
    if (previous != '\r' && previous != '\n') {
      m_parser.skip_line();
    }
  }

  std::optional<std::streampos> last;
  while (in().good()) {
    const std::streampos position = in().tellg();
    if (is_keyword_line(m_parser.read_line(), "startxref")) {
      last = position;
    }
  }
  if (!last.has_value() || in().bad()) {
    throw std::runtime_error("missing PDF startxref");
  }
  in().clear();
  in().seekg(*last);
}

Xref FileParser::read_xref_stream_table(
    const std::array<std::uint32_t, 3> &field_widths,
    const std::vector<std::pair<std::uint32_t, std::uint32_t>> &subsections) {
  std::uint32_t entry_size = 0;
  for (const auto width : field_widths) {
    if (width > sizeof(std::uint64_t)) {
      throw std::runtime_error(
          "PDF cross-reference field width exceeds storage");
    }
    entry_size += width;
  }
  const auto position = static_cast<std::streamoff>(in().tellg());
  const std::uint64_t size = stream_size(in());
  if (position < 0 || static_cast<std::uint64_t>(position) > size) {
    throw std::runtime_error("invalid PDF cross-reference stream position");
  }
  std::uint64_t remaining = size - static_cast<std::uint64_t>(position);
  for (const auto &[first_id, count] : subsections) {
    if (count == 0) {
      continue;
    }
    (void)checked_file_index(static_cast<std::uint64_t>(first_id) + count - 1);
    if (entry_size == 0 || count > remaining / entry_size) {
      throw std::runtime_error(
          "PDF cross-reference subsection exceeds its stream");
    }
    remaining -= static_cast<std::uint64_t>(count) * entry_size;
  }

  /// Cross-reference types; unknown values resolve to null (ISO
  /// 32000-1 7.5.8.3).
  enum class XrefStreamType : std::uint64_t {
    free = 0,
    uncompressed = 1,
    compressed = 2,
  };

  const auto read_field = [&](const std::uint32_t width,
                              const std::uint64_t default_value) {
    if (width == 0) {
      return default_value;
    }
    std::uint64_t value = 0;
    for (std::uint32_t i = 0; i < width; ++i) {
      const auto c = parser().bumpc();
      value = (value << 8) | static_cast<std::uint8_t>(c);
    }
    return value;
  };

  Xref result;

  for (const auto &[first_id, count] : subsections) {
    for (std::uint32_t i = 0; i < count; ++i) {
      const auto type = static_cast<XrefStreamType>(
          read_field(field_widths[0],
                     static_cast<std::uint64_t>(XrefStreamType::uncompressed)));
      const std::uint64_t second = read_field(field_widths[1], 0);
      const std::uint64_t third = read_field(field_widths[2], 0);
      const std::uint32_t id = first_id + i;

      switch (type) {
      case XrefStreamType::free:
        result.table.emplace(
            ObjectReference(id, static_cast<std::uint16_t>(
                                    checked_file_index(third, 65535))),
            Xref::FreeEntry{checked_file_index(second),
                            checked_file_index(third)});
        break;
      case XrefStreamType::uncompressed:
        result.table.emplace(
            ObjectReference(id, static_cast<std::uint16_t>(
                                    checked_file_index(third, 65535))),
            Xref::UsedEntry{checked_file_index(second)});
        break;
      case XrefStreamType::compressed:
        result.table.emplace(ObjectReference(id, 0),
                             Xref::CompressedEntry{checked_file_index(second),
                                                   checked_file_index(third)});
        break;
      }
    }
  }

  return result;
}

namespace {

/// Trim leading and trailing PDF whitespace from `line`, returning the offset
/// of the first non-whitespace byte (so the caller can map back to a file
/// position) and a view of the trimmed content.
std::pair<std::size_t, std::string_view> trim_line(const std::string &line) {
  const std::string_view content =
      util::string::trim_view(line, &ObjectParser::is_whitespace);
  // `content` is a subrange of `line`, so the leading offset is the distance
  // between their data pointers.
  return {static_cast<std::size_t>(content.data() - line.data()), content};
}

/// A token of digits only; a line in the scan may start with `123.4` or binary.
std::optional<std::uint64_t> read_digits(ObjectParser &parser) {
  if (!parser.peek_unsigned_integer()) {
    return std::nullopt;
  }
  const std::string token = parser.read_keyword();
  std::uint64_t value = 0;
  const auto [end, error] =
      std::from_chars(token.data(), token.data() + token.size(), value);
  if (error != std::errc() || end != token.data() + token.size()) {
    return std::nullopt;
  }
  return value;
}

/// Recognize an `n g obj` object header at the start of `content` (already
/// trimmed). The dictionary/value may follow on the same line (`12 0 obj<<`),
/// so only the leading `id gen obj` token is required.
std::optional<ObjectReference>
match_object_start(const std::string_view content) {
  util::stream::ViewStream stream(content);
  ObjectParser parser(stream);

  const std::optional<std::uint64_t> id = read_digits(parser);
  if (!id.has_value() || !parser.peek_whitespace()) {
    return std::nullopt;
  }
  parser.skip_whitespace();
  const std::optional<std::uint64_t> gen = read_digits(parser);
  if (!gen.has_value() || !parser.peek_whitespace()) {
    return std::nullopt;
  }
  parser.skip_whitespace();

  // the `obj` keyword must follow; guard against identifiers like `object`
  // that merely start with `obj`
  const std::string rest = parser.read_line();
  const std::string_view tail(rest);
  if (!tail.starts_with("obj")) {
    return std::nullopt;
  }
  if (tail.size() > 3 &&
      (std::isalnum(static_cast<std::uint8_t>(tail[3])) || tail[3] == '.')) {
    return std::nullopt;
  }
  if (!std::in_range<std::uint32_t>(*id) ||
      !std::in_range<std::uint16_t>(*gen)) {
    return std::nullopt;
  }
  return ObjectReference(static_cast<std::uint32_t>(*id),
                         static_cast<std::uint16_t>(*gen));
}

/// True if the trimmed `content` ends with the `stream` keyword on a word
/// boundary — covering a compact `N G obj<<...>>stream` line as well as a bare
/// one. The boundary check rejects `endstream`.
bool opens_stream_body(const std::string_view content) {
  constexpr std::string_view keyword = "stream";
  if (!content.ends_with(keyword)) {
    return false;
  }
  const std::size_t begin = content.size() - keyword.size();
  return begin == 0 ||
         !std::isalnum(static_cast<std::uint8_t>(content[begin - 1]));
}

} // namespace

std::pair<Xref, Dictionary> FileParser::recover_xref() {
  ObjectParser &p = parser();
  std::istream &stream = in();
  stream.clear();
  stream.seekg(0, std::ios::end);
  const auto size =
      checked_file_index(static_cast<std::streamoff>(stream.tellg()));

  Xref xref;
  Dictionary trailer;

  stream.seekg(0);
  while (true) {
    stream.clear(); // drop any eofbit set by the previous read_line
    const std::int64_t tell = stream.tellg();
    if (tell < 0 || static_cast<std::uint32_t>(tell) >= size) {
      break;
    }
    const auto position = checked_file_index(tell);

    const std::string line = p.read_line();
    const auto [lead, content] = trim_line(line);

    if (const std::optional<ObjectReference> ref = match_object_start(content);
        ref.has_value()) {
      // the last definition of an id wins, whatever its generation
      const auto previous = xref.table.lower_bound(ObjectReference(ref->id, 0));
      if (previous != xref.table.end() && previous->first.id == ref->id) {
        xref.table.erase(previous);
      }
      xref.table[*ref] = Xref::Entry(Xref::UsedEntry{
          checked_file_index(static_cast<std::uint64_t>(position) + lead)});
      // A compact object may inline its dictionary and the `stream` token on
      // this same line; fall through to skip the body below. Otherwise the
      // header is fully consumed and we advance to the next line.
      if (!opens_stream_body(content)) {
        continue;
      }
    }

    if (opens_stream_body(content)) {
      // Skip the stream body so its (possibly object-shaped) bytes are not
      // mis-scanned. The length is unknown here, so scan past `endstream`.
      stream.clear();
      // `endstrea` ends one too, see `read_stream`
      p.skip_past("endstrea");
      continue;
    }

    if (content.starts_with("trailer")) {
      const std::int64_t after = stream.tellg(); // start of the next line
      try {
        stream.clear();
        stream.seekg(static_cast<std::int64_t>(position + lead) +
                     7); // "trailer"
        p.skip_whitespace();
        for (const Dictionary dict = p.read_dictionary();
             const auto &[key, value] : dict) {
          trailer[key] = value; // last trailer wins per key
        }
      } catch (const std::exception &) { // NOLINT(bugprone-empty-catch)
        // ignore a malformed trailer and keep scanning
      }
      stream.clear();
      if (after >= 0) {
        stream.seekg(after);
      }
      continue;
    }
  }

  return {std::move(xref), std::move(trailer)};
}

} // namespace odr::internal::pdf

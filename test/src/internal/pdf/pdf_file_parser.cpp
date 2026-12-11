#include <odr/internal/common/file.hpp>
#include <odr/internal/deflate/deflate_util.hpp>
#include <odr/internal/pdf/pdf_file_object.hpp>
#include <odr/internal/pdf/pdf_file_parser.hpp>

#include <test_util.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace odr::internal;
using namespace odr::internal::pdf;
using namespace odr::test;

// A linear walk from the header to eof: every indirect object comes out, the
// trailer names the catalog, and the FlateDecode streams inflate.
TEST(FileParser, reads_every_entry_linearly) {
  const auto file = std::make_shared<DiskFile>(
      TestData::test_file_path("odr-public/pdf/style-various-1.pdf"));

  const auto in = file->stream();
  FileParser parser(*in);

  parser.read_header();

  std::size_t objects = 0;
  std::size_t inflated_streams = 0;
  Dictionary trailer;
  while (true) {
    Entry entry = parser.read_entry();

    if (entry.is_eof()) {
      break;
    }
    if (entry.is_trailer()) {
      trailer = entry.as_trailer().dictionary;
    }
    if (!entry.is_object()) {
      continue;
    }

    ++objects;
    const IndirectObject &object = entry.as_object();
    if (!object.has_stream) {
      continue;
    }

    // reading the stream is what advances the parser past the object
    const std::string stream = parser.read_stream();
    const Dictionary &dictionary = object.object.as_dictionary();
    if (dictionary.has_key("Filter") &&
        dictionary["Filter"].as_string() == "FlateDecode") {
      EXPECT_FALSE(odr::internal::deflate::inflate(
                       stream, odr::internal::deflate::Format::zlib)
                       .data.empty());
      ++inflated_streams;
    }
  }

  EXPECT_GT(objects, 0u);
  EXPECT_GT(inflated_streams, 0u);
  EXPECT_TRUE(trailer.has_key("Root"));
}

TEST(FileParser, walks_the_xref_chain_to_the_catalog) {
  const auto file = std::make_shared<DiskFile>(
      TestData::test_file_path("odr-public/pdf/style-various-1.pdf"));

  const auto in = file->stream();
  FileParser parser(*in);

  parser.read_header();
  parser.seek_start_xref();
  auto [start] = parser.read_start_xref();
  parser.in().seekg(start);

  Dictionary trailer;
  Xref xref;

  while (true) {
    Entry entry = parser.read_entry();

    if (entry.is_eof()) {
      break;
    }
    if (entry.is_trailer()) {
      trailer = entry.as_trailer().dictionary;
    }
    if (entry.is_xref()) {
      xref = entry.as_xref();
    }
  }

  EXPECT_FALSE(xref.table.empty());
  for (const auto &[ref, entry] : xref.table) {
    if (ref.id == 0) {
      EXPECT_TRUE(entry.is_free());
    } else {
      ASSERT_TRUE(entry.is_used());
      EXPECT_GT(entry.as_used().position, 0);
    }
  }

  ASSERT_TRUE(trailer.has_key("Root"));

  const ObjectReference root_ref = trailer["Root"].as_reference();
  const std::uint32_t root_pos = xref.table.at(root_ref).as_used().position;
  parser.in().seekg(root_pos);
  IndirectObject root = parser.read_indirect_object();
  EXPECT_EQ(root.reference.id, root_ref.id);
  EXPECT_EQ(root.reference.generation, root_ref.generation);
  const ObjectReference root_pages_ref =
      root.object.as_dictionary()["Pages"].as_reference();
  EXPECT_TRUE(xref.table.contains(root_pages_ref));
}

// An indirect object whose body is itself an indirect reference (`5 0 obj
// 12 0 R endobj`). The body's `12` is the object number and `0 R` completes
// the reference rather than terminating the object.
TEST(IndirectObject, reference_body) {
  std::istringstream in("5 0 obj 12 0 R endobj");
  FileParser parser(in);

  const IndirectObject object = parser.read_indirect_object();
  EXPECT_EQ(object.reference.id, 5u);
  EXPECT_EQ(object.reference.generation, 0u);
  ASSERT_TRUE(object.object.is_reference());
  EXPECT_EQ(object.object.as_reference().id, 12u);
  EXPECT_EQ(object.object.as_reference().generation, 0u);
}

// A comment is white space in the gaps around an object's body (7.2.4).
TEST(IndirectObject, comment_around_body) {
  std::istringstream in("5 0 obj\n% the catalog\n<< /Type /Catalog >>\n"
                        "% and done\nendobj");
  FileParser parser(in);

  const IndirectObject object = parser.read_indirect_object();
  EXPECT_EQ(object.reference.id, 5u);
  ASSERT_TRUE(object.object.is_dictionary());
  EXPECT_EQ(object.object.as_dictionary()["Type"].as_name(), "Catalog");
}

// A producer that starts the cross-reference section on the `endobj` line.
TEST(IndirectObject, keyword_shares_line) {
  std::istringstream in("5 0 obj\n<< /Type /Page >>\nendobj xref\n");
  FileParser parser(in);

  const IndirectObject object = parser.read_indirect_object();
  EXPECT_EQ(object.reference.id, 5u);
  EXPECT_FALSE(object.has_stream);
  EXPECT_EQ(parser.parser().read_line(), "xref");
}

// TXT2PDF writes no `endobj` after a font dictionary; the next object starts
// right after the body.
TEST(IndirectObject, missing_endobj) {
  std::istringstream in("9 0 obj\r\n<< /Type /Font >>\r\n"
                        "10 0 obj\r\n<< /Type /Page >>\r\nendobj\r\n");
  FileParser parser(in);

  const IndirectObject font = parser.read_indirect_object();
  EXPECT_EQ(font.reference.id, 9u);
  EXPECT_FALSE(font.has_stream);
  EXPECT_EQ(font.object.as_dictionary()["Type"].as_name(), "Font");

  const IndirectObject page = parser.read_indirect_object();
  EXPECT_EQ(page.reference.id, 10u);
  EXPECT_EQ(page.object.as_dictionary()["Type"].as_name(), "Page");
}

// The last object may lack `endobj` before the cross-reference section.
TEST(IndirectObject, missing_endobj_before_xref) {
  for (const std::string keyword : {"xref", "trailer", "startxref"}) {
    std::istringstream in("10 0 obj\n<< /Type /Font >>\n" + keyword + "\n");
    FileParser parser(in);
    const IndirectObject font = parser.read_indirect_object();
    EXPECT_EQ(font.object.as_dictionary()["Type"].as_name(), "Font");
    const std::string rest{std::istreambuf_iterator<char>(in), {}};
    EXPECT_EQ(rest, keyword + "\n") << keyword;
  }
}

// The payload starts after the `stream` line, whitespace before its EOL
// included.
TEST(IndirectObject, stream_keyword_trailing_whitespace) {
  std::istringstream in("5 0 obj\n<< /Length 2 >>\nstream \r\n\n\nendstream");
  FileParser parser(in);

  const IndirectObject object = parser.read_indirect_object();
  ASSERT_TRUE(object.has_stream);
  EXPECT_EQ(object.stream_position, 33);
}

// read_stream with a known /Length reads exactly that many bytes, then the
// `endstream` and `endobj` keywords.
TEST(ReadStream, known_length) {
  std::istringstream in("hello worldendstream endobj");
  FileParser parser(in);
  EXPECT_EQ(parser.read_stream(11), "hello world");
}

// A comment between `endstream` and `endobj` is white space (7.2.4).
TEST(ReadStream, comment_before_endobj) {
  std::istringstream in("hello\nendstream\n%  %\nendobj");
  FileParser parser(in);
  EXPECT_EQ(parser.read_stream(5), "hello");
}

// `endstrea` where the length lands is the end of the stream, as pdf.js reads
// it; elsewhere it is no keyword.
TEST(ReadStream, endstream_missing_its_last_letter) {
  for (const std::string tail : {"endstrea\rendobj", "endstrea endobj"}) {
    std::istringstream in("hello\r" + tail);
    FileParser parser(in);
    EXPECT_EQ(parser.read_stream(5), "hello") << tail;
  }
  std::istringstream in("hello endstreax\nendstream endobj");
  FileParser parser(in);
  EXPECT_EQ(parser.read_stream(5), "hello endstreax");
}

// A `/Length` that does not land on `endstream` falls back to the scan: too
// short (Canon), too long, zero, and past the end of the file.
TEST(ReadStream, wrong_length_scans_to_endstream) {
  for (const std::uint32_t length : {5u, 13u, 0u, 1000u}) {
    std::istringstream in("hello world\nendstream\nendobj");
    FileParser parser(in);
    EXPECT_EQ(parser.read_stream(length), "hello world") << length;
  }
}

// read_stream without a length scans forward to `endstream`, keeping the raw
// bytes before it (binary data and all) and dropping only the single EOL that
// delimits the keyword (7.3.8.1).
TEST(ReadStream, scans_to_endstream) {
  {
    std::istringstream in("hello world\nendstream\nendobj");
    FileParser parser(in);
    EXPECT_EQ(parser.read_stream(), "hello world");
  }
  {
    // a CRLF delimiter is stripped whole, not left as a stray CR
    std::istringstream in("data\r\nendstream\r\nendobj");
    FileParser parser(in);
    EXPECT_EQ(parser.read_stream(), "data");
  }
  {
    // binary content, including NUL bytes, is preserved verbatim (a line-based
    // scan would mangle it)
    const std::string data("a\000b c\nendstream\nendobj", 22);
    std::istringstream in(data);
    FileParser parser(in);
    EXPECT_EQ(parser.read_stream(), std::string("a\000b c", 5));
  }
  {
    // an `endstream` occurring inside the payload (not followed by `endobj`) is
    // not a false terminator — the scan continues to the real `endstream
    // endobj`
    std::istringstream in("a endstream b\nendstream\nendobj");
    FileParser parser(in);
    EXPECT_EQ(parser.read_stream(), "a endstream b");
  }
}

TEST(XrefStreamTable, used_and_compressed_entries) {
  // W [1 2 1]: type, two-byte big-endian offset, generation
  const std::string data("\x01\x0e\x8a\x00"
                         "\x02\x00\x02\x05",
                         8);
  std::istringstream in(data);

  const Xref xref = FileParser(in).read_xref_stream_table({1, 2, 1}, {{23, 2}});

  ASSERT_EQ(xref.table.size(), 2);

  const Xref::Entry &used = xref.table.at(ObjectReference(23, 0));
  ASSERT_TRUE(used.is_used());
  EXPECT_EQ(used.as_used().position, 0x0e8a);

  // type 2 entries always have generation 0
  const Xref::Entry &compressed = xref.table.at(ObjectReference(24, 0));
  ASSERT_TRUE(compressed.is_compressed());
  EXPECT_EQ(compressed.as_compressed().stream_id, 2);
  EXPECT_EQ(compressed.as_compressed().index, 5);
}

TEST(XrefStreamTable, free_entry) {
  const std::string data("\x00\x00\x07\x03", 4);
  std::istringstream in(data);

  const Xref xref = FileParser(in).read_xref_stream_table({1, 2, 1}, {{4, 1}});

  const Xref::Entry &entry = xref.table.at(ObjectReference(4, 3));
  ASSERT_TRUE(entry.is_free());
  EXPECT_EQ(entry.as_free().next_free_id, 7);
  EXPECT_EQ(entry.as_free().next_generation, 3);
}

TEST(XrefStreamTable, type_field_width_zero_defaults_to_used) {
  const std::string data("\x0e\x8a\x00", 3);
  std::istringstream in(data);

  const Xref xref = FileParser(in).read_xref_stream_table({0, 2, 1}, {{7, 1}});

  const Xref::Entry &entry = xref.table.at(ObjectReference(7, 0));
  ASSERT_TRUE(entry.is_used());
  EXPECT_EQ(entry.as_used().position, 0x0e8a);
}

TEST(XrefStreamTable, generation_field_width_zero_defaults_to_zero) {
  const std::string data("\x01\x00\x42", 3);
  std::istringstream in(data);

  const Xref xref = FileParser(in).read_xref_stream_table({1, 2, 0}, {{7, 1}});

  const Xref::Entry &entry = xref.table.at(ObjectReference(7, 0));
  ASSERT_TRUE(entry.is_used());
  EXPECT_EQ(entry.as_used().position, 0x42);
}

TEST(XrefStreamTable, big_endian_wide_fields) {
  const std::string data("\x01\x00\x01\x02\x03\x00\x05", 7);
  std::istringstream in(data);

  const Xref xref = FileParser(in).read_xref_stream_table({1, 4, 2}, {{1, 1}});

  const Xref::Entry &entry = xref.table.at(ObjectReference(1, 5));
  ASSERT_TRUE(entry.is_used());
  EXPECT_EQ(entry.as_used().position, 0x00010203);
}

TEST(XrefStreamTable, multiple_subsections) {
  const std::string data("\x01\x00\x10\x00"
                         "\x01\x00\x20\x00"
                         "\x01\x00\x30\x00",
                         12);
  std::istringstream in(data);

  const Xref xref =
      FileParser(in).read_xref_stream_table({1, 2, 1}, {{3, 1}, {10, 2}});

  ASSERT_EQ(xref.table.size(), 3);
  EXPECT_EQ(xref.table.at(ObjectReference(3, 0)).as_used().position, 0x10);
  EXPECT_EQ(xref.table.at(ObjectReference(10, 0)).as_used().position, 0x20);
  EXPECT_EQ(xref.table.at(ObjectReference(11, 0)).as_used().position, 0x30);
}

TEST(XrefStreamTable, unknown_entry_type_is_absent) {
  const std::string data("\x03\x00\x10\x00", 4);
  std::istringstream in(data);

  const Xref xref = FileParser(in).read_xref_stream_table({1, 2, 1}, {{1, 1}});

  EXPECT_TRUE(xref.table.empty());
}

TEST(XrefStreamTable, exhausted_data_throws) {
  const std::string data("\x01\x0e", 2);
  std::istringstream in(data);

  EXPECT_THROW((void)FileParser(in).read_xref_stream_table({1, 2, 1}, {{1, 1}}),
               std::runtime_error);
}

TEST(ObjectStream, parse_members) {
  // two members: object 11 (a dictionary) at relative offset 0, object 12
  // (an array) at relative offset 9; /First is 10 (the header length)
  const std::string data = "11 0 12 9\n<</A 1>> [1 2 3]";

  std::istringstream in(data);
  const std::vector<ObjectStreamMember> members =
      FileParser(in).read_object_stream(2, 10);

  ASSERT_EQ(members.size(), 2);
  EXPECT_EQ(members[0].id, 11);
  EXPECT_EQ(members[1].id, 12);

  ASSERT_TRUE(members[0].object.is_dictionary());
  EXPECT_EQ(members[0].object.as_dictionary()["A"].as_integer(), 1);

  ASSERT_TRUE(members[1].object.is_array());
  ASSERT_EQ(members[1].object.as_array().size(), 3);
  EXPECT_EQ(members[1].object.as_array()[2].as_integer(), 3);
}

TEST(FileParser, headers_preserve_objects_without_a_binary_comment) {
  for (const std::string comments :
       {"", "%binary marker\n", "%first\n%second\n"}) {
    std::istringstream in("%PDF-1.7\n" + comments +
                          "1 0 obj 42 endobj 2 0 obj\n13\nendobj\n%%EOF");
    FileParser parser(in);
    ASSERT_TRUE(parser.read_entry().is_header());
    for (const auto &[id, value] : {std::pair{Integer{1}, Integer{42}},
                                    std::pair{Integer{2}, Integer{13}}}) {
      const Entry entry = parser.read_entry();
      ASSERT_TRUE(entry.is_object());
      EXPECT_EQ(entry.as_object().reference.id, id);
      EXPECT_EQ(entry.as_object().object.as_integer(), value);
    }
    EXPECT_TRUE(parser.read_entry().is_eof());
    EXPECT_TRUE(in.eof());
  }
}

TEST(FileParser, selects_the_last_startxref_after_eof) {
  for (const std::string &padding : {std::string{}, std::string(100, ' ')}) {
    for (const auto state :
         {std::ios::goodbit, std::ios::eofbit | std::ios::failbit}) {
      std::istringstream in("startxref\n1\n%%EOF\nstartxref\n2\n%%EOF\n" +
                            padding);
      FileParser parser(in);
      in.setstate(state);
      parser.seek_start_xref();
      EXPECT_EQ(parser.read_start_xref().start, 2u);
    }
  }
}

TEST(FileParser, trailer_search_does_not_match_a_partial_line) {
  const std::string tail = "startxref\n2\n%%EOF\n";
  std::istringstream in("not-" + tail);
  EXPECT_THROW(
      FileParser(in).seek_start_xref(static_cast<std::uint32_t>(tail.size())),
      std::runtime_error);
}

TEST(FileParser, rejects_out_of_range_classic_xref_fields) {
  for (const std::string source :
       {"xref\n-1 0\n", "xref\n0 4294967296\n",
        "xref\n1 1\n4294967296 00000 n\n", "xref\n1 1\n0000000000 65536 n\n",
        "xref\n1 1\n0000000000 00000 q\n",
        "xref\n4294967295 2\n0000000000 00000 f\n0000000000 00000 f\n"}) {
    std::istringstream in(source);
    EXPECT_THROW((void)FileParser(in).read_xref(), std::runtime_error)
        << source;
  }
  std::istringstream start("startxref\n4294967296\n");
  EXPECT_THROW((void)FileParser(start).read_start_xref(), std::runtime_error);
  std::istringstream trailer("trailer\n<< /Size -1 >>\n");
  EXPECT_THROW((void)FileParser(trailer).read_trailer(), std::runtime_error);
}

// A free entry's generation past 65535 is clamped: SafeDocs and PDFBox files
// write the free-list head as `65536 f`.
TEST(FileParser, clamps_the_generation_of_a_free_xref_entry) {
  std::istringstream in("xref\n0 2\n0000000000 65536 f\n"
                        "0000000015 00000 n\ntrailer\n");
  const Xref xref = FileParser(in).read_xref();
  EXPECT_TRUE(xref.table.contains(ObjectReference(0, 65535)));
  EXPECT_TRUE(xref.table.contains(ObjectReference(1, 0)));
}

// What follows `xref` or `startxref` may share its line.
TEST(FileParser, keywords_that_share_their_line) {
  std::istringstream in("xref 0 2 \r0000000000 65535 f\r\n"
                        "0000000016 00000 n\r\ntrailer\n");
  const Xref xref = FileParser(in).read_xref();
  ASSERT_EQ(xref.table.size(), 2);
  EXPECT_EQ(xref.table.at(ObjectReference(1, 0)).as_used().position, 16);

  std::istringstream glued("xref0 1\n0000000000 65535 f\n");
  EXPECT_THROW((void)FileParser(glued).read_xref(), std::runtime_error);

  std::istringstream tail("%PDF-1.4\ntrailer\n<< >>\nstartxref 755790 %%EOF\r"
                          "{\"junk\":null}");
  FileParser parser(tail);
  parser.seek_start_xref();
  EXPECT_EQ(parser.read_start_xref().start, 755790);
}

TEST(XrefStreamTable, rejects_unrepresentable_fields_and_subsections) {
  struct Case {
    std::array<std::uint32_t, 3> widths;
    std::string bytes;
    std::uint32_t first;
    std::uint32_t count;
  };
  const std::array cases{Case{{0, 9, 0}, std::string(9, '\0'), 1, 1},
                         Case{{0, 0, 0}, "", 1, 2},
                         Case{{1, 0, 0}, std::string(2, '\1'), UINT32_MAX, 2},
                         Case{{0, 8, 0}, std::string(8, '\xff'), 1, 1},
                         Case{{0, 0, 4}, std::string("\0\1\0\0", 4), 1, 1}};
  for (const auto &[widths, bytes, first, count] : cases) {
    std::istringstream in(bytes);
    EXPECT_THROW(
        (void)FileParser(in).read_xref_stream_table(widths, {{first, count}}),
        std::runtime_error);
  }
}

TEST(ObjectStream, rejects_wrapped_member_offsets) {
  const std::string header = "7 4294967296 ";
  std::istringstream in(header + "42");
  EXPECT_THROW((void)FileParser(in).read_object_stream(
                   1, static_cast<std::uint32_t>(header.size())),
               std::runtime_error);
}

TEST(ObjectStream, validates_header_and_payload_bounds) {
  for (const auto &[count, first] :
       {std::pair{UINT32_MAX, std::uint32_t{4}},
        std::pair{std::uint32_t{1}, UINT32_MAX},
        std::pair{std::uint32_t{1}, std::uint32_t{3}}}) {
    std::istringstream in("7 00 42");
    EXPECT_THROW((void)FileParser(in).read_object_stream(count, first),
                 std::runtime_error);
  }
}

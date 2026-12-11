#include <odr/internal/pdf/pdf_object_parser.hpp>

#include <locale_util.hpp>

#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#include <gtest/gtest.h>

using namespace odr::internal::pdf;

namespace {
std::string read_hex_string(const std::string &input) {
  std::istringstream in(input);
  ObjectParser parser(in);
  return std::get<HexString>(parser.read_string()).string;
}

std::string read_standard_string(const std::string &input) {
  std::istringstream in(input);
  ObjectParser parser(in);
  return std::get<StandardString>(parser.read_string()).string;
}

Real read_number(const std::string &input) {
  std::istringstream in(input);
  ObjectParser parser(in);
  return parser.read_number();
}

UnsignedInteger read_unsigned_integer(const std::string &input) {
  std::istringstream in(input);
  ObjectParser parser(in);
  return parser.read_unsigned_integer();
}

bool peek_unsigned_integer(const std::string &input) {
  std::istringstream in(input);
  ObjectParser parser(in);
  return parser.peek_unsigned_integer();
}

Integer read_integer(const std::string &input) {
  std::istringstream in(input);
  ObjectParser parser(in);
  return parser.read_integer();
}

// Reads one object and reports the bytes left after the cursor, so a test can
// pin both the parsed value and how much of a lookahead was consumed.
std::pair<Object, std::string> read_object(const std::string &input) {
  std::istringstream in(input);
  ObjectParser parser(in);
  Object object = parser.read_object();
  std::string rest;
  while (parser.geti() != ObjectParser::eof) {
    rest.push_back(parser.bumpc());
  }
  return {std::move(object), std::move(rest)};
}

// Runs skip_past(marker) on `input` and reports whether the marker was found
// together with the bytes left after the cursor, so a test can pin both the
// result and the resulting position.
std::pair<bool, std::string> skip_past(const std::string &input,
                                       const std::string_view marker) {
  std::istringstream in(input);
  ObjectParser parser(in);
  const bool found = parser.skip_past(marker);
  std::string rest;
  while (parser.geti() != ObjectParser::eof) {
    rest.push_back(parser.bumpc());
  }
  return {found, rest};
}
} // namespace

// 7.3.3: a real is an optional integer part, a `.`, and an optional fractional
// part; either part may be absent (but not both).
TEST(PdfObjectParser, read_number) {
  EXPECT_DOUBLE_EQ(read_number("3.14"), 3.14);
  EXPECT_DOUBLE_EQ(read_number("0.5"), 0.5);
  EXPECT_DOUBLE_EQ(read_number("42."), 42.0);
  EXPECT_DOUBLE_EQ(read_number(".25"), 0.25);
  EXPECT_DOUBLE_EQ(read_number("10"), 10.0);
  // sign applies to the whole magnitude, and either part may be absent
  EXPECT_DOUBLE_EQ(read_number("-1.5"), -1.5);
  EXPECT_DOUBLE_EQ(read_number("-.5"), -0.5);
  EXPECT_DOUBLE_EQ(read_number("+.5"), 0.5);
  EXPECT_DOUBLE_EQ(read_number("-7"), -7.0);
  EXPECT_DOUBLE_EQ(read_number("0.123456789012345678901234567890"),
                   0.12345678901234568);
  EXPECT_DOUBLE_EQ(read_number("18446744073709551616.0"),
                   18446744073709551616.0);
  EXPECT_DOUBLE_EQ(read_number("1e3"), 1000.0);
  EXPECT_DOUBLE_EQ(read_number("-2.5E-1"), -0.25);
  for (const std::string input :
       {".", "+.", "-.", "1.2.3", "1e", "1e+", "e3", "123abc", "+-5"}) {
    SCOPED_TRACE(input);
    EXPECT_THROW(read_number(input), std::runtime_error);
  }
  EXPECT_THROW(read_number(std::string(400, '9') + ".0"), std::runtime_error);
}

// 7.3.3: an unsigned integer is one or more digits. A missing number is an
// error rather than a silent 0.
TEST(PdfObjectParser, read_unsigned_integer) {
  EXPECT_EQ(read_unsigned_integer("123"), 123u);
  EXPECT_EQ(read_unsigned_integer("0"), 0u);
  EXPECT_EQ(read_unsigned_integer("007"), 7u);
  EXPECT_EQ(read_unsigned_integer("42 0 obj"), 42u);
  EXPECT_EQ(read_unsigned_integer("18446744073709551615"),
            std::numeric_limits<UnsignedInteger>::max());
  EXPECT_THROW(read_unsigned_integer("18446744073709551616"),
               std::runtime_error);
  EXPECT_ANY_THROW(read_unsigned_integer("abc"));
  EXPECT_ANY_THROW(read_unsigned_integer("-5"));
  EXPECT_ANY_THROW(read_unsigned_integer("+5"));
  EXPECT_ANY_THROW(read_unsigned_integer(""));
}

TEST(PdfObjectParser, peek_unsigned_integer) {
  EXPECT_TRUE(peek_unsigned_integer("5"));
  EXPECT_TRUE(peek_unsigned_integer("0xyz"));
  EXPECT_FALSE(peek_unsigned_integer("-5"));
  EXPECT_FALSE(peek_unsigned_integer("+5"));
  EXPECT_FALSE(peek_unsigned_integer(".5"));
  EXPECT_FALSE(peek_unsigned_integer("x"));
  EXPECT_FALSE(peek_unsigned_integer(""));
}

// 7.3.3: a signed integer is an optional `+`/`-` followed by digits.
TEST(PdfObjectParser, read_integer) {
  EXPECT_EQ(read_integer("123"), 123);
  EXPECT_EQ(read_integer("-5"), -5);
  EXPECT_EQ(read_integer("+7"), 7);
  EXPECT_EQ(read_integer("0"), 0);
  EXPECT_EQ(read_integer("9223372036854775807"),
            std::numeric_limits<Integer>::max());
  EXPECT_EQ(read_integer("-9223372036854775808"),
            std::numeric_limits<Integer>::min());
  for (const std::string input :
       {"9223372036854775808", "-9223372036854775809"}) {
    SCOPED_TRACE(input);
    EXPECT_THROW(read_integer(input), std::runtime_error);
    EXPECT_DOUBLE_EQ(read_object(input).first.as_real(), std::stod(input));
  }
}

// skip_past advances just past the first occurrence of the marker and reports
// whether it was found; on a miss it consumes the whole stream.
TEST(PdfObjectParser, skip_past) {
  using Result = std::pair<bool, std::string>;

  // cursor lands immediately after the marker
  EXPECT_EQ(skip_past("hello world", "world"), Result(true, ""));
  EXPECT_EQ(skip_past("abcXYdef", "XY"), Result(true, "def"));

  // the first occurrence wins
  EXPECT_EQ(skip_past("aXYbXYc", "XY"), Result(true, "bXYc"));

  // not found: the stream is consumed to eof
  EXPECT_EQ(skip_past("abcdef", "XY"), Result(false, ""));

  // an empty marker matches immediately and consumes nothing
  EXPECT_EQ(skip_past("abc", ""), Result(true, "abc"));

  // markers with internal repetition must still match across an overlapping
  // partial match (KMP correctness): "aab" in "aaab", and the doubled-`e` /
  // doubled prefix cases for "endstream"
  EXPECT_EQ(skip_past("aaab rest", "aab"), Result(true, " rest"));
  EXPECT_EQ(skip_past("eendstream!", "endstream"), Result(true, "!"));
  EXPECT_EQ(skip_past("<<...>>stream\nbytes\nendstreamX", "endstream"),
            Result(true, "X"));
}

// read_keyword stops at white space and at a delimiter, and leaves it unread.
TEST(PdfObjectParser, read_keyword) {
  const auto read_keyword = [](const std::string &input) {
    std::istringstream in(input);
    ObjectParser parser(in);
    std::string keyword = parser.read_keyword();
    return std::pair(std::move(keyword), parser.read_line());
  };
  using Result = std::pair<std::string, std::string>;

  EXPECT_EQ(read_keyword("endobj xref"), Result("endobj", " xref"));
  EXPECT_EQ(read_keyword("stream\r\n"), Result("stream", ""));
  EXPECT_EQ(read_keyword("Tj(text)"), Result("Tj", "(text)"));
  EXPECT_EQ(read_keyword("endobj"), Result("endobj", ""));
  EXPECT_EQ(read_keyword("/Name"), Result("", "/Name"));
  EXPECT_EQ(read_keyword(""), Result("", ""));
}

// 7.3.10: an indirect reference `n g R` is three tokens. A bare read_object
// reads only the object number as a plain integer — the `g R` tail is left for
// the enclosing context (array/dictionary) to fold in, so nothing is consumed
// speculatively.
TEST(PdfObjectParser, read_object_leaves_reference_tail) {
  {
    const auto [object, rest] = read_object("12 0 R");
    ASSERT_TRUE(object.is_integer());
    EXPECT_EQ(object.as_integer(), 12);
    EXPECT_EQ(rest, " 0 R");
  }
  {
    // a real is never the start of a reference
    const auto [object, rest] = read_object("1.5 0 R");
    ASSERT_TRUE(object.is_real());
    EXPECT_DOUBLE_EQ(object.as_real(), 1.5);
    EXPECT_EQ(rest, " 0 R");
  }
}

// References are folded in by the enclosing array and dictionary values.
TEST(PdfObjectParser, read_object_reference_in_containers) {
  {
    // an `R` retroactively folds the two preceding integers; bare integers
    // (the `2`) are left untouched
    const auto [object, rest] = read_object("[1 0 R 2 3 0 R]");
    ASSERT_TRUE(object.is_array());
    const Array &array = object.as_array();
    ASSERT_EQ(array.size(), 3);
    EXPECT_EQ(array[0].as_reference().id, 1u);
    EXPECT_TRUE(array[1].is_integer());
    EXPECT_EQ(array[1].as_integer(), 2);
    EXPECT_EQ(array[2].as_reference().id, 3u);
  }
  {
    // a digit after a dictionary value can only be the generation of a
    // reference; a plain integer value is followed by the next key
    const auto [object, rest] = read_object("<< /A 5 0 R /B 6 >>");
    ASSERT_TRUE(object.is_dictionary());
    const Dictionary &dictionary = object.as_dictionary();
    EXPECT_EQ(dictionary["A"].as_reference().id, 5u);
    EXPECT_EQ(dictionary["B"].as_integer(), 6);
  }
}

// 7.2.4: a comment runs from `%` to the end of the line and stands wherever
// white space may, so `%` inside an object is not the start of a token.
TEST(PdfObjectParser, comment_inside_containers) {
  {
    const auto [object, rest] =
        read_object("<< % a key follows\n/A [1 % and a value\n2] /B 3 >>");
    ASSERT_TRUE(object.is_dictionary());
    const Dictionary &dictionary = object.as_dictionary();
    ASSERT_TRUE(dictionary["A"].is_array());
    EXPECT_EQ(dictionary["A"].as_array().size(), 2u);
    EXPECT_EQ(dictionary["B"].as_integer(), 3);
  }
  {
    // `%` is a delimiter (7.2.2), so a comment may sit between the generation
    // and the `R` that completes a reference — with no white space at all
    const auto [object, rest] = read_object("<< /A 5 0% a comment\nR >>");
    ASSERT_TRUE(object.is_dictionary());
    EXPECT_EQ(object.as_dictionary()["A"].as_reference().id, 5u);
  }
}

// 7.3.4.2: a literal string is the bytes between balanced parentheses.
TEST(PdfObjectParser, standard_string_basic) {
  EXPECT_EQ(read_standard_string("(Hello)"), "Hello");
  EXPECT_EQ(read_standard_string("()"), "");
  EXPECT_EQ(read_standard_string("(a b\tc)"), "a b\tc");
  EXPECT_EQ(read_standard_string("(a\rb\r\nc\nd)"), "a\nb\nc\nd");
}

// 7.3.4.2, Table 3: the control escapes translate to their byte value. A CFF
// CID font's code string carries e.g. `\b` for the byte 0x08, so failing to
// translate it corrupts the code (the encrypted_fontfile3_opentype regression).
TEST(PdfObjectParser, standard_string_control_escapes) {
  EXPECT_EQ(read_standard_string("(a\\nb)"), "a\nb");
  EXPECT_EQ(read_standard_string("(a\\rb)"), "a\rb");
  EXPECT_EQ(read_standard_string("(a\\tb)"), "a\tb");
  EXPECT_EQ(read_standard_string("(a\\bb)"), "a\bb");
  EXPECT_EQ(read_standard_string("(a\\fb)"), "a\fb");
  // a two-byte code <00 08> written with the byte 0x08 escaped as `\b`
  EXPECT_EQ(read_standard_string(std::string("(\000\\b)", 5)),
            std::string("\000\b", 2));
}

// 7.3.4.2: an escaped `(`, `)` or `\` stands for itself, and any other escaped
// character keeps the character while dropping the backslash.
TEST(PdfObjectParser, standard_string_literal_escapes) {
  EXPECT_EQ(read_standard_string("(a\\(b\\)c)"), "a(b)c");
  EXPECT_EQ(read_standard_string("(a\\\\b)"), "a\\b");
  EXPECT_EQ(read_standard_string("(a\\qb)"), "aqb");
  EXPECT_EQ(read_standard_string("(\\8\\9)"), "89");
}

// 7.3.4.2: a balanced pair of parentheses needs no escaping, so only the `)`
// closing the outermost pair ends the string. `cairo` writes its `/Producer`
// this way.
TEST(PdfObjectParser, standard_string_balanced_parentheses) {
  EXPECT_EQ(read_standard_string("(a (b) c)"), "a (b) c");
  EXPECT_EQ(read_standard_string("(a (b (c)) d)"), "a (b (c)) d");
  EXPECT_EQ(read_standard_string("(cairo 1.18.4 (https://cairographics.org))"),
            "cairo 1.18.4 (https://cairographics.org)");
  // an escaped parenthesis does not open or close a pair
  EXPECT_EQ(read_standard_string("(a \\(b (c) d)"), "a (b (c) d");
}

// 7.3.4.2: a `\ddd` octal escape (1-3 digits) is the byte of that value.
TEST(PdfObjectParser, standard_string_octal_escape) {
  EXPECT_EQ(read_standard_string(R"((\101))"), "A");
  EXPECT_EQ(read_standard_string(R"((\1))"), std::string(1, char{1}));
  EXPECT_EQ(read_standard_string(R"((\12x))"), "\nx");
  EXPECT_EQ(read_standard_string(R"((\1012))"), "A2");
  EXPECT_EQ(read_standard_string(R"((\777))"), std::string(1, '\xff'));
  EXPECT_EQ(read_standard_string(R"((\000))"), std::string(1, '\0'));
}

// 7.3.4.2: a backslash before an end-of-line marker is a line continuation;
// both the backslash and the marker are dropped.
TEST(PdfObjectParser, standard_string_line_continuation) {
  EXPECT_EQ(read_standard_string("(a\\\nb)"), "ab");
  EXPECT_EQ(read_standard_string("(a\\\r\nb)"), "ab");
}

// 7.3.4.3: a hex string is the bytes of its hex digits, with whitespace ignored
// and an odd final digit assumed to be followed by a 0.
TEST(PdfObjectParser, hex_string_basic) {
  EXPECT_EQ(read_hex_string("<48656C6C6F>"), "Hello");
  EXPECT_EQ(read_hex_string("<>"), "");
}

TEST(PdfObjectParser, hex_string_ignores_whitespace) {
  EXPECT_EQ(read_hex_string("<48 65\n6c\t6C 6F>"), "Hello");
  EXPECT_EQ(read_hex_string("< 48 >"), "H");
}

TEST(PdfObjectParser, hex_string_pads_odd_digit) {
  // trailing "7" is read as "70"
  EXPECT_EQ(read_hex_string("<48656C6C6F7>"), "Hellop");
  EXPECT_EQ(read_hex_string("<4>"), "\x40");
  // whitespace before the terminator must not be mistaken for a digit
  EXPECT_EQ(read_hex_string("<41 >"), "A");
}

// What `to_stream` writes, `read_object` reads back unchanged.
TEST(PdfObjectParser, serialization_round_trips) {
  const odr::test::LocaleGuard guard;
  std::locale::global(
      std::locale(std::locale::classic(), new odr::test::GroupedNumbers));
  const auto round_trip = [](const Object &object) {
    return read_object(object.to_string()).first;
  };

  EXPECT_EQ(round_trip(Object(StandardString{"a(b)c\\d\re"})).as_string(),
            "a(b)c\\d\re");
  EXPECT_EQ(round_trip(Object(Name{"Odd #Name/With Spaces"})).as_string(),
            "Odd #Name/With Spaces");
  EXPECT_DOUBLE_EQ(round_trip(Object(Real{0.00001})).as_real(), 0.00001);
  EXPECT_DOUBLE_EQ(round_trip(Object(Real{-612.345})).as_real(), -612.345);

  EXPECT_EQ(round_trip(Object(Integer{1234567})).as_integer(), 1234567);
  const auto [references, rest] = read_object(
      Object(Array({Object(ObjectReference{1234, 5678})})).to_string());
  EXPECT_EQ(references.as_array()[0].as_reference(),
            (ObjectReference{1234, 5678}));

  Array array;
  array.holder().emplace_back(Integer{1});
  array.holder().emplace_back(Real{2.5});
  array.holder().emplace_back(Name{"Three"});
  const Object read_array = round_trip(Object(std::move(array)));
  ASSERT_TRUE(read_array.is_array());
  ASSERT_EQ(read_array.as_array().size(), 3u);
  EXPECT_EQ(read_array.as_array()[0].as_integer(), 1);
  EXPECT_DOUBLE_EQ(read_array.as_array()[1].as_real(), 2.5);
  EXPECT_EQ(read_array.as_array()[2].as_string(), "Three");

  Dictionary dictionary;
  dictionary["Type"] = Object(Name{"Annot"});
  dictionary["Odd Key"] = Object(Integer{1});
  dictionary["Rect"] = Object(Real{72.5});
  const Object read_dictionary = round_trip(Object(std::move(dictionary)));
  ASSERT_TRUE(read_dictionary.is_dictionary());
  EXPECT_EQ(read_dictionary.as_dictionary().get("Type").as_string(), "Annot");
  EXPECT_EQ(read_dictionary.as_dictionary().get("Odd Key").as_integer(), 1);
  EXPECT_DOUBLE_EQ(read_dictionary.as_dictionary().get("Rect").as_real(), 72.5);
}

TEST(PdfObjectParser, dictionary_requires_closing_delimiter) {
  EXPECT_THROW(read_object("<< /A 1 >x"), std::runtime_error);
  EXPECT_THROW(read_object("<< /A 1 >"), std::runtime_error);
  EXPECT_THROW(read_object("<< /A 1 > >"), std::runtime_error);
  const auto [object, rest] = read_object("<< /A 1 >>tail");
  EXPECT_EQ(object.as_dictionary()["A"].as_integer(), 1);
  EXPECT_EQ(rest, "tail");
}

TEST(PdfObjectParser, keywords_are_complete_and_case_sensitive) {
  for (const std::string input : {"nullx", "truefalse", "False", "NULL"}) {
    SCOPED_TRACE(input);
    EXPECT_THROW(read_object(input), std::runtime_error);
  }
  const auto [object, rest] = read_object("[null true false]/Next");
  const auto &array = object.as_array();
  ASSERT_EQ(array.size(), 3u);
  EXPECT_TRUE(array[0].is_null());
  EXPECT_TRUE(array[1].as_bool());
  EXPECT_FALSE(array[2].as_bool());
  EXPECT_EQ(rest, "/Next");
}

TEST(PdfObjectParser, names_preserve_regular_bytes) {
  const std::string name = "A\x80\xff\x01";
  const auto [object, rest] = read_object("/" + name + "/Next");
  EXPECT_EQ(object.as_string(), name);
  EXPECT_EQ(rest, "/Next");
  EXPECT_THROW(read_object("/Bad#00Name"), std::runtime_error);
}

// A `#` without two hex digits stays, as Ghostscript and qpdf read it.
TEST(PdfObjectParser, names_keep_a_stray_pound_sign) {
  for (const auto &[input, name] :
       {std::pair{"/Im# ", "Im#"}, std::pair{"/Im#1 ", "Im#1"},
        std::pair{"/#u/", "#u"}, std::pair{"/A#2", "A#2"},
        std::pair{"/A#41#", "AA#"}}) {
    SCOPED_TRACE(input);
    EXPECT_EQ(read_object(input).first.as_string(), name);
  }
}

// What stands where a key belongs is dropped, as pdf.js and qpdf read it.
TEST(PdfObjectParser, dictionary_skips_a_value_with_no_key) {
  for (const std::string input :
       {"<< /FontName /Arial,Unicode MS /Flags 4 >>",
        "<< /FontName /Arial ) /Flags 4 >>", "<< 7 /Flags 4 >>",
        "<< (stray) /Flags 4 >>", "<< [1 2] /Flags 4 >>"}) {
    SCOPED_TRACE(input);
    const Dictionary dictionary = read_object(input).first.as_dictionary();
    EXPECT_EQ(dictionary["Flags"].as_integer(), 4);
  }
}

TEST(PdfObjectParser, references_require_valid_indices_and_complete_marker) {
  for (const std::string input :
       {"[-1 0 R]", "[1 -1 R]", "[1 65536 R]", "[4294967296 0 R]", "[1 0 R2]",
        "[true 0 R]", "<< /A -1 0 R >>", "<< /A 1 65536 R >>",
        "<< /A 1 0 Rtail >>"}) {
    SCOPED_TRACE(input);
    EXPECT_THROW(read_object(input), std::runtime_error);
  }
  for (const std::string input : {"4294967296 0 R", "1 65536 R", "1 0 Rtail"}) {
    SCOPED_TRACE(input);
    std::istringstream in(input);
    ObjectParser parser(in);
    EXPECT_THROW((void)parser.read_object_reference(), std::runtime_error);
  }
}

TEST(PdfObjectParser, dictionary_keeps_the_first_of_duplicate_decoded_keys) {
  EXPECT_EQ(read_object("<< /A 1 /#41 2 >>")
                .first.as_dictionary()
                .get("A")
                .as_integer(),
            1);
}

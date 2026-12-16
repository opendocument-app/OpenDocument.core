#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <odr/internal/encoding/detect.hpp>
#include <odr/internal/encoding/transcode.hpp>
#include <odr/internal/util/string_util.hpp>

#include <gtest/gtest.h>

#include <random>
#include <set>
#include <string>

using namespace odr;
using namespace odr::internal;

TEST(TextEncoding, every_encoding_has_a_name) {
  for (const TextEncoding text_encoding : all_text_encodings()) {
    EXPECT_FALSE(text_encoding_to_string(text_encoding).empty());
    EXPECT_FALSE(text_encoding_names(text_encoding).empty());
  }
}

TEST(TextEncoding, unknown_has_no_name) {
  EXPECT_THROW((void)text_encoding_to_string(TextEncoding::unknown),
               UnsupportedTextEncoding);
  EXPECT_TRUE(text_encoding_names(TextEncoding::unknown).empty());
  EXPECT_FALSE(text_encoding_is_decodable(TextEncoding::unknown));
}

/// The lookups take the first match, so a name on two encodings would make one
/// of them unreachable.
TEST(TextEncoding, no_name_is_claimed_twice) {
  std::set<std::string> seen;
  for (const TextEncoding text_encoding : all_text_encodings()) {
    for (const std::string_view name : text_encoding_names(text_encoding)) {
      std::string normalized;
      for (const char c : name) {
        if (c != '-' && c != '_') {
          normalized.push_back(util::string::to_lower(c));
        }
      }
      EXPECT_TRUE(seen.insert(normalized).second)
          << "name claimed twice: " << name;
    }
  }
}

TEST(TextEncoding, every_name_finds_its_encoding) {
  for (const TextEncoding text_encoding : all_text_encodings()) {
    for (const std::string_view name : text_encoding_names(text_encoding)) {
      EXPECT_EQ(text_encoding_by_name(name), text_encoding) << name;
    }
  }
}

TEST(TextEncoding, a_name_matches_regardless_of_case_and_punctuation) {
  EXPECT_EQ(text_encoding_by_name("windows-1252"), TextEncoding::windows_1252);
  EXPECT_EQ(text_encoding_by_name("WINDOWS_1252"), TextEncoding::windows_1252);
  EXPECT_EQ(text_encoding_by_name("cp1252"), TextEncoding::windows_1252);
  EXPECT_EQ(text_encoding_by_name("utf8"), TextEncoding::utf8);
  EXPECT_EQ(text_encoding_by_name("Latin1"), TextEncoding::iso_8859_1);
  EXPECT_EQ(text_encoding_by_name(" u T_f - 8 "), TextEncoding::utf8);
  EXPECT_EQ(text_encoding_by_name("nonsense"), TextEncoding::unknown);
  EXPECT_EQ(text_encoding_by_name(" _- "), TextEncoding::unknown);
  EXPECT_EQ(text_encoding_by_name(""), TextEncoding::unknown);
}

TEST(Transcode, single_byte) {
  EXPECT_EQ(encoding::to_utf8("caf\xe9", TextEncoding::iso_8859_1), "café");
  EXPECT_EQ(encoding::to_utf8("caf\xe9", TextEncoding::windows_1252), "café");
  // the euro sits where latin-1 has nothing
  EXPECT_EQ(encoding::to_utf8("\x80", TextEncoding::windows_1252), "€");
  EXPECT_EQ(encoding::to_utf8("\xa4", TextEncoding::iso_8859_15), "€");
}

/// windows-1252 leaves a handful of codes undefined; they are not an error.
TEST(Transcode, an_undefined_byte_becomes_the_replacement_character) {
  EXPECT_EQ(encoding::to_utf8("\x81", TextEncoding::windows_1252), "�");
}

TEST(Transcode, utf8_passes_through_and_repairs) {
  EXPECT_EQ(encoding::to_utf8("café", TextEncoding::utf8), "café");
  EXPECT_EQ(encoding::to_utf8("\xef\xbb\xbfhi", TextEncoding::utf8), "hi");
  EXPECT_EQ(encoding::to_utf8("a\xff"
                              "b",
                              TextEncoding::utf8),
            "a�b");
}

TEST(Transcode, utf16) {
  EXPECT_EQ(encoding::to_utf8(std::string("h\0i\0", 4), TextEncoding::utf16le),
            "hi");
  EXPECT_EQ(encoding::to_utf8(std::string("\0h\0i", 4), TextEncoding::utf16be),
            "hi");
  EXPECT_EQ(encoding::to_utf8(std::string("\xff\xfeh\0i\0", 6),
                              TextEncoding::utf16le),
            "hi");
  // a surrogate pair, U+1F600
  EXPECT_EQ(encoding::to_utf8(std::string("\x3d\xd8\x00\xde", 4),
                              TextEncoding::utf16le),
            "😀");
}

TEST(Transcode, a_broken_utf16_unit_becomes_the_replacement_character) {
  // an unpaired high surrogate, and a trailing odd byte
  EXPECT_EQ(
      encoding::to_utf8(std::string("\x3d\xd8h\0", 4), TextEncoding::utf16le),
      "�h");
  EXPECT_EQ(encoding::to_utf8(std::string("h\0!", 3), TextEncoding::utf16le),
            "h�");
}

TEST(Transcode, utf32) {
  EXPECT_EQ(encoding::to_utf8(std::string("h\0\0\0i\0\0\0", 8),
                              TextEncoding::utf32le),
            "hi");
  EXPECT_EQ(encoding::to_utf8(std::string("\0\0\0h\0\0\0i", 8),
                              TextEncoding::utf32be),
            "hi");
}

/// A mark is only a mark for the encoding that defines it — read as
/// windows-1252 those same bytes are three real characters.
TEST(Transcode, a_byte_order_mark_is_stripped_only_by_its_own_encoding) {
  EXPECT_EQ(encoding::to_utf8("\xef\xbb\xbf", TextEncoding::utf8), "");
  EXPECT_EQ(encoding::to_utf8("\xef\xbb\xbf", TextEncoding::windows_1252),
            "ï»¿");
}

TEST(Transcode, an_undecodable_encoding_throws) {
  EXPECT_THROW((void)encoding::to_utf8("x", TextEncoding::shift_jis),
               std::runtime_error);
  EXPECT_THROW((void)encoding::to_utf8("x", TextEncoding::unknown),
               std::runtime_error);
}

TEST(Detect, a_byte_order_mark_wins) {
  EXPECT_EQ(encoding::detect("\xef\xbb\xbfhello"), TextEncoding::utf8);
  EXPECT_EQ(encoding::detect(std::string("\xff\xfe\0\0", 4)),
            TextEncoding::utf32le);
  EXPECT_EQ(encoding::detect(std::string("\xff\xfeh\0", 4)),
            TextEncoding::utf16le);
}

namespace {

/// Much ascii, among which a few bytes beyond it are easily misjudged.
std::string ascii_run() { return std::string(4096, 'a'); }

} // namespace

TEST(Detect, well_formed_utf8_beyond_ascii_is_utf8) {
  // one soft hyphen among much ascii, as LibreOffice's tdf129357.fodt
  EXPECT_EQ(encoding::detect(ascii_run() + "hyphena\xc2\xadtion"),
            TextEncoding::utf8);
  EXPECT_EQ(encoding::detect(ascii_run() + "Gr\xc3\xbc\xc3\x9f"
                                           "e"),
            TextEncoding::utf8);
  EXPECT_EQ(encoding::detect(ascii_run() + "\xe2\x82\xac \xf0\x9f\x98\x80"),
            TextEncoding::utf8);
}

TEST(Detect, a_sequence_the_probe_cuts_off_is_still_utf8) {
  EXPECT_EQ(encoding::detect(ascii_run() + "\xc3\xbc\xe2\x82", true),
            TextEncoding::utf8);
  EXPECT_EQ(encoding::detect(ascii_run() + "\xc3\xbc\xf0\x9f\x98", true),
            TextEncoding::utf8);
}

TEST(Detect, a_whole_file_ending_inside_a_sequence_is_not_utf8) {
  // a short latin-1 file whose one byte beyond ascii is its last
  EXPECT_NE(encoding::detect("Caf\xe9"), TextEncoding::utf8);
  EXPECT_NE(encoding::detect(ascii_run() + "\xc3\xbc\xe2\x82"),
            TextEncoding::utf8);
}

TEST(Detect, malformed_utf8_is_not_utf8) {
  // a lone latin-1 umlaut, an overlong slash, an encoded surrogate, a code
  // point past U+10FFFF and an overlong three-byte form
  EXPECT_NE(encoding::detect(ascii_run() + "\xe4 "), TextEncoding::utf8);
  EXPECT_NE(encoding::detect(ascii_run() + "\xc0\xaf "), TextEncoding::utf8);
  EXPECT_NE(encoding::detect(ascii_run() + "\xed\xa0\x80 "),
            TextEncoding::utf8);
  EXPECT_NE(encoding::detect(ascii_run() + "\xf4\x90\x80\x80 "),
            TextEncoding::utf8);
  EXPECT_NE(encoding::detect(ascii_run() + "\xe0\x80\xaf "),
            TextEncoding::utf8);
}

TEST(Detect, ascii_reads_as_utf8) {
  EXPECT_EQ(encoding::detect(ascii_run()), TextEncoding::utf8);
}

TEST(Detect, latin_text_by_its_code_page) {
  // Die Größe der Straße überrascht. Äpfel, Öfen und Übungen gehören zum Leben.
  EXPECT_EQ(encoding::detect("Die Gr\xf6\xdf"
                             "e der Stra\xdf"
                             "e \xfc"
                             "berrascht. \xc4pfel, \xd6"
                             "fen und \xdc"
                             "bungen geh\xf6ren zum Leben."),
            TextEncoding::windows_1252);
  // It doesn’t matter – she said “hello” and left…
  EXPECT_EQ(
      encoding::detect(
          "It doesn\x92t matter \x96 she said \x93hello\x94 and left\x85"),
      TextEncoding::windows_1252);
  // Příliš žluťoučký kůň úpěl ďábelské ódy. V létě jsme jeli na chatu k řece.
  EXPECT_EQ(
      encoding::detect(
          "P\xf8\xedli\x9a \x9elu\x9dou\xe8k\xfd k\xf9\xf2 \xfap\xecl \xef\xe1"
          "belsk\xe9 \xf3"
          "dy. V l\xe9t\xec jsme jeli na chatu k \xf8"
          "ece."),
      TextEncoding::windows_1250);
  // Zażółć gęślą jaźń. Świeże pieczywo kupował w sklepie u pani Łucji.
  EXPECT_EQ(encoding::detect(
                "Za\xbf\xf3\xb3\xe6 g\xea\xb6l\xb1 ja\xbc\xf1. \xa6wie\xbf"
                "e pieczywo kupowa\xb3 w sklepie u pani \xa3ucji."),
            TextEncoding::iso_8859_2);
  // Türkiye’nin başkenti Ankara’dır. İstanbul ise en kalabalık şehirdir.
  EXPECT_EQ(encoding::detect("T\xfcrkiye\x92nin ba\xfekenti Ankara\x92"
                             "d\xfdr. \xddstanbul ise en kalabal\xfdk \xfe"
                             "ehirdir."),
            TextEncoding::windows_1254);
  // Lietuva yra graži šalis prie Baltijos jūros. Ąžuolai auga miške.
  EXPECT_EQ(encoding::detect(
                "Lietuva yra gra\xfei \xf0"
                "alis prie Baltijos j\xfbros. \xc0\xfeuolai auga mi\xf0ke."),
            TextEncoding::windows_1257);
  // Die Größe der Straße überrascht. Äpfel, Öfen und Übungen gehören zum Leben.
  EXPECT_EQ(encoding::detect("Die Gr\x9a\xa7"
                             "e der Stra\xa7"
                             "e \x9f"
                             "berrascht. \x80pfel, \x85"
                             "fen und \x86"
                             "bungen geh\x9aren zum Leben."),
            TextEncoding::macintosh);
}

/// The same letters sit at different bytes in each, and KOI8 swaps the case
/// windows-1251 gives them.
TEST(Detect, cyrillic_text_by_its_code_page) {
  // Съешь же ещё этих мягких французских булок, да выпей чаю.
  EXPECT_EQ(
      encoding::detect(
          "\xd1\xfa\xe5\xf8\xfc \xe6\xe5 \xe5\xf9\xb8 \xfd\xf2\xe8\xf5 "
          "\xec\xff\xe3\xea\xe8\xf5 "
          "\xf4\xf0\xe0\xed\xf6\xf3\xe7\xf1\xea\xe8\xf5 \xe1\xf3\xeb\xee\xea, "
          "\xe4\xe0 \xe2\xfb\xef\xe5\xe9 \xf7\xe0\xfe."),
      TextEncoding::windows_1251);
  // Съешь же ещё этих мягких французских булок, да выпей чаю.
  EXPECT_EQ(
      encoding::detect(
          "\xf3\xdf\xc5\xdb\xd8 \xd6\xc5 \xc5\xdd\xa3 \xdc\xd4\xc9\xc8 "
          "\xcd\xd1\xc7\xcb\xc9\xc8 "
          "\xc6\xd2\xc1\xce\xc3\xd5\xda\xd3\xcb\xc9\xc8 \xc2\xd5\xcc\xcf\xcb, "
          "\xc4\xc1 \xd7\xd9\xd0\xc5\xca \xde\xc1\xc0."),
      TextEncoding::koi8_r);
  // Съешь же ещё этих мягких французских булок, да выпей чаю.
  EXPECT_EQ(
      encoding::detect(
          "\x91\xea\xa5\xe8\xec \xa6\xa5 \xa5\xe9\xf1 \xed\xe2\xa8\xe5 "
          "\xac\xef\xa3\xaa\xa8\xe5 "
          "\xe4\xe0\xa0\xad\xe6\xe3\xa7\xe1\xaa\xa8\xe5 \xa1\xe3\xab\xae\xaa, "
          "\xa4\xa0 \xa2\xeb\xaf\xa5\xa9 \xe7\xa0\xee."),
      TextEncoding::ibm866);
  // Україна — країна з багатою історією. Ґанок виходить на сад, їжак біжить.
  EXPECT_EQ(
      encoding::detect(
          "\xf5\xcb\xd2\xc1\xa7\xce\xc1 - \xcb\xd2\xc1\xa7\xce\xc1 \xda "
          "\xc2\xc1\xc7\xc1\xd4\xcf\xc0 \xa6\xd3\xd4\xcf\xd2\xa6\xa4\xc0. "
          "\xbd\xc1\xce\xcf\xcb \xd7\xc9\xc8\xcf\xc4\xc9\xd4\xd8 \xce\xc1 "
          "\xd3\xc1\xc4, \xa7\xd6\xc1\xcb \xc2\xa6\xd6\xc9\xd4\xd8."),
      TextEncoding::koi8_u);
}

TEST(Detect, other_scripts_by_their_code_page) {
  // Η Ελλάδα είναι μια χώρα της νοτιοανατολικής Ευρώπης.
  EXPECT_EQ(
      encoding::detect("\xc7 \xc5\xeb\xeb\xdc\xe4\xe1 \xe5\xdf\xed\xe1\xe9 "
                       "\xec\xe9\xe1 \xf7\xfe\xf1\xe1 \xf4\xe7\xf2 "
                       "\xed\xef\xf4\xe9\xef\xe1\xed\xe1\xf4\xef\xeb\xe9\xea"
                       "\xde\xf2 \xc5\xf5\xf1\xfe\xf0\xe7\xf2."),
      TextEncoding::windows_1253);
  // ישראל היא מדינה במזרח התיכון. ירושלים היא הבירה.
  EXPECT_EQ(
      encoding::detect(
          "\xe9\xf9\xf8\xe0\xec \xe4\xe9\xe0 \xee\xe3\xe9\xf0\xe4 "
          "\xe1\xee\xe6\xf8\xe7 \xe4\xfa\xe9\xeb\xe5\xef. "
          "\xe9\xf8\xe5\xf9\xec\xe9\xed \xe4\xe9\xe0 \xe4\xe1\xe9\xf8\xe4."),
      TextEncoding::windows_1255);
  // اللغة العربية هي إحدى أكثر اللغات انتشارا في العالم.
  EXPECT_EQ(
      encoding::detect(
          "\xc7\xe1\xe1\xdb\xc9 \xc7\xe1\xda\xd1\xc8\xed\xc9 \xe5\xed "
          "\xc5\xcd\xcf\xec \xc3\xdf\xcb\xd1 \xc7\xe1\xe1\xdb\xc7\xca "
          "\xc7\xe4\xca\xd4\xc7\xd1\xc7 \xdd\xed \xc7\xe1\xda\xc7\xe1\xe3."),
      TextEncoding::windows_1256);
  // Persian, with zero-width non-joiners inside words
  EXPECT_EQ(encoding::detect(
                "\xd2\xc8\xc7\xe4 \xdd\xc7\xd1\xd3\xed \xed\x98\xed \xc7\xd2 "
                "\xd2\xc8\xc7\xe4\x9d\xe5\xc7\xed \xde\xcf\xed\xe3\xed "
                "\xcc\xe5\xc7\xe4 \xc7\xd3\xca \xe6 \xe3\xd1\xcf\xe3 \xc2\xe4 "
                "\xd1\xc7 \xe3\xed\x9d\xce\xe6\xc7\xe4\xe4\xcf."),
            TextEncoding::windows_1256);
  // ประเทศไทยเป็นประเทศในเอเชียตะวันออกเฉียงใต้
  EXPECT_EQ(encoding::detect(
                "\xbb\xc3\xd0\xe0\xb7\xc8\xe4\xb7\xc2\xe0\xbb\xe7\xb9\xbb\xc3"
                "\xd0\xe0\xb7\xc8\xe3\xb9\xe0\xcd\xe0\xaa\xd5\xc2\xb5\xd0\xc7"
                "\xd1\xb9\xcd\xcd\xa1\xe0\xa9\xd5\xc2\xa7\xe3\xb5\xe9"),
            TextEncoding::windows_874);
}

TEST(Detect, east_asian_text_by_its_encoding) {
  // 日本は東アジアにある島国です。私たちは公園で桜の花を見ました。
  EXPECT_EQ(
      encoding::detect(
          "\x93\xfa\x96{\x82\xcd\x93\x8c\x83"
          "A\x83W\x83"
          "A\x82\xc9\x82\xa0\x82\xe9\x93\x87\x8d\x91\x82\xc5\x82\xb7\x81"
          "B\x8e\x84\x82\xbd\x82\xbf\x82\xcd\x8c\xf6\x89\x80\x82\xc5\x8d\xf7"
          "\x82\xcc\x89\xd4\x82\xf0\x8c\xa9\x82\xdc\x82\xb5\x82\xbd\x81"
          "B"),
      TextEncoding::shift_jis);
  // 日本は東アジアにある島国です。私たちは公園で桜の花を見ました。
  EXPECT_EQ(
      encoding::detect(
          "\xc6\xfc\xcb\xdc\xa4\xcf\xc5\xec\xa5\xa2\xa5\xb8\xa5\xa2\xa4\xcb\xa4"
          "\xa2\xa4\xeb\xc5\xe7\xb9\xf1\xa4\xc7\xa4\xb9\xa1\xa3\xbb\xe4\xa4\xbf"
          "\xa4\xc1\xa4\xcf\xb8\xf8\xb1\xe0\xa4\xc7\xba\xf9\xa4\xce\xb2\xd6\xa4"
          "\xf2\xb8\xab\xa4\xde\xa4\xb7\xa4\xbf\xa1\xa3"),
      TextEncoding::euc_jp);
  // 日本は東アジアにある島国です。
  EXPECT_EQ(encoding::detect(
                "\x1b$BF|K\x5c$OEl%\x22%8%\x22$K$\x22$kEg9q$G$9!#\x1b(B"),
            TextEncoding::iso_2022_jp);
  // 中华人民共和国是位于东亚的国家，首都是北京。我们今天去公园散步。
  EXPECT_EQ(
      encoding::detect(
          "\xd6\xd0\xbb\xaa\xc8\xcb\xc3\xf1\xb9\xb2\xba\xcd\xb9\xfa\xca\xc7\xce"
          "\xbb\xd3\xda\xb6\xab\xd1\xc7\xb5\xc4\xb9\xfa\xbc\xd2\xa3\xac\xca\xd7"
          "\xb6\xbc\xca\xc7\xb1\xb1\xbe\xa9\xa1\xa3\xce\xd2\xc3\xc7\xbd\xf1\xcc"
          "\xec\xc8\xa5\xb9\xab\xd4\xb0\xc9\xa2\xb2\xbd\xa1\xa3"),
      TextEncoding::gb18030);
  // 中華民國位於東亞，首都是臺北。我們今天去公園散步，看到了很多花和樹。
  EXPECT_EQ(
      encoding::detect(
          "\xa4\xa4\xb5\xd8\xa5\xc1\xb0\xea\xa6\xec\xa9\xf3\xaa"
          "F\xa8\xc8\xa1"
          "A\xad\xba\xb3\xa3\xacO\xbbO\xa5_\xa1"
          "C\xa7\xda\xad\xcc\xa4\xb5\xa4\xd1\xa5h\xa4\xbd\xb6\xe9\xb4\xb2\xa8"
          "B\xa1"
          "A\xac\xdd\xa8\xec\xa4"
          "F\xab\xdc\xa6h\xaa\xe1\xa9M\xbe\xf0\xa1"
          "C"),
      TextEncoding::big5);
  // 대한민국은 동아시아에 위치한 나라입니다. 수도는 서울입니다.
  EXPECT_EQ(
      encoding::detect(
          "\xb4\xeb\xc7\xd1\xb9\xce\xb1\xb9\xc0\xba "
          "\xb5\xbf\xbe\xc6\xbd\xc3\xbe\xc6\xbf\xa1 \xc0\xa7\xc4\xa1\xc7\xd1 "
          "\xb3\xaa\xb6\xf3\xc0\xd4\xb4\xcf\xb4\xd9. \xbc\xf6\xb5\xb5\xb4\xc2 "
          "\xbc\xad\xbf\xef\xc0\xd4\xb4\xcf\xb4\xd9."),
      TextEncoding::euc_kr);
}

TEST(Detect, utf16_and_utf32_without_a_mark) {
  // Grüße, мир
  EXPECT_EQ(encoding::detect(std::string("G\x00r\x00\xfc\x00\xdf\x00"
                                         "e\x00,\x00 \x00<\x04"
                                         "8\x04@\x04",
                                         20)),
            TextEncoding::utf16le);
  EXPECT_EQ(encoding::detect(std::string("\x00G\x00r\x00\xfc\x00\xdf\x00"
                                         "e\x00,\x00 \x04<\x04"
                                         "8\x04@",
                                         20)),
            TextEncoding::utf16be);
  EXPECT_EQ(encoding::detect(std::string(
                "G\x00\x00\x00r\x00\x00\x00\xfc\x00\x00\x00\xdf\x00\x00\x00"
                "e\x00\x00\x00,\x00\x00\x00 \x00\x00\x00<\x04\x00\x00"
                "8\x04\x00\x00@\x04\x00\x00",
                40)),
            TextEncoding::utf32le);
  EXPECT_EQ(encoding::detect(std::string(
                "\x00\x00\x00G\x00\x00\x00r\x00\x00\x00\xfc\x00\x00\x00\xdf\x00"
                "\x00\x00"
                "e\x00\x00\x00,\x00\x00\x00 \x00\x00\x04<\x00\x00\x04"
                "8\x00\x00\x04@",
                40)),
            TextEncoding::utf32be);
}

/// Zero bytes alone do not make UTF-16: these units are control characters.
TEST(Detect, binary_with_zero_bytes_is_not_text) {
  const std::string binary("\x01\x00\x02\x00\x03\x00\x04\x00\x05\x00\x06\x00",
                           12);
  EXPECT_FALSE(encoding::is_text(binary, encoding::detect(binary)));
}

TEST(Detect, binary_without_zero_bytes_is_not_text) {
  std::mt19937 random(1);
  std::string binary;
  while (binary.size() < 4096) {
    binary += static_cast<char>(random() % 255 + 1);
  }
  EXPECT_EQ(encoding::detect(binary), TextEncoding::unknown);
  EXPECT_FALSE(encoding::is_text(binary, encoding::detect(binary)));
}

TEST(Detect, ascii_and_utf8_controls_are_not_text) {
  for (const std::string binary : {"\x01\x02\x03hello", "\x01\x02\x03"
                                                        "café"}) {
    EXPECT_EQ(encoding::detect(binary), TextEncoding::unknown);
    EXPECT_FALSE(encoding::is_text(binary, encoding::detect(binary)));
  }
}

TEST(Detect, an_invalid_leading_byte_is_not_a_partial_utf8_sequence) {
  for (const std::string suffix : {"\xc0", "\xc1", "\xf5", "\xff", "\xe0\x80",
                                   "\xed\xa0", "\xf0\x80", "\xf4\x90"}) {
    EXPECT_NE(encoding::detect(ascii_run() + suffix, true), TextEncoding::utf8);
  }
}

TEST(Detect, control_characters_text_uses_do_not_make_it_binary) {
  const std::string text = "\x1b[1mgr\xfc\xdf"
                           "e\x1b[0m\taus\fM\xfcnchen\r\n\x1a";
  EXPECT_TRUE(encoding::is_text(text, encoding::detect(text)));
}

/// Each of the two letters beyond ASCII and the ASCII letter after it make a
/// valid, common Big5 character.
TEST(Detect, a_few_letters_are_not_taken_for_hanzi) {
  // Maltese, "żgħira" in ISO-8859-3
  EXPECT_TRUE(
      text_encoding_is_decodable(encoding::detect("Malta hija g\xbf"
                                                  "g\xb1ira fil-Mediterran.")));
}

TEST(Detect, separators_between_fields_are_text) {
  std::string text;
  for (int i = 0; i < 20; ++i) {
    text += "35=D\x01";
    text += "a\x1f";
    text += "b\x1e";
  }
  EXPECT_EQ(encoding::detect(text), TextEncoding::utf8);
  EXPECT_EQ(encoding::detect(text + "caf\u00e9"), TextEncoding::utf8);
}

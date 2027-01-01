#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace odr::test::font {

/// Reference encryption for Type1 fixtures; the library implements decryption.
inline std::string encrypt(const std::string &plain, std::uint16_t state,
                           const std::string &prefix) {
  std::string out;
  for (const char ch : prefix + plain) {
    const auto cipher =
        static_cast<std::uint8_t>(static_cast<std::uint8_t>(ch) ^ (state >> 8));
    out += static_cast<char>(cipher);
    state = static_cast<std::uint16_t>(
        (std::uint32_t{cipher} + state) * 52845U + 22719U);
  }
  return out;
}

/// A charstring entry encoded according to /lenIV.
inline std::string charstring_entry(const std::string &name,
                                    const std::string &plain_charstring,
                                    const std::int32_t len_iv) {
  const std::string enc =
      len_iv == -1
          ? plain_charstring
          : encrypt(plain_charstring, 4330,
                    std::string(static_cast<std::size_t>(len_iv), '\0'));
  return "/" + name + " " + std::to_string(enc.size()) + " RD " + enc + " ND\n";
}

/// Type1 fixture with two glyphs and one subroutine.
inline std::string
build_type1(const std::int32_t len_iv = 4, const std::string &prefix = "wxyz",
            const std::string &glyph_b = std::string("\xf0\x0d\x0e", 3),
            const std::string &name_b = "B") {
  const std::string clear = "%!PS-AdobeFont-1.0: TestType1 001.000\n"
                            "/FontName /TestType1 def\n"
                            "/FontMatrix [0.001 0 0 0.001 0 0] readonly def\n"
                            "/FontBBox {0 -200 700 800} readonly def\n"
                            "/Encoding 256 array\n"
                            "0 1 255 {1 index exch /.notdef put} for\n"
                            "dup 65 /A put\n"
                            "dup 66 /B put\n"
                            "readonly def\n"
                            "currentdict end\n"
                            "currentfile eexec\n";

  std::string private_section = "dup /Private 16 dict dup begin\n"
                                "/lenIV " +
                                std::to_string(len_iv) +
                                " def\n/Subrs 1 array\n";
  private_section += "dup 0 ";
  {
    const std::string plain("\x0b", 1);
    const std::string subr =
        len_iv == -1
            ? plain
            : encrypt(plain, 4330,
                      std::string(static_cast<std::size_t>(len_iv), '\0'));
    private_section += std::to_string(subr.size()) + " RD " + subr + " NP\n";
  }
  private_section += "ND\n"
                     "2 index /CharStrings 2 dict dup begin\n";
  // .notdef-ish + two named glyphs. Charstring bytes are arbitrary here: the
  // parser does not interpret them, it only extracts them.
  private_section +=
      charstring_entry("A", std::string("\x8b\x8b\x0d\x0e", 4), len_iv);
  private_section += charstring_entry(name_b, glyph_b, len_iv);
  private_section += "end\nend\n";

  std::string program = clear;
  program += encrypt(private_section, 55665, prefix);
  // Trailer (would be 512 zeros + cleartomark in a real font); the parser
  // tolerates trailing data, so a short stub is enough.
  program += std::string(8, '\0');
  return program;
}

} // namespace odr::test::font

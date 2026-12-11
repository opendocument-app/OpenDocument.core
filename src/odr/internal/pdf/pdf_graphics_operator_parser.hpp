#pragma once

#include <odr/internal/pdf/pdf_object_parser.hpp>

#include <odr/logger.hpp>

#include <span>
#include <string>

namespace odr::internal::pdf {

class Dictionary;
class Object;
struct GraphicsOperator;

class GraphicsOperatorParser {
public:
  explicit GraphicsOperatorParser(std::istream &,
                                  const Logger &logger = Logger::null());

  [[nodiscard]] std::istream &in();
  [[nodiscard]] std::streambuf &sb();

  [[nodiscard]] GraphicsOperator read_operator();

private:
  // Fold an inline image's flat name/value argument run into a dictionary
  // (8.9.7); abbreviated keys are normalized to long forms downstream.
  [[nodiscard]] static Dictionary
  read_inline_image_dictionary(std::span<const Object> arguments);

  // Read the binary image data of an inline image, from just after the `ID`
  // keyword up to (excluding) its `EI` terminator (8.9.7), leaving the cursor
  // past `EI`. The dictionary fixes the byte length for unfiltered
  // device-colour images; otherwise the data is scanned for the terminator.
  [[nodiscard]] std::string
  read_inline_image_data(const Dictionary &dictionary);

  // An array operand. An operator written inside it (`[(a) 0 Tc (b)] TJ`)
  // is dropped and the rest kept, as pdf.js reads it.
  [[nodiscard]] Array read_operand_array();

  ObjectParser m_parser;
  Logger m_logger;
};

} // namespace odr::internal::pdf

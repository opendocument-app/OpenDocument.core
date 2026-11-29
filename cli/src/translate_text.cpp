#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/text.hpp>

#include <iostream>
#include <string>

using namespace odr;

int main(const int argc, char **argv) {
  if (argc < 2) {
    std::cerr << "usage: translate_text <input> [password]\n";
    return 2;
  }

  try {
    DecodedFile decoded_file = open(argv[1]);

    if (decoded_file.password_encrypted()) {
      if (argc < 3) {
        std::cerr << "error: document encrypted but no password given\n";
        return 2;
      }
      try {
        decoded_file = decoded_file.decrypt(argv[2]);
      } catch (const WrongPasswordError &) {
        std::cerr << "error: wrong password\n";
        return 1;
      }
    }

    text::translate(decoded_file, std::cout);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
  }
}

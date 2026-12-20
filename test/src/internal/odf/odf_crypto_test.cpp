#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/filesystem.hpp>
#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>
#include <odr/internal/zip/zip_file.hpp>
#include <odr/odr.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>
#include <tuple>

using namespace odr;
using namespace odr::internal;

namespace {

std::string saved(const Document &document, const std::string &password) {
  std::ostringstream out;
  document.save(out, password);
  return out.str();
}

} // namespace

TEST(OdfCrypto, every_file_is_encrypted_but_the_mimetype_and_the_manifest) {
  const std::string data =
      saved(create_document(FileType::opendocument_text), "pässword");
  const auto package = std::make_shared<MemoryFile>(data);
  const auto archive = zip::ZipFile(package).archive();
  const auto files = archive->as_filesystem();
  const auto read = [&](const std::string &path) {
    return util::stream::read(*files->open(AbsPath(path))->stream());
  };

  // [OpenDocument] part 3, 3.3: `mimetype` first and stored
  EXPECT_EQ(data.substr(30, 8), "mimetype");
  EXPECT_EQ(read("/mimetype"), "application/vnd.oasis.opendocument.text");
  EXPECT_EQ(read("/content.xml").find("office:"), std::string::npos);
  EXPECT_EQ(read("/styles.xml").find("office:"), std::string::npos);

  const DocumentFile file = open(File::from_memory(data)).as_document_file();
  EXPECT_EQ(file.encryption_state(), EncryptionState::encrypted);
  EXPECT_THROW(std::ignore = file.decrypt("password"), WrongPasswordError);
  EXPECT_TRUE(file.decrypt("pässword").document().root_element());
}

TEST(OdfCrypto, a_decrypted_document_saves_with_another_password) {
  const auto decrypted = [](const std::string &data,
                            const std::string &password) {
    return open(File::from_memory(data))
        .as_document_file()
        .decrypt(password)
        .document();
  };
  const std::string first =
      saved(create_document(FileType::opendocument_presentation), "first");
  const Document document = decrypted(first, "first");
  EXPECT_FALSE(document.is_savable());
  ASSERT_TRUE(document.is_savable(true));

  // the old encryption data must not stay beside the new
  const std::string second = saved(document, "second");
  EXPECT_THROW(std::ignore = decrypted(second, "first"), WrongPasswordError);
  EXPECT_TRUE(decrypted(second, "second").root_element().first_child());

  document.remove_password();
  const File clear = document.save_to_memory();
  EXPECT_EQ(open(clear).as_document_file().encryption_state(),
            EncryptionState::not_encrypted);
  EXPECT_TRUE(open(clear).as_document_file().document().root_element());
}

TEST(OdfCrypto, a_decrypted_package_no_longer_states_its_encryption) {
  const std::string data =
      saved(create_document(FileType::opendocument_text), "password");
  const auto files = open(File::from_memory(data))
                         .as_document_file()
                         .decrypt("password")
                         .document()
                         .as_filesystem();
  const std::string manifest =
      util::stream::read(*files.open("/META-INF/manifest.xml").stream());
  EXPECT_NE(manifest.find("content.xml"), std::string::npos);
  EXPECT_EQ(manifest.find("encryption-data"), std::string::npos);
  EXPECT_EQ(manifest.find("manifest:size"), std::string::npos);
}

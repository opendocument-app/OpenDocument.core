#pragma once

#include <odr/file.hpp>

#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace odr::internal {
class AbsPath;
} // namespace odr::internal

namespace odr::internal::pdf {
struct ParsedFile;
}

namespace odr::internal::abstract {
class Image;
class Archive;
class Document;
class Font;

class File {
public:
  virtual ~File() = default;

  [[nodiscard]] virtual FileLocation location() const noexcept = 0;
  [[nodiscard]] virtual std::size_t size() const = 0;

  /// The file name, without any directory; empty where there is none.
  [[nodiscard]] virtual std::string name() const = 0;

  [[nodiscard]] virtual std::optional<AbsPath> disk_path() const = 0;
  /// The file's bytes if it is held in memory, else nullopt.
  [[nodiscard]] virtual std::optional<std::string_view> memory_data() const = 0;

  [[nodiscard]] virtual std::unique_ptr<std::istream> stream() const = 0;

  /// Whether `stream` can read the file; false for an encrypted archive entry.
  [[nodiscard]] virtual bool is_readable() const { return true; }
};

class DecodedFile {
public:
  virtual ~DecodedFile() = default;

  [[nodiscard]] virtual std::shared_ptr<File> file() const noexcept = 0;

  [[nodiscard]] virtual FileType file_type() const noexcept = 0;
  [[nodiscard]] virtual FileCategory file_category() const noexcept = 0;
  [[nodiscard]] virtual std::string_view mimetype() const noexcept = 0;
  [[nodiscard]] virtual FileMeta file_meta() const = 0;

  [[nodiscard]] virtual bool password_encrypted() const noexcept {
    return false;
  }
  [[nodiscard]] virtual EncryptionState encryption_state() const noexcept {
    return EncryptionState::not_encrypted;
  }
  /// Whether this particular file can take annotations. Not the same question
  /// as `encryption_state()`: an owner-locked pdf opens with the empty
  /// password and reports itself unencrypted, yet still carries the `/Encrypt`
  /// that stops us appending to it.
  [[nodiscard]] virtual bool annotatable() const noexcept { return false; }
  [[nodiscard]] virtual std::shared_ptr<DecodedFile>
  decrypt([[maybe_unused]] const std::string &password) const {
    return nullptr;
  }

  [[nodiscard]] virtual bool is_decodable() const noexcept = 0;
};

class TextFile : public DecodedFile {
public:
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::text;
  }

  /// The encoding the bytes were detected as, or decoded with.
  [[nodiscard]] virtual TextEncoding encoding() const noexcept = 0;
};

class ImageFile : public DecodedFile {
public:
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::image;
  }

  [[nodiscard]] virtual std::shared_ptr<Image> image() const = 0;
};

class ArchiveFile : public DecodedFile {
public:
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::archive;
  }

  [[nodiscard]] virtual std::shared_ptr<Archive> archive() const = 0;
};

class DocumentFile : public DecodedFile {
public:
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::document;
  }

  [[nodiscard]] virtual DocumentType document_type() const = 0;

  /// The preview the package carries, `nullptr` where there is none.
  [[nodiscard]] virtual std::shared_ptr<File> thumbnail() const { return {}; }

  [[nodiscard]] virtual std::shared_ptr<Document> document() const = 0;
};

/// A csv holds a text file rather than being one: @ref document is what a
/// caller wants from it, and the plain-text view is @ref text_file. It stays
/// in @ref FileCategory::text, so the bytes are still bytes of text.
class CsvFile : public DecodedFile {
public:
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::text;
  }

  /// The same bytes as plain text, so reading them needs no reopening.
  [[nodiscard]] virtual std::shared_ptr<TextFile> text_file() const = 0;

  /// The options in use, every field resolved.
  [[nodiscard]] virtual CsvOptions options() const = 0;

  /// The same file read with @p options.
  [[nodiscard]] virtual std::shared_ptr<CsvFile>
  with_options(const CsvOptions &options) const = 0;

  /// The csv as a one-sheet spreadsheet.
  [[nodiscard]] virtual std::shared_ptr<Document> document() const = 0;
};

/// Markdown holds a text file the same way @ref CsvFile does; @ref document is
/// its prose, parsed.
class MarkdownFile : public DecodedFile {
public:
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::text;
  }

  /// The same bytes as plain text, so reading them needs no reopening.
  [[nodiscard]] virtual std::shared_ptr<TextFile> text_file() const = 0;

  /// The markdown as a text document.
  [[nodiscard]] virtual std::shared_ptr<Document> document() const = 0;
};

class PdfFile;

/// Other pdfs, by the name a payload calls them.
using PdfSources = std::map<std::string, std::shared_ptr<PdfFile>>;

class PdfFile : public DecodedFile {
public:
  [[nodiscard]] FileType file_type() const noexcept final {
    return FileType::portable_document_format;
  }
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::document;
  }
  [[nodiscard]] std::string_view mimetype() const noexcept final {
    return "application/pdf";
  }

  /// Apply `annotations`, which may name pages of those in `sources`, and write
  /// the result to `out`.
  /// @throws std::runtime_error when `annotatable()` is false.
  virtual void annotate(std::string_view annotations, const PdfSources &sources,
                        std::ostream &out, const Logger &logger) const = 0;
  /// Write the pages `edits` picks as a new file, see `odr::PdfFile`.
  /// @throws FileEncryptedError while the file still needs a password.
  virtual void export_pages(std::string_view edits, const PdfSources &sources,
                            std::ostream &out, const Logger &logger) const = 0;

  /// Empty without an `/Encrypt` that states `/P`.
  [[nodiscard]] virtual std::optional<PdfPermissions>
  permissions() const noexcept = 0;

  /// A parse of its own, for the public handles.
  /// @throws FileEncryptedError before a decrypt.
  [[nodiscard]] virtual std::shared_ptr<pdf::ParsedFile>
  parse(const Logger &logger) const = 0;
};

class FontFile : public DecodedFile {
public:
  [[nodiscard]] FileCategory file_category() const noexcept final {
    return FileCategory::font;
  }

  [[nodiscard]] virtual std::shared_ptr<Font> font() const = 0;
};

} // namespace odr::internal::abstract

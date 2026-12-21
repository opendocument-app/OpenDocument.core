#pragma once

#include <odr/definitions.hpp>
#include <odr/file.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/common/path.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>

namespace odr::internal::zip::util {
class Archive;
} // namespace odr::internal::zip::util

namespace odr::internal::abstract {
class ReadableFilesystem;
} // namespace odr::internal::abstract

namespace odr::internal {

/// The engine's adapter, `element`, and the views and editors it implements.
/// @ref Document keeps the type-specific ones that match its document type. A
/// read-only engine leaves every editor null.
struct EngineAdapters final {
  std::unique_ptr<abstract::ElementView> element;
  const abstract::SpreadsheetView *spreadsheet_view{nullptr};
  const abstract::PresentationView *presentation_view{nullptr};
  const abstract::DrawingView *drawing_view{nullptr};
  abstract::ElementEditor *element_editor{nullptr};
  abstract::SpreadsheetEditor *spreadsheet_editor{nullptr};
  abstract::PresentationEditor *presentation_editor{nullptr};
  abstract::DrawingEditor *drawing_editor{nullptr};
};

class Document : public abstract::Document {
public:
  /// @p archive is the package @p files reads from lazily, if any.
  Document(FileType file_type, DocumentType document_type,
           std::shared_ptr<abstract::ReadableFilesystem> files,
           EncryptionState encryption_state = EncryptionState::not_encrypted,
           std::shared_ptr<zip::util::Archive> archive = nullptr);
  ~Document() override;

  /// Read-only, which every engine but odf and ooxml text is.
  [[nodiscard]] bool is_editable() const noexcept override;
  [[nodiscard]] bool is_savable(bool encrypted) const noexcept override;
  void remove_password() noexcept final;
  void save(std::ostream &out) const override;
  void save(std::ostream &out, const char *password) const override;
  void release_source(const AbsPath &path) const final;

  [[nodiscard]] FileType file_type() const noexcept final;
  [[nodiscard]] DocumentType document_type() const noexcept final;
  [[nodiscard]] std::optional<std::string> locale() const override;

  [[nodiscard]] std::shared_ptr<abstract::ReadableFilesystem>
  as_filesystem() const noexcept final;

  [[nodiscard]] ElementIdentifier root_element() const override;

  [[nodiscard]] const abstract::ElementView *element_view() const override;

  [[nodiscard]] std::shared_ptr<abstract::CreatedNames>
  created_names() const noexcept final;

  [[nodiscard]] const abstract::SpreadsheetView *spreadsheet_view() const final;
  [[nodiscard]] const abstract::PresentationView *
  presentation_view() const final;
  [[nodiscard]] const abstract::DrawingView *drawing_view() const final;

  [[nodiscard]] abstract::ElementEditor *element_editor() final;
  [[nodiscard]] abstract::SpreadsheetEditor *spreadsheet_editor() final;
  [[nodiscard]] abstract::PresentationEditor *presentation_editor() final;
  [[nodiscard]] abstract::DrawingEditor *drawing_editor() final;

  /// Decoded from a package that was password-encrypted, and the password not
  /// removed. A savable engine refuses to save one without a password.
  [[nodiscard]] bool is_decrypted() const noexcept;

protected:
  FileType m_file_type{FileType::unknown};
  DocumentType m_document_type{DocumentType::unknown};
  EncryptionState m_encryption_state{EncryptionState::not_encrypted};

  std::shared_ptr<abstract::ReadableFilesystem> m_files;
  std::shared_ptr<zip::util::Archive> m_archive;

  ElementIdentifier m_root_element{null_element_id};

  void set_adapters_(EngineAdapters adapters);

  /// Puts @p data at @p path, which @ref as_filesystem serves from then on
  /// and a save writes after the package's own files.
  void add_file_(const AbsPath &path, std::string data);
  /// What @ref add_file_ put, by path.
  [[nodiscard]] const std::map<AbsPath, std::string> &added_files_() const;
  /// `<directory>/<stem><n>.<extension>` for the first `n` from 1 that names
  /// no file.
  [[nodiscard]] AbsPath free_path_(const AbsPath &directory,
                                   const std::string &stem,
                                   const std::string &extension) const;

private:
  class Overlay;
  /// shared with @ref m_overlay, which a caller of @ref as_filesystem can keep
  std::shared_ptr<std::map<AbsPath, std::string>> m_added_files{
      std::make_shared<std::map<AbsPath, std::string>>()};
  std::shared_ptr<Overlay> m_overlay;

  std::shared_ptr<abstract::CreatedNames> m_created_names{
      std::make_shared<abstract::CreatedNames>()};
  std::unique_ptr<abstract::ElementView> m_element_view;
  const abstract::SpreadsheetView *m_spreadsheet_view{nullptr};
  const abstract::PresentationView *m_presentation_view{nullptr};
  const abstract::DrawingView *m_drawing_view{nullptr};
  abstract::ElementEditor *m_element_editor{nullptr};
  abstract::SpreadsheetEditor *m_spreadsheet_editor{nullptr};
  abstract::PresentationEditor *m_presentation_editor{nullptr};
  abstract::DrawingEditor *m_drawing_editor{nullptr};
};

} // namespace odr::internal

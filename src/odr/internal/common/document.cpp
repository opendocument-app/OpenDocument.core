#include <odr/internal/common/document.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/zip/zip_util.hpp>

namespace odr::internal {

/// The package's files and those an edit added, which the package does not
/// hold yet.
class Document::Overlay final : public abstract::ReadableFilesystem {
public:
  Overlay(std::shared_ptr<abstract::ReadableFilesystem> files,
          std::shared_ptr<const std::map<AbsPath, std::string>> added)
      : m_files{std::move(files)}, m_added{std::move(added)} {}

  [[nodiscard]] bool exists(const AbsPath &path) const override {
    return m_added->contains(path) || m_files->exists(path);
  }
  [[nodiscard]] bool is_file(const AbsPath &path) const override {
    return m_added->contains(path) || m_files->is_file(path);
  }
  [[nodiscard]] bool is_directory(const AbsPath &path) const override {
    return m_files->is_directory(path);
  }
  /// The package's own files; a save writes the added ones itself.
  [[nodiscard]] std::unique_ptr<abstract::FileWalker>
  file_walker(const AbsPath &path) const override {
    return m_files->file_walker(path);
  }
  [[nodiscard]] std::shared_ptr<abstract::File>
  open(const AbsPath &path) const override {
    if (const auto added = m_added->find(path); added != m_added->end()) {
      return std::make_shared<MemoryFile>(added->second);
    }
    return m_files->open(path);
  }

private:
  std::shared_ptr<abstract::ReadableFilesystem> m_files;
  std::shared_ptr<const std::map<AbsPath, std::string>> m_added;
};

Document::Document(const FileType file_type, const DocumentType document_type,
                   std::shared_ptr<abstract::ReadableFilesystem> files,
                   const EncryptionState encryption_state,
                   std::shared_ptr<zip::util::Archive> archive)
    : m_file_type{file_type}, m_document_type{document_type},
      m_encryption_state{encryption_state}, m_files{std::move(files)},
      m_archive{std::move(archive)} {}

Document::~Document() = default;

bool Document::is_editable() const noexcept { return false; }

std::optional<std::string> Document::locale() const { return std::nullopt; }

bool Document::is_savable(const bool /*encrypted*/) const noexcept {
  return false;
}

void Document::remove_password() noexcept {
  m_encryption_state = EncryptionState::not_encrypted;
}

void Document::release_source(const AbsPath &path) const {
  if (m_archive != nullptr) {
    m_archive->release_source(path);
  }
}

void Document::save(std::ostream & /*out*/) const {
  throw UnsupportedOperation();
}

void Document::save(std::ostream & /*out*/, const char * /*password*/) const {
  throw UnsupportedOperation();
}

FileType Document::file_type() const noexcept { return m_file_type; }

DocumentType Document::document_type() const noexcept {
  return m_document_type;
}

std::shared_ptr<abstract::ReadableFilesystem>
Document::as_filesystem() const noexcept {
  if (m_overlay != nullptr) {
    return m_overlay;
  }
  return m_files;
}

void Document::add_file_(const AbsPath &path, std::string data) {
  if (m_overlay == nullptr) {
    m_overlay = std::make_shared<Overlay>(m_files, m_added_files);
  }
  (*m_added_files)[path] = std::move(data);
}

const std::map<AbsPath, std::string> &Document::added_files_() const {
  return *m_added_files;
}

AbsPath Document::free_path_(const AbsPath &directory, const std::string &stem,
                             const std::string &extension) const {
  const std::shared_ptr<abstract::ReadableFilesystem> files = as_filesystem();
  for (std::uint32_t n = 1;; ++n) {
    std::string name = stem;
    name += std::to_string(n);
    name += '.';
    name += extension;
    AbsPath path = directory.join(RelPath(name));
    if (!files->exists(path)) {
      return path;
    }
  }
}

ElementIdentifier Document::root_element() const { return m_root_element; }

const abstract::ElementView *Document::element_view() const {
  return m_element_view.get();
}

std::shared_ptr<abstract::CreatedNames>
Document::created_names() const noexcept {
  return m_created_names;
}

void Document::set_adapters_(EngineAdapters adapters) {
  m_element_view = std::move(adapters.element);
  m_spreadsheet_view = m_document_type == DocumentType::spreadsheet
                           ? adapters.spreadsheet_view
                           : nullptr;
  m_presentation_view = m_document_type == DocumentType::presentation
                            ? adapters.presentation_view
                            : nullptr;
  m_drawing_view = m_document_type == DocumentType::drawing
                       ? adapters.drawing_view
                       : nullptr;
  m_element_editor = adapters.element_editor;
  m_spreadsheet_editor = m_document_type == DocumentType::spreadsheet
                             ? adapters.spreadsheet_editor
                             : nullptr;
  m_presentation_editor = m_document_type == DocumentType::presentation
                              ? adapters.presentation_editor
                              : nullptr;
  m_drawing_editor = m_document_type == DocumentType::drawing
                         ? adapters.drawing_editor
                         : nullptr;
}

const abstract::SpreadsheetView *Document::spreadsheet_view() const {
  return m_spreadsheet_view;
}

const abstract::PresentationView *Document::presentation_view() const {
  return m_presentation_view;
}

const abstract::DrawingView *Document::drawing_view() const {
  return m_drawing_view;
}

abstract::ElementEditor *Document::element_editor() { return m_element_editor; }

abstract::SpreadsheetEditor *Document::spreadsheet_editor() {
  return m_spreadsheet_editor;
}

abstract::PresentationEditor *Document::presentation_editor() {
  return m_presentation_editor;
}

abstract::DrawingEditor *Document::drawing_editor() { return m_drawing_editor; }

bool Document::is_decrypted() const noexcept {
  return m_encryption_state == EncryptionState::decrypted;
}

} // namespace odr::internal

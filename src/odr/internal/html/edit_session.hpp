#pragma once

#include <odr/document.hpp>
#include <odr/file.hpp>

#include <odr/internal/abstract/html_service.hpp>
#include <odr/internal/common/edit_replay.hpp>

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>

namespace odr::internal::html {

/// Version-3 transactions applied one by one,
/// counted by a revision. One made on an earlier revision is rewritten to run
/// after those applied since. See `docs/design/collaborative-editing.md`
/// decision 1.
class EditSession : public abstract::HtmlEditSession {
public:
  [[nodiscard]] std::string apply(std::string_view transaction) final;
  [[nodiscard]] std::uint64_t revision() const final;

protected:
  /// Applies the ops of @p envelope, whole or not at all, and answers
  /// `{ids, inverse}`.
  virtual nlohmann::json apply_ops(const nlohmann::json &envelope) = 0;

private:
  /// How many applied transactions a late one can be transformed past.
  static constexpr std::size_t history_length = 1000;

  mutable std::mutex m_mutex;
  std::uint64_t m_revision{0};
  bool m_invalidated{false};
  /// The ops of the latest transactions as applied, oldest first.
  std::deque<nlohmann::json> m_history;
  /// Created names and their registry ids, including retired elements.
  nlohmann::json m_created = nlohmann::json::object();
};

/// The edit session of a rendered document.
class DocumentEditSession final : public EditSession {
public:
  explicit DocumentEditSession(Document document);

private:
  nlohmann::json apply_ops(const nlohmann::json &envelope) override;

  EditReplay m_replay;
};

/// The edit session of a plain file: `insertText` and `deleteText` at UTF-16
/// offsets into its whole text, which names no element. The text is the
/// lines the view shows joined by `\n`, so a `\r\n` the file ended a line
/// with becomes `\n` once an edit applies. See `docs/design/txt-editing.md`.
class TextEditSession final : public EditSession {
public:
  explicit TextEditSession(TextFile file);

private:
  nlohmann::json apply_ops(const nlohmann::json &envelope) override;

  TextFile m_file;
  std::string m_text;
};

} // namespace odr::internal::html

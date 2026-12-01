#pragma once

#include <odr/document.hpp>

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

/// The edit session of a rendered document: version-3 transactions applied
/// one by one, each whole or not at all, counted by a revision. One made on
/// an earlier revision is rewritten to run after those applied since. See
/// `docs/design/collaborative-editing.md` decision 1.
class DocumentEditSession final : public abstract::HtmlEditSession {
public:
  explicit DocumentEditSession(Document document);

  [[nodiscard]] std::string apply(std::string_view transaction) override;
  [[nodiscard]] std::uint64_t revision() const override;

private:
  /// How many applied transactions a late one can be transformed past.
  static constexpr std::size_t history_length = 1000;

  mutable std::mutex m_mutex;
  EditReplay m_replay;
  std::uint64_t m_revision{0};
  /// The ops of the latest transactions as applied, oldest first.
  std::deque<nlohmann::json> m_history;
};

} // namespace odr::internal::html

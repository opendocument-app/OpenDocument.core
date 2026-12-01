#pragma once

#include <odr/document.hpp>

#include <odr/internal/abstract/html_service.hpp>
#include <odr/internal/common/edit_replay.hpp>

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace odr::internal::html {

/// The edit session of a rendered document: version-3 transactions applied
/// one by one, each whole or not at all, counted by a revision. See
/// `docs/design/collaborative-editing.md` decision 1.
class DocumentEditSession final : public abstract::HtmlEditSession {
public:
  explicit DocumentEditSession(Document document);

  [[nodiscard]] std::string apply(std::string_view transaction) override;
  [[nodiscard]] std::uint64_t revision() const override;

private:
  mutable std::mutex m_mutex;
  EditReplay m_replay;
  std::uint64_t m_revision{0};
};

} // namespace odr::internal::html

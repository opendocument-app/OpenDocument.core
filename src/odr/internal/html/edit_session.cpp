#include <odr/internal/html/edit_session.hpp>

#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

namespace odr::internal::html {

namespace {

/// Refuses a transaction made on another revision than the session's: nothing
/// transforms one past what was applied since.
void check_base(const nlohmann::json &transaction,
                const std::uint64_t revision) {
  if (!transaction.is_object() || !transaction.contains("base")) {
    return;
  }
  const nlohmann::json &base = transaction.at("base");
  if (!base.is_number_unsigned() || base.get<std::uint64_t>() != revision) {
    throw std::invalid_argument("the transaction is based on revision " +
                                base.dump() + ", the session is at " +
                                std::to_string(revision));
  }
}

} // namespace

DocumentEditSession::DocumentEditSession(Document document)
    : m_replay{std::move(document)} {}

std::string DocumentEditSession::apply(const std::string_view transaction) {
  nlohmann::json parsed;
  try {
    parsed = nlohmann::json::parse(transaction);
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument(error.what());
  }
  std::lock_guard lock(m_mutex);
  check_base(parsed, m_revision);
  nlohmann::json result = m_replay.apply(parsed);
  result["revision"] = ++m_revision;
  return result.dump();
}

std::uint64_t DocumentEditSession::revision() const {
  std::lock_guard lock(m_mutex);
  return m_revision;
}

TextEditSession::TextEditSession(TextFile text_file)
    : m_text_file{std::move(text_file)} {}

std::string TextEditSession::apply(const std::string_view transaction) {
  std::lock_guard lock(m_mutex);
  try {
    check_base(nlohmann::json::parse(transaction), m_revision);
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument(error.what());
  }
  const std::string before = m_text_file.text();
  m_text_file.edit(transaction);
  nlohmann::json inverse = nlohmann::json::array();
  if (const std::string after = m_text_file.text(); after != before) {
    inverse.push_back(
        {{"op", "setContent"}, {"from", after}, {"text", before}});
  }
  return nlohmann::json{{"revision", ++m_revision},
                        {"ids", nlohmann::json::object()},
                        {"inverse", std::move(inverse)}}
      .dump();
}

std::uint64_t TextEditSession::revision() const {
  std::lock_guard lock(m_mutex);
  return m_revision;
}

} // namespace odr::internal::html

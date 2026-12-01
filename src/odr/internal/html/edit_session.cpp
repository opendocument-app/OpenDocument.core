#include <odr/internal/html/edit_session.hpp>

#include <odr/internal/common/edit_transform.hpp>

#include <stdexcept>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

namespace odr::internal::html {

DocumentEditSession::DocumentEditSession(Document document)
    : m_replay{std::move(document)} {}

std::string DocumentEditSession::apply(const std::string_view transaction) {
  nlohmann::json parsed;
  try {
    parsed = nlohmann::json::parse(transaction);
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument(error.what());
  }
  if (!parsed.is_object() || !parsed.contains("ops") ||
      !parsed.at("ops").is_array()) {
    throw std::invalid_argument("edit operations must be an array");
  }
  std::lock_guard lock(m_mutex);

  // a transaction made on an earlier revision is rewritten to run after the
  // ones applied since; every participant names an element by the same id,
  // so ops compare as they are
  nlohmann::json ops = parsed.at("ops");
  if (parsed.contains("base")) {
    const nlohmann::json &stated = parsed.at("base");
    if (!stated.is_number_unsigned() ||
        stated.get<std::uint64_t>() > m_revision) {
      throw std::invalid_argument("the transaction is based on revision " +
                                  stated.dump() + ", the session is at " +
                                  std::to_string(m_revision));
    }
    const auto base = stated.get<std::uint64_t>();
    if (m_revision - base > m_history.size()) {
      throw std::invalid_argument("the transaction is based on revision " +
                                  std::to_string(base) +
                                  ", older than the session keeps");
    }
    nlohmann::json since = nlohmann::json::array();
    for (std::size_t i = m_history.size() - (m_revision - base);
         i < m_history.size(); ++i) {
      for (const nlohmann::json &op : m_history[i]) {
        since.push_back(op);
      }
    }
    ops = transform(ops, since);
  }

  nlohmann::json envelope = parsed;
  envelope["ops"] = ops;
  nlohmann::json result = m_replay.apply(envelope);
  m_history.push_back(ops);
  if (m_history.size() > history_length) {
    m_history.pop_front();
  }
  result["revision"] = ++m_revision;
  result["ops"] = std::move(ops);
  return result.dump();
}

std::uint64_t DocumentEditSession::revision() const {
  std::lock_guard lock(m_mutex);
  return m_revision;
}

} // namespace odr::internal::html

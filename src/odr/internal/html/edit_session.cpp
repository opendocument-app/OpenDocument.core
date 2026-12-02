#include <odr/internal/html/edit_session.hpp>

#include <odr/internal/common/edit_transform.hpp>
#include <odr/internal/util/string_util.hpp>

#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace odr::internal::html {

std::string EditSession::apply(const std::string_view transaction) {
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
  nlohmann::json result = apply_ops(envelope);
  m_history.push_back(ops);
  if (m_history.size() > history_length) {
    m_history.pop_front();
  }
  result["revision"] = ++m_revision;
  result["ops"] = std::move(ops);
  return result.dump();
}

std::uint64_t EditSession::revision() const {
  std::lock_guard lock(m_mutex);
  return m_revision;
}

DocumentEditSession::DocumentEditSession(Document document)
    : m_replay{std::move(document)} {}

nlohmann::json DocumentEditSession::apply_ops(const nlohmann::json &envelope) {
  return m_replay.apply(envelope);
}

namespace {

/// @p text with every line ended by `\n`, as the view splits it.
std::string with_newlines(const std::string &text) {
  std::string result;
  result.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '\r') {
      result += text[i];
    } else if (i + 1 == text.size() || text[i + 1] != '\n') {
      result += '\n';
    }
  }
  return result;
}

/// The byte where UTF-16 offset @p offset of @p text falls.
std::size_t byte_of(const std::string &text, const std::uint64_t offset) {
  if (offset > util::string::string_to_u16string(text).size()) {
    throw std::invalid_argument("offset " + std::to_string(offset) +
                                " is past the end of the text");
  }
  const std::array<std::uint64_t, 1> offsets{offset};
  return util::string::utf16_offsets(text, offsets).front();
}

} // namespace

TextEditSession::TextEditSession(TextFile file)
    : m_file{std::move(file)}, m_text{with_newlines(m_file.text())} {}

nlohmann::json TextEditSession::apply_ops(const nlohmann::json &envelope) {
  if (envelope.value("version", 0) != 3) {
    throw std::invalid_argument(
        "edit envelope version " +
        envelope.value("version", nlohmann::json()).dump() +
        " is not supported, only 3 is");
  }
  std::string text = m_text;
  std::vector<nlohmann::json> inverses;
  try {
    for (const nlohmann::json &op : envelope.at("ops")) {
      const std::string name = op.at("op").get<std::string>();
      const auto offset = op.at("offset").get<std::uint64_t>();
      const auto content = op.at("text").get<std::string>();
      const std::size_t at = byte_of(text, offset);
      if (name == "insertText") {
        text.insert(at, content);
      } else if (name == "deleteText") {
        if (text.compare(at, content.size(), content) != 0) {
          throw std::invalid_argument("the text at " + std::to_string(offset) +
                                      " is not what deleteText deletes");
        }
        text.erase(at, content.size());
      } else {
        throw std::invalid_argument("unknown operation " + name);
      }
      nlohmann::json inverse = op;
      inverse["op"] = name == "insertText" ? "deleteText" : "insertText";
      inverses.push_back(std::move(inverse));
    }
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument(error.what());
  }
  m_file.edit(nlohmann::json{
      {"version", 3},
      {"ops", {{{"op", "setContent"}, {"from", m_text}, {"text", text}}}}}
                  .dump());
  m_text = std::move(text);
  nlohmann::json inverse = nlohmann::json::array();
  for (auto it = inverses.rbegin(); it != inverses.rend(); ++it) {
    inverse.push_back(std::move(*it));
  }
  return {{"ids", nlohmann::json::object()}, {"inverse", std::move(inverse)}};
}

} // namespace odr::internal::html

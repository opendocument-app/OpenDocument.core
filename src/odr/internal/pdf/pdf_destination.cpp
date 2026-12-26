#include <odr/internal/pdf/pdf_destination.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>

#include <odr/logger.hpp>

#include <exception>
#include <new>
#include <set>
#include <utility>

namespace odr::internal::pdf {

namespace {

/// Null for an object that does not read, so the other names still work.
Object resolved(DocumentParser &parser, const Object &object) {
  try {
    return parser.resolve_object_copy(object);
  } catch (const std::bad_alloc &) {
    throw;
  } catch (const std::exception &e) {
    ODR_WARNING(parser.logger(),
                "pdf: named destinations are left out: " << e.what());
    return Object();
  }
}

/// Walk a destination name tree (`Names` leaf pairs, `Kids` intermediates),
/// depth-guarded and each of `nodes` once, collecting `name -> dest` into
/// `out`.
void collect_name_tree(DocumentParser &parser, const Object &node_ref,
                       std::map<std::string, Object> &out,
                       std::set<ObjectReference> &nodes, const int depth) {
  if (depth > 50 || (node_ref.is_reference() &&
                     !nodes.insert(node_ref.as_reference()).second)) {
    return;
  }
  const Object node = resolved(parser, node_ref);
  if (!node.is_dictionary()) {
    return;
  }
  const Dictionary &dictionary = node.as_dictionary();
  const Object names = resolved(parser, dictionary.get("Names"));
  if (names.is_array()) {
    const Array &pairs = names.as_array();
    for (std::size_t i = 0; i + 1 < pairs.size(); i += 2) {
      const Object key = resolved(parser, pairs[i]);
      if (key.is_string()) {
        out.emplace(key.as_string(), pairs[i + 1]);
      }
    }
  }
  const Object kids = resolved(parser, dictionary.get("Kids"));
  if (kids.is_array()) {
    for (const Object &kid : kids.as_array()) {
      collect_name_tree(parser, kid, out, nodes, depth + 1);
    }
  }
}

} // namespace

Destinations::Destinations(DocumentParser &parser, const Document &document)
    : m_parser{&parser} {
  if (document.catalog == nullptr ||
      !document.catalog->object.is_dictionary()) {
    return;
  }
  const Dictionary &catalog = document.catalog->object.as_dictionary();
  const Object dests = resolved(parser, catalog.get("Dests"));
  if (dests.is_dictionary()) {
    for (const auto &[key, value] : dests.as_dictionary()) {
      m_named.emplace(key, value);
    }
  }
  const Object names = resolved(parser, catalog.get("Names"));
  if (names.is_dictionary()) {
    std::set<ObjectReference> nodes;
    collect_name_tree(parser, names.as_dictionary().get("Dests"), m_named,
                      nodes, 0);
  }
}

std::optional<Array> Destinations::resolve(Object destination) const {
  destination = m_parser->resolve_object_copy(std::move(destination));
  if (destination.is_string()) {
    const auto it = m_named.find(destination.as_string());
    if (it == m_named.end()) {
      return std::nullopt;
    }
    destination = m_parser->resolve_object_copy(it->second);
  }
  if (destination.is_dictionary()) {
    destination =
        m_parser->resolve_object_copy(destination.as_dictionary().get("D"));
  }
  if (!destination.is_array() || destination.as_array().empty() ||
      !destination.as_array()[0].is_reference()) {
    return std::nullopt;
  }
  return std::move(destination).as_array();
}

} // namespace odr::internal::pdf

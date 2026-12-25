#pragma once

#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_object.hpp>

#include <cstdint>
#include <iosfwd>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace odr::internal::pdf {

/// Takes the objects of a file being written.
class ObjectSink {
public:
  virtual ~ObjectSink() = default;

  /// An id no other object has.
  [[nodiscard]] virtual ObjectReference mint_object() = 0;
  virtual void set_object(const ObjectReference &reference, Object object) = 0;
  /// `/Length` is computed; the caller supplies any `/Filter` and the matching
  /// pre-encoded bytes.
  virtual void set_stream_object(const ObjectReference &reference,
                                 Dictionary dictionary, std::string stream) = 0;
};

/// New and changed objects on top of the file a `DocumentParser` read.
class ObjectUpdate : public ObjectSink {
public:
  explicit ObjectUpdate(DocumentParser &parser);

  /// The parser the update is being written against.
  [[nodiscard]] DocumentParser &parser() const noexcept { return *m_parser; }

  /// An id past every one the file uses.
  [[nodiscard]] ObjectReference mint_object() override;

  /// Write `object` at `reference`, overriding what the file has there. Keeps
  /// the generation; 7.5.6 raises it only where a freed id is reused.
  void set_object(const ObjectReference &reference, Object object) override;
  void set_stream_object(const ObjectReference &reference,
                         Dictionary dictionary, std::string stream) override;

  [[nodiscard]] std::size_t size() const noexcept { return m_entries.size(); }

  /// What this update writes at `reference`; null where it writes nothing.
  [[nodiscard]] const Object *written(const ObjectReference &reference) const;

  /// The object at `reference`, as this update writes it, else as the file has
  /// it.
  [[nodiscard]] const Object &read(const ObjectReference &reference) const;
  /// Its stream, still encoded; none for an object without one.
  [[nodiscard]] std::optional<std::string>
  read_stream(const ObjectReference &reference) const;

protected:
  struct Entry {
    Object object;
    std::optional<std::string> stream;
  };

  [[nodiscard]] const std::map<ObjectReference, Entry> &
  entries() const noexcept {
    return m_entries;
  }

private:
  void set_entry(const ObjectReference &reference, Entry entry);

  DocumentParser *m_parser{nullptr};
  std::map<ObjectReference, Entry> m_entries;
  std::uint64_t m_next_id{0};
};

/// Appends an incremental update (ISO 32000-1 7.5.6) to the file a
/// `DocumentParser` read. The source is copied, never re-serialized.
class IncrementalWriter final : public ObjectUpdate {
public:
  /// @throws std::runtime_error for a file that cannot take one: recovered
  ///         cross-reference table, or encrypted.
  explicit IncrementalWriter(DocumentParser &parser);

  /// Copy and append, restoring the parser position even on failure.
  void write(std::ostream &out) const;

private:
  /// `/Root`, `/Info` and `/ID` from the source, plus `/Size` and `/Prev`.
  [[nodiscard]] Dictionary build_trailer(std::uint64_t size,
                                         std::string_view revision_seed) const;

  /// Resolved in the constructor, which rejects a file lacking them.
  std::uint32_t m_previous_xref_position{0};
  DocumentParser::XrefKind m_xref_kind{DocumentParser::XrefKind::table};
};

/// Writes a file of its own, each object as soon as it is set.
class FileWriter final : public ObjectSink {
public:
  explicit FileWriter(std::ostream &out);

  [[nodiscard]] ObjectReference mint_object() override;
  /// @throws std::logic_error for an id that is not minted or set already.
  void set_object(const ObjectReference &reference, Object object) override;
  void set_stream_object(const ObjectReference &reference,
                         Dictionary dictionary, std::string stream) override;

  /// The cross-reference table and the trailer; nothing may follow.
  void finish(const ObjectReference &root,
              const std::optional<ObjectReference> &info);

private:
  void write_object(const ObjectReference &reference, const Object &object,
                    const std::string *stream);
  void put(std::string_view bytes);

  std::ostream *m_out{nullptr};
  std::uint64_t m_position{0};
  /// By id less one; none for an id only minted.
  std::vector<std::optional<std::uint32_t>> m_offsets;
  /// Of all that is written, for the `/ID`.
  std::string m_digest;
};

} // namespace odr::internal::pdf

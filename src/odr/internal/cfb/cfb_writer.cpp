#include <odr/internal/cfb/cfb_writer.hpp>

#include <odr/internal/cfb/cfb_impl.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

namespace odr::internal::cfb {

namespace {

using impl::CompoundFileEntry;
using impl::CompoundFileHeader;
using impl::NullId;
using impl::Sector;

constexpr std::size_t sector_size = 512;
constexpr std::size_t mini_sector_size = 64;
constexpr std::size_t mini_stream_cutoff = 4096;
constexpr std::size_t ids_per_sector = sector_size / sizeof(Sector);
constexpr std::size_t header_difat_size =
    std::tuple_size_v<decltype(CompoundFileHeader::header_difat)>;

// [MS-CFB] 2.1
constexpr Sector difat_sector = 0xFFFFFFFC;
constexpr Sector fat_sector = 0xFFFFFFFD;
constexpr Sector end_of_chain = 0xFFFFFFFE;
constexpr Sector free_sector = 0xFFFFFFFF;

constexpr std::size_t units(const std::size_t size, const std::size_t unit) {
  return (size + unit - 1) / unit;
}

void pad(std::string &data, const std::size_t unit) {
  data.resize(units(data.size(), unit) * unit, '\0');
}

/// Appends a chain of @p count consecutive ids and returns its first.
Sector append_chain(std::vector<Sector> &table, const std::size_t count) {
  if (count == 0) {
    return end_of_chain;
  }
  const auto first = static_cast<Sector>(table.size());
  for (std::size_t i = 1; i < count; ++i) {
    table.push_back(static_cast<Sector>(first + i));
  }
  table.push_back(end_of_chain);
  return first;
}

void write_ids(std::ostream &out, std::vector<Sector> ids,
               const Sector padding) {
  ids.resize(units(ids.size(), ids_per_sector) * ids_per_sector, padding);
  out.write(reinterpret_cast<const char *>(ids.data()),
            static_cast<std::streamsize>(ids.size() * sizeof(Sector)));
}

/// [MS-CFB] 2.6.4: the shorter name first, then by upper case.
bool name_less(const std::u16string &a, const std::u16string &b) {
  if (a.size() != b.size()) {
    return a.size() < b.size();
  }
  const auto upper = [](const char16_t c) {
    return c >= u'a' && c <= u'z' ? static_cast<char16_t>(c - u'a' + u'A') : c;
  };
  return std::ranges::lexicographical_compare(a, b, {}, upper, upper);
}

class Directory final {
public:
  explicit Directory(const std::vector<WriteEntry> &entries) {
    m_entries.push_back(make_entry(u"Root Entry", 5));
    m_streams.push_back(nullptr);
    add_children(0, entries);
  }

  /// Parallel to @ref streams, which is null for a storage.
  [[nodiscard]] std::vector<CompoundFileEntry> &entries() { return m_entries; }
  [[nodiscard]] const std::vector<const std::string *> &streams() const {
    return m_streams;
  }

private:
  std::vector<CompoundFileEntry> m_entries;
  std::vector<const std::string *> m_streams;

  static CompoundFileEntry make_entry(const std::u16string &name,
                                      const std::uint8_t type) {
    CompoundFileEntry entry{};
    if (name.empty() || name.size() >= entry.name.size()) {
      throw std::invalid_argument("bad compound file entry name");
    }
    std::ranges::copy(name, entry.name.begin());
    entry.name_len =
        static_cast<std::uint16_t>((name.size() + 1) * sizeof(char16_t));
    entry.type = type;
    entry.color_flag = 1;
    entry.left_sibling_id = NullId;
    entry.right_sibling_id = NullId;
    entry.child_id = NullId;
    return entry;
  }

  void add_children(const std::size_t parent,
                    const std::vector<WriteEntry> &children) {
    std::vector<std::pair<std::u16string, const WriteEntry *>> sorted;
    sorted.reserve(children.size());
    for (const WriteEntry &child : children) {
      sorted.emplace_back(util::string::string_to_u16string(child.name),
                          &child);
    }
    std::ranges::sort(sorted, name_less, &decltype(sorted)::value_type::first);

    const std::size_t first = m_entries.size();
    for (const auto &[name, child] : sorted) {
      m_entries.push_back(make_entry(name, child->is_storage ? 1 : 2));
      m_streams.push_back(child->is_storage ? nullptr : &child->data);
    }
    // the levels that are full are black, and the one that is not is red
    const int black_levels = std::bit_width(sorted.size() + 1) - 1;
    m_entries[parent].child_id =
        link(first, first + sorted.size(), black_levels);
    for (std::size_t i = 0; i < sorted.size(); ++i) {
      if (sorted[i].second->is_storage) {
        add_children(first + i, sorted[i].second->children);
      }
    }
  }

  /// Links the sorted entries of `[begin, end)` as a balanced tree.
  std::uint32_t link(const std::size_t begin, const std::size_t end,
                     const int black_levels) {
    if (begin == end) {
      return NullId;
    }
    const std::size_t middle = begin + (end - begin) / 2;
    const std::uint32_t left = link(begin, middle, black_levels - 1);
    const std::uint32_t right = link(middle + 1, end, black_levels - 1);
    m_entries[middle].left_sibling_id = left;
    m_entries[middle].right_sibling_id = right;
    m_entries[middle].color_flag = black_levels > 0 ? 1 : 0;
    return static_cast<std::uint32_t>(middle);
  }
};

} // namespace

WriteEntry WriteEntry::stream(std::string name, std::string data) {
  return {.name = std::move(name),
          .data = std::move(data),
          .children = {},
          .is_storage = false};
}

WriteEntry WriteEntry::storage(std::string name,
                               std::vector<WriteEntry> children) {
  return {.name = std::move(name),
          .data = {},
          .children = std::move(children),
          .is_storage = true};
}

void write(std::ostream &out, const std::vector<WriteEntry> &entries) {
  Directory directory(entries);

  // The sectors in file order: the large streams, the mini stream, the mini
  // FAT, the directory, the FAT and the DIFAT.
  std::vector<Sector> fat;
  std::vector<Sector> mini_fat;
  std::string mini_stream;
  std::vector<const std::string *> large;
  std::uint64_t total = 0;
  for (std::size_t i = 0; i < directory.entries().size(); ++i) {
    const std::string *data = directory.streams()[i];
    if (data == nullptr) {
      continue;
    }
    total += data->size();
    // [MS-CFB] 2.6.1: version 3 limits a stream to 2 GB; leave room for tables
    if (total > 0x7F000000) {
      throw std::invalid_argument("too much data for a compound file");
    }
    CompoundFileEntry &entry = directory.entries()[i];
    entry.size = data->size();
    if (data->size() >= mini_stream_cutoff) {
      entry.start_sector_location =
          append_chain(fat, units(data->size(), sector_size));
      large.push_back(data);
    } else {
      entry.start_sector_location =
          append_chain(mini_fat, units(data->size(), mini_sector_size));
      mini_stream += *data;
      pad(mini_stream, mini_sector_size);
    }
  }
  CompoundFileEntry &root = directory.entries().front();
  root.size = mini_stream.size();
  root.start_sector_location =
      append_chain(fat, units(mini_stream.size(), sector_size));
  pad(mini_stream, sector_size);

  CompoundFileHeader header{};
  std::memcpy(header.signature.data(), impl::CompoundFileReader::MAGIC,
              header.signature.size());
  header.minor_version = 0x3E;
  header.major_version = 3;
  header.byte_order = 0xFFFE;
  header.sector_shift = 9;
  header.mini_sector_shift = 6;
  header.mini_stream_cutoff_size = mini_stream_cutoff;
  header.num_mini_fat_sector =
      static_cast<std::uint32_t>(units(mini_fat.size(), ids_per_sector));
  header.first_mini_fat_sector_location =
      append_chain(fat, header.num_mini_fat_sector);

  std::string directory_data(
      reinterpret_cast<const char *>(directory.entries().data()),
      directory.entries().size() * sizeof(CompoundFileEntry));
  while (directory_data.size() % sector_size != 0) {
    // [MS-CFB] 2.6.3: an unallocated entry is zero but for its ids
    CompoundFileEntry unused{};
    unused.left_sibling_id = NullId;
    unused.right_sibling_id = NullId;
    unused.child_id = NullId;
    directory_data.append(reinterpret_cast<const char *>(&unused),
                          sizeof(unused));
  }
  header.first_directory_sector_location =
      append_chain(fat, units(directory_data.size(), sector_size));

  // the FAT also maps itself and the DIFAT, whose last id names the next sector
  const std::size_t mapped = fat.size();
  std::size_t num_fat = 0;
  std::size_t num_difat = 0;
  while (num_fat < units(mapped + num_fat + num_difat, ids_per_sector)) {
    num_fat = units(mapped + num_fat + num_difat, ids_per_sector);
    num_difat = num_fat > header_difat_size
                    ? units(num_fat - header_difat_size, ids_per_sector - 1)
                    : 0;
  }
  std::vector<Sector> fat_locations;
  fat_locations.reserve(num_fat);
  for (std::size_t i = 0; i < num_fat; ++i) {
    fat_locations.push_back(static_cast<Sector>(mapped + i));
  }
  fat.insert(fat.end(), num_fat, fat_sector);
  fat.insert(fat.end(), num_difat, difat_sector);

  header.num_fat_sector = static_cast<std::uint32_t>(num_fat);
  header.num_difat_sector = static_cast<std::uint32_t>(num_difat);
  header.first_difat_sector_location =
      num_difat == 0 ? end_of_chain : static_cast<Sector>(mapped + num_fat);
  header.header_difat.fill(free_sector);
  std::span<const Sector> difat = fat_locations;
  const std::size_t in_header = std::min(difat.size(), header_difat_size);
  std::ranges::copy(difat.first(in_header), header.header_difat.begin());
  difat = difat.subspan(in_header);

  const auto write_padded = [&out](const std::string_view data) {
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    const std::string padding(
        units(data.size(), sector_size) * sector_size - data.size(), '\0');
    out.write(padding.data(), static_cast<std::streamsize>(padding.size()));
  };
  out.write(reinterpret_cast<const char *>(&header), sizeof(header));
  for (const std::string *data : large) {
    write_padded(*data);
  }
  write_padded(mini_stream);
  write_ids(out, std::move(mini_fat), free_sector);
  write_padded(directory_data);
  write_ids(out, std::move(fat), free_sector);
  for (std::size_t i = 0; i < num_difat; ++i) {
    const std::size_t count = std::min(difat.size(), ids_per_sector - 1);
    std::vector<Sector> ids(difat.begin(),
                            difat.begin() + static_cast<std::ptrdiff_t>(count));
    difat = difat.subspan(count);
    ids.resize(ids_per_sector - 1, free_sector);
    ids.push_back(i + 1 == num_difat
                      ? end_of_chain
                      : static_cast<Sector>(mapped + num_fat + i + 1));
    write_ids(out, std::move(ids), free_sector);
  }
}

} // namespace odr::internal::cfb

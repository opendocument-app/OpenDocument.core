#include <odr/internal/open_strategy.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/logger.hpp>
#include <odr/odr.hpp>

#include <odr/internal/abstract/archive.hpp>
#include <odr/internal/cfb/cfb_file.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/image_file.hpp>
#include <odr/internal/common/media_file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/csv/csv_file.hpp>
#include <odr/internal/encoding/detect.hpp>
#include <odr/internal/font/font_file.hpp>
#include <odr/internal/iwork/iwork_file.hpp>
#include <odr/internal/json/json_file.hpp>
#include <odr/internal/libarchive/libarchive_file.hpp>
#include <odr/internal/magic.hpp>
#include <odr/internal/markdown/markdown_file.hpp>
#include <odr/internal/odf/odf_file.hpp>
#include <odr/internal/odf/odf_flat_file.hpp>
#include <odr/internal/oldms/oldms_file.hpp>
#include <odr/internal/ooxml/ooxml_file.hpp>
#include <odr/internal/pdf/pdf_file.hpp>
#include <odr/internal/rtf/rtf_file.hpp>
#include <odr/internal/svg/svg_file.hpp>
#include <odr/internal/svm/svm_file.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/xml/xml_file.hpp>
#include <odr/internal/zip/zip_file.hpp>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>

namespace odr::internal {

namespace {

/// Orders by position in @p priority; anything not listed sorts last.
template <typename T> auto priority_comparator(const std::vector<T> &priority) {
  return [&priority](const T &a, const T &b) {
    const auto a_it = std::ranges::find(priority, a);
    const auto b_it = std::ranges::find(priority, b);

    if (b_it == std::ranges::end(priority)) {
      return a_it != std::ranges::end(priority);
    }
    if (a_it == std::ranges::end(priority)) {
      return false;
    }
    return a_it < b_it;
  };
}

/// The type @p file's name claims that no content probe can produce
/// (`detect_by_content == false`), or `unknown`. A name only ever adds a
/// candidate the bytes already allow — it never claims them.
FileType file_type_by_name(const abstract::File &file) {
  const std::string name = file.name();
  if (name.empty()) {
    return FileType::unknown;
  }
  const FileType type = file_type_by_file_extension(RelPath(name).extension());
  return capabilities_by_file_type(type).detect_by_content ? FileType::unknown
                                                           : type;
}

/// Readers take a pdf header within these first bytes (ISO 32000-1 annex H,
/// note 13).
constexpr std::size_t pdf_prefix_size = 1024;

/// The pdf in @p file where other data comes before its header, such as a saved
/// HTTP response header; null where the first @p size bytes hold none.
std::unique_ptr<pdf::PdfFile>
open_pdf_past_prefix(const std::shared_ptr<abstract::File> &file,
                     const std::size_t size = pdf_prefix_size) {
  if (!util::stream::read(*file->stream(), size).contains("%PDF-")) {
    return nullptr;
  }
  try {
    auto result = std::make_unique<pdf::PdfFile>(file);
    // the parser recovers from anything, also a text that names the header
    const FileMeta meta = result->file_meta();
    return meta.entry_count.has_value() || meta.password_encrypted
               ? std::move(result)
               : nullptr;
  } catch (...) {
    return nullptr;
  }
}

/// Whether @p file is the ooxml that was asked for. An encrypted one names no
/// inner type until it is decrypted, so it answers for whichever was asked.
bool is_the_requested_ooxml(const ooxml::OfficeOpenXmlFile &file,
                            const FileType as) {
  return file.file_type() == as ||
         file.file_type() == FileType::office_open_xml_encrypted;
}

/// Decodes @p file as exactly @p as, or throws the format's "not a ..."
/// exception (@ref UnsupportedFileType for a type we cannot decode at all).
std::unique_ptr<abstract::DecodedFile>
open_file_as(const std::shared_ptr<abstract::File> &file, const FileType as,
             const DecodeOptions &options, const Logger &logger) {
  if (as == FileType::opendocument_text ||
      as == FileType::opendocument_presentation ||
      as == FileType::opendocument_spreadsheet ||
      as == FileType::opendocument_graphics) {
    ODR_VERBOSE(logger, "open as odf");
    try {
      auto zip_file = std::make_unique<zip::ZipFile>(file);
      auto filesystem = zip_file->archive()->as_filesystem();
      auto odf_file = std::make_unique<odf::OpenDocumentFile>(
          filesystem, zip_file->zip(), file);
      if (odf_file->file_type() == as) {
        return odf_file;
      }
      ODR_VERBOSE(logger, "odf is a different document type");
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as odf");
    }

    try {
      ODR_VERBOSE(logger, "try open as flat odf");
      const xml::XmlFile xml_file(std::make_shared<text::TextFile>(file));
      auto flat_file = std::make_unique<odf::FlatOpenDocumentFile>(xml_file);
      if (flat_file->file_type() == as) {
        return flat_file;
      }
      ODR_VERBOSE(logger, "flat odf is a different document type");
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as flat odf");
    }
    throw NoOpenDocumentFile();
  }

  if (as == FileType::iwork_pages || as == FileType::iwork_keynote ||
      as == FileType::iwork_numbers) {
    ODR_VERBOSE(logger, "open as iwork");
    try {
      auto zip_file = std::make_unique<zip::ZipFile>(file);
      auto filesystem = zip_file->archive()->as_filesystem();
      auto iwork_file =
          std::make_unique<iwork::IworkFile>(filesystem, file, as);
      if (iwork_file->file_type() == as) {
        return iwork_file;
      }
      ODR_VERBOSE(logger, "iwork is a different document type");
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as iwork");
    }
    throw NoIworkFile();
  }

  if (as == FileType::office_open_xml_document ||
      as == FileType::office_open_xml_presentation ||
      as == FileType::office_open_xml_workbook ||
      as == FileType::office_open_xml_encrypted) {
    ODR_VERBOSE(logger, "open as ooxml");
    try {
      auto zip_file = std::make_unique<zip::ZipFile>(file);
      auto filesystem = zip_file->archive()->as_filesystem();
      auto ooxml_file = std::make_unique<ooxml::OfficeOpenXmlFile>(
          filesystem, zip_file->zip(), file);
      if (is_the_requested_ooxml(*ooxml_file, as)) {
        return ooxml_file;
      }
      ODR_VERBOSE(logger, "ooxml zip is a different document type");
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as ooxml zip");
    }
    try {
      auto cfb_file = std::make_unique<cfb::CfbFile>(file);
      auto filesystem = cfb_file->archive()->as_filesystem();
      auto ooxml_file =
          std::make_unique<ooxml::OfficeOpenXmlFile>(filesystem, nullptr, file);
      if (is_the_requested_ooxml(*ooxml_file, as)) {
        return ooxml_file;
      }
      ODR_VERBOSE(logger, "ooxml cfb is a different document type");
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as ooxml cfb");
    }
    throw NoOfficeOpenXmlFile();
  }

  if (as == FileType::legacy_word_document ||
      as == FileType::legacy_powerpoint_presentation ||
      as == FileType::legacy_excel_worksheets) {
    ODR_VERBOSE(logger, "open as legacy ms");
    try {
      auto cfb_file = std::make_unique<cfb::CfbFile>(file);
      auto filesystem = cfb_file->archive()->as_filesystem();
      auto oldms_file =
          std::make_unique<oldms::LegacyMicrosoftFile>(filesystem, file);
      if (oldms_file->file_type() == as) {
        return oldms_file;
      }
      ODR_VERBOSE(logger, "legacy ms is a different document type");
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as legacy ms");
    }
    throw NoLegacyMicrosoftFile();
  }

  if (as == FileType::portable_document_format) {
    ODR_VERBOSE(logger, "open as pdf");
    try {
      return std::make_unique<pdf::PdfFile>(file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as pdf");
    }
    throw NoPdfFile();
  }

  if (as == FileType::rich_text_format) {
    ODR_VERBOSE(logger, "open as rtf");
    try {
      return std::make_unique<rtf::RtfFile>(file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as rtf");
    }
    throw NoRtfFile();
  }

  if (as == FileType::starview_metafile) {
    ODR_VERBOSE(logger, "open as svm");
    try {
      return std::make_unique<svm::SvmFile>(file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as svm");
    }
    throw NoSvmFile();
  }

  if (as == FileType::scalable_vector_graphics) {
    ODR_VERBOSE(logger, "open as svg");
    try {
      auto text = std::make_shared<text::TextFile>(file);
      return std::make_unique<svg::SvgFile>(
          std::make_shared<xml::XmlFile>(text));
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as svg");
    }
    throw NoSvgFile();
  }

  // no decoder below: the bytes go to the browser as they are, so only the
  // category has to be right
  const FileCategory category = file_category_by_file_type(as);
  if (category == FileCategory::image) {
    ODR_VERBOSE(logger, "open as image");
    return std::make_unique<ImageFile>(file, as);
  }
  if (category == FileCategory::audio || category == FileCategory::video) {
    ODR_VERBOSE(logger, "open as media");
    return std::make_unique<MediaFile>(file, as);
  }

  if (as == FileType::truetype_font || as == FileType::opentype_font) {
    ODR_VERBOSE(logger, "open as font");
    try {
      return std::make_unique<font::FontFile>(file, as);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as font");
    }
    throw NoFontFile();
  }

  if (as == FileType::text_file) {
    ODR_VERBOSE(logger, "open as text file");
    try {
      return std::make_unique<text::TextFile>(file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as text file");
    }
    throw NoTextFile();
  }

  if (as == FileType::comma_separated_values) {
    ODR_VERBOSE(logger, "open as csv");
    try {
      return std::make_unique<csv::CsvFile>(file, options.csv);
    } catch (const std::invalid_argument &) {
      // an incoherent dialect is a caller mistake, not "these bytes are not a
      // csv" - saying the latter would send them looking at the file
      throw;
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as csv");
    }
    throw NoCsvFile();
  }

  if (as == FileType::javascript_object_notation) {
    ODR_VERBOSE(logger, "open as json");
    try {
      auto text = std::make_shared<text::TextFile>(file);
      return std::make_unique<json::JsonFile>(text);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as json");
    }
    throw NoJsonFile();
  }

  if (as == FileType::markdown) {
    ODR_VERBOSE(logger, "open as markdown");
    // md4c is total, so only the text reading can fail here
    try {
      auto text = std::make_shared<text::TextFile>(file);
      return std::make_unique<markdown::MarkdownFile>(std::move(text));
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as markdown");
    }
    throw NoMarkdownFile();
  }

  if (as == FileType::xml) {
    ODR_VERBOSE(logger, "open as xml");
    try {
      auto text = std::make_shared<text::TextFile>(file);
      return std::make_unique<xml::XmlFile>(text);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as xml");
    }
    throw NoXmlFile();
  }

  if (as == FileType::zip) {
    ODR_VERBOSE(logger, "open as zip");
    try {
      return std::make_unique<zip::ZipFile>(file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as zip");
    }
    throw NoZipFile();
  }

  if (as == FileType::compound_file_binary_format) {
    ODR_VERBOSE(logger, "open as cfb");
    try {
      return std::make_unique<cfb::CfbFile>(file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as cfb");
    }
    throw NoCfbFile();
  }

  if (libarchive::LibarchiveFile::reads(as)) {
    ODR_VERBOSE(logger, "open as " << file_type_to_string(as));
    try {
      return std::make_unique<libarchive::LibarchiveFile>(file, as);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as " << file_type_to_string(as));
    }
    throw NoArchiveFile();
  }

  ODR_ERROR(logger, "unsupported file type " << file_type_to_string(as));
  throw UnsupportedFileType(as);
}

} // namespace

std::vector<FileType>
open_strategy::list_file_types(const std::shared_ptr<abstract::File> &file,
                               const Logger &logger) {
  if (file == nullptr) {
    throw NullPointerError("file");
  }
  std::vector<FileType> result;

  auto file_type = magic::file_type(*file);
  ODR_VERBOSE(logger,
              "magic determined file type " << file_type_to_string(file_type));

  if (file_type == FileType::zip) {
    ODR_VERBOSE(logger, "open as zip");

    // a container the magic promised but that does not open is just another
    // failed probe here — the callers degrade on an empty result
    try {
      zip::ZipFile zip_file(file);
      result.push_back(FileType::zip);

      auto filesystem = zip_file.archive()->as_filesystem();

      try {
        ODR_VERBOSE(logger, "try open as odf");
        result.push_back(odf::OpenDocumentFile(filesystem).file_type());
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as odf");
      }

      try {
        ODR_VERBOSE(logger, "try open as ooxml");
        result.push_back(ooxml::OfficeOpenXmlFile(filesystem).file_type());
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as ooxml");
      }

      try {
        ODR_VERBOSE(logger, "try open as iwork");
        result.push_back(iwork::IworkFile(filesystem).file_type());
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as iwork");
      }
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as zip");
    }
  } else if (file_type == FileType::compound_file_binary_format) {
    ODR_VERBOSE(logger, "open as cbf");

    try {
      cfb::CfbFile cfb_file(file);
      result.push_back(FileType::compound_file_binary_format);

      auto filesystem = cfb_file.archive()->as_filesystem();

      try {
        ODR_VERBOSE(logger, "try open as legacy ms");
        result.push_back(oldms::LegacyMicrosoftFile(filesystem).file_type());
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as legacy ms");
      }

      try {
        ODR_VERBOSE(logger, "try open as ooxml");
        result.push_back(ooxml::OfficeOpenXmlFile(filesystem).file_type());
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as ooxml");
      }
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as cfb");
    }
  } else if (libarchive::LibarchiveFile::reads(file_type)) {
    try {
      ODR_VERBOSE(logger, "try open as " << file_type_to_string(file_type));
      result.push_back(libarchive::LibarchiveFile(file, file_type).file_type());
    } catch (...) {
      ODR_VERBOSE(logger,
                  "failed to open as " << file_type_to_string(file_type));
    }
  } else if (file_type == FileType::starview_metafile) {
    try {
      ODR_VERBOSE(logger, "try open as svm");
      result.push_back(svm::SvmFile(file).file_type());
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as svm");
    }
  } else if (file_type == FileType::unknown &&
             open_pdf_past_prefix(file) != nullptr) {
    ODR_VERBOSE(logger, "pdf with data before its header");
    result.push_back(FileType::portable_document_format);
  } else if (file_type == FileType::unknown) {
    try {
      ODR_VERBOSE(logger, "try open as text");

      auto text = std::make_shared<text::TextFile>(file);
      result.push_back(FileType::text_file);

      try {
        ODR_VERBOSE(logger, "try open as csv");
        result.push_back(csv::CsvFile(text).file_type());
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as csv");
      }

      try {
        ODR_VERBOSE(logger, "try open as json");
        result.push_back(json::JsonFile(text).file_type());
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as json");
      }

      // neither an svg nor a flat odf has a signature; only the xml root
      // element tells them from plain xml, so both readings are reported
      try {
        ODR_VERBOSE(logger, "try open as xml");
        auto xml_file = std::make_shared<xml::XmlFile>(text);
        result.push_back(xml_file->file_type());

        if (svg::is_svg_file(*xml_file)) {
          ODR_VERBOSE(logger, "open as svg");
          result.push_back(svg::SvgFile(xml_file).file_type());
        } else if (odf::is_flat_opendocument_file(*xml_file)) {
          ODR_VERBOSE(logger, "open as flat odf");
          result.push_back(odf::FlatOpenDocumentFile(*xml_file).file_type());
        }
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as xml");
      }

      // last, so it outranks the probes: markdown has no signature and every
      // text file is valid markdown, leaving the name the only thing that can
      // say so
      if (const FileType by_name = file_type_by_name(*file);
          by_name != FileType::unknown) {
        ODR_VERBOSE(logger,
                    "name says " << file_type_to_string(by_name) << ", adding");
        result.push_back(by_name);
      }
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as text");

      if (open_pdf_past_prefix(file, encoding::default_probe_size) != nullptr) {
        ODR_VERBOSE(logger, "pdf with much data before its header");
        result.push_back(FileType::portable_document_format);
      }
    }
  } else {
    ODR_VERBOSE(logger, "anything else");
    result.push_back(file_type);
  }

  return result;
}

namespace {

/// Decodes by what magic says, engine by engine. What @ref
/// open_strategy::open_file does when @p options names no type and no
/// priority - the probe below is for when it does.
std::unique_ptr<abstract::DecodedFile>
open_by_cascade(const std::shared_ptr<abstract::File> &file,
                const DecodeOptions &options, const Logger &logger) {
  auto file_type = magic::file_type(*file);
  ODR_VERBOSE(logger,
              "magic determined file type " << file_type_to_string(file_type));

  if (file_type == FileType::zip) {
    ODR_VERBOSE(logger, "open as zip");

    auto zip_file = std::make_unique<zip::ZipFile>(file);

    auto filesystem = zip_file->archive()->as_filesystem();

    try {
      ODR_VERBOSE(logger, "try open as odf");
      return std::make_unique<odf::OpenDocumentFile>(filesystem,
                                                     zip_file->zip(), file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as odf");
    }

    try {
      ODR_VERBOSE(logger, "try open as ooxml");
      return std::make_unique<ooxml::OfficeOpenXmlFile>(filesystem,
                                                        zip_file->zip(), file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as ooxml");
    }

    try {
      ODR_VERBOSE(logger, "try open as iwork");
      return std::make_unique<iwork::IworkFile>(filesystem, file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as iwork");
    }

    return zip_file;
  }
  if (file_type == FileType::compound_file_binary_format) {
    ODR_VERBOSE(logger, "open as cbf");

    auto cfb_file = std::make_unique<cfb::CfbFile>(file);

    auto filesystem = cfb_file->archive()->as_filesystem();

    try {
      ODR_VERBOSE(logger, "try open as legacy ms");
      return std::make_unique<oldms::LegacyMicrosoftFile>(filesystem, file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as legacy ms");
    }

    try {
      ODR_VERBOSE(logger, "try open as ooxml");
      return std::make_unique<ooxml::OfficeOpenXmlFile>(filesystem, nullptr,
                                                        file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as ooxml");
    }

    return cfb_file;
  }
  if (file_type == FileType::portable_document_format) {
    ODR_VERBOSE(logger, "open as pdf");
    return std::make_unique<pdf::PdfFile>(file);
  }
  if (file_type == FileType::rich_text_format) {
    ODR_VERBOSE(logger, "open as rtf");
    return std::make_unique<rtf::RtfFile>(file);
  }
  if (file_type == FileType::starview_metafile) {
    ODR_VERBOSE(logger, "open as svm");
    return std::make_unique<svm::SvmFile>(file);
  }
  if (libarchive::LibarchiveFile::reads(file_type)) {
    ODR_VERBOSE(logger, "open as " << file_type_to_string(file_type));
    return std::make_unique<libarchive::LibarchiveFile>(file, file_type);
  }
  // see `open_file_as` — no decoder, only the category has to be right
  const FileCategory file_category = file_category_by_file_type(file_type);
  if (file_category == FileCategory::image) {
    ODR_VERBOSE(logger, "open as image");
    return std::make_unique<ImageFile>(file, file_type);
  }
  if (file_category == FileCategory::audio ||
      file_category == FileCategory::video) {
    ODR_VERBOSE(logger, "open as media");
    return std::make_unique<MediaFile>(file, file_type);
  }
  if (file_type == FileType::truetype_font ||
      file_type == FileType::opentype_font) {
    ODR_VERBOSE(logger, "open as font");
    return std::make_unique<font::FontFile>(file, file_type);
  }
  if (file_type == FileType::unknown) {
    ODR_VERBOSE(logger, "handle unknown file type");

    if (std::unique_ptr<pdf::PdfFile> pdf_file = open_pdf_past_prefix(file);
        pdf_file != nullptr) {
      ODR_VERBOSE(logger, "pdf with data before its header");
      return pdf_file;
    }

    try {
      ODR_VERBOSE(logger, "try open as text");

      auto text = std::make_shared<text::TextFile>(file);

      // before the probes: a markdown file parsing as csv is still markdown,
      // and the name is the only thing that can say so
      if (const FileType by_name = file_type_by_name(*file);
          by_name != FileType::unknown) {
        ODR_VERBOSE(logger,
                    "name says " << file_type_to_string(by_name) << ", try it");
        try {
          return open_file_as(file, by_name, options, logger);
        } catch (...) {
          ODR_VERBOSE(logger, "failed to open as what the name says");
        }
      }

      try {
        ODR_VERBOSE(logger, "try open as csv");
        return std::make_unique<csv::CsvFile>(file, options.csv);
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as csv");
      }

      try {
        ODR_VERBOSE(logger, "try open as json");
        return std::make_unique<json::JsonFile>(text);
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as json");
      }

      // svg and flat odf are read off the parse xml already did; xml is the
      // last resort before the line list
      try {
        ODR_VERBOSE(logger, "try open as xml");
        auto xml_file = std::make_unique<xml::XmlFile>(text);

        if (svg::is_svg_file(*xml_file)) {
          ODR_VERBOSE(logger, "open as svg");
          return std::make_unique<svg::SvgFile>(
              std::shared_ptr<xml::XmlFile>(std::move(xml_file)));
        }

        if (odf::is_flat_opendocument_file(*xml_file)) {
          ODR_VERBOSE(logger, "open as flat odf");
          return std::make_unique<odf::FlatOpenDocumentFile>(*xml_file);
        }

        ODR_VERBOSE(logger, "neither an svg nor a flat odf");
        // handed on as it is, so the parse is not repeated
        return xml_file;
      } catch (...) {
        ODR_VERBOSE(logger, "failed to open as xml");
      }

      // the last resort: bytes that read as text are a text file, whatever
      // else the probes above made of them
      ODR_VERBOSE(logger, "open as text file");
      return std::make_unique<text::TextFile>(file);
    } catch (...) {
      ODR_VERBOSE(logger, "failed to open as text");
    }

    if (std::unique_ptr<pdf::PdfFile> pdf_file =
            open_pdf_past_prefix(file, encoding::default_probe_size);
        pdf_file != nullptr) {
      ODR_VERBOSE(logger, "pdf with much data before its header");
      return pdf_file;
    }

    ODR_ERROR(logger, "unknown file type");
    throw UnknownFileType();
  }

  ODR_ERROR(logger, "unsupported file type");
  throw UnsupportedFileType(file_type);
}

/// Decodes by probing the detected types, reordered by @p options.
std::unique_ptr<abstract::DecodedFile>
open_by_probe(const std::shared_ptr<abstract::File> &file,
              const DecodeOptions &options, const Logger &logger) {
  ODR_VERBOSE(logger, "probe file types");
  std::vector<FileType> probe_types =
      open_strategy::list_file_types(file, logger);
  auto probe_types_end = std::ranges::unique(probe_types).begin();
  probe_types.erase(probe_types_end, probe_types.end());
  // more specific file types are further down the list, so we bring them up
  std::ranges::reverse(probe_types);

  std::ranges::stable_sort(probe_types,
                           priority_comparator(options.file_type_priority));

  for (FileType as : probe_types) {
    ODR_VERBOSE(logger, "try opening as file type " << file_type_to_string(as));
    try {
      return open_file_as(file, as, options, logger);
    } catch (...) {
      ODR_VERBOSE(logger,
                  "failed to open as file type " << file_type_to_string(as));
    }
  }

  ODR_ERROR(logger, "no suitable file type found");
  throw UnknownFileType();
}

} // namespace

std::unique_ptr<abstract::DecodedFile>
open_strategy::open_file(const std::shared_ptr<abstract::File> &file,
                         const DecodeOptions &options, const Logger &logger) {
  if (file == nullptr) {
    throw NullPointerError("file");
  }
  // A named type is not a probe with one candidate: there is nothing to move
  // on to, so the format's own "not a ..." reaches the caller rather than
  // being collapsed into UnknownFileType.
  if (options.as_file_type.has_value()) {
    ODR_VERBOSE(logger, "open as the requested file type "
                            << file_type_to_string(*options.as_file_type));
    return open_file_as(file, *options.as_file_type, options, logger);
  }
  if (options.file_type_priority.empty()) {
    return open_by_cascade(file, options, logger);
  }
  return open_by_probe(file, options, logger);
}

} // namespace odr::internal

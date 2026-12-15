#pragma once

#include <odr/html.hpp>

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace odr {
class File;
class Logger;
} // namespace odr

namespace odr::internal::html {
class HtmlWriter;
}

namespace odr::internal::abstract {

class HtmlEditSession {
public:
  virtual ~HtmlEditSession() = default;

  [[nodiscard]] virtual std::string apply(std::string_view transaction) = 0;
  [[nodiscard]] virtual std::uint64_t revision() const = 0;
};

class HtmlService {
public:
  virtual ~HtmlService() = default;

  [[nodiscard]] virtual const HtmlConfig &config() const = 0;
  [[nodiscard]] virtual const Logger &logger() const = 0;
  [[nodiscard]] virtual const HtmlViews &list_views() const = 0;

  virtual void warmup() const = 0;

  [[nodiscard]] virtual bool exists(const std::string &path) const = 0;
  [[nodiscard]] virtual std::string mimetype(const std::string &path) const = 0;

  virtual void write(const std::string &path, std::ostream &out) const = 0;
  virtual HtmlResources write_html(const std::string &path,
                                   html::HtmlWriter &out) const = 0;

  /// The one session that edits what this service renders, null where it
  /// renders nothing editable.
  [[nodiscard]] virtual std::shared_ptr<HtmlEditSession> edit_session() const {
    return nullptr;
  }
};

class HtmlView {
public:
  virtual ~HtmlView() = default;

  [[nodiscard]] virtual const std::string &name() const = 0;
  [[nodiscard]] virtual std::size_t index() const = 0;
  [[nodiscard]] virtual const std::string &path() const = 0;
  [[nodiscard]] virtual HtmlViewKind kind() const = 0;
  [[nodiscard]] virtual std::optional<HtmlPageSize> page_size() const = 0;
  [[nodiscard]] virtual const HtmlConfig &config() const = 0;
  [[nodiscard]] virtual const std::optional<HtmlSheetCut> &
  sheet_cut() const = 0;

  virtual HtmlResources write_html(html::HtmlWriter &out) const = 0;
};

class HtmlResource {
public:
  virtual ~HtmlResource() = default;

  [[nodiscard]] virtual HtmlResourceType type() const = 0;
  [[nodiscard]] virtual const std::string &mime_type() const = 0;
  [[nodiscard]] virtual const std::string &name() const = 0;
  [[nodiscard]] virtual const std::string &path() const = 0;
  [[nodiscard]] virtual const std::optional<odr::File> &file() const = 0;
  [[nodiscard]] virtual bool is_shipped() const = 0;
  [[nodiscard]] virtual bool is_external() const = 0;
  [[nodiscard]] virtual bool is_accessible() const = 0;

  virtual void write_resource(std::ostream &os) const = 0;
};

} // namespace odr::internal::abstract

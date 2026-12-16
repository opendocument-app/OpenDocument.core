#include <odr/exceptions.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/html/html_service.hpp>
#include <odr/internal/html/html_writer.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

using namespace odr;
namespace ihtml = odr::internal::html;

namespace {

class FailingResource final : public ihtml::HtmlResource {
public:
  FailingResource()
      : ihtml::HtmlResource(HtmlResourceType::image, "image/png", "failed.png",
                            "failed.png", std::nullopt, false, false, true) {}

  void write_resource(std::ostream &out) const override {
    out.setstate(std::ios::badbit);
  }
};

class FailingView final : public ihtml::HtmlView {
public:
  FailingView(const internal::abstract::HtmlService &service,
              const bool fail_resource)
      : ihtml::HtmlView(service, "failed", 0, "failed.html"),
        m_fail_resource{fail_resource} {}

  HtmlResources write_html(ihtml::HtmlWriter &out) const override {
    if (m_fail_resource) {
      out.out() << "<html></html>";
      return {
          {HtmlResource(std::make_shared<FailingResource>()), "failed.png"}};
    }
    out.out().setstate(std::ios::badbit);
    return {};
  }

private:
  const bool m_fail_resource;
};

} // namespace

TEST(HtmlExport, failed_pages_and_resources_are_reported) {
  const HtmlService service =
      html::translate(open(File::from_memory("hello", "hello.txt")), {});
  for (const bool fail_resource : {false, true}) {
    SCOPED_TRACE(fail_resource);
    const HtmlView view(
        std::make_shared<FailingView>(*service.impl(), fail_resource));
    EXPECT_THROW(static_cast<void>(service.bring_offline(
                     "output/html_export_failure", {view})),
                 FileWriteError);
    EXPECT_THROW(
        static_cast<void>(view.bring_offline("output/html_export_failure")),
        FileWriteError);
  }
}

TEST(HtmlExport, an_encrypted_archive_entry_is_named_only) {
  odr::internal::zip::ZipArchive archive;
  for (const std::string name : {"secret.txt", "plain.txt"}) {
    archive.insert_file(
        std::end(archive), odr::internal::RelPath(name),
        std::make_shared<odr::internal::MemoryFile>(std::string("text")));
  }
  std::ostringstream out;
  archive.save(out);
  std::string bytes = std::move(out).str();
  // general purpose bit 0, at 8 of the first central directory header and at 6
  // of its local one
  bytes[bytes.find("PK\x01\x02") + 8] |= 1;
  bytes[6] |= 1;

  std::ostringstream html;
  html::translate(open(File::from_memory(bytes)), {})
      .list_views()
      .at(0)
      .write_html(html);
  const std::string listing = std::move(html).str();
  EXPECT_NE(listing.find("secret.txt"), std::string::npos);
  EXPECT_EQ(listing.find(R"(download="secret.txt")"), std::string::npos);
  EXPECT_NE(listing.find(R"(download="plain.txt")"), std::string::npos);
}

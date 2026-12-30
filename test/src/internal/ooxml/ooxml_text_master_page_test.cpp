#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/filesystem.hpp>
#include <odr/html.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/filesystem.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/ooxml/text/ooxml_text_document.hpp>
#include <odr/odr.hpp>
#include <odr/style.hpp>

#include <map>
#include <memory>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

using namespace odr;

namespace {

constexpr const char *default_header =
    R"(<w:headerReference w:type="default" r:id="h"/>)";
constexpr const char *default_footer =
    R"(<w:footerReference w:type="default" r:id="f"/>)";
constexpr const char *first_header =
    R"(<w:headerReference w:type="first" r:id="h1"/>)";

std::string paragraph(const std::string &text) {
  return "<w:p><w:r><w:t>" + text + "</w:t></w:r></w:p>";
}

/// A docx of two pages whose section holds @p section, with the further
/// @p parts.
Document document_of(const std::string &section,
                     const std::map<std::string, std::string> &parts = {}) {
  using namespace odr::internal;
  std::map<std::string, std::string> all{
      {"/word/document.xml",
       "<w:document><w:body>" + paragraph("one") +
           R"(<w:p><w:pPr><w:pageBreakBefore/></w:pPr><w:r><w:t>two</w:t></w:r></w:p>)"
           "<w:sectPr>" +
           section +
           R"(<w:pgMar w:top="1440" w:bottom="1440" w:header="720" w:footer="360"/>)"
           "</w:sectPr></w:body></w:document>"},
      {"/word/_rels/document.xml.rels",
       R"(<Relationships><Relationship Id="h" Target="header1.xml"/>)"
       R"(<Relationship Id="f" Target="footer1.xml"/>)"
       R"(<Relationship Id="h1" Target="header2.xml"/>)"
       R"(<Relationship Id="x" Target="wrong"/></Relationships>)"},
      {"/word/header1.xml", "<w:hdr>" + paragraph("head") + "</w:hdr>"},
      {"/word/header2.xml", "<w:hdr>" + paragraph("first") + "</w:hdr>"},
      {"/word/footer1.xml", "<w:ftr>" + paragraph("foot") + "</w:ftr>"}};
  for (const auto &[path, content] : parts) {
    all[path] = content;
  }
  auto files = std::make_shared<VirtualFilesystem>();
  for (const auto &[path, content] : all) {
    files->copy(std::make_shared<MemoryFile>(content), AbsPath(path));
  }
  return odr::Document(std::make_shared<ooxml::text::Document>(
      files, EncryptionState::not_encrypted));
}

MasterPage master_page_of(const Document &document) {
  return document.root_element().as_text_root().first_master_page();
}

std::string text_of(const Element &element) {
  if (element.type() == ElementType::text) {
    return element.as_text().content();
  }
  std::string result;
  for (const Element child : element.children()) {
    result += text_of(child);
  }
  return result;
}

/// The page boxes, without the pagination templates.
std::string html_of(const Document &document) {
  HtmlConfig config;
  config.text_document_margin = true;
  std::ostringstream out;
  html::translate(document, config).list_views().at(0).write_html(out);
  std::string html = out.str();
  html = html.substr(html.find("<body"));
  return html.substr(0, html.find("<template"));
}

/// The text of the header @p content makes.
std::string header_text(const std::string &content) {
  return text_of(
      master_page_of(
          document_of(default_header, {{"/word/header1.xml",
                                        "<w:hdr>" + content + "</w:hdr>"}}))
          .header());
}

} // namespace

TEST(OoxmlTextMasterPage, every_page_box_carries_the_header_and_the_footer) {
  const std::string html =
      html_of(document_of(std::string(default_header) + default_footer));
  std::size_t at = 0;
  for (const char *text :
       {">head<", ">one<", ">foot<", ">head<", ">two<", ">foot<"}) {
    at = html.find(text, at);
    ASSERT_NE(at, std::string::npos) << text;
  }
}

TEST(OoxmlTextMasterPage, a_title_page_has_its_own_header) {
  const std::string section = std::string(default_header) + first_header;
  EXPECT_FALSE(master_page_of(document_of(section)).first_header());

  const std::string html = html_of(document_of(section + "<w:titlePg/>"));
  std::size_t at = 0;
  for (const char *text : {">first<", ">one<", ">head<", ">two<"}) {
    at = html.find(text, at);
    ASSERT_NE(at, std::string::npos) << text;
  }
}

/// [ECMA-376] 17.10.6
TEST(OoxmlTextMasterPage, a_title_page_without_a_header_is_blank) {
  const Document with_default =
      document_of(std::string(default_header) + "<w:titlePg/>");
  const MasterPage only_default = master_page_of(with_default);
  EXPECT_EQ(text_of(only_default.header()), "head");
  ASSERT_TRUE(only_default.first_header());
  EXPECT_EQ(text_of(only_default.first_header()), "");
  EXPECT_FALSE(only_default.first_header().is_editable());
  EXPECT_FALSE(only_default.is_editable());
  EXPECT_FALSE(only_default.first_footer());

  const Document with_first =
      document_of(std::string(first_header) + "<w:titlePg/>");
  const MasterPage only_first = master_page_of(with_first);
  ASSERT_TRUE(only_first.header());
  EXPECT_EQ(text_of(only_first.header()), "");
  EXPECT_EQ(text_of(only_first.first_header()), "first");
}

/// The body keeps its place: the margin and the marginal add up to `w:top`.
TEST(OoxmlTextMasterPage, the_header_and_footer_take_their_room_of_the_margin) {
  const auto layout = [](const std::string &section) {
    return document_of(section).root_element().as_text_root().page_layout();
  };
  const PageLayout both = layout(std::string(default_header) + default_footer);
  EXPECT_EQ(both.margin.top->to_string(), "0.5in");
  EXPECT_EQ(both.header_min_height->to_string(), "0.5in");
  EXPECT_EQ(both.margin.bottom->to_string(), "0.25in");
  EXPECT_EQ(both.footer_min_height->to_string(), "0.75in");

  const PageLayout header = layout(default_header);
  EXPECT_EQ(header.margin.bottom->to_string(), "1in");
  EXPECT_FALSE(header.footer_min_height.has_value());
}

TEST(OoxmlTextMasterPage, a_header_resolves_its_own_relationships) {
  const Document document = document_of(
      default_header,
      {{"/word/header1.xml",
        R"(<w:hdr><w:p><w:hyperlink r:id="x"/><w:r><w:drawing>)"
        R"(<wp:inline><a:graphic><a:graphicData><pic:pic>)"
        R"(<pic:blipFill><a:blip r:embed="i"/></pic:blipFill>)"
        R"(</pic:pic></a:graphicData></a:graphic></wp:inline>)"
        R"(</w:drawing></w:r></w:p></w:hdr>)"},
       {"/word/_rels/header1.xml.rels",
        R"(<Relationships><Relationship Id="x" Target="right"/>)"
        R"(<Relationship Id="i" Target="media/a.png"/></Relationships>)"},
       {"/word/media/a.png", "png"}});
  const Element header = master_page_of(document).header();
  const Element link = header.first_child().first_child();
  EXPECT_EQ(link.as_link().href(), "right");
  Element image = link.next_sibling();
  while (image && image.type() != ElementType::image) {
    image = image.first_child();
  }
  ASSERT_TRUE(image);
  EXPECT_EQ(image.as_image().href(), "/word/media/a.png");
  EXPECT_TRUE(image.as_image().is_internal());
}

TEST(OoxmlTextMasterPage, a_header_shows_no_saved_page_number) {
  const auto field = [](const std::string &instruction) {
    return R"(<w:r><w:fldChar w:fldCharType="begin"/></w:r><w:r><w:instrText>)" +
           instruction +
           R"(</w:instrText></w:r><w:r><w:fldChar w:fldCharType="separate"/>)"
           R"(</w:r><w:r><w:t>7</w:t></w:r>)"
           R"(<w:r><w:fldChar w:fldCharType="end"/></w:r>)";
  };
  const std::string text = "<w:r><w:t>-</w:t></w:r>";
  EXPECT_EQ(header_text("<w:p>" + text + field(R"( PAGE  \* MERGEFORMAT )") +
                        text + "</w:p>"),
            "--");
  EXPECT_EQ(header_text("<w:p>" + field(" NUMPAGES ") + field("page") + text +
                        "</w:p>"),
            "7-");
  EXPECT_EQ(header_text(R"(<w:p><w:fldSimple w:instr="PAGE">)"
                        R"(<w:r><w:t>7</w:t></w:r></w:fldSimple>)" +
                        text + "</w:p>"),
            "-");
}

TEST(OoxmlTextMasterPage, a_field_that_computes_with_the_page_is_empty_too) {
  const std::string begin = R"(<w:r><w:fldChar w:fldCharType="begin"/></w:r>)";
  const std::string separate =
      R"(<w:r><w:fldChar w:fldCharType="separate"/></w:r>)";
  const std::string end = R"(<w:r><w:fldChar w:fldCharType="end"/></w:r>)";
  const auto instruction = [](const std::string &text) {
    return "<w:r><w:instrText>" + text + "</w:instrText></w:r>";
  };
  const auto text = [](const std::string &content) {
    return "<w:r><w:t>" + content + "</w:t></w:r>";
  };
  EXPECT_EQ(header_text("<w:p>" + begin + instruction("= ") + begin +
                        instruction(R"(PAGE\* MERGEFORMAT)") + separate +
                        text("7") + end + instruction(" - 1") + separate +
                        text("6") + end + text("-") + "</w:p>"),
            "-");
}

TEST(OoxmlTextMasterPage, an_alignment_tab_is_a_tab) {
  EXPECT_EQ(header_text(R"(<w:p><w:r><w:t>a</w:t><w:ptab/><w:t>b</w:t></w:r>)"
                        "</w:p>"),
            "a\tb");
}

TEST(OoxmlTextMasterPage, a_header_is_read_only_and_saved_as_it_was) {
  const std::string part =
      R"(<w:hdr><w:p><w:fldSimple w:instr="PAGE"><w:r><w:t>7</w:t></w:r></w:fldSimple></w:p></w:hdr>)";
  const Document document =
      document_of(default_header, {{"/word/header1.xml", part}});
  EXPECT_FALSE(master_page_of(document).header().first_child().is_editable());
  EXPECT_TRUE(document.root_element().first_child().is_editable());

  const Document saved =
      open(document.save_to_memory(),
           DecodeOptions::as(FileType::office_open_xml_document))
          .as_document_file()
          .document();
  std::ostringstream header;
  header << saved.as_filesystem().open("/word/header1.xml").stream()->rdbuf();
  EXPECT_EQ(header.str(), part);
}

TEST(OoxmlTextMasterPage, a_missing_part_is_no_header) {
  const Document document =
      document_of(R"(<w:headerReference w:type="default" r:id="gone"/>)");
  EXPECT_FALSE(master_page_of(document));
  EXPECT_EQ(document.root_element()
                .as_text_root()
                .page_layout()
                .margin.top->to_string(),
            "1in");
  EXPECT_EQ(html_of(document).find("odr-page-header"), std::string::npos);
}

TEST(OoxmlTextMasterPage, a_part_that_does_not_read_is_no_header) {
  EXPECT_FALSE(master_page_of(
      document_of(default_header, {{"/word/header1.xml", "<w:hdr>"}})));
  EXPECT_FALSE(master_page_of(document_of(
      default_header,
      {{"/word/_rels/document.xml.rels",
        R"(<Relationships><Relationship Id="h" Target="../../h.xml"/>)"
        R"(</Relationships>)"}})));
}

TEST(OoxmlTextMasterPage, a_printed_sheet_has_the_margin_up_to_the_body) {
  HtmlConfig config;
  config.text_document_margin = true;
  std::ostringstream out;
  html::translate(document_of(default_header), config)
      .list_views()
      .at(0)
      .write_html(out);
  EXPECT_NE(out.str().find("margin-top:calc(0.5in + 0.5in);"),
            std::string::npos);
}

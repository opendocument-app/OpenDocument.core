#include <odr/internal/odf/odf_slide_layout.hpp>

#include <gtest/gtest.h>

#include <vector>

#include <pugixml.hpp>

using namespace odr::internal;

TEST(odf_slide_layout, the_usual_layout_is_found_in_any_language) {
  pugi::xml_document document;
  ASSERT_TRUE(document.load_string(R"(<office:styles>
    <style:presentation-page-layout style:name="a" style:display-name="Titelfolie">
      <presentation:placeholder presentation:object="title"/>
      <presentation:placeholder presentation:object="subtitle"/>
    </style:presentation-page-layout>
    <style:presentation-page-layout style:name="b" style:display-name="Titel und Inhalt">
      <presentation:placeholder presentation:object="title"/>
      <presentation:placeholder presentation:object="outline"/>
    </style:presentation-page-layout>
  </office:styles>)"));

  const std::vector<odf::SlideLayoutSource> layouts =
      odf::list_slide_layouts(document.document_element());
  ASSERT_GE(layouts.size(), 2);
  EXPECT_FALSE(layouts[0].usual);
  EXPECT_EQ(layouts[1].name, "Titel und Inhalt");
  EXPECT_TRUE(layouts[1].usual);
}

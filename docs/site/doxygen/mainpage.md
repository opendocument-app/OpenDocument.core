# C++ API

The public API of OpenDocument.core, in namespace `odr`. The headers are under
`odr/` and need C++20. The [documentation](https://docs.opendocument.app/) has
the concepts behind it and the bindings to other languages.

| To | Start at |
|---|---|
| open a file | \ref odr::open, \ref odr::DecodedFile |
| ask what a format supports | \ref odr::capabilities_by_file_type |
| render to HTML | \ref odr::html::translate, \ref odr::HtmlConfig, \ref odr::HtmlService |
| read and edit a document | \ref odr::Document, \ref odr::Element |
| inspect a pdf | \ref odr::PdfDocument |
| take the text alone | \ref odr::text::translate |
| serve over HTTP | \ref odr::HttpServer |
| handle a failure | \ref odr::ErrorCode and `odr/exceptions.hpp` |

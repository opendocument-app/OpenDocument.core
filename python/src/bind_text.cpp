#include "bindings.hpp"

#include <odr/document.hpp>
#include <odr/file.hpp>
#include <odr/logger.hpp>
#include <odr/text.hpp>

#include <string>

namespace py = pybind11;

void odr_python::bind_text(py::module_ &m) {
  auto text = m.def_submodule("text", "Translate decoded files to plain text.");

  text.def(
      "translate",
      [](const odr::DecodedFile &file, const odr::Logger &logger) {
        return odr::text::translate(file, logger);
      },
      py::arg("file"), py::arg("logger") = odr::Logger::null(),
      py::call_guard<py::gil_scoped_release>(),
      "The text of a decoded file, in reading order.");
  text.def(
      "translate",
      [](const odr::Document &document, const odr::Logger &logger) {
        return odr::text::translate(document, logger);
      },
      py::arg("document"), py::arg("logger") = odr::Logger::null(),
      py::call_guard<py::gil_scoped_release>(),
      "The text of a document, in reading order.");
}

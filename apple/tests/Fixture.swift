import Foundation
import XCTest

/// The document the suite runs on: `odt/mixed-layout.odt` from
/// [OpenDocument.test](https://github.com/opendocument-app/OpenDocument.test),
/// copied in because `test/data/` is fetched and a package checkout has none of
/// it — and a submodule is the one thing `Package.swift` must never grow.
///
/// 9 KB of real LibreOffice output: four paragraphs across three master pages,
/// each a text run plus a span.
enum Fixture {
  /// The text nodes of `odt`, in document order. Each paragraph is a run and a
  /// span, so the numbers are their own nodes.
  static let odtText = [
    "Portrait ", "1", "Portrait ", "2", "Landscape ", "1", "Portrait ", "3",
  ]

  static func odt() throws -> String {
    try path("mixed-layout", "odt")
  }

  /// `ods/span.ods` from the same repository; A1 holds "a".
  static func ods() throws -> String {
    try path("span", "ods")
  }

  /// A one-page pdf written to a temporary file.
  static func pdf() throws -> String {
    try pdf(
      "minimal",
      [
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792]"
          + " /Resources << >> /Contents 4 0 R >>",
        "<< /Length 5 >>\nstream\nBT ET\nendstream",
      ])
  }

  /// Two pages under one inheriting `Pages`; the first paints a line, a curve,
  /// a run of text and an image, and carries two annotations. The same file as
  /// `two_pages()` in `test/src/pdf_document_test.cpp`.
  static func twoPagePdf() throws -> String {
    try pdf(
      "two-pages",
      [
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 200 300] >>",
        "<< /Type /Page /Parent 2 0 R /CropBox [190 290 10 10] /Rotate 90"
          + " /Resources << /Font << /F1 5 0 R >> /XObject << /Im1 7 0 R >> >>"
          + " /Contents 6 0 R /Annots [8 0 R << /Type /Annot /Subtype /Link"
          + " /Rect [0 0 1 1] /Contents <FEFF00E4> >>] >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] /Resources << >> >>",
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
        stream(
          "",
          "q 1 0 0 RG 2 w 1 J 10 10 m 50 50 l S Q\n"
            + "q 0 0 1 rg 10 10 m 20 30 30 30 40 10 c f Q\n"
            + "BT /F1 12 Tf 20 30 Td (Hello) Tj ET\n"
            + "q 10 0 0 10 60 60 cm /Im1 Do Q\n"),
        stream(
          "/Type /XObject /Subtype /Image /Width 1 /Height 1"
            + " /ColorSpace /DeviceRGB /BitsPerComponent 8",
          "\u{ff}\u{0}\u{0}"),
        "<< /Type /Annot /Subtype /Highlight /Rect [100 50 10 20]"
          + " /Contents (Note) /C [1 0 0] >>",
      ])
  }

  /// A stream object; each character of `data` is one byte.
  private static func stream(_ entries: String, _ data: String) -> String {
    "<< \(entries) /Length \(data.unicodeScalars.count) >>\nstream\n\(data)\nendstream"
  }

  /// A pdf of `objects` written to a temporary file, its cross-reference
  /// offsets computed so they are right. Every character is one latin-1 byte.
  private static func pdf(_ name: String, _ objects: [String]) throws -> String {
    var out = "%PDF-1.7\n"
    var offsets: [Int] = []
    for (index, body) in objects.enumerated() {
      offsets.append(out.unicodeScalars.count)
      out += "\(index + 1) 0 obj\n\(body)\nendobj\n"
    }

    let start = out.unicodeScalars.count
    out += "xref\n0 \(objects.count + 1)\n0000000000 65535 f \n"
    for offset in offsets {
      out += String(format: "%010d 00000 n \n", offset)
    }
    out += "trailer\n<< /Size \(objects.count + 1) /Root 1 0 R >>\n"
    out += "startxref\n\(start)\n%%EOF\n"

    let url = FileManager.default.temporaryDirectory
      .appendingPathComponent("odr-\(name)-\(UUID().uuidString).pdf")
    try out.data(using: .isoLatin1)!.write(to: url)
    return url.path
  }

  private static func path(_ name: String, _ extension: String) throws -> String {
    try XCTUnwrap(
      Bundle.module.url(
        forResource: name, withExtension: `extension`, subdirectory: "Fixtures"),
      "\(name).\(`extension`) is missing from the test bundle"
    ).path
  }
}

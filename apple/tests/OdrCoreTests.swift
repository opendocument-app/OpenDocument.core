import XCTest

@testable import OdrCore

/// Writes an input inline. Text and CSV need no container, so they can be; the
/// document the rest of the suite runs on is a real one, see `Fixture`.
private func write(_ contents: String, as name: String) throws -> String {
  let directory = FileManager.default.temporaryDirectory
    .appendingPathComponent("odr-tests-\(UUID().uuidString)")
  try FileManager.default.createDirectory(
    at: directory, withIntermediateDirectories: true)
  let path = directory.appendingPathComponent(name)
  try contents.write(to: path, atomically: true, encoding: .utf8)
  return path.path
}

private func temporaryDirectory() throws -> String {
  let directory = FileManager.default.temporaryDirectory
    .appendingPathComponent("odr-tests-\(UUID().uuidString)")
  try FileManager.default.createDirectory(
    at: directory, withIntermediateDirectories: true)
  return directory.path
}

/// Half an emoji, as a cut in the middle of a character leaves it.
private let unpairedSurrogate = NSString(characters: [0xD83D], length: 1) as String

final class LibraryTests: XCTestCase {
  func testLibraryIdentifiesItself() {
    XCTAssertFalse(Odr.identification.isEmpty)
    XCTAssertFalse(Odr.commitHash.isEmpty)
  }
}

final class FileTypeTableTests: XCTestCase {
  func testExtensionsResolveBothWays() {
    XCTAssertEqual(Odr.fileType(extension: "odt"), .openDocumentText)
    XCTAssertEqual(try Odr.extension(fileType: .openDocumentText), "odt")
    XCTAssertEqual(Odr.fileCategory(fileType: .openDocumentText), .document)
  }

  func testUnknownExtensionIsUnknownRatherThanAnError() {
    XCTAssertEqual(Odr.fileType(extension: "definitely-not-a-format"), .unknown)
  }

  /// A format carried by another's extension has none of its own, and must say
  /// so rather than invent one.
  func testCanonicalExtensionOfEncryptedOoxmlThrows() {
    XCTAssertThrowsError(try Odr.extension(fileType: .officeOpenXmlEncrypted))
  }
}

final class TextEncodingTests: XCTestCase {
  func testNamesResolveBothWays() {
    XCTAssertEqual(Odr.string(textEncoding: .windows1252), "windows-1252")
    // case and separators are ignored, so an alias resolves
    XCTAssertEqual(Odr.textEncoding(name: "CP1252"), .windows1252)
    XCTAssertEqual(Odr.textEncoding(name: "definitely-not-an-encoding"), .unknown)
    XCTAssertTrue(Odr.names(textEncoding: .windows1252).contains("windows-1252"))
  }

  /// `unknown` is the one with no name, and says so rather than inventing one.
  func testUnknownHasNoName() {
    XCTAssertNil(Odr.string(textEncoding: .unknown))
  }

  func testAllLeavesOutUnknown() {
    let all = Odr.allTextEncodings.map { TextEncoding(rawValue: $0.intValue) }
    XCTAssertTrue(all.contains(.utf8))
    XCTAssertFalse(all.contains(.unknown))
  }

  func testDecodableIsNarrowerThanNamed() {
    XCTAssertTrue(Odr.isDecodable(textEncoding: .utf8))
    // named so a caller can say what a file is, but not decoded here
    XCTAssertFalse(Odr.isDecodable(textEncoding: .shiftJis))
  }

  func testATextFileReportsItsEncoding() throws {
    let path = try write("hello", as: "plain.txt")
    let decoded = try DecodedFile.decode(path: path)
    XCTAssertEqual((decoded as! TextFile).encoding, .utf8)
  }
}

final class DecodeTests: XCTestCase {
  /// The non-BMP character is the point of the payload: `to_nsstring` converts
  /// UTF-8 to UTF-16, and a 😀 is a surrogate pair on the way out.
  func testDecodesTextFile() throws {
    let contents = "hello odr äöü 😀"
    let path = try write(contents, as: "note.txt")
    let decoded = try DecodedFile.decode(path: path)
    XCTAssertEqual(decoded.fileCategory, .text)
    XCTAssertTrue(decoded.isTextFile)
    XCTAssertEqual(try (decoded as! TextFile).text(), contents)
  }

  func testTextOfADocument() throws {
    let decoded = try DecodedFile.decode(path: try Fixture.odt())
    XCTAssertTrue(decoded.capabilities.translateText)
    let text = try TextTranslator.translate(file: decoded)
    XCTAssertTrue(text.contains("Landscape"), text)

    let document = try decoded.asDocumentFile().document()
    XCTAssertEqual(try TextTranslator.translate(document: document), text)
  }

  func testTextOfASheet() throws {
    let path = try write("a,b\n1,2\n", as: "table.csv")
    XCTAssertEqual(
      try TextTranslator.translate(file: try DecodedFile.decode(path: path)),
      "a\tb\n1\t2\n")
  }

  /// The failure path has to arrive as a typed Swift error, not a crash and not
  /// a silent nil.
  func testMissingFileThrowsFileNotFound() {
    XCTAssertThrowsError(try DecodedFile.decode(path: "/nope/missing.odt")) {
      error in
      let error = error as NSError
      XCTAssertEqual(error.domain, ODRErrorDomain)
      XCTAssertEqual(error.code, ODRError.fileNotFound.rawValue)
      XCTAssertFalse(error.localizedDescription.isEmpty)
    }
  }

  /// A csv is neither a document file nor a text file: it *holds* a text file,
  /// and `CsvFile.document()` is the other view of the same bytes. Its bytes
  /// are still text, so it stays in `FileCategory.text`.
  func testCsvIsNeitherADocumentNorATextFile() throws {
    let path = try write("a,b\n1,2\n", as: "table.csv")
    let decoded = try DecodedFile.decode(path: path)
    XCTAssertEqual(decoded.fileType, .commaSeparatedValues)
    XCTAssertEqual(decoded.fileCategory, .text)
    XCTAssertFalse(decoded.isDocumentFile)
    XCTAssertFalse(decoded.isTextFile)
    XCTAssertTrue(decoded.isCsvFile)

    let csv = try decoded.asCsvFile()
    XCTAssertEqual(try csv.textFile().text(), "a,b\n1,2\n")
    let root = try XCTUnwrap(try csv.document().rootElement())
    XCTAssertFalse(root is TextRoot)
    XCTAssertNotNil(root.firstDescendant(ofType: Sheet.self))
  }

  func testCsvDelimitersMustBeSingleBytes() throws {
    let path = try write("a;b\nc;d\n", as: "table.csv")
    let options = DecodeOptions()
    options.csv.separator = ";"
    let csv = try DecodedFile.decode(path: path, options: options).asCsvFile()
    let root = try XCTUnwrap(try csv.document().rootElement())
    let sheet = try XCTUnwrap(root.firstDescendant(ofType: Sheet.self))
    XCTAssertEqual(sheet.dimensions.columns, 2)
    options.csv.quote = ""
    XCTAssertNoThrow(try DecodedFile.decode(path: path, options: options))
    for invalid in [";,", "é", "😀"] {
      options.csv.separator = invalid
      XCTAssertThrowsError(try DecodedFile.decode(path: path, options: options), invalid)
      options.csv.separator = ";"
      options.csv.quote = invalid
      XCTAssertThrowsError(try DecodedFile.decode(path: path, options: options), invalid)
      options.csv.quote = nil
    }
  }

  /// `odr::Filesystem::exists("")` throws `std::invalid_argument`. Unguarded,
  /// that crossed into ObjC++ and killed the process; it must be a plain `false`
  /// now. This is a regression test for a crash, not a curiosity.
  func testMalformedPathDoesNotCrash() throws {
    let path = try Fixture.odt()
    let document = try DecodedFile.decode(path: path).asDocumentFile().document()
    let filesystem = try document.filesystem()
    XCTAssertFalse(filesystem.exists(path: ""))
    XCTAssertFalse(filesystem.isFile(path: "relative/path"))
  }
}

final class FileNameTests: XCTestCase {
  func testFileOnDiskIsNamedByItsPath() throws {
    let path = try write("hello", as: "note.txt")
    XCTAssertEqual(try File(path: path).name, "note.txt")
  }

  func testFileOnDiskCanBeCalledSomethingElse() throws {
    let file = try File(path: try write("# title\n", as: "cache-7"), name: "readme.md")
    XCTAssertEqual(file.name, "readme.md")
    XCTAssertEqual(try DecodedFile.decode(file: file).fileType, .markdown)
  }

  func testANameCutInsideACharacterIsRepaired() throws {
    let file = try File(path: try write("hello", as: "cache-8"), name: unpairedSurrogate)
    XCTAssertEqual(file.name, "\u{FFFD}")
  }

  func testAPathCutInsideACharacterIsRefused() {
    XCTAssertThrowsError(try File(path: unpairedSurrogate)) { error in
      XCTAssertEqual(error.localizedDescription, "unpaired UTF-16 surrogate")
    }
  }

  /// A file inside a package is named by its entry, not by the package.
  func testArchiveEntryIsNamedByItsEntry() throws {
    let archive = try DecodedFile.decode(path: try Fixture.odt(), as: .zip)
      .asArchiveFile().archive()
    let entry = try archive.filesystem.open(path: "/content.xml")
    XCTAssertEqual(entry.name, "content.xml")
  }
}

final class ThumbnailTests: XCTestCase {
  func testDocumentFileCarriesItsThumbnail() throws {
    let file = try DecodedFile.decode(path: try Fixture.odt()).asDocumentFile()
    let thumbnail = try XCTUnwrap(file.thumbnail)
    XCTAssertGreaterThan(try thumbnail.data().count, 0)
  }
}

final class HtmlTests: XCTestCase {
  private func service() throws -> HtmlService {
    let file = try DecodedFile.decode(path: try Fixture.odt())
    return try HtmlTranslator.translate(
      file: file, config: HtmlConfig())
  }

  func testRendersHtml() throws {
    let service = try service()
    let view = try XCTUnwrap(service.views.first)
    var resources: NSArray?
    let html = try view.writeHtml(resources: &resources)
    XCTAssertTrue(html.contains("<html"), "not html: \(html.prefix(80))")
    XCTAssertTrue(html.contains("Landscape"), "the document text is missing")
  }

  func testAnEditSessionAppliesTransactions() throws {
    let document = try DecodedFile.decode(path: try Fixture.odt()).asDocumentFile().document()
    let service = try HtmlTranslator.translate(document: document, config: HtmlConfig())
    XCTAssertTrue(service.isEditable)
    let session = try service.editSession()
    let root = try XCTUnwrap(try document.rootElement())
    let text = try XCTUnwrap(root.firstDescendant(ofType: Text.self))

    let op = #"{"op":"insertText","id":\#(text.identifier),"offset":0,"text":">"}"#
    let result = try session.apply(#"{"version":3,"base":0,"ops":[\#(op)]}"#)
    XCTAssertTrue(result.contains(#""revision":1"#), result)
    XCTAssertEqual(session.revision, 1)
    XCTAssertTrue(text.content.hasPrefix(">"))
    XCTAssertThrowsError(try session.apply(#"{"version":3,"base":5,"ops":[]}"#))

    let removal = #"{"op":"removeElement","id":\#(text.identifier)}"#
    _ = try session.apply(#"{"version":3,"base":1,"ops":[\#(removal)]}"#)
    XCTAssertThrowsError(try session.apply(#"{"version":3,"base":0,"ops":[\#(op)]}"#)) {
      XCTAssertEqual(($0 as NSError).code, ODRError.editConflict.rawValue)
    }
    XCTAssertEqual(session.revision, 2)
  }

  /// A table row has no way back, so the refused operation after it leaves the document changed.
  func testAFailedRollbackHasACodeOfItsOwn() throws {
    let document = try DecodedFile.decode(path: try Fixture.odt()).asDocumentFile().document()
    let session = try HtmlTranslator.translate(document: document, config: HtmlConfig()).editSession()
    let first = try XCTUnwrap(try document.rootElement().firstChild)
    let table =
      #"{"op":"insertTable","before":\#(first.identifier),"rows":2,"columns":1,"id":"0:1","paragraphs":["0:2","0:3"]}"#
    _ = try session.apply(#"{"version":3,"ops":[\#(table)]}"#)

    let half = #"{"op":"deleteRows","id":"0:1","row":1,"count":1},{"op":"unknown"}"#
    for operations in [half, ""] {
      XCTAssertThrowsError(try session.apply(#"{"version":3,"ops":[\#(operations)]}"#)) {
        XCTAssertEqual(($0 as NSError).code, ODRError.editRollbackFailed.rawValue)
      }
    }
  }

  /// The renderer's css and js are part of the library, so a document renders
  /// with nothing configured and carries its own styles.
  func testRenderedHtmlCarriesItsOwnStyles() throws {
    let view = try XCTUnwrap(try service().views.first)
    var resources: NSArray?
    let html = try view.writeHtml(resources: &resources)
    XCTAssertTrue(html.contains("<style"), "the html has no stylesheet")
  }

  /// Proves the scope crosses the binding; the C++ suite covers the rest.
  func testEditingScopeReachesTheHtml() throws {
    XCTAssertEqual(HtmlConfig().editingScope, .document)

    let config = HtmlConfig()
    config.editable = true
    config.editingScope = .paragraph

    let file = try DecodedFile.decode(path: try Fixture.odt())
    let service = try HtmlTranslator.translate(file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)

    XCTAssertTrue(
      html.contains("data-odr-editing-scope=\"paragraph\""), "the scope did not reach the html")
  }

  func testEditingFramePromptReachesTheHtml() throws {
    let config = HtmlConfig()
    config.editable = true
    config.editingFramePrompt = "Tippen"

    let file = try DecodedFile.decode(path: try Fixture.odt())
    let service = try HtmlTranslator.translate(file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)

    XCTAssertTrue(
      html.contains("data-odr-frame-prompt=\"Tippen\""), "the prompt did not reach the html")
  }

  func testFontSourcesReachTheHtml() throws {
    let config = HtmlConfig()
    XCTAssertEqual(config.fontSources.map(\.type), [.document, .system])
    XCTAssertNil(config.fontSources[0].path)

    config.fontSources = [
      .faces([
        .url(family: "Brand", url: "https://example.com/b.woff2", weight: .bold, style: .italic),
      ]),
      .system(),
    ]
    XCTAssertEqual(config.fontSources[0].faces?.first?.isURL, true)
    let file = try DecodedFile.decode(path: try Fixture.odt())
    let service = try HtmlTranslator.translate(file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)
    XCTAssertTrue(html.contains(
      "@font-face{font-family:'Brand';font-weight:bold;font-style:italic;"
        + "src:url('https://example.com/b.woff2')"))
  }

  func testPaginationConfigReachesTheHtml() throws {
    let config = HtmlConfig()
    XCTAssertFalse(config.textDocumentPagination)
    XCTAssertTrue(config.textDocumentPageBreaks)
    XCTAssertTrue(config.textDocumentPageBorders)
    XCTAssertTrue(config.textDocumentPageAnimation)
    XCTAssertEqual(config.textScale, 1)
    config.textScale = 1.25
    config.textDocumentPagination = true
    config.textDocumentPageBreaks = false
    config.textDocumentPageBorders = false
    config.textDocumentPageAnimation = false
    let file = try DecodedFile.decode(path: try Fixture.odt())
    let service = try HtmlTranslator.translate(file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)
    XCTAssertTrue(html.contains("data-odr-pagination=\"true\""))
    XCTAssertTrue(html.contains("data-odr-page-breaks=\"false\""))
    XCTAssertTrue(html.contains("data-odr-page-borders=\"false\""))
    XCTAssertTrue(html.contains("data-odr-page-animation=\"false\""))
    XCTAssertTrue(html.contains("--odr-text-scale:1.25"))
  }

  /// Proves the layout crosses the binding; the C++ suite covers the rest.
  func testPageLayoutReachesTheHtml() throws {
    XCTAssertEqual(HtmlConfig().pageLayout, .continuous)

    let config = HtmlConfig()
    config.pageLayout = .single

    let file = try DecodedFile.decode(path: try Fixture.ods())
    let service = try HtmlTranslator.translate(file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)

    XCTAssertTrue(
      html.contains("data-odr-page-layout=\"single\""), "the layout did not reach the html")
  }

  func testPageBordersReachTheHtml() throws {
    XCTAssertTrue(HtmlConfig().pageBorders)

    let config = HtmlConfig()
    config.pageBorders = false

    let file = try DecodedFile.decode(path: try Fixture.pdf())
    let service = try HtmlTranslator.translate(file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)

    XCTAssertTrue(html.contains(".odr-document.odr-document .odr-page{"), "the borders did not reach the html")
  }

  /// The C++ suite covers where the floor lands; this only proves the margin
  /// crosses the binding, `nil` sides and all.
  func testMinContentMarginReachesTheHtml() throws {
    let config = HtmlConfig()
    config.minContentMargin = DirectionalMeasure(
      right: nil, top: Measure(string: "12px"), left: Measure(string: "1cm"),
      bottom: nil)

    let file = try DecodedFile.decode(path: try Fixture.odt())
    let service = try HtmlTranslator.translate(
      file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)

    XCTAssertTrue(
      html.contains(".odr-document{--odr-min-margin-top:12px;--odr-min-margin-left:1cm;}"),
      "the margin did not reach the html")
    XCTAssertFalse(html.contains("--odr-min-margin-right:"), "an unset side was written")
  }

  /// A view's impl points into its service without owning it, so the view has
  /// to keep the service alive itself — the analogue of
  /// `ElementTreeTests.testElementsKeepTheirDocumentAlive`. Rendering off a
  /// service that only ever existed as a temporary used to segfault.
  func testViewsKeepTheirServiceAlive() throws {
    func viewOnly() throws -> HtmlView {
      try XCTUnwrap(try service().views.first)
    }
    let view = try viewOnly()
    XCTAssertFalse(view.path.isEmpty)
    XCTAssertEqual(view.kind, .document)
    XCTAssertGreaterThan(try XCTUnwrap(view.pageSize).height, 0)
    var resources: NSArray?
    XCTAssertFalse(try view.writeHtml(resources: &resources).isEmpty)
  }

  func testSpreadsheetLimitRoundTripsAndReachesTheHtml() throws {
    let config = HtmlConfig()
    config.spreadsheetLimit = TableDimensions(rows: 2, columns: 1)
    XCTAssertEqual(config.spreadsheetLimit?.rows, 2)
    XCTAssertEqual(config.spreadsheetLimit?.columns, 1)
    config.spreadsheetLimitByContent = false

    // A csv renders as a spreadsheet, so this needs no fixture.
    let path = try write(
      "alpha,beta\ngamma,delta\nepsilon,zeta\n", as: "table.csv")
    let file = try DecodedFile.decode(path: path)
    let service = try HtmlTranslator.translate(
      file: file, config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)

    XCTAssertTrue(html.contains("alpha"), "the first cell is missing")
    XCTAssertFalse(html.contains("epsilon"), "the row limit did not apply")
    XCTAssertFalse(html.contains("beta"), "the column limit did not apply")

    config.spreadsheetLimit = nil
    XCTAssertNil(config.spreadsheetLimit)
  }

  /// Proves the switch crosses the binding; the C++ suite covers the rest.
  func testSpreadsheetGridReachesTheHtml() throws {
    let config = HtmlConfig()
    XCTAssertTrue(config.spreadsheetGrid)
    config.spreadsheetGrid = false
    XCTAssertFalse(config.spreadsheetGrid)

    let path = try write("alpha,beta\n", as: "grid.csv")
    let service = try HtmlTranslator.translate(
      file: try DecodedFile.decode(path: path), config: config)
    var resources: NSArray?
    let html = try XCTUnwrap(service.views.first).writeHtml(resources: &resources)
    XCTAssertFalse(html.contains("data-odr-sheet-max=\""), "the switch did not reach the html")
  }

  func testLazyLayoutRoundTrips() throws {
    let config = HtmlConfig()
    XCTAssertTrue(config.lazyLayout)
    config.lazyLayout = false
    XCTAssertFalse(config.lazyLayout)
    XCTAssertFalse(config.lazyLoading)
    config.lazyLoading = true
    XCTAssertTrue(config.lazyLoading)
  }

  func testBoxedNumbersRoundTrip() throws {
    let config = HtmlConfig()
    config.spreadsheetCellLimit = 1234
    config.spreadsheetViewportMode = .fitWidth
    config.viewportWidth = 390
    config.initialZoom = 1.5
    config.pageRangeEnd = 7
    config.sheetEditOnClick = false

    XCTAssertEqual(config.spreadsheetCellLimit, 1234)
    XCTAssertEqual(config.spreadsheetViewportMode, .fitWidth)
    XCTAssertEqual(config.viewportWidth, 390)
    XCTAssertEqual(config.initialZoom, 1.5)
    XCTAssertEqual(config.pageRangeEnd, 7)
    XCTAssertEqual(config.sheetEditOnClick, false)

    config.spreadsheetCellLimit = nil
    config.spreadsheetViewportMode = nil
    config.viewportWidth = nil
    config.initialZoom = nil
    config.pageRangeEnd = nil
    config.sheetEditOnClick = nil

    XCTAssertNil(config.spreadsheetCellLimit)
    XCTAssertNil(config.spreadsheetViewportMode)
    XCTAssertNil(config.viewportWidth)
    XCTAssertNil(config.initialZoom)
    XCTAssertNil(config.pageRangeEnd)
    XCTAssertNil(config.sheetEditOnClick)
  }

  func testEditingFramePromptRoundTrips() {
    let config = HtmlConfig()
    XCTAssertNil(config.editingFramePrompt)

    config.editingFramePrompt = "Tippen"
    XCTAssertEqual(config.editingFramePrompt, "Tippen")

    config.editingFramePrompt = nil
    XCTAssertNil(config.editingFramePrompt)
  }

  func testHostMessageHandlerRoundTrips() {
    let config = HtmlConfig()
    XCTAssertEqual(config.hostMessageHandler, "")

    config.hostMessageHandler = "webkit.messageHandlers.odr.postMessage"
    XCTAssertEqual(
      config.hostMessageHandler, "webkit.messageHandlers.odr.postMessage")
  }

  func testNameSuffixRoundTrips() {
    let config = HtmlConfig()
    XCTAssertEqual(config.nameSuffix, "")

    config.nameSuffix = "-a"
    XCTAssertEqual(config.nameSuffix, "-a")
  }

  func testFragmentRoundTrips() {
    let config = HtmlConfig()
    XCTAssertFalse(config.fragment)

    config.fragment = true
    XCTAssertTrue(config.fragment)
  }

  func testBringOfflineWritesFiles() throws {
    let output = try temporaryDirectory()
    let html = try service().bringOffline(to: output)
    let page = try XCTUnwrap(html.pages.first)
    XCTAssertTrue(FileManager.default.fileExists(atPath: page.path))
  }
}

final class HttpServerTests: XCTestCase {
  /// The only test that exercises the shape the app actually ships: render on
  /// demand, served over loopback into a web view.
  func testServesARenderedView() throws {
    let config = HtmlConfig()
    config.relativeResourcePaths = false
    let service = try HtmlTranslator.translate(
      file: try DecodedFile.decode(path: try Fixture.odt()), config: config)

    let server = HttpServer()
    try server.connect(service, prefix: "doc")
    let handle = try server.serve()
    defer { handle.stop() }

    XCTAssertGreaterThan(handle.port, 0)
    XCTAssertTrue(server.isRunning)

    let view = try XCTUnwrap(service.views.first)
    let url = handle.url(prefix: "doc").appendingPathComponent(view.path)

    let expectation = expectation(description: "served")
    var status = -1
    var bytes = 0
    URLSession.shared.dataTask(with: url) { data, response, _ in
      status = (response as? HTTPURLResponse)?.statusCode ?? -1
      bytes = data?.count ?? 0
      expectation.fulfill()
    }.resume()
    wait(for: [expectation], timeout: 30)

    XCTAssertEqual(status, 200)
    XCTAssertGreaterThan(bytes, 0)
  }

  func testStopIsIdempotent() throws {
    let handle = try HttpServer().serve()
    handle.stop()
    handle.stop()
  }
}

final class ElementTreeTests: XCTestCase {
  private func document() throws -> Document {
    try DecodedFile.decode(path: try Fixture.odt())
      .asDocumentFile().document()
  }

  func testWalksTheTree() throws {
    let root = try XCTUnwrap(try document().rootElement())
    let texts = Array(root.descendants(ofType: Text.self))
    XCTAssertEqual(texts.map(\.content), Fixture.odtText)
    XCTAssertTrue(
      root.descendants.allSatisfy { $0.exists },
      "the walk produced an element that does not exist")
  }

  /// `odr::Element` holds a bare pointer into the document, so an element that
  /// outlives its `Document` reference must still be safe to use.
  func testElementsKeepTheirDocumentAlive() throws {
    func rootOnly() throws -> Element {
      try XCTUnwrap(try document().rootElement())
    }
    let root = try rootOnly()
    XCTAssertNotEqual(root.type, .none)
    XCTAssertFalse(Array(root.descendants).isEmpty)
  }

  /// The receiver comes first, and nothing is walked until it is asked for —
  /// `subtree` reading as an `Array` means it built the whole document to hand
  /// out the root.
  func testSubtreeLeadsWithTheReceiver() throws {
    let root = try XCTUnwrap(try document().rootElement())
    let subtree = Array(root.subtree)
    XCTAssertEqual(subtree.count, Array(root.descendants).count + 1)
    XCTAssertTrue(subtree.first is TextRoot)
    XCTAssertFalse(root.subtree is [Element], "subtree is not lazy")
  }

  func testTypedNavigationReturnsTypedElements() throws {
    let root = try XCTUnwrap(try document().rootElement())
    XCTAssertTrue(root is TextRoot, "root of an odt is a TextRoot, got \(type(of: root))")
    XCTAssertNotNil(root.firstDescendant(ofType: Paragraph.self))
  }

  /// The fixture has no heading, so no marker.
  func testAParagraphOutsideANumberedOutlineHasNoMarker() throws {
    let root = try XCTUnwrap(try document().rootElement())
    let paragraphs = Array(root.descendants(ofType: Paragraph.self))
    XCTAssertEqual(paragraphs.map(\.marker), ["", "", "", ""])
  }

  func testFrameStyleCarriesGradientAndHatchFills() throws {
    let path = try write(
      #"<?xml version="1.0" encoding="UTF-8"?>"#
        + #"<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0""#
        + #" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0""#
        + #" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0""#
        + #" office:version="1.3""#
        + #" office:mimetype="application/vnd.oasis.opendocument.graphics">"#
        + #"<office:styles>"#
        + #"<draw:gradient draw:name="G" draw:style="radial""#
        + ##" draw:start-color="#ff0000" draw:end-color="#0000ff""##
        + #" draw:angle="45deg" draw:border="20%" draw:cx="25%" draw:cy="75%"/>"#
        + ##"<draw:hatch draw:name="H" draw:style="triple" draw:color="#3465a4""##
        + #" draw:distance="0.2cm" draw:rotation="450"/>"#
        + #"<style:style style:name="g" style:family="graphic">"#
        + #"<style:graphic-properties draw:fill="gradient" draw:fill-gradient-name="G"/>"#
        + #"</style:style>"#
        + #"<style:style style:name="h" style:family="graphic">"#
        + #"<style:graphic-properties draw:fill="hatch" draw:fill-hatch-name="H"/>"#
        + #"</style:style>"#
        + #"</office:styles>"#
        + #"<office:body><office:drawing><draw:page>"#
        + #"<draw:rect draw:style-name="g" svg:width="4cm" svg:height="2cm"/>"#
        + #"<draw:rect draw:style-name="h" svg:width="4cm" svg:height="2cm"/>"#
        + #"</draw:page></office:drawing></office:body></office:document>"#,
      as: "filled.fodg")
    let root = try XCTUnwrap(
      try DecodedFile.decode(path: path).asDocumentFile().document().rootElement())
    let frames = Array(root.descendants(ofType: Frame.self))
    XCTAssertEqual(frames.count, 2)

    XCTAssertNil(frames[0].style.fillHatch)
    let gradient = try XCTUnwrap(frames[0].style.fillGradient)
    XCTAssertEqual(gradient.style, .radial)
    XCTAssertEqual(
      [gradient.startColor.red, gradient.startColor.green, gradient.startColor.blue],
      [0xFF, 0x00, 0x00])
    XCTAssertEqual(
      [gradient.endColor.red, gradient.endColor.green, gradient.endColor.blue],
      [0x00, 0x00, 0xFF])
    XCTAssertEqual(gradient.angle, 45, accuracy: 1e-9)
    XCTAssertEqual(gradient.border, 0.2, accuracy: 1e-9)
    XCTAssertEqual(gradient.centerX, 0.25, accuracy: 1e-9)
    XCTAssertEqual(gradient.centerY, 0.75, accuracy: 1e-9)

    XCTAssertNil(frames[1].style.fillGradient)
    let hatch = try XCTUnwrap(frames[1].style.fillHatch)
    XCTAssertEqual(hatch.style, .triple)
    XCTAssertEqual([hatch.color.red, hatch.color.green, hatch.color.blue], [0x34, 0x65, 0xA4])
    XCTAssertEqual(hatch.distance.stringValue, "0.2cm")
    XCTAssertEqual(hatch.rotation, 45, accuracy: 1e-9)
  }

  func testPageBackgroundCarriesItsMasterPageBitmap() throws {
    let path = try write(
      #"<?xml version="1.0" encoding="UTF-8"?>"#
        + #"<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0""#
        + #" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0""#
        + #" office:version="1.3""#
        + #" office:mimetype="application/vnd.oasis.opendocument.graphics">"#
        + #"<office:styles><draw:fill-image draw:name="Red"><office:binary-data>"#
        + "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC"
        + #"</office:binary-data></draw:fill-image></office:styles>"#
        + #"<office:automatic-styles>"#
        + #"<style:style style:name="Mdp" style:family="drawing-page">"#
        + #"<style:drawing-page-properties draw:fill="bitmap""#
        + #" draw:fill-image-name="Red" style:repeat="no-repeat"/>"#
        + #"</style:style></office:automatic-styles>"#
        + #"<office:master-styles><style:master-page style:name="M" draw:style-name="Mdp"/>"#
        + #"</office:master-styles>"#
        + #"<office:body><office:drawing><draw:page draw:master-page-name="M"/>"#
        + #"</office:drawing></office:body></office:document>"#,
      as: "bitmap.fodg")
    let root = try XCTUnwrap(
      try DecodedFile.decode(path: path).asDocumentFile().document().rootElement())
    let page = try XCTUnwrap(Array(root.descendants(ofType: Page.self)).first)

    XCTAssertNil(page.background.fillGradient)
    let bitmap = try XCTUnwrap(page.background.fillBitmap)
    XCTAssertEqual(bitmap.repeat, .noRepeat)
    XCTAssertEqual(bitmap.file.size, 69)
    XCTAssertEqual(bitmap.href, "")
  }

  func testFrameTextPathIsSetForFontworkOnly() throws {
    let path = try write(
      #"<?xml version="1.0" encoding="UTF-8"?>"#
        + #"<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0""#
        + #" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0""#
        + #" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0""#
        + #" office:version="1.3""#
        + #" office:mimetype="application/vnd.oasis.opendocument.graphics">"#
        + #"<office:body><office:drawing><draw:page>"#
        + #"<draw:custom-shape svg:width="8cm" svg:height="2cm"><text:p>Fontwork</text:p><draw:enhanced-geometry svg:viewBox="0 0 21600 21600" draw:enhanced-path="M 0 0 L 21600 0 N M 0 21600 L 21600 21600 N" draw:text-path="true" draw:text-path-mode="shape"/></draw:custom-shape>"#
        + #"<draw:custom-shape svg:width="8cm" svg:height="2cm"><draw:enhanced-geometry svg:viewBox="0 0 21600 21600" draw:enhanced-path="M 0 0 L 21600 0 L 21600 21600 Z N"/></draw:custom-shape>"#
        + #"</draw:page></office:drawing></office:body></office:document>"#,
      as: "fontwork.fodg")
    let root = try XCTUnwrap(
      try DecodedFile.decode(path: path).asDocumentFile().document().rootElement())
    let frames = Array(root.descendants(ofType: Frame.self))
    XCTAssertEqual(frames.count, 2)

    XCTAssertEqual(frames[0].textPath?.intValue, TextPathMode.shape.rawValue)
    XCTAssertNil(frames[1].textPath)
  }

  func testImageDescriptionIsItsTextAlternative() throws {
    let path = try write(
      #"<?xml version="1.0" encoding="UTF-8"?>"#
        + #"<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0""#
        + #" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0""#
        + #" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0""#
        + #" xmlns:xlink="http://www.w3.org/1999/xlink""#
        + #" office:version="1.3""#
        + #" office:mimetype="application/vnd.oasis.opendocument.text">"#
        + #"<office:body><office:text><text:p>"#
        + #"<draw:frame><draw:image xlink:href="a.png"/><svg:title>A cat</svg:title></draw:frame>"#
        + #"<draw:frame><draw:image xlink:href="b.png"/></draw:frame>"#
        + #"</text:p></office:text></office:body></office:document>"#,
      as: "described.fodt")
    let root = try XCTUnwrap(
      try DecodedFile.decode(path: path).asDocumentFile().document().rootElement())
    let images = Array(root.descendants(ofType: Image.self))
    XCTAssertEqual(images.count, 2)

    XCTAssertEqual(images[0].imageDescription, "A cat")
    XCTAssertNil(images[1].imageDescription)
  }

  func testFrameStyleCarriesItsShadow() throws {
    let path = try write(
      #"<?xml version="1.0" encoding="UTF-8"?>"#
        + #"<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0""#
        + #" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0""#
        + #" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0""#
        + #" xmlns:loext="urn:org:documentfoundation:names:experimental:office:xmlns:loext:1.0""#
        + #" office:version="1.3""#
        + #" office:mimetype="application/vnd.oasis.opendocument.graphics">"#
        + #"<office:styles>"#
        + #"<style:style style:name="s" style:family="graphic">"#
        + #"<style:graphic-properties draw:shadow="visible""#
        + #" draw:shadow-offset-x="0.3cm" draw:shadow-offset-y="-0.1cm""#
        + ##" draw:shadow-color="#f49100" draw:shadow-opacity="40%""##
        + #" loext:shadow-blur="0.05cm"/>"#
        + #"</style:style>"#
        + #"<style:style style:name="n" style:family="graphic">"#
        + #"<style:graphic-properties draw:fill="none"/>"#
        + #"</style:style>"#
        + #"</office:styles>"#
        + #"<office:body><office:drawing><draw:page>"#
        + #"<draw:rect draw:style-name="s" svg:width="4cm" svg:height="2cm"/>"#
        + #"<draw:rect draw:style-name="n" svg:width="4cm" svg:height="2cm"/>"#
        + #"</draw:page></office:drawing></office:body></office:document>"#,
      as: "shadowed.fodg")
    let root = try XCTUnwrap(
      try DecodedFile.decode(path: path).asDocumentFile().document().rootElement())
    let frames = Array(root.descendants(ofType: Frame.self))
    XCTAssertEqual(frames.count, 2)

    let shadow = try XCTUnwrap(frames[0].style.shadow)
    XCTAssertEqual(shadow.offsetX.stringValue, "0.3cm")
    XCTAssertEqual(shadow.offsetY.stringValue, "-0.1cm")
    XCTAssertEqual(
      [shadow.color.red, shadow.color.green, shadow.color.blue, shadow.color.alpha],
      [0xF4, 0x91, 0x00, 102])
    XCTAssertEqual(shadow.blur.stringValue, "0.05cm")

    XCTAssertNil(frames[1].style.shadow)
  }
}

final class DocumentSaveTests: XCTestCase {
  private func document() throws -> Document {
    try DecodedFile.decode(path: try Fixture.odt())
      .asDocumentFile().document()
  }

  func testSetStyleMarksARun() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let text = try XCTUnwrap(root.firstDescendant(ofType: Text.self))

    let style = TextStyle()
    style.fontWeight = NSNumber(value: FontWeight.bold.rawValue)
    style.fontUnderline = true
    style.fontSize = Measure(string: "14pt")
    try text.setStyle(style)

    let saved = try XCTUnwrap(try document.saveToMemory())
    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("styled.odt")
    try saved.write(to: path)

    let reloaded = try DecodedFile.decode(path: path.path)
      .asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    let styled = try XCTUnwrap(reloadedRoot.firstDescendant(ofType: Text.self)).style
    XCTAssertEqual(styled.fontWeight?.intValue, FontWeight.bold.rawValue)
    XCTAssertEqual(styled.fontUnderline?.boolValue, true)
    XCTAssertEqual(styled.fontSize?.stringValue, "14pt")
    XCTAssertNil(styled.fontStyle)
  }

  func testSetStyleRefusesAFontShadow() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let text = try XCTUnwrap(root.firstDescendant(ofType: Text.self))

    let style = TextStyle()
    style.fontShadow = "1pt 1pt"
    XCTAssertThrowsError(try text.setStyle(style)) { error in
      XCTAssertEqual((error as NSError).code, ODRError.unsupportedOperation.rawValue)
    }
  }

  func testSetContentRefusesAnUnpairedSurrogate() throws {
    let root = try XCTUnwrap(try document().rootElement())
    let text = try XCTUnwrap(root.firstDescendant(ofType: Text.self))

    XCTAssertThrowsError(try text.setContent(unpairedSurrogate))
    XCTAssertEqual(text.content, "Portrait ")
  }

  func testSetStyleAlignsAParagraph() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let paragraph = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))

    let style = ParagraphStyle()
    style.textAlign = NSNumber(value: TextAlign.center.rawValue)
    try paragraph.setStyle(style)

    let saved = try XCTUnwrap(try document.saveToMemory())
    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("aligned.odt")
    try saved.write(to: path)

    let reloaded = try DecodedFile.decode(path: path.path)
      .asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    let aligned = try XCTUnwrap(reloadedRoot.firstDescendant(ofType: Paragraph.self)).style
    XCTAssertEqual(aligned.textAlign?.intValue, TextAlign.center.rawValue)
  }

  func testSetStyleIndentsTheFirstLine() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let paragraph = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))

    let style = ParagraphStyle()
    style.textIndent = Measure(string: "-0.5in")
    try paragraph.setStyle(style)

    let saved = try XCTUnwrap(try document.saveToMemory())
    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("indented.odt")
    try saved.write(to: path)

    let reloaded = try DecodedFile.decode(path: path.path)
      .asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    let indented = try XCTUnwrap(reloadedRoot.firstDescendant(ofType: Paragraph.self)).style
    XCTAssertEqual(indented.textIndent?.stringValue, "-0.5in")
  }

  func testSetListPutsAParagraphIntoAListAndOut() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let paragraph = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))
    XCTAssertNil(paragraph.list)

    try paragraph.setList(ParagraphList(type: .ordered, level: 0))
    let list = try XCTUnwrap(paragraph.list)
    XCTAssertEqual(list.type, .ordered)
    XCTAssertEqual(list.level, 0)
    let style = try XCTUnwrap(list.style)
    XCTAssertEqual(list, ParagraphList(type: .ordered, level: 0).withStyle(style))

    let item = try XCTUnwrap(root.firstDescendant(ofType: ListItem.self))
    let count = try XCTUnwrap(item.count)
    XCTAssertFalse(count.counter.isEmpty)
    XCTAssertEqual(count.level, 0)
    XCTAssertEqual(count.definition.format, .decimal)
    XCTAssertEqual(count.definition.start, 1)
    XCTAssertTrue(count.restarts)
    XCTAssertTrue(count.above.isEmpty)
    let definition = try XCTUnwrap(
      root.firstDescendant(ofType: List.self)?.definition)
    XCTAssertEqual(definition.style, style)
    XCTAssertNil(definition.family)
    XCTAssertTrue(definition.canRestart)
    XCTAssertFalse(definition.numbersHeadings)
    XCTAssertEqual(definition.levels.first?.format, .decimal)
    XCTAssertEqual(paragraph.listStart?.intValue, 1)
    try paragraph.setListStart(4)
    XCTAssertEqual(paragraph.listStart?.intValue, 4)
    try paragraph.setListStart(nil)
    XCTAssertEqual(paragraph.listLabel, ListLabel.numbered(.decimal))
    try paragraph.setListLabel(XCTUnwrap(ListLabel.numbered(.romanLower)))
    XCTAssertEqual(paragraph.listLabel?.format, .romanLower)
    XCTAssertNil(ListLabel.numbered(.bullet))

    try paragraph.removeList()
    XCTAssertNil(paragraph.list)
    XCTAssertNil(paragraph.listStart)
  }

  func testSetParagraphStyleRefusesALineHeight() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let paragraph = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))

    let style = ParagraphStyle()
    style.lineHeight = Measure(string: "12pt")
    XCTAssertThrowsError(try paragraph.setStyle(style)) { error in
      XCTAssertEqual((error as NSError).code, ODRError.unsupportedOperation.rawValue)
    }
  }

  func testLocaleIsTheLanguageOfTheDefaultStyle() throws {
    let document = try DecodedFile.decode(path: try Fixture.ods())
      .asDocumentFile().document()
    XCTAssertEqual(document.locale, "en-US")
  }

  func testSetCellStyleFillsACell() throws {
    let document = try DecodedFile.decode(path: try Fixture.ods())
      .asDocumentFile().document()
    let root = try XCTUnwrap(try document.rootElement())
    let sheet = try XCTUnwrap(root.firstDescendant(ofType: Sheet.self))

    let cellStyle = TableCellStyle()
    var yellow = ODRColor(red: 255, green: 255, blue: 0, alpha: 255)
    cellStyle.backgroundColor = NSValue(bytes: &yellow, objCType: "{ODRColor=CCCC}")
    cellStyle.horizontalAlign = NSNumber(value: HorizontalAlign.center.rawValue)
    let textStyle = TextStyle()
    textStyle.fontWeight = NSNumber(value: FontWeight.bold.rawValue)
    try sheet.setStyle(cellStyle, textStyle: textStyle, column: 0, row: 0)

    let saved = try XCTUnwrap(try document.saveToMemory())
    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("styled.ods")
    try saved.write(to: path)

    let reloaded = try DecodedFile.decode(path: path.path)
      .asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    let reloadedSheet = try XCTUnwrap(reloadedRoot.firstDescendant(ofType: Sheet.self))
    var fill = ODRColor()
    try XCTUnwrap(reloadedSheet.style(column: 0, row: 0).backgroundColor)
      .getValue(&fill, size: MemoryLayout<ODRColor>.size)
    XCTAssertEqual([fill.red, fill.green, fill.blue], [255, 255, 0])
    let cell = try XCTUnwrap(reloadedSheet.cell(column: 0, row: 0))
    let text = try XCTUnwrap(cell.firstDescendant(ofType: Text.self))
    XCTAssertEqual(text.style.fontWeight?.intValue, FontWeight.bold.rawValue)
  }

  func testInsertAndDeleteRowsMoveTheCells() throws {
    let document = try DecodedFile.decode(path: try Fixture.ods())
      .asDocumentFile().document()
    let root = try XCTUnwrap(try document.rootElement())
    let sheet = try XCTUnwrap(root.firstDescendant(ofType: Sheet.self))
    let text = try XCTUnwrap(
      try XCTUnwrap(sheet.cell(column: 0, row: 0)).firstDescendant(ofType: Text.self)
    ).content

    try sheet.insertRows(at: 0, count: 2)

    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("rows.ods")
    try XCTUnwrap(try document.saveToMemory()).write(to: path)
    let reloaded = try DecodedFile.decode(path: path.path)
      .asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    let reloadedSheet = try XCTUnwrap(reloadedRoot.firstDescendant(ofType: Sheet.self))
    let moved = try XCTUnwrap(reloadedSheet.cell(column: 0, row: 2))
    XCTAssertEqual(moved.firstDescendant(ofType: Text.self)?.content, text)

    try reloadedSheet.deleteRows(at: 0, count: 2)
    let back = try XCTUnwrap(reloadedSheet.cell(column: 0, row: 0))
    XCTAssertEqual(back.firstDescendant(ofType: Text.self)?.content, text)
  }

  func testInsertAndDeleteColumnsMoveTheCells() throws {
    let document = try DecodedFile.decode(path: try Fixture.ods())
      .asDocumentFile().document()
    let root = try XCTUnwrap(try document.rootElement())
    let sheet = try XCTUnwrap(root.firstDescendant(ofType: Sheet.self))
    let text = try XCTUnwrap(
      try XCTUnwrap(sheet.cell(column: 0, row: 0)).firstDescendant(ofType: Text.self)
    ).content

    try sheet.insertColumns(at: 0, count: 2)

    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("columns.ods")
    try XCTUnwrap(try document.saveToMemory()).write(to: path)
    let reloaded = try DecodedFile.decode(path: path.path)
      .asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    let reloadedSheet = try XCTUnwrap(reloadedRoot.firstDescendant(ofType: Sheet.self))
    let moved = try XCTUnwrap(reloadedSheet.cell(column: 2, row: 0))
    XCTAssertEqual(moved.firstDescendant(ofType: Text.self)?.content, text)

    try reloadedSheet.deleteColumns(at: 0, count: 2)
    let back = try XCTUnwrap(reloadedSheet.cell(column: 0, row: 0))
    XCTAssertEqual(back.firstDescendant(ofType: Text.self)?.content, text)
  }

  func testRecalculateComputesTheStaleFormulas() throws {
    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("formulas.fods")
    try (
      #"<?xml version="1.0" encoding="UTF-8"?>"#
        + #"<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0""#
        + #" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0""#
        + #" office:version="1.3""#
        + #" office:mimetype="application/vnd.oasis.opendocument.spreadsheet">"#
        + #"<office:body><office:spreadsheet><table:table table:name="s"><table:table-row>"#
        + #"<table:table-cell office:value-type="float" office:value="1"><text:p>1</text:p>"#
        + #"</table:table-cell><table:table-cell table:formula="of:=[.A1]*2""#
        + #" office:value-type="float" office:value="2"><text:p>2</text:p></table:table-cell>"#
        + #"<table:table-cell table:formula="of:=[.C1]+1"/>"#
        + #"</table:table-row></table:table></office:spreadsheet></office:body></office:document>"#
    ).write(to: path, atomically: true, encoding: .utf8)
    let document = try DecodedFile.decode(path: path.path).asDocumentFile().document()

    try document.edit(
      operations: #"{"version":3,"ops":[{"op":"setCell","sheet":0,"column":0,"row":0,"#
        + #""from":{"type":"empty"},"value":{"type":"number","number":5,"text":"5"}}]}"#)
    let result = try document.asSpreadsheet().recalculate()

    XCTAssertEqual(result.changed, [SheetPosition(sheet: 0, column: 1, row: 0)])
    XCTAssertEqual(result.circular, [SheetPosition(sheet: 0, column: 2, row: 0)])
    XCTAssertEqual(result.unevaluated, [])
    XCTAssertEqual(try document.recalculate().changed, [])
  }

  func testRecalculateAnswersEveryDocumentType() throws {
    XCTAssertEqual(try Document.create(fileType: .openDocumentText).recalculate().changed, [])
  }

  func testSetRowAndColumnStyleReachPastTheCells() throws {
    let document = try DecodedFile.decode(path: try Fixture.ods())
      .asDocumentFile().document()
    let root = try XCTUnwrap(try document.rootElement())
    let sheet = try XCTUnwrap(root.firstDescendant(ofType: Sheet.self))

    let cellStyle = TableCellStyle()
    var yellow = ODRColor(red: 255, green: 255, blue: 0, alpha: 255)
    cellStyle.backgroundColor = NSValue(bytes: &yellow, objCType: "{ODRColor=CCCC}")
    try sheet.setStyle(cellStyle, textStyle: TextStyle(), row: 40)
    try sheet.setStyle(cellStyle, textStyle: TextStyle(), column: 30)

    for (column, row) in [(UInt32(0), UInt32(40)), (30, 90)] {
      var fill = ODRColor()
      try XCTUnwrap(sheet.style(column: column, row: row).backgroundColor)
        .getValue(&fill, size: MemoryLayout<ODRColor>.size)
      XCTAssertEqual([fill.red, fill.green, fill.blue], [255, 255, 0])
    }
  }

  func testSetCellStyleRefusesWhatNoEngineWrites() throws {
    let document = try DecodedFile.decode(path: try Fixture.ods())
      .asDocumentFile().document()
    let root = try XCTUnwrap(try document.rootElement())
    let sheet = try XCTUnwrap(root.firstDescendant(ofType: Sheet.self))

    let cellStyle = TableCellStyle()
    cellStyle.wrapText = true
    XCTAssertThrowsError(
      try sheet.setStyle(cellStyle, textStyle: TextStyle(), column: 0, row: 0)
    ) { error in
      XCTAssertEqual((error as NSError).code, ODRError.unsupportedOperation.rawValue)
    }
  }

  func testSaveToMemoryCarriesAnEdit() throws {
    let document = try self.document()
    XCTAssertTrue(document.isSavable)

    let root = try XCTUnwrap(try document.rootElement())
    let text = try XCTUnwrap(root.firstDescendant(ofType: Text.self))
    try text.setContent("saved to memory")

    let saved = try XCTUnwrap(try document.saveToMemory())
    XCTAssertFalse(saved.isEmpty)

    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("from-memory.odt")
    try saved.write(to: path)

    let reloaded = try DecodedFile.decode(path: path.path)
      .asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    XCTAssertTrue(
      reloadedRoot.descendants(ofType: Text.self).contains { $0.content == "saved to memory" })
  }
}

final class DocumentStructuralEditTests: XCTestCase {
  private func document() throws -> Document {
    try DecodedFile.decode(path: try Fixture.odt())
      .asDocumentFile().document()
  }

  func testAPasswordIsKeptUntilItIsRemoved() throws {
    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("password.odt").path
    try document().save(to: path, password: "secret")
    let encrypted = try DecodedFile.decode(path: path)
    XCTAssertTrue(encrypted.isPasswordEncrypted)

    let decrypted = try encrypted.decrypt(withPassword: "secret")
      .asDocumentFile().document()
    XCTAssertFalse(decrypted.isSavable)
    decrypted.removePassword()
    try decrypted.save(to: path)
    XCTAssertFalse(try DecodedFile.decode(path: path).isPasswordEncrypted)
  }

  func testElementByIdentifierResolvesWhatIdentifierHandedOut() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let run = try XCTUnwrap(root.firstDescendant(ofType: Text.self))

    let found = try XCTUnwrap(document.element(identifier: run.identifier))

    XCTAssertEqual((found as? Text)?.content, run.content)
    XCTAssertNil(document.element(identifier: 999_999))
  }

  func testInsertedRunsSurroundTheAnchor() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let run = try XCTUnwrap(root.firstDescendant(ofType: Text.self))

    let before = try XCTUnwrap(try document.insertText(before: run, text: "before "))
    let after = try XCTUnwrap(try document.insertText(after: run, text: " after"))

    XCTAssertEqual(before.content, "before ")
    XCTAssertEqual(after.content, " after")
    XCTAssertEqual(
      root.descendants(ofType: Text.self).prefix(3).map(\.content),
      ["before ", Fixture.odtText[0], " after"])
  }

  func testAnAddedParagraphTakesAnAddedRun() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let first = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))

    let added = try XCTUnwrap(try document.insertParagraph(after: first))
    let run = try XCTUnwrap(try document.appendText(to: added, text: "a new paragraph"))

    XCTAssertEqual(run.content, "a new paragraph")
    XCTAssertTrue(
      root.descendants(ofType: Text.self).contains { $0.content == "a new paragraph" })
  }

  func testRemoveTakesTheElementOut() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let run = try XCTUnwrap(root.firstDescendant(ofType: Text.self))

    try document.remove(run)

    // The fixture repeats its runs, so what proves the removal is the sequence.
    XCTAssertEqual(
      root.descendants(ofType: Text.self).map(\.content),
      Array(Fixture.odtText.dropFirst()))
  }

  func testSplitAndMergeAreInverse() throws {
    let document = try self.document()
    let root = try XCTUnwrap(try document.rootElement())
    let first = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))
    let run = try XCTUnwrap(first.firstDescendant(ofType: Text.self))

    _ = try document.splitParagraph(first, after: run)
    try document.mergeParagraphWithNext(first)

    XCTAssertEqual(root.descendants(ofType: Text.self).map(\.content), Fixture.odtText)
  }
}

final class TextFileEditTests: XCTestCase {
  func testWritesAnEditBack() throws {
    let path = try write("hello text file\n", as: "note.txt")
    let file = try DecodedFile.decode(path: path).asTextFile()
    XCTAssertTrue(file.isSavable)

    let edited = try XCTUnwrap(
      try file.writeEdited(
        operations: #"{"version":3,"ops":[{"op":"setContent","from":"","text":"rewritten"}]}"#))

    XCTAssertEqual(String(data: edited, encoding: .utf8), "rewritten")
  }

  func testEditFittingAnswersWhatItLeftOut() throws {
    let path = try write("a,b\nc,d\n", as: "table.csv")
    let document = try DecodedFile.decode(path: path).asCsvFile().document()
    let cell = { (column: Int, type: String) in
      #"{"op":"setCell","sheet":0,"column":\#(column),"row":0,"#
        + #""from":{"type":"empty"},"#
        + #""value":{"type":"\#(type)","text":"edited"}}"#
    }

    let refused = try document.editFitting(
      operations: #"{"version":3,"ops":[\#(cell(0, "picture")),\#(cell(1, "string"))]}"#)

    XCTAssertEqual(refused.map(\.index), [0])
    XCTAssertEqual(refused.first?.op, "setCell")
    XCTAssertEqual(
      String(data: try document.saveToMemory(), encoding: .utf8)?.hasPrefix("a,edited"), true)
  }

  func testEditsAndSavesLikeADocument() throws {
    let path = try write("hello text file\n", as: "note.txt")
    let file = try DecodedFile.decode(path: path).asTextFile()

    try file.edit(
      operations: #"{"version":3,"ops":[{"op":"setContent","from":"","text":"rewritten"}]}"#)

    XCTAssertEqual(try file.text(), "rewritten")
    XCTAssertEqual(String(data: try file.saveToMemory(), encoding: .utf8), "rewritten")
    let saved = (path as NSString).deletingLastPathComponent + "/saved.txt"
    try file.save(to: saved)
    XCTAssertEqual(try String(contentsOfFile: saved, encoding: .utf8), "rewritten")
  }

  func testEditableContent() throws {
    let csv = try DecodedFile.decode(path: write("a,b\nc,d\n", as: "table.csv"))
    let document = try csv.findDocument()
    XCTAssertNotNil(document)
    XCTAssertEqual(csv.editableContent(document: document), .document)

    let text = try DecodedFile.decode(path: write("plain", as: "note.txt"))
    XCTAssertNil(try text.findDocument())
    XCTAssertEqual(text.editableContent(document: nil), .text)
  }
}

final class PdfAnnotationTests: XCTestCase {
  private static let highlight = """
    {"version": 1, "annotations": [{"page": 0, "type": "highlight",
     "quads": [[72, 700, 300, 700, 72, 688, 300, 688]],
     "color": [1, 0.9, 0.2]}]}
    """

  func testAnnotateIsDeclaredForPdf() throws {
    let capabilities = Odr.capabilities(fileType: .portableDocumentFormat)
    XCTAssertTrue(capabilities.annotate)
  }

  func testAnnotateAppendsToTheSource() throws {
    let path = try Fixture.pdf()
    let source = try Data(contentsOf: URL(fileURLWithPath: path))

    let file = try DecodedFile.decode(path: path).asPdfFile()
    let result = try file.annotate(Self.highlight)

    XCTAssertGreaterThan(result.count, source.count)
    // the source is copied through and the annotation written after it
    XCTAssertEqual(result.prefix(source.count), source)

    let text = String(decoding: result, as: UTF8.self)
    XCTAssertTrue(text.contains("/Highlight"))
    XCTAssertTrue(text.contains("/Subtype /Form"))
  }

  func testAnnotateRefusesAPayloadItDoesNotUnderstand() throws {
    let file = try DecodedFile.decode(path: try Fixture.pdf()).asPdfFile()
    XCTAssertThrowsError(try file.annotate("{\"version\": 4}"))
    XCTAssertThrowsError(try file.annotate("not json"))
  }

  func testTakesPagesOfAnotherPdf() throws {
    let file = try DecodedFile.decode(path: try Fixture.pdf()).asPdfFile()
    let other = try DecodedFile.decode(path: try Fixture.twoPagePdf()).asPdfFile()
    let payload = "{\"version\": 3, \"pages\": [{\"page\": 0}, {\"source\": \"a\", \"page\": 1}]}"
    for result in [
      try file.annotate(payload, sources: ["a": other]),
      try file.exportPages(payload, sources: ["a": other]),
    ] {
      let url = FileManager.default.temporaryDirectory
        .appendingPathComponent("\(UUID().uuidString).pdf")
      try result.write(to: url)
      defer { try? FileManager.default.removeItem(at: url) }
      let copy = try DecodedFile.decode(path: url.path).asPdfFile()
      XCTAssertEqual(try copy.document().pageCount, 2)
    }
    XCTAssertThrowsError(try file.annotate(payload))
  }

  func testExportPagesWritesANewFile() throws {
    let file = try DecodedFile.decode(path: try Fixture.twoPagePdf()).asPdfFile()
    let result = try file.exportPages("{\"version\": 2, \"pages\": [{\"page\": 1}]}")
    let url = FileManager.default.temporaryDirectory
      .appendingPathComponent("\(UUID().uuidString).pdf")
    try result.write(to: url)
    defer { try? FileManager.default.removeItem(at: url) }

    let copy = try DecodedFile.decode(path: url.path).asPdfFile()
    XCTAssertEqual(try copy.document().pageCount, 1)
    XCTAssertThrowsError(
      try file.exportPages("{\"version\": 2, \"pages\": [{\"page\": 9}]}"))
  }
}

final class PdfDocumentTests: XCTestCase {
  private func open() throws -> PdfDocument {
    try DecodedFile.decode(path: try Fixture.twoPagePdf()).asPdfFile().document()
  }

  private func assertRect(
    _ rect: PdfRect?, _ x1: Double, _ y1: Double, _ x2: Double, _ y2: Double,
    file: StaticString = #filePath, line: UInt = #line
  ) {
    XCTAssertEqual(rect?.x1, x1, file: file, line: line)
    XCTAssertEqual(rect?.y1, y1, file: file, line: line)
    XCTAssertEqual(rect?.x2, x2, file: file, line: line)
    XCTAssertEqual(rect?.y2, y2, file: file, line: line)
  }

  func testReadsThePageTree() throws {
    let document = try open()

    XCTAssertEqual(document.pageCount, 2)
    let first = try document.page(0)
    XCTAssertEqual(first.index, 0)
    XCTAssertEqual(first.reference.objectId, 3)
    assertRect(first.mediaBox, 0, 0, 200, 300)
    assertRect(first.cropBox, 10, 10, 190, 290)
    XCTAssertEqual(first.cropBox.width, 180)
    XCTAssertEqual(first.rotation, 90)

    let second = try document.pages()[1]
    assertRect(second.cropBox, 0, 0, 100, 100)
    XCTAssertTrue(try second.annotations().isEmpty)
    XCTAssertTrue(try second.content().isEmpty)

    XCTAssertEqual(first, try document.page(0))
    XCTAssertNotEqual(first, second)
    XCTAssertThrowsError(try document.page(2))
  }

  func testReadsObjects() throws {
    let document = try open()

    let root = try document.trailer().get("Root")
    XCTAssertEqual(root.type, .reference)
    XCTAssertEqual(try root.asReference().objectId, 1)
    XCTAssertEqual(try root.asReference().stringValue, "1 0 R")

    let catalog = try document.catalog()
    XCTAssertEqual(try catalog.keys(), ["Pages", "Type"])
    XCTAssertTrue(try catalog.get("Missing").isNull)

    let pages = try catalog.get("Pages").resolve()
    XCTAssertEqual(try pages.get("Count").asInteger(), 2)
    XCTAssertEqual(try pages.get("Kids").size(), 2)
    XCTAssertEqual(try pages.get("Kids").at(1).asReference().objectId, 4)
    XCTAssertThrowsError(try pages.get("Kids").at(2))

    let font = try document.object(PdfObjectReference(objectId: 5, generation: 0))
    XCTAssertEqual(try font.get("BaseFont").asName(), "Helvetica")
    XCTAssertThrowsError(try font.get("BaseFont").asString()) { error in
      XCTAssertEqual((error as NSError).code, ODRError.valueNotStated.rawValue)
    }

    XCTAssertTrue(
      try document.object(PdfObjectReference(objectId: 99, generation: 0)).isNull)
    XCTAssertEqual(
      try document.object(PdfObjectReference(objectId: 8, generation: 0))
        .get("Contents").asString(),
      Data("Note".utf8))
  }

  func testReadsAnnotations() throws {
    let annotations = try open().page(0).annotations()
    XCTAssertEqual(annotations.count, 2)

    let highlight = annotations[0]
    XCTAssertEqual(highlight.reference?.objectId, 8)
    XCTAssertEqual(highlight.subtype, "Highlight")
    assertRect(highlight.rect, 10, 20, 100, 50)
    XCTAssertEqual(highlight.contents, "Note")
    XCTAssertEqual(highlight.color?.red, 255)
    XCTAssertEqual(highlight.color?.green, 0)
    XCTAssertTrue(try highlight.content().isEmpty)
    XCTAssertEqual(try highlight.object().get("Subtype").asName(), "Highlight")

    let link = annotations[1]
    XCTAssertNil(link.reference)
    XCTAssertEqual(link.subtype, "Link")
    XCTAssertEqual(link.contents, "\u{e4}")
    XCTAssertNil(link.color)
  }

  func testReadsFontsAndImages() throws {
    let page = try open().page(0)

    let fonts = try page.fonts()
    XCTAssertEqual(fonts.count, 1)
    XCTAssertEqual(fonts[0].reference?.objectId, 5)
    XCTAssertEqual(fonts[0].subtype, "Type1")
    XCTAssertEqual(fonts[0].name, "Helvetica")
    XCTAssertFalse(fonts[0].isEmbedded)

    let images = try page.images()
    XCTAssertEqual(images.count, 1)
    XCTAssertEqual(images[0].reference.objectId, 7)
    XCTAssertEqual(images[0].width, 1)
    XCTAssertEqual(images[0].height, 1)
    XCTAssertEqual(images[0].mimeType, "image/png")
    XCTAssertEqual(images[0].data.first, 0x89)
    XCTAssertEqual(try images[0].object().get("Subtype").asName(), "Image")
  }

  func testReadsANameThatIsNotUtf8() throws {
    var data = try Data(contentsOf: URL(fileURLWithPath: try Fixture.twoPagePdf()))
    let name = try XCTUnwrap(data.range(of: Data("/Helvetica".utf8)))
    // as long as the name it replaces
    data.replaceSubrange(name, with: Data("/#CB#CEabc".utf8))
    let path = FileManager.default.temporaryDirectory
      .appendingPathComponent("odr-not-utf8.pdf")
    try data.write(to: path)

    let page = try DecodedFile.decode(path: path.path).asPdfFile().document().page(0)
    XCTAssertEqual(try page.fonts()[0].name, "\u{FFFD}\u{FFFD}abc")
  }

  func testWritesPagesOfSeveralDocuments() throws {
    let document = try open()
    let turned = PdfPageEdit.of(try document.page(0)).rotated(90)
    XCTAssertEqual(turned.page, try document.page(0))
    XCTAssertNil(PdfPageEdit.blank().page)

    let data = try Odr.writePdf([.of(try open().page(1)), .blank(), turned])
    let path = FileManager.default.temporaryDirectory
      .appendingPathComponent("\(UUID().uuidString).pdf")
    try data.write(to: path)
    defer { try? FileManager.default.removeItem(at: path) }
    let written = try DecodedFile.decode(path: path.path).asPdfFile().document()
    XCTAssertEqual(written.pageCount, 3)
    XCTAssertEqual(try written.page(2).rotation, 180)
    XCTAssertThrowsError(try Odr.writePdf([.blank()]))
    XCTAssertThrowsError(try Odr.writePdf([turned.rotated(45)]))
  }

  func testReadsPageContent() throws {
    let page = try open().page(0)
    let content = try page.content()
    XCTAssertEqual(content.count, 4)

    let line = try XCTUnwrap(content[0] as? PdfPath)
    XCTAssertTrue(line.stroke)
    XCTAssertFalse(line.fill)
    XCTAssertEqual(line.strokeColor.red, 255)
    XCTAssertEqual(line.lineWidth, 2)
    XCTAssertEqual(line.lineCap, .round)
    XCTAssertEqual(line.subpaths.count, 1)
    XCTAssertEqual(line.subpaths[0].start.x, 10)
    XCTAssertEqual(line.subpaths[0].segments[0].type, .line)
    XCTAssertEqual(line.subpaths[0].segments[0].end.x, 50)

    let curve = try XCTUnwrap(content[1] as? PdfPath)
    XCTAssertTrue(curve.fill)
    XCTAssertFalse(curve.hasFillPattern)
    XCTAssertEqual(curve.fillColor.blue, 255)
    let cubic = curve.subpaths[0].segments[0]
    XCTAssertEqual(cubic.type, .cubic)
    XCTAssertEqual(cubic.control1.x, 20)
    XCTAssertEqual(cubic.control1.y, 30)

    let text = try XCTUnwrap(content[2] as? PdfText)
    XCTAssertEqual(text.text, "Hello")
    XCTAssertEqual(text.size, 12)
    XCTAssertEqual(text.transform.e, 20)
    XCTAssertEqual(text.transform.f, 30)
    XCTAssertGreaterThan(text.width, 0)
    XCTAssertEqual(text.renderingMode, .fill)
    XCTAssertEqual(text.font, try page.fonts()[0])

    let draw = try XCTUnwrap(content[3] as? PdfImageDraw)
    XCTAssertEqual(draw.transform.a, 10)
    XCTAssertEqual(draw.transform.e, 60)
    XCTAssertEqual(draw.image, try page.images()[0])
    XCTAssertEqual(draw.data, try page.images()[0].data)
  }

  func testHandlesOutliveTheFileAndDocument() throws {
    var annotations: [PdfAnnotation] = []
    do {
      annotations = try open().page(0).annotations()
    }
    XCTAssertEqual(annotations[0].contents, "Note")
  }
}

final class MeasureTests: XCTestCase {
  func testConstructionReturnsNilOnFailure() throws {
    let parsed = try XCTUnwrap(Measure(string: "2.5cm"))
    XCTAssertEqual(parsed.magnitude, 2.5)
    XCTAssertEqual(parsed.unit, "cm")
    XCTAssertEqual(Measure(magnitude: 2.5, unit: "cm").stringValue, "2.5cm")
    XCTAssertEqual(Measure(string: "12")?.unit, "")
    for invalid in ["", "invalid", "1e999px"] {
      XCTAssertNil(Measure(string: invalid), invalid)
    }
  }

  /// What has no error to report takes the default instead.
  func testAnUnpairedSurrogateDoesNotCrash() {
    XCTAssertEqual(Measure(magnitude: 2.5, unit: unpairedSurrogate).stringValue, "2.5")
    XCTAssertNil(HtmlConfig(outputPath: unpairedSurrogate).outputPath)
    XCTAssertTrue(Logger.stdio(name: unpairedSurrogate, level: .error).willLog(.fatal))
  }
}

final class TableAddressTests: XCTestCase {
  func testRoundTrips() throws {
    XCTAssertEqual(TableAddress.columnNumber(from: "C"), 2)
    XCTAssertEqual(TableAddress.rowNumber(from: "5"), 4)
    XCTAssertEqual(TableAddress.string(fromColumn: 2), "C")
    var position = TablePosition(column: 0, row: 0)
    try TableAddress.position(&position, from: "C5")
    XCTAssertEqual(position.column, 2)
    XCTAssertEqual(position.row, 4)
  }
}

final class DocumentCreateTests: XCTestCase {
  func testCreateMakesEveryTypeThatStatesCreate() throws {
    for number in Odr.allFileTypes {
      let type = try XCTUnwrap(FileType(rawValue: number.intValue))
      guard Odr.capabilities(fileType: type).create else { continue }
      let document = try Document.create(fileType: type)
      XCTAssertEqual(document.fileType, type)
      XCTAssertTrue(document.isEditable)
    }
  }

  func testCreateRefusesATypeWithoutCreate() {
    XCTAssertThrowsError(try Document.create(fileType: .legacyWordDocument)) { error in
      XCTAssertEqual((error as NSError).code, ODRError.unsupportedFileType.rawValue)
    }
  }

  func testACreatedDocumentTakesAnEditThroughASave() throws {
    let document = try Document.create(fileType: .openDocumentText)
    let root = try XCTUnwrap(try document.rootElement())
    let paragraph = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))
    XCTAssertNotNil(try document.appendText(to: paragraph, text: "written in swift"))

    let path = URL(fileURLWithPath: try temporaryDirectory())
      .appendingPathComponent("created.odt")
    try XCTUnwrap(try document.saveToMemory()).write(to: path)

    let reloaded = try DecodedFile.decode(path: path.path).asDocumentFile().document()
    let reloadedRoot = try XCTUnwrap(try reloaded.rootElement())
    XCTAssertEqual(
      reloadedRoot.descendants(ofType: Text.self).map { $0.content }, ["written in swift"])
  }

  private func reopen(_ document: Document, as name: String) throws -> Document {
    let path = URL(fileURLWithPath: try temporaryDirectory()).appendingPathComponent(name)
    try XCTUnwrap(try document.saveToMemory()).write(to: path)
    return try DecodedFile.decode(path: path.path).asDocumentFile().document()
  }

  func testInsertSheetNamesAndPlacesIt() throws {
    for (type, suffix) in [(FileType.openDocumentSpreadsheet, "ods"), (.officeOpenXmlWorkbook, "xlsx")]
    {
      let document = try Document.create(fileType: type).asSpreadsheet()

      XCTAssertEqual(try document.insertSheet(at: 0, name: "Front").name, "Front")
      XCTAssertEqual(try document.insertSheet(at: 2, name: "").name, "Sheet3")
      XCTAssertThrowsError(try document.insertSheet(at: 0, name: "front"))

      let root = try XCTUnwrap(try reopen(document, as: "sheets.\(suffix)").rootElement())
      XCTAssertEqual(
        root.children.compactMap { ($0 as? Sheet)?.name }, ["Front", "Sheet1", "Sheet3"])
    }
  }

  func testASlideFromALayoutAndATextBoxSurviveASave() throws {
    for (type, suffix) in [
      (FileType.openDocumentPresentation, "odp"), (.officeOpenXmlPresentation, "pptx"),
    ] {
      let document = try Document.create(fileType: type).asPresentation()

      let layouts = try document.slideLayouts()
      XCTAssertEqual(
        layouts.map { $0.name },
        [
          "Title Slide", "Title and Content", "Section Header", "Two Content", "Title Only",
          "Blank",
        ])
      XCTAssertEqual(layouts[1].children.count, 2)

      let slide = try document.insertSlide(at: 1, layout: 1)
      XCTAssertEqual(slide.children.count, 2)
      let title = try XCTUnwrap(slide.children[0].firstDescendant(ofType: Paragraph.self))
      XCTAssertNotNil(try document.appendText(to: title, text: "Agenda"))

      let box = try document.insertTextBox(
        on: slide, x: Measure(magnitude: 2, unit: "cm"), y: Measure(magnitude: 12, unit: "cm"),
        width: Measure(magnitude: 10, unit: "cm"), height: Measure(magnitude: 1.5, unit: "cm"))
      let note = try XCTUnwrap(box.firstDescendant(ofType: Paragraph.self))
      XCTAssertNotNil(try document.appendText(to: note, text: "note"))
      try box.move(x: Measure(magnitude: 3, unit: "cm"), y: Measure(magnitude: 12, unit: "cm"))
      try box.resize(
        width: Measure(magnitude: 11, unit: "cm"), height: Measure(magnitude: 1.5, unit: "cm"))
      XCTAssertThrowsError(
        try box.resize(
          width: Measure(magnitude: 0, unit: "cm"), height: Measure(magnitude: 1, unit: "cm")))
      XCTAssertThrowsError(
        try document.insertTextBox(
          on: slide, x: Measure(magnitude: 2, unit: "cm"), y: Measure(magnitude: 12, unit: "cm"),
          width: Measure(magnitude: 0, unit: "cm"), height: Measure(magnitude: 1, unit: "cm")))
      XCTAssertThrowsError(try document.insertSlide(at: 9, layout: 0))
      let one = Measure(magnitude: 1, unit: "cm")
      let gif = Data("GIF89a".utf8)
      _ = try document.insertImage(
        on: slide, x: one, y: one, width: one, height: one, data: gif, mediaType: "image/gif")
      XCTAssertThrowsError(
        try document.insertImage(
          on: slide, x: one, y: one, width: one, height: one, data: gif, mediaType: "image/svg"))
      let red = Color(red: 255, green: 0, blue: 0, alpha: 255)
      let stroke = try document.insertStroke(
        on: slide, points: [72, 72, 144, 90], color: red, width: Measure(magnitude: 2, unit: "pt"))
      XCTAssertEqual(stroke.style.cap, .round)
      XCTAssertThrowsError(
        try document.insertStroke(on: slide, points: [72], color: red, width: one))

      let root = try XCTUnwrap(try reopen(document, as: "slides.\(suffix)").rootElement())
      XCTAssertEqual(root.children.count, 2)
      XCTAssertEqual(
        root.children[1].descendants(ofType: Text.self).map { $0.content }, ["Agenda", "note"])
      XCTAssertEqual(root.children[1].children.count, 5)
    }
  }

  func testACommentReadsAsAnAnnotation() throws {
    let path = try write(
      #"<?xml version="1.0" encoding="UTF-8"?><office:document"#
        + #" xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0""#
        + #" xmlns:dc="http://purl.org/dc/elements/1.1/""#
        + #" office:mimetype="application/vnd.oasis.opendocument.text">"#
        + "<office:body><office:text><text:p>a<office:annotation>"
        + "<dc:creator>Ann</dc:creator><text:p>note</text:p>"
        + "</office:annotation>b</text:p></office:text></office:body>"
        + "</office:document>",
      as: "comment.fodt")
    let document = try DecodedFile.decode(path: path).asDocumentFile().document()
    let root = try XCTUnwrap(document.rootElement())
    let annotation = try XCTUnwrap(root.firstDescendant(ofType: Annotation.self))
    XCTAssertEqual(annotation.author, "Ann")
    XCTAssertNil(annotation.date)

    let paragraph = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))
    let added = try document.appendAnnotation(
      to: paragraph, author: "Bo", date: "2024-05-01T09:30:00Z", text: "more")
    XCTAssertEqual(added.author, "Bo")
    XCTAssertThrowsError(
      try document.appendAnnotation(to: paragraph, author: "", date: "", text: "a\nb"))
  }

  func testATableGoesBeforeAParagraphOfTheBody() throws {
    let document = try Document.create(fileType: .openDocumentText)
    let root = try XCTUnwrap(document.rootElement())
    let first = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))
    let table = try document.insertTable(before: first, rows: 2, columns: 3)
    XCTAssertEqual(table.dimensions.rows, 2)
    XCTAssertThrowsError(try document.insertTable(before: first, rows: 0, columns: 1))
    try table.insertRows(at: 1, count: 2)
    try table.deleteColumns(at: 0, count: 1)
    XCTAssertEqual(table.dimensions.rows, 4)
    XCTAssertEqual(table.dimensions.columns, 2)
    XCTAssertThrowsError(try table.insertColumns(at: 3, count: 1))
  }

  func testInsertStrokeInAText() throws {
    let document = try Document.create(fileType: .openDocumentText)
    let root = try XCTUnwrap(document.rootElement())
    let paragraph = try XCTUnwrap(root.firstDescendant(ofType: Paragraph.self))
    let stroke = try document.insertStroke(
      in: paragraph, points: [72, 72, 144, 90],
      color: Color(red: 255, green: 0, blue: 0, alpha: 255),
      width: Measure(magnitude: 2, unit: "pt"))
    XCTAssertEqual(stroke.style.cap, .round)
  }

  func testMoveAndRemoveSheets() throws {
    for type in [FileType.openDocumentSpreadsheet, .officeOpenXmlWorkbook] {
      let document = try Document.create(fileType: type).asSpreadsheet()
      _ = try document.insertSheet(at: 1, name: "B")
      let last = try document.insertSheet(at: 2, name: "C")

      try document.moveSheet(last, to: 0)
      let root = try XCTUnwrap(document.rootElement())
      try document.remove(root.children[1])
      XCTAssertThrowsError(try document.moveSheet(last, to: 2))

      XCTAssertEqual(root.children.compactMap { ($0 as? Sheet)?.name }, ["C", "B"])
      let stroke = try document.insertStroke(
        on: last, points: [72, 72, 144, 90], color: Color(red: 255, green: 0, blue: 0, alpha: 255),
        width: Measure(magnitude: 2, unit: "pt"))
      XCTAssertEqual(stroke.style.cap, .round)
      try document.remove(last)
      XCTAssertThrowsError(try document.remove(root.children[0]))
    }
  }

  func testMoveAndRemoveSlides() throws {
    for (type, suffix) in [
      (FileType.openDocumentPresentation, "odp"), (.officeOpenXmlPresentation, "pptx"),
    ] {
      let document = try Document.create(fileType: type).asPresentation()
      let blank = try document.insertSlide(at: 1, layout: 5)
      _ = try document.insertSlide(at: 2, layout: 4)

      try document.moveSlide(blank, to: 0)
      try document.remove(try XCTUnwrap(document.rootElement()).children[1])
      XCTAssertThrowsError(try document.moveSlide(blank, to: 2))

      let root = try XCTUnwrap(try reopen(document, as: "moved.\(suffix)").rootElement())
      XCTAssertEqual(root.children.map { $0.children.count }, [0, 1])
    }
  }

  func testAHandleIsOnlyForItsDocumentType() throws {
    let document = try Document.create(fileType: .openDocumentText)

    XCTAssertEqual(try document.asTextDocument().documentType, .text)
    XCTAssertThrowsError(try document.asSpreadsheet())
    XCTAssertThrowsError(try document.asPresentation())
    XCTAssertThrowsError(try document.asDrawing())
  }

  func testADrawingPageTakesATextBox() throws {
    let path = try write(
      #"<?xml version="1.0" encoding="UTF-8"?>"#
        + #"<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0""#
        + #" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0""#
        + #" office:version="1.3""#
        + #" office:mimetype="application/vnd.oasis.opendocument.graphics">"#
        + #"<office:body><office:drawing><draw:page draw:name="p"/>"#
        + #"</office:drawing></office:body></office:document>"#,
      as: "empty.fodg")
    let document = try DecodedFile.decode(path: path).asDocumentFile().document().asDrawing()
    let page = try XCTUnwrap(try document.rootElement()).children[0]

    let box = try document.insertTextBox(
      on: page, x: Measure(magnitude: 2, unit: "cm"), y: Measure(magnitude: 2, unit: "cm"),
      width: Measure(magnitude: 8, unit: "cm"), height: Measure(magnitude: 2, unit: "cm"))
    let paragraph = try XCTUnwrap(box.firstDescendant(ofType: Paragraph.self))
    XCTAssertNotNil(try document.appendText(to: paragraph, text: "drawn"))

    let root = try XCTUnwrap(try reopen(document, as: "drawn.fodg").rootElement())
    XCTAssertEqual(root.descendants(ofType: Text.self).map { $0.content }, ["drawn"])
  }
}

import Foundation

public typealias PdfObjectReference = ODRPdfObjectReference
public typealias PdfRect = ODRPdfRect
public typealias PdfMatrix = ODRPdfMatrix
public typealias PdfPoint = ODRPdfPoint
public typealias PdfPathSegment = ODRPdfPathSegment

extension NSValue {
  fileprivate func unboxed<T>(_ empty: T) -> T {
    var value = empty
    withUnsafeMutablePointer(to: &value) {
      getValue(UnsafeMutableRawPointer($0), size: MemoryLayout<T>.size)
    }
    return value
  }
}

extension PdfObjectReference {
  /// `12 0 R`, as a file writes it.
  public var stringValue: String { "\(objectId) \(generation) R" }
}

extension PdfRect {
  public var width: Double { x2 - x1 }
  public var height: Double { y2 - y1 }
}

extension PdfSubpath {
  public var segments: [PdfPathSegment] {
    __segments.map { $0.unboxed(PdfPathSegment()) }
  }
}

extension PdfFont {
  /// `nil` for a font written directly into its resource dictionary.
  public var reference: PdfObjectReference? {
    __reference?.unboxed(PdfObjectReference())
  }
}

extension PdfAnnotation {
  /// `nil` for an annotation written directly into the page's `/Annots`.
  public var reference: PdfObjectReference? {
    __reference?.unboxed(PdfObjectReference())
  }
  public var rect: PdfRect? { __rect?.unboxed(PdfRect()) }
  /// `nil` where `/C` is absent or empty, which means transparent.
  public var color: Color? {
    __color?.unboxed(Color(red: 0, green: 0, blue: 0, alpha: 0))
  }
}

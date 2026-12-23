import AppKit
import CoreText
import BallTracker

/// Printable calibration targets at true size, US Letter.
public enum Targets {
    public static func writePDF(to url: URL) throws {
        var box = CGRect(x: 0, y: 0, width: 612, height: 792)
        guard let pdf = CGContext(url as CFURL, mediaBox: &box, nil) else { throw Problem("Could not create the PDF.") }
        let mm = 72.0 / 25.4

        func text(_ s: String, _ size: CGFloat, _ x: CGFloat, _ y: CGFloat) {
            let font = CTFontCreateWithName("Helvetica-Bold" as CFString, size, nil)
            let line = CTLineCreateWithAttributedString(NSAttributedString(string: s, attributes: [.font: font]))
            pdf.textPosition = CGPoint(x: x, y: y)
            CTLineDraw(line, pdf)
        }
        func image(_ kind: HLPrint, _ w: Int, _ h: Int, _ rect: CGRect) throws {
            var px = [UInt8](repeating: 255, count: w * h)
            hl_print_pixels(kind, &px, Int32(w), Int32(h))
            guard let provider = CGDataProvider(data: Data(px) as CFData),
                  let img = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 8, bytesPerRow: w,
                                    space: CGColorSpaceCreateDeviceGray(), bitmapInfo: [], provider: provider,
                                    decode: nil, shouldInterpolate: false, intent: .defaultIntent)
            else { throw Problem("Could not draw the targets.") }
            pdf.interpolationQuality = .none
            pdf.draw(img, in: rect)
        }
        func ruler(_ x: CGFloat, _ y: CGFloat) {
            pdf.setLineWidth(1)
            pdf.move(to: CGPoint(x: x, y: y)); pdf.addLine(to: CGPoint(x: x + 100 * mm, y: y))
            for e in [x, x + 100 * mm] { pdf.move(to: CGPoint(x: e, y: y - 5)); pdf.addLine(to: CGPoint(x: e, y: y + 5)) }
            pdf.strokePath()
            text("This line must measure 100 mm. Print at 100%, not \"fit to page\".", 9, x, y + 9)
        }

        // Lens board, turned sideways to fit.
        pdf.beginPDFPage(nil)
        let long = Double(HL_BOARD_COLS) * HL_BOARD_SQUARE * 1000 * mm, short = Double(HL_BOARD_ROWS) * HL_BOARD_SQUARE * 1000 * mm
        pdf.saveGState()
        pdf.translateBy(x: (612 + short) / 2, y: (792 - long) / 2 + 14)
        pdf.rotate(by: .pi / 2)
        try image(HL_PRINT_LENS_BOARD, 1400, 1000, CGRect(x: 0, y: 0, width: long, height: short))
        pdf.restoreGState()
        ruler(60, 26)
        pdf.endPDFPage()

        let side = HL_MARKER_SIZE * 1000 * mm
        for (kind, name, note) in [(HL_PRINT_TEE_MARKER, "T", "T: where the tee stands"), (HL_PRINT_FRONT_MARKER, "F", "F: toward center field")] {
            pdf.beginPDFPage(nil)
            let rect = CGRect(x: (612 - side) / 2, y: (792 - side) / 2, width: side, height: side)
            try image(kind, 600, 600, rect)
            // Arrow to centre field, clear of the marker's white border.
            pdf.move(to: CGPoint(x: 306, y: 778)); pdf.addLine(to: CGPoint(x: 276, y: 732)); pdf.addLine(to: CGPoint(x: 336, y: 732))
            pdf.closePath(); pdf.fillPath()
            text("CENTER FIELD", 14, 350, 744)
            text(note, 14, 60, 744)
            // Centre ticks, for measuring between sheets.
            for dx in [-1.0, 1.0] {
                pdf.move(to: CGPoint(x: 306 + dx * (side / 2 + 16), y: 396)); pdf.addLine(to: CGPoint(x: 306 + dx * (side / 2 + 32), y: 396))
            }
            pdf.strokePath()
            text(name, 30, 306 - 10, 92)
            ruler(60, 26)
            pdf.endPDFPage()
        }
        pdf.closePDF()
    }
}

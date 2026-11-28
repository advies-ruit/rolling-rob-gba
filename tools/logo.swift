// Renders a line of text as an 8-bit grayscale mask (white on black) for
// tools/logo.py, with a system font through Core Text.
//     swift tools/logo.swift FONT SIZE WIDTH HEIGHT TEXT > mask.raw
import CoreGraphics
import CoreText
import Foundation

let a = CommandLine.arguments
let font = CTFontCreateWithName(a[1] as CFString, CGFloat(Double(a[2])!), nil)
let w = Int(a[3])!, h = Int(a[4])!
let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w,
                    space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGImageAlphaInfo.none.rawValue)!
ctx.setFillColor(gray: 0, alpha: 1)
ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))
let attrs: [NSAttributedString.Key: Any] = [
    NSAttributedString.Key(kCTFontAttributeName as String): font,
    NSAttributedString.Key(kCTForegroundColorAttributeName as String): CGColor(gray: 1, alpha: 1),
    NSAttributedString.Key(kCTKernAttributeName as String): CGFloat(Double(a[2])! * 0.02),
]
let line = CTLineCreateWithAttributedString(NSAttributedString(string: a[5], attributes: attrs))
let b = CTLineGetBoundsWithOptions(line, .useGlyphPathBounds)
// centred on the glyphs' own bounds
ctx.textPosition = CGPoint(x: (CGFloat(w) - b.width) / 2 - b.minX, y: (CGFloat(h) - b.height) / 2 - b.minY)
CTLineDraw(line, ctx)
let data = Data(bytes: ctx.data!, count: w * h)
FileHandle.standardOutput.write(data)

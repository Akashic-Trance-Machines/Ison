// Draws the app icon into an .iconset folder: swift Tools/make_icon.swift <out.iconset>
import AppKit

let out = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "AppIcon.iconset"
try? FileManager.default.createDirectory(atPath: out, withIntermediateDirectories: true)

func render(_ px: Int) -> Data {
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: px, pixelsHigh: px, bitsPerSample: 8,
                               samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                               colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
    let s = CGFloat(px)
    let ctx = NSGraphicsContext.current!.cgContext

    let inset = s * 0.09
    let r = CGRect(x: inset, y: inset, width: s - 2 * inset, height: s - 2 * inset)
    let bg = NSBezierPath(roundedRect: r, xRadius: s * 0.2, yRadius: s * 0.2)
    NSGradient(colors: [NSColor(white: 0.14, alpha: 1), NSColor(white: 0.04, alpha: 1)])!.draw(in: bg, angle: -90)

    let amber = NSColor(red: 0.98, green: 0.66, blue: 0.30, alpha: 1)
    let teal = NSColor(red: 0.38, green: 0.84, blue: 0.86, alpha: 1)
    // two drone waves
    for (i, c) in [amber, teal].enumerated() {
        let p = NSBezierPath()
        let y0 = r.midY + (i == 0 ? s * 0.08 : -s * 0.08)
        for k in 0...200 {
            let t = CGFloat(k) / 200
            let x = r.minX + s * 0.08 + t * (r.width - s * 0.16)
            let env = sin(t * .pi)
            let y = y0 + env * s * 0.11 * sin(t * .pi * (i == 0 ? 3 : 5) + CGFloat(i))
            if k == 0 { p.move(to: CGPoint(x: x, y: y)) } else { p.line(to: CGPoint(x: x, y: y)) }
        }
        p.lineWidth = s * 0.03
        p.lineCapStyle = .round
        c.setStroke()
        p.stroke()
    }
    // a knob ring
    ctx.setStrokeColor(NSColor(white: 1, alpha: 0.12).cgColor)
    ctx.setLineWidth(s * 0.012)
    ctx.strokeEllipse(in: r.insetBy(dx: s * 0.05, dy: s * 0.05))

    NSGraphicsContext.restoreGraphicsState()
    return rep.representation(using: .png, properties: [:])!
}

for base in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let name = scale == 1 ? "icon_\(base)x\(base).png" : "icon_\(base)x\(base)@2x.png"
        try! render(base * scale).write(to: URL(fileURLWithPath: out + "/" + name))
    }
}

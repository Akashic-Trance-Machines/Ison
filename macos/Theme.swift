import SwiftUI

/// The theme in use: the model sets it, every view reads it through `Theme`.
enum ThemeStore {
    static var dark = true
}

struct Palette {
    let bg, bar, module, header, display, grid, deck, deckText, deckDim, text, dim, line: Color
    let knobTop, knobBottom, knobTrack, pointer, field, fieldText: Color
    let a, b, seq, fx, key: Color
    let lfo: [Color]
}

private func rgb(_ r: Double, _ g: Double, _ b: Double, _ a: Double = 1) -> Color {
    Color(.sRGB, red: r / 255, green: g / 255, blue: b / 255, opacity: a)
}

enum Theme {
    /// Dark: warm greys (the white balance pulled towards amber), a stone-coloured control deck.
    static let darkPalette = Palette(
        bg: rgb(31, 29, 27), bar: rgb(41, 38, 35), module: rgb(45, 42, 39), header: rgb(58, 54, 50),
        display: rgb(23, 21, 19), grid: rgb(255, 236, 210, 0.055), deck: rgb(132, 123, 112),
        deckText: rgb(30, 27, 24), deckDim: rgb(70, 63, 56), text: rgb(238, 230, 218), dim: rgb(152, 142, 130),
        line: rgb(255, 238, 215, 0.10),
        knobTop: rgb(66, 61, 56), knobBottom: rgb(30, 28, 26), knobTrack: rgb(20, 18, 16, 0.35),
        pointer: rgb(246, 240, 230), field: rgb(28, 26, 24), fieldText: rgb(236, 226, 210),
        a: rgb(244, 166, 88), b: rgb(118, 202, 188), seq: rgb(236, 198, 96), fx: rgb(234, 126, 94),
        key: rgb(232, 222, 206),
        lfo: [rgb(188, 148, 242), rgb(242, 124, 156), rgb(168, 214, 104)])

    /// Light: desert — sand, dunes, parchment displays, terracotta and sage.
    static let lightPalette = Palette(
        bg: rgb(233, 221, 199), bar: rgb(221, 204, 175), module: rgb(241, 231, 213), header: rgb(214, 195, 162),
        display: rgb(249, 242, 229), grid: rgb(120, 78, 36, 0.08), deck: rgb(203, 180, 143),
        deckText: rgb(54, 39, 26), deckDim: rgb(116, 90, 64), text: rgb(60, 44, 31), dim: rgb(140, 118, 96),
        line: rgb(92, 60, 28, 0.16),
        knobTop: rgb(96, 74, 54), knobBottom: rgb(56, 42, 30), knobTrack: rgb(84, 52, 22, 0.28),
        pointer: rgb(250, 244, 232), field: rgb(250, 245, 234), fieldText: rgb(60, 44, 31),
        a: rgb(198, 98, 54), b: rgb(66, 132, 122), seq: rgb(186, 132, 36), fx: rgb(178, 76, 58),
        key: rgb(70, 52, 36),
        lfo: [rgb(132, 94, 186), rgb(192, 78, 116), rgb(112, 146, 48)])

    static var p: Palette { ThemeStore.dark ? darkPalette : lightPalette }

    static var bg: Color { p.bg }
    static var text: Color { p.text }
    static var dim: Color { p.dim }
    static var a: Color { p.a }
    static var b: Color { p.b }
    static func lfo(_ n: Int) -> Color { p.lfo[max(0, min(2, n))] }
    static func voice(_ v: Int) -> Color { v == 0 ? p.a : p.b }

    static let condensed = "Barlow Semi Condensed"
    /// Serum's labels are a condensed sans in capitals: the system's condensed width where Barlow is missing.
    static func label(_ size: CGFloat, _ weight: Font.Weight = .bold) -> Font {
        .system(size: size, weight: weight).width(.condensed)
    }
    static func mono(_ size: CGFloat, _ weight: Font.Weight = .medium) -> Font {
        .system(size: size, weight: weight, design: .monospaced)
    }
}

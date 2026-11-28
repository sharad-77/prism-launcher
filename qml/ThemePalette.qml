import QtQuick

QtObject {
    id: root
    property string themeName: "dark"
    readonly property bool isLight: themeName === "light"
    readonly property bool isAmethyst: themeName === "amethyst"

    readonly property color cardBg: isLight ? "#f8f8fb" : (isAmethyst ? "#131420" : "#151519")
    readonly property color footerBg: isLight ? "#efeff4" : (isAmethyst ? "#0f101a" : "#101014")
    readonly property color elevatedBg: isLight ? "#ffffff" : (isAmethyst ? "#1b1c2d" : "#1c1c22")
    readonly property color borderColor: isLight ? "#d8d8e2" : (isAmethyst ? "#2f2a4a" : "#2b2b34")
    readonly property color dividerColor: isLight ? "#e4e4ec" : (isAmethyst ? "#24213a" : "#23232b")
    readonly property color rowSelectedBg: isLight ? "#e6e6ee" : (isAmethyst ? "#262242" : "#25252e")
    readonly property color rowSelectedBorder: isLight ? "#d0d0dc" : (isAmethyst ? "#433875" : "#353542")
    readonly property color rowHoverBg: isLight ? "#efeff5" : (isAmethyst ? "#1c1a30" : "#1c1c23")

    readonly property color textPrimary: isLight ? "#111115" : "#f4f4f5"
    readonly property color textSecondary: isLight ? "#52525b" : "#a1a1aa"
    readonly property color textMuted: isLight ? "#71717a" : "#71717a"

    readonly property color accent: isLight ? "#e11d48" : (isAmethyst ? "#a78bfa" : "#ff6363")
    readonly property color accentSoft: isLight ? "#1ae11d48" : (isAmethyst ? "#29a78bfa" : "#26ff6363")

    readonly property color keycapBg: isLight ? "#e4e4ec" : "#22222a"
    readonly property color keycapBorder: isLight ? "#ccccd8" : "#32323d"
    readonly property color keycapText: isLight ? "#3f3f46" : "#a1a1aa"
    readonly property color shadowColor: isLight ? "#40000000" : "#b8000000"
}

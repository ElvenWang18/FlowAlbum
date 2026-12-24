pragma Singleton
import QtQuick

QtObject {
    readonly property color bgBase: "#1B1C1F"
    readonly property color bgTitleBar: "#161618"
    readonly property color bgPlayerBar: "#F2161619"
    readonly property color surfaceMuted: "#25262B"
    readonly property color coverFallback: "#2C2C2E"
    readonly property color borderSubtle: "#16FFFFFF"
    readonly property color borderHighlight: "#2CFFFFFF"

    readonly property color textPrimary: "#F5F5F7"
    readonly property color textSecondary: "#8E8E93"
    readonly property color textMuted: "#636366"
    readonly property color loveRed: "#FA4B66"
    readonly property color favoriteGold: "#F5C451"

    readonly property int radiusSmall: 6
    readonly property int radiusMedium: 10
    readonly property int radiusLarge: 14

    readonly property int animFast: 150
    readonly property int animNormal: 280
    readonly property int animSlow: 500
}

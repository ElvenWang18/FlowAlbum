pragma Singleton
import QtQuick

QtObject {
    id: theme

    readonly property var presets: [
        {
            id: "classic",
            name: "极简深炭",
            tag: "经典",
            bgCanvas: "#1B1C1F",
            bgChrome: "#161618",
            bgDock: "#F2161619",
            shelfPlank: "#25262B",
            accent: "#EAEAF0",
            secondary: "#8CC4FF",
            borderSubtle: "#14FFFFFF"
        },
        {
            id: "christmas",
            name: "圣诞雪夜",
            tag: "节日",
            bgCanvas: "#101B18",
            bgChrome: "#0C1513",
            bgDock: "#F20D1614",
            shelfPlank: "#1A2B26",
            accent: "#E8C372",
            secondary: "#D65062",
            borderSubtle: "#22E8C372"
        },
        {
            id: "halloween",
            name: "万圣暮夜",
            tag: "节日",
            bgCanvas: "#16111F",
            bgChrome: "#110D19",
            bgDock: "#F2120E1B",
            shelfPlank: "#241C32",
            accent: "#F2903D",
            secondary: "#A67EF5",
            borderSubtle: "#22F2903D"
        },
        {
            id: "sakura",
            name: "樱落晨雾",
            tag: "限定",
            bgCanvas: "#1E161B",
            bgChrome: "#171115",
            bgDock: "#F2181216",
            shelfPlank: "#2D2129",
            accent: "#F2A7C3",
            secondary: "#F7D3E1",
            borderSubtle: "#20F2A7C3"
        },
        {
            id: "ocean",
            name: "蓝调星海",
            tag: "夜色",
            bgCanvas: "#101824",
            bgChrome: "#0C121C",
            bgDock: "#F20D131D",
            shelfPlank: "#1A2638",
            accent: "#7AB8F5",
            secondary: "#A6D4FF",
            borderSubtle: "#1E7AB8F5"
        }
    ]

    function spec(themeId) {
        for (var i = 0; i < presets.length; ++i) {
            if (presets[i].id === themeId) return presets[i]
        }
        return presets[0]
    }
}

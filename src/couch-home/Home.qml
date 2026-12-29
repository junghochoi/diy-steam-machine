import QtQuick
import QtQuick.Window

Window {
    id: win
    width: 1440; height: 900
    visible: false
    title: "Couch Home"
    color: "#101719"
    property int selected: 0
    property int columns: 3
    property real unit: Math.min(width / 1440, height / 900)
    property string notice: ""
    function move(dx, dy) {
        const count = home.tiles.length
        if (!count) return
        selected = Math.max(0, Math.min(count - 1, selected + dx + dy * columns))
        const top = Math.floor(selected / columns) * 244 * unit
        if (top < scroll.contentY) scroll.contentY = top
        else if (top + 228 * unit > scroll.contentY + scroll.height)
            scroll.contentY = top + 228 * unit - scroll.height
    }
    Connections {
        target: home
        function onShowRequested() {
            selected = Math.min(selected, home.tiles.length - 1)
            if (previewMode) win.showNormal(); else win.showFullScreen()
            win.requestActivate()
            scene.forceActiveFocus()
        }
        function onNavigate(dx, dy) { win.move(dx, dy) }
        function onConfirm() { home.launch(win.selected) }
        function onError(message) { win.notice = message; noticeTimer.restart() }
    }
    Timer { id: noticeTimer; interval: 6000; onTriggered: win.notice = "" }
    // Release the controller if the user switches away with a physical keyboard.
    onActiveChanged: { if (!active && visible && !previewMode) focusTimer.restart() }
    Timer { id: focusTimer; interval: 600; onTriggered: { if (!win.active && win.visible) home.lostFocus() } }
    onClosing: function(event) { event.accepted = false; home.desktopMode() }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "#101719" }
            GradientStop { position: 1; color: "#1b302c" }
        }
    }
    Rectangle {
        width: 800 * win.unit; height: width; radius: width / 2
        x: win.width - width / 2; y: -height * 0.6
        color: "#263e35"; opacity: 0.5
    }
    Item {
        id: scene; anchors.fill: parent; focus: true
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Left) win.move(-1, 0)
            else if (event.key === Qt.Key_Right) win.move(1, 0)
            else if (event.key === Qt.Key_Up) win.move(0, -1)
            else if (event.key === Qt.Key_Down) win.move(0, 1)
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) home.launch(win.selected)
            else if (event.key === Qt.Key_Escape) home.desktopMode()
            else if (event.key === Qt.Key_F5) home.refresh()
            else return
            event.accepted = true
        }
        Text {
            x: 80 * win.unit; y: 48 * win.unit
            text: "◉   COUCH HOME   /   CONSOLE"; color: "#b8d3bf"
            font.pixelSize: 17 * win.unit; font.letterSpacing: 3 * win.unit; font.weight: Font.DemiBold
        }
        Text {
            id: clock; anchors.right: parent.right; anchors.rightMargin: 80 * win.unit; y: 48 * win.unit
            text: Qt.formatTime(new Date(), "h:mm AP")
            color: "#b6c3be"; font.pixelSize: 18 * win.unit
            Timer { interval: 10000; running: true; repeat: true; onTriggered: clock.text = Qt.formatTime(new Date(), "h:mm AP") }
        }
        Text {
            x: 80 * win.unit; y: 108 * win.unit
            text: "Make yourself at home."; color: "#f5f1e6"
            font.pixelSize: 51 * win.unit; font.weight: Font.DemiBold; font.letterSpacing: -1.5 * win.unit
        }
        Text {
            x: 83 * win.unit; y: 179 * win.unit
            text: "A little watching. A little browsing. One more game."
            color: "#aabbb4"; font.pixelSize: 22 * win.unit
        }
        Row {
            x: 83 * win.unit; y: 248 * win.unit; spacing: 16 * win.unit
            Text { text: "YOUR APPS & GAMES"; color: "#d2dfd5"; font.pixelSize: 14 * win.unit; font.letterSpacing: 2 * win.unit; font.bold: true }
            Text { text: "•   " + home.tiles.length + " places to go"; color: "#839b90"; font.pixelSize: 14 * win.unit }
        }
        Flickable {
            id: scroll
            x: 72 * win.unit; y: 285 * win.unit; width: parent.width - 144 * win.unit
            height: parent.height - y - 124 * win.unit
            contentWidth: width; contentHeight: Math.ceil(home.tiles.length / win.columns) * 244 * win.unit + 16 * win.unit
            clip: true; boundsBehavior: Flickable.StopAtBounds
            Grid {
                id: tiles; x: 8 * win.unit; y: 8 * win.unit
                columns: win.columns; columnSpacing: 22 * win.unit; rowSpacing: 20 * win.unit
                Repeater {
                    model: home.tiles
                    delegate: Rectangle {
                        id: tile
                        required property var modelData
                        required property int index
                        property bool chosen: win.selected === index
                        width: (scroll.width - 16 * win.unit - 44 * win.unit) / 3
                        height: 224 * win.unit
                        radius: 18 * win.unit
                        color: modelData.color || "#31443f"
                        scale: chosen ? 1 : 0.98
                        Behavior on scale { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title
                        Accessible.onPressAction: home.launch(index)
                        Image {
                            anchors.fill: parent
                            source: modelData.image || ""
                            fillMode: Image.PreserveAspectCrop; clip: true; asynchronous: true
                        }
                        Rectangle {
                            anchors.fill: parent; radius: parent.radius
                            gradient: Gradient {
                                GradientStop { position: 0; color: tile.modelData.kind === "game" ? "#20050d0b" : "#10050d0b" }
                                GradientStop { position: 1; color: tile.modelData.kind === "game" ? "#ed081410" : "#90081210" }
                            }
                        }
                        Rectangle {
                            x: 24 * win.unit; y: 22 * win.unit
                            width: 54 * win.unit; height: width; radius: 14 * win.unit
                            color: "#30ffffff"; visible: tile.modelData.kind !== "game"
                            Text { anchors.centerIn: parent; text: tile.modelData.symbol || "↗"; color: "#fff9ed"; font.pixelSize: 29 * win.unit }
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 24 * win.unit; y: 24 * win.unit
                            text: tile.modelData.console === false ? "DESKTOP" : (tile.modelData.kind === "game" ? "STEAM GAME" : "CONSOLE APP")
                            color: "#e2eee7"; font.pixelSize: 11 * win.unit; font.letterSpacing: 1.8 * win.unit; opacity: .8
                        }
                        Text {
                            x: 25 * win.unit; y: 137 * win.unit; width: parent.width - 50 * win.unit
                            text: tile.modelData.title; elide: Text.ElideRight
                            color: "#fff9ed"; font.pixelSize: 30 * win.unit; font.weight: Font.DemiBold
                        }
                        Text {
                            x: 25 * win.unit; y: 179 * win.unit; width: parent.width - 50 * win.unit
                            text: tile.modelData.subtitle || ""; elide: Text.ElideRight
                            color: "#d5dfd8"; font.pixelSize: 15 * win.unit
                        }
                        Rectangle {
                            anchors.fill: parent; anchors.margins: -4 * win.unit; radius: 22 * win.unit
                            color: "transparent"; border.width: tile.chosen ? 3 * win.unit : 0; border.color: "#ddedb9"
                            opacity: tile.chosen ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: 120 } }
                        }
                        MouseArea {
                            anchors.fill: parent; hoverEnabled: true
                            onEntered: win.selected = tile.index
                            onClicked: home.launch(tile.index)
                        }
                    }
                }
            }
        }
        Rectangle {
            x: 80 * win.unit; anchors.bottom: parent.bottom; anchors.bottomMargin: 98 * win.unit
            width: parent.width - 160 * win.unit; height: 1; color: "#30443b"
        }
        Row {
            x: 83 * win.unit; anchors.bottom: parent.bottom; anchors.bottomMargin: 52 * win.unit; spacing: 27 * win.unit
            Text { text: "✥  Move"; color: "#aebfb6"; font.pixelSize: 17 * win.unit }
            Text { text: "Ⓑ  Open"; color: "#e4edc8"; font.pixelSize: 17 * win.unit }
            Text { text: "Ⓐ  Exit to desktop"; color: "#aebfb6"; font.pixelSize: 17 * win.unit
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: home.desktopMode() }
            }
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 83 * win.unit
            anchors.bottom: parent.bottom; anchors.bottomMargin: 54 * win.unit
            text: win.notice || home.controllerStatus
            color: win.notice ? "#f5bd83" : "#839b90"; font.pixelSize: 14 * win.unit
            width: 500 * win.unit; horizontalAlignment: Text.AlignRight; elide: Text.ElideRight
        }
    }
}

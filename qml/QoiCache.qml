pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

ColumnLayout {
    id: cache
    required property var point
    required property real available
    property bool after: false
    property int selected: -1
    readonly property int focusSlot: selected >= 0 ? selected : point.read >= 0 && !after ? point.read : point.write
    readonly property var focused: entry(focusSlot)
    readonly property int size: Math.max(25, Math.min(53, Math.floor((width - 210) / 8), Math.floor((available - 50) / 8)))
    signal follow(int n)
    signal browsing
    function entry(index: int): var {
        return index === point.write && after ? point.written : point.before?.[index];
    }
    readonly property int packet: point.token ?? -1
    onPacketChanged: selected = -1
    RowLayout {
        Repeater {
            model: ["Before", "After"]
            delegate: PngButton {
                required property string modelData
                required property int index
                objectName: "qoi" + modelData
                text: modelData
                highlighted: cache.after === (index === 1)
                onClicked: {
                    cache.browsing();
                    cache.after = index === 1;
                }
            }
        }
        PngLabel {
            Layout.fillWidth: true
            text: "R read   W write   × replacement"
        }
    }
    RowLayout {
        spacing: 12
        Grid {
            columns: 8
            Layout.alignment: Qt.AlignTop
            Repeater {
                model: 64
                delegate: Item {
                    id: cell
                    required property int index
                    readonly property var value: cache.entry(index)
                    readonly property bool read: cache.point.read === index
                    readonly property bool written: cache.point.write === index
                    objectName: "qoiSlot" + index
                    width: cache.size
                    height: width
                    Grid {
                        columns: 2
                        Repeater {
                            model: 4
                            delegate: Rectangle {
                                required property int index
                                width: cell.width / 2
                                height: width
                                color: index === 1 || index === 2 ? "#253446" : "#495971"
                            }
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        color: cell.value?.color || "transparent"
                        border.width: cell.read || cell.written ? 3 : 1
                        border.color: cell.read && !cache.after ? "#ffbd69" : cell.written ? "#76e5c4" : "#151e2f"
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 3
                        color: "transparent"
                        border.color: "white"
                        border.width: cache.focusSlot === cell.index || hover.hovered ? 1 : 0
                    }
                    PngLabel {
                        anchors.centerIn: parent
                        horizontalAlignment: Text.AlignHCenter
                        font.bold: cell.read || cell.written
                        font.pixelSize: cache.size < 32 ? 10 : 12
                        style: Text.Outline
                        styleColor: "#111827"
                        color: "#ffffff"
                        text: cell.index + (cell.read || cell.written ? "\n" + (cell.read ? "R" : "") + (cell.written ? cache.point.collision ? "×" : "W" : "") : cell.value?.origin >= 0 ? "•" : "")
                    }
                    HoverHandler {
                        id: hover
                        cursorShape: Qt.PointingHandCursor
                    }
                    ToolTip.visible: hover.hovered
                    ToolTip.text: "Slot " + cell.index + " · RGBA " + cell.value?.rgba + " · " + cell.value?.source
                    TapHandler {
                        onTapped: {
                            cache.browsing();
                            cache.selected = cell.index;
                        }
                    }
                }
            }
        }
        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: true
            PngLabel {
                Layout.fillWidth: true
                color: "#ffbd69"
                visible: cache.point.read >= 0
                text: "Read " + cache.point.read + " before update"
            }
            PngLabel {
                Layout.fillWidth: true
                color: "#76e5c4"
                text: "Write " + cache.point.write + "\n(3R + 5G + 7B + 11A) mod 64\n" + cache.point.hash
            }
            PngLabel {
                Layout.fillWidth: true
                visible: !!cache.point.collision
                color: "#ffac91"
                text: "Replaces " + cache.point.before?.[cache.point.write]?.rgba + " from " + cache.point.before?.[cache.point.write]?.source
            }
            PngLabel {
                objectName: "qoiSlotDetail"
                Layout.fillWidth: true
                text: "Slot " + cache.focusSlot + " · " + cache.focused?.source + "\nRGBA " + cache.focused?.rgba
            }
            PngButton {
                objectName: "qoiSlotSource"
                text: "Go to source"
                enabled: cache.focused?.origin >= 0
                onClicked: cache.follow(cache.focused.origin)
            }
        }
    }
}

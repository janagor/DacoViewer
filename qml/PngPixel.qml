pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import DacoViewer

Flickable {
    id: view
    objectName: "pngPixel"
    required property Session controller
    readonly property var p: controller.point
    readonly property var info: controller.png
    readonly property int size: Math.max(info.depth === 16 ? 47 : 32, Math.min(92, Math.floor((height - 66 - 25 * (p.values?.length || 0)) / 5)))
    contentHeight: content.height
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    Column {
        id: content
        width: view.width
        y: Math.max(0, (view.height - height) / 2)
        spacing: 6
        PngLabel {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "Stored " + (view.info.channels?.[view.p.channel] || "") + "   ·   " + view.info.depth + " bit" + (view.info.adam ? "   ·   Adam7 pass " + view.p.pass : "")
        }
        Grid {
            anchors.horizontalCenter: parent.horizontalCenter
            columns: 5
            Repeater {
                model: view.p.grid || []
                delegate: Rectangle {
                    id: neighbor
                    required property var modelData
                    required property int index
                    objectName: "pngCell" + index
                    width: view.size
                    height: width
                    color: modelData.valid ? "#334257" : "#121c29"
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 1
                        color: neighbor.modelData.valid ? neighbor.modelData.color : "transparent"
                        border.width: neighbor.index === 12 ? 3 : hover.hovered ? 2 : 0
                        border.color: neighbor.index === 12 ? "#76ffe2" : "white"
                    }
                    PngLabel {
                        anchors.centerIn: parent
                        color: "white"
                        font.bold: neighbor.index === 12
                        font.pixelSize: view.size > 50 ? 16 : 12
                        style: Text.Outline
                        styleColor: "#111827"
                        text: neighbor.modelData.valid ? neighbor.modelData.value : ""
                    }
                    HoverHandler {
                        id: hover
                        enabled: neighbor.modelData.valid
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        enabled: neighbor.modelData.valid
                        onTapped: view.controller.pin(neighbor.modelData.x, neighbor.modelData.y, view.controller.sampleCursor.channel, view.controller.sampleCursor.byte)
                    }
                }
            }
        }
        Repeater {
            model: view.p.values || []
            delegate: Row {
                id: bar
                required property int index
                required property int modelData
                property string channel: view.info.channels?.[index] || ""
                width: Math.min(view.width - 44, 420)
                height: 19
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                PngLabel {
                    width: 46
                    text: bar.channel
                    color: view.p.channel === bar.index ? "#76e5c4" : "white"
                }
                Rectangle {
                    y: 4
                    width: parent.width - 124
                    height: 10
                    radius: 3
                    color: "#283c52"
                    Rectangle {
                        height: parent.height
                        radius: 3
                        width: parent.width * bar.modelData / (Math.pow(2, view.info.depth) - 1)
                        color: ({
                                "R": "#fa8e90",
                                "G": "#76e5c4",
                                "B": "#79baff",
                                "A": "#d6c4ff"
                            })[bar.channel] || "#f6ba65"
                    }
                }
                PngLabel {
                    text: bar.modelData
                    color: "white"
                }
            }
        }
    }
}

pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import DacoViewer

Item {
    id: view
    objectName: "pngPixel"
    required property Session controller
    readonly property bool encoding: controller.imageInfo.filter >= 0
    required property real phase
    readonly property var p: controller.point
    readonly property var info: controller.imageInfo
    readonly property int size: Math.max(info.depth === 16 ? (p.combined ? 88 : 60) : (p.combined ? 66 : 47), Math.min(94, Math.floor((height - 50 - 25 * (p.values?.length || 0)) / 5)))
    readonly property string channel: info.channels?.[p.channel] || ""
    readonly property bool primary: !p.combined && ["R", "G", "B"].includes(channel)
    function extract(cell: var): color {
        if (!cell.valid)
            return "transparent";
        if (p.combined)
            return cell.color;
        const level = Math.floor(cell.value * 255 / (Math.pow(2, info.depth) - 1)) / 255;
        if (gray.checked || !primary)
            return Qt.rgba(level, level, level, 1);
        return Qt.rgba(channel === "R" ? level : 0, channel === "G" ? level : 0, channel === "B" ? level : 0, 1);
    }
    Row {
        id: header
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 8
        PngChannels {
            controller: view.controller
            combinedLabel: view.info.channels?.length >= 3 ? view.info.channels.join("") : view.channel === "Index" ? "Palette" : "Image"
        }
        PngButton {
            id: gray
            objectName: "pngGrayscale"
            visible: view.primary
            text: "Grayscale"
            checkable: true
        }
        PngLabel {
            anchors.verticalCenter: parent.verticalCenter
            text: (view.encoding ? "Source · " : "Display · ") + view.info.depth + " bit" + (view.info.adam ? " · Pass " + view.p.pass : "")
        }
    }
    Flickable {
        width: parent.width
        anchors.top: header.bottom
        anchors.topMargin: 5
        anchors.bottom: parent.bottom
        clip: true
        contentHeight: content.height
        contentY: Math.max(0, (5 * view.size - height) / 2)
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Column {
            id: content
            width: view.width
            spacing: 6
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
                            objectName: "pngSwatch" + neighbor.index
                            color: view.extract(neighbor.modelData)
                            opacity: view.encoding ? 1 : view.phase
                            border.width: neighbor.index === 12 ? 3 : hover.hovered ? 2 : 0
                            border.color: neighbor.index === 12 ? "#76ffe2" : "white"
                        }
                        PngLabel {
                            anchors.centerIn: parent
                            color: "white"
                            font.bold: neighbor.index === 12
                            objectName: "pngValue" + neighbor.index
                            font.pixelSize: view.p.combined ? (view.size > 80 ? 14 : 12) : 16
                            style: Text.Outline
                            styleColor: "#111827"
                            text: !neighbor.modelData.valid ? "" : view.p.combined ? neighbor.modelData.stored : neighbor.modelData.value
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
                        color: view.p.combined || view.p.channel === bar.index ? "#76e5c4" : "white"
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
                            width: parent.width * (view.encoding ? view.phase : 1) * bar.modelData / (Math.pow(2, view.info.depth) - 1)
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
}

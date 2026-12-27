pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

Flickable {
    id: view
    required property Session controller
    required property int stage
    required property real phase
    readonly property var info: controller.imageInfo
    readonly property var p: controller.point
    readonly property bool encoding: info.filter >= 0
    readonly property bool stream: stage === 4
    signal openFile(string offset, int bit)
    signal follow(int n)
    signal browsing
    clip: true
    contentHeight: panel.implicitHeight + 20
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    property int packetSize: 1
    onStageChanged: contentY = 0
    component Heading: PngLabel {
        font.bold: true
        font.pixelSize: 15
        color: "#76e5c4"
        Layout.fillWidth: true
    }
    ColumnLayout {
        id: panel
        x: 12
        y: 8
        width: view.width - 24
        spacing: 8
        Heading {
            objectName: "qoiOperation"
            text: view.p.operation || ""
        }
        Loader {
            Layout.fillWidth: true
            visible: active
            active: view.stage === 1
            sourceComponent: QoiCache {
                point: view.p
                available: view.height - 65
                onFollow: n => view.follow(n)
                onBrowsing: view.browsing()
            }
        }
        Loader {
            Layout.fillWidth: true
            visible: active
            active: view.stage === 2
            sourceComponent: arithmetic
        }
        Loader {
            Layout.fillWidth: true
            visible: active
            active: view.stage >= 3
            sourceComponent: packets
        }
    }
    Component {
        id: packets
        ColumnLayout {
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                visible: view.stream
                PngButton {
                    objectName: "qoiHeader"
                    text: "Header · 14 B"
                    onClicked: view.openFile("0", 7)
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 30
                    radius: 3
                    color: "#294664"
                    PngLabel {
                        anchors.centerIn: parent
                        text: view.info.tokens + " packets"
                    }
                    Rectangle {
                        height: 3
                        anchors.bottom: parent.bottom
                        width: Math.max(2, parent.width / view.info.tokens)
                        x: (parent.width - width) * view.p.token / Math.max(1, view.info.tokens - 1)
                        color: "#76e5c4"
                    }
                    TapHandler {
                        onTapped: event => view.controller.locate(2, Math.min(view.info.tokens - 1, Math.floor(event.position.x / parent.width * view.info.tokens)))
                    }
                }
                PngButton {
                    objectName: "qoiMarker"
                    text: "Marker · 8 B"
                    onClicked: view.openFile(view.info.marker, 7)
                }
            }
            PngLabel {
                Layout.fillWidth: true
                text: view.stream ? "qoif · " + view.info.width + " × " + view.info.height + " · " + view.info.channels?.length + " channels · colorspace " + view.info.space : "Check FE and FF literal tags first, then read the two-bit prefix."
            }
            RowLayout {
                Layout.fillWidth: true
                PngButton {
                    text: "‹"
                    enabled: view.p.token > 0
                    onClicked: view.controller.locate(2, view.p.token - 1)
                }
                ListView {
                    id: strip
                    objectName: "qoiPackets"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 60
                    orientation: ListView.Horizontal
                    clip: true
                    spacing: 4
                    model: view.p.neighbors || []
                    function reveal() {
                        if (count)
                            positionViewAtIndex(view.p.token - model[0].number, ListView.Center);
                    }
                    onModelChanged: Qt.callLater(reveal)
                    onWidthChanged: Qt.callLater(reveal)
                    onMovementStarted: view.browsing()
                    ScrollBar.horizontal: ScrollBar {}
                    delegate: PngButton {
                        required property var modelData
                        objectName: "qoiPacket" + modelData.number
                        highlighted: modelData.number === view.p.token
                        width: 68 + view.packetSize * 28
                        height: 52
                        font.pixelSize: 11 + view.packetSize
                        text: modelData.op + " @" + modelData.file + (view.packetSize ? "\n" + modelData.hex : "")
                        onClicked: view.controller.locate(2, modelData.number)
                    }
                }
                PngButton {
                    text: "›"
                    enabled: view.p.token + 1 < view.info.tokens
                    onClicked: view.controller.locate(2, view.p.token + 1)
                }
                Repeater {
                    model: [-1, 1]
                    delegate: PngButton {
                        required property int modelData
                        text: modelData > 0 ? "+" : "−"
                        enabled: modelData > 0 ? view.packetSize < 3 : view.packetSize > 0
                        onClicked: {
                            view.browsing();
                            view.packetSize += modelData;
                            Qt.callLater(strip.reveal);
                        }
                    }
                }
            }
            Heading {
                text: view.stream ? "MSB first   ·   File view bits 7 → 0" : view.encoding ? "Pack fields → " + view.p.op : view.p.op + " → unpack fields"
            }
            Repeater {
                model: view.p.ribbon || []
                delegate: RowLayout {
                    id: octet
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    readonly property real progress: Math.max(0, Math.min(1, view.phase * (view.p.ribbon?.length || 0) - index))
                    PngButton {
                        objectName: "qoiByte" + octet.modelData.offset
                        text: "@" + octet.modelData.offset + "\n" + octet.modelData.hex
                        Layout.preferredHeight: 50
                        Layout.preferredWidth: 76
                        onClicked: view.openFile(octet.modelData.offset, 7)
                    }
                    Repeater {
                        model: octet.modelData.fields
                        delegate: Column {
                            id: field
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredWidth: modelData.bits.length * 38
                            spacing: 2
                            PngLabel {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                font.pixelSize: 12
                                color: "#ffcb81"
                                text: field.modelData.name + " " + field.modelData.value
                                opacity: view.stream || view.encoding ? 1 : 0.3 + 0.7 * octet.progress
                            }
                            Row {
                                width: parent.width
                                Repeater {
                                    model: field.modelData.bits.length
                                    delegate: PngButton {
                                        id: digit
                                        required property int index
                                        readonly property int bit: field.modelData.bit - index
                                        objectName: "qoiBit" + octet.modelData.offset + "_" + bit
                                        width: field.width / field.modelData.bits.length
                                        text: field.modelData.bits[index]
                                        font.bold: true
                                        leftPadding: 1
                                        rightPadding: 1
                                        highlighted: octet.progress * 8 > 7 - bit
                                        opacity: view.stream || !view.encoding || highlighted ? 1 : 0.25
                                        ToolTip.visible: hovered
                                        ToolTip.text: "File " + octet.modelData.offset + "." + bit + " · " + field.modelData.name
                                        onClicked: view.openFile(octet.modelData.offset, bit)
                                    }
                                }
                            }
                        }
                    }
                }
            }
            PngLabel {
                Layout.fillWidth: true
                text: view.stream ? "Select a bit to see the physical byte in File view." : (view.encoding ? view.p.decision + "\n" : "") + view.p.calculation
            }
        }
    }
    Component {
        id: arithmetic
        ColumnLayout {
            spacing: 12
            RowLayout {
                Layout.fillWidth: true
                Repeater {
                    model: 2
                    delegate: Rectangle {
                        id: swatch
                        required property int index
                        Layout.fillWidth: true
                        implicitHeight: 90
                        color: "#23354c"
                        radius: 5
                        Rectangle {
                            width: parent.width - 12
                            height: 34
                            x: 6
                            y: 6
                            color: swatch.index ? view.p.written?.color || "transparent" : view.p.priorColor || "transparent"
                            opacity: swatch.index && !view.encoding ? view.phase : 1
                        }
                        PngLabel {
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 7
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: (swatch.index ? (view.encoding ? "Input" : "Result") : view.p.begin ? "Previous" : "Initial") + " RGBA\n" + (swatch.index ? view.p.written?.rgba : view.p.previous)
                        }
                    }
                }
            }
            Heading {
                text: view.encoding ? view.p.decision : view.p.dependency
            }
            PngLabel {
                objectName: "qoiArithmetic"
                Layout.fillWidth: true
                font.pixelSize: 15
                lineHeight: 1.4
                text: view.p.calculation || ""
            }
            Grid {
                visible: view.p.op === "RUN"
                columns: Math.max(1, Math.floor((view.width - 24) / 32))
                spacing: 2
                Repeater {
                    model: view.p.op === "RUN" ? view.p.length : 0
                    delegate: PngButton {
                        required property int index
                        width: 30
                        leftPadding: 1
                        rightPadding: 1
                        text: index + 1
                        highlighted: view.p.sequence === view.p.begin + index
                        opacity: index < view.phase * view.p.length ? 1 : 0.35
                        onClicked: view.controller.locate(7, view.p.begin + index)
                    }
                }
            }
            PngLabel {
                visible: view.info.channels?.length === 3
                Layout.fillWidth: true
                text: "Only RGB is stored in this raster. The cache and hash use all four channels."
            }
        }
    }
}

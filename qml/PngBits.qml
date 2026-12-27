pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

Flickable {
    id: view
    objectName: "pngBits"
    required property Session controller
    readonly property bool encoding: controller.png.filter >= 0
    required property real phase
    signal openFile(string offset, int groupIndex)
    signal browsing
    readonly property var p: controller.point
    readonly property var chunks: p.block ? controller.chunks() : []
    property string position: ""
    // Tile replies replace point too. Keep ribbon selection and scroll
    // while the actual bit window is unchanged.
    readonly property string windowKey: [controller.png.run, p.block, p.token, p.blockType === "Stored" ? p.at : ""].join("/")
    property var fields: []
    onWindowKeyChanged: {
        position = "";
        fields = p.bitGroups || [];
    }
    function focusByte() {
        position = "";
        ribbon.reveal();
        // On short screens show the field names and digits before the file links.
        contentY = Math.max(0, body.y + ribbon.y - Math.max(0, height - ribbon.height));
    }
    contentHeight: body.implicitHeight + 20
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    ColumnLayout {
        id: body
        width: view.width - 22
        x: 8
        y: 8
        spacing: 7
        PngLabel {
            text: view.encoding ? "Place stream in candidate chunks · file offset and size" : "Extract stream from original chunks · file offset and size"
        }
        ListView {
            id: chunks
            cacheBuffer: 0
            objectName: "pngChunks"
            Layout.fillWidth: true
            Layout.preferredHeight: 54
            model: view.chunks
            orientation: ListView.Horizontal
            spacing: 4
            clip: true
            ScrollBar.horizontal: ScrollBar {}
            function reveal() {
                if (count)
                    positionViewAtIndex(Math.max(0, view.chunks.findIndex(chunk => chunk.selected)), ListView.Center);
            }
            onModelChanged: Qt.callLater(reveal)
            delegate: PngButton {
                required property var modelData
                height: 46
                text: modelData.name + "   @" + modelData.file + "\n" + modelData.size + " B"
                highlighted: modelData.selected && (!view.encoding || view.phase > 0.65)
                enabled: !view.controller.selectionPending
                onClicked: view.openFile(modelData.file, -1)
            }
        }
        PngLabel {
            text: view.encoding ? "DEFLATE blocks → logical IDAT bits" : "Logical IDAT bits → DEFLATE blocks"
        }
        PngStrip {
            controller: view.controller
        }
        PngLabel {
            Layout.fillWidth: true
            text: view.position || "Transmission order →   ·   file byte.bit   ·   bit 0 is least significant"
        }
        ListView {
            id: ribbon
            cacheBuffer: 0
            objectName: "pngRibbon"
            Layout.fillWidth: true
            Layout.preferredHeight: 110
            model: view.fields
            orientation: ListView.Horizontal
            spacing: 8
            clip: true
            ScrollBar.horizontal: ScrollBar {}
            function reveal() {
                if (count)
                    positionViewAtIndex(Math.max(0, model.findIndex(group => group.selected)), ListView.Beginning);
            }
            onModelChanged: Qt.callLater(reveal)
            delegate: Column {
                id: group
                required property var modelData
                required property int index
                spacing: 4
                width: Math.max(title.implicitWidth, link.implicitWidth, digits.width)
                // Animate the instruction continuously across field and chunk boundaries.
                readonly property real revealed: view.phase * modelData.bitCount - modelData.firstBit
                readonly property color ink: !modelData.selected ? modelData.name === "Padding" ? "#b3c5d8" : "#dcb4ff" : modelData.name.endsWith("extra") ? "#ffbc66" : "#76e5c4"
                PngLabel {
                    id: title
                    text: group.modelData.name + "   @" + group.modelData.logical
                    color: group.ink
                }
                Row {
                    id: digits
                    spacing: 2
                    Repeater {
                        model: group.modelData.bits.length
                        delegate: Rectangle {
                            id: bit
                            required property int index
                            readonly property string location: group.modelData.locations[index]
                            objectName: "pngBit" + group.index + "_" + index
                            opacity: group.modelData.selected && bit.index >= group.revealed ? 0.2 : 1
                            width: 28
                            height: 36
                            color: view.position === location ? group.ink : group.modelData.selected ? "#20584f" : "#2b3950"
                            border.color: group.ink
                            radius: 3
                            PngLabel {
                                anchors.centerIn: parent
                                text: group.modelData.bits[bit.index]
                                color: view.position === bit.location ? "#101823" : "white"
                                font.pixelSize: 18
                            }
                            TapHandler {
                                onTapped: {
                                    view.browsing();
                                    view.position = bit.location;
                                }
                            }
                        }
                    }
                }
                PngButton {
                    id: link
                    objectName: "pngFragment" + group.index
                    text: (view.encoding ? "Candidate " : "File ") + group.modelData.file + "." + group.modelData.bit + " ↗"
                    enabled: !view.controller.selectionPending
                    onClicked: view.openFile(group.modelData.file, group.index)
                }
            }
        }
        PngLabel {
            Layout.fillWidth: true
            text: "Separate fields skip intervening bits. Headers, end codes and padding have no pixel."
        }
    }
}

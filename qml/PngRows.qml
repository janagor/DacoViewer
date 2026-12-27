pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

ColumnLayout {
    id: view
    objectName: "pngRows"
    required property Session controller
    readonly property bool encoding: controller.png.filter >= 0
    required property real phase
    signal browsing
    readonly property var p: controller.point
    readonly property var bytes: p.scan || []
    readonly property int start: bytes[0]?.at || 0
    readonly property int columns: Math.max(1, Math.floor((width - 99) / 66))
    readonly property var lines: {
        const rows = [];
        for (const cell of bytes) {
            if (!rows.length || cell.marker || rows[rows.length - 1].length === columns)
                rows.push([]);
            rows[rows.length - 1].push(cell);
        }
        return rows;
    }
    function page(offset: int) {
        browsing();
        controller.rowWindow(offset);
    }
    RowLayout {
        Layout.fillWidth: true
        PngLabel {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            text: (view.encoding ? "Assemble rows · F first" : "Split inflated bytes · F = filter") + "   ·   " + view.start + "–" + (view.start + view.bytes.length - 1)
        }
        PngButton {
            text: "‹ 96"
            enabled: view.start > 0
            onClicked: view.page(Math.max(0, view.start - 96))
        }
        PngButton {
            text: "@" + view.p.at
            onClicked: {
                view.page(-1);
                list.reveal();
            }
        }
        PngButton {
            text: "96 ›"
            enabled: view.start + 96 < view.controller.png.filtered
            onClicked: view.page(view.start + 96)
        }
    }
    PngChannels {
        controller: view.controller
        visible: !view.p.markerOnly
        combinedLabel: "All"
        Layout.leftMargin: 86
    }
    ListView {
        id: list
        cacheBuffer: 0
        objectName: "pngScanlines"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 3
        model: view.lines
        ScrollBar.vertical: ScrollBar {}
        function reveal() {
            const row = view.lines.findIndex(line => line.some(cell => cell.at === view.p.at));
            if (count)
                positionViewAtIndex(Math.max(0, row), ListView.Center);
        }
        onModelChanged: Qt.callLater(reveal)
        delegate: Rectangle {
            id: row
            required property var modelData
            width: list.width - 12
            height: 67
            readonly property var first: modelData[0]
            color: first.row % 2 ? "#21344b" : "#1a2a3d"
            PngLabel {
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                text: (view.controller.png.adam ? "Pass " + row.first.pass + "\n" : "") + "Row " + row.first.line
            }
            Row {
                x: 86
                Repeater {
                    model: row.modelData
                    delegate: Rectangle {
                        id: cell
                        required property var modelData
                        objectName: "pngByteAt" + modelData.at
                        width: (row.width - 86) / view.columns
                        height: row.height
                        readonly property bool active: !view.p.combined && !view.p.markerOnly && !modelData.marker && modelData.channel === view.p.channel
                        readonly property bool focusedByte: modelData.at === view.p.at && (!view.p.combined || modelData.marker)
                        color: modelData.selected ? (active ? "#277765" : "#20584f") : active ? "#375074" : "transparent"
                        border.color: focusedByte ? "#76ffe2" : modelData.produced && !view.p.combined ? "#6999ad" : "transparent"
                        opacity: view.encoding ? (modelData.at - view.start <= view.phase * view.bytes.length ? 1 : 0.25) : (modelData.marker || view.phase >= 0.45 ? 1 : 0.3)
                        border.width: focusedByte ? 2 : 1
                        PngLabel {
                            anchors.centerIn: parent
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: 12
                            color: cell.modelData.marker ? "#ffbc66" : "white"
                            text: cell.modelData.at + "\n" + cell.modelData.name + "\n" + cell.modelData.hex
                        }
                        TapHandler {
                            onTapped: {
                                if (view.p.pixelBytes?.some(b => b.at === cell.modelData.at))
                                    view.controller.refine(cell.modelData.channel, cell.modelData.byte);
                                else
                                    view.controller.locate(4, cell.modelData.at);
                            }
                        }
                    }
                }
            }
        }
    }
}

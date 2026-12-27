pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import DacoViewer

Item {
    id: view
    required property Session controller
    required property int stage
    readonly property var p: controller.point
    signal focused(real at)
    signal relayout
    onStageChanged: relayout()
    readonly property var groups: {
        const result = [];
        for (const b of p.pixelBytes || []) {
            const previous = result[result.length - 1];
            if (previous && b.token && previous.first.token === b.token)
                previous.bytes.push(b);
            else
                result.push({
                    first: b,
                    bytes: [b]
                });
        }
        return result;
    }
    PngLabel {
        id: title
        anchors.verticalCenter: parent.verticalCenter
        x: 6
        font.pixelSize: 12
        text: "Filtered bytes\n" + (view.p.activeByte || "") + " @ " + (view.p.at ?? "")
        color: "#76e5c4"
    }
    Flickable {
        id: strip
        objectName: "pngProducers"
        anchors.fill: parent
        anchors.leftMargin: title.width + 16
        clip: true
        contentWidth: groups.width
        onWidthChanged: view.relayout()
        onContentWidthChanged: view.relayout()
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.horizontal: ScrollBar {}
        Row {
            id: groups
            onPositioningComplete: view.relayout()
            spacing: 6
            Repeater {
                model: view.groups
                delegate: Rectangle {
                    id: group
                    required property var modelData
                    readonly property var first: modelData.first
                    color: "#24394e"
                    radius: 5
                    width: Math.max(label.width, bytes.width) + 10
                    height: 48
                    PngLabel {
                        id: label
                        font.pixelSize: 12
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "#" + group.first.token + "  " + (view.stage === 3 ? group.first.operation : view.stage === 4 ? group.first.symbol : group.first.operation === "Stored" ? "Stored" : group.first.bits)
                    }
                    Row {
                        id: bytes
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 17
                        spacing: 3
                        Repeater {
                            model: group.modelData.bytes
                            delegate: PngButton {
                                id: entry
                                required property var modelData
                                objectName: "pngProducer" + modelData.at
                                highlighted: view.p.at === modelData.at
                                text: modelData.name + " " + modelData.hex + (view.stage === 5 && modelData.operation === "Stored" ? "  " + modelData.bits : "")
                                font.pixelSize: 12
                                height: 28
                                enabled: view.controller.sampleCursor.editable
                                ToolTip.visible: hovered
                                ToolTip.text: "Scanline stream @ " + modelData.at + " · block " + modelData.block + " · IDAT " + modelData.bits + "\n" + (modelData.match ? modelData.match + "\n" : "") + modelData.symbol
                                function reveal() {
                                    if (!highlighted)
                                        return;
                                    const left = mapToItem(groups, 0, 0).x;
                                    strip.contentX = Math.max(0, Math.min(left, Math.max(left + width - strip.width, strip.contentX)));
                                }
                                // The same highlighted button can move when group headings
                                // or byte labels change between compression views.
                                Connections {
                                    target: view
                                    enabled: entry.highlighted
                                    function onRelayout() {
                                        Qt.callLater(entry.reveal);
                                    }
                                }
                                onHighlightedChanged: Qt.callLater(reveal)
                                Component.onCompleted: Qt.callLater(reveal)
                                onClicked: {
                                    view.controller.refine(modelData.channel, modelData.byte);
                                    view.focused(modelData.at);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

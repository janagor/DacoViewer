pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

ListView {
    id: strip
    // Scrubbing can unload the stage before off-screen delegates finish loading.
    cacheBuffer: 0
    required property Session controller
    property bool tokens: false
    readonly property var p: controller.point
    readonly property int current: tokens ? p.token || 0 : p.block || 0
    objectName: tokens ? "pngTokenStrip" : "pngBlockStrip"
    orientation: ListView.Horizontal
    spacing: 4
    clip: true
    Layout.fillWidth: true
    Layout.preferredHeight: 36
    model: (tokens ? p.tokens : p.blocks) || []
    function reveal() {
        if (count)
            positionViewAtIndex(current - model[0].n, ListView.Center);
    }
    onModelChanged: Qt.callLater(reveal)
    onCurrentChanged: Qt.callLater(reveal)
    ScrollBar.horizontal: ScrollBar {}
    delegate: PngButton {
        required property var modelData
        text: modelData.label
        highlighted: modelData.n === strip.current
        objectName: strip.tokens && highlighted ? "pngActiveToken" : ""
        onClicked: strip.controller.locate(strip.tokens ? 2 : 3, modelData.n)
    }
}

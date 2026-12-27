pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

Flickable {
    id: view
    objectName: "pngLz"
    required property Session controller
    readonly property bool encoding: controller.png.filter >= 0
    required property real phase
    required property int interval
    required property bool playing
    signal browsing
    readonly property var p: controller.point
    readonly property bool match: !!p.distance
    readonly property var bins: p.history ? controller.historyBins() : []
    function focusByte() {
        // Switching between a literal and a match changes the rows above the strip.
        body.ensurePolished();
        instructions.reveal();
        const top = body.y + instructions.y;
        contentY = Math.max(0, Math.min(top, Math.max(contentY, top + instructions.height - height)));
    }
    contentHeight: body.implicitHeight + 16
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    onPlayingChanged: if (playing)
        copy.stop()
    Connections {
        target: view.controller
        function onPinned() {
            if (!copy.stepping)
                copy.stop();
        }
    }
    Timer {
        id: copy
        objectName: "pngCopyTimer"
        property int next
        property int startAt
        property bool stepping: false
        interval: view.interval
        repeat: true
        triggeredOnStart: true
        onTriggered: {
            if (view.controller.resolving)
                return;
            if (view.p.begin !== startAt || next >= startAt + view.p.length) {
                stop();
                return;
            }
            stepping = true;
            view.controller.locate(4, next++);
            stepping = false;
        }
    }
    ColumnLayout {
        id: body
        width: view.width - 24
        x: 10
        y: 8
        spacing: 7
        RowLayout {
            PngLabel {
                Layout.fillWidth: true
                text: "History   [" + (view.p.at - view.p.history) + ", " + view.p.at + ")   ·   " + view.p.history + " / 32768 B"
            }
            PngLabel {
                color: "#76ffe2"
                text: (view.encoding ? "Input @ " : "Output @ ") + view.p.at
            }
        }
        Rectangle {
            id: history
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(28, Math.min(86, view.height / 7))
            color: "#101823"
            Row {
                width: history.width - 4
                height: history.height
                Repeater {
                    model: view.bins
                    delegate: Rectangle {
                        required property real modelData
                        width: parent.width / view.bins.length
                        height: 3 + modelData * (history.height - 3)
                        y: history.height - height
                        color: "#6595c9"
                    }
                }
            }
            Rectangle {
                objectName: "pngSourceMark"
                visible: view.match
                width: 3
                height: parent.height
                color: "#ff88bd"
                // Reserve four pixels at the end for the output cursor.
                x: (parent.width - width - 4) * (1 - (view.p.distance || 0) / Math.max(1, view.p.history))
            }
            Rectangle {
                objectName: "pngOutputMark"
                anchors.right: parent.right
                width: 3
                height: parent.height
                color: "#76ffe2"
            }
            TapHandler {
                enabled: !!view.p.history
                onTapped: event => view.controller.locate(4, view.p.at - view.p.history + Math.min(view.p.history - 1, Math.floor(event.position.x / (history.width - 4) * view.p.history)))
            }
        }
        PngLabel {
            Layout.fillWidth: true
            text: view.match ? (view.encoding ? "Equal byte @ " : "Source @ ") + (view.p.at - view.p.distance) + (view.p.copyMarker ? " · filter marker" : "") + "   →   byte " + (1 + view.p.at - view.p.begin) + " of " + view.p.length + "   ·   distance " + view.p.distance : (view.encoding && view.p.token ? "Emit " : "") + (view.p.copy || "No instruction")
        }
        Row {
            Layout.alignment: Qt.AlignHCenter
            spacing: 4
            Repeater {
                model: view.p.pairs || []
                delegate: Column {
                    id: pair
                    required property var modelData
                    required property int index
                    readonly property bool reached: index <= view.phase * view.p.pairs.length
                    readonly property bool current: modelData.at === view.p.at
                    width: Math.min(105, (body.width - 16) / 5)
                    spacing: 2
                    PngButton {
                        objectName: pair.current ? "pngSource" : ""
                        width: parent.width
                        height: 46
                        visible: view.match
                        text: (pair.modelData.at - view.p.distance) + "\n" + (pair.modelData.source || "")
                        highlighted: pair.current
                        onClicked: view.controller.locate(4, pair.modelData.at - view.p.distance)
                    }
                    PngLabel {
                        visible: view.match
                        anchors.horizontalCenter: parent.horizontalCenter
                        font.pixelSize: 22
                        color: pair.current ? "#ff88bd" : "#527089"
                        opacity: pair.reached ? 1 : 0
                        text: view.encoding ? "=" : "↓"
                    }
                    PngButton {
                        objectName: pair.current ? "pngDestination" : ""
                        opacity: pair.reached || view.encoding ? 1 : 0.2
                        width: parent.width
                        height: 46
                        text: pair.modelData.at + "\n" + pair.modelData.hex
                        highlighted: pair.current
                        onClicked: view.controller.locate(4, pair.modelData.at)
                    }
                }
            }
        }
        RowLayout {
            visible: view.match
            PngButton {
                text: view.p.copyMarker ? "Follow marker" : "Follow source"
                onClicked: view.controller.locate(4, view.p.at - view.p.distance)
            }
            PngButton {
                objectName: "pngAnimate"
                text: copy.running ? "Pause" : view.encoding ? "Animate match" : "Animate copy"
                onClicked: {
                    if (copy.running)
                        copy.stop();
                    else {
                        view.browsing();
                        copy.next = copy.startAt = view.p.begin;
                        copy.start();
                    }
                }
            }
            PngLabel {
                Layout.fillWidth: true
                text: view.encoding ? "Match → length " + view.p.length + " · distance " + view.p.distance : view.p.distance < view.p.length ? "Overlap · reuse written bytes" : ""
            }
        }
        PngStrip {
            id: instructions
            controller: view.controller
            tokens: true
        }
        ListView {
            id: earlier
            cacheBuffer: 0
            objectName: "pngHistory"
            readonly property int sourceIndex: view.match ? count - view.p.distance : count - 1
            Layout.fillWidth: true
            Layout.preferredHeight: 37
            orientation: ListView.Horizontal
            clip: true
            model: view.p.history || 0
            function reveal() {
                if (count)
                    positionViewAtIndex(sourceIndex, ListView.Center);
            }
            onSourceIndexChanged: Qt.callLater(reveal)
            onCountChanged: Qt.callLater(reveal)
            ScrollBar.horizontal: ScrollBar {}
            delegate: PngButton {
                required property int index
                width: 126
                readonly property int at: view.p.at - earlier.count + index
                highlighted: at === view.p.at - view.p.distance
                objectName: highlighted ? "pngHistorySource" : ""
                text: at >= 0 ? view.controller.history(index) : ""
                onClicked: view.controller.locate(4, at)
            }
        }
    }
}

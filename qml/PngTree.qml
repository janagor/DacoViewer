pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

ColumnLayout {
    id: view
    objectName: "pngTree"
    required property Session controller
    required property bool playing
    required property int interval
    signal browsing
    readonly property var p: controller.point
    readonly property bool stored: p.blockType === "Stored"
    readonly property string blockKey: controller.png.run + "/" + p.block
    readonly property string instruction: blockKey + "/" + p.token
    property var options: []
    onBlockKeyChanged: options = p.alphabets || []
    readonly property int alphabet: options[selector.currentIndex]?.number ?? 1
    readonly property var codes: p.block && !stored ? controller.codes(alphabet, "") : []
    readonly property string selected: alphabet === 1 ? p.literalCode || "" : alphabet === 2 ? p.distanceCode || "" : ""
    property string prefix: ""
    property bool inspecting: false
    property int progress: 0
    property real zoom: 1
    readonly property string path: inspecting ? prefix : selected
    readonly property var nodes: {
        // A spine down the focused path plus the two children at each
        // fork. Even a 15-bit tree requires at most 31 visible nodes.
        const result = [];
        const words = codes.map(row => row.split(" · "));
        for (let depth = 0; depth <= path.length; ++depth) {
            const parent = path.slice(0, depth);
            for (const edge of ["0", "1"]) {
                const child = parent + edge;
                const matches = words.filter(w => w[1].startsWith(child));
                if (!matches.length)
                    continue;
                const leaf = matches[0][1] === child;
                result.push({
                    code: child,
                    depth: depth,
                    edge: edge,
                    offset: path.startsWith(child) ? 0 : edge === "0" ? -1 : 1,
                    leaf: leaf,
                    label: leaf ? matches[0][0] : "+" + matches.length
                });
            }
        }
        return result;
    }
    function reset() {
        inspecting = false;
        prefix = "";
        zoom = 1;
        graph.contentX = 0;
        graph.contentY = 0;
        traverse();
    }
    function traverse() {
        progress = playing ? 0 : selected.length;
        if (playing && selected)
            walk.restart();
        else
            walk.stop();
    }
    onInstructionChanged: reset()
    onSelectedChanged: reset()
    onAlphabetChanged: reset()
    onPlayingChanged: traverse()
    Component.onCompleted: reset()
    Timer {
        id: walk
        objectName: "pngTraversal"
        interval: Math.max(12, Math.floor(view.interval / (view.selected.length + 1)))
        repeat: true
        onTriggered: {
            if (++view.progress >= view.selected.length)
                stop();
        }
    }
    readonly property bool shortView: height < 215 && width > 580
    GridLayout {
        Layout.fillWidth: true
        columns: view.shortView ? 2 : 1
        PngStrip {
            controller: view.controller
        }
        RowLayout {
            Layout.fillWidth: !view.shortView
            visible: !view.stored
            ComboBox {
                id: selector
                objectName: "pngAlphabet"
                implicitHeight: 30
                implicitWidth: 170
                model: view.options
                textRole: "label"
                onActivated: view.browsing()
            }
            PngButton {
                text: "−"
                onClicked: view.zoom = Math.max(1, view.zoom / 1.4)
            }
            PngButton {
                text: "+"
                onClicked: view.zoom = Math.min(4, view.zoom * 1.4)
            }
            PngButton {
                text: "Reset"
                onClicked: view.reset()
            }
            PngLabel {
                Layout.fillWidth: true
                visible: !view.shortView
                text: view.inspecting ? "Browsing " + (view.prefix || "root") : view.selected || "Browse codes"
            }
        }
    }
    PngLabel {
        visible: view.stored
        Layout.fillWidth: true
        Layout.fillHeight: true
        padding: 14
        font.pixelSize: 16
        verticalAlignment: Text.AlignVCenter
        text: "Stored block   " + view.p.blockRange + "\nPayload bits   " + view.p.payload + (view.p.blockOnly ? "\nEmpty block" : "\n" + view.p.copy)
    }
    Flickable {
        id: graph
        objectName: "pngGraph"
        visible: !view.stored
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        readonly property real dx: Math.max(31, (width - 48) / Math.max(1, view.path.length + (view.inspecting || !view.path ? 1 : 0))) * view.zoom
        readonly property real dy: Math.min(112, Math.max(25, (height - 28) / 2)) * view.zoom
        contentWidth: Math.max(width, 48 + dx * (view.path.length + (view.inspecting || !view.path ? 1 : 0)))
        contentHeight: Math.max(height, 28 + dy * 2)
        ScrollBar.horizontal: ScrollBar {}
        ScrollBar.vertical: ScrollBar {}
        WheelHandler {
            onWheel: event => view.zoom = Math.max(1, Math.min(4, view.zoom * (event.angleDelta.y > 0 ? 1.25 : .8)))
        }
        Rectangle {
            x: 12
            y: graph.contentHeight / 2 - 7
            width: 14
            height: 14
            radius: 7
            color: "#76e5c4"
            TapHandler {
                onTapped: {
                    view.browsing();
                    view.inspecting = true;
                    view.prefix = "";
                }
            }
        }
        Repeater {
            model: view.nodes
            delegate: Item {
                id: branch
                required property var modelData
                readonly property bool lit: view.selected.startsWith(modelData.code) && view.progress >= modelData.code.length
                readonly property real delta: modelData.offset * graph.dy
                x: 19 + graph.dx * modelData.depth
                y: graph.contentHeight / 2
                Rectangle {
                    width: Math.hypot(graph.dx, branch.delta)
                    height: branch.lit ? 3 : 1
                    color: branch.lit ? "#76e5c4" : "#59748c"
                    transformOrigin: Item.Left
                    rotation: Math.atan2(branch.delta, graph.dx) * 180 / Math.PI
                }
                PngLabel {
                    x: graph.dx / 2 - width / 2
                    y: branch.delta / 2 - (branch.delta > 0 ? 0 : height)
                    text: branch.modelData.edge
                    color: branch.lit ? "#76e5c4" : "white"
                    style: Text.Outline
                    styleColor: "#162233"
                }
                Rectangle {
                    objectName: "pngNode" + branch.modelData.code
                    readonly property bool small: !branch.modelData.leaf && !branch.modelData.offset
                    width: small ? 13 : Math.min(graph.dx - 2, 48)
                    height: small ? 13 : 24
                    radius: small ? 7 : 5
                    x: graph.dx - width / 2
                    y: branch.delta - height / 2
                    color: branch.lit ? "#76e5c4" : "#263e59"
                    border.color: branch.modelData.code === view.prefix ? "#ffbc66" : "#7293ae"
                    PngLabel {
                        anchors.centerIn: parent
                        color: branch.lit ? "#101823" : "white"
                        font.bold: true
                        font.pixelSize: graph.dx < 40 ? 10 : 12
                        text: parent.small ? "" : branch.modelData.label
                    }
                    TapHandler {
                        onTapped: {
                            view.browsing();
                            view.prefix = branch.modelData.code;
                            view.inspecting = true;
                        }
                    }
                }
            }
        }
    }
    PngLabel {
        Layout.fillWidth: true
        Layout.leftMargin: 8
        visible: !view.stored && (view.inspecting || !!view.p.distance || !view.shortView)
        text: view.inspecting ? "Browsing · " + (view.codes.find(c => c.endsWith(" · " + view.prefix)) || "prefix " + view.prefix) + "   ·   selection unchanged" : view.p.distance ? "Length extra " + (view.p.lengthExtra || "none") + "   ·   Distance extra " + (view.p.distanceExtra || "none") : "+ expands a branch · drag to pan"
    }
}

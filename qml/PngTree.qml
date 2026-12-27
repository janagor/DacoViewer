pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

ColumnLayout {
    id: view
    objectName: "pngTree"
    required property Session controller
    readonly property bool encoding: controller.png.filter >= 0
    required property bool playing
    required property int interval
    required property int workspace
    signal resizeWorkspace(int mode)
    signal browsing
    spacing: 3
    readonly property var p: controller.point
    readonly property bool stored: p.blockType === "Stored"
    readonly property int alphabet: [1, 2, 0][selector.currentIndex] ?? 1
    readonly property string treeKey: controller.png.run + "/" + p.block + "/" + alphabet
    readonly property string instruction: treeKey + "/" + p.token + "/" + selected
    readonly property string selected: alphabet === 1 ? p.literalCode || "" : alphabet === 2 ? p.distanceCode || "" : ""
    readonly property bool emitting: encoding && !inspecting && !!selected
    readonly property bool inspecting: prefix !== "-"
    readonly property string path: inspecting ? prefix : selected
    readonly property color accent: inspecting ? "#ffbc66" : "#76e5c4"
    property string prefix: "-"
    property int progress: 0
    property string loaded: ""
    property bool available: false
    property bool ready: false

    function focusByte() {
        selector.currentIndex = 0;
        sync();
        if (selected)
            graph.reveal(selected);
    }
    function trace() {
        walk.stop();
        prefix = "-";
        progress = playing ? 0 : selected.length;
        if (playing && selected)
            walk.start();
    }
    function sync() {
        if (!ready)
            return;
        // A run identifies the source generation too. Refreshing raster tiles
        // changes the point map without changing this identity.
        if (treeKey !== loaded) {
            graph.load(p.block && !stored ? controller.codebook(alphabet) : [], alphabet);
            available = !!graph.describe("");
            loaded = treeKey;
            moveMode.checked = false;
        }
        trace();
    }
    onInstructionChanged: sync()
    onPlayingChanged: {
        if (playing)
            trace();
        else
            walk.stop();
    }
    Component.onCompleted: {
        ready = true;
        sync();
    }
    function stepTo(n: int) {
        progress = Math.max(0, Math.min(n, path.length));
        graph.reveal(emitting ? path : path.slice(0, progress));
    }
    function step(n: int) {
        browsing();
        walk.stop();
        stepTo(n);
    }
    function reset() {
        browsing();
        moveMode.checked = false;
        graph.reset();
        trace();
    }
    function shortcut(key: int): bool {
        if (!available || selector.popup.visible)
            return false;
        if (key === Qt.Key_F)
            graph.fit();
        else if (key === Qt.Key_S)
            graph.focusPath(path);
        else if (key === Qt.Key_R)
            reset();
        else
            return false;
        return true;
    }
    Timer {
        id: walk
        objectName: "pngTraversal"
        interval: view.playing ? Math.max(10, Math.floor(view.interval / (view.path.length + 1))) : view.interval
        repeat: true
        onTriggered: {
            view.stepTo(view.progress + 1);
            if (view.progress >= view.path.length)
                stop();
        }
    }
    RowLayout {
        Layout.fillWidth: true
        PngStrip {
            controller: view.controller
        }
        PngButton {
            objectName: "pngExpand"
            text: view.workspace === 1 ? "Restore" : "Expand"
            highlighted: view.workspace === 1
            onClicked: view.resizeWorkspace(view.workspace === 1 ? 0 : 1)
        }
        PngButton {
            objectName: "pngFull"
            text: view.workspace === 2 ? "Exit full view" : "Full view"
            highlighted: view.workspace === 2
            onClicked: view.resizeWorkspace(view.workspace === 2 ? 0 : 2)
        }
    }
    RowLayout {
        visible: !view.stored && !!view.p.block
        Layout.fillWidth: true
        spacing: 4
        ComboBox {
            id: selector
            objectName: "pngAlphabet"
            implicitHeight: 30
            implicitWidth: 165
            font.pixelSize: 13
            model: ["Literal / length", "Distance", "Code lengths"]
            onActivated: view.browsing()
        }
        PngButton {
            enabled: view.available
            text: "−"
            onClicked: graph.zoomBy(1 / 1.6)
        }
        PngLabel {
            Layout.preferredWidth: 48
            horizontalAlignment: Text.AlignHCenter
            text: view.available ? (graph.zoom * 100).toFixed(graph.zoom < .1 ? 1 : 0) + "%" : "—"
        }
        PngButton {
            objectName: "pngZoomIn"
            enabled: view.available && graph.zoom < 6
            text: "+"
            onClicked: graph.zoomBy(1.6)
        }
        PngButton {
            objectName: "pngFitTree"
            enabled: view.available
            text: "Fit tree"
            onClicked: graph.fit()
        }
        PngButton {
            objectName: "pngFocusTree"
            enabled: view.available && (view.inspecting || !!view.selected)
            text: "Focus"
            onClicked: graph.focusPath(view.path)
        }
        PngButton {
            enabled: view.available
            text: "Reset"
            onClicked: view.reset()
        }
        PngButton {
            id: moveMode
            objectName: "pngMove"
            enabled: view.available
            text: "Move"
            checkable: true
            onClicked: view.browsing()
        }
        Item {
            Layout.fillWidth: true
        }
    }
    PngLabel {
        visible: !view.available
        Layout.fillWidth: true
        Layout.fillHeight: true
        padding: 14
        font.pixelSize: 15
        verticalAlignment: Text.AlignVCenter
        text: view.stored ? "Stored block   " + view.p.blockRange + "\nPayload bits   " + view.p.payload + (view.p.blockOnly ? "\nEmpty block" : "\n" + view.p.copy) : !view.p.block ? "Block trace unavailable" : selector.currentText + " alphabet unavailable in this block"
    }
    HuffmanGraph {
        id: graph
        objectName: "pngGraph"
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: view.available
        moving: moveMode.checked
        selected: view.selected
        inspected: view.prefix
        progress: view.emitting ? view.selected.length : view.progress
        onInspect: code => {
            view.browsing();
            walk.stop();
            view.prefix = code;
            view.progress = code.length;
        }
    }
    RowLayout {
        visible: view.available
        Layout.fillWidth: true
        spacing: 4
        PngLabel {
            Layout.fillWidth: true
            maximumLineCount: 2
            elide: Text.ElideRight
            color: view.accent
            font.bold: true
            text: {
                if (!view.path && !view.inspecting)
                    return (view.p.blockOnly ? "Empty block" : "No instruction here") + " · click a node to browse";
                const label = view.loaded === view.treeKey ? graph.describe(view.path) : "";
                if (view.emitting)
                    return label + " → " + view.path.slice(0, view.progress) + "   ·   " + view.progress + "/" + view.path.length + " bits";
                return (view.inspecting ? "Browse · " : "") + label + "   " + (view.path || "Root") + "   ·   " + view.path.length + (view.path.length === 1 ? " bit" : " bits");
            }
        }
        PngButton {
            visible: view.inspecting && !!view.selected
            text: "Trace"
            onClicked: view.trace()
        }
        PngButton {
            objectName: "pngPreviousBit"
            enabled: view.progress > 0
            text: view.width < 600 ? "Prev" : "Previous bit"
            onClicked: view.step(view.progress - 1)
        }
        PngButton {
            objectName: "pngBitPlay"
            enabled: !!view.path
            text: walk.running ? "Pause" : "Play"
            onClicked: {
                const pause = walk.running;
                view.browsing();
                if (pause)
                    walk.stop();
                else {
                    if (view.progress === view.path.length)
                        view.stepTo(0);
                    walk.start();
                }
            }
        }
        PngButton {
            objectName: "pngNextBit"
            enabled: view.progress < view.path.length
            text: view.width < 600 ? "Next" : "Next bit"
            onClicked: view.step(view.progress + 1)
        }
    }
    RowLayout {
        visible: view.available
        Layout.fillWidth: true
        spacing: 3
        PngButton {
            objectName: "pngBitRoot"
            implicitWidth: 46
            implicitHeight: 26
            text: view.emitting ? "Symbol" : "Root"
            font.pixelSize: view.emitting ? 11 : 13
            leftPadding: 1
            rightPadding: 1
            highlighted: !view.progress
            onClicked: view.step(0)
        }
        Repeater {
            model: view.path.length
            delegate: PngButton {
                id: digit
                required property int index
                objectName: "pngCodeBit" + index
                implicitWidth: 23
                implicitHeight: 26
                leftPadding: 2
                rightPadding: 2
                text: view.emitting && !highlighted ? "·" : view.path[index]
                highlighted: index < view.progress
                background: Rectangle {
                    radius: 4
                    color: digit.highlighted ? view.inspecting ? "#61472d" : "#20584f" : "#23354c"
                    border.color: digit.activeFocus ? "white" : digit.index + 1 === view.progress ? view.accent : "#304764"
                }
                onClicked: view.step(index + 1)
            }
        }
        PngLabel {
            Layout.fillWidth: true
            Layout.leftMargin: 5
            maximumLineCount: 1
            elide: Text.ElideRight
            font.pixelSize: 12
            text: moveMode.checked ? "Drag a branch horizontally" : view.p.distance ? "Length extra " + (view.p.lengthExtra || "none") + " · Distance extra " + (view.p.distanceExtra || "none") : view.inspecting ? "Browsing · selection unchanged" : "Double-click a branch to fold or a leaf to zoom"
        }
    }
}

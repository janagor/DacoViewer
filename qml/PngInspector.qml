pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

FocusScope {
    id: inspector
    objectName: "pngInspector"
    required property Session controller
    signal openFile(string offset, int groupIndex)
    readonly property bool sample: !!p.pinned && !p.markerOnly && !p.blockOnly && !p.error
    readonly property bool explorer: stage === 4 && !!p.pinned && !p.error
    property int workspace: 0
    property real split: narrow ? 0.32 : 0.5
    readonly property bool full: explorer && workspace === 2
    readonly property bool compact: explorer && workspace === 1
    // Leave room for the four tree control rows and a usable graph. In
    // stacked mode the image and divider must fit above them as well.
    readonly property bool producers: sample && stage >= 3
    readonly property int treeHeight: producers ? 258 : 210
    readonly property bool shortImage: producers && explorer && narrow && details.checked
    readonly property int minPanes: explorer ? treeHeight + (narrow && !full ? (shortImage ? 46 : 94) : 0) : 120
    readonly property real spareHeight: height - minPanes - toolbar.implicitHeight - stageBar.implicitHeight - detailsBar.implicitHeight - playbackBar.implicitHeight - 5 * column.spacing
    readonly property bool showSummary: !explorer ? !(narrow && details.checked && stage >= 2) : (!full && spareHeight >= detailsPane.Layout.preferredHeight + summaryPane.Layout.preferredHeight + footer.implicitHeight + 2 * column.spacing)
    readonly property int axis: narrow ? panes.height : panes.width
    readonly property int extent: {
        const normal = Math.floor((axis - (narrow ? 8 : 10)) / 2);
        if (!explorer)
            return normal;
        if (compact)
            return narrow ? Math.min(shortImage ? 36 : 78, normal) : 222;
        return Math.max(narrow ? (shortImage ? 36 : 84) : 230, Math.min(axis - (narrow ? treeHeight + 10 : 538), Math.floor((axis - 10) * split)));
    }
    readonly property int planeHeight: Math.max(1, (narrow ? extent : panes.height) - (shortImage ? 0 : 38))
    property int alphabet: 1
    readonly property var stages: ["Pixel", "Filter", "Row bytes", "LZ77", "Huffman / block", "IDAT"]
    readonly property var info: controller.png
    readonly property var p: controller.point
    readonly property bool narrow: width < 1000
    readonly property color accent: "#76e5c4"
    readonly property color muted: "#a8bed6"
    readonly property var filters: ["None", "Sub", "Up", "Average", "Paeth"]
    readonly property bool candidate: info.filter >= 0
    property int stage: 0
    property bool unsignedBytes: false
    property bool overlay: false
    property real scaleFactor: 0
    property real cx: info.width / 2
    property real cy: info.height / 2
    readonly property var breadcrumb: controller.breadcrumb.x === undefined ? null : controller.breadcrumb
    property bool advancing: false
    property real revealByte: -1
    readonly property var cursor: controller.sampleCursor
    property int frame: candidate ? 0 : 5
    readonly property int planeWidth: narrow ? panes.width : extent
    readonly property real fit: Math.min(planeWidth / info.width, (inspector.planeHeight) / info.height)
    readonly property real zoom: Math.max(0.000001, scaleFactor || fit)
    readonly property real ox: origin(planeWidth, info.width, cx)
    readonly property real oy: origin(inspector.planeHeight, info.height, cy)
    // Subsample only overviews. The controller splits larger requests into tiles.
    readonly property int step: zoom >= 1 ? 1 : Math.max(1, Math.floor(1 / zoom))
    function origin(extent: real, count: real, center: real): real {
        const size = count * zoom;
        const offset = size <= extent ? (extent - size) / 2 : Math.max(extent - size, Math.min(0, extent / 2 - center * zoom));
        return zoom === 1 ? Math.round(offset) : offset;
    }
    function refresh() {
        if (planeWidth <= 0 || !visible || planeHeight < 2 || !info.width)
            return;
        controller.viewport(Math.max(0, Math.floor(-ox / zoom)), Math.max(0, Math.floor(-oy / zoom)), Math.ceil(planeWidth / zoom / step) + 1, Math.ceil((inspector.planeHeight) / zoom / step) + 1, step);
    }
    onExplorerChanged: if (!explorer)
        workspace = 0
    onStageChanged: {
        if (stage !== 2)
            controller.rowWindow(-1);
        if (stage !== 1)
            estimate.checked = false;
        if (unit.currentIndex === 0)
            frame = candidate ? stage : 5 - stage;
    }
    onOxChanged: repaint.restart()
    onOyChanged: repaint.restart()
    onPlaneWidthChanged: repaint.restart()
    onZoomChanged: repaint.restart()
    onPlaneHeightChanged: repaint.restart()
    onVisibleChanged: {
        if (visible)
            repaint.restart();
        else {
            play.stop();
            details.checked = false;
        }
    }
    onNarrowChanged: if (narrow)
        details.checked = false
    Component.onCompleted: {
        repaint.restart();
        forceActiveFocus();
    }
    Timer {
        id: repaint
        interval: 25
        onTriggered: inspector.refresh()
    }
    function center(x: real, y: real) {
        cx = x + 0.5;
        cy = y + 0.5;
    }
    function select(x: int, y: int, c: int, b: int, w: int, h: int) {
        controller.pin(x, y, c, b, w, h);
        forceActiveFocus();
    }
    function selectArea(x: int, y: int, w: int, h: int) {
        select(x, y, -1, 0, w, h);
    }
    function move(dx: int, dy: int) {
        const x = Math.max(0, Math.min(info.width - 1, cursor.x + dx));
        const y = Math.max(0, Math.min(info.height - 1, cursor.y + dy));
        select(x, y, cursor.channel, cursor.byte, 1, 1);
        if (ox + x * zoom < 0 || oy + y * zoom < 0 || ox + (x + 1) * zoom > planeWidth || oy + (y + 1) * zoom > inspector.planeHeight)
            center(x, y);
    }
    function jump(by: int, at: int) {
        controller.locate(by, at);
    }
    function back() {
        play.stop();
        stage = 0;
        const b = breadcrumb;
        if (b) {
            select(b.x, b.y, b.c, b.b, b.gw, b.gh);
            center(b.x, b.y);
        }
    }
    Keys.onPressed: event => {
        // Only handle keys that reached this inspector after focused controls.
        if (explorer && !event.modifiers && stageLoader.item instanceof PngTree)
            event.accepted = (stageLoader.item as PngTree).shortcut(event.key);
    }
    Keys.onLeftPressed: move(-1, 0)
    Keys.onRightPressed: move(1, 0)
    Keys.onUpPressed: move(0, -1)
    Keys.onDownPressed: move(0, 1)
    Shortcut {
        sequence: "Escape"
        enabled: inspector.visible
        onActivated: {
            if (inspector.workspace)
                inspector.workspace = 0;
            else if (details.checked)
                details.checked = false;
            else if (inspector.controller.hoverText)
                inspector.controller.hover(-1, -1);
            else if (inspector.breadcrumb)
                inspector.back();
            else
                inspector.controller.unpin();
        }
    }
    function focusProducer() {
        // A newer pin clears the target. A newer producer request may still
        // be waiting for its own pointChanged signal.
        if (revealByte < 0 || controller.selectionPending)
            return;
        const at = revealByte;
        revealByte = -1;
        if (!sample || p.at !== at)
            return;
        if (stageLoader.item instanceof PngLz)
            (stageLoader.item as PngLz).focusByte();
        if (stageLoader.item instanceof PngTree)
            (stageLoader.item as PngTree).focusByte();
        if (stageLoader.item instanceof PngBits)
            (stageLoader.item as PngBits).focusByte();
    }
    Connections {
        target: inspector.controller
        function onRevealPixel(x: int, y: int) {
            // Only navigation emits this signal. Redrawing a manually panned
            // viewport must not snap it back to the pinned sample.
            if (inspector.ox + x * inspector.zoom < 0 || inspector.oy + y * inspector.zoom < 0 || inspector.ox + (x + 1) * inspector.zoom > inspector.planeWidth || inspector.oy + (y + 1) * inspector.zoom > inspector.planeHeight) {
                inspector.center(x, y);
                inspector.refresh();
            }
        }
        function onPointChanged() {
            // Let the stage update its own codebook, path and bit fields first.
            if (inspector.revealByte >= 0)
                Qt.callLater(inspector.focusProducer);
            if (!inspector.p.pinned || inspector.p.error)
                return;
            const p = inspector.p;
            if (p.blockOnly && unit.currentIndex !== 4)
                return;
            if (unit.currentIndex === 1 && !p.markerOnly)
                inspector.frame = p.sequence;
            if (unit.currentIndex === 2)
                inspector.frame = p.row;
            if (unit.currentIndex === 3)
                inspector.frame = Math.max(0, p.token - 1);
            if (unit.currentIndex === 4)
                inspector.frame = Math.max(0, p.block - 1);
        }
        function onPinned() {
            inspector.revealByte = -1;
            if (!inspector.advancing)
                play.stop();
        }
    }
    component Caption: PngLabel {}
    component Action: PngButton {}
    component Plane: Rectangle {
        id: plane
        required property bool heat
        width: inspector.planeWidth
        height: inspector.planeHeight
        color: "#182435"
        clip: true
        PngSurface {
            smooth: false
            objectName: plane.heat ? "pngHeat" : "pngRaster"
            anchors.fill: parent
            view: ({
                    point: inspector.p,
                    zoom: inspector.zoom,
                    ox: inspector.ox,
                    oy: inspector.oy,
                    width: inspector.info.width,
                    height: inspector.info.height,
                    depth: inspector.info.depth,
                    rgb: (inspector.info.channels?.length || 0) >= 3,
                    heat: plane.heat,
                    overlay: inspector.overlay,
                    raw: inspector.unsignedBytes,
                    predictors: inspector.stage === 1,
                    linked: inspector.stage === 3
                })
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            hoverEnabled: true
            property int startX
            property int startY
            property real panX
            property real panY
            property bool pan
            readonly property int sx: Math.floor((mouseX - inspector.ox) / inspector.zoom)
            readonly property int sy: Math.floor((mouseY - inspector.oy) / inspector.zoom)
            onPressed: event => {
                startX = Math.floor((event.x - inspector.ox) / inspector.zoom);
                startY = Math.floor((event.y - inspector.oy) / inspector.zoom);
                pan = event.button === Qt.RightButton || (event.modifiers & Qt.ShiftModifier) !== 0;
                panX = mouseX;
                panY = mouseY;
            }
            onPositionChanged: {
                if (pressed && pan) {
                    inspector.cx = Math.min(inspector.info.width, Math.max(0, inspector.cx + (panX - mouseX) / inspector.zoom));
                    inspector.cy = Math.min(inspector.info.height, Math.max(0, inspector.cy + (panY - mouseY) / inspector.zoom));
                    panX = mouseX;
                    panY = mouseY;
                } else if (!pressed)
                    preview.restart();
            }
            onExited: {
                preview.stop();
                inspector.controller.hover(-1, -1);
            }
            onReleased: {
                if (!pan && startX >= 0 && startY >= 0 && startX < inspector.info.width && startY < inspector.info.height && sx >= 0 && sy >= 0 && sx < inspector.info.width && sy < inspector.info.height)
                    inspector.select(Math.min(startX, sx), Math.min(startY, sy), plane.heat ? inspector.cursor.channel : -1, plane.heat ? inspector.cursor.byte : 0, Math.abs(sx - startX) + 1, Math.abs(sy - startY) + 1);
            }
            onWheel: wheel => {
                inspector.center(sx, sy);
                inspector.scaleFactor = Math.min(Math.max(128, inspector.fit * 8), Math.max(Math.min(inspector.fit, 1), inspector.zoom * (wheel.angleDelta.y > 0 ? 2 : 0.5)));
            }
            Timer {
                id: preview
                interval: 45
                onTriggered: inspector.controller.hover(mouse.sx, mouse.sy)
            }
            Rectangle {
                visible: mouse.pressed && !mouse.pan
                x: inspector.ox + Math.min(mouse.startX, mouse.sx) * inspector.zoom
                y: inspector.oy + Math.min(mouse.startY, mouse.sy) * inspector.zoom
                width: Math.min(64, Math.abs(mouse.startX - mouse.sx) + 1) * inspector.zoom
                height: Math.min(64, Math.abs(mouse.startY - mouse.sy) + 1) * inspector.zoom
                border.color: inspector.accent
                color: "#3376e5c4"
            }
        }
    }
    ColumnLayout {
        id: column
        anchors.fill: parent
        spacing: 4
        RowLayout {
            id: toolbar
            Layout.fillWidth: true
            spacing: 4
            Action {
                text: "Inspect file"
                highlighted: !inspector.candidate && !estimate.checked
                onClicked: {
                    estimate.checked = false;
                    inspector.controller.pngRun(-1);
                }
            }
            ComboBox {
                id: policy
                visible: !inspector.controller.browser
                model: inspector.filters
                currentIndex: Math.max(0, inspector.info.filter)
                implicitWidth: 112
                implicitHeight: 32
            }
            Action {
                visible: !inspector.controller.browser
                text: "Experiment"
                highlighted: inspector.candidate
                onClicked: {
                    estimate.checked = false;
                    inspector.controller.pngRun(policy.currentIndex);
                }
            }
            Action {
                id: estimate
                checkable: true
                objectName: "pngAdaptive"
                text: "Adaptive estimate"
                onClicked: {
                    play.stop();
                    inspector.stage = 1;
                }
            }
            Item {
                Layout.fillWidth: true
            }
            Action {
                text: "Fit"
                onClicked: inspector.scaleFactor = 0
            }
            Action {
                text: "1:1"
                onClicked: inspector.scaleFactor = 1
            }
            Action {
                text: "−"
                onClicked: inspector.scaleFactor = Math.max(Math.min(1, inspector.fit), inspector.zoom / 2)
            }
            Action {
                text: "+"
                onClicked: {
                    if (inspector.p.pinned && !inspector.p.blockOnly)
                        inspector.center(inspector.cursor.x, inspector.cursor.y);
                    inspector.scaleFactor = Math.min(Math.max(128, inspector.fit * 8), inspector.zoom * 2);
                }
            }
            Action {
                visible: inspector.info.adam === true
                text: "Adam7"
                checkable: true
                onToggled: inspector.overlay = checked
            }
        }
        GridLayout {
            id: stageBar
            Layout.fillWidth: true
            columns: inspector.narrow ? 3 : 6
            columnSpacing: 4
            rowSpacing: 2
            Repeater {
                model: inspector.stages
                delegate: Action {
                    id: stageButton
                    required property int index
                    required property string modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 140
                    objectName: "pngStage" + index
                    highlighted: inspector.stage === index
                    text: (index + 1) + "   " + modelData + (index < 5 ? "   →" : "")
                    font.bold: highlighted
                    onClicked: {
                        play.stop();
                        inspector.stage = index;
                        inspector.forceActiveFocus();
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 3
                        color: inspector.accent
                        visible: stageButton.highlighted
                    }
                }
            }
        }
        Item {
            id: panes
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: inspector.minPanes
            Layout.preferredHeight: 400
            Plane {
                visible: !inspector.full
                heat: false
            }
            RowLayout {
                visible: !inspector.full && !inspector.shortImage
                y: inspector.planeHeight + 3
                width: inspector.planeWidth
                height: 32
                Caption {
                    text: "Reconstructed"
                    visible: inspector.planeWidth >= 540 && inspector.sample
                    font.bold: true
                }
                Image {
                    visible: inspector.planeWidth >= 320
                    Layout.preferredWidth: 56
                    Layout.preferredHeight: 32
                    source: inspector.controller.thumbnail
                    smooth: false
                    fillMode: Image.PreserveAspectFit
                    MouseArea {
                        anchors.fill: parent
                        onPressed: event => {
                            const u = (event.x - (width - parent.paintedWidth) / 2) / parent.paintedWidth;
                            const v = (event.y - (height - parent.paintedHeight) / 2) / parent.paintedHeight;
                            if (u >= 0 && u < 1 && v >= 0 && v < 1)
                                inspector.center(u * inspector.info.width, v * inspector.info.height);
                        }
                    }
                }
                Caption {
                    Layout.fillWidth: true
                    color: inspector.accent
                    text: inspector.p.markerOnly ? "Scanline " + inspector.p.row : inspector.sample ? "(" + inspector.p.x + ", " + inspector.p.y + ")" : "Reconstructed"
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
            }
            MouseArea {
                id: divider
                objectName: "pngDivider"
                visible: inspector.explorer && !inspector.workspace
                x: inspector.narrow ? 0 : inspector.extent
                y: inspector.narrow ? inspector.extent : 0
                width: inspector.narrow ? panes.width : 10
                height: inspector.narrow ? 10 : panes.height
                cursorShape: inspector.narrow ? Qt.SplitVCursor : Qt.SplitHCursor
                hoverEnabled: true
                activeFocusOnTab: true
                onPositionChanged: event => {
                    if (pressed) {
                        const at = mapToItem(panes, event.x, event.y);
                        inspector.split = Math.max(0, Math.min(1, ((inspector.narrow ? at.y : at.x) - 5) / (inspector.axis - 10)));
                    }
                }
                Keys.onPressed: event => {
                    const direction = event.key === (inspector.narrow ? Qt.Key_Up : Qt.Key_Left) ? -1 : event.key === (inspector.narrow ? Qt.Key_Down : Qt.Key_Right) ? 1 : 0;
                    if (direction) {
                        inspector.split = (inspector.extent + 20 * direction) / (inspector.axis - 10);
                        event.accepted = true;
                    }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: inspector.narrow ? 64 : 4
                    height: inspector.narrow ? 4 : 64
                    radius: 2
                    color: divider.containsMouse || divider.activeFocus ? inspector.accent : "#57718c"
                }
            }
            Rectangle {
                x: inspector.full || inspector.narrow ? 0 : inspector.planeWidth + 10
                y: inspector.full || !inspector.narrow ? 0 : inspector.extent + (inspector.explorer ? 10 : 8)
                width: inspector.explorer ? panes.width - x : inspector.planeWidth
                height: inspector.explorer ? panes.height - y : inspector.planeHeight + 38
                color: "#162233"
                clip: true
                Loader {
                    id: producerBar
                    width: parent.width
                    height: active ? 52 : 0
                    active: inspector.producers && inspector.visible
                    sourceComponent: PngProducers {
                        controller: inspector.controller
                        stage: inspector.stage
                        onFocused: at => inspector.revealByte = at
                    }
                }
                Loader {
                    id: stageLoader
                    objectName: "pngStageLoader"
                    clip: true
                    anchors.fill: parent
                    anchors.topMargin: producerBar.height
                    active: inspector.visible
                    sourceComponent: {
                        if (inspector.stage === 1)
                            return heatStage;
                        if (!inspector.p.pinned || inspector.p.error || (inspector.p.blockOnly && inspector.stage < 4) || (inspector.p.markerOnly && inspector.stage === 0))
                            return prompt;
                        return [pixelStage, heatStage, rowStage, lzStage, codeStage, fileStage][inspector.stage];
                    }
                }
            }
        }
        Item {
            id: summaryPane
            visible: inspector.showSummary
            Layout.preferredHeight: 66
            Layout.fillWidth: true
            Loader {
                anchors.fill: parent
                active: inspector.stage === 1 && inspector.sample && inspector.visible
                sourceComponent: filterStage
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                spacing: 4
                visible: inspector.stage !== 1 || !inspector.sample
                Caption {
                    objectName: inspector.p.markerOnly && inspector.stage <= 1 ? "pngMarkerSummary" : "pngSummary"
                    width: parent.width
                    color: inspector.accent
                    font.bold: true
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: inspector.summary()
                }
                Caption {
                    width: parent.width
                    maximumLineCount: 1
                    elide: Text.ElideRight
                    text: inspector.candidate ? inspector.info.comparison || "" : inspector.info.distribution || ""
                }
            }
        }
        RowLayout {
            id: detailsBar
            Layout.fillWidth: true
            Action {
                id: details
                objectName: "pngDetails"
                checkable: true
                text: (checked ? "▾" : "▸") + " Technical details"
            }
            Caption {
                objectName: "pngDependency"
                Layout.fillWidth: true
                maximumLineCount: 1
                elide: Text.ElideRight
                text: inspector.controller.resolving ? "Resolving selection…" : inspector.controller.hoverText || inspector.explanation()
            }
            Action {
                objectName: "pngReturn"
                text: inspector.breadcrumb ? "↩ Pixel (" + inspector.breadcrumb.x + ", " + inspector.breadcrumb.y + ")" : "↩ Pixel"
                enabled: inspector.stage !== 0 || !!inspector.breadcrumb
                onClicked: inspector.back()
            }
        }
        Loader {
            id: detailsPane
            Layout.fillWidth: true
            Layout.preferredHeight: active ? Math.min(196, inspector.height * (inspector.narrow ? 0.16 : 0.26), inspector.explorer ? Math.max(48, inspector.spareHeight) : 196) : 0
            active: details.checked
            sourceComponent: PngDetails {
                controller: inspector.controller
                stage: inspector.stage
                alphabet: inspector.alphabet
            }
        }
        RowLayout {
            id: playbackBar
            Action {
                text: "Back"
                enabled: inspector.frame > 0
                onClicked: {
                    play.stop();
                    inspector.advance(inspector.frame - 1);
                }
            }
            Action {
                text: play.running ? "Pause" : "Play"
                objectName: "pngPlay"
                onClicked: {
                    if (play.running)
                        play.stop();
                    else {
                        if (inspector.frame === timeline.to || !inspector.p.pinned)
                            inspector.advance(0);
                        play.start();
                    }
                }
            }
            Action {
                text: "Step"
                enabled: inspector.frame < timeline.to
                onClicked: {
                    play.stop();
                    inspector.advance(inspector.frame + 1);
                }
            }
            ComboBox {
                id: unit
                objectName: "pngUnit"
                implicitHeight: 32
                implicitWidth: 126
                model: ["This pixel", "Pixel", "Row", "Token", "Block"]
                onActivated: {
                    play.stop();
                    inspector.advance(0);
                }
            }
            Slider {
                id: timeline
                objectName: "pngTimeline"
                Layout.fillWidth: true
                from: 0
                to: Math.max(0, ([6, inspector.info.width * inspector.info.height, inspector.info.rows, inspector.info.tokens, inspector.info.blocks][unit.currentIndex] || 1) - 1)
                stepSize: 1
                snapMode: Slider.SnapAlways
                value: Math.min(to, inspector.frame)
                onMoved: {
                    play.stop();
                    inspector.advance(Math.round(value));
                }
            }
            Caption {
                text: (inspector.frame + 1) + " / " + (timeline.to + 1)
                Layout.maximumWidth: inspector.narrow ? 110 : 200
            }
            ComboBox {
                id: speed
                implicitWidth: 90
                implicitHeight: 32
                model: ["½×", "1×", "2×", "4×"]
                currentIndex: 1
            }
        }
        Caption {
            id: footer
            Layout.fillWidth: true
            visible: inspector.showSummary
            text: (unit.currentIndex === 0 ? inspector.candidate ? "Pixel → IDAT" : "IDAT → Pixel" : unit.currentText + " → next") + "     " + (inspector.info.stats || "")
            font.pixelSize: inspector.narrow ? 12 : 13
        }
    }
    function summary(): string {
        if (p.error)
            return p.error;
        if (!p.pinned)
            return "Click the image to pin a sample · drag to select up to 64 × 64 pixels";
        if (p.blockOnly)
            return p.operation;
        if (p.markerOnly && stage <= 1)
            return p.rowDescription;
        if (stage === 0)
            return "Stored " + p.stored + "   ·   Display RGBA #" + p.rgba + (p.colors ? "   ·   " + p.colors : "");
        if (stage === 2)
            return "Inflated @ " + p.at + "   ·   " + (p.packed || p.rowDescription || (p.combined ? p.stored : p.pixel)) + "   ·   " + p.intervals;
        if (stage === 3)
            return p.operation + "   ·   " + (p.copy || "");
        if (stage === 4)
            return p.blockType + "   ·   " + (p.path || p.operation);
        return p.logical || "Mapping unavailable";
    }
    function explanation(): string {
        if (!p.pinned)
            return "Wheel to zoom · Shift-drag to pan · arrows move one pixel";
        if (p.blockOnly)
            return "This block has no output instruction or pixel.";
        if (stage === 1 && estimate.checked)
            return "Σ |signed| · " + p.scores + "   ·   Estimate only";
        if (p.markerOnly && stage < 2)
            return "The filter applies to this pass row. A marker has no sample or color.";
        if (stage === 1 && p.combined)
            return unsignedBytes ? "Residual bytes · 0–255" : "Signed residual + 128 · zero is mid-gray";
        if (stage === 1 && unsignedBytes)
            return p.prediction + " + " + p.residual + " mod 256 = " + p.result + " · residual 0x" + p.pixelBytes.find(b => b.at === p.at).hex;
        if (stage === 1)
            return "Predict " + p.prediction + " · residual " + (p.signedByte > 0 ? "+" : "") + p.signedByte + " · " + p.formula;
        if (stage === 3 && p.copyMarker)
            return "Copy source · filter marker @ " + (p.at - p.distance) + " → " + p.at;
        return ["Select a neighbor to move the center.", "", "Solid · selected bytes    Outline · same instruction", "Green · pixels produced by this instruction", "Highlighted path · selected instruction", "Open a fragment to reveal its file bits."][stage];
    }
    Component {
        id: prompt
        Caption {
            padding: 18
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            font.pixelSize: 16
            text: inspector.p.error || (inspector.p.markerOnly ? inspector.p.rowDescription : inspector.p.blockOnly ? "This block has no output." : "Click the image to inspect a pixel.")
        }
    }
    Component {
        id: pixelStage
        PngPixel {
            controller: inspector.controller
        }
    }
    Component {
        id: heatStage
        Item {
            Plane {
                heat: true
            }
            RowLayout {
                width: parent.width
                height: 36
                y: inspector.planeHeight
                PngChannels {
                    controller: inspector.controller
                    combinedLabel: inspector.info.channels?.length >= 3 ? "RGB" : "All"
                    byteSelector: true
                }
                Caption {
                    Layout.fillWidth: true
                    font.pixelSize: 12
                    text: inspector.unsignedBytes ? "Raw · 0–255" : inspector.p.combined ? "Zero = 128" : "− blue / + amber"
                    maximumLineCount: 1
                    elide: Text.ElideRight
                }
                Action {
                    objectName: "pngUnsigned"
                    text: "Unsigned"
                    checkable: true
                    checked: inspector.unsignedBytes
                    onToggled: inspector.unsignedBytes = checked
                }
            }
        }
    }
    Component {
        id: rowStage
        PngRows {
            controller: inspector.controller
            onBrowsing: play.stop()
        }
    }
    Component {
        id: lzStage
        PngLz {
            controller: inspector.controller
            interval: play.interval
            playing: play.running
            onBrowsing: play.stop()
        }
    }
    Component {
        id: codeStage
        PngTree {
            workspace: inspector.workspace
            onResizeWorkspace: mode => inspector.workspace = mode
            controller: inspector.controller
            interval: play.interval
            playing: play.running
            onBrowsing: play.stop()
            onAlphabetChanged: inspector.alphabet = alphabet
            Component.onCompleted: inspector.alphabet = alphabet
        }
    }
    Component {
        id: fileStage
        PngBits {
            controller: inspector.controller
            onOpenFile: (offset, groupIndex) => inspector.openFile(offset, groupIndex)
            onBrowsing: play.stop()
        }
    }
    ProgressBar {
        anchors.top: parent.top
        width: parent.width
        indeterminate: true
        visible: inspector.controller.resolving
    }
    Timer {
        id: play
        objectName: "pngPlayback"
        interval: [1200, 600, 300, 150][speed.currentIndex]
        repeat: true
        onTriggered: {
            if (inspector.controller.resolving)
                return;
            if (inspector.frame >= timeline.to)
                stop();
            else
                inspector.advance(inspector.frame + 1);
        }
    }
    function advance(i: int) {
        advancing = true;
        frame = i;
        if (unit.currentIndex === 0) {
            if (!p.pinned || p.blockOnly)
                selectArea(cursor.x, cursor.y, cursor.gw, cursor.gh);
            stage = candidate ? i : 5 - i;
        } else if (unit.currentIndex === 1) {
            controller.locate(7, i);
        } else {
            controller.locate(unit.currentIndex - 1, unit.currentIndex === 2 ? i : i + 1);
        }
        advancing = false;
    }
    Component {
        id: filterStage
        RowLayout {
            RowLayout {
                visible: !!inspector.p.combined
                spacing: 5
                Column {
                    Repeater {
                        model: ["Predictor", "Residual", "Result"]
                        delegate: Caption {
                            required property string modelData
                            text: modelData
                            height: 20
                        }
                    }
                }
                Repeater {
                    model: inspector.p.pixelBytes?.filter(b => b.byte === inspector.p.byte) || []
                    delegate: Action {
                        id: prediction
                        required property var modelData
                        readonly property int value: inspector.unsignedBytes ? modelData.residual : modelData.signedByte
                        objectName: "pngPredictor" + modelData.channel
                        Layout.preferredHeight: 64
                        Layout.preferredWidth: 86
                        leftPadding: 2
                        rightPadding: 2
                        contentItem: Caption {
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: "#e5f1ff"
                            text: prediction.modelData.name + "   " + prediction.modelData.prediction + "\n" + (!inspector.unsignedBytes && prediction.value > 0 ? "+" : "") + prediction.value + "\n" + prediction.modelData.result
                        }
                        onClicked: inspector.controller.refine(modelData.channel, modelData.byte)
                    }
                }
            }
            GridLayout {
                visible: !inspector.p.combined
                columns: 2
                Repeater {
                    model: ["Upper left", "Above", "Left", "Result"]
                    delegate: Action {
                        id: neighbor
                        required property string modelData
                        required property int index
                        readonly property int xByte: Math.max(1, 8 / inspector.info.depth)
                        readonly property int dx: index % 2 === 0 ? xByte * inspector.p.dx : 0
                        readonly property int dy: index < 2 ? inspector.p.dy : 0
                        text: modelData + "  " + ([inspector.p.corner, inspector.p.above, inspector.p.left, inspector.p.result][index] ?? "")
                        enabled: index !== 3 && !inspector.controller.resolving && inspector.p.x >= dx && inspector.p.y >= dy && !inspector.p.markerOnly
                        onClicked: {
                            inspector.controller.followPixel(inspector.p.x - dx, inspector.p.y - dy);
                        }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: inspector.p.combined ? (inspector.p.filterName || "") + " · Select a channel for inputs" : (inspector.p.filterName || "") + " · " + (["predict zero", "use left", "use above", "floor((left + above) / 2)", "p = left + above − corner = " + (inspector.p.left + inspector.p.above - inspector.p.corner) + ". Nearest wins. Ties prefer left, above, then corner."][inspector.p.filter] || "")
                }
                Action {
                    objectName: "pngFilterByte"
                    text: "Filter byte @ " + (inspector.p.marker ?? "")
                    onClicked: inspector.jump(4, inspector.p.marker)
                }
            }
        }
    }
}

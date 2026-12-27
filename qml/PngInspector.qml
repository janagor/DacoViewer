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
    readonly property bool qoi: !!info.qoi
    readonly property int stageCount: qoi ? 5 : 6
    property int returnStage: 0
    readonly property bool sample: !!p.pinned && !p.markerOnly && !p.blockOnly && !p.error
    readonly property bool explorer: !qoi && stage === 4 && !!p.pinned && !p.error
    property int workspace: 0
    property real split: narrow ? 0.32 : 0.5
    readonly property bool full: explorer && workspace === 2
    readonly property bool compact: explorer && workspace === 1
    // Leave room for the four tree control rows and a usable graph. In
    // stacked mode the image and divider must fit above them as well.
    readonly property bool producers: !qoi && sample && stage >= 3
    readonly property int treeHeight: producers ? 258 : 210
    readonly property bool shortImage: producers && explorer && narrow && details.checked
    readonly property int minPanes: explorer ? treeHeight + (narrow && !full ? (shortImage ? 46 : 94) : 0) : 120
    readonly property real spareHeight: height - minPanes - toolbar.implicitHeight - stageBar.implicitHeight - detailsBar.implicitHeight - playbackBar.implicitHeight - 5 * column.spacing
    readonly property bool showSummary: qoi ? !narrow || stage === 0 && !details.checked : !explorer ? !(narrow && details.checked && stage >= 2) : (!full && spareHeight >= detailsPane.Layout.preferredHeight + summaryPane.Layout.preferredHeight + footer.implicitHeight + 2 * column.spacing)
    readonly property int axis: narrow ? panes.height : panes.width
    readonly property int extent: {
        const normal = Math.floor((axis - (narrow ? 8 : 10)) / 2);
        if (qoi) {
            const minimum = narrow ? 88 : 295;
            return Math.max(minimum, Math.min(axis - (narrow ? 115 : 424), Math.floor((axis - 10) * split)));
        }
        if (!explorer)
            return normal;
        if (compact)
            return narrow ? Math.min(shortImage ? 36 : 78, normal) : 222;
        return Math.max(narrow ? (shortImage ? 36 : 84) : 230, Math.min(axis - (narrow ? treeHeight + 10 : 538), Math.floor((axis - 10) * split)));
    }
    readonly property int planeHeight: Math.max(1, (narrow ? extent : panes.height) - (shortImage ? 0 : 38))
    property int alphabet: 1
    // The same mapping converts either way between stage and visible step.
    function reverseIfDecoding(index: int): int {
        return candidate ? index : stageCount - 1 - index;
    }
    readonly property int stepIndex: reverseIfDecoding(stage)
    readonly property var qoiStages: ["Pixel", "Color cache", candidate ? "Prediction" : "Reconstruction", "Opcode", "Bitstream"]
    readonly property var stages: qoi ? qoiStages : candidate ? ["Pixel", "Filtering", "Scanline bytes", "LZ77 matching", "Huffman encoding", "IDAT"] : ["Pixel", "Unfiltering", "Scanline bytes", "LZ77 expansion", "Huffman decoding", "IDAT"]
    readonly property var shortStages: qoi ? ["Pixel", "Cache", candidate ? "Predict" : "Rebuild", "Opcode", "Bits"] : ["Pixel", candidate ? "Filter" : "Unfilter", "Rows", "LZ77", "Huffman", "IDAT"]
    readonly property var info: controller.imageInfo
    readonly property var p: controller.point
    readonly property bool narrow: width < 1000
    readonly property color accent: "#76e5c4"
    readonly property color muted: "#a8bed6"
    readonly property var filters: ["None", "Sub", "Up", "Average", "Paeth"]
    readonly property bool candidate: info.filter >= 0
    readonly property bool encodingRequested: controller.busy ? info.pendingFilter >= 0 : candidate
    property int stage: stageCount - 1
    property bool unsignedBytes: false
    property bool overlay: false
    property real scaleFactor: 0
    property real cx: info.width / 2
    property real cy: info.height / 2
    readonly property var breadcrumb: controller.breadcrumb.x === undefined ? null : controller.breadcrumb
    property bool advancing: false
    property bool awaitingPoint: false
    readonly property bool relativeReady: unit.currentIndex === 0 || !controller.selectionPending
    property real revealByte: -1
    property real phase: 1
    NumberAnimation on phase {
        id: flow
        running: false
        from: 0
        to: 1
        duration: play.interval * 0.8
    }
    onFrameChanged: if (play.running && unit.currentIndex === 0 && !awaitingPoint)
        flow.restart()
    readonly property var cursor: controller.sampleCursor
    property int position: 0
    readonly property int frame: unit.currentIndex === 0 ? stepIndex : position
    readonly property int planeWidth: narrow ? panes.width - (shortImage ? imageTools.implicitWidth + 6 : 0) : extent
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
    onExplorerChanged: if (!explorer && !controller.busy)
        workspace = 0
    onStageChanged: {
        if (stage !== 2)
            controller.rowWindow(-1);
        if (stage !== 1)
            estimate.checked = false;
        if (stage !== 4)
            workspace = 0;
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
        if (controller.busy)
            return;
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
        const b = breadcrumb;
        stage = qoi && b ? returnStage : 0;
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
        enabled: inspector.visible && !inspector.controller.busy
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
            const requested = inspector.awaitingPoint;
            inspector.awaitingPoint = false;
            if (!inspector.p.pinned || inspector.p.error) {
                if (requested)
                    play.stop();
                return;
            }
            const p = inspector.p;
            if (p.blockOnly && unit.currentIndex !== 0 && unit.currentIndex !== 4)
                return;
            if (unit.currentIndex === 1 && !p.markerOnly)
                inspector.position = p.sequence;
            if (unit.currentIndex === 2)
                inspector.position = inspector.qoi ? p.token : p.row;
            if (unit.currentIndex === 3)
                inspector.position = Math.max(0, p.token - 1);
            if (unit.currentIndex === 4)
                inspector.position = Math.max(0, p.block - 1);
            // Give the accepted point a full interval, however long its
            // lookup took. Viewport refreshes leave playback untouched.
            if (requested && play.running)
                play.restart();
            else if (inspector.qoi && requested)
                flow.restart();
        }
        function onChanged() {
            if (inspector.controller.busy) {
                play.stop();
                estimate.checked = false;
                inspector.position = 0;
            }
        }
        function onRememberStage() {
            inspector.returnStage = inspector.stage;
        }
        function onPinned() {
            inspector.revealByte = -1;
            if (!inspector.advancing) {
                inspector.awaitingPoint = inspector.qoi && !inspector.controller.busy;
                play.stop();
            }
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
                    predictors: !inspector.qoi && inspector.stage === 1,
                    linked: !inspector.qoi && inspector.stage === 3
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
                if (inspector.qoi)
                    play.stop();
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
                if (inspector.qoi)
                    play.stop();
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
                objectName: "pngDecompression"
                text: "Decompression"
                highlighted: !inspector.encodingRequested
                onClicked: inspector.controller.pngRun(-1)
            }
            Action {
                objectName: "pngCompression"
                text: "Compression"
                enabled: !inspector.controller.browser
                highlighted: inspector.encodingRequested
                onClicked: if (!highlighted)
                    inspector.controller.pngRun(inspector.qoi ? 0 : policy.currentIndex)
            }
            Caption {
                visible: policy.visible && !inspector.narrow
                text: "Filter"
            }
            ComboBox {
                id: policy
                objectName: "pngPolicy"
                // A failed attempt restores the original. Keep another filter within reach.
                visible: !inspector.qoi && (inspector.encodingRequested || !!inspector.info.failure)
                enabled: !inspector.controller.busy
                model: inspector.filters
                currentIndex: 4
                implicitWidth: 105
                implicitHeight: 32
                font.pixelSize: 13
            }
            Action {
                objectName: "pngEncode"
                visible: policy.visible
                enabled: !inspector.controller.busy
                text: "Encode"
                onClicked: inspector.controller.pngRun(policy.currentIndex)
            }
            Caption {
                objectName: "pngRunStatus"
                Layout.fillWidth: true
                maximumLineCount: 2
                elide: Text.ElideRight
                font.pixelSize: inspector.narrow ? 12 : 13
                color: inspector.info.failure ? "#ffac91" : inspector.accent
                text: {
                    if (inspector.controller.busy)
                        return inspector.qoi ? inspector.controller.summary : inspector.encodingRequested ? "Verifying " + inspector.filters[inspector.info.pendingFilter] : "Restoring…";
                    if (inspector.info.failure)
                        return inspector.info.failure;
                    if (inspector.qoi)
                        return inspector.candidate ? "Verified QOI candidate · round trip matched" : inspector.controller.browser ? "Original QOI · Encoding requires desktop" : "Original QOI · No checksum";
                    if (!inspector.candidate)
                        return inspector.controller.browser ? "Original PNG · Encoding requires desktop" : "Original PNG";
                    return "Active " + inspector.filters[inspector.info.filter] + (policy.currentIndex !== inspector.info.filter ? " · Pending " + policy.currentText : " · Verified");
                }
            }
            Action {
                id: estimate
                visible: !inspector.qoi
                enabled: !inspector.controller.busy
                checkable: true
                objectName: "pngAdaptive"
                text: "Adaptive estimate"
                onClicked: {
                    play.stop();
                    inspector.stage = 1;
                }
            }
        }
        GridLayout {
            id: stageBar
            Layout.fillWidth: true
            columns: inspector.stageCount
            enabled: !inspector.controller.busy
            columnSpacing: 4
            rowSpacing: 2
            Repeater {
                model: inspector.stageCount
                delegate: Action {
                    id: stageButton
                    required property int index
                    readonly property int operation: inspector.reverseIfDecoding(index)
                    readonly property bool completed: index < inspector.stepIndex
                    readonly property string name: inspector.stages[operation]
                    Layout.fillWidth: true
                    Layout.preferredWidth: 140
                    objectName: "pngStage" + index
                    highlighted: inspector.stepIndex === index
                    Accessible.name: (index + 1) + " " + name + (completed ? " completed" : highlighted ? " current" : " upcoming")
                    ToolTip.delay: 650
                    ToolTip.visible: hovered
                    ToolTip.text: Accessible.name
                    text: (completed ? "✓ " : highlighted ? "▶ " : "") + (index + 1) + " " + (inspector.width < 1190 ? inspector.shortStages[operation] : name) + (index < inspector.stageCount - 1 ? " →" : "")
                    leftPadding: 1
                    rightPadding: 1
                    font.pixelSize: inspector.narrow ? 12 : 13
                    font.bold: highlighted
                    onClicked: {
                        play.stop();
                        inspector.stage = operation;
                        if (inspector.qoi && !inspector.controller.selectionPending)
                            flow.restart();
                        inspector.forceActiveFocus();
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 3
                        color: inspector.accent
                        opacity: stageButton.highlighted ? 1 : 0.4
                        visible: stageButton.highlighted || stageButton.completed
                    }
                }
            }
        }
        Item {
            id: panes
            enabled: !inspector.controller.busy
            // Extent and split always measure the image share, even when
            // the image is second. Keep heatmap and raster sizes identical.
            readonly property int gap: inspector.explorer || inspector.qoi ? 10 : 8
            readonly property int visual: inspector.full ? inspector.axis : inspector.axis - gap - inspector.extent
            readonly property int imageStart: inspector.candidate ? 0 : visual + gap
            readonly property int stageStart: inspector.full || !inspector.candidate ? 0 : inspector.extent + gap
            readonly property int handle: inspector.candidate ? inspector.extent : visual
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: inspector.minPanes
            Layout.preferredHeight: 400
            Plane {
                id: imagePlane
                x: inspector.narrow ? 0 : panes.imageStart
                y: inspector.narrow ? panes.imageStart : 0
                visible: !inspector.full
                heat: false
            }
            RowLayout {
                id: imageTools
                visible: !inspector.full
                // In the short stacked layout keep controls beside the image.
                x: inspector.shortImage ? inspector.planeWidth + 6 : imagePlane.x
                y: imagePlane.y + (inspector.shortImage ? (inspector.planeHeight - height) / 2 : inspector.planeHeight + 3)
                width: inspector.shortImage ? implicitWidth : inspector.planeWidth
                height: 32
                Caption {
                    text: inspector.candidate ? "Source image" : "Reconstructed image"
                    visible: !inspector.shortImage && inspector.planeWidth >= 510
                    font.bold: true
                }
                Image {
                    visible: !inspector.shortImage && inspector.planeWidth >= 380
                    Layout.preferredWidth: 56
                    Layout.preferredHeight: 32
                    source: inspector.controller.thumbnail
                    smooth: false
                    fillMode: Image.PreserveAspectFit
                    MouseArea {
                        anchors.fill: parent
                        onPressed: event => {
                            if (inspector.qoi)
                                play.stop();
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
                    visible: !inspector.shortImage
                    text: inspector.planeWidth < 510 ? (inspector.candidate ? "Source" : "Result") : inspector.p.markerOnly ? "Scanline " + inspector.p.row : inspector.sample ? "(" + inspector.p.x + ", " + inspector.p.y + ")" : ""
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
                Action {
                    objectName: "pngImageFit"
                    text: "Fit"
                    onClicked: {
                        if (inspector.qoi)
                            play.stop();
                        inspector.scaleFactor = 0;
                    }
                }
                Action {
                    objectName: "pngImageActual"
                    text: "1:1"
                    onClicked: {
                        if (inspector.qoi)
                            play.stop();
                        inspector.scaleFactor = 1;
                    }
                }
                Action {
                    objectName: "pngImageZoomOut"
                    text: "−"
                    onClicked: {
                        if (inspector.qoi)
                            play.stop();
                        inspector.scaleFactor = Math.max(Math.min(1, inspector.fit), inspector.zoom / 2);
                    }
                }
                Action {
                    objectName: "pngImageZoomIn"
                    text: "+"
                    onClicked: {
                        if (inspector.qoi)
                            play.stop();
                        if (inspector.p.pinned && !inspector.p.blockOnly)
                            inspector.center(inspector.cursor.x, inspector.cursor.y);
                        inspector.scaleFactor = Math.min(Math.max(128, inspector.fit * 8), inspector.zoom * 2);
                    }
                }
                Action {
                    visible: inspector.info.adam === true
                    objectName: "pngImageAdam7"
                    text: "Adam7"
                    checkable: true
                    onToggled: inspector.overlay = checked
                }
            }
            MouseArea {
                id: divider
                objectName: "pngDivider"
                visible: (inspector.explorer || inspector.qoi) && !inspector.workspace
                x: inspector.narrow ? 0 : panes.handle
                y: inspector.narrow ? panes.handle : 0
                width: inspector.narrow ? panes.width : 10
                height: inspector.narrow ? 10 : panes.height
                cursorShape: inspector.narrow ? Qt.SplitVCursor : Qt.SplitHCursor
                hoverEnabled: true
                activeFocusOnTab: true
                onPositionChanged: event => {
                    if (pressed) {
                        if (inspector.qoi)
                            play.stop();
                        const at = mapToItem(panes, event.x, event.y);
                        const share = ((inspector.narrow ? at.y : at.x) - 5) / (inspector.axis - 10);
                        inspector.split = Math.max(0, Math.min(1, inspector.candidate ? share : 1 - share));
                    }
                }
                Keys.onPressed: event => {
                    const direction = event.key === (inspector.narrow ? Qt.Key_Up : Qt.Key_Left) ? -1 : event.key === (inspector.narrow ? Qt.Key_Down : Qt.Key_Right) ? 1 : 0;
                    if (direction) {
                        inspector.split = (inspector.extent + (inspector.candidate ? 20 : -20) * direction) / (inspector.axis - 10);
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
                objectName: "pngVisualization"
                x: inspector.narrow ? 0 : panes.stageStart
                y: inspector.narrow ? panes.stageStart : 0
                width: inspector.narrow ? panes.width : panes.visual
                height: inspector.narrow ? panes.visual : panes.height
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
                    active: inspector.visible && !inspector.controller.busy
                    sourceComponent: {
                        if (inspector.qoi)
                            return !inspector.sample ? prompt : inspector.stage === 0 ? pixelStage : qoiStage;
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
                active: !inspector.qoi && inspector.stage === 1 && inspector.sample && inspector.visible
                sourceComponent: filterStage
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                spacing: 4
                visible: inspector.qoi || inspector.stage !== 1 || !inspector.sample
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
                    text: inspector.qoi ? inspector.info.distribution || "" : inspector.candidate ? inspector.info.comparison || "" : inspector.info.distribution || ""
                }
            }
        }
        RowLayout {
            id: detailsBar
            enabled: !inspector.controller.busy
            Layout.fillWidth: true
            Action {
                objectName: "qoiFollow"
                visible: inspector.qoi
                enabled: inspector.sample && inspector.p.source >= 0 && !inspector.controller.selectionPending
                text: "Follow source"
                onClicked: inspector.follow(inspector.p.source)
            }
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
                text: inspector.qoi && !inspector.breadcrumb ? "Return to pixel" : inspector.breadcrumb ? "↩ Pixel (" + inspector.breadcrumb.x + ", " + inspector.breadcrumb.y + ")" : "↩ Pixel"
                enabled: inspector.stage !== 0 || !!inspector.breadcrumb
                onClicked: inspector.back()
            }
        }
        Loader {
            id: detailsPane
            Layout.fillWidth: true
            Layout.preferredHeight: active ? Math.min(196, inspector.height * (inspector.narrow ? 0.16 : 0.26), inspector.explorer ? Math.max(48, inspector.spareHeight) : 196) : 0
            active: details.checked && !inspector.controller.busy
            sourceComponent: inspector.qoi ? qoiDetails : pngDetails
        }
        Component {
            id: qoiDetails
            Flickable {
                contentHeight: report.implicitHeight
                clip: true
                ScrollBar.vertical: ScrollBar {}
                Caption {
                    id: report
                    width: parent.width - 18
                    objectName: "qoiReport"
                    text: [(inspector.info.coverage || ""), inspector.info.stats, inspector.info.comparison, inspector.sample ? inspector.p.geometry + " · replay from packet " + inspector.p.replayFrom : "", inspector.sample ? inspector.p.operation + " · " + inspector.p.calculation : ""].join("\n")
                }
            }
        }
        Component {
            id: pngDetails
            PngDetails {
                controller: inspector.controller
                stage: inspector.stage
                alphabet: inspector.alphabet
            }
        }
        RowLayout {
            id: playbackBar
            enabled: !inspector.controller.busy
            Action {
                objectName: "pngBack"
                text: "Back"
                enabled: inspector.relativeReady && inspector.frame > 0
                onClicked: {
                    play.stop();
                    inspector.advance(inspector.frame - 1);
                }
            }
            Action {
                text: play.running ? "Pause" : "Play"
                objectName: "pngPlay"
                enabled: play.running || inspector.relativeReady
                onClicked: {
                    if (play.running)
                        play.stop();
                    else {
                        if (inspector.frame === timeline.to || (!inspector.p.pinned && !inspector.controller.selectionPending))
                            inspector.advance(0);
                        // Play may have just pinned the first sample, or the
                        // user's selection may still be in flight.
                        inspector.awaitingPoint = inspector.controller.selectionPending;
                        play.start();
                    }
                }
            }
            Action {
                objectName: "pngStep"
                text: "Step"
                enabled: inspector.relativeReady && inspector.frame < timeline.to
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
                model: inspector.qoi ? ["This pixel", "Pixel", "Opcode"] : ["This pixel", "Pixel", "Row", "Token", "Block"]
                onActivated: {
                    play.stop();
                    if (inspector.qoi)
                        inspector.position = currentIndex === 1 ? inspector.p.sequence || 0 : inspector.p.token || 0;
                    else
                        inspector.advance(0);
                }
            }
            Slider {
                id: timeline
                objectName: "pngTimeline"
                Layout.fillWidth: true
                from: 0
                to: Math.max(0, ([inspector.stageCount, inspector.info.width * inspector.info.height, inspector.qoi ? inspector.info.tokens : inspector.info.rows, inspector.info.tokens, inspector.info.blocks][unit.currentIndex] || 1) - 1)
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
                objectName: "pngSpeed"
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
            text: (inspector.stepIndex + 1) + "/" + inspector.stageCount + "  " + inspector.stages[inspector.stage] + "   ·   " + (inspector.info.stats || "")
            font.pixelSize: inspector.narrow ? 12 : 13
        }
    }
    function summary(): string {
        if (p.error)
            return p.error;
        if (!p.pinned)
            return "Click the image to pin a sample · drag to select up to 64 × 64 pixels";
        if (qoi)
            return p.pixel + "   ·   " + p.operation + "\n" + p.geometry;
        if (p.blockOnly)
            return p.operation;
        if (p.markerOnly && stage <= 1)
            return p.rowDescription;
        if (stage === 0)
            return (candidate ? "Encoder input · " + p.stored : "Stored " + p.stored + " → Display RGBA #" + p.rgba) + (p.colors ? "   ·   " + p.colors : "");
        if (stage === 2)
            return (candidate ? "Assemble @ " : "Split inflated stream @ ") + p.at + "   ·   " + (p.packed || p.rowDescription || (p.combined ? p.stored : p.pixel)) + "   ·   " + p.intervals;
        if (stage === 3)
            return p.operation + "   ·   " + (p.copy || "");
        if (stage === 4)
            return (p.blockType || "Block unavailable") + "   ·   " + (p.path || p.operation);
        return p.logical ? (candidate ? "Write candidate · " : "Read original · ") + p.logical : "Mapping unavailable";
    }
    function explanation(): string {
        if (!p.pinned)
            return "Wheel to zoom · Shift-drag to pan · arrows move one pixel";
        if (qoi)
            return p.dependency + "  ·  " + p.operation;
        if (p.blockOnly)
            return "This block has no output instruction or pixel.";
        if (stage === 1 && estimate.checked)
            return "Σ |signed| · " + p.scores + "   ·   Estimate only";
        if (p.markerOnly && stage < 2)
            return "The filter applies to this pass row. A marker has no sample or color.";
        if (stage === 1 && p.combined)
            return "Select a channel for predictor inputs.";
        if (stage === 1 && candidate && phase < 0.67)
            return "Subtract the predictor from the source byte.";
        if (stage === 1)
            return (unsignedBytes ? "Residual " + p.residual : "Signed residual " + p.signedByte) + (p.filter === 4 ? " · Nearest wins. Ties prefer left, above, then corner." : "");
        if (stage === 3 && p.copyMarker)
            return (candidate ? "Match with " : "Copy source · ") + "filter marker @ " + (p.at - p.distance) + " → " + p.at;
        if (stage === 3)
            return candidate ? "Green · bytes represented by the recorded instruction" : "Green · pixels produced by this instruction";
        if (stage === 4)
            return !p.literalCode ? p.operation : candidate ? "Symbol → assigned code in transmission order" : "Follow bits from root to symbol";
        if (stage === 5)
            return candidate ? "Encoded bits → candidate IDAT chunks" : "IDAT chunks → logical zlib stream";
        return stage === 2 ? "Solid · selected bytes    Outline · same instruction" : "Select a neighbor to move the center.";
    }
    function follow(n: int) {
        play.stop();
        if (n >= 0)
            controller.followPixel(n % info.width, Math.floor(n / info.width));
    }
    Component {
        id: qoiStage
        QoiStage {
            controller: inspector.controller
            stage: inspector.stage
            phase: inspector.phase
            onOpenFile: (offset, bit) => inspector.openFile(offset, bit)
            onFollow: n => inspector.follow(n)
            onBrowsing: play.stop()
        }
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
            phase: inspector.phase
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
            phase: inspector.phase
            controller: inspector.controller
            onBrowsing: play.stop()
        }
    }
    Component {
        id: lzStage
        PngLz {
            phase: inspector.phase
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
            playing: play.running && !inspector.awaitingPoint
            onBrowsing: play.stop()
            onAlphabetChanged: inspector.alphabet = alphabet
            Component.onCompleted: inspector.alphabet = alphabet
        }
    }
    Component {
        id: fileStage
        PngBits {
            phase: inspector.phase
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
        onRunningChanged: {
            if (running && !inspector.awaitingPoint)
                flow.restart();
            else {
                flow.stop();
                inspector.phase = 1;
            }
        }
        objectName: "pngPlayback"
        interval: [1200, 600, 300, 150][speed.currentIndex]
        repeat: true
        onTriggered: {
            if (inspector.awaitingPoint || inspector.controller.resolving)
                return;
            if (inspector.frame >= timeline.to)
                stop();
            else
                inspector.advance(inspector.frame + 1);
        }
    }
    function advance(i: int) {
        advancing = true;
        awaitingPoint = unit.currentIndex !== 0;
        if (unit.currentIndex === 0) {
            if (!controller.selectionPending && (!p.pinned || p.blockOnly))
                selectArea(cursor.x, cursor.y, cursor.gw, cursor.gh);
            awaitingPoint = controller.selectionPending;
            stage = reverseIfDecoding(i);
            if (qoi && !awaitingPoint)
                flow.restart();
        } else if (unit.currentIndex === 1) {
            controller.locate(7, i);
        } else if (qoi) {
            controller.locate(2, i);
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
                        model: inspector.candidate ? ["Source", "− Predictor", "Residual"] : ["Predictor", "+ Residual", "Result"]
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
                            text: {
                                const b = prediction.modelData;
                                const residual = (!inspector.unsignedBytes && prediction.value > 0 ? "+" : "") + prediction.value;
                                const terms = inspector.candidate ? [b.result, b.prediction, residual] : [b.prediction, residual, b.result];
                                return b.name + "   " + terms[0] + "\n" + (inspector.phase >= 0.33 ? terms[1] : "") + "\n" + (inspector.phase >= 0.67 ? terms[2] : "");
                            }
                        }
                        onClicked: inspector.controller.refine(modelData.channel, modelData.byte)
                    }
                }
            }
            GridLayout {
                visible: !inspector.p.combined
                columns: 2
                Repeater {
                    model: ["Upper left", "Above", "Left", inspector.candidate ? "Source" : "Result"]
                    delegate: Action {
                        id: neighbor
                        required property string modelData
                        required property int index
                        readonly property int xByte: Math.max(1, 8 / inspector.info.depth)
                        readonly property int dx: index % 2 === 0 ? xByte * inspector.p.dx : 0
                        readonly property int dy: index < 2 ? inspector.p.dy : 0
                        text: modelData + "  " + (index === 3 && !inspector.candidate && inspector.phase < 0.67 ? "…" : [inspector.p.corner, inspector.p.above, inspector.p.left, inspector.p.result][index] ?? "")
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
                    objectName: "pngEquation"
                    text: {
                        const p = inspector.p;
                        if (p.combined)
                            return p.filterName + " · " + (inspector.candidate ? "(Source − predictor) mod 256 = residual" : "(Predictor + residual) mod 256 = source");
                        const rule = ["predict zero", "left", "above", "floor((left + above) / 2)", "left + above − corner = " + (p.left + p.above - p.corner)];
                        const first = inspector.candidate ? p.result : p.prediction;
                        const second = inspector.candidate ? " − " + p.prediction : " + " + p.residual;
                        const partial = "(" + first + (inspector.phase < 0.33 ? " …" : second) + ") mod 256 = …";
                        return p.filterName + " · " + rule[p.filter] + "\n" + (inspector.phase < 0.67 ? partial : p.formula);
                    }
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

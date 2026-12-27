pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

FocusScope {
    id: inspector
    objectName: "pngInspector"
    required property Session controller
    required property Component wirePane
    readonly property var info: controller.png
    readonly property var p: controller.point
    readonly property bool narrow: width < 1000
    readonly property color accent: "#76e5c4"
    readonly property color muted: "#a8bed6"
    readonly property var filters: ["None", "Sub", "Up", "Average", "Paeth"]
    readonly property bool candidate: info.filter >= 0
    property int stage: 0
    property bool alternate: false
    property bool unsignedBytes: false
    property bool overlay: false
    property real scaleFactor: 0
    property real cx: info.width / 2
    property real cy: info.height / 2
    readonly property var breadcrumb: controller.breadcrumb.x === undefined ? null : controller.breadcrumb
    property bool advancing: false
    readonly property var cursor: controller.sampleCursor
    property int frame: candidate ? 0 : 5
    readonly property int planeWidth: Math.floor((panes.width - (narrow ? 0 : 10)) / (narrow ? 1 : 2))
    readonly property real fit: Math.min(planeWidth / info.width, (panes.height - 24) / info.height)
    readonly property real zoom: Math.max(0.000001, scaleFactor || fit)
    readonly property real ox: origin(planeWidth, info.width, cx)
    readonly property real oy: origin(panes.height - 24, info.height, cy)
    // Subsample only overviews. The controller splits larger requests into tiles.
    readonly property int step: zoom >= 1 ? 1 : Math.max(1, Math.floor(1 / zoom))
    function origin(extent: real, count: real, center: real): real {
        const size = count * zoom;
        const offset = size <= extent ? (extent - size) / 2 : Math.max(extent - size, Math.min(0, extent / 2 - center * zoom));
        return zoom === 1 ? Math.round(offset) : offset;
    }
    function refresh() {
        if (planeWidth <= 0 || panes.height <= 24 || !info.width)
            return;
        controller.viewport(Math.max(0, Math.floor(-ox / zoom)), Math.max(0, Math.floor(-oy / zoom)), Math.ceil(planeWidth / zoom / step) + 1, Math.ceil((panes.height - 24) / zoom / step) + 1, step);
    }
    onStageChanged: {
        if (unit.currentIndex === 0)
            frame = candidate ? stage : 5 - stage;
    }
    onOxChanged: repaint.restart()
    onOyChanged: repaint.restart()
    onPlaneWidthChanged: repaint.restart()
    onZoomChanged: repaint.restart()
    onHeightChanged: repaint.restart()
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
        select(x, y, cursor.channel, cursor.byte, w, h);
    }
    function move(dx: int, dy: int) {
        const x = Math.max(0, Math.min(info.width - 1, cursor.x + dx));
        const y = Math.max(0, Math.min(info.height - 1, cursor.y + dy));
        selectArea(x, y, 1, 1);
        if (ox + x * zoom < 0 || oy + y * zoom < 0 || ox + (x + 1) * zoom > planeWidth || oy + (y + 1) * zoom > panes.height - 24)
            center(x, y);
    }
    function jump(by: int, at: int) {
        controller.locate(by, at);
    }
    function back() {
        const b = breadcrumb;
        if (b) {
            select(b.x, b.y, b.c, b.b, 1, 1);
            center(b.x, b.y);
        }
    }
    Keys.onLeftPressed: move(-1, 0)
    Keys.onRightPressed: move(1, 0)
    Keys.onUpPressed: move(0, -1)
    Keys.onDownPressed: move(0, 1)
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (inspector.controller.hoverText)
                inspector.controller.hover(-1, -1);
            else if (inspector.breadcrumb)
                inspector.back();
            else
                inspector.controller.unpin();
        }
    }
    Connections {
        target: inspector.controller
        function onRevealPixel(x: int, y: int) {
            // Only navigation emits this signal. Redrawing a manually panned
            // viewport must not snap it back to the pinned sample.
            if (inspector.ox + x * inspector.zoom < 0 || inspector.oy + y * inspector.zoom < 0 || inspector.ox + (x + 1) * inspector.zoom > inspector.planeWidth || inspector.oy + (y + 1) * inspector.zoom > panes.height - 24) {
                inspector.center(x, y);
                inspector.refresh();
            }
        }
        function onPointChanged() {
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
            if (!inspector.advancing)
                play.stop();
        }
    }
    component Caption: Label {
        color: inspector.muted
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        font.pixelSize: 13
    }
    component Action: Button {
        implicitWidth: Math.max(32, contentItem.implicitWidth + 18)
        implicitHeight: 30
        leftPadding: 8
        rightPadding: 8
        font.pixelSize: 13
    }
    component Plane: Column {
        id: plane
        required property bool heat
        width: inspector.planeWidth
        height: panes.height
        Caption {
            height: 24
            width: parent.width
            text: plane.heat ? inspector.unsignedBytes ? "Residual · 0–255" : "Residual · − blue / 0 neutral / + amber" : inspector.overlay ? "Adam7 · pass 1–7" : "Reconstructed · RGBA"
        }
        Rectangle {
            width: plane.width
            height: plane.height - 24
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
                        heat: plane.heat,
                        overlay: inspector.overlay,
                        raw: inspector.unsignedBytes,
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
                    startX = sx;
                    startY = sy;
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
                        inspector.selectArea(Math.min(startX, sx), Math.min(startY, sy), Math.abs(sx - startX) + 1, Math.abs(sy - startY) + 1);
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
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 6
        GridLayout {
            columns: inspector.narrow ? 6 : 12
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
                text: "Adaptive estimate"
                onClicked: inspector.stage = 1
            }
            Item {
                Layout.fillWidth: true
                visible: !inspector.narrow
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
                visible: inspector.narrow
                text: inspector.alternate ? "Raster" : "Residuals"
                onClicked: inspector.alternate = !inspector.alternate
            }
            Action {
                visible: inspector.info.adam === true
                text: "Adam7"
                checkable: true
                onToggled: inspector.overlay = checked
            }
            Action {
                text: "Unsigned"
                checkable: true
                onToggled: inspector.unsignedBytes = checked
            }
        }
        Caption {
            Layout.fillWidth: true
            text: inspector.candidate ? inspector.info.comparison || "" : inspector.controller.browser ? "Inspect file · filter encoding is available in the native viewer" : "Original PNG · choose a fixed filter to generate and verify a separate PNG"
        }
        GridLayout {
            columns: inspector.narrow ? 1 : 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            Row {
                id: panes
                spacing: 10
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 110
                Layout.preferredHeight: 300
                onHeightChanged: repaint.restart()
                Plane {
                    heat: false
                    visible: !inspector.narrow || !inspector.alternate
                }
                Plane {
                    heat: true
                    visible: !inspector.narrow || inspector.alternate
                }
            }
            ScrollView {
                Layout.preferredWidth: inspector.narrow ? inspector.width : 340
                Layout.fillHeight: !inspector.narrow
                Layout.preferredHeight: inspector.narrow ? 136 : 230
                contentWidth: availableWidth
                clip: true
                Column {
                    width: parent.width
                    spacing: 4
                    Row {
                        spacing: 6
                        Image {
                            width: 78
                            height: 46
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
                        ComboBox {
                            implicitWidth: 96
                            implicitHeight: 32
                            model: inspector.info.channels || []
                            objectName: "pngChannel"
                            enabled: inspector.cursor.editable
                            currentIndex: inspector.cursor.channel
                            onActivated: index => inspector.select(inspector.cursor.x, inspector.cursor.y, index, inspector.cursor.byte, inspector.cursor.gw, inspector.cursor.gh)
                        }
                        ComboBox {
                            visible: inspector.info.depth === 16
                            model: ["High", "Low"]
                            implicitWidth: 95
                            implicitHeight: 32
                            objectName: "pngByte"
                            enabled: inspector.cursor.editable
                            currentIndex: inspector.cursor.byte
                            onActivated: index => inspector.select(inspector.cursor.x, inspector.cursor.y, inspector.cursor.channel, index, inspector.cursor.gw, inspector.cursor.gh)
                        }
                    }
                    Caption {
                        color: inspector.accent
                        width: parent.width
                        text: inspector.p.error || (inspector.p.blockOnly ? inspector.p.operation : !inspector.p.pinned ? "Click to pin a sample · drag a group up to 64 × 64" : inspector.p.markerOnly ? inspector.p.rowDescription : inspector.p.pixel + " · display #" + inspector.p.rgba)
                    }
                    Caption {
                        width: parent.width
                        text: inspector.p.blockOnly ? "This block has no output instruction or pixel." : inspector.p.markerOnly ? "The filter applies to the whole pass row." : inspector.p.pinned && !inspector.p.error ? (inspector.p.colors ? inspector.p.colors + "\n" : "") + inspector.p.geometry : "Wheel to zoom · Shift-drag to pan · arrows move one pixel"
                    }
                    Caption {
                        width: parent.width
                        visible: !!inspector.p.pinned && !inspector.p.error && !inspector.p.blockOnly && !inspector.p.markerOnly
                        text: (inspector.p.filterName || "") + " · " + (inspector.p.formula || "")
                    }
                    Caption {
                        visible: estimate.checked && !inspector.p.blockOnly
                        width: parent.width
                        text: "Estimate for this row · Σ |signed residual|\n" + (inspector.p.scores || "") + "\nA lower score may produce a larger file."
                    }
                    Action {
                        visible: !!inspector.breadcrumb
                        text: "↩ Pixel (" + (inspector.breadcrumb?.x ?? "") + ", " + (inspector.breadcrumb?.y ?? "") + ")"
                        onClicked: inspector.back()
                    }
                }
            }
        }
        Caption {
            objectName: "pngDependency"
            Layout.fillWidth: true
            readonly property bool markerSource: !!inspector.p.pinned && !!inspector.p.copyMarker
            color: markerSource ? "#ffbc66" : inspector.muted
            text: inspector.controller.resolving ? "Resolving selection or replaying IDAT…" : inspector.controller.hoverText || (markerSource ? "Copy source · filter marker @ " + (inspector.p.at - inspector.p.distance) + " → inflated byte " + inspector.p.at + " · Follow marker in LZ77" : "Solid outline · selection     Dashed · predictor inputs     Arrow · copied byte     Esc · clear")
            maximumLineCount: 1
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            Repeater {
                model: ["Pixel", "Filter", "Row bytes", "LZ77", "Huffman / block", "IDAT"]
                delegate: Action {
                    required property int index
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    highlighted: inspector.stage === index
                    onClicked: {
                        play.stop();
                        inspector.stage = index;
                    }
                }
            }
        }
        Loader {
            Layout.fillWidth: true
            Layout.preferredHeight: inspector.height > 660 && !inspector.narrow ? 172 : 116
            clip: true
            sourceComponent: {
                if ((inspector.stage !== 5 && !inspector.p.pinned) || (inspector.stage < 4 && inspector.p.blockOnly))
                    return pixelStage;
                if (inspector.p.markerOnly && inspector.stage < 2)
                    return markerStage;
                return [pixelStage, filterStage, rowStage, lzStage, codeStage, fileStage][inspector.stage];
            }
        }
        RowLayout {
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
                value: inspector.frame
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
            Layout.fillWidth: true
            text: (inspector.candidate ? "Encode → bits" : "Decode → samples") + " · explanatory playback · " + (inspector.info.stats || "")
        }
        Caption {
            Layout.fillWidth: true
            text: inspector.info.distribution || ""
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
            stage = 0;
        } else {
            controller.locate(unit.currentIndex - 1, unit.currentIndex === 2 ? i : i + 1);
            stage = unit.currentIndex;
        }
        advancing = false;
    }
    Component {
        id: markerStage
        Column {
            objectName: "pngMarkerStage"
            spacing: 8
            Caption {
                objectName: "pngMarkerSummary"
                width: parent.width
                color: inspector.accent
                text: inspector.p.rowDescription || ""
            }
            Caption {
                width: parent.width
                text: "The filter marker selects the predictor for the following bytes in this scanline. It has no sample value or color."
            }
            Caption {
                width: parent.width
                text: "Inflated interval including the marker · " + (inspector.p.intervals || "")
            }
        }
    }
    Component {
        id: pixelStage
        Column {
            spacing: 8
            Caption {
                width: parent.width
                color: inspector.accent
                text: inspector.p.blockOnly ? "No pixel output in this block." : inspector.p.pinned ? inspector.p.error || "Stored sample " + inspector.p.pixel + " · displayed RGBA #" + inspector.p.rgba : "Choose a pixel to trace its dependencies."
            }
            Caption {
                width: parent.width
                text: inspector.p.pinned ? (inspector.p.geometry || "") : "The two images use the same coordinates and zoom."
            }
            Caption {
                width: parent.width
                text: inspector.p.pinned ? (inspector.p.colors || "") : ""
            }
            Caption {
                width: parent.width
                text: inspector.info.adam && inspector.p.dx ? "Adam7 steps " + inspector.p.dx + " × " + inspector.p.dy + " · predictors stay in this pass." : ""
            }
        }
    }
    Component {
        id: filterStage
        RowLayout {
            GridLayout {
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
                    text: (inspector.p.filterName || "") + " · " + (["predict zero", "use left", "use above", "floor((left + above) / 2)", "p = left + above − corner = " + (inspector.p.left + inspector.p.above - inspector.p.corner) + ". Nearest wins. Ties prefer left, above, then corner."][inspector.p.filter] || "")
                }
                Caption {
                    Layout.fillWidth: true
                    text: (inspector.p.formula || "") + " · Missing inputs are zero."
                }
                Action {
                    objectName: "pngFilterByte"
                    text: "Filter byte @ " + (inspector.p.marker ?? "")
                    onClicked: inspector.jump(4, inspector.p.marker)
                }
            }
        }
    }
    Component {
        id: rowStage
        ColumnLayout {
            Caption {
                Layout.fillWidth: true
                maximumLineCount: 2
                elide: Text.ElideRight
                text: "Inflated · F = filter byte · solid = selected · outline = same instruction · " + (inspector.p.intervals || "")
            }
            ListView {
                id: rowBytes
                Layout.fillWidth: true
                Layout.fillHeight: true
                orientation: ListView.Horizontal
                model: inspector.p.scan || []
                clip: true
                onModelChanged: Qt.callLater(function () {
                    if (rowBytes.count)
                        rowBytes.positionViewAtIndex(Math.min(32, inspector.p.at || 0), ListView.Center);
                })
                ScrollBar.horizontal: ScrollBar {}
                delegate: Rectangle {
                    id: cell
                    required property var modelData
                    width: 68
                    height: 66
                    color: modelData.selected ? "#20584f" : modelData.row % 2 ? "#233953" : "#1c2a3d"
                    border.color: modelData.produced ? inspector.accent : "transparent"
                    Caption {
                        anchors.centerIn: parent
                        horizontalAlignment: Text.AlignHCenter
                        color: cell.modelData.marker ? "#ffbc66" : "white"
                        text: cell.modelData.at + "\n" + cell.modelData.name + "\n" + cell.modelData.hex
                    }
                    TapHandler {
                        onTapped: inspector.jump(4, cell.modelData.at)
                    }
                }
            }
        }
    }
    component Strip: ListView {
        id: strip
        required property int kind
        orientation: ListView.Horizontal
        spacing: 4
        clip: true
        Layout.fillWidth: true
        Layout.preferredHeight: 35
        model: (kind === 2 ? inspector.p.tokens : inspector.p.blocks) || []
        readonly property int current: kind === 2 ? inspector.p.token || 0 : inspector.p.block || 0
        onModelChanged: Qt.callLater(function () {
            if (strip.count)
                strip.positionViewAtIndex(strip.current - strip.model[0].n, ListView.Center);
        })
        ScrollBar.horizontal: ScrollBar {}
        delegate: Action {
            required property var modelData
            text: modelData.label
            highlighted: modelData.n === strip.current
            onClicked: inspector.jump(strip.kind, modelData.n)
        }
    }
    Component {
        id: lzStage
        ColumnLayout {
            Caption {
                Layout.fillWidth: true
                text: (inspector.p.operation || "") + " · " + (inspector.p.copy || "") + " · cursor " + (inspector.p.at ?? "")
            }
            Strip {
                kind: 2
            }
            RowLayout {
                Action {
                    visible: !!inspector.p.distance
                    text: inspector.p.copyMarker ? "Follow marker" : "Follow source"
                    onClicked: inspector.jump(4, inspector.p.at - inspector.p.distance)
                }
                Action {
                    visible: !!inspector.p.distance
                    text: copy.running ? "Pause copy" : "Animate copy"
                    onClicked: {
                        if (copy.running)
                            copy.stop();
                        else {
                            copy.startAt = inspector.p.begin;
                            copy.length = inspector.p.length;
                            copy.i = 0;
                            copy.start();
                        }
                    }
                }
                Connections {
                    target: inspector.controller
                    function onPinned() {
                        if (!copy.stepping)
                            copy.stop();
                    }
                }
                Timer {
                    id: copy
                    property int i
                    property int startAt
                    property int length
                    interval: play.interval
                    repeat: true
                    property bool stepping: false
                    onTriggered: {
                        if (inspector.controller.resolving)
                            return;
                        if (i >= length || inspector.p.begin !== startAt) {
                            stop();
                            return;
                        }
                        stepping = true;
                        inspector.jump(4, startAt + i++);
                        stepping = false;
                    }
                }
                Caption {
                    text: "History · last " + (inspector.p.history || 0) + " B"
                }
                ListView {
                    id: history
                    Layout.fillWidth: true
                    Layout.preferredHeight: 37
                    orientation: ListView.Horizontal
                    clip: true
                    model: inspector.p.history || 0
                    onCountChanged: positionViewAtEnd()
                    ScrollBar.horizontal: ScrollBar {}
                    delegate: Action {
                        required property int index
                        readonly property int at: inspector.p.at - history.count + index
                        highlighted: at === inspector.p.at - inspector.p.distance
                        text: at >= 0 ? inspector.controller.history(index) : ""
                        onClicked: inspector.jump(4, at)
                    }
                }
            }
        }
    }
    Component {
        id: codeStage
        ColumnLayout {
            id: book
            property string prefix: ""
            readonly property var entries: inspector.p.block ? inspector.controller.codes(alphabet.currentIndex, search.text) : []
            readonly property string selectedCode: alphabet.currentIndex === 1 ? inspector.p.literalCode || "" : alphabet.currentIndex === 2 ? inspector.p.distanceCode || "" : ""
            function descendants(start: string): list<string> {
                return entries.filter(function (row) {
                    return row.split(" · ")[1].startsWith(start);
                });
            }
            onEntriesChanged: prefix = ""
            Strip {
                objectName: "pngBlockStrip"
                kind: 3
            }
            RowLayout {
                Action {
                    id: tree
                    checkable: true
                    checked: true
                    text: "Code tree"
                    onToggled: book.prefix = ""
                }
                ComboBox {
                    id: alphabet
                    implicitHeight: 30
                    implicitWidth: 184
                    model: ["Code lengths", "Literal / length", "Distance"]
                    currentIndex: 1
                }
                TextField {
                    id: search
                    implicitHeight: 30
                    placeholderText: "Find code or symbol"
                    Layout.fillWidth: true
                }
                Action {
                    visible: tree.checked && !!book.entries.length
                    text: "↑"
                    enabled: !!book.prefix
                    onClicked: book.prefix = book.prefix.slice(0, -1)
                }
                Repeater {
                    model: tree.checked && book.entries.length ? 2 : 0
                    delegate: Action {
                        required property int index
                        readonly property string child: book.prefix + index
                        readonly property int leaves: book.descendants(child).length
                        enabled: leaves > 0
                        highlighted: book.selectedCode.startsWith(child)
                        text: index + " (" + leaves + ")"
                        onClicked: book.prefix = child
                    }
                }
                Action {
                    id: construction
                    checkable: true
                    text: "Construction"
                }
            }
            RowLayout {
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    Caption {
                        width: parent.width
                        text: construction.checked ? inspector.p.construction || "" : tree.checked ? (book.prefix ? "Prefix " + book.prefix + "\n" : "") + (inspector.p.path || "") : ""
                    }
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: book.descendants(book.prefix)
                    ScrollBar.vertical: ScrollBar {}
                    delegate: Caption {
                        required property string modelData
                        text: modelData
                        color: modelData.endsWith(" · " + book.selectedCode) ? inspector.accent : inspector.muted
                    }
                }
            }
        }
    }
    Component {
        id: fileStage
        RowLayout {
            ColumnLayout {
                Layout.preferredWidth: 320
                Layout.maximumWidth: 320
                Caption {
                    Layout.fillWidth: true
                    text: inspector.p.pinned ? inspector.p.logical || inspector.p.error || "No direct link" : inspector.controller.detail
                }
                Caption {
                    text: "Transmitted order · file byte.bit (LSB = 0)"
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: inspector.p.pinned ? inspector.p.parts || [] : []
                    delegate: Action {
                        required property var modelData
                        text: modelData.text
                        onClicked: inspector.controller.seek(String(Math.floor(modelData.at / 8)))
                    }
                }
            }
            Loader {
                Layout.fillHeight: true
                Layout.fillWidth: true
                Layout.minimumWidth: 200
                sourceComponent: inspector.wirePane
            }
        }
    }
}

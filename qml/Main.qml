pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import DacoViewer

ApplicationWindow {
    id: root
    width: 1300
    height: 820
    minimumWidth: 700
    minimumHeight: 660
    visible: true
    title: session.name ? session.name + " — DacoViewer" : "DacoViewer"
    color: "#101823"
    palette.window: color
    palette.base: "#172331"
    palette.alternateBase: "#1d2b3c"
    palette.text: "#edf5ff"
    palette.windowText: "#edf5ff"
    palette.button: "#243449"
    palette.buttonText: "#edf5ff"
    palette.disabled.buttonText: "#8294a8"
    palette.highlight: "#69d7bd"
    palette.highlightedText: "#0f2026"
    readonly property color accent: "#76e5c4"
    readonly property color muted: "#99adc2"
    Dialog {
        id: compareDialog
        title: "New encoding experiment · dacoexec 3f6c735"
        modal: true
        width: 1020
        height: 410
        anchors.centerIn: parent
        standardButtons: Dialog.Close
        ColumnLayout {
            anchors.fill: parent
            Label {
                text: "Encode the same local source (up to 1 MiB) and verify each round trip."
            }
            Button {
                text: "Compare 4 KiB and 32 KiB blocks"
                enabled: session.canCompare
                onClicked: session.compare()
            }
            Repeater {
                model: session.experiments
                delegate: Button {
                    required property int index
                    required property string modelData
                    text: "Inspect   " + modelData
                    enabled: !session.busy
                    onClicked: {
                        session.inspectCandidate(index);
                        compareDialog.close();
                    }
                }
            }
            Label {
                text: "The original file remains unchanged. Reopen to return to it."
                color: root.muted
            }
        }
    }
    Dialog {
        id: stats
        title: "Byte frequencies"
        width: 820
        height: 390
        anchors.centerIn: parent
        modal: true
        standardButtons: Dialog.Close
        ColumnLayout {
            anchors.fill: parent
            ComboBox {
                id: population
                model: ["Wire bytes", "Decoded bytes"]
            }
            Label {
                text: population.currentIndex ? session.plainStats.summary || "" : session.wireStats.summary || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Row {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Repeater {
                    model: population.currentIndex ? session.plainStats.bins : session.wireStats.bins
                    delegate: Rectangle {
                        id: bar
                        required property var modelData
                        required property int index
                        width: parent.width / 256
                        height: Math.max(1, parent.height * modelData.fraction)
                        anchors.bottom: parent.bottom
                        color: modelData.fraction ? root.accent : root.muted
                        HoverHandler {
                            id: binHover
                        }
                        ToolTip.visible: binHover.hovered
                        ToolTip.text: "0x" + bar.index.toString(16) + " · " + bar.modelData.count + " bytes"
                    }
                }
            }
            Label {
                text: "00                                                                                                                         FF"
                color: root.muted
            }
        }
    }
    property bool showBytes: false
    Session {
        id: session
        objectName: "session"
        onChanged: {
            if (!png.width)
                root.showBytes = false;
            if (!packetCount)
                playback.stop();
        }
        onSelected: {
            if (selectedId !== "") {
                tree.expandToIndex(treeIndex());
                tree.positionViewAtIndex(treeIndex(), TableView.Contain);
            }
        }
        onScroll: (inputRow, outputRow) => {
            if (outputRow >= 0)
                plain.positionViewAtIndex(outputRow, ListView.Contain);
            if (inputRow >= 0)
                wire.positionViewAtIndex(inputRow, ListView.Contain);
        }
    }
    FileDialog {
        id: picker
        title: "Inspect local file"
        onAccepted: session.open(selectedFile, format.currentIndex)
    }
    Shortcut {
        sequences: [StandardKey.Open]
        enabled: session.available
        onActivated: session.browser ? session.pick(format.currentIndex) : picker.open()
    }
    header: ToolBar {
        background: Rectangle {
            color: "#1d2b3c"
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            spacing: 12
            Label {
                visible: root.width >= 950
                text: "DacoViewer"
                color: root.accent
                font.pixelSize: 20
                font.bold: true
            }
            Button {
                text: "Open…"
                enabled: session.available
                onClicked: session.browser ? session.pick(format.currentIndex) : picker.open()
            }
            ComboBox {
                id: format
                implicitWidth: 180
                model: session.formatNames
                onActivated: session.reopen(currentIndex)
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                text: session.name
            }
            CheckBox {
                text: "512 MiB"
                visible: !session.browser && root.width >= 980
                checked: false
                ToolTip.visible: hovered
                ToolTip.text: "Allow 512 MiB each of input and output"
                onToggled: session.large(checked, format.currentIndex)
            }
            Button {
                visible: !!session.png.width
                text: root.showBytes ? "Pixels" : "File view"
                onClicked: root.showBytes = !root.showBytes
            }
            Button {
                text: "Compare"
                visible: !session.browser && !session.png.width
                enabled: session.canCompare || session.experiments.length > 0
                onClicked: compareDialog.open()
            }
            Button {
                visible: root.width >= 850
                text: "Statistics"
                enabled: !!session.name && !session.busy
                onClicked: stats.open()
            }
            Button {
                text: session.busy ? "Cancel" : "Reopen"
                enabled: session.name !== ""
                onClicked: session.busy ? session.cancel() : session.reopen(format.currentIndex)
            }
        }
        implicitHeight: 62
    }
    component BytePane: ListView {
        id: pane
        required property bool decoded
        property bool binary: false
        model: decoded ? session.output : session.input
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        delegate: Row {
            id: line
            required property string address
            required property var cells
            required property int index
            height: 28
            spacing: 2
            Label {
                text: line.address
                width: 115
                color: root.muted
                font.family: "monospace"
                anchors.verticalCenter: parent.verticalCenter
            }
            Repeater {
                model: line.cells
                delegate: Rectangle {
                    id: cell
                    required property int index
                    required property var modelData
                    height: 26
                    width: pane.binary ? 76 : 36
                    radius: 3
                    color: cell.modelData.mask ? "#20584f" : hover.hovered ? "#2a3d54" : "transparent"
                    HoverHandler {
                        id: hover
                    }
                    Label {
                        anchors.centerIn: parent
                        font.family: "monospace"
                        text: cell.modelData.hex
                        visible: !pane.binary
                    }
                    TapHandler {
                        enabled: !pane.binary
                        onTapped: session.hit(pane.decoded, line.index, cell.index)
                    }
                    Row {
                        anchors.centerIn: parent
                        Repeater {
                            model: pane.binary ? 8 : 0
                            delegate: Label {
                                id: digit
                                required property int index
                                text: cell.modelData.bits[index]
                                font.family: "monospace"
                                font.pixelSize: 13
                                color: cell.modelData.mask & (128 >> index) ? root.accent : root.muted
                                TapHandler {
                                    onTapped: session.hit(pane.decoded, line.index, cell.index, 7 - digit.index)
                                }
                            }
                        }
                    }
                }
            }
            Label {
                text: line.cells.map(c => c.ascii).join("")
                textFormat: Text.PlainText
                color: root.muted
                font.family: "monospace"
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12
        Flickable {
            id: tuning
            Layout.fillWidth: true
            Layout.preferredHeight: settings.implicitHeight + (contentWidth > width ? 16 : 0)
            contentWidth: settings.implicitWidth
            contentHeight: height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.HorizontalFlick
            ScrollBar.horizontal: ScrollBar {}
            visible: session.rawVersion(format.currentIndex) > 0
            RowLayout {
                id: settings
                Label {
                    text: "Dictionary bytes"
                }
                SpinBox {
                    id: dictionary
                    editable: true
                    from: 4096
                    to: 16777216
                    value: 8388608
                    stepSize: 4096
                    implicitWidth: 180
                }
                RowLayout {
                    visible: session.rawVersion(format.currentIndex) === 1
                    Label {
                        text: "lc"
                    }
                    SpinBox {
                        id: lc
                        from: 0
                        to: 8
                        value: 3
                    }
                    Label {
                        text: "lp"
                    }
                    SpinBox {
                        id: lp
                        from: 0
                        to: 4
                    }
                    Label {
                        text: "pb"
                    }
                    SpinBox {
                        id: pb
                        from: 0
                        to: 4
                        value: 2
                    }
                    TextField {
                        id: rawLength
                        placeholderText: "Output size or blank"
                        validator: IntValidator {
                            bottom: 0
                            top: 536870912
                        }
                    }
                }
                Button {
                    text: "Apply"
                    enabled: rawLength.acceptableInput || !rawLength.text || session.rawVersion(format.currentIndex) === 2
                    onClicked: session.applyRaw(format.currentIndex, dictionary.value, lc.value, lp.value, pb.value, rawLength.text)
                }
            }
        }
        ProgressBar {
            Layout.fillWidth: true
            indeterminate: session.busy
            visible: session.busy
        }
        Label {
            text: session.summary
            textFormat: Text.PlainText
            color: session.failed ? "#ffac91" : root.muted
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        ColumnLayout {
            visible: !session.name
            Layout.alignment: Qt.AlignCenter
            spacing: 16
            Label {
                text: "Inspect a compressed file"
                font.pixelSize: 30
                font.bold: true
            }
            Label {
                text: "Explore local bytes, fields and packet boundaries."
                color: root.muted
            }
            Button {
                text: "Choose file…"
                enabled: session.available
                onClicked: session.browser ? session.pick(format.currentIndex) : picker.open()
            }
        }
        Loader {
            active: !!session.png.width && !root.showBytes
            visible: active
            Layout.fillHeight: true
            Layout.fillWidth: true
            sourceComponent: PngInspector {
                controller: session
                wirePane: Component {
                    BytePane {
                        id: ribbonPane
                        decoded: false
                        binary: true
                        contentWidth: 840
                        ScrollBar.horizontal: ScrollBar {}
                        Component.onCompleted: {
                            if (session.point.parts?.length)
                                positionViewAtIndex(Math.floor(session.point.parts[0].at / 64), ListView.Center);
                        }
                        Connections {
                            target: session
                            function onScroll(inputRow: int, outputRow: int) {
                                if (inputRow >= 0)
                                    ribbonPane.positionViewAtIndex(inputRow, ListView.Center);
                            }
                        }
                    }
                }
            }
        }
        Flickable {
            id: fileView
            objectName: "fileView"
            visible: !!session.name && (!session.png.width || root.showBytes)
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: Math.max(width, 1130)
            contentHeight: height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.HorizontalFlick
            ScrollBar.horizontal: ScrollBar {
                policy: fileView.contentWidth > fileView.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
            RowLayout {
                width: fileView.contentWidth
                height: fileView.height - (fileView.contentWidth > fileView.width ? 16 : 0)
                spacing: 20
                ColumnLayout {
                    Layout.preferredWidth: 270
                    Layout.fillHeight: true
                    Label {
                        text: "STRUCTURE"
                        color: root.accent
                        font.bold: true
                    }
                    Image {
                        id: miniature
                        source: session.thumbnail
                        visible: source.toString() !== ""
                        cache: false
                        smooth: false
                        Layout.preferredHeight: 105
                        Layout.fillWidth: true
                        fillMode: Image.PreserveAspectFit
                        ToolTip.visible: pointer.containsMouse && ToolTip.text !== ""
                        ToolTip.text: session.pixel((pointer.mouseX - (width - paintedWidth) / 2) / paintedWidth, (pointer.mouseY - (height - paintedHeight) / 2) / paintedHeight)
                        MouseArea {
                            id: pointer
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                        }
                    }
                    TreeView {
                        id: tree
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: session.structure
                        selectionModel: ItemSelectionModel {}
                        keyNavigationEnabled: true
                        ScrollBar.vertical: ScrollBar {}
                        delegate: TreeViewDelegate {
                            id: branch
                            required property string nodeId
                            implicitWidth: tree.width
                            highlighted: session.selectedId === nodeId
                            onClicked: session.choose(nodeId)
                            Keys.onReturnPressed: session.choose(nodeId)
                        }
                        Keys.onReturnPressed: {
                            if (currentRow >= 0)
                                session.chooseIndex(index(currentRow, 0));
                        }
                    }
                    Button {
                        visible: session.canInspect
                        text: "Inspect selection"
                        onClicked: session.inspectUnit()
                    }
                    Label {
                        text: session.detail
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        lineHeight: 1.35
                    }
                    ComboBox {
                        model: session.alternatives
                        visible: count > 1
                        displayText: "Overlapping field · " + currentText
                        onActivated: session.choose(currentText)
                        Layout.fillWidth: true
                    }
                }
                ColumnLayout {
                    Layout.minimumWidth: 840
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    RowLayout {
                        Label {
                            text: "INPUT"
                            color: root.accent
                            font.bold: true
                            Layout.fillWidth: true
                        }
                        TextField {
                            id: byteOffset
                            placeholderText: "Byte offset or 0x…"
                            onAccepted: session.seek(text)
                        }
                        Button {
                            text: "Replay here"
                            enabled: session.canReplay && !!byteOffset.text && !session.busy
                            onClicked: session.replay(byteOffset.text)
                        }
                        CheckBox {
                            text: "Bits"
                            onToggled: wire.binary = checked
                        }
                    }
                    BytePane {
                        id: wire
                        objectName: "inputBytes"
                        decoded: false
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: 360
                    }
                    Label {
                        text: "DECODED PREVIEW"
                        color: root.accent
                        font.bold: true
                    }
                    Label {
                        visible: !plain.count
                        text: session.busy ? "Waiting for analysis…" : "No decoded bytes available"
                        color: root.muted
                    }
                    BytePane {
                        id: plain
                        decoded: true
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: 170
                    }
                    RowLayout {
                        visible: session.packetCount > 0
                        Button {
                            text: "Previous"
                            enabled: packets.value > 0
                            onClicked: session.packet(packets.value - 1)
                        }
                        Button {
                            text: playback.running ? "Pause" : "Play"
                            onClicked: playback.running ? playback.stop() : playback.start()
                        }
                        Button {
                            text: "Next"
                            enabled: session.packetIndex < packets.to
                            onClicked: session.packet(session.packetIndex + 1)
                        }
                        Slider {
                            id: packets
                            from: 0
                            to: Math.max(0, session.packetCount - 1)
                            stepSize: 1
                            snapMode: Slider.SnapAlways
                            value: Math.max(0, session.packetIndex)
                            Layout.fillWidth: true
                            onMoved: session.packet(Math.round(value))
                        }
                        Label {
                            text: (session.packetIndex + 1) + " / " + session.packetCount
                        }
                        Timer {
                            id: playback
                            objectName: "packetPlayback"
                            interval: 450
                            repeat: true
                            onTriggered: {
                                if (session.packetIndex + 1 >= session.packetCount)
                                    stop();
                                else
                                    session.packet(session.packetIndex + 1);
                            }
                        }
                    }
                }
            }
        }
    }
}

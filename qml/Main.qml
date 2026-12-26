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
    minimumWidth: 980
    minimumHeight: 610
    visible: true
    title: session.name ? session.name + " — DacoViewer" : "DacoViewer"
    color: "#101823"
    palette.window: color
    palette.base: "#172331"
    palette.text: "#edf5ff"
    palette.windowText: "#edf5ff"
    palette.button: "#243449"
    palette.buttonText: "#edf5ff"
    palette.highlight: "#69d7bd"
    palette.highlightedText: "#0f2026"
    readonly property color accent: "#76e5c4"
    readonly property color muted: "#99adc2"
    Session {
        id: session
        objectName: "session"
        onScroll: (inputRow, outputRow) => {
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
        sequence: StandardKey.Open
        onActivated: picker.open()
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
                text: "DacoViewer"
                color: root.accent
                font.pixelSize: 20
                font.bold: true
            }
            Button {
                text: "Open…"
                onClicked: picker.open()
            }
            ComboBox {
                id: format
                model: ["Detect format", "Raw bytes", "DRL1"]
                onActivated: session.reopen(currentIndex)
            }
            Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                text: session.name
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
                onClicked: picker.open()
            }
        }
        ColumnLayout {
            visible: !!session.name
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
                    placeholderText: "Byte offset or 0x…"
                    onAccepted: session.seek(text)
                }
                CheckBox {
                    text: "Bits"
                    onToggled: wire.binary = checked
                }
            }
            BytePane {
                id: wire
                decoded: false
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
}

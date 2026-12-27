pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import DacoViewer

RowLayout {
    id: view
    required property Session controller
    required property int stage
    required property int alphabet
    readonly property var p: controller.point.pinned ? controller.point : ({})
    ScrollView {
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        PngLabel {
            width: parent.width
            text: [view.controller.png.comparison, view.controller.png.distribution, view.p.geometry, view.p.rgba ? "Display · scale stored channels to RGBA8 without color management · #" + view.p.rgba : "", view.p.colors, view.p.rowDescription, view.p.intervals ? "Inflated " + view.p.intervals : "", view.p.operation, view.p.copy, view.p.path, view.p.distance ? "Length extra " + (view.p.lengthExtra || "none") + " · Distance extra " + (view.p.distanceExtra || "none") : "", view.p.logical, view.p.parts?.map(part => part.text).join("\n")].filter(line => !!line).join("\n")
        }
    }
    ColumnLayout {
        visible: view.stage === 4 && !!view.p.block
        Layout.fillWidth: true
        Layout.fillHeight: true
        RowLayout {
            TextField {
                id: search
                objectName: "pngCodeSearch"
                implicitHeight: 30
                Layout.fillWidth: true
                placeholderText: "Find code or symbol"
            }
            PngButton {
                id: construction
                checkable: true
                checked: view.p.blockType === "Stored"
                text: "Construction"
            }
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: !parent.visible || !view.p.block ? [] : construction.checked ? (view.p.construction || "").split("\n") : view.controller.codes(view.alphabet, search.text)
            ScrollBar.vertical: ScrollBar {}
            delegate: PngLabel {
                required property string modelData
                text: modelData
            }
        }
    }
}

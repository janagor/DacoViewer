pragma ComponentBehavior: Bound
import QtQuick
import DacoViewer

Row {
    id: view
    required property Session controller
    required property string combinedLabel
    property bool byteSelector: false
    readonly property var cursor: controller.sampleCursor
    spacing: 4
    enabled: cursor.editable && !!controller.point.pinned
    PngButton {
        objectName: "pngCombined"
        text: view.combinedLabel
        highlighted: view.cursor.channel < 0
        onClicked: view.controller.refine(-1, view.cursor.byte)
    }
    Repeater {
        model: view.controller.imageInfo.channels || []
        delegate: PngButton {
            required property int index
            required property string modelData
            objectName: "pngChannel" + index
            text: modelData
            highlighted: view.cursor.channel === index
            onClicked: view.controller.refine(index, view.cursor.byte)
        }
    }
    Repeater {
        model: view.byteSelector && view.controller.imageInfo.depth === 16 ? ["High", "Low"] : []
        delegate: PngButton {
            required property int index
            required property string modelData
            objectName: "pngByte" + index
            text: modelData
            highlighted: view.cursor.byte === index
            onClicked: view.controller.refine(view.cursor.channel, index)
        }
    }
}

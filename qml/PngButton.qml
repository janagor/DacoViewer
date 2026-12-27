import QtQuick
import QtQuick.Controls

Button {
    id: button
    implicitWidth: Math.max(32, contentItem.implicitWidth + 18)
    implicitHeight: 30
    background: Rectangle {
        color: button.down ? "#37657a" : button.highlighted || button.checked ? "#20584f" : button.hovered ? "#304764" : "#23354c"
        radius: 4
        border.color: button.activeFocus ? "white" : button.highlighted || button.checked ? "#76e5c4" : "#304764"
    }
    leftPadding: 8
    rightPadding: 8
    font.pixelSize: 13
}

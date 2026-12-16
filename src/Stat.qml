import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One name and its value on a line. Anchored rather than laid out: only a
// value too long for most of the line wraps, and a short one keeps its whole
// width while the name gives way.
Item {
    id: stat
    property alias name: label.text
    property alias value: figure.text
    property color swatch: "transparent"

    Layout.fillWidth: true
    implicitHeight: Math.max(label.implicitHeight, figure.implicitHeight)

    Rectangle {
        id: mark
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        visible: stat.swatch.a > 0
        width: 10
        height: 10
        radius: Math.min(2, theme.radius)
        color: stat.swatch
    }
    Label {
        id: label
        textFormat: Text.PlainText
        anchors {
            left: mark.visible ? mark.right : parent.left
            leftMargin: mark.visible ? 8 : 0
            right: figure.left
            rightMargin: 8
            verticalCenter: parent.verticalCenter
        }
        elide: Text.ElideRight
        opacity: 0.7
    }
    Label {
        id: figure
        // Some values are written by others, such as a Wi-Fi name.
        textFormat: Text.PlainText
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: Math.min(Math.ceil(implicitWidth), Math.floor(stat.width * 0.65))
        horizontalAlignment: Text.AlignRight
        wrapMode: Text.Wrap
    }
}

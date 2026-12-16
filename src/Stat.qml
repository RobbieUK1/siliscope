import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// One name and its value on a line.
RowLayout {
    property alias name: label.text
    property alias value: figure.text
    property color swatch: "transparent"

    Layout.fillWidth: true
    spacing: 8

    Rectangle {
        visible: parent.swatch.a > 0
        implicitWidth: 10
        implicitHeight: 10
        radius: Math.min(2, theme.radius)
        color: parent.swatch
    }
    Label {
        id: label
        Layout.fillWidth: true
        elide: Text.ElideRight
        opacity: 0.7
    }
    Label { id: figure }
}

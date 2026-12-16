import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A titled panel with its headline figure on the right.
Rectangle {
    id: card
    property alias title: heading.text
    property alias headline: figure.text
    property alias headlineName: figure.objectName
    default property alias content: body.data

    Layout.fillWidth: true
    Layout.fillHeight: true
    Layout.preferredWidth: 1
    implicitHeight: column.implicitHeight + 24
    color: Qt.alpha(theme.foreground, 0.04)
    border.color: Qt.alpha(theme.foreground, 0.14)
    radius: theme.radius

    ColumnLayout {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
        spacing: 8

        RowLayout {
            spacing: 8
            Label {
                id: heading
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.bold: true
                color: theme.accent
            }
            Label {
                id: figure
                font.pixelSize: 24
            }
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 6
        }
    }
}

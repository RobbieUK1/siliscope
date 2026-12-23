import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: row
    property bool heading: false
    property alias name: first.text
    property alias cpu: second.text
    property alias memory: third.text
    property alias gpu: fourth.text
    property alias gpuMemory: fifth.text
    property bool selected: false
    signal picked()

    Layout.fillWidth: true
    implicitHeight: cells.implicitHeight
    opacity: heading ? 0.7 : 1

    component Cell: Label {
        // Cells give way in a narrow panel; a layout only shrinks what may fill.
        Layout.fillWidth: true
        Layout.preferredWidth: 68
        Layout.minimumWidth: 40
        Layout.maximumWidth: Layout.preferredWidth
        horizontalAlignment: Text.AlignRight
        Layout.alignment: Qt.AlignBottom
        // A long heading takes a second line rather than width from the names.
        wrapMode: row.heading ? Text.WordWrap : Text.NoWrap
        elide: row.heading ? Text.ElideNone : Text.ElideRight
        font.bold: row.heading
    }

    Rectangle {
        anchors { fill: parent; margins: -2 }
        radius: Math.min(3, theme.radius)
        visible: !row.heading && (row.selected || pointer.containsMouse)
        color: Qt.alpha(theme.accent, row.selected ? 0.22 : 0.1)
    }
    MouseArea {
        id: pointer
        anchors.fill: parent
        enabled: !row.heading
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.picked()
    }

    RowLayout {
        id: cells
        width: parent.width
        spacing: 6

        Label {
            id: first
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.minimumWidth: 80
            // The same in every row, or a long name would push its figures out of line.
            Layout.preferredWidth: 80
            Layout.alignment: Qt.AlignBottom
            // Written out so that right-to-left mirroring flips it.
            horizontalAlignment: Text.AlignLeft
            elide: Text.ElideRight
            font.bold: row.heading
        }
        Cell { id: second; Layout.preferredWidth: 44 }
        Cell { id: third }
        Cell { id: fourth; Layout.preferredWidth: 48 }
        Cell { id: fifth }
    }
}

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

RowLayout {
    id: row
    property bool heading: false
    property alias name: first.text
    property alias cpu: second.text
    property alias memory: third.text
    property alias gpu: fourth.text
    property alias gpuMemory: fifth.text

    Layout.fillWidth: true
    spacing: 8
    opacity: heading ? 0.7 : 1

    component Cell: Label {
        Layout.preferredWidth: 96
        Layout.minimumWidth: 56
        horizontalAlignment: Text.AlignRight
        elide: Text.ElideRight
        font.bold: row.heading
    }

    Label {
        id: first
        Layout.fillWidth: true
        // Written out so that right-to-left mirroring flips it.
        horizontalAlignment: Text.AlignLeft
        elide: Text.ElideRight
        font.bold: row.heading
    }
    Cell { id: second }
    Cell { id: third }
    Cell { id: fourth }
    Cell { id: fifth; Layout.preferredWidth: 136 }
}

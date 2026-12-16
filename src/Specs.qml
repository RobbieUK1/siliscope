import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The fixed facts about a part, under its live figures. Each row is
// [name, value]; one without a value is left out.
ColumnLayout {
    id: specs
    property var rows: []
    readonly property var shown: rows.filter(row => !!row[1])

    Layout.fillWidth: true
    spacing: 6
    visible: shown.length > 0

    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 4
        implicitHeight: 1
        color: Qt.alpha(theme.foreground, 0.14)
    }
    Label {
        text: qsTr("Hardware")
        font.bold: true
    }
    Repeater {
        model: specs.shown.length
        delegate: Stat {
            required property int index
            readonly property var row: specs.shown[index] || ["", ""]
            name: row[0]
            value: row[1]
        }
    }
}

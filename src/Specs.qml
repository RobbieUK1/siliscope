import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The fixed facts about a part, under its live figures. Each row is
// [name, value]; one without a value is left out. They never change, so they
// stay folded away until the heading is clicked.
ColumnLayout {
    id: specs
    property var rows: []
    // The panel they belong to, under which their being open is remembered.
    property string panel
    readonly property bool open: prefs.openSpecs.includes(panel)
    readonly property var shown: rows.filter(row => !!row[1])

    Layout.fillWidth: true
    Layout.fillHeight: false
    spacing: 4
    visible: shown.length > 0

    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 2
        implicitHeight: 1
        color: Qt.alpha(theme.foreground, 0.14)
    }
    Item {
        objectName: "specs-" + specs.panel
        Layout.fillWidth: true
        implicitHeight: heading.implicitHeight
        Label {
            id: heading
            anchors.left: parent.left
            text: qsTr("Hardware")
            font.bold: true
        }
        Label {
            anchors.right: parent.right
            text: specs.open ? "−" : "+"
            font.bold: true
            opacity: 0.7
        }
        MouseArea {
            anchors { fill: parent; margins: -4 }
            cursorShape: Qt.PointingHandCursor
            onClicked: prefs.toggleSpecs(specs.panel)
        }
    }
    Repeater {
        model: specs.open ? specs.shown.length : 0
        delegate: Stat {
            required property int index
            readonly property var row: specs.shown[index] || ["", ""]
            name: row[0]
            value: row[1]
        }
    }
}

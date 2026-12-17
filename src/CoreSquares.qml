import QtQuick

// One square per core, the stronger its colour the busier the core. With
// figures on, the load is printed too, so nothing rests on colour alone.
Grid {
    id: squares
    property var loads: []
    property color line: theme.accent
    property real cell: 34
    property bool figures: false

    spacing: 3

    Repeater {
        model: squares.loads.length
        delegate: Rectangle {
            required property int index
            readonly property real load: Math.max(0, Math.min(100, squares.loads[index] || 0))
            objectName: "core" + index
            width: squares.cell
            height: squares.cell
            color: Qt.alpha(theme.foreground, 0.12)
            radius: Math.min(3, theme.radius)
            Rectangle {
                anchors.fill: parent
                color: squares.line
                opacity: parent.load / 100
                radius: parent.radius
            }
            Text {
                anchors.centerIn: parent
                visible: squares.figures
                text: Math.round(parent.load).toLocaleString(Qt.locale(), 'f', 0)
                color: parent.load > 50 ? theme.background : theme.foreground
                font.pixelSize: 12
            }
        }
    }
}

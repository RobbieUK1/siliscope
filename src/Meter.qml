import QtQuick

// A bar split into coloured parts; each part is { value, color }.
Rectangle {
    id: meter
    property var parts: []
    property real total: 100

    implicitHeight: 10
    color: Qt.alpha(theme.foreground, 0.12)
    radius: Math.min(3, theme.radius)
    clip: true

    Row {
        anchors.fill: parent
        Repeater {
            model: meter.parts.length
            delegate: Rectangle {
                required property int index
                height: meter.height
                width: meter.total > 0 ? meter.width * Math.max(0, meter.parts[index].value) / meter.total : 0
                color: meter.parts[index].color
            }
        }
    }
}

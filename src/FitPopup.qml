import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A centred popup that follows the zoom and scrolls rather than run off a
// short window.
Popup {
    id: popup
    default property alias body: column.data
    property real preferredWidth: 460

    parent: Overlay.overlay
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2
    width: Math.min(preferredWidth, parent.width / scale - 24)
    height: Math.min(column.implicitHeight + 2 * padding, parent.height / scale - 24)
    scale: prefs.zoom

    modal: true
    focus: true
    padding: 20
    enter: Transition {}
    exit: Transition {}
    onAboutToShow: flick.contentY = 0
    background: Rectangle {
        color: theme.background
        border.color: theme.colors.selection
        radius: theme.radius
    }

    contentItem: Flickable {
        id: flick
        clip: true
        contentHeight: column.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        // Shown whenever there is more below, so it isn't missed.
        // It sits in the padding, clear of what it scrolls.
        ScrollBar.vertical: ScrollBar {
            parent: flick.parent
            x: flick.x + flick.width + 5
            y: flick.y
            width: 10
            height: flick.height
            policy: flick.contentHeight > flick.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }

        ColumnLayout {
            id: column
            width: flick.width
            spacing: 8
        }
    }
}

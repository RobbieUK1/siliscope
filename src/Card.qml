import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// A titled panel with its headline figure on the right. Its title is the handle
// for dragging it around the Board.
Rectangle {
    id: card
    property alias title: heading.text
    property alias headline: figure.text
    property alias headlineName: figure.objectName
    default property alias content: body.data
    property string key
    // Has a graph, which takes up any height the Board has to spare.
    property bool stretch: false
    // The Board it sits on; untyped, as its drag functions are the Board's own.
    readonly property var board: parent
    readonly property bool dragging: !!board && board.dragged === card

    objectName: "panel-" + key
    z: dragging ? 1 : 0
    implicitHeight: column.implicitHeight + 20
    color: dragging ? theme.background : Qt.alpha(theme.foreground, 0.04)
    border.color: dragging ? theme.accent : Qt.alpha(theme.foreground, 0.14)
    radius: theme.radius

    ColumnLayout {
        id: column
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 10 }
        height: card.stretch ? card.height - 20 : implicitHeight
        spacing: 6

        RowLayout {
            id: header
            Layout.fillHeight: false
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
                font.pixelSize: 22
            }
        }
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            Layout.fillHeight: card.stretch
            spacing: 4
        }
    }

    MouseArea {
        id: handle
        objectName: "handle"
        width: parent.width
        height: header.height + 16
        cursorShape: card.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        // The page must not take the drag over as a scroll.
        preventStealing: true

        property point grab
        onPressed: mouse => grab = Qt.point(mouse.x, mouse.y)
        onPositionChanged: mouse => {
            if (!card.dragging && Math.abs(mouse.x - grab.x) + Math.abs(mouse.y - grab.y) < 8)
                return
            card.board.dragged = card
            card.x += mouse.x - grab.x
            card.y += mouse.y - grab.y
            card.board.dragOver(mapToItem(card.board, mouse.x, mouse.y))
        }
        onReleased: if (card.dragging) card.board.drop()
        onCanceled: if (card.dragging) card.board.drop()
    }
}

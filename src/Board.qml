import QtQuick

// Lays the panels out in the user's order and lets one be dragged by its
// title to another place. Positions are set here rather than by a GridLayout,
// which objects while two items pass through the same cell.
Item {
    id: board
    property var order: []
    property int columns: 3
    property int gap: 12
    property bool mirrored: false
    property var dragged: null

    signal moved(string panel, int to)

    function panel(key) {
        for (const child of children)
            if (child.key === key)
                return child
        return null
    }

    // The width is shared out in sixths, so that three panels or two halves
    // both fill a row.
    function sixths(item) {
        return columns === 1 ? 6 : columns === 2 || item.half ? 3 : 2
    }

    function arrange() {
        const rows = []
        let row = [], used = 0
        for (const key of order) {
            const item = panel(key)
            if (!item)
                continue
            const span = sixths(item)
            if (used + span > 6) {
                rows.push(row)
                row = []
                used = 0
            }
            row.push({ item: item, span: span })
            used += span
        }
        rows.push(row)

        const sixth = (width - gap * 5) / 6
        let y = 0
        for (const cells of rows) {
            // The last panel of a short row takes up what is left of it,
            // except a half panel, which stays half.
            const taken = cells.reduce((sum, cell) => sum + cell.span, 0)
            if (cells.length && !cells[cells.length - 1].item.half)
                cells[cells.length - 1].span += 6 - taken
            const height = Math.max(0, ...cells.map(cell => cell.item.implicitHeight))
            let x = 0
            for (const cell of cells) {
                const w = sixth * cell.span + gap * (cell.span - 1)
                cell.item.width = w
                cell.item.height = height
                if (cell.item !== dragged) {
                    cell.item.x = mirrored ? width - x - w : x
                    cell.item.y = y
                }
                x += w + gap
            }
            y += height + gap
        }
        implicitHeight = Math.max(0, y - gap)
    }

    // The panel under a point takes the dragged one's place. It has to be left
    // before it can take it again, or panels of different sizes would swap
    // back and forth under a still pointer.
    property string lastTarget: ""
    function dragOver(point) {
        let under = ""
        for (const key of order) {
            const item = panel(key)
            if (item && item !== dragged && point.x >= item.x && point.x < item.x + item.width
                    && point.y >= item.y && point.y < item.y + item.height)
                under = key
        }
        if (under && under !== lastTarget)
            moved(dragged.key, order.indexOf(under))
        lastTarget = under
    }

    function drop() {
        dragged = null
        lastTarget = ""
        arrange()
    }

    onOrderChanged: Qt.callLater(arrange)
    onColumnsChanged: Qt.callLater(arrange)
    onWidthChanged: Qt.callLater(arrange)
    onMirroredChanged: Qt.callLater(arrange)
    Component.onCompleted: {
        for (const child of children)
            child.implicitHeightChanged.connect(() => Qt.callLater(board.arrange))
        arrange()
    }
}

import QtQuick

// Lays the panels out in the user's order and lets one be dragged by its
// title to another place. They are packed into columns of one width, each as
// tall as it needs to be, so that a short panel leaves no hole beside a tall one.
Item {
    id: board
    property var order: []
    property int columns: 3
    property int gap: 12
    property bool mirrored: false
    property var dragged: null
    // The height in view: when the panels need less, their graphs fill it.
    property real room: 0
    property int maximumStretch: 140
    // Keeps every panel in its column, as while the user types in one.
    property bool hold: false
    // The first figures change every height, so the first seconds pack freely.
    property bool settled: false
    Timer {
        running: true
        interval: 3000
        onTriggered: board.settled = true
    }

    signal moved(string panel, int to)

    function panel(key) {
        for (const child of children)
            if (child.key === key)
                return child
        return null
    }

    // Each panel, in the user's order, goes under the shortest column so far.
    function pack(items) {
        const heights = Array(columns).fill(0)
        const places = {}
        for (const item of items) {
            const at = heights.indexOf(Math.min(...heights))
            places[item.key] = at
            heights[at] += item.implicitHeight + gap
        }
        return places
    }

    function tallest(items, places) {
        const heights = Array(columns).fill(0)
        for (const item of items)
            heights[places[item.key]] += item.implicitHeight + gap
        return Math.max(0, ...heights) - gap
    }

    // Which column each panel is in. Kept while panels grow and shrink with
    // their figures, so that they don't hop about; packed afresh when the user
    // rearranges them, or when that would save a good deal of scrolling.
    property var places: ({})
    property string packedFor: ""

    function arrange() {
        const items = order.map(key => panel(key)).filter(item => item)
        const wanted = columns + ":" + order.join()
        const fresh = pack(items)
        const now = packedFor === wanted ? tallest(items, places) : Infinity
        if (now === Infinity || !settled || (!hold && now > room && now > tallest(items, fresh) + 60)) {
            places = fresh
            packedFor = wanted
        }

        const content = tallest(items, places)
        const w = (width - gap * (columns - 1)) / columns
        for (let column = 0; column < columns; ++column) {
            const stack = items.filter(item => places[item.key] === column)
            const used = stack.reduce((sum, item) => sum + item.implicitHeight + gap, -gap)
            // What is left of the height in view makes the graphs taller.
            const graphs = stack.filter(item => item.stretch).length
            const extra = graphs ? Math.max(0, Math.min(maximumStretch, Math.floor((room - used) / graphs))) : 0
            let y = 0
            for (const item of stack) {
                item.width = w
                item.height = item.implicitHeight + (item.stretch ? extra : 0)
                if (item !== dragged) {
                    item.x = (mirrored ? columns - 1 - column : column) * (w + gap)
                    item.y = y
                }
                y += item.height + gap
            }
        }
        implicitHeight = Math.max(0, content)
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
    onRoomChanged: Qt.callLater(arrange)
    onHoldChanged: Qt.callLater(arrange)
    onWidthChanged: Qt.callLater(arrange)
    onMirroredChanged: Qt.callLater(arrange)
    Component.onCompleted: {
        for (const child of children)
            child.implicitHeightChanged.connect(() => Qt.callLater(board.arrange))
        arrange()
    }
}

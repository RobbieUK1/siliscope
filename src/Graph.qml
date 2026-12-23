import QtQuick
import QtQuick.Layouts

// The last samples of one or two figures, newest on the right.
Rectangle {
    id: graph
    property var values: []
    property var second: []
    property color line: theme.accent
    property color secondLine: theme.foreground
    // 0 scales to the largest value shown.
    property real maximum: 100
    property int length: 120

    Layout.fillWidth: true
    Layout.fillHeight: true
    implicitHeight: 44
    color: Qt.alpha(theme.foreground, 0.04)
    radius: Math.min(3, theme.radius)

    onValuesChanged: canvas.requestPaint()
    onSecondChanged: canvas.requestPaint()
    onLineChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        onHeightChanged: requestPaint()
        // Painted at the zoomed size and shown scaled down, to stay sharp.
        width: parent.width * prefs.zoom
        height: parent.height * prefs.zoom
        scale: 1 / prefs.zoom
        transformOrigin: Item.TopLeft
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.scale(prefs.zoom, prefs.zoom)
            const width = graph.width, height = graph.height
            let top = graph.maximum
            if (top <= 0)
                top = Math.max(1, ...graph.values, ...(graph.second || [])) * 1.15
            const step = width / (graph.length - 1)
            // A null is a stretch nothing was sampled in, and breaks the line.
            const draw = (values, color, fill) => {
                if (!values || values.length < 2)
                    return
                const start = width - (values.length - 1) * step
                const y = v => height - 1 - Math.min(v / top, 1) * (height - 2)
                let from = 0
                while (from < values.length) {
                    while (from < values.length && values[from] === null)
                        ++from
                    let to = from
                    while (to < values.length && values[to] !== null)
                        ++to
                    if (to - from > 1) {
                        ctx.beginPath()
                        ctx.moveTo(start + from * step, y(values[from]))
                        for (let i = from + 1; i < to; ++i)
                            ctx.lineTo(start + i * step, y(values[i]))
                        ctx.strokeStyle = color
                        ctx.lineWidth = 1.5
                        ctx.stroke()
                        if (fill) {
                            ctx.lineTo(start + (to - 1) * step, height)
                            ctx.lineTo(start + from * step, height)
                            ctx.closePath()
                            ctx.fillStyle = Qt.alpha(color, 0.18)
                            ctx.fill()
                        }
                    }
                    from = to
                }
            }
            draw(graph.values, graph.line, true)
            draw(graph.second, graph.secondLine, false)
        }
    }
}

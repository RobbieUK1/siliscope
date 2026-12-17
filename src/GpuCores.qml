import QtQuick

// The GPU's load as a share of its cores, laid out in their clusters. The
// driver gives one load for the whole GPU, so the squares are lit in order:
// how many are lit is real, which ones is not.
Item {
    id: meter
    // Cores in each cluster, as the driver counts them.
    property var clusters: []
    property real load: 0
    property color line: theme.accent

    readonly property int cores: clusters.reduce((sum, count) => sum + count, 0)
    readonly property int lit: Math.round(cores * Math.max(0, Math.min(100, load)) / 100)
    // Two rows to a cluster, and four clusters side by side, so that even a
    // chip of 80 cores stays a compact block.
    readonly property int across: Math.max(1, Math.min(4, clusters.length))
    readonly property int wide: Math.max(1, Math.ceil(Math.max(0, ...clusters) / 2))
    readonly property real cell: Math.max(4, Math.min(34,
        Math.floor((width - (across - 1) * blocks.spacing) / across / wide - 3)))

    implicitHeight: blocks.implicitHeight

    function loads(cluster) {
        const before = clusters.slice(0, cluster).reduce((sum, count) => sum + count, 0)
        return Array.from({ length: clusters[cluster] || 0 }, (_, i) => before + i < lit ? 100 : 0)
    }

    Grid {
        id: blocks
        columns: meter.across
        spacing: 10
        Repeater {
            model: meter.clusters.length
            delegate: CoreSquares {
                required property int index
                objectName: "cluster" + index
                columns: meter.wide
                cell: meter.cell
                line: meter.line
                loads: meter.loads(index)
            }
        }
    }
}

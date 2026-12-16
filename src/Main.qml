import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1280
    height: 900
    minimumWidth: 420
    minimumHeight: 360
    visible: true
    title: "Siliscope"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    readonly property var cpu: backend.data.cpu || ({})
    readonly property var gpu: backend.data.gpu || ({})
    readonly property var memory: backend.data.memory || ({})
    readonly property var swap: backend.data.swap || ({})
    readonly property var power: backend.data.power || ({})
    readonly property var neural: backend.data.neural || ({})

    readonly property color cpuColor: theme.accent
    readonly property color gpuColor: theme.colors.magenta || "#c678dd"
    readonly property color cacheColor: Qt.alpha(theme.foreground, 0.35)
    readonly property color hotColor: theme.colors.red || "#e06c75"

    // Every formatter reads translator.language, so figures are rewritten
    // when the language changes.
    function number(value, decimals) {
        if (value === undefined || value === null || !translator.language)
            return "—"
        return Number(value).toLocaleString(Qt.locale(), 'f', decimals || 0)
    }
    function percent(value) { return value === undefined ? "—" : number(value) + "%" }
    function watts(value) { return value === undefined ? "—" : number(value, value < 10 ? 2 : 1) + " W" }
    function degrees(value) { return value === undefined || value < 0 ? "—" : number(value) + " °C" }
    function bytes(value) {
        if (value === undefined)
            return "—"
        if (value >= 1073741824)
            return number(value / 1073741824, 1) + " GiB"
        if (value >= 1048576)
            return number(value / 1048576) + " MiB"
        return number(value / 1024) + " KiB"
    }
    function duration(hours) {
        const minutes = Math.round(hours * 60)
        return qsTr("%1 h %2 min").arg(number(Math.floor(minutes / 60))).arg(number(minutes % 60))
    }
    function clusterName(cluster) {
        return (cluster.efficiency ? qsTr("Efficiency cores") : qsTr("Performance cores"))
            + (cluster.efficiency || cluster.index === 0 ? "" : " " + number(cluster.index + 1))
    }
    function sensorName(id) {
        return { soc: qsTr("Chip"), gpu: qsTr("Graphics"), nand: qsTr("Storage"), battery: qsTr("Battery"),
                 charger: qsTr("Charger"), wifi: qsTr("Wi-Fi") }[id] || id
    }
    function batteryStatus(status) {
        return { "Charging": qsTr("Charging"), "Discharging": qsTr("Discharging"),
                 "Not charging": qsTr("Not charging"), "Full": qsTr("Full") }[status] || status || "—"
    }

    Shortcut { sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Space"; onActivated: backend.togglePause() }
    Shortcut { sequence: "+"; onActivated: backend.faster() }
    Shortcut { sequence: "-"; onActivated: backend.slower() }
    Shortcut { sequence: "C"; onActivated: backend.sortKey = "cpu" }
    Shortcut { sequence: "M"; onActivated: backend.sortKey = "memory" }
    Shortcut { sequence: "G"; onActivated: backend.sortKey = "gpu" }
    Shortcut { sequence: "V"; onActivated: backend.sortKey = "gpuMemory" }
    Shortcut { sequence: "Down"; onActivated: page.scroll(80) }
    Shortcut { sequence: "Up"; onActivated: page.scroll(-80) }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        Flickable {
            id: page
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: status.top }
            contentHeight: content.implicitHeight + 24
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            function scroll(by) {
                contentY = Math.max(0, Math.min(contentHeight - height, contentY + by))
            }

            ColumnLayout {
                id: content
                x: 12
                y: 12
                width: page.width - 24
                spacing: 12

                GridLayout {
                    Layout.fillWidth: true
                    columns: width >= 1100 ? 3 : width >= 700 ? 2 : 1
                    columnSpacing: 12
                    rowSpacing: 12

                    Card {
                        title: qsTr("CPU")
                        headline: win.percent(win.cpu.load)
                        headlineName: "cpuLoad"

                        Graph { values: backend.history.cpu || []; line: win.cpuColor }
                        Repeater {
                            model: (win.cpu.clusters || []).length
                            delegate: ColumnLayout {
                                required property int index
                                readonly property var cluster: win.cpu.clusters[index] || ({ cores: [] })
                                Layout.fillWidth: true
                                spacing: 3

                                Stat {
                                    name: win.clusterName(cluster)
                                    value: qsTr("%1 MHz").arg(win.number(cluster.mhz)) + "  ·  " + win.degrees(cluster.temperature)
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 3
                                    Repeater {
                                        model: cluster.cores.length
                                        delegate: Rectangle {
                                            required property int index
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            implicitHeight: 28
                                            color: Qt.alpha(theme.foreground, 0.12)
                                            radius: Math.min(2, theme.radius)
                                            Rectangle {
                                                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                                                height: parent.height * (cluster.cores[index] || 0) / 100
                                                color: win.cpuColor
                                                radius: parent.radius
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Stat {
                            name: qsTr("Load average")
                            value: (win.cpu.loadAverage || []).map(v => win.number(v, 2)).join("  ")
                        }
                    }

                    Card {
                        title: qsTr("Unified memory")
                        headline: win.percent(win.memory.percent)
                        headlineName: "memoryLoad"

                        Graph {
                            values: backend.history.memory || []
                            second: backend.history.gpuMemory || []
                            secondLine: win.gpuColor
                        }
                        Meter {
                            Layout.fillWidth: true
                            total: win.memory.total || 1
                            parts: [{ value: win.memory.cpu || 0, color: win.cpuColor },
                                    { value: win.memory.gpu || 0, color: win.gpuColor },
                                    { value: win.memory.cache || 0, color: win.cacheColor }]
                        }
                        Stat { objectName: "cpuMemory"; swatch: win.cpuColor; name: qsTr("CPU side"); value: win.bytes(win.memory.cpu) }
                        Stat { objectName: "gpuMemory"; swatch: win.gpuColor; name: qsTr("GPU buffers"); value: win.bytes(win.memory.gpu) }
                        Stat { swatch: win.cacheColor; name: qsTr("Reclaimable cache"); value: win.bytes(win.memory.cache) }
                        Stat { swatch: Qt.alpha(theme.foreground, 0.12); name: qsTr("Free"); value: win.bytes(win.memory.free) }
                        Stat { name: qsTr("Total usable"); value: win.bytes(win.memory.total) }
                        Stat {
                            name: qsTr("Memory pressure (10 s)")
                            value: win.memory.pressure < 0 ? "—" : win.number(win.memory.pressure, 1) + "%"
                        }
                    }

                    Card {
                        title: qsTr("GPU")
                        headline: win.gpu.present === false ? "—" : win.percent(win.gpu.load)
                        headlineName: "gpuLoad"

                        Label {
                            visible: win.gpu.present === false
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: qsTr("No Apple GPU statistics on this kernel")
                        }
                        Graph { values: backend.history.gpu || []; line: win.gpuColor }
                        Stat { name: qsTr("Requested clock"); value: qsTr("%1 MHz").arg(win.number(win.gpu.mhz)) }
                        Stat { name: qsTr("Performance state"); value: win.number(win.gpu.pstate) }
                        Stat { name: qsTr("Power"); value: win.watts(win.gpu.watts) }
                        Stat { name: qsTr("Temperature"); value: win.degrees(win.gpu.temperature) }
                        Stat { name: qsTr("Memory held"); value: win.bytes(win.gpu.memory) }
                        Meter {
                            Layout.fillWidth: true
                            total: win.gpu.limit || 1
                            parts: [{ value: win.gpu.memory || 0, color: win.gpuColor }]
                        }
                        Stat { name: qsTr("Most the GPU may hold"); value: win.bytes(win.gpu.limit) }
                        Stat { name: qsTr("Most one app may hold"); value: win.bytes(win.gpu.clientLimit) }
                        Stat { name: qsTr("Allocations refused"); value: win.number(win.gpu.refused) }
                    }

                    Card {
                        title: qsTr("Power")
                        headline: win.watts(win.power.system)
                        headlineName: "systemPower"

                        Graph { values: backend.history.power || []; maximum: 0 }
                        Stat { name: qsTr("Charger input"); value: win.watts(win.power.input) }
                        Stat { name: qsTr("Heatpipe"); value: win.watts(win.power.heatpipe) }
                        Stat { name: qsTr("3.8 V rail"); value: win.watts(win.power.rail) }
                        Stat { name: qsTr("GPU"); value: win.watts(win.gpu.watts) }
                        Stat { name: qsTr("Battery flow"); value: win.watts(win.power.battery) }
                        Stat {
                            name: qsTr("Battery")
                            value: win.percent(win.power.percent) + "  ·  " + win.batteryStatus(win.power.status)
                        }
                        Stat {
                            visible: win.power.hoursLeft !== undefined
                            name: qsTr("Time left")
                            value: visible ? win.duration(win.power.hoursLeft) : ""
                        }
                        Stat { name: qsTr("Charge limit"); value: win.percent(win.power.chargeLimit) }
                        Stat { name: qsTr("Battery health"); value: win.percent(win.power.health) }
                        Stat { name: qsTr("Charge cycles"); value: win.number(win.power.cycles) }
                        Stat { name: qsTr("Voltage"); value: win.number(win.power.volts, 2) + " V" }
                    }

                    Card {
                        title: qsTr("Swap")
                        headline: win.percent(win.swap.percent)
                        headlineName: "swapLoad"

                        Graph { values: backend.history.swap || [] }
                        Stat { name: qsTr("Used"); value: qsTr("%1 of %2").arg(win.bytes(win.swap.used)).arg(win.bytes(win.swap.total)) }
                        Repeater {
                            model: (win.swap.devices || []).length
                            delegate: ColumnLayout {
                                required property int index
                                readonly property var device: win.swap.devices[index] || ({})
                                Layout.fillWidth: true
                                spacing: 3
                                Stat {
                                    name: device.name || ""
                                    value: qsTr("%1 of %2").arg(win.bytes(device.used)).arg(win.bytes(device.total))
                                }
                                Meter {
                                    Layout.fillWidth: true
                                    total: device.total || 1
                                    parts: [{ value: device.used || 0, color: win.cpuColor }]
                                }
                                Stat {
                                    visible: device.original > 0
                                    name: qsTr("Compressed in RAM")
                                    value: qsTr("%1 into %2").arg(win.bytes(device.original)).arg(win.bytes(device.stored))
                                }
                            }
                        }
                        Stat { name: qsTr("Swapping in"); value: qsTr("%1/s").arg(win.bytes(win.swap.inRate)) }
                        Stat { name: qsTr("Swapping out"); value: qsTr("%1/s").arg(win.bytes(win.swap.outRate)) }
                    }

                    Card {
                        title: qsTr("Heat and Neural Engine")
                        headline: {
                            const chip = (backend.data.temperatures || []).find(t => t.id === "soc")
                            return chip ? win.degrees(chip.value) : "—"
                        }

                        Repeater {
                            model: (backend.data.temperatures || []).length
                            delegate: Stat {
                                required property int index
                                readonly property var sensor: backend.data.temperatures[index] || ({})
                                name: win.sensorName(sensor.id)
                                value: win.degrees(sensor.value)
                            }
                        }
                        Repeater {
                            model: (backend.data.fans || []).length
                            delegate: Stat {
                                required property int index
                                name: qsTr("Fan %1").arg(win.number(index + 1))
                                value: qsTr("%1 rpm").arg(win.number(backend.data.fans[index]))
                            }
                        }
                        Stat {
                            name: qsTr("Neural Engine busy")
                            value: win.neural.present ? win.percent(win.neural.load) : "—"
                        }
                        Stat {
                            name: qsTr("Neural Engine jobs")
                            value: win.neural.present
                                ? qsTr("%1/s, %2 in total").arg(win.number(win.neural.jobsPerSecond)).arg(win.number(win.neural.jobs))
                                : "—"
                        }
                    }
                }

                Card {
                    title: qsTr("Busiest processes")

                    ProcessRow {
                        heading: true
                        name: qsTr("Process")
                        cpu: qsTr("CPU")
                        memory: qsTr("RAM")
                        gpu: qsTr("GPU")
                        gpuMemory: qsTr("GPU memory")
                    }
                    Repeater {
                        model: backend.processes.length
                        delegate: ProcessRow {
                            required property int index
                            readonly property var process: backend.processes[index] || ({})
                            objectName: "process" + index
                            name: process.name || ""
                            cpu: win.percent(process.cpu)
                            memory: win.bytes(process.memory)
                            gpu: process.gpuMemory > 0 ? win.percent(process.gpu) : "—"
                            gpuMemory: process.gpuMemory > 0 ? win.bytes(process.gpuMemory) : "—"
                        }
                    }
                }
            }
        }

        Label {
            id: status
            objectName: "status"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            padding: 8
            leftPadding: 12
            rightPadding: 12
            elide: Text.ElideRight
            opacity: 0.7
            text: (backend.paused ? qsTr("Paused")
                                  : qsTr("Every %1 s").arg(win.number(backend.interval / 1000, backend.interval < 1000 ? 1 : 0)))
                + "  ·  " + qsTr("Space pause  ·  ? shortcuts")
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Pause or resume") },
                    { keys: "+  −", action: qsTr("Sample faster or slower") },
                    { keys: "C", action: qsTr("Sort processes by CPU") },
                    { keys: "M", action: qsTr("Sort processes by RAM") },
                    { keys: "G", action: qsTr("Sort processes by GPU") },
                    { keys: "V", action: qsTr("Sort processes by GPU memory") },
                    { keys: "↑  ↓", action: qsTr("Scroll") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 64
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}

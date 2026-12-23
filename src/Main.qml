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
    readonly property var disk: backend.data.disk || ({})
    readonly property var network: backend.data.network || ({})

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
    // The middle sensor, and the hottest one when it differs.
    function temperatures(typical, peak) {
        if (typical === undefined || typical < 0)
            return "—"
        return Math.round(peak) > Math.round(typical)
            ? qsTr("%1, peak %2").arg(degrees(typical)).arg(degrees(peak)) : degrees(typical)
    }
    readonly property string rangeName: backend.range === 120 ? qsTr("2 minutes")
        : backend.range === 900 ? qsTr("15 minutes") : qsTr("1 hour")

    // Plain keys are letters while the search is being typed in.
    readonly property bool typing: search.activeFocus
    property string notice: ""
    Timer {
        id: noticeTimer
        interval: 8000
        onTriggered: win.notice = ""
    }
    function exportHistory() {
        const path = backend.exportHistory()
        notice = path ? qsTr("Saved %1").arg(path) : qsTr("The history could not be saved.")
        noticeTimer.restart()
    }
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
        return { soc: qsTr("%1 die, hottest point").arg((hardware.chip.name || "SoC").replace("Apple ", "")), gpu: qsTr("Graphics"), nand: qsTr("Storage"), battery: qsTr("Battery"),
                 charger: qsTr("Charger"), wifi: qsTr("Wi-Fi") }[id] || id
    }
    function batteryStatus(status) {
        return { "Charging": qsTr("Charging"), "Discharging": qsTr("Discharging"),
                 "Not charging": qsTr("Not charging"), "Full": qsTr("Full") }[status] || status || "—"
    }

    // The process picked in the list, kept by number as the list re-sorts.
    property int selectedPid: 0
    function select(by) {
        const list = backend.processes
        if (!list.length)
            return
        const at = list.findIndex(p => p.pid === selectedPid)
        selectedPid = list[at < 0 ? 0 : Math.max(0, Math.min(list.length - 1, at + by))].pid
        const card = content.panel("processes")
        page.scroll(card.y < page.contentY || card.y + card.height > page.contentY + page.height
                    ? card.y - page.contentY : 0)
    }
    function pick(process) {
        if (process.count > 1) {
            backend.grouped = false
            search.text = process.name
        } else {
            inspect(process.pid)
        }
    }
    function inspect(pid) {
        if (!pid)
            return
        selectedPid = pid
        processPopup.show(pid)
    }

    Shortcut { enabled: !processPopup.opened && !win.typing; sequence: "J"; onActivated: win.select(1) }
    Shortcut { enabled: !processPopup.opened && !win.typing; sequence: "K"; onActivated: win.select(-1) }
    Shortcut { enabled: !processPopup.opened && !win.typing; sequence: "Return"; onActivated: {
            const row = backend.processes.find(p => p.pid === win.selectedPid)
            row ? win.pick(row) : win.inspect(win.selectedPid)
        } }
    readonly property var hardware: backend.hardware

    // "8 × Firestorm", one part for each kind of core.
    function perKind(text) {
        return (hardware.cpu.kinds || []).map(text).filter(part => !!part).join("  ·  ")
    }
    function kindName(kind) {
        return kind.name || (kind.efficiency ? qsTr("Efficiency cores") : qsTr("Performance cores"))
    }
    function cpuSpecs() {
        const cpu = hardware.cpu
        return [
            [qsTr("Chip"), hardware.chip.name],
            [qsTr("Machine"), (hardware.chip.machine || "").replace("Apple ", "")],
            [qsTr("Architecture"), cpu.architecture],
            [qsTr("Cores"), cpu.cores ? number(cpu.cores) : ""],
            [qsTr("Core types"), perKind(k => number(k.count) + " × " + kindName(k))],
            [qsTr("Top clock"), perKind(k => k.maxMhz ? qsTr("%1 MHz").arg(number(k.maxMhz)) : "")],
            [qsTr("L1 instruction cache"), perKind(k => k.l1i ? bytes(k.l1i) : "")],
            [qsTr("L1 data cache"), perKind(k => k.l1d ? bytes(k.l1d) : "")],
            [qsTr("L2 cache"), perKind(k => k.l2 ? number(k.l2Count) + " × " + bytes(k.l2) : "")]
        ]
    }
    function memorySpecs() {
        const spec = hardware.memory
        return [
            [qsTr("Type (Apple's figure)"), spec.type],
            [qsTr("Bandwidth (Apple's figure)"), spec.bandwidth ? qsTr("%1 GB/s").arg(number(spec.bandwidth)) : ""],
            [qsTr("Shared by"), qsTr("CPU, GPU and Neural Engine")],
            [qsTr("Page size"), spec.pageSize ? bytes(spec.pageSize) : ""]
        ]
    }
    function gpuSpecs() {
        const spec = hardware.gpu
        return [
            [qsTr("Graphics processor"), hardware.chip.name],
            [qsTr("Architecture"), spec.architecture],
            [qsTr("Cores"), spec.cores ? number(spec.cores) : ""],
            [qsTr("Core clusters"), spec.clusters ? number(spec.clusters) : ""],
            [qsTr("Top clock"), spec.maxMhz ? qsTr("%1 MHz").arg(number(spec.maxMhz)) : ""],
            [qsTr("Driver"), spec.driver]
        ]
    }
    function driveSpecs() {
        const spec = hardware.disk
        return [
            [qsTr("Drive"), spec.model],
            [qsTr("Whole drive"), spec.size ? bytes(spec.size) : ""],
            [qsTr("Connection"), spec.connection],
            [qsTr("Firmware"), spec.firmware],
            [qsTr("Block size"), spec.block ? bytes(spec.block) : ""],
            [qsTr("Partitions"), spec.partitions ? number(spec.partitions) : ""],
            [qsTr("File system"), spec.filesystem],
            [qsTr("Encrypted"), spec.encrypted === undefined ? "" : spec.encrypted ? qsTr("Yes") : qsTr("No")]
        ]
    }

    // Coming back to the window should find the keys working.
    onActiveChanged: if (!active) search.focus = false

    Shortcut { enabled: !win.typing; sequence: "?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { enabled: !win.typing; sequence: "Q"; onActivated: Qt.quit() }
    Shortcut { enabled: !win.typing; sequence: "Space"; onActivated: backend.togglePause() }
    Shortcut { enabled: !win.typing; sequence: "+"; onActivated: backend.faster() }
    Shortcut { enabled: !win.typing; sequence: "-"; onActivated: backend.slower() }
    Shortcut { enabled: !win.typing; sequence: "C"; onActivated: backend.sortKey = "cpu" }
    Shortcut { enabled: !win.typing; sequence: "M"; onActivated: backend.sortKey = "memory" }
    Shortcut { enabled: !win.typing; sequence: "G"; onActivated: backend.sortKey = "gpu" }
    Shortcut { enabled: !win.typing; sequence: "V"; onActivated: backend.sortKey = "gpuMemory" }
    Shortcut { enabled: !win.typing; sequence: "H"; onActivated: backend.nextRange() }
    Shortcut { enabled: !win.typing; sequence: "E"; onActivated: win.exportHistory() }
    Shortcut { enabled: !win.typing; sequence: ","; onActivated: settings.opened ? settings.close() : settings.open() }
    Shortcut { enabled: !win.typing; sequence: "A"; onActivated: backend.grouped = !backend.grouped }
    Shortcut { enabled: !win.typing; sequence: "N"; onActivated: backend.showMore() }
    Shortcut {
        enabled: !win.typing && !processPopup.opened
        sequence: "/"
        onActivated: {
            const card = content.panel("processes")
            page.scroll(card.y - page.contentY)
            search.forceActiveFocus()
        }
    }
    Shortcut { sequence: "Ctrl+,"; onActivated: settings.open() }
    Shortcut { sequence: "Ctrl++"; onActivated: prefs.zoomIn() }
    Shortcut { sequence: "Ctrl+="; onActivated: prefs.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: prefs.zoomOut() }
    Shortcut { sequence: "Ctrl+0"; onActivated: prefs.resetZoom() }
    Shortcut { enabled: !win.typing; sequence: "R"; onActivated: prefs.resetOrder() }
    Shortcut { enabled: !win.typing; sequence: "D"; onActivated: prefs.toggleAllSpecs() }
    Shortcut { enabled: !win.typing; sequence: "Down"; onActivated: page.scroll(80) }
    Shortcut { enabled: !win.typing; sequence: "Up"; onActivated: page.scroll(-80) }

    Item {
        objectName: "zoomed"
        width: parent.width / prefs.zoom
        height: parent.height / prefs.zoom
        scale: prefs.zoom
        transformOrigin: Item.TopLeft
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // Above everything only to see each press; it takes none of them.
        Item {
            anchors.fill: parent
            z: 10
            PointHandler {
                onActiveChanged: {
                    if (active && search.activeFocus
                            && !search.contains(search.mapFromItem(parent, point.position)))
                        search.focus = false
                }
            }
        }

        Flickable {
            id: page
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: footer.top }
            contentHeight: content.implicitHeight + 24
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            WheelHandler {
                acceptedModifiers: Qt.ControlModifier
                onWheel: event => event.angleDelta.y > 0 ? prefs.zoomIn() : prefs.zoomOut()
            }
            // A panel dragged to the top or bottom edge brings the rest into view.
            Timer {
                running: content.dragged !== null
                interval: 16
                repeat: true
                onTriggered: {
                    const item = content.dragged
                    const top = item.y + content.y - page.contentY
                    const by = top < 0 ? -10 : top + 48 > page.height ? 10 : 0
                    const before = page.contentY
                    page.scroll(by)
                    item.y += page.contentY - before
                }
            }
            function scroll(by) {
                contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), contentY + by))
            }

                Board {
                    id: content
                    objectName: "board"
                    x: 12
                    y: 12
                    width: page.width - 24
                    columns: Math.max(1, Math.min(6, Math.floor((width + gap) / (330 + gap))))
                    room: page.height - 24
                    hold: win.typing
                    order: prefs.order
                    mirrored: win.rightToLeft
                    onMoved: (panel, to) => prefs.move(panel, to)

                    Card {
                        key: "cpu"
                        stretch: true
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
                                Layout.fillHeight: false
                                spacing: 3

                                Stat {
                                    name: win.clusterName(cluster)
                                    value: qsTr("%1 MHz").arg(win.number(cluster.mhz))
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: false
                                    spacing: 8
                                    CoreSquares {
                                        objectName: "cpuCores" + index
                                        Layout.fillWidth: true
                                        columns: Math.max(1, Math.floor((width + spacing) / (cell + spacing)))
                                        cell: 26
                                        loads: cluster.cores
                                        line: win.cpuColor
                                        figures: true
                                    }
                                    Label { text: win.temperatures(cluster.temperature, cluster.peakTemperature) }
                                }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            opacity: 0.55
                            font.pixelSize: 12
                            text: qsTr("Clocks are the speed asked for, not a measurement.")
                        }
                        Stat {
                            name: qsTr("Load average")
                            value: (win.cpu.loadAverage || []).map(v => win.number(v, 2)).join("  ")
                        }
                        Specs { objectName: "cpuSpecs"; panel: "cpu"; rows: win.cpuSpecs() }
                    }

                    Card {
                        key: "memory"
                        stretch: true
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
                        Specs { panel: "memory"; rows: win.memorySpecs() }
                    }

                    Card {
                        key: "gpu"
                        stretch: true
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
                        GpuCores {
                            id: gpuCores
                            visible: cores > 0 && win.gpu.present === true
                            Layout.fillWidth: true
                            clusters: win.hardware.gpu.clusterCores || []
                            load: win.gpu.load || 0
                            line: win.gpuColor
                        }
                        Stat {
                            visible: gpuCores.visible
                            name: qsTr("Load as a share of the cores")
                            value: "≈ " + qsTr("%1 of %2").arg(win.number(gpuCores.lit)).arg(win.number(gpuCores.cores))
                        }
                        Label {
                            visible: gpuCores.visible
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            opacity: 0.55
                            font.pixelSize: 12
                            text: qsTr("The driver gives one load for the whole GPU, so which squares are lit has no meaning at present. Hopefully the driver will be updated soon.")
                        }
                        Stat { name: qsTr("Requested clock"); value: qsTr("%1 MHz").arg(win.number(win.gpu.mhz)) }
                        Stat { name: qsTr("Performance state"); value: win.number(win.gpu.pstate) }
                        Stat { name: qsTr("Power"); value: win.watts(win.gpu.watts) }
                        Stat { name: qsTr("Temperature"); value: win.temperatures(win.gpu.temperature, win.gpu.peakTemperature) }
                        Stat { name: qsTr("Memory held"); value: win.bytes(win.gpu.memory) }
                        Meter {
                            Layout.fillWidth: true
                            total: win.gpu.limit || 1
                            parts: [{ value: win.gpu.memory || 0, color: win.gpuColor }]
                        }
                        Stat { name: qsTr("Most the GPU may hold"); value: win.bytes(win.gpu.limit) }
                        Stat { name: qsTr("Most one app may hold"); value: win.bytes(win.gpu.clientLimit) }
                        Stat { name: qsTr("Allocations refused"); value: win.number(win.gpu.refused) }
                        Specs { panel: "gpu"; rows: win.gpuSpecs() }
                    }

                    Card {
                        key: "power"
                        stretch: true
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
                        key: "swap"
                        stretch: true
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
                                Layout.fillHeight: false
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
                        key: "heat"
                        title: qsTr("Heat and Neural Engine")
                        headline: {
                            const chip = (backend.data.temperatures || []).find(t => t.id === "soc")
                            return chip ? win.degrees(chip.peak) : "—"
                        }

                        Repeater {
                            model: (backend.data.temperatures || []).length
                            delegate: Stat {
                                required property int index
                                readonly property var sensor: backend.data.temperatures[index] || ({})
                                name: win.sensorName(sensor.id)
                                value: win.temperatures(sensor.value, sensor.peak)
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

                    Card {
                        key: "processes"
                        title: qsTr("Busiest processes")

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            TextField {
                                id: search
                                objectName: "search"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 80
                                implicitHeight: 40
                                placeholderText: qsTr("Search by name")
                                onTextChanged: backend.filter = text
                                Keys.onEscapePressed: {
                                    text = ""
                                    focus = false
                                }
                                Keys.onReturnPressed: {
                                    focus = false
                                    win.select(0)
                                }
                            }
                            CheckBox {
                                text: qsTr("Group")
                                focusPolicy: Qt.NoFocus
                                checked: backend.grouped
                                onClicked: backend.grouped = checked
                            }
                        }

                        ProcessRow {
                            heading: true
                            name: qsTr("Process")
                            cpu: qsTr("CPU")
                            memory: qsTr("RAM")
                            gpu: qsTr("GPU ≈")
                            gpuMemory: qsTr("GPU memory")
                        }
                        Repeater {
                            model: backend.processes.length
                            delegate: ProcessRow {
                                required property int index
                                readonly property var process: backend.processes[index] || ({})
                                objectName: "process" + index
                            selected: process.pid === win.selectedPid
                            onPicked: win.pick(process)
                                name: process.count > 1 ? (process.name || "") + "  × " + win.number(process.count) : process.name || ""
                                cpu: win.percent(process.cpu)
                                memory: win.bytes(process.memory)
                                gpu: process.gpuMemory > 0 ? win.percent(process.gpu) : "—"
                                gpuMemory: process.gpuMemory > 0 ? win.bytes(process.gpuMemory) : "—"
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                opacity: 0.55
                                font.pixelSize: 12
                                text: (backend.grouped ? qsTr("Grouped RAM counts shared memory once per process.") + " " : "")
                                    + qsTr("GPU use per process is approximate and tends to read low.")
                            }
                            Button {
                                objectName: "more"
                                visible: backend.matching > 10
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                text: backend.shown < backend.matching && backend.shown < 100 ? qsTr("Show more") : qsTr("Show fewer")
                                onClicked: backend.showMore()
                            }
                        }
                    }

                    Card {
                        key: "network"
                        stretch: true
                        title: qsTr("Network")
                        headline: win.network.present ? "↓ " + qsTr("%1/s").arg(win.bytes(win.network.down)) : "—"
                        headlineName: "download"

                        Graph {
                            values: backend.history.netDown || []
                            second: backend.history.netUp || []
                            secondLine: win.gpuColor
                            maximum: 0
                        }
                        Stat { swatch: win.cpuColor; name: qsTr("Download"); value: qsTr("%1/s").arg(win.bytes(win.network.down)) }
                        Stat { swatch: win.gpuColor; name: qsTr("Upload"); value: qsTr("%1/s").arg(win.bytes(win.network.up)) }
                        Stat { name: qsTr("Connected through"); value: win.network.interfaces || "—" }
                        Stat { visible: !!win.network.ssid; name: qsTr("Wi-Fi network"); value: win.network.ssid || "" }
                        Stat {
                            visible: win.network.signal !== undefined
                            name: qsTr("Signal")
                            value: qsTr("%1 dBm").arg(win.number(win.network.signal))
                        }
                        Stat {
                            visible: !!win.network.linkRate
                            name: qsTr("Link speed")
                            value: qsTr("%1 Mbit/s").arg(win.number(win.network.linkRate))
                        }
                        Stat { name: qsTr("Received since start-up"); value: win.bytes(win.network.received) }
                        Stat { name: qsTr("Sent since start-up"); value: win.bytes(win.network.sent) }
                    }

                    Card {
                        key: "ssd"
                        stretch: true
                        title: qsTr("SSD")
                        headline: win.disk.volumeSize ? win.percent(100 * win.disk.volumeUsed / win.disk.volumeSize) : "—"
                        headlineName: "diskUsed"

                        Graph {
                            values: backend.history.diskRead || []
                            second: backend.history.diskWrite || []
                            secondLine: win.gpuColor
                            maximum: 0
                        }
                        Stat { swatch: win.cpuColor; name: qsTr("Reading"); value: qsTr("%1/s").arg(win.bytes(win.disk.readRate)) }
                        Stat { swatch: win.gpuColor; name: qsTr("Writing"); value: qsTr("%1/s").arg(win.bytes(win.disk.writeRate)) }
                        Stat { name: qsTr("Operations"); value: qsTr("%1/s").arg(win.number(win.disk.operations)) }
                        Stat { name: qsTr("Busy"); value: win.percent(win.disk.busy) }
                        Stat { name: qsTr("Disk pressure (10 s)"); value: win.disk.pressure === undefined ? "—" : win.number(win.disk.pressure, 1) + "%" }
                        Stat { name: qsTr("Temperature"); value: win.degrees(win.disk.temperature) }
                        Stat { name: qsTr("This Linux volume"); value: qsTr("%1 of %2").arg(win.bytes(win.disk.volumeUsed)).arg(win.bytes(win.disk.volumeSize)) }
                        Meter {
                            Layout.fillWidth: true
                            total: win.disk.volumeSize || 1
                            parts: [{ value: win.disk.volumeUsed || 0, color: win.cpuColor }]
                        }
                        Stat { name: qsTr("Available"); value: win.bytes(win.disk.volumeFree) }
                        Stat { name: qsTr("Read since start-up"); value: win.bytes(win.disk.readTotal) }
                        Stat { name: qsTr("Written since start-up"); value: win.bytes(win.disk.writtenTotal) }
                        Specs { panel: "ssd"; rows: win.driveSpecs() }
                    }
                }
            }

        RowLayout {
            id: footer
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 12; rightMargin: 8 }
            spacing: 4

            component FootButton: Button {
                flat: true
                focusPolicy: Qt.NoFocus
                Material.roundedScale: theme.radius
                implicitHeight: 40
            }

            Label {
                id: status
                objectName: "status"
                Layout.fillWidth: true
                elide: Text.ElideRight
                opacity: 0.7
                textFormat: Text.PlainText
                text: win.notice ? win.notice
                    : win.typing ? qsTr("Typing in the search. Press Esc to use the shortcuts again.")
                    : (backend.paused ? qsTr("Paused")
                                      : qsTr("Every %1 s").arg(win.number(backend.interval / 1000, backend.interval < 1000 ? 1 : 0)))
                      + "  ·  " + qsTr("Drag a title to move a panel")
            }
            FootButton {
                text: backend.paused ? qsTr("Resume") : qsTr("Pause")
                onClicked: backend.togglePause()
            }
            FootButton {
                text: win.rangeName
                onClicked: backend.nextRange()
            }
            FootButton {
                text: qsTr("Export")
                onClicked: win.exportHistory()
            }
            FootButton {
                objectName: "openSettings"
                text: qsTr("Settings")
                onClicked: settings.open()
            }
            FootButton {
                text: qsTr("Shortcuts")
                onClicked: help.open()
            }
        }
    }

    SettingsPopup {
        id: settings
        rightToLeft: win.rightToLeft
        onOpened: search.focus = false
    }
    Connections {
        target: desktop
        function onSettingsWanted() { settings.open() }
    }

    ProcessPopup {
        id: processPopup
        format: win
        onAboutToShow: search.focus = false
    }

    FitPopup {
        id: help
        objectName: "help"
        onOpened: search.focus = false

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
                    { keys: "Ctrl +  −", action: qsTr("Make everything bigger or smaller") },
                    { keys: "Ctrl 0", action: qsTr("Normal size") },
                    { keys: "R", action: qsTr("Restore the panel order") },
                    { keys: "D", action: qsTr("Show or hide the hardware lists") },
                    { keys: "J  K", action: qsTr("Pick a process") },
                    { keys: "Enter", action: qsTr("Show the picked process") },
                    { keys: "S", action: qsTr("Stop the shown process") },
                    { keys: "K", action: qsTr("Kill the shown process") },
                    { keys: "/", action: qsTr("Search the processes") },
                    { keys: "A", action: qsTr("Group processes by name") },
                    { keys: "N", action: qsTr("Show more processes") },
                    { keys: "H", action: qsTr("Change the graphs' time range") },
                    { keys: "E", action: qsTr("Export the history to Downloads") },
                    { keys: ",", action: qsTr("Settings") },
                    { keys: "↑  ↓", action: qsTr("Scroll") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 80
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

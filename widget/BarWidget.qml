import QtQuick
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "Figures.js" as Figures
import "Graph.js" as Graph

// The figures chosen in the settings, side by side. Only their files are read.
BarWidget {
  id: root
  moduleName: "robbie.siliscope"
  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  readonly property string show: String(setting("show", "cpu"))
  readonly property var figures: Figures.chosen(show)
  readonly property bool together: String(setting("together", true)) !== "false"
  readonly property var groups: Figures.groups(figures, together)
  // What the menu has been set to, saved once the clicking stops.
  property var wanted: figures
  onFiguresChanged: Qt.callLater(restart)
  function restart() {
    wanted = figures
    record({})
    ticks = 0
    refresh()
  }

  // The latest reading of each figure, and its last ten minutes.
  property var values: ({})
  property var histories: ({})
  property double now: Date.now()
  property real peak: -1
  property real lastBusy: -1
  property real lastTotal: 0
  // The last counters of the network and the disk: { time, counts }.
  property var last: ({})

  // Where this machine keeps its sensors, as hwmon numbers change between boots.
  property string powerFile: ""
  property string gpuFile: ""
  property string diskFile: ""
  property var coreFiles: []
  property var adapters: []
  property int ticks: 0

  // The graph shows one figure at a time.
  property string graphed: ""
  readonly property string plotted: figures.indexOf(graphed) >= 0 ? graphed : figures[0]
  readonly property var history: histories[plotted] || []
  property bool graphOpen: false
  readonly property bool fahrenheit: String(setting("unit", "C")) === "F"

  property bool popupOpen: false
  // A pinned graph stays until its own close button.
  function close() {
    popupOpen = false
    if (!graph.pinned) graphOpen = false
  }

  function has(figure) { return figures.indexOf(figure) >= 0 }
  function valueOf(figure) { return values[figure] === undefined ? -1 : values[figure] }
  function unitOf(figure) {
    return figure === "temperature" ? (fahrenheit ? "°F" : "°C") : figure === "power" ? "W" : Figures.isRate(figure) ? "" : "%"
  }
  function format(figure, raw) {
    if (raw < 0) return "—" + unitOf(figure)
    if (Figures.isRate(figure)) {
      var rate = Figures.rateUnit(raw)
      return Commons.I18n.formatNumber(raw / rate.size, rate.decimals) + rate.letter
    }
    var shown = figure === "temperature" && fahrenheit ? raw * 9 / 5 + 32 : raw
    return Commons.I18n.formatNumber(shown, figure === "power" && shown < 10 ? 1 : 0) + unitOf(figure)
  }
  // With room for the whole unit: "1.2 MiB/s" where the bar has "1.2M".
  function formatFull(figure, raw) {
    if (!Figures.isRate(figure) || raw < 0) return format(figure, raw)
    var rate = Figures.rateUnit(raw)
    return Commons.I18n.formatNumber(raw / rate.size, rate.decimals) + " " + rate.letter + "iB/s"
  }
  // A lone percentage stands bare; beside others it needs its name.
  function tag(figure) {
    var tags = { netDown: "↓", netUp: "↑", diskRead: "R", diskWrite: "W" }
    if (figures.length > 1) { tags.cpu = "CPU"; tags.gpu = "GPU"; tags.memory = "RAM" }
    return tags[figure] || ""
  }
  // The widest a figure usually gets, kept free so the bar holds still. Rates
  // vary too much for that; their group holds its width for a while instead.
  function widest(figure) {
    if (Figures.isRate(figure)) return ""
    return figures.length < 2 ? "" : (figure === "power" ? Commons.I18n.formatNumber(8.8, 1) : "88") + unitOf(figure)
  }
  function tooltip() {
    var lines = figures.map(function(figure) {
      var line = strings.t("tip.figure").arg(strings.t("menu." + figure)).arg(formatFull(figure, valueOf(figure)))
      return figure === "temperature" ? strings.t("tip.hottest").arg(line).arg(format(figure, peak)) : line
    })
    return lines.concat([strings.t("tip.click")]).join("\n")
  }

  // Takes several at once, as the network and the disk each give two.
  function record(readings) {
    now = Date.now()
    var freshValues = {}, freshHistories = {}
    figures.forEach(function(figure) {
      var points = (root.histories[figure] || []).filter(function(point) { return point.time >= root.now - 600000 })
      if (root.values[figure] !== undefined) freshValues[figure] = root.values[figure]
      if (readings[figure] !== undefined) {
        freshValues[figure] = readings[figure]
        points.push({ time: root.now, value: readings[figure] })
      }
      freshHistories[figure] = points
    })
    values = freshValues
    histories = freshHistories
  }

  // The widget works without the app; then these say where to get it.
  function withApp(command) {
    popupOpen = false
    graphOpen = false
    var missing = strings.t("app.missing").replace(/'/g, "'\\''")
    root.bar.run("PATH=\"$HOME/.local/bin:$PATH\"; if command -v siliscope >/dev/null; then " + command
      + "; else omarchy-notification-send Siliscope '" + missing + "'; fi")
  }
  function openApp() { withApp("omarchy-launch-or-focus '^siliscope$' siliscope") }
  // A running Siliscope is asked to show its settings, then brought forward.
  function openSettings() {
    withApp("siliscope --ask-settings; omarchy-launch-or-focus '^siliscope$' 'siliscope --settings'")
  }
  // The shell saves the choice and hands it back as this widget's setting.
  function toggle(figure) {
    wanted = Figures.toggled(wanted, figure)
    saver.restart()
  }
  function remove() {
    close()
    root.bar.run("omarchy plugin disable robbie.siliscope")
  }
  Timer {
    id: saver
    interval: 300
    onTriggered: if (root.wanted.join() !== root.figures.join())
      root.bar.run("omarchy bar set robbie.siliscope show " + root.wanted.join())
  }

  function refresh() {
    // Adapters come and go, so they are looked for again each minute.
    if (ticks++ % 20 === 0 && figures.some(function(figure) { return figure !== "cpu" && figure !== "memory" })
        && !finder.running) finder.running = true
    readAll()
  }
  function readAll() {
    if (has("cpu")) stat.reload()
    if (has("memory")) meminfo.reload()
    if (has("temperature") && coreFiles.length > 0 && !cores.running) cores.running = true
    if (has("power") && powerFile !== "") power.reload()
    if (has("gpu") && gpuFile !== "") gpu.reload()
    if ((has("netDown") || has("netUp")) && adapters.length > 0) net.reload()
    if ((has("diskRead") || has("diskWrite")) && diskFile !== "") disk.reload()
  }

  function readStat(text) {
    var parts = text.split("\n")[0].trim().split(/\s+/).slice(1, 9).map(Number)
    if (parts.length < 8) return
    var total = parts.reduce(function(a, b) { return a + b }, 0)
    var busy = total - parts[3] - parts[4]
    if (lastBusy >= 0 && total > lastTotal) record({ cpu: Math.max(0, 100 * (busy - lastBusy) / (total - lastTotal)) })
    lastBusy = busy
    lastTotal = total
  }

  function readMemory(text) {
    var total = /MemTotal:\s+(\d+)/.exec(text)
    var available = /MemAvailable:\s+(\d+)/.exec(text)
    if (total && available) record({ memory: 100 * (1 - Number(available[1]) / Number(total[1])) })
  }

  function readGpu(text) {
    var load = /^util1 (\d+)/m.exec(text)
    if (load) record({ gpu: Math.min(100, Number(load[1])) })
  }

  // The middle of the CPU core sensors, as Siliscope shows it; the hottest
  // alone reads high, so it goes in the tooltip.
  function readCores(text) {
    var found = text.trim().split("\n").map(Number).filter(function(v) { return v > 0 })
    if (found.length === 0) return
    found.sort(function(a, b) { return a - b })
    var middle = (found[Math.floor((found.length - 1) / 2)] + found[Math.floor(found.length / 2)]) / 2
    peak = found[found.length - 1] / 1000
    record({ temperature: middle / 1000 })
  }

  // Two counters as bytes a second. A long gap, after sleep or while the
  // figure was switched off, says nothing about now.
  function readCounters(key, counts, first, second) {
    var time = Date.now(), before = last[key]
    if (before && time - before.time < 500) return
    last[key] = { time: time, counts: counts }
    if (!before || time - before.time > 15000) return
    var moved = Figures.moved(before.counts, counts), seconds = (time - before.time) / 1000, readings = {}
    readings[first] = moved[0] / seconds
    readings[second] = moved[1] / seconds
    record(readings)
  }

  // Everything the figures come from, one "kind path" to a line.
  Process {
    id: finder
    command: ["sh", "-c", "for l in /sys/class/hwmon/hwmon*/*_label; do read -r n < \"$l\" || continue; case \"${l##*/}|$n\" in power*'|Total System Power') echo \"power ${l%_label}_input\";; temp*'|E-cluster'*|temp*'|P'[0-9]'-cluster'*) echo \"core ${l%_label}_input\";; esac; done; "
      + "for g in /sys/class/drm/card*/device/agx_stats; do [ -e \"$g\" ] && echo \"gpu $g\"; done; "
      + "for d in /sys/block/nvme*; do [ -e \"$d/size\" ] && read -r n < \"$d/size\" && echo \"disk $n $d/stat\"; done; "
      + "for a in /sys/class/net/*; do [ -e \"$a/device\" ] && echo \"net ${a##*/}\"; done; true"]
    stdout: StdioCollector {
      onStreamFinished: {
        var cores = [], adapters = [], largest = 0, disk = "", power = "", gpu = ""
        text.trim().split("\n").forEach(function(line) {
          var parts = line.split(" ")
          if (parts[0] === "core") cores.push(parts[1])
          else if (parts[0] === "net") adapters.push(parts[1])
          else if (parts[0] === "power") power = power || parts[1]
          else if (parts[0] === "gpu") gpu = gpu || parts[1]
          // Apple's controller also shows small firmware namespaces.
          else if (parts[0] === "disk" && Number(parts[1]) > largest) { largest = Number(parts[1]); disk = parts[2] }
        })
        root.coreFiles = cores
        root.adapters = adapters
        root.powerFile = power
        root.gpuFile = gpu
        root.diskFile = disk
        root.readAll()
      }
    }
  }
  Process {
    id: cores
    command: ["cat"].concat(root.coreFiles)
    stdout: StdioCollector { onStreamFinished: root.readCores(text) }
  }

  Translations { id: strings; directory: Qt.resolvedUrl("i18n") }

  FileView { id: stat; path: "/proc/stat"; onLoaded: root.readStat(text()) }
  FileView { id: meminfo; path: "/proc/meminfo"; onLoaded: root.readMemory(text()) }
  FileView { id: power; path: root.powerFile; onLoaded: root.record({ power: Number(text()) / 1e6 }) }
  FileView { id: gpu; path: root.gpuFile; onLoaded: root.readGpu(text()) }
  FileView {
    id: net
    path: "/proc/net/dev"
    onLoaded: if (root.adapters.length > 0)
      root.readCounters("net", Figures.adapters(text(), root.adapters), "netDown", "netUp")
  }
  FileView {
    id: disk
    path: root.diskFile
    onLoaded: {
      var counts = Figures.sectors(text())
      if (counts) root.readCounters("disk", { disk: counts }, "diskRead", "diskWrite")
    }
  }

  Timer {
    interval: 3000
    running: true
    repeat: true
    triggeredOnStart: true
    onTriggered: root.refresh()
  }

  // The figures themselves: no icon, and the unit against the number.
  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    labelVisible: false
    hasVisualContent: true
    fixedWidth: root.vertical ? -1 : row.implicitWidth + scaledHorizontalMargin * 2
    fixedHeight: root.vertical ? row.implicitHeight + scaledVerticalPadding * 2 : -1
    tooltipText: root.tooltip()
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.RightButton) {
        root.graphOpen = root.graphOpen && graph.pinned
        root.popupOpen = !root.popupOpen
      } else {
        root.popupOpen = false
        root.graphOpen = !root.graphOpen
        root.now = Date.now()
      }
    }
  }

  component BarText: Text {
    textFormat: Text.PlainText
    color: button.foreground
    font.family: button.fontFamily
    font.pixelSize: button.fontSize
    renderType: Text.NativeRendering
  }
  FontMetrics {
    id: metrics
    font.family: button.fontFamily
    font.pixelSize: button.fontSize
  }

  // Side by side, or one under another on a bar at the side of the screen.
  Grid {
    id: row
    anchors.centerIn: parent
    // Centres the digits rather than the line box, as the bar's own labels do.
    anchors.verticalCenterOffset: root.vertical ? 0
      : (metrics.descent - metrics.ascent + metrics.tightBoundingRect("0").height) / 2
    columns: root.vertical ? 1 : Math.max(1, root.groups.length)
    columnSpacing: Style.space(6)
    rowSpacing: Style.space(6)
    horizontalItemAlignment: Grid.AlignHCenter
    scale: button.pressScale

    Repeater {
      model: root.groups
      delegate: Item {
        id: group
        required property var modelData
        readonly property bool paired: modelData.length > 1
        // Rates widen the group at once, but it narrows only two readings later, so
        // the bar neither jumps about nor keeps room for speeds long past.
        readonly property bool holds: Figures.isRate(modelData[0]) && !root.vertical
        readonly property real needed: parts.implicitWidth
        property real held: 0
        width: holds ? Math.max(needed, held) : needed
        onNeededChanged: {
          if (needed >= held) { held = needed; narrow.restart() }
          else if (!narrow.running) narrow.start()
        }
        height: parts.implicitHeight
        Timer {
          id: narrow
          interval: 6000
          onTriggered: group.held = group.needed
        }
        Grid {
          id: parts
          columns: root.vertical ? 1 : group.modelData.length
          columnSpacing: Style.space(4)
          horizontalItemAlignment: Grid.AlignHCenter
          Repeater {
            model: group.modelData
            delegate: Grid {
              id: cell
              required property string modelData
              columns: root.vertical ? 1 : 2
              columnSpacing: Style.space(group.paired ? 1 : 2)
              horizontalItemAlignment: root.vertical ? Grid.AlignHCenter : Grid.AlignLeft
              BarText {
                visible: text !== ""
                opacity: 0.6
                text: root.tag(cell.modelData)
              }
              BarText {
                width: root.vertical || group.paired ? implicitWidth
                  : Math.max(implicitWidth, metrics.advanceWidth(root.widest(cell.modelData)))
                color: cell.modelData === "temperature" && root.valueOf("temperature") > 95 ? button.activeColor : button.foreground
                text: root.format(cell.modelData, root.valueOf(cell.modelData))
              }
            }
          }
        }
      }
    }
  }

  // A small piece of text in the graph, in the popup's colour.
  component Caption: Text {
    textFormat: Text.PlainText
    color: Commons.Color.popups.text
    font.family: Style.font.family
    font.pixelSize: Style.font.caption
  }

  GraphCard {
    id: graph
    anchorItem: root
    bar: root.bar
    owner: root
    open: root.graphOpen
    padding: Style.space(12)
    contentWidth: graph.fittedContentWidth(Style.space(312))
    contentHeight: graph.fittedContentHeight(card.implicitHeight)

    Column {
      id: card
      width: parent.width
      spacing: Style.space(8)

      Item {
        width: parent.width
        height: Style.space(28)

        Caption {
          anchors.left: parent.left
          anchors.verticalCenter: parent.verticalCenter
          text: strings.t("menu." + root.plotted) + "  " + root.formatFull(root.plotted, root.valueOf(root.plotted))
        }
        // The header is the handle for moving the card.
        MouseArea {
          id: drag
          anchors { left: parent.left; right: controls.left; top: parent.top; bottom: parent.bottom }
          cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
          preventStealing: true
          onPressed: function(mouse) { graph.beginDrag(graph.pointerPosition(drag, mouse.x, mouse.y)) }
          onPositionChanged: function(mouse) { if (pressed) graph.dragTo(graph.pointerPosition(drag, mouse.x, mouse.y)) }
          onReleased: graph.endDrag()
          onCanceled: graph.endDrag()
        }
        Row {
          id: controls
          anchors.right: parent.right
          anchors.verticalCenter: parent.verticalCenter
          spacing: Style.space(4)

          Button {
            text: "\uf08d"
            tooltipText: graph.pinned ? strings.t("graph.unpin") : strings.t("graph.pin")
            selected: graph.pinned
            foreground: Commons.Color.popups.text
            onClicked: graph.pinned = !graph.pinned
          }
          Repeater {
            model: root.plotted === "temperature" ? ["C", "F"] : []
            delegate: Button {
              required property string modelData
              text: "°" + modelData
              selected: root.fahrenheit === (modelData === "F")
              foreground: Commons.Color.popups.text
              onClicked: root.bar.run("omarchy bar set robbie.siliscope unit " + modelData)
            }
          }
          Button {
            text: "\uf00d"
            foreground: Commons.Color.popups.text
            onClicked: root.graphOpen = false
          }
        }
      }

      // With several figures on the bar, the graph is of one of them.
      Flow {
        width: parent.width
        spacing: Style.space(4)
        visible: root.figures.length > 1
        Repeater {
          model: root.figures.length > 1 ? root.figures : []
          delegate: Button {
            required property string modelData
            text: strings.t("menu." + modelData)
            fontSize: Style.font.caption
            horizontalPadding: Style.space(6)
            verticalPadding: Style.space(3)
            selected: root.plotted === modelData
            foreground: Commons.Color.popups.text
            onClicked: root.graphed = modelData
          }
        }
      }

      Item {
        id: plot
        width: parent.width
        height: Style.space(96)
        readonly property real axisWidth: Style.space(52)
        readonly property real inset: Style.space(6)
        // Rates share the unit that suits the highest of them.
        readonly property var rate: Figures.rateUnit(Math.max.apply(null, [0].concat(root.history.map(function(point) { return point.value }))))
        readonly property string unit: Figures.isRate(root.plotted) ? rate.letter : root.unitOf(root.plotted)
        function shownValue(raw) {
          return Figures.isRate(root.plotted) ? raw / rate.size
            : root.plotted === "temperature" && root.fahrenheit ? raw * 9 / 5 + 32 : raw
        }
        readonly property var values: root.history.map(function(point) { return shownValue(point.value) })
        readonly property var range: Graph.range(values)

        Repeater {
          model: 4
          Caption {
            required property int index
            y: plot.inset + index / 3 * (plot.height - plot.inset * 2) - height / 2
            width: plot.axisWidth - Style.space(6)
            horizontalAlignment: Text.AlignRight
            opacity: 0.7
            text: Commons.I18n.formatNumber(plot.range.high - index * plot.range.step, 0) + plot.unit
          }
        }
        Canvas {
          x: plot.axisWidth
          width: parent.width - x
          height: parent.height
          property var points: root.history
          property var range: plot.range
          property double endTime: root.now
          property color stroke: root.plotted === "temperature" && root.valueOf("temperature") > 95 ? Commons.Color.urgent : Commons.Color.accent
          property color grid: Commons.Color.popups.text
          onPointsChanged: requestPaint()
          onRangeChanged: requestPaint()
          onStrokeChanged: requestPaint()
          onWidthChanged: requestPaint()
          onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var inset = plot.inset
            var span = height - inset * 2
            ctx.strokeStyle = grid
            ctx.globalAlpha = 0.12
            ctx.lineWidth = 1
            for (var row = 0; row < 4; row++) {
              ctx.beginPath()
              ctx.moveTo(0, inset + span * row / 3)
              ctx.lineTo(width, inset + span * row / 3)
              ctx.stroke()
            }
            ctx.globalAlpha = 1
            if (!points.length) return
            var x = function(point) { return Math.max(2, Math.min(width - 2, (point.time - (endTime - 600000)) / 600000 * width)) }
            var y = function(point) { return inset + (range.high - plot.shownValue(point.value)) / (range.high - range.low) * span }
            ctx.strokeStyle = stroke
            ctx.fillStyle = stroke
            ctx.lineWidth = 2
            ctx.lineJoin = "round"
            ctx.beginPath()
            for (var i = 0; i < points.length; i++) {
              // A gap in the readings, after sleep, is not joined across.
              if (i === 0 || points[i].time - points[i - 1].time > 15000) ctx.moveTo(x(points[i]), y(points[i]))
              else ctx.lineTo(x(points[i]), y(points[i]))
            }
            ctx.stroke()
            var last = points[points.length - 1]
            ctx.beginPath()
            ctx.arc(x(last), y(last), 2, 0, Math.PI * 2)
            ctx.fill()
          }
        }
      }

      Item {
        width: parent.width
        height: Style.space(16)
        Caption { x: plot.axisWidth; opacity: 0.6; text: strings.t("graph.ago") }
        Caption { anchors.right: parent.right; opacity: 0.6; text: strings.t("graph.now") }
      }

      Button {
        width: parent.width
        text: strings.t("menu.open")
        bordered: true
        foreground: Commons.Color.popups.text
        onClicked: root.openApp()
      }
    }
  }

  component Choice: Button {
    width: parent.width
    leftAlign: true
    foreground: Commons.Color.popups.text
  }

  PopupCard {
    id: popup
    anchorItem: root
    bar: root.bar
    owner: root
    open: root.popupOpen
    contentWidth: popup.fittedContentWidth(Style.space(240))
    contentHeight: popup.fittedContentHeight(menu.implicitHeight)

    Column {
      id: menu
      width: parent.width
      spacing: Style.space(2)

      Repeater {
        model: Figures.all
        delegate: Choice {
          required property string modelData
          readonly property bool ticked: root.wanted.indexOf(modelData) >= 0
          // The unticked box keeps the names in line.
          iconText: ticked ? "\udb80\udd32" : "\udb80\udd31"
          text: strings.t("menu." + modelData)
          selected: ticked
          onClicked: root.toggle(modelData)
        }
      }
      Rectangle { width: parent.width; height: 1; color: Commons.Color.popups.text; opacity: 0.2 }
      Choice {
        visible: root.wanted.indexOf("netDown") >= 0 && root.wanted.indexOf("netUp") >= 0
        iconText: root.together ? "\udb80\udd32" : "\udb80\udd31"
        text: strings.t("menu.together")
        onClicked: root.bar.run("omarchy bar set robbie.siliscope together " + !root.together + " --json")
      }
      Choice { iconText: "\uf013"; text: strings.t("menu.settings"); onClicked: root.openSettings() }
      Choice { text: strings.t("menu.open"); onClicked: root.openApp() }
      Choice { text: strings.t("menu.remove"); onClicked: root.remove() }
    }
  }
}

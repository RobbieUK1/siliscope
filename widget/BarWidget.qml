import QtQuick
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "Graph.js" as Graph

// One figure, chosen in the settings. Only its file is read.
BarWidget {
  id: root
  moduleName: "robbie.siliscope"
  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  readonly property string show: ["cpu", "temperature", "memory", "power"].indexOf(String(setting("show", "cpu"))) >= 0
    ? String(setting("show", "cpu")) : "cpu"
  property real value: -1
  property real lastBusy: -1
  property real lastTotal: 0
  // The sensor's file, whose number changes between boots.
  property string powerFile: ""
  property var coreFiles: []
  property real peak: -1
  // The last ten minutes of the figure being shown.
  property var history: []
  property double now: Date.now()
  property bool graphOpen: false
  readonly property bool fahrenheit: String(setting("unit", "C")) === "F"

  property bool popupOpen: false
  // A pinned graph stays until its own close button.
  function close() {
    popupOpen = false
    if (!graph.pinned) graphOpen = false
  }

  function shownValue(raw) { return show === "temperature" && fahrenheit ? raw * 9 / 5 + 32 : raw }
  readonly property string unit: show === "temperature" ? (fahrenheit ? "°F" : "°C") : show === "power" ? "W" : "%"
  function format(raw) {
    if (raw < 0) return "—" + unit
    var shown = shownValue(raw)
    return Commons.I18n.formatNumber(shown, show === "power" && shown < 10 ? 1 : 0) + unit
  }
  function record(reading) {
    value = reading
    now = Date.now()
    var points = history.filter(function(point) { return point.time >= root.now - 600000 })
    points.push({ time: now, value: reading })
    history = points
  }

  function openApp() {
    popupOpen = false
    graphOpen = false
    root.bar.run("omarchy-launch-or-focus siliscope \"$HOME/.local/bin/siliscope\"")
  }
  // The shell saves the choice and hands it back as this widget's setting.
  function choose(figure) {
    close()
    root.bar.run("omarchy bar set robbie.siliscope show " + figure)
  }
  function remove() {
    close()
    root.bar.run("omarchy plugin disable robbie.siliscope")
  }

  onShowChanged: {
    history = []
    value = -1
    lastBusy = -1
    refresh()
  }

  function refresh() {
    if (show === "cpu") stat.reload()
    else if (show === "memory") meminfo.reload()
    else if (show === "temperature") {
      if (coreFiles.length === 0) { if (!coreFinder.running) coreFinder.running = true }
      else if (!cores.running) cores.running = true
    }
    else if (powerFile !== "") power.reload()
    else if (!finder.running) finder.running = true
  }

  function readStat(text) {
    var parts = text.split("\n")[0].trim().split(/\s+/).slice(1, 9).map(Number)
    if (parts.length < 8) return
    var total = parts.reduce(function(a, b) { return a + b }, 0)
    var busy = total - parts[3] - parts[4]
    if (lastBusy >= 0 && total > lastTotal) record(Math.max(0, 100 * (busy - lastBusy) / (total - lastTotal)))
    lastBusy = busy
    lastTotal = total
  }

  function readMemory(text) {
    var total = /MemTotal:\s+(\d+)/.exec(text)
    var available = /MemAvailable:\s+(\d+)/.exec(text)
    if (total && available) record(100 * (1 - Number(available[1]) / Number(total[1])))
  }

  // The middle of the CPU core sensors, as Siliscope shows it; the hottest
  // alone reads high, so it goes in the tooltip.
  function readCores(text) {
    var values = text.trim().split("\n").map(Number).filter(function(v) { return v > 0 })
    if (values.length === 0) return
    values.sort(function(a, b) { return a - b })
    var middle = (values[Math.floor((values.length - 1) / 2)] + values[Math.floor(values.length / 2)]) / 2
    peak = values[values.length - 1] / 1000
    record(middle / 1000)
  }

  Process {
    id: coreFinder
    command: ["sh", "-c", "for l in /sys/class/hwmon/hwmon*/temp*_label; do case \"$(cat \"$l\")\" in E-cluster*|P[0-9]-cluster*) echo \"${l%_label}_input\";; esac; done"]
    stdout: StdioCollector {
      onStreamFinished: {
        root.coreFiles = text.trim().split("\n").filter(function(f) { return f !== "" })
        if (root.coreFiles.length > 0) cores.running = true
      }
    }
  }

  Process {
    id: cores
    command: ["cat"].concat(root.coreFiles)
    stdout: StdioCollector { onStreamFinished: if (root.show === "temperature") root.readCores(text) }
  }

  Translations { id: strings; directory: Qt.resolvedUrl("i18n") }

  FileView { id: stat; path: "/proc/stat"; onLoaded: root.readStat(text()) }
  FileView { id: meminfo; path: "/proc/meminfo"; onLoaded: root.readMemory(text()) }
  FileView { id: power; path: root.powerFile; onLoaded: root.record(Number(text()) / 1e6) }

  Process {
    id: finder
    command: ["sh", "-c", "for l in /sys/class/hwmon/hwmon*/power*_label; do [ \"$(cat \"$l\")\" = 'Total System Power' ] && echo \"${l%_label}_input\" && break; done"]
    stdout: StdioCollector {
      onStreamFinished: {
        root.powerFile = text.trim()
        if (root.powerFile !== "") power.reload()
      }
    }
  }

  Timer {
    interval: 3000
    running: true
    repeat: true
    triggeredOnStart: true
    onTriggered: root.refresh()
  }

  readonly property string figure: format(value)

  // The number alone: no icon, and the unit against it.
  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: root.figure
    active: root.show === "temperature" && root.value > 95
    tooltipText: root.show === "temperature"
      ? strings.t("temperature").arg(root.figure).arg(root.format(root.peak))
      : strings.t(root.show).arg(root.figure)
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
          text: strings.t("menu." + root.show) + "  " + root.figure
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
            model: root.show === "temperature" ? ["C", "F"] : []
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

      Item {
        id: plot
        width: parent.width
        height: Style.space(96)
        readonly property real axisWidth: Style.space(52)
        readonly property real inset: Style.space(6)
        readonly property var values: root.history.map(function(point) { return root.shownValue(point.value) })
        readonly property var range: Graph.range(values)

        Repeater {
          model: 4
          Caption {
            required property int index
            y: plot.inset + index / 3 * (plot.height - plot.inset * 2) - height / 2
            width: plot.axisWidth - Style.space(6)
            horizontalAlignment: Text.AlignRight
            opacity: 0.7
            text: Commons.I18n.formatNumber(plot.range.high - index * plot.range.step, 0) + root.unit
          }
        }
        Canvas {
          x: plot.axisWidth
          width: parent.width - x
          height: parent.height
          property var points: root.history
          property var range: plot.range
          property double endTime: root.now
          property color stroke: root.show === "temperature" && root.value > 95 ? Commons.Color.urgent : Commons.Color.accent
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
            var y = function(point) { return inset + (range.high - root.shownValue(point.value)) / (range.high - range.low) * span }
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
        model: ["cpu", "temperature", "memory", "power"]
        delegate: Choice {
          required property string modelData
          text: strings.t("menu." + modelData)
          selected: root.show === modelData
          onClicked: root.choose(modelData)
        }
      }
      Rectangle { width: parent.width; height: 1; color: Commons.Color.popups.text; opacity: 0.2 }
      Choice { text: strings.t("menu.open"); onClicked: root.openApp() }
      Choice { text: strings.t("menu.remove"); onClicked: root.remove() }
    }
  }
}

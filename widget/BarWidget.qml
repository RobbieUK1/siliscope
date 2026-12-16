import QtQuick
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui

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

  property bool popupOpen: false
  function close() { popupOpen = false }

  function openApp() {
    close()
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
    if (lastBusy >= 0 && total > lastTotal) value = Math.max(0, 100 * (busy - lastBusy) / (total - lastTotal))
    lastBusy = busy
    lastTotal = total
  }

  function readMemory(text) {
    var total = /MemTotal:\s+(\d+)/.exec(text)
    var available = /MemAvailable:\s+(\d+)/.exec(text)
    if (total && available) value = 100 * (1 - Number(available[1]) / Number(total[1]))
  }

  // The middle of the CPU core sensors, as Siliscope shows it; the hottest
  // alone reads high, so it goes in the tooltip.
  function readCores(text) {
    var values = text.trim().split("\n").map(Number).filter(function(v) { return v > 0 })
    if (values.length === 0) return
    values.sort(function(a, b) { return a - b })
    var middle = (values[Math.floor((values.length - 1) / 2)] + values[Math.floor(values.length / 2)]) / 2
    value = middle / 1000
    peak = values[values.length - 1] / 1000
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
  FileView { id: power; path: root.powerFile; onLoaded: root.value = Number(text()) / 1e6 }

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

  readonly property string number: value < 0 ? "—" : Commons.I18n.formatNumber(value, show === "power" && value < 10 ? 1 : 0)
  readonly property string figure: show === "power" ? number + " W" : show === "temperature" ? number + " °C" : number + "%"
  readonly property string icon: show === "cpu" ? "󰻠" : show === "temperature" ? "\u{F050F}" : show === "memory" ? "󰍛" : "󱐋"

  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: root.vertical ? root.icon : root.icon + " " + root.figure
    tooltipText: root.show === "temperature"
      ? strings.t("temperature").arg(root.figure).arg(root.peak < 0 ? "—" : Commons.I18n.formatNumber(root.peak, 0) + " °C")
      : strings.t(root.show).arg(root.figure)
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.RightButton) root.popupOpen = !root.popupOpen
      else root.openApp()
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

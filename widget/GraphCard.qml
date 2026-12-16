// From CPU Temp Compact (MIT, Copyright (c) 2026 RobbieUK1): the movable,
// pinnable card its graph is shown on.
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import qs.Commons
import qs.Commons as Commons
import qs.Ui

// A stationary screen-sized Wayland surface contains the movable graph card.
// Only the card accepts input outside a drag. Moving a Qt item instead of the
// Wayland surface avoids configure latency and moving-window pointer feedback.
PanelWindow {
  id: root
  required property Item anchorItem
  required property QtObject bar
  property var owner: null
  property int margin: Style.gapsOut
  property int padding: Style.spacing.popupPadding
  property int contentWidth: Style.space(280)
  property int contentHeight: Style.space(200)
  property color backgroundColor: Commons.Color.popups.background
  property var borderSpec: Border.surfaceSpec("popups", "border", Commons.Color.popups.border, Math.max(1, Style.space(2)))
  property bool open: false
  property bool pinned: false
  property bool dragging: false
  property real positionX: 0
  property real positionY: 0
  property point dragOrigin: Qt.point(0, 0)
  property point dragStartPosition: Qt.point(0, 0)
  readonly property var coordinatorKey: owner || root
  readonly property var anchorWindow: anchorItem ? anchorItem.QsWindow.window : null
  readonly property var popupScreen: anchorWindow ? anchorWindow.screen : null
  readonly property bool vertical: bar && (bar.position === "left" || bar.position === "right")
  // The bar window spans the monitor. Reserve only its painted strip.
  readonly property real barThickness: !bar ? 0
    : (typeof bar.barSizeFor === "function" && popupScreen ? bar.barSizeFor(popupScreen.name) : bar.barSize)
  readonly property real availableCardWidth: popupScreen
    ? Math.max(120, popupScreen.width - (vertical ? barThickness : 0) - margin * 2) : 0
  readonly property real availableCardHeight: popupScreen
    ? Math.max(120, popupScreen.height - (!vertical ? barThickness : 0) - margin * 2) : 0
  readonly property real verticalContentInset: padding * 2 + Border.top(borderSpec) + Border.bottom(borderSpec)
  default property alias contentItem: contentHolder.children

  function fittedContentWidth(width) {
    return Math.round(Math.min(width, availableCardWidth > 0 ? availableCardWidth : width))
  }
  function fittedContentHeight(height) {
    var desired = height + verticalContentInset
    return Math.round(Math.min(desired, availableCardHeight > 0 ? availableCardHeight : desired))
  }
  function close() {
    if (owner && "close" in owner) owner.close()
    else open = false
  }
  function syncCoordinator() {
    if (!bar) return
    if (open && !pinned) bar.requestPopout(coordinatorKey)
    else if (bar.activePopout === coordinatorKey) bar.releasePopout(coordinatorKey)
  }
  function moveTo(x, y) {
    positionX = Math.round(Math.max(0, Math.min(x, (popupScreen ? popupScreen.width : contentWidth) - contentWidth)))
    positionY = Math.round(Math.max(0, Math.min(y, (popupScreen ? popupScreen.height : contentHeight) - contentHeight)))
  }
  function positionAtAnchor() {
    if (!anchorItem || !bar || !anchorWindow || !popupScreen) return
    var x = anchorItem.width / 2 - contentWidth / 2
    var y = anchorItem.height + margin
    if (bar.position === "bottom") y = -contentHeight - margin
    else if (vertical) {
      x = bar.position === "left" ? anchorItem.width + margin : -contentWidth - margin
      y = anchorItem.height / 2 - contentHeight / 2
    }
    var point = anchorItem.mapToGlobal(x, y)
    moveTo(point.x - popupScreen.x, point.y - popupScreen.y)
  }
  function beginDrag(point) {
    dragging = true
    dragOrigin = point
    dragStartPosition = Qt.point(positionX, positionY)
  }
  function pointerPosition(item, x, y) {
    // This coordinate space never moves, even as the header follows the mouse.
    return item.mapToItem(surface, x, y)
  }
  function dragTo(point) {
    if (dragging) moveTo(dragStartPosition.x + point.x - dragOrigin.x,
      dragStartPosition.y + point.y - dragOrigin.y)
  }
  function endDrag() { dragging = false }

  visible: open || card.opacity > 0
  color: "transparent"
  screen: popupScreen
  anchors { top: true; bottom: true; left: true; right: true }
  mask: Region {
    x: root.dragging ? 0 : root.positionX
    y: root.dragging ? 0 : root.positionY
    width: root.dragging ? surface.width : root.contentWidth
    height: root.dragging ? surface.height : root.contentHeight
  }
  exclusionMode: ExclusionMode.Ignore
  exclusiveZone: 0
  WlrLayershell.layer: WlrLayer.Overlay
  WlrLayershell.namespace: "omarchy-siliscope"
  WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
  onOpenChanged: {
    if (open) positionAtAnchor()
    else { pinned = false; dragging = false }
    syncCoordinator()
  }
  onPinnedChanged: syncCoordinator()
  onContentWidthChanged: if (open) moveTo(positionX, positionY)
  onContentHeightChanged: if (open) moveTo(positionX, positionY)

  HyprlandFocusGrab {
    active: root.open && !root.pinned
    windows: root.anchorWindow ? [root, root.anchorWindow] : [root]
    onCleared: if (root.open && !root.pinned) root.close()
  }

  Item {
    id: surface
    anchors.fill: parent
    BorderSurface {
      id: card
      x: root.positionX
      y: root.positionY
      width: root.contentWidth
      height: root.contentHeight
      color: root.backgroundColor
      borderSpec: root.borderSpec
      padding: root.padding
      radius: Style.cornerRadius
      opacity: root.open ? 1 : 0
      Behavior on opacity { NumberAnimation { duration: Style.duration(140); easing.type: Easing.OutCubic } }
      Item {
        id: contentHolder
        anchors.fill: parent
        anchors.topMargin: card.contentTopInset
        anchors.rightMargin: card.contentRightInset
        anchors.bottomMargin: card.contentBottomInset
        anchors.leftMargin: card.contentLeftInset
      }
    }
  }
}

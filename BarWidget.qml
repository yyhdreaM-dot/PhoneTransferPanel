import QtQuick
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Ui

// One bar icon for the PhoneTransferPanel receiver. Left click opens the
// details panel; middle click starts or stops receiving; right click brings
// the app window back. The receiver state comes from PhoneTransferPanel's
// private Unix socket, so the shell never spawns a process just to poll.
BarWidget {
  id: root
  moduleName: "io.github.dartist.phone-transfer"

  readonly property string binary: "phonetransferpanel"
  readonly property string socketPath: {
    var runtime = Quickshell.env("XDG_RUNTIME_DIR")
    return runtime ? runtime + "/PhoneTransferPanel.sock" : ""
  }
  readonly property int refreshSeconds: Math.max(2, Number(setting("refreshIntervalSec", 4)))

  property var status: ({
    app: "PhoneTransferPanel",
    appRunning: false,
    running: false,
    port: 8877,
    url: "",
    saveDirectory: "",
    lastFile: "",
    lastFileSize: 0,
    receivedCount: 0,
    lastError: "",
    qrPath: ""
  })
  property bool appOnline: false
  property bool awaitingStatus: false
  property bool gotStatus: false

  readonly property bool receiving: appOnline && status.running === true
  readonly property string receiverUrl: receiving ? String(status.url || "") : ""
  readonly property string tooltip: !appOnline
    ? "Phone Transfer · app not running"
    : receiving
      ? "Phone Transfer · " + receiverUrl
      : "Phone Transfer · receiver stopped"

  function refreshStatus() {
    if (socketPath === "" || awaitingStatus || statusSocket.connected)
      return
    awaitingStatus = true
    gotStatus = false
    statusSocket.connected = true
    statusWatchdog.restart()
  }

  function applyStatus(message) {
    var text = String(message || "").trim()
    if (text === "")
      return

    awaitingStatus = false
    gotStatus = true
    statusWatchdog.stop()
    if (statusSocket.connected)
      statusSocket.connected = false

    try {
      var parsed = JSON.parse(text)
      if (!parsed || String(parsed.app || "") !== "PhoneTransferPanel")
        throw new Error("unexpected status payload")
      status = parsed
      appOnline = parsed.appRunning === true
    } catch (error) {
      console.warn("phone-transfer: could not read receiver status:", error)
      appOnline = false
    }
  }

  function markOffline() {
    statusWatchdog.stop()
    awaitingStatus = false
    gotStatus = false
    appOnline = false
    if (statusSocket.connected)
      statusSocket.connected = false
  }

  function run(command) {
    if (command === "launch")
      Quickshell.execDetached([binary, "--start", "--background"])
    else
      Quickshell.execDetached([binary, "--" + command])

    actionRefreshA.restart()
    actionRefreshB.restart()
  }

  // ---- Panel lifecycle; forwarded by the bar and by shell IPC. -------------
  readonly property bool opened: panelLoader.item ? panelLoader.item.opened === true : false
  readonly property bool popoutSwitchClosing: panelLoader.item
    ? panelLoader.item.popoutSwitchClosing === true : false

  function open() {
    if (panelLoader.item) panelLoader.item.open()
  }

  function close() {
    if (panelLoader.item) panelLoader.item.close()
  }

  function togglePanel() {
    if (panelLoader.item) panelLoader.item.toggle()
  }

  function closeForPopoutSwitch() {
    if (panelLoader.item) panelLoader.item.closeForPopoutSwitch()
  }

  function injectPanel() {
    var target = panelLoader.item
    if (!target)
      return
    if ("bar" in target) target.bar = bar
    if ("settings" in target) target.settings = settings
    if ("anchorItem" in target) target.anchorItem = button
    if ("hostWidget" in target) target.hostWidget = root
  }

  onBarChanged: injectPanel()
  onSettingsChanged: injectPanel()

  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  Socket {
    id: statusSocket
    path: root.socketPath

    parser: SplitParser {
      splitMarker: "\n"
      onRead: function(line) { root.applyStatus(line) }
    }

    onConnectionStateChanged: {
      if (!connected) return
      write("status\n")
      flush()
    }

    onError: function(error) {
      // A server that replies and then closes can emit a late disconnect
      // error; do not let that undo the good reply that just arrived.
      if (!root.gotStatus)
        root.markOffline()
    }
  }

  Timer {
    id: statusWatchdog
    interval: 1500
    onTriggered: {
      if (root.awaitingStatus && !root.gotStatus)
        root.markOffline()
    }
  }

  Timer {
    interval: root.refreshSeconds * 1000
    running: true
    repeat: true
    triggeredOnStart: true
    onTriggered: root.refreshStatus()
  }

  Timer {
    id: actionRefreshA
    interval: 500
    onTriggered: root.refreshStatus()
  }

  Timer {
    id: actionRefreshB
    interval: 1600
    onTriggered: root.refreshStatus()
  }

  BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: "\uf019"
    foreground: {
      var base = root.bar ? root.bar.foreground : Color.foreground
      if (!root.appOnline) return Qt.darker(base, 1.9)
      return root.receiving ? Color.accent : base
    }
    tooltipText: root.tooltip

    onPressed: function(mouseButton) {
      if (mouseButton === Qt.MiddleButton) {
        if (!root.appOnline) root.run("launch")
        else root.run(root.receiving ? "stop" : "start")
      } else if (mouseButton === Qt.RightButton) {
        root.run("show")
      } else {
        root.togglePanel()
      }
    }
  }

  Loader {
    id: panelLoader
    active: true
    source: Qt.resolvedUrl("Panel.qml")
    visible: false
    onLoaded: {
      root.injectPanel()
      Qt.callLater(root.injectPanel)
    }
  }

  ShellIpc {
    target: root.moduleName

    function open(): void { root.open() }
    function close(): void { root.close() }
    function toggle(): void { root.togglePanel() }
    function refresh(): void { root.refreshStatus() }
    function start(): void { root.run("start") }
    function stop(): void { root.run("stop") }
    function show(): void { root.run("show") }
  }
}

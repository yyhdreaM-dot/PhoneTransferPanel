import QtQuick
import Quickshell
import qs.Commons
import qs.Ui

// Details popup for the Phone Transfer bar widget. The bar widget owns the
// socket poll and command dispatch; this panel only renders what it reports.
Panel {
  id: root
  moduleName: "io.github.dartist.phone-transfer"
  ipcTarget: "io.github.dartist.phone-transfer"
  manageIpc: false

  property var anchorItem: null
  property var hostWidget: null
  readonly property var barIdentity: hostWidget || root

  readonly property color foreground: bar ? bar.foreground : Color.foreground
  readonly property color dim: Qt.darker(foreground, 1.55)
  readonly property string fontFamily: bar ? bar.fontFamily : Style.font.family

  readonly property var status: hostWidget ? (hostWidget.status || ({})) : ({})
  readonly property bool online: hostWidget ? hostWidget.appOnline === true : false
  readonly property bool receiving: online && status.running === true
  readonly property int port: Number(status.port || 8877)
  readonly property string receiverUrl: receiving ? String(status.url || "") : ""
  readonly property string saveDirectory: String(status.saveDirectory || "")
  readonly property string lastFile: String(status.lastFile || "")
  readonly property real lastFileSize: Number(status.lastFileSize || 0)
  readonly property int receivedCount: Number(status.receivedCount || 0)
  readonly property string lastError: String(status.lastError || "")
  readonly property string qrPath: receiving ? String(status.qrPath || "") : ""
  readonly property string qrSource: qrPath !== ""
    ? Util.fileUrl(qrPath) + "?url=" + encodeURIComponent(receiverUrl)
    : ""

  readonly property string homePath: Quickshell.env("HOME") || ""
  readonly property string shortSaveDirectory: {
    var path = saveDirectory
    if (homePath !== "" && path.indexOf(homePath) === 0)
      return "~" + path.slice(homePath.length)
    return path
  }

  readonly property string stateLabel: !online ? "OFFLINE" : receiving ? "LIVE" : "STOPPED"
  readonly property color stateColor: receiving ? Color.accent : dim
  readonly property string statusLine: !online
    ? "PhoneTransferPanel is not running"
    : receiving
      ? "Listening on port " + port
      : "Receiver is stopped"
  readonly property string statusDetail: !online
    ? "Start launches the app in the background"
    : receiving
      ? (shortSaveDirectory !== "" ? "Saving to " + shortSaveDirectory : "Ready for uploads")
      : "Start when you are ready to receive"

  property bool copied: false

  function open() {
    if (hostWidget) hostWidget.refreshStatus()
    controller.show()
  }

  function close() {
    controller.hide()
  }

  function toggle() {
    opened ? close() : open()
  }

  function refresh() {
    if (hostWidget) hostWidget.refreshStatus()
  }

  function run(command) {
    if (hostWidget) {
      hostWidget.run(command)
      return
    }
    if (command === "launch")
      Quickshell.execDetached(["phonetransferpanel", "--start", "--background"])
    else
      Quickshell.execDetached(["phonetransferpanel", "--" + command])
  }

  function primaryAction() {
    if (!online) run("launch")
    else run(receiving ? "stop" : "start")
  }

  function copyUrl() {
    if (receiverUrl === "") return
    Quickshell.clipboardText = receiverUrl
    copied = true
    copiedTimer.restart()
  }

  function openSaveFolder() {
    if (saveDirectory !== "")
      Quickshell.execDetached(["xdg-open", saveDirectory])
  }

  function formatBytes(bytes) {
    var value = Number(bytes) || 0
    if (value < 1024) return value + " B"
    var units = ["KB", "MB", "GB", "TB"]
    var unit = -1
    do {
      value /= 1024
      unit++
    } while (value >= 1024 && unit < units.length - 1)
    return (value >= 10 ? value.toFixed(0) : value.toFixed(1)) + " " + units[unit]
  }

  function sessionFilesText() {
    return receivedCount + (receivedCount === 1 ? " file this session" : " files this session")
  }

  onOpenedChanged: if (opened) refresh()

  Timer {
    id: copiedTimer
    interval: 1600
    onTriggered: root.copied = false
  }

  KeyboardPanel {
    id: panel
    anchorItem: root.anchorItem
    owner: root.barIdentity
    bar: root.bar
    open: root.opened
    centerOnBar: false
    focusTarget: panel.loadedContent
    contentWidth: panel.fittedContentWidth(Style.space(400))
    contentHeight: panel.fittedContentHeight(panel.loadedContentHeight)

    content: PanelKeyCatcher {
      id: keyCatcher
      implicitHeight: contentColumn.implicitHeight
      anchors.fill: parent

      onCloseRequested: root.close()
      onTextKey: function(text) {
        if (text === "r" || text === "R") root.refresh()
        else if (text === "s" || text === "S") root.primaryAction()
      }

      Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: contentColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        Column {
          id: contentColumn
          width: scroll.width
          spacing: Style.space(12)

          PanelHero {
            width: parent.width
            foreground: root.foreground
            fontFamily: root.fontFamily
            title: "Phone Transfer"
            meta: "Phone to desktop"
            detail: root.stateLabel
            iconComponent: Component {
              Text {
                text: "\uf019"
                color: root.stateColor
                font.family: root.fontFamily
                font.pixelSize: Style.font.display
              }
            }
          }

          PanelSeparator { foreground: root.foreground }

          Item {
            width: parent.width
            height: Math.max(statusColumn.implicitHeight, statusButtons.height)

            Rectangle {
              id: statusDot
              width: Style.space(8)
              height: width
              radius: width / 2
              color: root.stateColor
              anchors.left: parent.left
              anchors.verticalCenter: parent.verticalCenter
            }

            Column {
              id: statusColumn
              anchors.left: statusDot.right
              anchors.leftMargin: Style.space(8)
              anchors.right: statusButtons.left
              anchors.rightMargin: Style.space(8)
              anchors.verticalCenter: parent.verticalCenter
              spacing: Style.space(2)

              Text {
                width: parent.width
                text: root.statusLine
                textFormat: Text.PlainText
                color: root.foreground
                font.family: root.fontFamily
                font.pixelSize: Style.font.body
                font.bold: true
                elide: Text.ElideRight
              }

              Text {
                width: parent.width
                text: root.statusDetail
                textFormat: Text.PlainText
                color: root.dim
                font.family: root.fontFamily
                font.pixelSize: Style.font.bodySmall
                elide: Text.ElideMiddle
              }
            }

            Row {
              id: statusButtons
              anchors.right: parent.right
              anchors.verticalCenter: parent.verticalCenter
              spacing: Style.space(4)

              PanelActionButton {
                id: refreshButton
                iconText: "\uf021"
                tooltipText: "Refresh status"
                foreground: root.foreground
                fontFamily: root.fontFamily
                onClicked: root.refresh()
              }

              // Quits the app, which stops the HTTP server and releases the
              // port immediately instead of leaving it listening.
              PanelActionButton {
                id: quitButton
                iconText: "\uf011"
                tooltipText: root.online
                  ? "Quit PhoneTransferPanel and release port " + root.port
                  : "Quit PhoneTransferPanel"
                foreground: root.foreground
                fontFamily: root.fontFamily
                onClicked: {
                  root.run("quit")
                  root.close()
                }
              }
            }
          }

          Item {
            width: parent.width
            height: root.receiving ? qrCard.height : qrPlaceholder.height

            Rectangle {
              id: qrCard
              visible: root.receiving
              width: Math.min(Style.space(240), parent.width)
              height: width
              anchors.horizontalCenter: parent.horizontalCenter
              radius: Style.cornerRadius
              color: "white"

              Text {
                anchors.centerIn: parent
                visible: qrImage.status === Image.Error
                text: "QR unavailable"
                textFormat: Text.PlainText
                color: "#20242c"
                font.family: root.fontFamily
                font.pixelSize: Style.font.body
              }

              Image {
                id: qrImage
                anchors.fill: parent
                anchors.margins: Style.space(14)
                source: root.qrSource
                fillMode: Image.PreserveAspectFit
                smooth: false
                cache: false
                asynchronous: true
              }
            }

            Rectangle {
              id: qrPlaceholder
              visible: !root.receiving
              width: parent.width
              height: Style.space(116)
              radius: Style.cornerRadius
              color: Util.alpha(root.foreground, 0.045)
              border.width: 1
              border.color: Util.alpha(root.foreground, 0.14)

              Column {
                anchors.centerIn: parent
                spacing: Style.space(5)

                Text {
                  anchors.horizontalCenter: parent.horizontalCenter
                  text: "\uf019"
                  color: root.dim
                  font.family: root.fontFamily
                  font.pixelSize: Style.font.display
                }

                Text {
                  anchors.horizontalCenter: parent.horizontalCenter
                  text: root.online
                    ? "Start the receiver to show the QR code"
                    : "Start launches PhoneTransferPanel in the background"
                  textFormat: Text.PlainText
                  color: root.dim
                  font.family: root.fontFamily
                  font.pixelSize: Style.font.bodySmall
                }
              }
            }
          }

          Column {
            visible: root.receiving
            width: parent.width
            spacing: Style.space(4)

            PanelSectionHeader {
              text: "Open on your phone"
              foreground: root.foreground
              fontFamily: root.fontFamily
            }

            Item {
              width: parent.width
              height: Math.max(urlText.implicitHeight, copyButton.height)

              Text {
                id: urlText
                anchors.left: parent.left
                anchors.right: copyButton.left
                anchors.rightMargin: Style.space(6)
                anchors.verticalCenter: parent.verticalCenter
                text: root.receiverUrl
                textFormat: Text.PlainText
                color: root.foreground
                font.family: root.fontFamily
                font.pixelSize: Style.font.body
                elide: Text.ElideMiddle
              }

              PanelActionButton {
                id: copyButton
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                iconText: root.copied ? "\uf00c" : "\uf0c5"
                tooltipText: root.copied ? "Copied" : "Copy URL"
                foreground: root.copied ? Color.accent : root.foreground
                fontFamily: root.fontFamily
                onClicked: root.copyUrl()
              }
            }
          }

          PanelSeparator {
            visible: root.online
            foreground: root.foreground
          }

          Column {
            visible: root.online
            width: parent.width
            spacing: Style.space(2)

            PanelSectionHeader {
              text: "Last received"
              foreground: root.foreground
              fontFamily: root.fontFamily
            }

            Text {
              width: parent.width
              text: root.lastFile !== "" ? root.lastFile : "No files received yet"
              textFormat: Text.PlainText
              color: root.lastFile !== "" ? root.foreground : root.dim
              font.family: root.fontFamily
              font.pixelSize: Style.font.body
              elide: Text.ElideMiddle
            }

            Text {
              visible: root.lastFile !== ""
              width: parent.width
              text: root.formatBytes(root.lastFileSize) + " · " + root.sessionFilesText()
              textFormat: Text.PlainText
              color: root.dim
              font.family: root.fontFamily
              font.pixelSize: Style.font.bodySmall
              elide: Text.ElideRight
            }

            Text {
              visible: root.lastError !== ""
              width: parent.width
              text: "Last error: " + root.lastError
              textFormat: Text.PlainText
              color: Color.urgent
              font.family: root.fontFamily
              font.pixelSize: Style.font.bodySmall
              wrapMode: Text.WordWrap
            }
          }

          Button {
            width: parent.width
            text: root.receiving ? "Stop receiver" : "Start receiver"
            iconText: root.receiving ? "\uf04d" : "\uf04b"
            foreground: root.foreground
            accent: Color.accent
            fontFamily: root.fontFamily
            bordered: true
            onClicked: root.primaryAction()
          }

          Row {
            width: parent.width
            spacing: Style.space(8)

            Button {
              width: Math.floor((parent.width - parent.spacing) / 2)
              text: "Open app"
              iconText: "\uf08e"
              foreground: root.foreground
              fontFamily: root.fontFamily
              bordered: true
              enabled: root.online
              opacity: enabled ? 1.0 : 0.45
              onClicked: {
                root.close()
                root.run("show")
              }
            }

            Button {
              width: Math.floor((parent.width - parent.spacing) / 2)
              text: "Save folder"
              iconText: "\uf07b"
              foreground: root.foreground
              fontFamily: root.fontFamily
              bordered: true
              enabled: root.online && root.saveDirectory !== ""
              opacity: enabled ? 1.0 : 0.45
              onClicked: root.openSaveFolder()
            }
          }

          Text {
            width: parent.width
            text: root.online
              ? "Port " + root.port + " · uploads only · same Wi-Fi"
              : "AUR package: phonetransferpanel · port " + root.port
            textFormat: Text.PlainText
            color: root.dim
            font.family: root.fontFamily
            font.pixelSize: Style.font.caption
            wrapMode: Text.WordWrap
          }
        }
      }
    }
  }
}

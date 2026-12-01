# PhoneTransferPanel

A lightweight Qt 6 Widgets LAN receiver for Omarchy / Hyprland. It embeds a
small HTTP server, shows a QR code and the LAN URL, and accepts files uploaded
from a phone browser. No app is required on the phone and the computer's file
system is never exposed. Every launch generates a random access token, so a
link only works while it is current.

The same repository is also an Omarchy bar-widget plugin. The widget shows the
receiver status and QR code, and can start or stop the receiver without opening
the main window.

![Phone Transfer Omarchy panel](preview.png)

## Features

- One embedded upload page (HTML/CSS/JS compiled into the binary).
- Random 16-character access token (upper case, lower case, digits) generated
  on every launch; the QR code and copy button carry it automatically.
- A refresh button issues a new token immediately and invalidates old links.
- Per-file limit of 500 MB, per-batch limit of 2 GB, and a 2 GB aggregate
  quota for each receiving session.
- Automatic date archiving: uploads go to `YYYY-MM-DD` subfolders.
- Omarchy desktop notification for every file that is saved.
- Configurable upload rate limit so large transfers do not saturate Wi-Fi.
- Auto-detects a private Wi-Fi/Ethernet IPv4 address; the QR code encodes the
  receiver URL.
- Configurable destination, defaulting to `~/Downloads`.
- Upload history in the window and in the system tray.
- Close/minimize to the tray; the receiver keeps listening in the background.
- Follows the active Omarchy theme (`colors.toml`) live.
- Upload-only HTTP surface: only `GET /`, `GET /favicon.ico` and
  `POST /upload` exist. Every other path is a 404. The page and the upload
  route both require the current token.

## Build

Requirements: CMake 3.21+, Qt 6.5+ (Core, Gui, Network, Widgets) and a C++17
compiler. QZXing is vendored under `third_party/qzxing`; only its QR encoder is
compiled.

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release -j"$(nproc)"
./build-release/phonetransferpanel
```

The app starts the receiver automatically on TCP port **8877** and allows only
one running instance. Launching it again brings the existing window back from
the tray instead of starting a second server that would fail to bind the port.

## Install

### Arch / AUR

```bash
yay -S phonetransferpanel
```

The package installs the `phonetransferpanel` binary, the desktop entry, the
icon and AppStream metadata. The app is then available from the launcher and
from the command line.

### From source

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build-release -j"$(nproc)"
cmake --install build-release
```

Make sure `~/.local/bin` is in `PATH`. The Omarchy bar widget calls the
`phonetransferpanel` command.

## Using it

1. Connect the phone and the computer to the same Wi-Fi network.
2. Start PhoneTransferPanel and scan the QR code, or open the displayed URL,
   for example `http://192.168.0.7:8877/?t=K7pQ2mXa9Rtv4Bns`. The `t` value is
   the current access token; a link without it is rejected with a 403 page.
3. Choose one or more files, then send them.

By default files are saved in a dated folder, for example
`~/Downloads/2026-11-29/photo.jpg`. If a file with the same name already
exists, a numeric suffix is added (`photo (1).jpg`) and nothing is overwritten.
A batch is all-or-nothing: if any part fails, or the receiver stops during the
upload, every file already written for that batch is removed.

If a link is forwarded or leaked, press **刷新** next to the token. The app
generates a new token instantly, the QR code and copied URL update, and every
old link stops working. The token also rotates whenever the receiver starts or
stops, and on every app launch. It is kept in memory only and never written to
the settings file.

Starting the receiver also resets the 2 GB session quota. Stop and start the
receiver to accept more files after the quota is full.

The top-right **×** keeps its current meaning while the receiver is active:
it hides the window to the tray and the receiver keeps listening. After the
receiver has been stopped with the toggle button, **×** quits the application
completely. **退出** in the tray menu always quits and stops the server.

## Receive options

The panel has three options, saved with the rest of the settings:

| Option | Default | Behaviour |
| --- | --- | --- |
| Date folders | On | Save into a `YYYY-MM-DD` subfolder of the receive directory. |
| Receive notification | On | Send an Omarchy notification after each saved file. |
| Upload rate limit | 10 MB/s | Throttle the HTTP stream; `不限速` disables the limit. |

The rate limit is applied while streaming, so a large upload cannot fill the
Wi-Fi link even when the phone ignores backpressure. The limit is per
connection and is enforced independently of `Content-Length`.

Notifications use `omarchy-notification-send` when it is available (the Omarchy
shell owns `org.freedesktop.Notifications`). On systems without that helper the
app falls back to a tray notification.

## Omarchy bar widget

The repository root is the plugin folder: `manifest.json`, `BarWidget.qml` and
`Panel.qml` sit next to the application sources. Install it from the public
repository:

```bash
omarchy plugin add https://github.com/yyhdreaM-dot/PhoneTransferPanel.git --enable
```

The widget polls the running app over its private Unix socket, so it does not
start extra processes. It shows the receiver state, LAN URL, QR code, last
saved file and last error, and offers start, stop, open-panel and
open-folder controls. The power button in the panel's top-right corner quits
the app, which stops the HTTP server and releases port 8877 immediately. If the app is not running, the panel offers a start
button that launches it in the background.

Remove the widget with:

```bash
omarchy plugin remove io.github.dartist.phone-transfer
```

The widget is listed in the Omarchy community marketplace as
**Phone Transfer** (`io.github.dartist.phone-transfer`).

## Firewall

UFW is enabled on some Omarchy installations, and its default policy blocks
inbound connections. If the phone cannot open the page, allow the receiver
port for your LAN. For the common `192.168.0.0/24` subnet:

```bash
sudo ufw allow from 192.168.0.0/24 to any port 8877 proto tcp
```

If the phone still cannot connect, verify that both devices use the same SSID
and that the router does not enable client/AP isolation. A visitor network or
VPN on the phone can also prevent access to local addresses.

## Security notes

- The server binds only to IPv4 and serves no files from disk; the upload page
  is a compile-time string.
- Uploaded filenames are sanitized: path components are stripped, control
  characters are removed, and existing files are never overwritten (a numeric
  suffix is added).
- A batch is all-or-nothing. If any part fails, or the receiver stops during an
  upload, every file already written for that batch is removed, including an
  empty date folder created for that batch.
- Authenticated uploads: every request must present the current 16-character
  token. Requests without it get a 403 page or JSON error and no bytes are
  written.
- Limits are enforced while streaming, not just from the HTTP `Content-Length`:
  500 MB per file, 2 GB per batch, and 2 GB per receiving session.
- The token is compared in constant time and rotates on every start, stop and
  app launch, so an old link cannot be reused.
- Requests use `QSaveFile` and stream in chunks, so large files are not held in
  memory. The optional rate limit adds backpressure instead of buffering.
- Response headers deny framing, caching and MIME sniffing, and restrict the
  page with a Content-Security-Policy.

This is a trusted-LAN tool, not a public-internet file server. The token keeps
casual same-network senders out, but the connection is plain HTTP: anyone who
can observe the link (for example on a shared or compromised Wi-Fi) can reuse
it until you refresh the token.

## License

PhoneTransferPanel is released under the MIT license (see `LICENSE`).

QR encoding uses [QZXing](https://github.com/ftylitak/qzxing) v3.3.0
(Apache-2.0), vendored in `third_party/qzxing` with its upstream license. Only
the encoder subset is built.

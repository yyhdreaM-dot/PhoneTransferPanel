#pragma once

// The upload page is deliberately embedded in the binary: the HTTP server
// has exactly one static page and no access to the local filesystem.
//
// Its visual language is pure CSS (no images, fonts or CDN requests), so it
// remains sharp and fast on a phone on the same Wi-Fi.
inline constexpr char kUploadPage[] = R"PHONETRANSFER(<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="theme-color" content="#05070c">
<meta name="color-scheme" content="dark">
<title>PHONE TRANSFER // 局域网投递</title>
<style>
:root {
  --bg: #05070c;
  --panel: rgba(9, 15, 24, .88);
  --panel-solid: #0b111b;
  --line: rgba(94, 234, 212, .22);
  --line-strong: rgba(94, 234, 212, .52);
  --cyan: #63f5d7;
  --pink: #ff73b8;
  --lime: #d8ff71;
  --text: #e9fbf7;
  --muted: #7e949e;
  --danger: #ff8290;
  --mono: "JetBrains Mono", "Cascadia Code", "SFMono-Regular", "Noto Sans Mono CJK SC", monospace;
  --sans: "Inter", "Noto Sans SC", "PingFang SC", "Microsoft YaHei", sans-serif;
}
* { box-sizing: border-box; }
[hidden] { display: none !important; }
html { min-height: 100%; background: var(--bg); }
body {
  min-height: 100vh;
  margin: 0;
  color: var(--text);
  background:
    radial-gradient(900px 560px at 8% -12%, rgba(99, 245, 215, .15), transparent 60%),
    radial-gradient(780px 600px at 102% 28%, rgba(255, 115, 184, .11), transparent 64%),
    linear-gradient(180deg, #070b13 0%, var(--bg) 55%, #04060a 100%);
  font-family: var(--sans);
  -webkit-font-smoothing: antialiased;
  overflow-x: hidden;
}
body::before {
  content: "";
  position: fixed;
  inset: 0;
  pointer-events: none;
  background-image:
    linear-gradient(rgba(99, 245, 215, .045) 1px, transparent 1px),
    linear-gradient(90deg, rgba(99, 245, 215, .045) 1px, transparent 1px);
  background-size: 42px 42px;
  mask-image: radial-gradient(ellipse at 50% 20%, #000 15%, transparent 80%);
  -webkit-mask-image: radial-gradient(ellipse at 50% 20%, #000 15%, transparent 80%);
}
body::after {
  content: "";
  position: fixed;
  inset: 0;
  pointer-events: none;
  opacity: .12;
  background: repeating-linear-gradient(180deg, transparent 0 3px, rgba(255,255,255,.06) 3px 4px);
  mix-blend-mode: soft-light;
}
.shell {
  position: relative;
  z-index: 1;
  width: min(100%, 760px);
  margin: 0 auto;
  padding: max(22px, env(safe-area-inset-top)) 18px max(28px, env(safe-area-inset-bottom));
}
.topbar {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 16px;
  padding-bottom: 22px;
  border-bottom: 1px solid var(--line);
}
.brand {
  display: flex;
  align-items: center;
  gap: 11px;
  font-family: var(--mono);
  font-size: 12px;
  font-weight: 700;
  letter-spacing: .13em;
}
.brand-mark {
  width: 30px;
  height: 30px;
  display: grid;
  place-items: center;
  color: var(--bg);
  background: var(--cyan);
  font-size: 18px;
  font-weight: 900;
  clip-path: polygon(0 0, 100% 0, 100% 72%, 72% 100%, 0 100%);
  box-shadow: 0 0 22px rgba(99, 245, 215, .28);
}
.online {
  display: inline-flex;
  align-items: center;
  gap: 7px;
  color: var(--cyan);
  font-family: var(--mono);
  font-size: 10px;
  letter-spacing: .12em;
  text-transform: uppercase;
  white-space: nowrap;
}
.online::before {
  content: "";
  width: 6px;
  height: 6px;
  border-radius: 50%;
  background: var(--cyan);
  box-shadow: 0 0 10px var(--cyan);
  animation: breathe 2.4s ease-in-out infinite;
}
.hero { padding: 42px 0 28px; }
.kicker {
  margin: 0 0 16px;
  color: var(--pink);
  font-family: var(--mono);
  font-size: 11px;
  letter-spacing: .14em;
  text-transform: uppercase;
}
h1 {
  margin: 0;
  max-width: 680px;
  font-family: var(--sans);
  font-size: clamp(44px, 11vw, 78px);
  font-weight: 900;
  line-height: .98;
  letter-spacing: -.055em;
}
h1 .glow {
  color: var(--cyan);
  text-shadow: 0 0 18px rgba(99, 245, 215, .34), 0 0 70px rgba(99, 245, 215, .13);
}
.lede {
  max-width: 500px;
  margin: 22px 0 0;
  color: var(--muted);
  font-size: 15px;
  line-height: 1.8;
}
.specs {
  display: grid;
  grid-template-columns: repeat(3, 1fr);
  gap: 1px;
  margin: 26px 0 0;
  background: var(--line);
  border: 1px solid var(--line);
}
.spec {
  min-width: 0;
  padding: 11px 12px;
  background: rgba(5, 8, 13, .74);
}
.spec span {
  display: block;
  color: var(--muted);
  font-family: var(--mono);
  font-size: 9px;
  letter-spacing: .14em;
  text-transform: uppercase;
}
.spec strong {
  display: block;
  overflow: hidden;
  margin-top: 5px;
  color: var(--text);
  font-family: var(--mono);
  font-size: 11px;
  font-weight: 600;
  letter-spacing: .04em;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.dropzone {
  position: relative;
  display: block;
  margin-top: 24px;
  padding: 36px 22px;
  overflow: hidden;
  background: linear-gradient(145deg, rgba(14, 26, 36, .82), rgba(6, 10, 17, .92));
  border: 1px dashed var(--line-strong);
  cursor: pointer;
  transition: border-color .18s ease, background .18s ease, transform .18s ease;
  -webkit-tap-highlight-color: transparent;
}
.dropzone:hover, .dropzone.is-drag, .dropzone:focus-within {
  border-color: var(--cyan);
  background: linear-gradient(145deg, rgba(18, 39, 46, .92), rgba(6, 12, 19, .96));
}
.dropzone.is-drag { transform: translateY(-2px); }
.dropzone::before {
  content: "";
  position: absolute;
  top: 0;
  left: -50%;
  width: 40%;
  height: 1px;
  background: linear-gradient(90deg, transparent, var(--cyan), transparent);
  animation: scan 4.8s linear infinite;
}
.corner {
  position: absolute;
  width: 13px;
  height: 13px;
  border-color: var(--cyan);
  border-style: solid;
  opacity: .8;
  pointer-events: none;
}
.c1 { top: 8px; left: 8px; border-width: 1px 0 0 1px; }
.c2 { top: 8px; right: 8px; border-width: 1px 1px 0 0; }
.c3 { bottom: 8px; left: 8px; border-width: 0 0 1px 1px; }
.c4 { bottom: 8px; right: 8px; border-width: 0 1px 1px 0; }
.drop-icon {
  width: 58px;
  height: 58px;
  display: grid;
  place-items: center;
  margin: 0 auto 17px;
  color: var(--cyan);
  border: 1px solid var(--line-strong);
  border-radius: 50%;
  font-family: var(--mono);
  font-size: 25px;
  box-shadow: inset 0 0 22px rgba(99, 245, 215, .08), 0 0 28px rgba(99, 245, 215, .08);
}
.drop-title {
  font-size: 18px;
  font-weight: 800;
  letter-spacing: -.015em;
  text-align: center;
}
.drop-sub {
  margin-top: 7px;
  color: var(--muted);
  font-family: var(--mono);
  font-size: 10px;
  letter-spacing: .05em;
  text-align: center;
}
#file-input {
  position: absolute;
  width: 1px;
  height: 1px;
  opacity: 0;
  pointer-events: none;
}
.queue { margin-top: 18px; border: 1px solid var(--line); background: var(--panel); }
.queue-head {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 12px;
  padding: 12px 14px;
  border-bottom: 1px solid var(--line);
  color: var(--muted);
  font-family: var(--mono);
  font-size: 10px;
  letter-spacing: .11em;
  text-transform: uppercase;
}
.text-button {
  padding: 0;
  color: var(--muted);
  background: none;
  border: 0;
  font: inherit;
  letter-spacing: inherit;
  cursor: pointer;
}
.text-button:hover { color: var(--pink); }
.file-list {
  margin: 0;
  padding: 0;
  list-style: none;
  max-height: 230px;
  overflow: auto;
}
.file-item {
  display: grid;
  grid-template-columns: 30px minmax(0, 1fr) auto 28px;
  align-items: center;
  gap: 10px;
  padding: 11px 13px;
  border-bottom: 1px solid rgba(94, 234, 212, .09);
}
.file-item:last-child { border-bottom: 0; }
.file-index {
  color: var(--cyan);
  font-family: var(--mono);
  font-size: 10px;
  letter-spacing: .04em;
}
.file-name {
  overflow: hidden;
  font-size: 13px;
  line-height: 1.45;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.file-size {
  color: var(--muted);
  font-family: var(--mono);
  font-size: 10px;
  white-space: nowrap;
}
.remove {
  width: 25px;
  height: 25px;
  display: grid;
  place-items: center;
  padding: 0;
  color: var(--muted);
  background: transparent;
  border: 1px solid transparent;
  font-family: var(--mono);
  font-size: 15px;
  cursor: pointer;
}
.remove:hover { color: var(--danger); border-color: rgba(255, 130, 144, .35); }
.meter-wrap { padding: 13px 14px 15px; }
.meter {
  height: 3px;
  overflow: hidden;
  background: rgba(126, 148, 158, .17);
}
.meter-fill {
  width: 0;
  height: 100%;
  background: linear-gradient(90deg, var(--cyan), var(--pink));
  box-shadow: 0 0 12px rgba(99, 245, 215, .5);
  transition: width .2s ease;
}
.total-row {
  display: flex;
  justify-content: space-between;
  gap: 12px;
  margin-top: 9px;
  color: var(--muted);
  font-family: var(--mono);
  font-size: 10px;
  letter-spacing: .03em;
}
.total-row strong { color: var(--text); font-weight: 600; }
.send {
  position: relative;
  width: 100%;
  margin-top: 14px;
  padding: 18px 20px;
  color: #04110f;
  background: var(--cyan);
  border: 0;
  clip-path: polygon(0 0, calc(100% - 18px) 0, 100% 18px, 100% 100%, 18px 100%, 0 calc(100% - 18px));
  font-family: var(--mono);
  font-size: 12px;
  font-weight: 800;
  letter-spacing: .12em;
  text-transform: uppercase;
  cursor: pointer;
  transition: background .18s ease, opacity .18s ease;
}
.send:hover { background: #a4ffec; }
.send:disabled { color: var(--muted); background: rgba(126, 148, 158, .16); cursor: not-allowed; }
.progress-card {
  margin-top: 18px;
  padding: 19px;
  background: var(--panel);
  border: 1px solid var(--line-strong);
  box-shadow: 0 0 42px rgba(99, 245, 215, .07);
}
.progress-top {
  display: flex;
  align-items: baseline;
  justify-content: space-between;
  gap: 16px;
}
.progress-label {
  color: var(--cyan);
  font-family: var(--mono);
  font-size: 10px;
  letter-spacing: .13em;
  text-transform: uppercase;
}
.progress-percent {
  color: var(--text);
  font-family: var(--mono);
  font-size: 31px;
  font-weight: 700;
  letter-spacing: -.05em;
}
.upload-meter { height: 4px; margin-top: 16px; overflow: hidden; background: rgba(126,148,158,.18); }
.upload-meter span {
  display: block;
  width: 0;
  height: 100%;
  background: linear-gradient(90deg, var(--cyan), var(--pink));
  box-shadow: 0 0 14px var(--cyan);
  transition: width .15s linear;
}
.progress-bytes { margin-top: 10px; color: var(--muted); font-family: var(--mono); font-size: 10px; }
.done-card {
  margin-top: 24px;
  padding: 38px 22px;
  text-align: center;
  background: var(--panel);
  border: 1px solid var(--line-strong);
}
.done-glyph {
  width: 62px;
  height: 62px;
  display: grid;
  place-items: center;
  margin: 0 auto 18px;
  color: var(--bg);
  background: var(--cyan);
  border-radius: 50%;
  font-size: 29px;
  box-shadow: 0 0 36px rgba(99, 245, 215, .28);
}
.done-card h2 { margin: 0; font-size: 25px; letter-spacing: -.03em; }
.done-card p { margin: 10px 0 22px; color: var(--muted); font-size: 13px; line-height: 1.7; }
.secondary {
  padding: 12px 18px;
  color: var(--cyan);
  background: transparent;
  border: 1px solid var(--line-strong);
  font-family: var(--mono);
  font-size: 11px;
  letter-spacing: .08em;
  cursor: pointer;
}
.secondary:hover { background: rgba(99, 245, 215, .08); }
.foot {
  display: flex;
  justify-content: space-between;
  gap: 18px;
  margin-top: 28px;
  padding-top: 16px;
  border-top: 1px solid var(--line);
  color: var(--muted);
  font-family: var(--mono);
  font-size: 9px;
  line-height: 1.7;
  letter-spacing: .03em;
}
.foot .safe { color: var(--cyan); white-space: nowrap; }
dialog {
  width: min(calc(100% - 32px), 440px);
  padding: 0;
  color: var(--text);
  background: var(--panel-solid);
  border: 1px solid var(--line-strong);
  box-shadow: 0 0 70px rgba(99, 245, 215, .16);
}
dialog::backdrop { background: rgba(2, 4, 8, .82); backdrop-filter: blur(5px); }
.modal {
  position: relative;
  padding: 26px 24px 24px;
  background-image: linear-gradient(rgba(99,245,215,.045) 1px, transparent 1px), linear-gradient(90deg, rgba(99,245,215,.045) 1px, transparent 1px);
  background-size: 28px 28px;
}
.modal::before {
  content: "";
  position: absolute;
  top: 0;
  left: 24px;
  width: 52px;
  height: 2px;
  background: var(--pink);
  box-shadow: 0 0 12px var(--pink);
}
.modal-kicker {
  margin: 0 0 12px;
  color: var(--pink);
  font-family: var(--mono);
  font-size: 9px;
  letter-spacing: .14em;
  text-transform: uppercase;
}
.modal h2 { margin: 0; font-size: 25px; letter-spacing: -.03em; }
.modal p { margin: 12px 0 22px; color: var(--muted); font-size: 13px; line-height: 1.8; }
.modal .secondary { width: 100%; }
.noscript { margin: 20px 0; padding: 14px; border: 1px solid var(--danger); color: var(--danger); }
@keyframes scan { from { left: -50%; } to { left: 110%; } }
@keyframes breathe { 0%,100% { opacity: .55; } 50% { opacity: 1; } }
@media (max-width: 520px) {
  .shell { padding-left: 14px; padding-right: 14px; }
  .hero { padding-top: 32px; }
  .specs { grid-template-columns: 1fr; }
  .spec { display: flex; justify-content: space-between; align-items: baseline; gap: 14px; }
  .spec strong { margin-top: 0; }
  .dropzone { padding: 30px 17px; }
  .foot { flex-direction: column; gap: 6px; }
  .file-item { grid-template-columns: 24px minmax(0, 1fr) auto 26px; gap: 8px; }
}
@media (prefers-reduced-motion: reduce) {
  *, *::before, *::after { animation-duration: .001ms !important; animation-iteration-count: 1 !important; transition-duration: .001ms !important; }
}
</style>
</head>
<body>
<main class="shell">
  <header class="topbar">
    <div class="brand"><span class="brand-mark" aria-hidden="true">↓</span> PHONE TRANSFER</div>
    <div class="online">LAN / TOKEN OK</div>
  </header>

  <section class="hero" aria-labelledby="page-title">
    <p class="kicker">// DIRECT UPLINK · NO APP REQUIRED</p>
    <h1 id="page-title">把文件<br><span class="glow">投递到电脑</span></h1>
    <p class="lede">手机与电脑连接同一个 Wi-Fi。选择文件，点击发送，完成。<br>文件只会写入电脑的接收目录，不会开放任何本地浏览入口。</p>
    <div class="specs" aria-label="传输规格">
      <div class="spec"><span>Protocol</span><strong>HTTP / LOCAL</strong></div>
      <div class="spec"><span>Session / file</span><strong>2 GB / 500 MB</strong></div>
      <div class="spec"><span>Files</span><strong>MULTI SELECT</strong></div>
    </div>
  </section>

  <form id="drop-form" novalidate>
    <label class="dropzone" id="dropzone">
      <input id="file-input" type="file" multiple aria-label="选择要发送的文件">
      <i class="corner c1" aria-hidden="true"></i><i class="corner c2" aria-hidden="true"></i>
      <i class="corner c3" aria-hidden="true"></i><i class="corner c4" aria-hidden="true"></i>
      <span class="drop-icon" aria-hidden="true">↓</span>
      <div class="drop-title">点击选择文件</div>
      <div class="drop-sub">可一次选择多个文件 · 单文件上限 500 MB · 每次启动累计上限 2 GB</div>
    </label>

    <section class="queue" id="queue" hidden aria-label="待发送文件">
      <div class="queue-head">
        <span>QUEUE // 待发送</span>
        <button class="text-button" id="clear-files" type="button">清空</button>
      </div>
      <ul class="file-list" id="file-list"></ul>
      <div class="meter-wrap">
        <div class="meter" aria-hidden="true"><div class="meter-fill" id="meter-fill"></div></div>
        <div class="total-row"><span id="total-size">0 B / 2 GB</span><strong id="file-count">0 个文件</strong></div>
      </div>
    </section>

    <button class="send" id="send-button" type="submit" disabled>选择文件后发送</button>
  </form>

  <section class="progress-card" id="progress-card" hidden aria-live="polite">
    <div class="progress-top">
      <span class="progress-label">UPLINK ACTIVE // 正在发送</span>
      <span class="progress-percent" id="progress-percent">0%</span>
    </div>
    <div class="upload-meter" aria-hidden="true"><span id="upload-meter-fill"></span></div>
    <div class="progress-bytes" id="progress-bytes">0 B / 0 B</div>
  </section>

  <section class="done-card" id="done-card" hidden aria-live="polite">
    <div class="done-glyph" aria-hidden="true">✓</div>
    <h2>文件已送达</h2>
    <p id="done-summary"></p>
    <button class="secondary" id="send-another" type="button">继续发送</button>
  </section>

  <footer class="foot">
    <span>仅接收文件上传 · 不开放电脑文件浏览 · 上传完成前请保持本页开启</span>
    <span class="safe">SECURE UPLINK</span>
  </footer>
  <noscript><div class="noscript">此页面需要启用 JavaScript 才能上传文件。</div></noscript>
</main>

<dialog id="alert-dialog" aria-labelledby="alert-title">
  <div class="modal">
    <p class="modal-kicker" id="alert-kicker">TRANSFER BLOCKED</p>
    <h2 id="alert-title">无法发送</h2>
    <p id="alert-message"></p>
    <button class="secondary" id="alert-close" type="button">知道了</button>
  </div>
</dialog>

<script>
(() => {
  "use strict";

  const LIMIT = 2 * 1024 * 1024 * 1024;
  const FILE_LIMIT = 500 * 1024 * 1024;
  const TOKEN = new URLSearchParams(window.location.search).get("t") || "";
  const state = { files: [], uploading: false };
  const form = document.getElementById("drop-form");
  const dropzone = document.getElementById("dropzone");
  const input = document.getElementById("file-input");
  const queue = document.getElementById("queue");
  const fileList = document.getElementById("file-list");
  const meterFill = document.getElementById("meter-fill");
  const totalSize = document.getElementById("total-size");
  const fileCount = document.getElementById("file-count");
  const clearButton = document.getElementById("clear-files");
  const sendButton = document.getElementById("send-button");
  const progressCard = document.getElementById("progress-card");
  const progressPercent = document.getElementById("progress-percent");
  const uploadMeterFill = document.getElementById("upload-meter-fill");
  const progressBytes = document.getElementById("progress-bytes");
  const doneCard = document.getElementById("done-card");
  const doneSummary = document.getElementById("done-summary");
  const sendAnother = document.getElementById("send-another");
  const dialog = document.getElementById("alert-dialog");
  const alertKicker = document.getElementById("alert-kicker");
  const alertTitle = document.getElementById("alert-title");
  const alertMessage = document.getElementById("alert-message");
  const alertClose = document.getElementById("alert-close");

  function formatBytes(bytes) {
    const units = ["B", "KB", "MB", "GB"];
    let value = Math.max(0, Number(bytes) || 0);
    let index = 0;
    while (value >= 1024 && index < units.length - 1) {
      value /= 1024;
      index += 1;
    }
    const digits = index === 0 ? 0 : value >= 100 ? 0 : value >= 10 ? 1 : 2;
    return `${value.toFixed(digits)} ${units[index]}`;
  }

  function totalBytes(files) {
    return files.reduce((sum, file) => sum + file.size, 0);
  }

  function showAlert(title, message, kicker) {
    alertKicker.textContent = kicker || "TRANSFER BLOCKED";
    alertTitle.textContent = title;
    alertMessage.textContent = message;
    if (typeof dialog.showModal === "function" && !dialog.open) {
      dialog.showModal();
    } else if (!dialog.open) {
      window.alert(`${title}\n\n${message}`);
    }
  }

  function renderQueue() {
    const total = totalBytes(state.files);
    fileList.replaceChildren();

    state.files.forEach((file, index) => {
      const item = document.createElement("li");
      item.className = "file-item";

      const number = document.createElement("span");
      number.className = "file-index";
      number.textContent = String(index + 1).padStart(2, "0");

      const name = document.createElement("span");
      name.className = "file-name";
      name.textContent = file.name;
      name.title = file.name;

      const size = document.createElement("span");
      size.className = "file-size";
      size.textContent = formatBytes(file.size);

      const remove = document.createElement("button");
      remove.type = "button";
      remove.className = "remove";
      remove.setAttribute("aria-label", `移除 ${file.name}`);
      remove.textContent = "×";
      remove.dataset.index = String(index);

      item.append(number, name, size, remove);
      fileList.append(item);
    });

    queue.hidden = state.files.length === 0;
    const overLimit = total > LIMIT;
    meterFill.style.width = `${Math.min(100, (total / LIMIT) * 100)}%`;
    meterFill.style.background = overLimit
      ? "linear-gradient(90deg, var(--danger), var(--pink))"
      : "linear-gradient(90deg, var(--cyan), var(--pink))";
    totalSize.textContent = `${formatBytes(total)} / 2 GB`;
    totalSize.style.color = overLimit ? "var(--danger)" : "";
    fileCount.textContent = `${state.files.length} 个文件`;
    sendButton.disabled = state.uploading || state.files.length === 0 || overLimit;
    sendButton.textContent = state.files.length
      ? `发送 ${state.files.length} 个文件  →`
      : "选择文件后发送";
  }

  function rejectIfTooLarge(additional) {
    const selected = totalBytes(additional);
    const combined = totalBytes(state.files) + selected;
    if (combined <= LIMIT) {
      return false;
    }
    showAlert(
      "批次超出容量",
      `本次选择共 ${formatBytes(combined)}，超过单次累计 2 GB 上限。请减少文件后再试；本次没有发送任何文件。`,
      "BATCH REJECTED // 413"
    );
    return true;
  }

  function rejectIfFileTooLarge(incoming) {
    const oversize = incoming.find((file) => file.size > FILE_LIMIT);
    if (!oversize) return false;
    showAlert(
      "文件超出容量",
      `“${oversize.name}” 为 ${formatBytes(oversize.size)}，超过单文件 500 MB 上限。请换一个更小的文件。`,
      "FILE REJECTED // 413"
    );
    return true;
  }

  function addFiles(list) {
    if (state.uploading) return;
    const incoming = Array.from(list || []);
    if (!incoming.length) return;
    if (rejectIfFileTooLarge(incoming)) return;
    if (rejectIfTooLarge(incoming)) return;
    state.files.push(...incoming);
    renderQueue();
  }

  function setFormState(disabled) {
    dropzone.style.pointerEvents = disabled ? "none" : "";
    dropzone.style.opacity = disabled ? ".45" : "";
    clearButton.disabled = disabled;
    input.disabled = disabled;
    queue.querySelectorAll(".remove").forEach((button) => {
      button.disabled = disabled;
    });
  }

  function startUpload() {
    if (state.uploading) return;
    if (!state.files.length) {
      showAlert("还没有文件", "请先选择要发送的文件。", "QUEUE EMPTY");
      return;
    }

    const total = totalBytes(state.files);
    if (total > LIMIT) {
      showAlert(
        "批次超出容量",
        `当前批次为 ${formatBytes(total)}，超过本次累计 2 GB 上限。请减少文件后再试。`,
        "BATCH REJECTED // 413"
      );
      renderQueue();
      return;
    }

    if (!TOKEN) {
      showAlert(
        "链接缺少令牌",
        "这个页面没有访问令牌。请重新扫描电脑上显示的二维码，或粘贴完整的接收地址。",
        "TOKEN REQUIRED // 403"
      );
      return;
    }

    state.uploading = true;
    setFormState(true);
    sendButton.disabled = true;
    sendButton.textContent = "正在建立传输…";
    progressCard.hidden = false;
    progressPercent.textContent = "0%";
    uploadMeterFill.style.width = "0%";
    progressBytes.textContent = `0 B / ${formatBytes(total)}`;

    const data = new FormData();
    for (const file of state.files) {
      data.append("files", file, file.name);
    }

    const xhr = new XMLHttpRequest();
    xhr.open("POST", `/upload?t=${encodeURIComponent(TOKEN)}`, true);
    xhr.responseType = "text";
    xhr.upload.onprogress = (event) => {
      if (!event.lengthComputable || event.total === 0) return;
      const percent = Math.min(100, (event.loaded / event.total) * 100);
      progressPercent.textContent = `${Math.round(percent)}%`;
      uploadMeterFill.style.width = `${percent}%`;
      progressBytes.textContent = `${formatBytes(event.loaded)} / ${formatBytes(event.total)}`;
    };
    xhr.onload = () => {
      state.uploading = false;
      setFormState(false);
      let result = null;
      try {
        result = JSON.parse(xhr.responseText || "{}");
      } catch (error) {
        result = null;
      }
      if (xhr.status === 200 && result && result.ok) {
        showDone(result.count || state.files.length, total);
        return;
      }
      progressCard.hidden = true;
      renderQueue();
      const reason = result && result.error
        ? result.error
        : xhr.status === 413
          ? "单批文件总大小超过 2 GB，或单个文件超过 500 MB，服务器已拒绝接收。"
          : xhr.status === 403
            ? "访问令牌无效或已刷新。请重新扫描电脑上的二维码。"
            : `服务器返回 HTTP ${xhr.status}，传输未完成。`;
      const kicker = xhr.status === 413
        ? "BATCH REJECTED // 413"
        : xhr.status === 403
          ? "TOKEN REJECTED // 403"
          : "UPLINK ERROR";
      showAlert("发送失败", reason, kicker);
    };
    xhr.onerror = () => {
      state.uploading = false;
      setFormState(false);
      progressCard.hidden = true;
      renderQueue();
      showAlert("连接中断", "无法连接到电脑上的接收服务。请确认面板仍在运行，且手机与电脑在同一个 Wi-Fi。", "NETWORK LOST");
    };
    xhr.ontimeout = xhr.onerror;
    xhr.send(data);
  }

  function showDone(count, bytes) {
    form.hidden = true;
    progressCard.hidden = true;
    doneCard.hidden = false;
    doneSummary.textContent = `${count} 个文件已写入电脑接收目录，总大小 ${formatBytes(bytes)}。`;
    state.files = [];
    state.uploading = false;
    renderQueue();
    setFormState(false);
    window.scrollTo({ top: 0, behavior: "smooth" });
  }

  function resetPage() {
    doneCard.hidden = true;
    form.hidden = false;
    progressCard.hidden = true;
    input.value = "";
    state.files = [];
    renderQueue();
    dropzone.focus?.();
    window.scrollTo({ top: 0, behavior: "smooth" });
  }

  input.addEventListener("change", () => {
    addFiles(input.files);
    input.value = "";
  });

  ["dragenter", "dragover", "dragleave", "drop"].forEach((type) => {
    dropzone.addEventListener(type, (event) => {
      event.preventDefault();
      event.stopPropagation();
    });
  });
  dropzone.addEventListener("dragenter", () => dropzone.classList.add("is-drag"));
  dropzone.addEventListener("dragover", () => dropzone.classList.add("is-drag"));
  dropzone.addEventListener("dragleave", () => dropzone.classList.remove("is-drag"));
  dropzone.addEventListener("drop", (event) => {
    dropzone.classList.remove("is-drag");
    addFiles(event.dataTransfer.files);
  });

  // Dropping outside the target should not make the browser navigate away
  // from the upload page or open a local file.
  window.addEventListener("dragover", (event) => event.preventDefault());
  window.addEventListener("drop", (event) => event.preventDefault());

  fileList.addEventListener("click", (event) => {
    const button = event.target.closest(".remove");
    if (!button || state.uploading) return;
    const index = Number(button.dataset.index);
    if (!Number.isInteger(index) || index < 0 || index >= state.files.length) return;
    state.files.splice(index, 1);
    renderQueue();
  });

  clearButton.addEventListener("click", () => {
    if (state.uploading) return;
    state.files = [];
    renderQueue();
  });

  form.addEventListener("submit", (event) => {
    event.preventDefault();
    startUpload();
  });

  sendAnother.addEventListener("click", resetPage);
  alertClose.addEventListener("click", () => dialog.close());
  dialog.addEventListener("click", (event) => {
    if (event.target === dialog) dialog.close();
  });

  renderQueue();
})();
</script>
</body>
</html>
)PHONETRANSFER";

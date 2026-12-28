#!/usr/bin/env node
// Captura la web del detector con Edge/Chrome headless via CDP (Node >= 22).
// Uso: node screenshot_web.js http://192.168.0.104/ salida.png [ancho] [alto] [esperaMs]
const { spawn } = require("child_process");
const fs = require("fs");
const http = require("http");

const [url, out, wStr, hStr, waitStr] = process.argv.slice(2);
const width = parseInt(wStr || "1100", 10), height = parseInt(hStr || "1300", 10);
const waitMs = parseInt(waitStr || "4000", 10);
const port = 9333;
const candidates = [
  "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe",
  "C:/Program Files/Google/Chrome/Application/chrome.exe",
];
const exe = candidates.find(p => fs.existsSync(p));
if (!exe || !url || !out) { console.error("uso: node screenshot_web.js URL salida.png [w] [h] [ms]"); process.exit(1); }

const browser = spawn(exe, [
  "--headless=new", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
  `--remote-debugging-port=${port}`, `--window-size=${width},${height}`,
  `--user-data-dir=${process.env.TEMP}\\edge-cdp-${Date.now()}`, "about:blank",
], { stdio: "ignore" });

const getJson = (path) => new Promise((res, rej) =>
  http.get({ host: "127.0.0.1", port, path }, r => { let d = ""; r.on("data", c => d += c); r.on("end", () => res(JSON.parse(d))); }).on("error", rej));
const sleep = ms => new Promise(r => setTimeout(r, ms));

(async () => {
  let targets;
  for (let i = 0; i < 50; i++) { try { targets = await getJson("/json"); break; } catch { await sleep(200); } }
  const page = targets.find(t => t.type === "page");
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  let id = 0; const pending = new Map();
  const send = (method, params = {}) => new Promise(r => { pending.set(++id, r); ws.send(JSON.stringify({ id, method, params })); });
  ws.onmessage = e => { const m = JSON.parse(e.data); if (m.id && pending.has(m.id)) { pending.get(m.id)(m.result); pending.delete(m.id); } };
  await new Promise(r => ws.onopen = r);
  await send("Emulation.setDeviceMetricsOverride", { width, height, deviceScaleFactor: 1, mobile: width < 600 });
  await send("Page.navigate", { url });
  await sleep(waitMs);
  const shot = await send("Page.captureScreenshot", { format: "png" });
  fs.writeFileSync(out, Buffer.from(shot.data, "base64"));
  console.log("guardado", out);
  ws.close(); browser.kill();
})().catch(e => { console.error(e); browser.kill(); process.exit(1); });

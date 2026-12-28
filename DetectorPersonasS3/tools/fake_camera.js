#!/usr/bin/env node
// Camara falsa (version Node.js, sin dependencias). Mismos endpoints que fake_camera.py:
//   /capture  /shot.jpg          -> una foto JPEG (rota en cada peticion)
//   /stream   /video             -> MJPEG multipart/x-mixed-replace
//   /?fixed=N                    -> fija la imagen N ;  /?fixed=  -> vuelve a rotar
// Uso:  node fake_camera.js [carpeta] [--port 8080] [--fps 5]
//       node fake_camera.js --live            -> sirve la WEBCAM del PC: el archivo
//          tools/webcam/latest.jpg que va escribiendo `python webcam_capture.py`
//          (dos procesos porque python.exe esta bloqueado en el firewall y node.exe no).
//       node fake_camera.js --live ruta.jpg   -> idem con otro archivo
const http = require("http");
const fs = require("fs");
const path = require("path");
const os = require("os");

const args = process.argv.slice(2);
const opt = (name, def) => { const i = args.indexOf(name); return i >= 0 ? args[i + 1] : def; };
const folder = args.find(a => !a.startsWith("--") && args[args.indexOf(a) - 1] !== "--port" && args[args.indexOf(a) - 1] !== "--fps")
  || path.join(__dirname, "test_images");
const port = parseInt(opt("--port", "8080"), 10);
const liveIdx = args.indexOf("--live");
const liveFile = liveIdx >= 0
  ? (args[liveIdx + 1] && !args[liveIdx + 1].startsWith("--") ? args[liveIdx + 1] : path.join(__dirname, "webcam", "latest.jpg"))
  : null;
const fps = parseFloat(opt("--fps", "5"));

const files = liveFile ? [path.basename(liveFile)]
  : fs.readdirSync(folder).filter(f => /\.jpe?g$/i.test(f)).sort();
if (!files.length) { console.error(`No hay .jpg en ${folder}`); process.exit(1); }
const images = liveFile ? [] : files.map(f => fs.readFileSync(path.join(folder, f)));
let lastLive = Buffer.alloc(0);
let index = 0, fixed = null;
const BOUNDARY = "frameboundary";

function nextImage() {
  if (liveFile) {
    // El capturador escribe con tmp+rename; si pilla el archivo a medias, reutiliza el anterior.
    try { const b = fs.readFileSync(liveFile); if (b.length > 100) lastLive = b; } catch {}
    return [0, lastLive];
  }
  const i = fixed !== null ? fixed % images.length : index++ % images.length;
  return [i, images[i]];
}

function localIp() {
  for (const ifs of Object.values(os.networkInterfaces()))
    for (const it of ifs) if (it.family === "IPv4" && !it.internal) return it.address;
  return "127.0.0.1";
}

http.createServer((req, res) => {
  const url = new URL(req.url, "http://x");
  const p = url.pathname;
  if (["/capture", "/shot.jpg", "/photo.jpg", "/cam/1/frame.jpg"].includes(p)) {
    const [i, data] = nextImage();
    if (!data.length) { res.writeHead(503); res.end("sin frame de la webcam todavia (arranca webcam_capture.py)"); return; }
    res.writeHead(200, { "Content-Type": "image/jpeg", "Content-Length": data.length });
    res.end(data);
    console.log(`${req.socket.remoteAddress} GET ${p} -> ${files[i]} (${data.length} bytes)`);
  } else if (p === "/stream" || p === "/video") {
    res.writeHead(200, { "Content-Type": `multipart/x-mixed-replace;boundary=${BOUNDARY}` });
    console.log(`${req.socket.remoteAddress} GET ${p} (stream abierto)`);
    const timer = setInterval(() => {
      const [, data] = nextImage();
      res.write(`\r\n--${BOUNDARY}\r\nContent-Type: image/jpeg\r\nContent-Length: ${data.length}\r\n\r\n`);
      res.write(data);
    }, 1000 / fps);
    req.on("close", () => { clearInterval(timer); console.log("   stream cerrado por el cliente"); });
  } else if (p === "/") {
    if (url.searchParams.has("fixed")) {
      const v = url.searchParams.get("fixed");
      fixed = v === "" ? null : parseInt(v, 10);
    }
    const body = `<h3>Camara falsa</h3><ol start=0>` +
      files.map((f, i) => `<li><a href="/?fixed=${i}">${f}</a></li>`).join("") +
      `</ol><p>fija: ${fixed} (<a href="/?fixed=">rotar</a>)</p><p><a href="/capture">/capture</a> | <a href="/stream">/stream</a></p>`;
    res.writeHead(200, { "Content-Type": "text/html" });
    res.end(body);
  } else {
    res.writeHead(404); res.end("not found");
  }
}).listen(port, "0.0.0.0", () => {
  console.log(liveFile ? `WEBCAM en vivo desde ${liveFile}` : `${files.length} imagenes desde ${folder}`);
  console.log(`URL para el ESP32:  http://${localIp()}:${port}/capture   (MJPEG: http://${localIp()}:${port}/stream)`);
});

#!/usr/bin/env python3
"""Camara falsa para probar el detector sin ESP32-CAM ni celular.

Sirve imagenes JPEG de una carpeta imitando los endpoints reales:
    http://<ip-del-pc>:8080/capture    -> una foto (image/jpeg), rota en cada peticion
    http://<ip-del-pc>:8080/shot.jpg   -> igual (nombre de IP Webcam)
    http://<ip-del-pc>:8080/stream     -> MJPEG (multipart/x-mixed-replace)
    http://<ip-del-pc>:8080/video      -> igual (nombre de IP Webcam)
    http://<ip-del-pc>:8080/?fixed=N   -> fija la imagen N (0..) para /capture

Uso:
    python fake_camera.py [carpeta_con_jpg] [--port 8080] [--fps 5]

Solo usa la libreria estandar. Pon en la web del ESP32 la URL
http://<ip-del-pc>:8080/capture  (o /stream para probar la ruta MJPEG).
"""
import argparse
import glob
import os
import socket
import sys
import time
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

BOUNDARY = "frameboundary"


def local_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("8.8.8.8", 80))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


class State:
    def __init__(self, folder):
        self.files = sorted(glob.glob(os.path.join(folder, "*.jpg")) +
                            glob.glob(os.path.join(folder, "*.jpeg")))
        if not self.files:
            sys.exit(f"No hay .jpg en '{folder}'")
        self.images = [open(f, "rb").read() for f in self.files]
        self.index = 0
        self.fixed = None
        self.lock = threading.Lock()

    def next_image(self):
        with self.lock:
            if self.fixed is not None:
                i = self.fixed % len(self.images)
            else:
                i = self.index
                self.index = (self.index + 1) % len(self.images)
            return i, self.images[i]


STATE = None
FPS = 5.0


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"

    def log_message(self, fmt, *args):
        sys.stdout.write("%s - %s\n" % (self.client_address[0], fmt % args))

    def do_GET(self):
        url = urlparse(self.path)
        if url.path in ("/capture", "/shot.jpg", "/photo.jpg", "/cam/1/frame.jpg"):
            i, data = STATE.next_image()
            self.send_response(200)
            self.send_header("Content-Type", "image/jpeg")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            print(f"   -> {os.path.basename(STATE.files[i])} ({len(data)} bytes)")
        elif url.path in ("/stream", "/video"):
            self.send_response(200)
            self.send_header("Content-Type", f"multipart/x-mixed-replace;boundary={BOUNDARY}")
            self.end_headers()
            try:
                while True:
                    i, data = STATE.next_image()
                    self.wfile.write(f"\r\n--{BOUNDARY}\r\nContent-Type: image/jpeg\r\n"
                                     f"Content-Length: {len(data)}\r\n\r\n".encode())
                    self.wfile.write(data)
                    self.wfile.flush()
                    time.sleep(1.0 / FPS)
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
                print("   stream cerrado por el cliente")
        elif url.path == "/":
            q = parse_qs(url.query)
            if "fixed" in q:
                STATE.fixed = int(q["fixed"][0]) if q["fixed"][0] != "" else None
            body = ("<h3>Camara falsa</h3><p>Imagenes:</p><ol start=0>" +
                    "".join(f"<li><a href='/?fixed={i}'>{os.path.basename(f)}</a></li>"
                            for i, f in enumerate(STATE.files)) +
                    f"</ol><p>fija: {STATE.fixed} (<a href='/?fixed='>rotar</a>)</p>"
                    "<p><a href='/capture'>/capture</a> | <a href='/stream'>/stream</a></p>").encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        else:
            self.send_error(404)


def main():
    global STATE, FPS
    ap = argparse.ArgumentParser()
    ap.add_argument("folder", nargs="?", default=os.path.join(os.path.dirname(__file__), "test_images"))
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--fps", type=float, default=5.0)
    a = ap.parse_args()
    STATE = State(a.folder)
    FPS = a.fps
    ip = local_ip()
    print(f"{len(STATE.files)} imagenes desde {a.folder}")
    print(f"URL para el ESP32:  http://{ip}:{a.port}/capture   (MJPEG: http://{ip}:{a.port}/stream)")
    print("Ctrl+C para salir. Recuerda permitir el puerto en el firewall de Windows.")
    ThreadingHTTPServer(("0.0.0.0", a.port), Handler).serve_forever()


if __name__ == "__main__":
    main()

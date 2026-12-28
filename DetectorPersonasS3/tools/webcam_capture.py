#!/usr/bin/env python3
"""Captura la webcam del PC con OpenCV y guarda continuamente un JPEG en disco
(tools/webcam/latest.jpg). Se usa junto con `node fake_camera.js --live`, que sirve
ese archivo al ESP32 como si fuera una camara IP.

Por que dos procesos: en este PC python.exe esta bloqueado en el firewall de
Windows para conexiones entrantes, y node.exe esta permitido.

Uso: python webcam_capture.py [--cam 0] [--width 320] [--height 240] [--fps 10] [--quality 80] [--mirror]
"""
import argparse
import os
import sys
import time

import cv2


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--cam", type=int, default=0)
    ap.add_argument("--width", type=int, default=320)
    ap.add_argument("--height", type=int, default=240)
    ap.add_argument("--fps", type=float, default=10.0)
    ap.add_argument("--quality", type=int, default=80)
    ap.add_argument("--mirror", action="store_true", help="voltea horizontalmente (efecto espejo)")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "webcam", "latest.jpg"))
    a = ap.parse_args()

    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    cap = cv2.VideoCapture(a.cam, cv2.CAP_DSHOW)
    if not cap.isOpened():
        sys.exit(f"No se pudo abrir la camara {a.cam}")
    cap.set(cv2.CAP_PROP_FRAME_WIDTH, a.width)
    cap.set(cv2.CAP_PROP_FRAME_HEIGHT, a.height)

    tmp = a.out + ".tmp"
    period = 1.0 / a.fps
    n = 0
    print(f"camara {a.cam} -> {a.out} ({a.width}x{a.height} @ {a.fps} fps, calidad {a.quality}). Ctrl+C para salir.")
    try:
        while True:
            t0 = time.time()
            ok, frame = cap.read()
            if not ok:
                print("frame perdido", file=sys.stderr)
                time.sleep(0.2)
                continue
            if frame.shape[1] != a.width or frame.shape[0] != a.height:
                frame = cv2.resize(frame, (a.width, a.height), interpolation=cv2.INTER_AREA)
            if a.mirror:
                frame = cv2.flip(frame, 1)
            # JPEG baseline (OpenCV nunca genera progresivo). Escritura atomica: tmp + rename.
            ok, buf = cv2.imencode(".jpg", frame, [cv2.IMWRITE_JPEG_QUALITY, a.quality])
            if ok:
                with open(tmp, "wb") as f:
                    f.write(buf.tobytes())
                os.replace(tmp, a.out)
                n += 1
                if n % 50 == 0:
                    print(f"{n} frames, ultimo {len(buf)} bytes")
            time.sleep(max(0.0, period - (time.time() - t0)))
    except KeyboardInterrupt:
        pass
    finally:
        cap.release()


if __name__ == "__main__":
    main()

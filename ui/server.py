#!/usr/bin/env python3
"""Local launcher for ON suite binaries. Serves the UI and can start on_signalgen."""
import http.server
import json
import os
import subprocess
import threading
import urllib.parse
from http.server import SimpleHTTPRequestHandler

ROOT = os.path.dirname(os.path.abspath(__file__))
# Candidate locations for the built binary (relative to project root)
PROJECT = os.path.dirname(ROOT)
BINARY_CANDIDATES = [
    os.path.join(PROJECT, "build", "apps", "signalgen", "on_signalgen.exe"),
    os.path.join(PROJECT, "build", "apps", "signalgen", "on_signalgen"),
    os.path.join(PROJECT, "dist", "on_signalgen.exe"),
    os.path.join(PROJECT, "dist", "on_signalgen"),
]
VIRTUALCAM_CANDIDATES = [
    os.path.join(PROJECT, "build", "apps", "virtualcam", "on_virtualcam.exe"),
    os.path.join(PROJECT, "build", "apps", "virtualcam", "on_virtualcam"),
    os.path.join(PROJECT, "dist", "on_virtualcam.exe"),
    os.path.join(PROJECT, "dist", "on_virtualcam"),
]


def find_binary_named(name):
    cands = VIRTUALCAM_CANDIDATES if name == "virtualcam" else BINARY_CANDIDATES
    for p in cands:
        if os.path.isfile(p):
            return p
    for root, _, files in os.walk(PROJECT):
        for f in files:
            if f in (name, name + ".exe"):
                return os.path.join(root, f)
    return None

proc_lock = threading.Lock()
proc = None
output_buf = []
output_lock = threading.Lock()


def find_binary():
    return find_binary_named("signalgen")


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *a, **kw):
        super().__init__(*a, directory=ROOT, **kw)

    def do_GET(self):
        global proc
        parsed = urllib.parse.urlparse(self.path)
        if parsed.path == "/launch":
            params = urllib.parse.parse_qs(parsed.query)
            binpath = find_binary()
            if not binpath:
                self._json(404, {"error": "on_signalgen binary not found. Build first."})
                return
            args = [binpath]
            # map known params
            mapping = {
                "remote": "--remote", "port": "--port", "width": "--width",
                "height": "--height", "fps": "--fps", "bitrate": "--bitrate",
                "preset": "--preset",
            }
            for k, flag in mapping.items():
                if k in params and params[k]:
                    args += [flag, params[k][0]]
            if params.get("mode", ["moving"])[0] == "static":
                args.append("--static")
            with proc_lock:
                if proc and proc.poll() is None:
                    self._json(409, {"error": "already running"})
                    return
                with output_lock:
                    output_buf.clear()
                proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                threading.Thread(target=self._reader, args=(proc,), daemon=True).start()
            self._json(200, {"started": True, "pid": proc.pid, "binary": binpath})
            return
        if parsed.path == "/logs":
            with output_lock:
                data = "".join(output_buf)
            self._json(200, {"output": data})
            return
        if parsed.path == "/stop":
            with proc_lock:
                if proc and proc.poll() is None:
                    proc.terminate()
                    self._json(200, {"stopped": True})
                else:
                    self._json(200, {"stopped": False})
            return
        if parsed.path == "/binary":
            self._json(200, {"binary": find_binary()})
            return
        if parsed.path == "/launch-virtualcam":
            binpath = find_binary_named("virtualcam")
            if not binpath:
                self._json(404, {"error": "on_virtualcam binary not found. Build first."})
                return
            params = urllib.parse.parse_qs(parsed.query)
            args = [binpath]
            for k, flag in {"port": "--port", "device": "--v4l2-device", "pipe": "--pipe-name", "fps": "--fps"}.items():
                if k in params and params[k]:
                    args += [flag, params[k][0]]
            with proc_lock:
                if proc and proc.poll() is None:
                    self._json(409, {"error": "already running"})
                    return
                with output_lock:
                    output_buf.clear()
                proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
                threading.Thread(target=self._reader, args=(proc,), daemon=True).start()
            self._json(200, {"started": True, "pid": proc.pid, "binary": binpath})
            return
        return super().do_GET()

    def _reader(self, p):
        global output_buf
        for line in p.stdout:
            with output_lock:
                output_buf.append(line)
                if len(output_buf) > 2000:
                    output_buf = output_buf[-2000:]

    def _json(self, code, obj):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(body)


if __name__ == "__main__":
    os.chdir(ROOT)
    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 8765), Handler)
    print("ON UI server on http://127.0.0.1:8765")
    httpd.serve_forever()

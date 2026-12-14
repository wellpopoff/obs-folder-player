#!/usr/bin/env python3
"""End-to-end smoke test for the Folder Player OBS plugin (Linux).

The test talks to a *running* OBS Studio through obs-websocket: it creates
temporary folder-player sources, takes screenshots of them, and verifies that
images cycle, videos play to the end (with audio), the folder is re-scanned,
animated GIFs animate and content is letterboxed to the canvas.

Requirements
------------
* OBS Studio with the plugin installed and running.
* obs-websocket enabled (Tools -> WebSocket Server Settings, port 4455).
* Python 3 and Pillow (python3 -m pip install pillow).

Usage
-----
    python3 linux/test_plugin.py
    python3 linux/test_plugin.py --video /path/to/clip.mp4
    python3 linux/test_plugin.py --password secret --port 4455

If --video is not given the video checks are skipped (a video file is only used
to test playback/audio, everything else is generated on the fly).

The script creates and removes its own sources; it never touches existing
sources. Temporary media files live in a temp directory and are deleted after
the run.
"""

import argparse
import base64
import hashlib
import io
import json
import os
import select
import shutil
import socket
import struct
import sys
import tempfile
import time

try:
    from PIL import Image, ImageDraw
except ImportError:  # pragma: no cover
    sys.exit("Pillow is required: python3 -m pip install pillow")

COLORS = {
    "red": (220, 30, 30),
    "green": (30, 200, 60),
    "blue": (40, 60, 220),
    "yellow": (240, 220, 40),
    "cyan": (20, 210, 210),
    "magenta": (210, 40, 210),
}

results = []


def check(name, ok, detail=""):
    results.append((name, ok, detail))
    print(("PASS " if ok else "FAIL ") + name + (": " + detail if detail else ""), flush=True)


# ---------------------------------------------------------------------------
# Minimal obs-websocket (v5, JSON over WebSocket) client
# ---------------------------------------------------------------------------
class WS:
    def __init__(self, host, port):
        self.s = socket.create_connection((host, port), timeout=15)
        key = base64.b64encode(os.urandom(16)).decode()
        request = (
            "GET / HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\n"
            "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
            "Sec-WebSocket-Version: 13\r\n\r\n"
        ) % (host, port, key)
        self.s.sendall(request.encode())
        buf = b""
        while b"\r\n\r\n" not in buf:
            buf += self.s.recv(4096)
        head, rest = buf.split(b"\r\n\r\n", 1)
        if b" 101 " not in head.split(b"\r\n")[0]:
            raise RuntimeError("WebSocket handshake failed: %r" % head)
        self.buf = rest

    def _recv_exact(self, n):
        while len(self.buf) < n:
            data = self.s.recv(65536)
            if not data:
                raise ConnectionError("WebSocket closed")
            self.buf += data
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def send(self, obj):
        data = json.dumps(obj).encode()
        n = len(data)
        mask = os.urandom(4)
        if n < 126:
            header = b"\x81" + bytes([0x80 | n])
        elif n < 65536:
            header = b"\x81" + bytes([0x80 | 126]) + struct.pack(">H", n)
        else:
            header = b"\x81" + bytes([0x80 | 127]) + struct.pack(">Q", n)
        self.s.sendall(header + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def try_recv(self, timeout=0.2):
        if not self.buf:
            ready, _, _ = select.select([self.s], [], [], timeout)
            if not ready:
                return None
        return self.recv()

    def recv(self):
        while True:
            b1, b2 = self._recv_exact(2)
            opcode = b1 & 0x0F
            length = b2 & 0x7F
            if length == 126:
                length = struct.unpack(">H", self._recv_exact(2))[0]
            elif length == 127:
                length = struct.unpack(">Q", self._recv_exact(8))[0]
            data = self._recv_exact(length)
            if opcode == 1:
                return json.loads(data)
            if opcode == 8:
                raise ConnectionError("WebSocket closed by OBS")


class OBS:
    def __init__(self, host="127.0.0.1", port=4455, password="", events=0):
        self.ws = WS(host, port)
        hello = self.ws.recv()
        if hello.get("op") != 0:
            raise RuntimeError("unexpected WebSocket hello: %r" % hello)
        identify = {"rpcVersion": 1, "eventSubscriptions": events}
        auth = hello.get("d", {}).get("authentication")
        if auth:
            secret = base64.b64encode(
                hashlib.sha256((password + auth["salt"]).encode()).digest()
            ).decode()
            identify["authentication"] = base64.b64encode(
                hashlib.sha256((secret + auth["challenge"]).encode()).digest()
            ).decode()
        elif password:
            print("note: OBS did not ask for a password", flush=True)
        self.ws.send({"op": 1, "d": identify})
        if self.ws.recv().get("op") != 2:
            raise RuntimeError("obs-websocket identification failed (wrong password?)")
        self.version = hello["d"]
        self._id = 0

    def call(self, request_type, data=None):
        self._id += 1
        rid = str(self._id)
        msg = {"op": 6, "d": {"requestType": request_type, "requestId": rid}}
        if data is not None:
            msg["d"]["requestData"] = data
        self.ws.send(msg)
        while True:
            reply = self.ws.recv()
            if reply.get("op") != 7 or reply["d"].get("requestId") != rid:
                continue
            status = reply["d"]["requestStatus"]
            if not status["result"]:
                raise RuntimeError(
                    "%s failed: %s (%d)"
                    % (request_type, status.get("comment"), status["code"])
                )
            return reply["d"].get("responseData", {})

    def screenshot(self, source, width=None, height=None):
        data = {"sourceName": source, "imageFormat": "png"}
        if width:
            data["imageWidth"] = width
        if height:
            data["imageHeight"] = height
        encoded = self.call("GetSourceScreenshot", data)["imageData"]
        return base64.b64decode(encoded.split(",", 1)[1])

    def close(self):
        try:
            self.ws.send({"op": 8, "d": {}})
        except Exception:
            pass
        self.ws.s.close()


class Meter:
    """Reads InputVolumeMeters events for one input."""

    def __init__(self, name, **kw):
        self.name = name
        self.ev = OBS(events=65536, **kw)

    def poll(self):
        level = 0.0
        while True:
            msg = self.ev.ws.try_recv(0)
            if msg is None:
                break
            if msg.get("op") == 5 and msg["d"].get("eventType") == "InputVolumeMeters":
                for inp in msg["d"]["eventData"]["inputs"]:
                    if inp["inputName"] != self.name:
                        continue
                    for channel in inp.get("inputLevelsMul") or []:
                        values = channel if isinstance(channel, (list, tuple)) else [channel]
                        for value in values:
                            level = max(level, float(value))
        return level

    def close(self):
        self.ev.close()


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def make_image(path, color, size=(1280, 720), label=""):
    image = Image.new("RGB", size, color)
    ImageDraw.Draw(image).text((30, 30), label or os.path.basename(path), fill=(255, 255, 255))
    image.save(path)


def fresh_dir(root, name):
    path = os.path.join(root, name)
    shutil.rmtree(path, ignore_errors=True)
    os.makedirs(path)
    return path


def mean_color(image):
    pixels = list(image.getdata())
    return tuple(sum(p[i] for p in pixels) // len(pixels) for i in range(3))


def close_color(rgb, tolerance=40):
    for name, color in COLORS.items():
        if all(abs(rgb[i] - color[i]) <= tolerance for i in range(3)):
            return name
    return None


def shot(obs, source, width=160, height=90):
    return Image.open(io.BytesIO(obs.screenshot(source, width, height))).convert("RGB")


def names_in(samples):
    return [close_color(sample["mean"]) for sample in samples]


def sequence(obs, source, seconds, step=0.35, meter=None):
    out = []
    end = time.time() + seconds
    while time.time() < end:
        image = shot(obs, source)
        pixels = list(image.getdata())
        out.append(
            {
                "mean": mean_color(image),
                "uniq": len(set(pixels)),
                "level": meter.poll() if meter else 0.0,
            }
        )
        time.sleep(step)
    return out


def create_source(obs, scene, name, settings):
    obs.call(
        "CreateInput",
        {
            "sceneName": scene,
            "inputName": name,
            "inputKind": "folder-player",
            "inputSettings": settings,
            "sceneItemEnabled": True,
        },
    )


# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
def run(obs, scene, video, root):
    tag = str(int(time.time()))[-5:]
    created = []

    def source(label, settings):
        name = "FP test %s %s" % (label, tag)
        create_source(obs, scene, name, settings)
        created.append(name)
        return name

    try:
        # --- images cycle in path order ------------------------------------
        image_dir = fresh_dir(root, "images")
        for name, color in (("01", "red"), ("02", "green"), ("03", "blue")):
            make_image(os.path.join(image_dir, name + ".png"), COLORS[color], label=color)
        name = source("order", {"folder": image_dir, "image_duration": 2, "rescan_interval": 60})
        samples = sequence(obs, name, 7, 0.35)
        seen = [n for n in names_in(samples) if n]
        collapsed = []
        for entry in seen:
            if not collapsed or collapsed[-1] != entry:
                collapsed.append(entry)
        check("images cycle in order", collapsed[:3] == ["red", "green", "blue"],
              " -> ".join(collapsed[:4]) or "nothing")

        # --- animated GIF ---------------------------------------------------
        gif_dir = fresh_dir(root, "gif")
        frames = [Image.new("RGB", (200, 120), COLORS[c]) for c in ("red", "green", "blue")]
        frames[0].save(os.path.join(gif_dir, "anim.gif"), save_all=True,
                       append_images=frames[1:], duration=120, loop=0)
        gif = source("gif", {"folder": gif_dir, "image_duration": 20, "rescan_interval": 60})
        time.sleep(1)
        distinct = set()
        for _ in range(10):
            distinct.add(shot(obs, gif, 100, 60).tobytes())
            time.sleep(0.09)
        check("animated GIF animates", len(distinct) > 1, "%d distinct frames" % len(distinct))

        # --- random order ----------------------------------------------------
        rand_dir = fresh_dir(root, "random")
        for i, color in enumerate(("cyan", "red", "green", "blue")):
            make_image(os.path.join(rand_dir, "%d.png" % i), COLORS[color], label=color)
        rnd = source("random", {"folder": rand_dir, "image_duration": 1, "order": 1,
                                "rescan_interval": 60})
        samples = sequence(obs, rnd, 9, 0.3)
        seen = [n for n in names_in(samples) if n]
        collapsed = []
        for entry in seen:
            if not collapsed or collapsed[-1] != entry:
                collapsed.append(entry)
        ascending = sorted(set(seen))
        strict = all(collapsed[i] == ascending[i % len(ascending)] for i in range(len(collapsed)))
        check("random order shows every file", len(set(seen)) == 4, ",".join(sorted(set(seen))))
        check("random order is not the sequential playlist", not strict, " -> ".join(collapsed))

        # --- aspect fit ------------------------------------------------------
        fit_dir = fresh_dir(root, "portrait")
        make_image(os.path.join(fit_dir, "portrait.png"), COLORS["magenta"], size=(400, 800))
        fit = source("fit", {"folder": fit_dir, "image_duration": 30, "width": 1000,
                             "height": 500, "rescan_interval": 60})
        time.sleep(2)
        image = shot(obs, fit, 500, 250)
        content = [x for x in range(500) if sum(image.getpixel((x, 125))) > 60]
        ok = bool(content) and abs(min(content) - 187) <= 3 and abs(max(content) - 311) <= 3
        check("portrait image is fitted and letterboxed", ok,
              "content x %s..%s (expected 187..311)" %
              (min(content) if content else None, max(content) if content else None))

        # --- re-scan ---------------------------------------------------------
        scan_dir = fresh_dir(root, "rescan")
        for name_, color in (("a", "red"), ("b", "green"), ("c", "blue")):
            make_image(os.path.join(scan_dir, name_ + ".png"), COLORS[color], label=name_)
        scan = source("rescan", {"folder": scan_dir, "image_duration": 1, "rescan_interval": 1})
        samples = sequence(obs, scan, 5, 0.3)
        check("initial scan finds all files",
              {"red", "green", "blue"} <= set(n for n in names_in(samples) if n),
              ",".join(sorted({n for n in names_in(samples) if n})))

        for name_ in ("a.png", "c.png"):
            os.remove(os.path.join(scan_dir, name_))
        time.sleep(2.5)
        samples = sequence(obs, scan, 4, 0.3)
        check("removed files disappear after rescan",
              set(n for n in names_in(samples) if n) == {"green"},
              ",".join(str(n) for n in names_in(samples)[:4]))

        make_image(os.path.join(scan_dir, "d.png"), COLORS["yellow"], label="d")
        time.sleep(2.5)
        samples = sequence(obs, scan, 4, 0.3)
        check("new file appears after rescan", "yellow" in names_in(samples),
              ",".join(sorted({n for n in names_in(samples) if n})))

        current = names_in(samples)[-1]
        victim = {"red": "a.png", "green": "b.png", "blue": "c.png", "yellow": "d.png"}.get(
            current, "d.png")
        os.remove(os.path.join(scan_dir, victim))
        time.sleep(2.5)
        samples = sequence(obs, scan, 3, 0.3)
        check("deleting the playing file does not break the source",
              len({n for n in names_in(samples) if n}) <= 2,
              "remaining " + ",".join(sorted({n for n in names_in(samples) if n})))

        for entry in os.listdir(scan_dir):
            os.remove(os.path.join(scan_dir, entry))
        time.sleep(2)
        check("empty folder renders black without crashing",
              sum(mean_color(shot(obs, scan))) < 30)
        make_image(os.path.join(scan_dir, "z.png"), COLORS["magenta"], label="z")
        time.sleep(2.5)
        samples = sequence(obs, scan, 3, 0.3)
        check("folder repopulates after being empty", "magenta" in names_in(samples),
              ",".join(sorted({n for n in names_in(samples) if n})))

        # --- video -----------------------------------------------------------
        if video:
            video_dir = fresh_dir(root, "video")
            shutil.copy(video, os.path.join(video_dir, "clip.mp4"))
            vid = source("video", {"folder": video_dir, "image_duration": 2, "rescan_interval": 30})
            meter = Meter(vid)
            samples = sequence(obs, vid, 20, 0.5, meter)
            meter.close()
            video_frames = [s for s in samples if s["uniq"] > 500]
            check("video plays (and loops when it is the only file)",
                  len(video_frames) > len(samples) * 0.7,
                  "%d/%d frames look like video" % (len(video_frames), len(samples)))
            check("video audio is forwarded", max(s["level"] for s in samples) > 0.05,
                  "peak level %.2f" % max(s["level"] for s in samples))
        else:
            print("SKIP video checks (pass --video /path/to/clip.mp4)")
    finally:
        for name in created:
            try:
                obs.call("RemoveInput", {"inputName": name})
            except Exception as exc:  # OBS may already be gone
                print("cleanup of %s failed: %s" % (name, exc))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=4455)
    parser.add_argument("--password", default=os.environ.get("FP_OBS_PASSWORD", ""))
    parser.add_argument("--video", default=os.environ.get("FP_TEST_VIDEO"),
                        help="optional sample video to test playback and audio")
    args = parser.parse_args()

    if args.video and not os.path.isfile(args.video):
        sys.exit("video file not found: %s" % args.video)

    try:
        obs = OBS(args.host, args.port, args.password)
    except (OSError, RuntimeError, ConnectionError) as exc:
        sys.exit("cannot talk to OBS at %s:%d (%s)\n"
                 "Start OBS, enable Tools -> WebSocket Server Settings, and check the port."
                 % (args.host, args.port, exc))

    print("OBS %s, obs-websocket %s" % (obs.version.get("obsStudioVersion"),
                                        obs.version.get("obsWebSocketVersion")))
    scenes = obs.call("GetSceneList")["scenes"]
    if not scenes:
        obs.close()
        sys.exit("OBS has no scenes")
    scene = scenes[0]["sceneName"]
    print("using scene %r" % scene, flush=True)

    root = tempfile.mkdtemp(prefix="folder-player-test-")
    try:
        run(obs, scene, args.video, root)
    finally:
        obs.close()
        shutil.rmtree(root, ignore_errors=True)

    failed = [r for r in results if not r[1]]
    print("\n%d checks, %d failed" % (len(results), len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

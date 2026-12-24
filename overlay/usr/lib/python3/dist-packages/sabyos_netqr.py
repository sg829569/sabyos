# sabyos_netqr.py - Wi-Fi QR code reader for sabyOS.
#
# Reads Wi-Fi QR codes (the "WIFI:T:WPA;S:name;P:password;;" format) from
# camera frames and picture files. It uses libzbar0 (Debian package, about
# 200 KB) to decode the QR code and ffmpeg (already in sabyOS) to convert
# pictures and camera frames. Only the Python standard library is used.
#
# Used by sabyos-network-setup, sabyos-wifi-qr and sabyOS Settings.
import ctypes
import ctypes.util
import glob
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time

PREFIX = os.environ.get("SABYOS_ROOT", "").rstrip("/")

ZBAR_FORMAT_Y800 = 0x30303859   # fourcc 'Y800': 8-bit gray pixels
ZBAR_CFG_ENABLE = 0
ZBAR_QRCODE = 64

# Live camera frames: 800 x 600 color (RGB), 12 frames per second.
CAM_W = 800
CAM_H = 600
CAM_FPS = 12

_LIB = None
_LIB_ERROR = None


def root_path(path):
    return PREFIX + path


def find_ffmpeg():
    found = shutil.which("ffmpeg")
    if found:
        return found
    for path in ("/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg"):
        for candidate in (root_path(path), path):
            if os.path.isfile(candidate) and os.access(candidate, os.X_OK):
                return candidate
    return None


def _load_zbar():
    """Load libzbar0 with ctypes. Returns (library, error text)."""
    global _LIB, _LIB_ERROR
    if _LIB is not None:
        return _LIB, ""
    if _LIB_ERROR is not None:
        return None, _LIB_ERROR
    candidates = []
    env = os.environ.get("SABYOS_ZBAR_LIB", "").strip()
    if env:
        candidates.append(env)
    found = ctypes.util.find_library("zbar")
    if found:
        candidates.append(found)
    for pattern in ("/usr/lib/*-linux-gnu/libzbar.so.0",
                    "/usr/lib/libzbar.so.0",
                    "/lib/*-linux-gnu/libzbar.so.0",
                    "/lib/libzbar.so.0"):
        for path in sorted(glob.glob(root_path(pattern)), reverse=True):
            candidates.append(path)
        candidates.extend(sorted(glob.glob(pattern), reverse=True))
    seen = set()
    last_error = "libzbar0 is not installed."
    for path in candidates:
        if not path or path in seen:
            continue
        seen.add(path)
        try:
            lib = ctypes.CDLL(path)
        except OSError as exc:
            last_error = "libzbar0 is not installed (%s)." % exc
            continue
        try:
            vp = ctypes.c_void_p
            lib.zbar_image_scanner_create.restype = vp
            lib.zbar_image_scanner_destroy.argtypes = [vp]
            lib.zbar_image_scanner_set_config.argtypes = [vp, ctypes.c_int,
                                                          ctypes.c_int, ctypes.c_int]
            lib.zbar_image_scanner_set_config.restype = ctypes.c_int
            lib.zbar_image_create.restype = vp
            lib.zbar_image_destroy.argtypes = [vp]
            lib.zbar_image_set_format.argtypes = [vp, ctypes.c_ulong]
            lib.zbar_image_set_size.argtypes = [vp, ctypes.c_uint, ctypes.c_uint]
            lib.zbar_image_set_data.argtypes = [vp, vp, ctypes.c_ulong, vp]
            lib.zbar_scan_image.argtypes = [vp, vp]
            lib.zbar_scan_image.restype = ctypes.c_int
            lib.zbar_image_scanner_get_results.argtypes = [vp]
            lib.zbar_image_scanner_get_results.restype = vp
            lib.zbar_symbol_set_first_symbol.argtypes = [vp]
            lib.zbar_symbol_set_first_symbol.restype = vp
            lib.zbar_symbol_next.argtypes = [vp]
            lib.zbar_symbol_next.restype = vp
            lib.zbar_symbol_get_data.argtypes = [vp]
            lib.zbar_symbol_get_data.restype = vp
            lib.zbar_symbol_get_data_length.argtypes = [vp]
            lib.zbar_symbol_get_data_length.restype = ctypes.c_uint
        except AttributeError as exc:
            last_error = "libzbar0 is not usable (%s)." % exc
            continue
        _LIB = lib
        return lib, ""
    _LIB_ERROR = last_error
    return None, last_error


def zbar_available():
    lib, err = _load_zbar()
    return bool(lib), err


def decode_gray(width, height, gray):
    """Decode QR codes in an 8-bit gray image. Returns a list of texts."""
    lib, err = _load_zbar()
    if not lib:
        raise RuntimeError(err)
    if width <= 0 or height <= 0 or len(gray) < width * height:
        return []
    buf = ctypes.create_string_buffer(bytes(gray[:width * height]), width * height)
    scanner = lib.zbar_image_scanner_create()
    img = lib.zbar_image_create()
    if not scanner or not img:
        if scanner:
            lib.zbar_image_scanner_destroy(scanner)
        if img:
            lib.zbar_image_destroy(img)
        raise RuntimeError("libzbar0 could not start the QR code reader.")
    texts = []
    try:
        # Only look for QR codes: faster and fewer false results.
        lib.zbar_image_scanner_set_config(scanner, 0, ZBAR_CFG_ENABLE, 0)
        lib.zbar_image_scanner_set_config(scanner, ZBAR_QRCODE, ZBAR_CFG_ENABLE, 1)
        lib.zbar_image_set_format(img, ZBAR_FORMAT_Y800)
        lib.zbar_image_set_size(img, width, height)
        lib.zbar_image_set_data(img, ctypes.cast(buf, ctypes.c_void_p),
                                len(buf), None)
        count = lib.zbar_scan_image(scanner, img)
        if count > 0:
            results = lib.zbar_image_scanner_get_results(scanner)
            sym = lib.zbar_symbol_set_first_symbol(results) if results else None
            while sym:
                ptr = lib.zbar_symbol_get_data(sym)
                length = lib.zbar_symbol_get_data_length(sym)
                if ptr and length:
                    raw = ctypes.string_at(ptr, length)
                    texts.append(raw.decode("utf-8", "replace"))
                sym = lib.zbar_symbol_next(sym)
    finally:
        lib.zbar_image_destroy(img)
        lib.zbar_image_scanner_destroy(scanner)
    return texts


def _pnm_tokens(data):
    """Return (tokens, offset after header) for a PPM/PGM file."""
    tokens = []
    i = 0
    n = len(data)
    while len(tokens) < 4 and i < n:
        c = data[i:i + 1]
        if c in (b" ", b"\t", b"\r", b"\n"):
            i += 1
            continue
        if c == b"#":
            while i < n and data[i:i + 1] not in (b"\r", b"\n"):
                i += 1
            continue
        j = i
        while j < n and data[j:j + 1] not in (b" ", b"\t", b"\r", b"\n", b"#"):
            j += 1
        tokens.append(data[i:j])
        i = j
    if i < n and data[i:i + 1] in (b" ", b"\t", b"\r", b"\n"):
        i += 1
    return tokens, i


def read_pnm(path):
    """Read a binary PPM (P6) or PGM (P5) picture as 8-bit gray.

    Returns (width, height, gray_bytes). Raises ValueError on bad input.
    """
    with open(path, "rb") as fh:
        data = fh.read()
    tokens, off = _pnm_tokens(data)
    if len(tokens) < 4 or tokens[0] not in (b"P5", b"P6"):
        raise ValueError("Not a PPM/PGM picture.")
    try:
        width = int(tokens[1])
        height = int(tokens[2])
        maxval = int(tokens[3])
    except ValueError:
        raise ValueError("Bad PPM/PGM header.")
    if width <= 0 or height <= 0 or width > 20000 or height > 20000 or maxval <= 0:
        raise ValueError("Bad PPM/PGM size.")
    channels = 1 if tokens[0] == b"P5" else 3
    bpc = 1 if maxval < 256 else 2
    need = width * height * channels * bpc
    raw = data[off:off + need]
    if len(raw) < need:
        raise ValueError("The PPM/PGM picture is incomplete.")
    pixels = width * height
    if maxval > 255:
        raw = raw[0::2] if bpc == 2 else raw
    if channels == 1 and maxval == 255:
        return width, height, raw[:pixels]
    if channels == 1:
        scale = 255.0 / maxval
        return width, height, bytes(min(255, int(v * scale)) for v in raw[:pixels])
    out = bytearray(pixels)
    scale = 255.0 / maxval if maxval != 255 else 1.0
    if maxval == 255:
        r = raw[0::3]
        g = raw[1::3]
        b = raw[2::3]
        for i in range(pixels):
            out[i] = (r[i] * 77 + g[i] * 150 + b[i] * 29) >> 8
    else:
        for i in range(pixels):
            rr = raw[i * 3] * scale
            gg = raw[i * 3 + 1] * scale
            bb = raw[i * 3 + 2] * scale
            out[i] = min(255, int(rr * 0.299 + gg * 0.587 + bb * 0.114))
    return width, height, bytes(out)


def convert_to_pgm(src, dst, timeout=20):
    """Convert any picture (PNG, JPEG, ...) to an 8-bit gray PGM with ffmpeg."""
    ffmpeg = find_ffmpeg()
    if not ffmpeg:
        return "ffmpeg is not installed."
    cmd = [ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", src,
           "-vf", "scale=1280:1280:force_original_aspect_ratio=decrease",
           "-pix_fmt", "gray", "-frames:v", "1", "-f", "image2",
           "-vcodec", "pgm", dst]
    try:
        proc = subprocess.run(cmd, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True,
                              errors="replace", timeout=timeout)
    except subprocess.TimeoutExpired:
        return "ffmpeg took too long to read the picture."
    except OSError as exc:
        return "ffmpeg could not start: %s" % exc
    if proc.returncode != 0 or not os.path.isfile(dst) or os.path.getsize(dst) == 0:
        text = (proc.stdout or "").strip().splitlines()
        detail = text[-1] if text else ""
        return "ffmpeg could not read the picture." + ((" " + detail[:200]) if detail else "")
    return ""


def picture_to_gray(path):
    """Load a picture file as 8-bit gray. Returns (width, height, gray, error)."""
    if not os.path.isfile(path):
        return 0, 0, b"", "The picture file was not found."
    suffix = os.path.splitext(path)[1].lower()
    if suffix in (".ppm", ".pgm", ".pnm"):
        try:
            width, height, gray = read_pnm(path)
            return width, height, gray, ""
        except (OSError, ValueError) as exc:
            return 0, 0, b"", str(exc)
    fd, tmp = tempfile.mkstemp(prefix="sabyos-qr-", suffix=".pgm")
    os.close(fd)
    try:
        err = convert_to_pgm(path, tmp)
        if err:
            return 0, 0, b"", err
        width, height, gray = read_pnm(tmp)
        return width, height, gray, ""
    except (OSError, ValueError) as exc:
        return 0, 0, b"", str(exc)
    finally:
        try:
            os.unlink(tmp)
        except OSError:
            pass


def decode_image_file(path):
    """Find QR code texts in a picture file."""
    lib, err = _load_zbar()
    if not lib:
        return {"ok": False, "found": False, "texts": [], "error": err}
    width, height, gray, err = picture_to_gray(path)
    if err:
        return {"ok": False, "found": False, "texts": [], "error": err}
    try:
        texts = decode_gray(width, height, gray)
    except RuntimeError as exc:
        return {"ok": False, "found": False, "texts": [], "error": str(exc)}
    return {"ok": True, "found": bool(texts), "texts": texts, "error": ""}


def parse_wifi_qr(text):
    """Parse a Wi-Fi QR code text ("WIFI:T:WPA;S:name;P:secret;;").

    Returns a dict with ok, ssid, password, security, open, hidden, error.
    """
    def fail(msg):
        return {"ok": False, "error": msg, "ssid": "", "password": "",
                "security": "", "open": False, "hidden": False}

    if not isinstance(text, str):
        return fail("The QR code is empty.")
    s = text.strip()
    if not s:
        return fail("The QR code is empty.")
    if s[:5].upper() != "WIFI:":
        return fail("This QR code is not a Wi-Fi QR code.")
    body = s[5:]
    fields = []
    cur = []
    i = 0
    while i < len(body):
        ch = body[i]
        if ch == "\\" and i + 1 < len(body):
            cur.append(body[i + 1])
            i += 2
            continue
        if ch == ";":
            fields.append("".join(cur))
            cur = []
            i += 1
            continue
        cur.append(ch)
        i += 1
    if cur:
        fields.append("".join(cur))
    data = {}
    for field in fields:
        if not field or ":" not in field:
            continue
        key, value = field.split(":", 1)
        key = key.strip().upper()
        if key in ("T", "S", "P", "H") and key not in data:
            if key in ("S", "P") and len(value) >= 2 and value[0] == '"' and value[-1] == '"':
                value = value[1:-1]
            data[key] = value
    ssid = data.get("S", "")
    if not ssid:
        return fail("The QR code has no network name (SSID).")
    if len(ssid.encode("utf-8", "replace")) > 32:
        return fail("The network name in the QR code is longer than 32 bytes.")
    password = data.get("P", "")
    kind = data.get("T", "").strip()
    low = kind.lower()
    hidden = data.get("H", "").strip().lower() in ("true", "1", "yes")
    if low in ("nopass", "none"):
        security = ""
        is_open = True
    elif not kind:
        security = "WPA/WPA2" if password else ""
        is_open = not password
    else:
        if low.startswith("wpa") or low in ("sae", "wpa2", "wpa3"):
            security = "WPA/WPA2"
        elif low == "wep":
            security = "WEP"
        else:
            security = kind.upper()
        is_open = False
    if not is_open and not password:
        return fail("The QR code has no Wi-Fi password.")
    return {"ok": True, "error": "", "ssid": ssid, "password": password,
            "security": security, "open": is_open, "hidden": hidden,
            "type": kind}


def camera_list():
    """List video capture devices, skipping UVC metadata nodes."""
    cameras = []
    for dev in sorted(glob.glob("/dev/video*")):
        base = os.path.basename(dev)
        if not base[5:].isdigit():
            continue
        name = ""
        try:
            with open("/sys/class/video4linux/%s/name" % base,
                      encoding="utf-8", errors="replace") as fh:
                name = fh.read().strip()
        except OSError:
            name = ""
        low = name.lower()
        if "metadata" in low:
            continue
        cameras.append({"device": dev, "name": name or base})
    cameras.sort(key=lambda c: (("infrared" in c["name"].lower()
                                 or "ir " in c["name"].lower()), c["device"]))
    return cameras


def default_frame_path(tag="frame"):
    uid = os.getuid() if hasattr(os, "getuid") else 0
    return os.path.join(tempfile.gettempdir(), "sabyos-qr-%s-%d.pgm" % (tag, uid))


def grab_frame(device, out_path, timeout=10):
    """Capture one picture from a camera with ffmpeg. Returns (ok, error)."""
    ffmpeg = find_ffmpeg()
    if not ffmpeg:
        return False, "ffmpeg is not installed."
    if not device or not os.path.exists(device):
        return False, "The camera was not found."
    try:
        os.unlink(out_path)
    except OSError:
        pass
    cmd = [ffmpeg, "-hide_banner", "-loglevel", "error", "-y",
           "-f", "v4l2", "-i", device, "-pix_fmt", "gray", "-frames:v", "1",
           "-f", "image2", "-vcodec", "pgm", out_path]
    try:
        proc = subprocess.run(cmd, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True,
                              errors="replace", timeout=timeout)
    except subprocess.TimeoutExpired:
        return False, "The camera did not send a picture in time."
    except OSError as exc:
        return False, "ffmpeg could not start: %s" % exc
    if proc.returncode != 0 or not os.path.isfile(out_path) or os.path.getsize(out_path) == 0:
        lines = [ln.strip() for ln in (proc.stdout or "").splitlines() if ln.strip()]
        detail = lines[-1] if lines else ""
        low = detail.lower()
        if "busy" in low:
            return False, "The camera is in use by another app."
        if "no such file" in low or "not a video capture" in low:
            return False, "The camera was not found."
        if "permission" in low:
            return False, "No permission to use the camera."
        return False, "The camera did not send a picture." + ((" " + detail[:160]) if detail else "")
    return True, ""


def _camera_error_text(text):
    low = (text or "").lower()
    if "busy" in low or "in use" in low:
        return "The camera is in use by another app."
    if "permission" in low:
        return "No permission to use the camera."
    if "no such file" in low or "not a video capture" in low or "no such device" in low:
        return "The camera was not found."
    lines = [ln.strip() for ln in (text or "").splitlines() if ln.strip()]
    detail = lines[-1] if lines else ""
    return "The camera did not start." + ((" " + detail[:160]) if detail else "")


def camera_stream_cmd(ffmpeg, device, width=CAM_W, height=CAM_H, fps=CAM_FPS):
    """ffmpeg command that sends RGB frames (width x height x 3) to stdout."""
    vf = ("fps=%d,scale=%d:%d:force_original_aspect_ratio=decrease,"
          "pad=%d:%d:(ow-iw)/2:(oh-ih)/2:black" % (fps, width, height, width, height))
    return [ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin",
            "-f", "v4l2", "-i", device, "-vf", vf,
            "-pix_fmt", "rgb24", "-f", "rawvideo", "-"]


class CameraStream(object):
    """One ffmpeg process that keeps the camera open and sends RGB frames.

    The camera stays open between frames (about 12 frames per second), so
    the camera auto exposure can settle and the picture gets bright. Each
    frame is width * height * 3 bytes (R, G, B).
    """

    def __init__(self, device, width=CAM_W, height=CAM_H, fps=CAM_FPS):
        self.device = device
        self.width = width
        self.height = height
        self.fps = fps
        self.frame_bytes = width * height * 3
        self._cond = threading.Condition()
        self._frame = None
        self._seq = 0
        self._ended = False
        self._error = ""
        self._stderr = ""
        self._proc = None
        self._stop = False
        self._t_read = None
        self._t_err = None

    def start(self):
        ffmpeg = find_ffmpeg()
        if not ffmpeg:
            self._error = "ffmpeg is not installed."
            self._ended = True
            return False
        if not self.device or not os.path.exists(self.device):
            self._error = "The camera was not found."
            self._ended = True
            return False
        try:
            self._proc = subprocess.Popen(
                camera_stream_cmd(ffmpeg, self.device, self.width, self.height, self.fps),
                stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                stderr=subprocess.PIPE)
        except OSError as exc:
            self._error = "ffmpeg could not start: %s" % exc
            self._ended = True
            return False
        self._t_read = threading.Thread(target=self._read_loop, name="sabyos-camera")
        self._t_read.daemon = True
        self._t_err = threading.Thread(target=self._err_loop, name="sabyos-camera-err")
        self._t_err.daemon = True
        self._t_read.start()
        self._t_err.start()
        return True

    def _err_loop(self):
        proc = self._proc
        try:
            while True:
                chunk = proc.stderr.read(4096)
                if not chunk:
                    break
                text = chunk.decode("utf-8", "replace")
                with self._cond:
                    self._stderr = (self._stderr + text)[-2000:]
        except Exception:
            pass

    def _read_loop(self):
        proc = self._proc
        try:
            while not self._stop:
                data = proc.stdout.read(self.frame_bytes)
                if not data:
                    break
                buf = data
                while len(buf) >= self.frame_bytes:
                    frame = buf[:self.frame_bytes]
                    buf = buf[self.frame_bytes:]
                    with self._cond:
                        self._frame = frame
                        self._seq += 1
                        self._cond.notify_all()
        except Exception as exc:
            with self._cond:
                self._stderr = (self._stderr + " " + str(exc))[-2000:]
        try:
            proc.stdout.close()
        except Exception:
            pass
        try:
            proc.wait(timeout=1.0)
        except Exception:
            pass
        if self._t_err is not None:
            self._t_err.join(timeout=1.0)
        with self._cond:
            self._ended = True
            if not self._stop and not self._error:
                text = self._stderr.strip()
                if text:
                    self._error = _camera_error_text(text)
                else:
                    self._error = "The camera stopped sending pictures."
            self._cond.notify_all()

    def wait_frame(self, last_seq=0, timeout=1.0):
        """Return (seq, frame) for the newest frame after last_seq, or None."""
        end = time.monotonic() + max(0.0, timeout)
        with self._cond:
            while self._seq <= last_seq and not self._ended and not self._stop:
                left = end - time.monotonic()
                if left <= 0:
                    break
                self._cond.wait(min(left, 0.25))
            if self._seq > last_seq:
                return self._seq, self._frame
            return last_seq, None

    def ended(self):
        with self._cond:
            return self._ended

    def error(self):
        with self._cond:
            return self._error

    def stop(self):
        self._stop = True
        proc = self._proc
        if proc is not None:
            try:
                if proc.poll() is None:
                    proc.terminate()
                    try:
                        proc.wait(timeout=1.0)
                    except Exception:
                        proc.kill()
                        try:
                            proc.wait(timeout=1.0)
                        except Exception:
                            pass
            except Exception:
                pass
        for thread in (self._t_read, self._t_err):
            if thread is not None and thread is not threading.current_thread():
                thread.join(timeout=1.0)
        for pipe in (getattr(proc, "stdout", None), getattr(proc, "stderr", None)):
            try:
                pipe.close()
            except Exception:
                pass
        with self._cond:
            self._ended = True
            self._cond.notify_all()


def scan_camera_frame(device=None, out_path=None, timeout=10):
    """Look for a QR code in the live camera stream (bright, color frames).

    out_path is kept for compatibility; frames are no longer written to it.
    """
    lib, err = _load_zbar()
    empty = {"ok": False, "found": False, "device": "", "image": "", "text": "",
             "texts": [], "wifi": parse_wifi_qr(""), "error": ""}

    def failed(message, dev=""):
        out = dict(empty)
        out["device"] = dev
        out["error"] = message
        return out

    if not lib:
        return failed(err)
    if not find_ffmpeg():
        return failed("ffmpeg is not installed.")
    devices = [device] if device else [c["device"] for c in camera_list()]
    if not devices:
        return failed("No camera was found.")
    last_error = ""
    deadline = time.monotonic() + max(1.0, float(timeout))
    for dev in devices:
        stream = CameraStream(dev)
        if not stream.start():
            last_error = stream.error() or "The camera did not start."
            if time.monotonic() >= deadline:
                break
            continue
        found = None
        produced = False
        seq = 0
        frames = 0
        try:
            while time.monotonic() < deadline:
                left = max(0.05, min(1.0, deadline - time.monotonic()))
                seq, frame = stream.wait_frame(seq, left)
                if frame is None:
                    if stream.ended():
                        if not produced:
                            last_error = stream.error() or "The camera did not send a picture."
                        break
                    continue
                produced = True
                frames += 1
                gray = frame[1::3]   # green channel works as a gray picture
                texts = decode_gray(CAM_W, CAM_H, gray)
                if texts:
                    result = {"ok": True, "found": True, "device": dev, "image": "",
                              "text": texts[0], "texts": texts,
                              "wifi": parse_wifi_qr(texts[0]), "error": ""}
                    for text in texts:
                        wifi = parse_wifi_qr(text)
                        if wifi["ok"]:
                            result["text"] = text
                            result["wifi"] = wifi
                            break
                    found = result
                    if result["wifi"].get("ok") or frames >= 8:
                        return result
        finally:
            stream.stop()
        if found is not None:
            return found
        if produced:
            return {"ok": True, "found": False, "device": dev, "image": "",
                    "text": "", "texts": [], "wifi": parse_wifi_qr(""), "error": ""}
        if time.monotonic() >= deadline:
            break
    return failed(last_error or "The camera did not send a picture.", device or "")


def scan_picture(path):
    """Find a Wi-Fi QR code in a picture file."""
    result = decode_image_file(path)
    out = {"ok": result["ok"], "found": result["found"], "text": "",
           "texts": result.get("texts", []), "wifi": parse_wifi_qr(""),
           "error": result.get("error", "")}
    if not result["ok"]:
        return out
    for text in result.get("texts", []):
        wifi = parse_wifi_qr(text)
        if wifi["ok"]:
            out["text"] = text
            out["wifi"] = wifi
            return out
    if result.get("texts"):
        out["text"] = result["texts"][0]
        out["wifi"] = parse_wifi_qr(result["texts"][0])
    return out


def main(argv=None):
    """Small command line for tests: parse TEXT | decode IMAGE | frame [DEV]."""
    import json
    args = list(sys.argv[1:] if argv is None else argv)
    if not args:
        print("Usage: sabyos_netqr.py parse TEXT | decode IMAGE | frame [DEVICE]")
        return 2
    cmd = args[0]
    if cmd == "parse" and len(args) > 1:
        print(json.dumps(parse_wifi_qr(args[1])))
        return 0
    if cmd == "decode" and len(args) > 1:
        print(json.dumps(scan_picture(args[1])))
        return 0
    if cmd == "frame":
        print(json.dumps(scan_camera_frame(args[1] if len(args) > 1 else None)))
        return 0
    print("Usage: sabyos_netqr.py parse TEXT | decode IMAGE | frame [DEVICE]")
    return 2


if __name__ == "__main__":
    sys.exit(main())

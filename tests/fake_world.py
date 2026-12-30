"""A pretend Ollama (port 11999) and a pretend internet (port 11998) for testing a TESTING build.
Set MP_PORT=11999 and MP_WEB=11998 for the app. $WORK holds the switches:
  mode       ok, slow, junk, old, broken, invent (first answers with a song that does not exist) or only_invent
  up         Ollama is running while this file exists
  model      the chosen model is installed while this file exists
  hum        what the pretend ACRCloud answers: match, weak, none or limit (its key is id/s3cret)
  other      another app has its own model loaded in Ollama
  offline    the internet is down while this file exists
  installer  what the pretend OllamaSetup.exe contains"""
import base64, hashlib, hmac, http.server, io, json, math, os, re, struct, threading, time, urllib.parse, wave
from PIL import Image, ImageDraw
work = os.environ["WORK"]
have = lambda n: os.path.exists(os.path.join(work, n))
def log(*a): print(*a, flush=True)
answers = [("Midnight City", "M83", "Synth-pop", "Its glowing synths suit a late, restless mood."), ("Pink + White", "Frank Ocean", "R&B", "Soft and sunlit, it lets a busy head slow down."), ("Kerala", "Bonobo", "Electronic", "A steady pulse that keeps you moving without shouting.")]
fake = ("Neon Rain on Velvet Streets", "The Paper Lanterns", "Indie", "Made up.")
count = 0; tries = 0
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, code, b, kind="application/json"):
        if not isinstance(b, bytes): b = json.dumps(b).encode()
        self.send_response(code); self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
class Web(H):
    def do_POST(self):
        b = self.rfile.read(int(self.headers["Content-Length"])); f = {k.decode(): v for k, v in re.findall(rb'name="([a-z_]+)"\r\n\r\n(.*?)\r\n', b)}
        text = "\n".join(["POST", "/v1/identify", f["access_key"].decode(), "audio", "1", f["timestamp"].decode()])
        good = base64.b64encode(hmac.new(b"s3cret", text.encode(), hashlib.sha1).digest()) == f["signature"]
        sound = b[b.index(b"RIFF"):b.index(b"\r\n--", b.index(b"RIFF"))]; w = wave.open(io.BytesIO(sound))
        log("identify", self.path, "signature ok" if good else "BAD SIGNATURE", len(sound) == int(f["sample_bytes"]), w.getparams()[:4], round(w.getnframes() / w.getframerate(), 1), "s")
        mode = open(os.path.join(work, "hum")).read().strip(); time.sleep(1.5)
        if not good: return self.send(200, {"status": {"code": 3014, "msg": "Invalid Signature"}})
        if mode == "limit": return self.send(200, {"status": {"code": 3003, "msg": "Limit exceeded"}})
        if mode == "none": return self.send(200, {"status": {"code": 1001, "msg": "No result"}})
        s = [("Midnight City (Album Version)", "M83", "0.88"), ("Midnight City", "M83", "0.86"), ("Kerala", "Bonobo", "0.67"), ("Sunset Lover", "Petit Biscuit", "0.55"), ("Noise", "Nobody", "0.31")]
        if mode == "weak": s = s[2:]
        self.send(200, {"status": {"code": 0, "msg": "Success"}, "metadata": {"humming": [{"title": t, "artists": [{"name": a}], "score": v} for t, a, v in s]}})
    def do_GET(self):
        if have("offline"): return self.connection.close()
        u = urllib.parse.urlparse(self.path); q = urllib.parse.parse_qs(u.query)
        if u.path == "/search":
            term = q["term"][0]; log("search", q["country"][0], term)
            if "Paper Lanterns" in term: return self.send(200, {"resultCount": 1, "results": [{"trackName": "Neon Rain", "artistName": "Someone Else"}]})
            best = next((a for a in answers if a[1] in term and a[0] in term), None)
            t, a = (best[0], best[1]) if best else ("", "")
            if not best:
                src = open(os.path.join(os.path.dirname(__file__), "../src/picks.cpp"), encoding="utf8").read()
                for ar, ti in re.findall(r'\{ "([^"]+)", "([^"]+)" \}', src):
                    ar = ar.encode().decode("unicode_escape").encode("latin1").decode("utf8") if "\\x" in ar else ar
                    ti = ti.encode().decode("unicode_escape").encode("latin1").decode("utf8") if "\\x" in ti else ti
                    if term == ar + " " + ti: t, a = ti, ar
            r = [{"trackName": t + " (Karaoke Version)", "artistName": "Karaoke Stars", "primaryGenreName": "Karaoke"}, {"trackName": t + " (2011 Remaster)", "artistName": a, "primaryGenreName": "Alternative", "trackViewUrl": "https://music.apple.com/us/album/x", "previewUrl": "http://127.0.0.1:11998/" + ("preview.m4a" if have("preview.m4a") else "preview.wav"), "artworkUrl100": "http://127.0.0.1:11998/art/%s/100x100bb.jpg" % urllib.parse.quote(t)}]
            return self.send(200, {"resultCount": 2, "results": r if t else []})
        if u.path.startswith("/art/"):
            log("cover", u.path.split("/")[-1]); h = sum(u.path.encode()) % 360
            im = Image.new("RGB", (200, 200)); d = ImageDraw.Draw(im)
            for y in range(200): d.line((0, y, 200, y), fill=tuple(Image.new("HSV", (1, 1), ((h * 255 // 360 + y // 4) % 255, 150, 235 - y // 2)).convert("RGB").getpixel((0, 0))))
            d.ellipse((50, 40, 150, 140), fill=(255, 236, 205)); d.rectangle((0, 130, 200, 200), fill=(24, 26, 44)); b = io.BytesIO(); im.save(b, "JPEG"); return self.send(200, b.getvalue(), "image/jpeg")
        if u.path == "/preview.m4a": log("preview m4a"); return self.send(200, open(os.path.join(work, "preview.m4a"), "rb").read(), "audio/mp4")
        if u.path == "/preview.wav":
            log("preview"); b = io.BytesIO(); w = wave.open(b, "wb"); w.setparams((1, 2, 8000, 0, "NONE", "")); w.writeframes(b"".join(struct.pack("<h", int(3000 * math.sin(i / 3))) for i in range(8000 * 4))); w.close(); return self.send(200, b.getvalue(), "audio/wav")
        if u.path == "/OllamaSetup.exe":
            data = open(os.path.join(work, "installer"), "rb").read(); size = 60_000_000
            log("installer download"); self.send_response(200); self.send_header("Content-Length", str(size)); self.end_headers(); sent = 0
            try:
                while sent < size:
                    part = (data[sent:sent + 1_000_000]).ljust(min(1_000_000, size - sent), b"\0"); self.wfile.write(part); sent += len(part); time.sleep(.06)
            except OSError: log("installer download stopped by the app")
class Ollama(H):
    def models(self): return ([{"name": "llama3.2:latest", "size": 2019393189}] if have("model") else []) + [{"name": "nomic-embed-text:latest", "size": 1}]
    def do_GET(self): self.send(200, {"models": self.models()} if "tags" in self.path else {"models": [{"name": n} for n in (["llama3.2:latest"] + (["other:7b"] if have("other") else []))]} if "ps" in self.path else {"version": "0"})
    def do_POST(self):
        global count, tries
        q = json.loads(self.rfile.read(int(self.headers["Content-Length"]))); mode = open(os.path.join(work, "mode")).read().strip()
        if self.path == "/api/pull":
            log("pull", q["model"]); self.send_response(200); self.end_headers(); total = 2019393189
            try:
                for i in range(41):
                    self.wfile.write((json.dumps({"status": "pulling abc", "total": total, "completed": total * i // 40}) + "\n").encode()); time.sleep(.1)
                open(os.path.join(work, "model"), "w").close(); self.wfile.write(b'{"status":"success"}\n')
            except OSError: log("pull stopped by the app")
            return
        if "prompt" not in q: log("unload", q); return self.send(200, {})
        log("ask", mode, json.dumps({k: q.get(k) for k in ("model", "keep_alive", "prompt")}))
        if not have("model"): return self.send(404, {"error": "model not found"})
        if mode == "broken": return self.send(500, {"error": "model requires more system memory (3.1 GiB) than is available (2.0 GiB)"})
        if mode == "old" and q["format"] != "json": return self.send(400, {"error": "invalid format"})
        if mode == "junk": return self.send(200, {"response": "{\"title\": \"Half"})
        time.sleep(20 if mode == "slow" else .8); tries += 1
        if mode == "only_invent" or (mode == "invent" and "do not exist" not in q["prompt"]): s = fake
        else: s = answers[count % 3]; count += 1
        try: self.send(200, {"response": json.dumps(dict(zip(("title", "artist", "genre", "reason"), s)))})
        except OSError: log("the app left")
def ollama():
    s = None
    while True:
        if have("up") and not s: s = http.server.ThreadingHTTPServer(("127.0.0.1", 11999), Ollama); threading.Thread(target=s.serve_forever, daemon=True).start()
        if not have("up") and s: s.shutdown(); s.server_close(); s = None
        time.sleep(.2)
threading.Thread(target=ollama, daemon=True).start()
http.server.ThreadingHTTPServer(("127.0.0.1", 11998), Web).serve_forever()

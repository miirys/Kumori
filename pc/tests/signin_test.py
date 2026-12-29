#!/usr/bin/env python3
# One sign-in at NVIDIA has to last. Runs the helper's own page (account/Account.qml) in its real browser
# against a small stand-in for NVIDIA's, which gives out a new session each time it is asked and takes no
# old one twice. Needs qml6 with QtWebEngine and openssl:
#   nix build .#account && PATH=$PWD/result/libexec:$PATH pc/tests/signin_test.py
# Nothing here talks to NVIDIA.
import http.server, json, os, shutil, ssl, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.realpath(__file__))
ACCOUNT = os.environ.get("ACCOUNT", os.path.join(HERE, "../account"))
HOME, LOGIN, API = "www.nvidia.com", "login.nvidia.com", "api-prod.nvidia.com"


class Site:
    session = 0       # the only one that counts
    made = 0
    slow = 0          # seconds NVIDIA's script takes to renew it
    signs = False     # somebody is there to fill in the form
    page = "form"     # or "blank", "gone"
    stay = ""         # how "Stay logged in" comes
    unticks = False   # and what they do with it
    ticked = None
    renewed = threading.Event()


FORM = """<body><form><input type="text" id="email"><div class="mat-mdc-checkbox"><input type="checkbox" id="box" %s><label for="box">Stay logged in</label></div>
<input type="checkbox" id="news"><label for="news">Send me news</label></form><script>
if (%s) setTimeout(() => { if (%s) box.click(); setTimeout(() => location.href = "/done?" + box.checked + news.checked, 1500); }, 1500);</script>"""


class Answer(http.server.BaseHTTPRequestHandler):
    def give(self, body, kind="text/html", code=200, **more):
        self.send_response(code)
        for k, v in {"Content-Type": kind, "Content-Length": str(len(body.encode())), "Cache-Control": "no-store", **more}.items():
            self.send_header(k.replace("_", "-"), v)
        self.end_headers()
        self.wfile.write(body.encode())

    def do_OPTIONS(self):
        self.give("", Access_Control_Allow_Origin="*", Access_Control_Allow_Headers="*")

    def new(self):
        Site.made += 1
        Site.session = Site.made
        # Without a date, as a session's is.
        return {"Set_Cookie": f"session={Site.session}; Domain=nvidia.com; Path=/; Secure; HttpOnly"}

    def do_GET(self):
        host, path = self.headers["Host"].split(":")[0], self.path.split("?")[0]
        known = Site.session and f"session={Site.session}" in self.headers.get("Cookie", "").split("; ")
        if host == HOME and "pass=" in self.path and known:
            self.give("""<body><script>setTimeout(() => { const x = new XMLHttpRequest(); x.open("GET", "https://api-prod.nvidia.com/gfn-paywall-api/api/v2/subscriptions");
                x.setRequestHeader("idToken", "made-up"); x.send(); }, 500)</script>""")
        elif host == HOME:
            self.give("", code=302, Location=f"https://{LOGIN}/authorize")
        elif host == API and path.endswith("subscriptions"):
            self.give(json.dumps({"productSubType": "TIME_CAPPED", "timecapDetails": {"spanStartDate": "2026-12-01T00:00:00Z", "spanEndDate": "2026-12-29T00:00:00Z"}}), "application/json", Access_Control_Allow_Origin="*")
        elif host == API:
            self.give(json.dumps({"sessionHistory": [{"gameTitle": "Lanternfall", "sessionStartDate": "2026-12-20T10:00:00.000Z", "totalPlaytime": 60}]}), "application/json", Access_Control_Allow_Origin="*")
        elif path == "/done":
            Site.ticked = self.path.split("?")[1]
            self.give("", code=302, Location=f"https://{HOME}/?pass=1", **self.new())
        elif path == "/renew" and known:
            self.give("", code=302, Location=f"https://{HOME}/?pass=1", **self.new())
            Site.renewed.set()
        elif path == "/authorize" and known:
            # As NVIDIA's, it has loaded long before its script is done.
            self.give(f"<body>One moment<script>setTimeout(() => location.href = '/renew', {Site.slow * 1000})</script>")
        elif Site.page == "gone":
            self.connection.close()
        elif Site.page == "blank":
            self.give("<body>")
        else:
            self.give(FORM % (Site.stay, str(Site.signs).lower(), str(Site.unticks).lower()))

    def log_message(self, *a):
        pass


def serve(folder):
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", folder + "/k", "-out", folder + "/c", "-days", "2", "-subj", "/CN=stand-in"], check=True, capture_output=True)
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Answer)
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    c.load_cert_chain(folder + "/c", folder + "/k")
    s.socket = c.wrap_socket(s.socket, server_side=True)
    s.handle_error = lambda *a: None
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s.server_address[1]


def start(ask=False):
    env = {k: v for k, v in os.environ.items() if not k.lower().endswith("_proxy")}
    env |= {"HOME": folder, "XDG_DATA_HOME": folder + "/data", "XDG_CACHE_HOME": folder + "/cache", "QML_XHR_ALLOW_FILE_READ": "1", "QT_FORCE_STDERR_LOGGING": "1", "QT_LOGGING_RULES": "*=false;qml.debug=true",
            "QT_QUICK_BACKEND": "software", "QTWEBENGINE_DISABLE_SANDBOX": "1",
            "QTWEBENGINE_CHROMIUM_FLAGS": f'--host-resolver-rules="MAP * 127.0.0.1:{port}" --ignore-certificate-errors --disable-gpu --no-proxy-server'}
    if os.path.exists(folder + "/stop"):
        os.remove(folder + "/stop")
    return subprocess.Popen(["qml6", ACCOUNT + "/Account.qml", "--", "--ask" if ask else "--quiet", "--stop=file://" + folder + "/stop", "-platform", "offscreen"], env=env, stderr=subprocess.PIPE, stdout=subprocess.DEVNULL, text=True)


def answer(p):
    said = p.communicate(timeout=120)[1]
    for line in said.splitlines():
        if "ANSWER " in line:
            return json.loads(line.split("ANSWER ", 1)[1])
    return {"state": "none"}


def check(name, is_so, more=""):
    global failed
    failed += not is_so
    print("PASS" if is_so else "FAIL", name, more, flush=True)


def signs_in():
    Site.signs = True
    a = answer(start(ask=True))
    Site.signs = False
    return a["state"]


folder, failed = tempfile.mkdtemp(prefix="kumori-signin-"), 0
port = serve(folder)
try:
    check("signing in", signs_in() == "ok")
    check("ticks Stay logged in, and nothing else", Site.ticked == "truefalse", Site.ticked)
    a = answer(start())["state"]
    check("read by a new process, closed as soon as it was signed in", a == "ok", a)
    for Site.slow in (2, 8):
        a = answer(start())["state"]
        check(f"NVIDIA takes {Site.slow} s to renew it", a == "ok", a)
    Site.slow = 0
    # Someone opens the sign-in, or Kumori wants it gone, just after NVIDIA has given out the next one.
    lost = 0
    for i in range(3):
        Site.renewed.clear()
        p = start()
        Site.renewed.wait(30)
        with open(folder + "/stop", "w") as f:
            f.write("stop")
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            p.kill()
        p.communicate()
        lost += answer(start())["state"] != "ok"
    check("stopped in the middle of reading, three times", lost == 0, f"lost {lost}")
    Site.page, Site.session = "blank", 0
    a = answer(start())["state"]
    check("a page that stays empty is no expired sign-in", a == "error", a)
    Site.page = "gone"
    a = answer(start())["state"]
    check("nor one that doesn't load", a == "error", a)
    Site.page = "form"
    a = answer(start())["state"]
    check("a real form is", a == "sign-in", a)
    Site.unticks = True
    signs_in()
    check("unticked by hand, it stays so", Site.ticked == "falsefalse", Site.ticked)
finally:
    shutil.rmtree(folder, ignore_errors=True)
sys.exit(failed > 0)

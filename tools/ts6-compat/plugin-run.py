#!/usr/bin/env python3
"""End-to-end check of the real TFAR plugin on a TeamSpeak 6 server (or, as a control, teamspeak:latest):
bravo talks all the time, a stand-in for Arma moves the two players and keys bravo's radio, and the test measures
what alpha hears.
Needs build/gh/task_force_radio_win64/TFAR_win64.dll (gh run download) and an ARM host (Box64).
Usage: plugin-run.py [SERVER_IMAGE]; CPUS=0-4 pins the containers, FIRST=alpha|bravo sets who is in the channel first. Running it accepts TeamSpeak's licence and terms."""
import array, math, os, pathlib, secrets, socket, subprocess, sys, tempfile, time, urllib.parse, urllib.request, json

image = sys.argv[1] if len(sys.argv) > 1 else "teamspeaksystems/teamspeak6-server:latest"
root = pathlib.Path(__file__).resolve().parents[2]
pin = ["--cpuset-cpus", os.environ["CPUS"]] if os.environ.get("CPUS") else []
net = f"tfar-plugin-{os.getpid()}"
out = pathlib.Path(tempfile.mkdtemp(prefix="tfar-plugin-")); out.chmod(0o777)
failed = []
AUDIBLE, SILENT = 100, 5  # RMS of 16-bit samples; a muted player measures 0

def docker(*a, check=True, **k):
    return subprocess.run(["docker", *a], check=check, capture_output=True, **k).stdout

def check(ok, what):
    print(("OK   " if ok else "BAD  ") + what, flush=True)
    if not ok: failed.append(what)

def command(who, distance, freq, pressed):
    tmp = out / f"{who}.tmp"; tmp.write_text(f"{distance} {freq} {pressed}\n"); tmp.chmod(0o666); tmp.rename(out / f"{who}.cmd")

def status(who):
    try: s = (out / f"{who}.status").read_text().strip().split("|")
    except (OSError, UnicodeDecodeError): s = []
    return s if len(s) == 5 else [""] * 5

def loudness(seconds=3):
    raw = docker("exec", f"{net}-alpha", "bash", "-c", "XDG_RUNTIME_DIR=/tmp/run timeout %d parec -d ears.monitor --format=s16le "
                 "--rate=48000 --channels=1; true" % seconds)
    a = array.array("h", raw[: len(raw) // 2 * 2])
    if len(a) < 48000: sys.exit("could not record alpha's speakers")
    return math.sqrt(sum(x * x for x in a) / len(a))

def wait(what, test, seconds=90):
    end = time.time() + seconds
    while time.time() < end:
        if test(): check(True, what); return True
        time.sleep(0.5)
    check(False, what); return False

try:
    docker("build", "-q", *pin, "-t", "tfar-plugin-client", "-f", "tools/ts6-compat/Dockerfile.plugin", ".", cwd=root)
    docker("network", "create", net)
    key = secrets.token_urlsafe(24).replace("-", "a").replace("_", "b")
    ts3 = image.startswith("teamspeak:")  # a TeamSpeak 3 server as the control
    docker("run", "-d", "--name", f"{net}-server", "--network", net, *pin, *(["--platform", "linux/amd64"] if ts3 else []),
           "-e", "TSSERVER_LICENSE_ACCEPTED=accept", "-e", "TSSERVER_QUERY_HTTP_ENABLED=1", "-e", f"TSSERVER_QUERY_ADMIN_API_KEY={key}",
           "-e", "TS3SERVER_LICENSE=accept", "-e", f"TS3SERVER_SERVERADMIN_PASSWORD={key}", image)
    ip = docker("inspect", "-f", "{{range .NetworkSettings.Networks}}{{.IPAddress}}{{end}}", f"{net}-server").decode().strip()

    def create_channel():
        if ts3:
            with socket.create_connection((ip, 10011), 5) as c:
                c.sendall(f"login serveradmin {key}\nuse 1\nchannelcreate channel_name=TaskForceRadio channel_password=123 channel_flag_permanent=1\nquit\n".encode())
                r = b"".join(iter(lambda: c.recv(4096), b"")).decode()
            return "cid=" in r, r
        q = urllib.parse.urlencode(dict(channel_name="TaskForceRadio", channel_password="123", channel_flag_permanent=1))
        r = json.load(urllib.request.urlopen(urllib.request.Request(f"http://{ip}:10080/1/channelcreate?{q}", headers={"x-api-key": key}), timeout=5))
        return r["status"]["code"] == 0, r
    for _ in range(30):
        try: ok, answer = create_channel()
        except OSError as e: ok, answer = False, e
        if ok: break
        time.sleep(1)
    else: sys.exit(f"could not create the channel: {answer}")

    up = True
    # FIRST=bravo: alpha joins the channel while bravo is in the middle of talking; FIRST=alpha: the other way round
    first = os.environ.get("FIRST", "bravo"); second = {"alpha": "bravo", "bravo": "alpha"}[first]
    for me, other in ((first, second), (second, first)):
        command(me, 10, 100, 0)
        docker("run", "-d", "--name", f"{net}-{me}", "--network", net, *pin, "--shm-size", "512m", "-e", f"ME={me}", "-e", f"OTHER={other}",
               "-e", f"SERVER={net}-server", *(["-e", "TALKS=1"] if me == "bravo" else []), "-v", f"{out}:/out", "tfar-plugin-client")

        up = up and wait(f"{me}: plugin answers the game", lambda: status(me)[0] == "PONG") and \
            wait(f"{me}: moved into TaskForceRadio", lambda: status(me)[3] == "TaskForceRadio", 40)
    if up:
        print("plugin", status("alpha")[1], "on server", repr(status("alpha")[2]))
        time.sleep(4)
        mid = loudness(); print(f"10 m away, direct speech: {mid:.0f}, speaking/receiving (alpha, bravo): {status('alpha')[4]}"); check(mid > AUDIBLE, "alpha hears bravo 10 m away")
        for w in ("alpha", "bravo"): command(w, 2, 100, 0)
        time.sleep(2)
        near = loudness(); print(f"2 m away, direct speech: {near:.0f}"); check(near > mid * 1.5, "bravo is clearly louder at 2 m")
        for w in ("alpha", "bravo"): command(w, 2000, 100, 0)
        time.sleep(3)
        far = loudness(); print(f"2 km away, no radio: {far:.0f}"); check(far < SILENT, "alpha does not hear bravo 2 km away")
        command("bravo", 2000, 100, 1); time.sleep(2)
        radio = loudness(); print(f"2 km away, radio on alpha's frequency: {radio:.0f}"); check(radio > AUDIBLE, "alpha hears bravo over the radio")
        bits = status("alpha")[4].split(); print("speaking/receiving (alpha, bravo):", bits)
        check(len(bits) == 2 and bits[0][1:] == "1" and bits[1][:1] == "1", "game is told alpha is receiving and bravo is transmitting")
        command("bravo", 2000, 100, 0); time.sleep(2)
        off = loudness(); print(f"radio released: {off:.0f}"); check(off < SILENT, "silence after the radio key is released")
        command("bravo", 2000, 200, 0); time.sleep(1); command("bravo", 2000, 200, 1); time.sleep(2)
        other = loudness(); print(f"radio on another frequency: {other:.0f}"); check(other < SILENT, "alpha does not hear another frequency")
    if failed:
        for w in ("alpha", "bravo"):
            (out / f"{w}.png").write_bytes(docker("exec", f"{net}-{w}", "bash", "-c", "DISPLAY=:1 import -window root png:-", check=False))
            print(f"== {w}", status(w)); r = subprocess.run(["docker", "logs", "--tail", "15", f"{net}-{w}"], capture_output=True, text=True); print((r.stdout + r.stderr)[-1800:])
finally:
    subprocess.run(["docker", "rm", "-fv", *[f"{net}-{n}" for n in ("server", "alpha", "bravo")]], capture_output=True)
    subprocess.run(["docker", "network", "rm", net], capture_output=True)
print("files:", out); print("FAIL" if failed else "PASS"); sys.exit(bool(failed))

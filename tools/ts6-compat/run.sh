#!/bin/bash
# Checks that what TFAR needs from TeamSpeak works on a server: two real TeamSpeak 3 clients with a probe plugin
# join a throwaway server. Usage: run.sh [SERVER_IMAGE]   (default: the TeamSpeak 6 server; teamspeak:latest = TS3)
# Starting it accepts TeamSpeak's server licence and client terms. CPUS=0-4 pins the containers. Exit 0 = every check passed.
set -eu
cd "$(dirname "$0")/../.."
IMAGE=${1:-teamspeaksystems/teamspeak6-server:latest}
NET=tfar-compat-$$ OUT=$(mktemp -d)
PIN=(${CPUS:+--cpuset-cpus "$CPUS"})
PLATFORM=(); case $IMAGE in teamspeak:*) PLATFORM=(--platform linux/amd64);; esac
chmod 777 "$OUT"
trap 'docker rm -fv $NET-server $NET-alpha $NET-bravo >/dev/null 2>&1; docker network rm $NET >/dev/null 2>&1' EXIT

docker build -q "${PIN[@]}" -t tfar-ts6-client -f tools/ts6-compat/Dockerfile . >/dev/null
docker network create $NET >/dev/null
KEY=$(head -c 24 /dev/urandom | base64 | tr -d '/+=')
docker run -d --name $NET-server --network $NET "${PIN[@]}" "${PLATFORM[@]}" \
    -e TSSERVER_LICENSE_ACCEPTED=accept -e TSSERVER_QUERY_HTTP_ENABLED=1 -e TSSERVER_QUERY_ADMIN_API_KEY=$KEY \
    -e TS3SERVER_LICENSE=accept -e TS3SERVER_QUERY_PROTOCOLS=raw,http -e TS3SERVER_SERVERADMIN_PASSWORD=$KEY "$IMAGE" >/dev/null

# The channel TFAR moves players into, with its password
docker run --rm -i --network $NET "${PIN[@]}" -e S=$NET-server -e KEY=$KEY -e IMAGE="$IMAGE" python:3-slim python - <<'PY'
import json, os, socket, time, urllib.request
s, key = os.environ["S"], os.environ["KEY"]
def make():
    if "teamspeak6" in os.environ["IMAGE"]:
        u = f"http://{s}:10080/1/channelcreate?channel_name=TaskForceRadio&channel_password=123&channel_flag_permanent=1"
        r = json.load(urllib.request.urlopen(urllib.request.Request(u, headers={"x-api-key": key}), timeout=5))
        return r["status"]["code"] == 0, r
    c = socket.create_connection((s, 10011), 5)
    c.sendall(f"login serveradmin {key}\nuse 1\nchannelcreate channel_name=TaskForceRadio channel_password=123 channel_flag_permanent=1\nquit\n".encode())
    r = b"".join(iter(lambda: c.recv(4096), b"")).decode()
    return "cid=" in r, r
for i in range(60):
    try: ok, r = make()
    except OSError as e: ok, r = False, e
    if ok: break
    time.sleep(1)
else: raise SystemExit(f"could not create the channel: {r}")
PY

for n in alpha bravo; do
    docker run -d --name $NET-$n --network $NET "${PIN[@]}" --shm-size 512m --security-opt seccomp=unconfined \
        -e PROBE_NAME=$n -e SERVER=$NET-server -v "$OUT:/out" tfar-ts6-client >/dev/null
done
for ((i = 0; i < ${WAIT:-240}; i++)); do
    [ "$(cat "$OUT"/*.log 2>/dev/null | grep -c ^DONE)" = 2 ] && break
    sleep 1
done
for n in alpha bravo; do
    echo "== $n"; cat "$OUT/$n.log" 2>/dev/null || echo "no log"
    grep -q ^DONE "$OUT/$n.log" 2>/dev/null || {
        docker exec $NET-$n sh -c 'DISPLAY=:1 import -window root /out/'$n.png || true; docker logs --tail 20 $NET-$n; }
done
echo "logs: $OUT"
[ "$(cat "$OUT"/*.log | grep -c ^DONE)" = 2 ] && ! grep -q '^BAD' "$OUT"/*.log && echo PASS || { echo FAIL; exit 1; }

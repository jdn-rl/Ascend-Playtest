"""Runs hub_checks against a stand-in for Epic, Rocket League's online service and the replay server.

It speaks real HTTP and WebSocket on localhost. The test sets it up through /control. Usage: hub_end_to_end.py <hub_checks.exe>
"""
import base64
import hashlib
import hmac
import json
import struct
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs

REPLAY = b"\x58\x1b\0\0" + b"\0" * 16 + b"TAGame.Replay_Soccar_TA\0" + b"x" * 5000
KEY = b"c338bd36fb8c42b1a431d30add939fc7"


def sign(body: bytes) -> str:
    return base64.b64encode(hmac.new(KEY, b"-" + body, hashlib.sha256).digest()).decode()


class State:
    def __init__(self):
        self.reset()

    def reset(self):
        self.entries, self.requests, self.replays = [], [], {}
        self.refresh_tokens = {"first"}
        self.accepted_version = "261215.33795.537503"
        self.version_source = ""

    def add_match(self, guid, playlist=11, mine=3, theirs=2, overtime=False, replay=True, start=None, skills=None):
        path = f"/Match.replay?MatchGUID={guid}"
        if replay:
            self.replays[path] = REPLAY if replay is True else replay.encode()
        when = start if start is not None else 1_790_000_000 + len(self.entries) * 600
        self.entries.append({"ReplayUrl": f"{URL}{path}", "Match": {
            "MatchGUID": guid, "RecordStartTimestamp": when, "Playlist": playlist,
            "WinningTeam": 1 if mine > theirs else 0, "Team0Score": theirs, "Team1Score": mine, "bOverTime": overtime,
            "bNoContest": False, "Players": [{"PlayerID": "Epic|abc|0", "PlayerName": "Me", "LastTeam": 1, "Skills": skills},
                                             {"PlayerID": "Steam|9|0", "PlayerName": "Other", "LastTeam": 0}]}})


STATE = State()


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args): ...

    def reply(self, status, body, kind="application/json"):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def control(self, order):
        for name, value in order.items():
            if name == "reset":
                STATE.reset()
            elif name == "match":
                STATE.add_match(**value)
            elif name == "refresh_tokens":
                STATE.refresh_tokens = set(value)
            else:
                setattr(STATE, name, value)

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        if self.path == "/control":
            self.control(json.loads(body))
            return self.reply(200, {})
        STATE.requests.append(self.path)
        if self.path == "/egs/token":
            form = {key: value[0] for key, value in parse_qs(body.decode()).items()}
            assert self.headers["Authorization"].startswith("Basic ") and form["token_type"] == "eg1"
            if form["grant_type"] == "refresh_token":
                if form["refresh_token"] not in STATE.refresh_tokens:
                    return self.reply(400, {"errorCode": "errors.com.epicgames.account.auth_token.invalid_refresh_token"})
                STATE.refresh_tokens.clear()  # each one works once
            elif form["code"] != "0" * 32:
                return self.reply(400, {"errorCode": "errors.com.epicgames.account.oauth.authorization_code_not_found"})
            new = f"refresh-{len(STATE.requests)}"
            STATE.refresh_tokens.add(new)
            return self.reply(200, {"access_token": "egs", "refresh_token": new, "expires_in": 28800, "displayName": "Me"})
        if self.path == "/eos":
            form = {key: value[0] for key, value in parse_qs(body.decode()).items()}
            assert form["exchange_code"] == "exchange" and form["deployment_id"]
            return self.reply(200, {"access_token": "eos", "account_id": "abc", "expires_in": 7200})
        if self.path == "/rpc/Auth/AuthPlayer/v2":
            if self.headers["PsySig"] != sign(body):
                return self.reply(200, {"Error": {"Type": "BadSignature", "Message": ""}})
            if STATE.accepted_version not in self.headers["User-Agent"]:
                return self.reply(200, {"Error": {"Type": "VersionMismatch", "Message": ""}})
            assert json.loads(body)["EpicAuthTicket"] == "eos"
            return self.reply(200, {"Result": {"PerConURLv2": f"ws://127.0.0.1:{PORT}/ws", "PsyToken": "t",
                                               "SessionID": "s", "VerifiedPlayerName": "Me"}})
        self.reply(404, {})

    def do_DELETE(self):
        STATE.requests.append("DELETE " + self.path)
        STATE.refresh_tokens.clear()
        self.reply(200, {})

    def do_GET(self):
        if self.path == "/requests":
            return self.reply(200, "\n".join(STATE.requests).encode(), "text/plain")
        STATE.requests.append(self.path)
        if self.path == "/egs/exchange":
            return self.reply(200, {"code": "exchange"})
        if self.path == "/version":
            return self.reply(200, STATE.version_source.encode(), "text/plain")
        if self.path == "/ws":
            return self.websocket()
        found = STATE.replays.get(self.path)
        self.reply(200, found) if found else self.reply(403, b"expired")

    def websocket(self):
        assert self.headers["PsyToken"] == "t" and self.headers["PsySessionID"] == "s" and not self.headers["Origin"]
        key = self.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", base64.b64encode(hashlib.sha1(key.encode()).digest()).decode())
        self.end_headers()
        self.close_connection = True
        while True:
            head = self.rfile.read(2)
            if len(head) < 2 or head[0] & 15 == 8:
                return
            length = head[1] & 127
            if length == 126:
                length = struct.unpack(">H", self.rfile.read(2))[0]
            mask = self.rfile.read(4)
            text = bytes(b ^ mask[i % 4] for i, b in enumerate(self.rfile.read(length))).decode()
            header, _, body = text.partition("\r\n\r\n")
            fields = dict(line.split(": ", 1) for line in header.split("\r\n"))
            assert fields["PsySig"] == sign(body.encode())
            STATE.requests.append(fields["PsyService"])
            result = {"Matches": STATE.entries} if "History" in fields["PsyService"] else {"RankedPlaylists": [{"Playlist": 61}]}
            self.push("PsyTime: 1\r\n\r\n{\"unrelated\": true}")
            self.push(f"PsyTime: 1\r\nPsyResponseID: {fields['PsyRequestID']}\r\n\r\n{json.dumps({'Result': result})}")

    def push(self, text):
        data = text.encode()
        size = bytes([len(data)]) if len(data) < 126 else b"\x7e" + struct.pack(">H", len(data)) if len(data) < 65536 \
            else b"\x7f" + struct.pack(">Q", len(data))
        self.wfile.write(b"\x81" + size + data)


server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
PORT = server.server_port
URL = f"http://127.0.0.1:{PORT}"
threading.Thread(target=server.serve_forever, daemon=True).start()
sys.exit(subprocess.run([sys.argv[1], URL], timeout=180).returncode)

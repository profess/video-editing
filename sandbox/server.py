"""Internal-only HTTP front for the sandbox (plans/06): POST /run {"code", "inputs"} → {"results"} or {"error"}.

Reachable only from the backend over an internal Docker network with no route to the internet.
"""

import json
from http.server import BaseHTTPRequestHandler, HTTPServer

import runner

MAX_BODY = 200_000


class Handler(BaseHTTPRequestHandler):
    def _reply(self, status: int, body: dict) -> None:
        data = json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self) -> None:  # noqa: N802 - http.server naming
        self._reply(200, {"status": "ok"}) if self.path == "/health" else self._reply(404, {"error": "not found"})

    def do_POST(self) -> None:  # noqa: N802
        if self.path != "/run":
            return self._reply(404, {"error": "not found"})
        length = int(self.headers.get("Content-Length") or 0)
        if length > MAX_BODY:
            return self._reply(413, {"error": "request too large"})
        try:
            body = json.loads(self.rfile.read(length))
            results = runner.run(body["code"], body["inputs"])
        except runner.Rejected as e:
            return self._reply(422, {"error": str(e)})
        except (json.JSONDecodeError, KeyError, TypeError):
            return self._reply(400, {"error": "expected {code, inputs}"})
        return self._reply(200, {"results": results})

    def log_message(self, fmt: str, *args) -> None:  # keep logs to one line per request
        print(f"{self.address_string()} {fmt % args}", flush=True)


if __name__ == "__main__":
    # One request at a time on purpose: CPU-bound children, and it keeps preexec_fn fork-safe.
    # Must listen on the container interface to be reachable; the network is internal-only (no internet).
    HTTPServer(("0.0.0.0", 8001), Handler).serve_forever()  # noqa: S104  # nosec B104

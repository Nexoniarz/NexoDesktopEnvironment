# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""A web server of our own, in place of those for the weather."""

import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def forecast(degrees=7.4):
    now = int(time.time())
    return {"utc_offset_seconds": 3600,
            "current": {"time": now, "temperature_2m": degrees, "relative_humidity_2m": 80,
                        "apparent_temperature": 5, "is_day": 1, "weather_code": 61, "wind_speed_10m": 12},
            "hourly": {"time": [now + 3600 * i for i in range(24)], "temperature_2m": [5] * 24,
                       "weather_code": [3] * 24, "precipitation_probability": [40] * 24, "is_day": [1] * 24},
            "daily": {"time": [now + 86400 * i for i in range(7)], "weather_code": [61] * 7,
                      "temperature_2m_max": [9] * 7, "temperature_2m_min": [-1] * 7,
                      "precipitation_probability_max": [70] * 7}}


class Server:
    """Answers as Open-Meteo does, or as it is told."""

    def __init__(self):
        self.asked, self.agents, self.answer = [], [], json.dumps(forecast()).encode()
        outer = self

        class Handler(BaseHTTPRequestHandler):
            def do_GET(self):  # noqa: N802 (its name is given)
                outer.asked.append(self.path)
                outer.agents.append(self.headers.get("User-Agent"))
                self.send_response(200 if outer.answer is not None else 500)
                self.end_headers()
                self.wfile.write(outer.answer or b"")

            def log_message(self, *_):
                pass
        self.http = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.url = f"http://127.0.0.1:{self.http.server_port}"
        self.thread = threading.Thread(target=self.http.serve_forever)
        self.thread.start()

    def close(self):
        self.http.shutdown()
        self.thread.join()
        self.http.server_close()

# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Nexoniarz
"""The weather on the taskbar, from a server of our own: nothing here uses the internet."""

import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest
from conftest import SCREEN, Desktop, wait_for
from test_taskbar import menus, still_menus

PLACE = "49.75;19.97;Pcim;powiat myślenicki"
WEATHER = (SCREEN[0] - 260, SCREEN[1] - 48, 130, 48)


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


@pytest.fixture
def server():
    s = Server()
    yield s
    s.close()


@pytest.fixture
def desk(tmp_path, server):
    d = Desktop(tmp_path, env={"NDE_WEATHER_SERVER": server.url, "XDG_DATA_DIRS": "/nonexistent",
                               "XDG_DATA_HOME": str(tmp_path / "share")})
    d.start_settings()
    d.setting("TaskbarFloats", ("b", False))
    d.start_taskbar()
    d.settled_pixels(*WEATHER)
    yield d
    d.close()


def picture(d):
    return d.root.get_image(*WEATHER, 2, 0xFFFFFFFF).data


def test_nothing_is_asked_without_a_place(desk, server):
    time.sleep(0.5)
    assert not server.asked


def test_weather_of_the_place(desk, server):
    before = picture(desk)
    desk.setting("WeatherPlace", ("s", PLACE))
    wait_for(lambda: picture(desk) != before, "the weather on the bar")
    assert len(server.asked) == 1
    assert "latitude=49.75&longitude=19.97&" in server.asked[0]
    assert "Pcim" not in server.asked[0], "only the coordinates are sent"
    assert server.agents == ["nexo-desktop"]

    desk.settled_pixels(*WEATHER)
    with_celsius = picture(desk)
    desk.setting("WeatherFahrenheit", ("b", True))
    wait_for(lambda: picture(desk) != with_celsius, "other degrees")
    # It is to the left of the quick settings and the clock.
    x = next(x for x in range(SCREEN[0] - 130, SCREEN[0] - 260, -3)
             if opens_weather(desk, x))
    w, h = still_menus(desk, 1)[0][2:]
    assert w == 380 and h > 400, f"now, the hours and the days, in {w}x{h}"
    desk.click(x, SCREEN[1] - 24)
    wait_for(lambda: not menus(desk), "closed by its button")
    assert len(server.asked) == 1, "the same forecast for all of that"

    desk.setting("WeatherPlace", ("s", ""))
    wait_for(lambda: picture(desk) == before, "no weather again")


def opens_weather(d, x):
    d.click(x, SCREEN[1] - 24)
    time.sleep(0.15)
    found = [m for m in menus(d) if m[2] == 380]
    if not found:
        d.type_key("Escape")
        time.sleep(0.05)
    return bool(found)


@pytest.mark.parametrize("answer", (None, b"", b"<html>", b'{"current":[]}', b"[" * 100000,
                                    b'{"current":{"temperature_2m":1e999,"weather_code":-5}}',
                                    b"x" * (2 * 1024 * 1024)))
def test_wrong_answers(desk, server, answer):
    before = picture(desk)
    server.answer = answer
    desk.setting("WeatherPlace", ("s", PLACE))
    wait_for(lambda: server.asked, "the question")
    time.sleep(0.4)
    assert desk.program.poll() is None, desk.output()
    assert picture(desk) == before, "nothing to show"
    server.answer = json.dumps(forecast()).encode()
    desk.setting("WeatherPlace", ("s", "50.00;20.00;Elsewhere;"))
    wait_for(lambda: picture(desk) != before, "the weather of another place")


def test_ends_while_it_waits(desk, server):
    server.http.shutdown()  # nobody answers
    desk.setting("WeatherPlace", ("s", PLACE))
    time.sleep(0.2)
    desk.program.terminate()
    assert desk.program.wait(5) == 0

#!/usr/bin/env python3
"""The service on a stand-in unit, with a stand-in for Open-Meteo.  python tests/test_service.py [part]
The parts do not depend on each other; without one all of them run at the same time."""
import json
import os
import math
import re
import struct
import subprocess
import sys
import time
import zlib

if len(sys.argv) < 2:
    here = os.path.abspath(__file__)
    jobs = [(p, subprocess.Popen([sys.executable, here, p], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", env=dict(os.environ, PYTHONIOENCODING="utf-8"))) for p in "consent places errors car disk permit".split()]
    bad = 0
    for p, j in jobs:
        out = j.communicate()[0]
        print("== %s\n%s" % (p, out.rstrip()))
        bad |= j.returncode
    sys.exit(bad)

from harness import SVC, Meteo, Unit, check, finish, make_forecast  # noqa: E402

has = lambda f: f["data"]


def consent():
    m = Meteo(); u = Unit(m)
    u.add("gothenburg"); u.post("refresh"); u.post("overview"); u.post("find", q="smögen")
    time.sleep(1)
    check("without a yes nothing goes online", m.asked == [], m.asked)
    check("and it says so", u.post("refresh")["ok"] is False and u.post("find", q="smögen")["ok"] is False)
    u.post("online", on=1)
    f = u.until(has, path="forecast")
    s = u.get("state")
    check("after it a forecast comes", bool(f["data"]) and s["online"] and s["asked"] and s["error"] == "", s)
    check("just as it was sent", f["data"] == json.loads(json.dumps(m.forecast)))
    u.until(lambda f: f["air"], path="forecast")
    check("one request for the forecast, one for the air", m.paths() == ["/v1/forecast", "/v1/air-quality"], m.paths())
    p, q, h = m.asked[0]
    check("the position has two decimals", re.fullmatch(r"-?\d+\.\d\d", q["latitude"]) and re.fullmatch(r"-?\d+\.\d\d", q["longitude"]) and (q["latitude"], q["longitude"]) == ("57.71", "11.97"), q)
    check("it says nothing about who asks", h["User-Agent"] == "weather-client/1.0" and set(h) <= {"Host", "User-Agent", "Accept", "Accept-Encoding", "Connection"}, h)
    n = len(m.asked)
    u.post("online", on=0)
    check("off again: refresh is refused and nothing is asked", not u.post("refresh")["ok"]); time.sleep(0.6)
    check("nothing more went out", len(m.asked) == n)
    u.kill(); u.start()
    s = u.get("state")
    check("the choice is kept over a restart, and the forecast", s["online"] is False and s["asked"] and has(u.get("forecast")), s)
    u.end()


def radar():
    m = Meteo(); u = Unit(m, link=True); u.add("gothenburg"); look = lambda zoom=7: u.get("radar", zoom=zoom)
    def wait(what, zoom=7, seconds=15): return u.until(lambda r: u.get("state") and what(r), seconds, "radar?zoom=%d" % zoom)
    full = lambda n=7: lambda r: r["lat"] is not None and len(r["frames"]) == n and r["cover"]
    ours = lambda: [p for p in m.paths() if not p.startswith("/v1/")]
    r = wait(lambda r: r["map"]); time.sleep(0.5); check("without a yes: the map, but nothing is asked", r["map"] and m.asked == [], (r, m.asked))
    time.sleep(7); u.post("online", on=1); u.until(lambda f: f["air"], path="forecast"); time.sleep(0.5); check("online, but the radar is closed: nothing is asked of it", not ours(), ours())
    r = wait(full()); p = ours(); times = [x["time"] for x in m.radar["radar"]["past"]]
    check("open: the last hour", r["frames"] == times[-7:] and r["all"] == 7 and r["error"] == "", r)
    check("the list, the newest, where there is none, then back in time", p[0] == "/public/weather-maps.json" and p[1].startswith(m.radar["radar"]["past"][-1]["path"]) and p[2].startswith("/v2/coverage/0/") and p[3].startswith(m.radar["radar"]["past"][-2]["path"]) and len(p) == 9, p)
    check("the same rounded position as for the forecast", p[1].endswith("/512/7/57.71/11.97/2/1_1.png") and p[2] == "/v2/coverage/0/512/7/57.71/11.97/0/0_0.png", p[1:3])
    check("the pictures come through as they are", all(u.picture(t, r["id"]) == (200, "image/png", m.pictures[q["path"] + "/512/7/57.71/11.97/2/1_1.png"]) for t, q in zip(r["frames"], m.radar["radar"]["past"][-7:])))
    check("no picture of another time or place", u.picture(5, r["id"])[0] == 404 and u.picture("map", r["id"] + 1)[0] == 404 and u.picture("x", r["id"])[0] == 404)
    check("the forecast's address still answers in JSON", u.get("state")["online"])

    def dots(r):
        s, _, b = u.picture("map", r["id"]); o, z = 8, b""
        while o < len(b):
            n = struct.unpack(">I", b[o:o + 4])[0]; assert struct.unpack(">I", b[o + 8 + n:o + 12 + n])[0] == zlib.crc32(b[o + 4:o + 8 + n]); z += b[o + 8:o + 8 + n] if b[o + 4:o + 8] == b"IDAT" else b""; o += 12 + n
        z = zlib.decompress(z); row = len(z) // 748; merc = lambda a: math.atanh(math.sin(math.radians(a))) / (2 * math.pi)
        def at(lat, lon):
            x = int(374 + ((lon - r["lon"] + 540) % 360 - 180) / 360 * 2 ** r["zoom"] * 748); y = int(374 - (merc(lat) - merc(r["lat"])) * 2 ** r["zoom"] * 748)
            return z[y * row + 1 + x // 4] >> (6 - 2 * (x & 3)) & 3
        return at
    at = dots(r); check("the map: land and sea where they are", [at(*p) for p in ((57.7, 12.6), (57.5, 11.0), (57.3, 10.3), (58.0, 11.2))] == [1, 0, 1, 0], [at(*p) for p in ((57.7, 12.6), (57.5, 11.0), (57.3, 10.3), (58.0, 11.2))])
    names = u.get("radar/names"); check("names on it, the largest first", names["id"] == r["id"] and names["names"][0][0] == "Göteborg" or names["names"][0][0] == "Gothenburg", names["names"][:3])
    n = len(ours()); w = wait(full(), 6); check("another zoom: other pictures, and the old ones are gone", w["id"] != r["id"] and ours()[n].endswith("/512/6/57.71/11.97/2/1_1.png") and u.picture(times[-1], r["id"])[0] == 404, ours()[n:])
    check("a zoom that RainViewer does not have is not asked for", look(8)["zoom"] == 6 and look(2)["zoom"] == 6); time.sleep(0.3)
    n = len(ours()); time.sleep(8); check("closed: nothing more", len(ours()) == n)
    m.missing = {m.radar["radar"]["past"][-3]["path"].split("/")[3]}; r = wait(full(6)); check("one picture is missing: the others are shown", r["all"] == 6 and times[-3] not in r["frames"], r); m.missing = set()
    m.radar["host"] = "https://evil.example"; m.status = 500; u.add("suva"); r = wait(lambda r: r["error"]); check("a failure is told", "500" in r["error"], r); m.status = 200; r = wait(full(), 7, 20); check("and passes", r["error"] == "" and len(r["frames"]) == 7, r)
    r = wait(full(), 6); at = dots(r); check("Fiji: land on both sides of the date line", [at(*p) for p in ((-17.8, 178.0), (-16.6, 179.4), (-16.9, -179.96), (-18.5, 179.9))] in ([1, 1, 1, 0], [1, 1, 3, 0]), [at(*p) for p in ((-17.8, 178.0), (-16.6, 179.4), (-16.9, -179.96), (-18.5, 179.9))])
    u.post("add/car"); look(); u.gps(57.7, 11.97); r = wait(lambda r: r["lat"] == 57.7); i = r["id"]; u.gps(57.75, 12.05); r = wait(lambda r: r["here"] != [57.7, 11.97]); check("the car moves in the picture", r["id"] == i and r["here"][0] > 57.74, r)
    u.gps(58.2, 12.05); r = wait(lambda r: r["id"] != i); check("and takes it along when it has gone some way", r["id"] != i and wait(lambda r: r["lat"])["lat"] == 58.2, r)
    check("neither the position nor a strange server in the log", not [w for w in ("57.7", "11.97", "58.2", "evil") if w in u.log()], u.log()[-900:]); check("the log says how long the map took", "the map was drawn in" in u.log()); u.end()


def permit():
    """the network permit, with the stand-in for the unit's framework that Homebrew is tested with"""
    ONCE = ["on 1 100", "connect https://localhost:443/ 1 0 0", "control 0", "control 1", "off"]
    m = Meteo(); u = Unit(m, permit=True)
    u.post("online", on=1); u.add("gothenburg"); time.sleep(1)
    check("without a screen nothing is tried", m.asked == [], m.asked)
    for mode in ("ok", "silent", "reject"):
        at, n = len(u.log()), len(m.asked)
        view = subprocess.Popen([os.path.join(os.path.dirname(SVC), "permit-test.exe"), mode, "9"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        time.sleep(0.5); u.post("refresh")
        u.until(lambda s: len(m.asked) > n, 8); time.sleep(3)
        u.post("refresh"); u.until(lambda s: len(m.asked) > n + 1, 5)
        calls = [l for l in view.communicate(timeout=30)[0].splitlines() if not l.startswith("#")]
        jobs = [calls[i:i + 5] for i in range(0, len(calls), 5)]
        check(mode + ": every job registers the host in Homebrew's order, and gives it back before the next", len(jobs) >= 2 and all(j == ONCE for j in jobs), calls)
        said = u.log()[at:]
        check(mode + ": the answer is known before it connects", ("permit: refused for localhost: the unit's network framework rejected the registration (7)" if mode == "reject" else "permit: granted for localhost") in said, said)
        check(mode + ": the forecast comes" + (" all the same, as the firewall rule may do" if mode == "reject" else ""), "/v1/forecast" in m.paths()[n:] and u.get("state")["error"] == "", (m.paths()[n:], u.get("state")["error"]))
    u.end()


def places():
    m = Meteo(); u = Unit(m); u.post("online", on=1)
    ids = []
    for t in ("gothenburg", "oslo", "sydney"):
        p = u.add(t); s = u.until(lambda s: not s["busy"]); ids.append(s["selected"])
        u.until(lambda f: f["data"] and f["id"] == ids[-1], path="forecast")
    check("three places, the last is selected", len(set(ids)) == 3 and [x["name"] for x in s["places"]] == ["Gothenburg", "Oslo", "Sydney"], s)
    check("south and east", m.asked[-1][1]["latitude"] == "-33.87" or m.asked[-2][1]["latitude"] == "-33.87", m.asked[-1][1])
    u.post("select", id=ids[0])
    check("a place seen before is there at once", u.get("forecast")["id"] == ids[0] and has(u.get("forecast")))
    u.add("oslo")
    check("the same place twice is one", len(u.get("state")["places"]) == 3 and u.get("state")["selected"] == ids[1])
    u.post("overview"); o = u.until(lambda o: o["data"], path="overview")
    check("overview: one request for all", o["ids"] == ids and len(o["data"]) == 3 and "," in m.asked[-1][1]["latitude"], o["ids"])
    u.post("remove", id=ids[1])
    s = u.get("state")
    check("removed: the first is selected, its files are gone", s["selected"] == ids[0] and len(s["places"]) == 2 and not [f for f in os.listdir(u.data) if f.endswith("-%d.txt" % ids[1])], (s, os.listdir(u.data)))
    for t in ("paris", "rome", "madrid", "berlin", "vienna", "prague"): u.add(t)
    r = u.post("add", name="X", sub="", lat=1000, lon=1000)
    check("room for eight", len(u.get("state")["places"]) == 8 and not r["ok"] and "8 places" in r["error"], r)
    for q in (dict(name="", sub="", lat=1, lon=1), dict(name="X", lat=95000, lon=1), dict(name="X", lat=1, lon=-190000), dict(name="X"), dict(name="X", lat="abc", lon=5)):
        check("not a place: %s" % q, not u.post("add", **q)["ok"])
    check("no such place", not u.post("select", id=999)["ok"] and not u.post("remove", id=999)["ok"])
    u.post("find", q="smögen"); r = u.until(lambda r: not r["busy"], path="found")
    check("search on the internet", r["results"] == [{"name": "Smögen", "sub": "Västra Götaland, Sweden", "lat": 58355, "lon": 11225}] and m.asked[-1][1]["name"] == "smögen", r)
    m.found = []; u.post("find", q="qqq"); r = u.until(lambda r: not r["busy"], path="found")
    check("nothing found is no error", r["results"] == [] and r["error"] == "", r)
    for k, v, ok in (("temp", "f", 1), ("temp", "k", 0), ("wind", "ms", 1), ("wind", "m", 0), ("clock", "12", 1), ("rain", "in", 1), ("x", "y", 0), ("temp", "", 0), ("temp", "auto c", 0), ("wind", "to", 0)):
        check("setting %s=%r %s" % (k, v, "taken" if ok else "refused"), u.post("set", key=k, value=v)["ok"] == bool(ok))
    names = [x["name"] for x in u.get("state")["places"]]
    u.kill(); u.start(); s = u.get("state")
    check("all kept over a restart", s["settings"] == {"temp": "f", "wind": "ms", "rain": "in", "clock": "12"} and [x["name"] for x in s["places"]] == names, s)
    u.end()


def errors():
    m = Meteo(); u = Unit(m); m.status = 500
    u.add("gothenburg"); u.post("online", on=1)
    s = u.until(lambda s: s["error"])
    check("a server error is told", "500" in s["error"], s["error"])
    m.status = 200; n = len(m.asked)
    s = u.until(lambda s: not s["error"], 9)
    check("and tried again by itself", s["error"] == "" and has(u.get("forecast")) and len(m.asked) > n)
    good = u.get("forecast")
    for what, set_ in (("cut off", lambda: setattr(m, "cut", True)), ("not JSON", lambda: setattr(m, "body", b"<html>Sign in to the hotel's network</html>")), ("empty", lambda: setattr(m, "body", b"")),
                       ("too large", lambda: setattr(m, "body", b"[" + b"1," * 200000 + b"1]")), ("too often", lambda: setattr(m, "status", 429))):
        m.cut, m.body, m.status = False, None, 200
        set_(); u.post("refresh")
        s = u.until(lambda s: s["error"])
        check("%s: told, the forecast from before stays" % what, s["error"] != "" and u.get("forecast")["data"] == good["data"], s["error"])
        m.cut, m.body, m.status = False, None, 200
        u.post("refresh"); u.until(lambda s: not s["error"])
        good = u.get("forecast")
    m.http.shutdown(); m.http.server_close()
    u.post("refresh"); s = u.until(lambda s: s["error"], 15)
    check("no connection: told, the forecast stays", "Cannot reach" in s["error"] and has(u.get("forecast")), s["error"])
    import socket
    for raw in (b"GET /api/../../x HTTP/1.1\r\n\r\n", b"POST /api/nothing HTTP/1.1\r\n\r\n", b"\0\1\2\r\n\r\n", b"GET /" + b"a" * 6000, b"GET /api/search?q=%ff%fe%zz HTTP/1.1\r\n\r\n", b""):
        with socket.create_connection(("127.0.0.1", u.port), 3) as c:
            c.sendall(raw); c.shutdown(socket.SHUT_WR)
            try: c.recv(4000)
            except OSError: pass
    check("odd requests do no harm", u.get("state")["places"][0]["name"] == "Gothenburg")
    u.end()


def car():
    m = Meteo(); u = Unit(m, link=True); u.post("online", on=1)
    check("the position is not asked for unless it is wanted", u.linked()["gps_want"] == 0)
    u.post("add/car"); s = u.until(lambda s: u.linked()["gps_want"])
    check("then it is", u.linked()["gps_want"] == 1 and s["gps"] == "waiting" and not s["places"][0]["known"], s)
    u.gps(0, 0); time.sleep(0.5)
    check("0, 0 is no position", not u.get("state")["places"][0]["known"] and m.asked == [])
    u.gps(57.7089, 11.9746); f = u.until(has, path="forecast")
    q = m.asked[0][1]
    check("a position gives a forecast there, to about a kilometre", has(f) and (q["latitude"], q["longitude"]) == ("57.71", "11.97"), q)
    t = u.linked()
    u.until(lambda s: u.linked()["text"]); t = u.linked()
    check("the tile has the weather", (t["text"], t["icon"]) == ("Gothenburg 14°", "partly-cloudy-day" if m.forecast["current"]["is_day"] else "partly-cloudy-night"), t)
    u.units(1, 1, 1); s = u.get("state"); check("the car's units are passed on", s["unit"] == {"temp": 1, "clock": 1, "speed": 1}, s["unit"])
    u.post("set", key="temp", value="c"); u.post("set", key="temp", value="auto"); u.until(lambda s: "57" in u.linked()["text"], 4)
    check("the tile follows them", u.linked()["text"] == "Gothenburg 57°", u.linked())
    n = m.paths().count("/v1/forecast"); u.gps(57.7189, 11.9846); time.sleep(0.6); u.get("state")
    check("a kilometre on: nothing new is fetched", m.paths().count("/v1/forecast") == n)
    u.gps(57.9, 12.5); u.until(lambda s: m.paths().count("/v1/forecast") > n)
    check("some 40 km on: fetched anew", m.paths().count("/v1/forecast") == n + 1 and u.get("state")["places"][0]["name"] != "Gothenburg", u.get("state")["places"])
    u.add("oslo"); u.until(lambda s: not u.linked()["gps_want"])
    check("another place selected: the position is no longer wanted", u.linked()["gps_want"] == 0)
    t = u.until(lambda s: "Oslo" in u.linked()["text"]); check("and the tile shows that one", "Oslo" in u.linked()["text"])
    u.post("add", name="Llanfairpwllgwyngyllgogerychwyrndrobwllllantysiliogogogoch-åäö-åäö", sub="Wales", lat=53220, lon=-4200); u.until(lambda s: "Llan" in u.linked()["text"])
    check("a long name fits the tile with its temperature", len(u.linked()["text"].encode()) <= 63 and u.linked()["text"].endswith("57°"), u.linked())
    u.end()


def disk():
    m = Meteo(); u = Unit(m, link=True); u.post("online", on=1); u.add("gothenburg"); u.until(has, path="forecast"); u.until(lambda s: not s["busy"])
    i = u.get("state")["selected"]; p = os.path.join(u.data, "forecast-%d.txt" % i)
    u.kill(); t = open(p, encoding="utf-8").read(); head = json.loads(t.split("\n", 1)[0])
    old = make_forecast(code=0, now=time.time() - 5 * 3600)
    open(p, "w", encoding="utf-8", newline="\n").write(json.dumps(dict(head, at=int(time.time()) - 5 * 3600)) + "\n" + json.dumps(old))
    n = len(m.asked); m.status = 503; u.start()
    f = u.get("forecast"); check("an old forecast is shown while a new one cannot be had", f["data"] == old and time.time() - f["at"] > 17000)
    hour = [round(x) for a, x in zip(old["hourly"]["time"], old["hourly"]["temperature_2m"]) if a <= time.time() < a + 3600][0]
    u.until(lambda s: u.linked()["text"]); check("the tile takes this hour out of it", u.linked()["text"] == "Gothenburg %d°" % hour, (u.linked()["text"], hour))
    u.until(lambda s: len(m.asked) > n); check("and a new one is asked for", len(m.asked) > n)
    m.status = 200; u.until(lambda s: time.time() - u.get("forecast")["at"] < 60); check("which comes", time.time() - u.get("forecast")["at"] < 60)
    for what, text in (("half a file", t[:len(t) // 2]), ("nothing", ""), ("rubbish", "\0\1\2" * 500)):
        u.kill(); open(p, "w", encoding="utf-8", newline="\n").write(text); u.start()
        f = u.until(has, path="forecast"); check("forecast file with %s: left out and fetched anew" % what, has(f))
    for what, text in (("half a file", '{"online":true,"pla'), ("nothing", ""), ("rubbish", "[1,2"), ("wrong types", '{"online":5,"places":[3,{"id":"x"},{"id":7,"lat":1,"lon":2,"name":"Here"}],"selected":"a","temp":7}')):
        u.kill(); open(os.path.join(u.data, "settings.json"), "w").write(text); u.start()
        s = u.get("state"); check("settings with %s: it starts" % what, s["places"] == ([] if what != "wrong types" else s["places"]) and s["settings"]["temp"] == "auto", s)
    u.end()


globals()[sys.argv[1]]()
finish()

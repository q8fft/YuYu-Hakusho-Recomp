"""routes.py - route files: their length header and the golden route list.

A route file may carry `#! frames: N` (its length); tools use it when no --frames is given.
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def route_file(name):
    """a route's input script by name: tests/routes, else the folder named in YYH_ROUTES (routes of your own)"""
    p = os.path.join(ROOT, "tests", "routes", name + ".txt")
    c = os.path.join(os.environ["YYH_ROUTES"], name + ".txt") if os.environ.get("YYH_ROUTES") else ""
    return c if not os.path.isfile(p) and c and os.path.isfile(c) else p


def route_frames(route, default):
    """frames from the route's `#! frames: N` header, else DEFAULT ('-' = no route = DEFAULT)."""
    if not route or route == "-" or not os.path.isfile(route):
        return default
    with open(route, encoding="utf-8") as f:
        for line in f:
            s = line.strip()
            if s.startswith("#! frames:"):
                return int(s.split(":", 1)[1])
            if s and not s.startswith("#"):
                break
    return default

#!/usr/bin/env python3
"""must_find.py COMMAND...: runs a check on a planted fault: 0 when the check finds it (exit 1), 77 when it lacks an instrument, 1 for anything
else (the fault passed, or the check broke off). For the controls of checks that say "found" with exit 1."""
import subprocess, sys
r = subprocess.run([sys.executable if sys.argv[1] == "python" else sys.argv[1], *sys.argv[2:]], capture_output=True, text=True, errors="replace")
print((r.stdout + r.stderr)[-2000:]); broke = "Traceback" in r.stderr
print("control: %s" % ("found" if r.returncode == 1 and not broke else "NOT found (exit %d)" % r.returncode))
sys.exit(0 if r.returncode == 1 and not broke else 77 if r.returncode == 77 else 1)

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Measure Explorer's GTK shell with synthetic sessions and an isolated compositor."""

import argparse
from collections import defaultdict
import json
import math
import os
from pathlib import Path
from queue import Empty, Queue
import subprocess
import tempfile
from threading import Thread
import time


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def pss_kib(pid):
    for line in Path(f"/proc/{pid}/smaps_rollup").read_text().splitlines():
        if line.startswith("Pss:"):
            return int(line.split()[1])
    raise RuntimeError("Missing PSS measurement")


def cpu_ticks(pid):
    stat = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
    return int(stat[11]) + int(stat[12])


def p95(samples):
    return round(sorted(samples)[math.ceil(len(samples) * 0.95) - 1], 3)


def collect(binary, count, root, env, idle):
    state = root / f"tabs-{count}"
    subprocess.run([binary, "--seed-fixture", str(count), state], check=True, env=env)
    stderr_path = root / f"tabs-{count}.log"
    with stderr_path.open("w") as stderr:
        process = subprocess.Popen(
            [binary, f"--state-dir={state}", "--benchmark"],
            stdout=subprocess.PIPE, stderr=stderr, text=True, env=env,
        )
        events = Queue()

        def read():
            for line in process.stdout:
                if line.startswith("EXPLORER_EVENT "):
                    events.put(json.loads(line.split(" ", 1)[1]))
            events.put(None)

        reader = Thread(target=read, daemon=True)
        reader.start()
        try:
            samples = defaultdict(list)
            geometry = {}
            while True:
                try:
                    event = events.get(timeout=20)
                except Empty as error:
                    raise RuntimeError("Explorer timed out before completing the shell trial") from error
                if event is None:
                    raise RuntimeError(f"Explorer exited during the shell trial ({process.poll()})")
                name = event["event"]
                if name == "geometry":
                    geometry = event
                elif name == "idle":
                    break
                else:
                    samples[name].append(event["ms"])
            time.sleep(1)
            start = time.monotonic()
            ticks = cpu_ticks(process.pid)
            time.sleep(idle)
            elapsed = time.monotonic() - start
            cpu_percent = (cpu_ticks(process.pid) - ticks) * 100 / (os.sysconf("SC_CLK_TCK") * elapsed)
            return {
                "synthetic_unloaded_tab_records": count,
                "viewport_flush": geometry["flush"],
                "initial_tree_rows": geometry["rows"],
                "initial_realized_rows": geometry["realized"],
                "startup_ms": samples["ready"][0],
                "activate_p95_ms": p95(samples["activate"]),
                "space_p95_ms": p95(samples["space"]),
                "search_model_p95_ms": p95(samples["search-model"]),
                "on_time_frame_percent": round(
                    100 * sum(ms <= 17.5 for ms in samples["frame"]) / len(samples["frame"]), 2
                ),
                "frame_samples": len(samples["frame"]),
                "idle_shell_pss_mib": round(pss_kib(process.pid) / 1024, 2),
                "idle_shell_cpu_percent_of_one_core": round(cpu_percent, 3),
                "idle_measurement_seconds": idle,
            }
        finally:
            stop(process)
            reader.join(timeout=2)
            if process.stdout is not None:
                process.stdout.close()
            errors = stderr_path.read_text().strip()
            if errors:
                print(errors, file=os.sys.stderr)


def run(args, root):
    env = dict(os.environ)
    env.update(GTK_A11Y="none", GDK_BACKEND="wayland", G_DEBUG="fatal-warnings")
    compositor = None
    if not args.display:
        runtime = root / "runtime"
        runtime.mkdir(mode=0o700)
        env.update(XDG_RUNTIME_DIR=str(runtime), WAYLAND_DISPLAY="explorer",
                   GSK_RENDERER="cairo")
        log = root / "weston.log"
        help_text = subprocess.run(["weston", "--help"], capture_output=True, text=True, check=True)
        renderer = "--renderer=pixman" if "--renderer" in help_text.stdout else "--use-pixman"
        compositor = subprocess.Popen([
            "weston", "--backend=headless-backend.so", renderer, "--socket=explorer",
            "--width=1440", "--height=900", "--no-config", "--idle-time=0", f"--log={log}",
        ], env=env)
        for _ in range(150):
            if (runtime / "explorer").is_socket():
                break
            if compositor.poll() is not None:
                raise RuntimeError(log.read_text())
            time.sleep(0.05)
        else:
            stop(compositor)
            raise RuntimeError("Weston did not create its Wayland socket")
    try:
        trials = [
            collect(args.browser.resolve(), count, root, env, args.idle_seconds)
            for count in (1000, 10000)
        ]
    finally:
        if compositor is not None:
            stop(compositor)
    result = {
        "environment": "Current Wayland session" if args.display else "Headless Weston with Cairo",
        "workload": "GTK fixture shell, no Chromium renderer",
        "trials": trials,
        "pss_growth_mib": round(trials[1]["idle_shell_pss_mib"] - trials[0]["idle_shell_pss_mib"], 2),
    }
    print(json.dumps(result, indent=2))
    if not all(trial["viewport_flush"] and trial["initial_realized_rows"] < trial["initial_tree_rows"]
               for trial in trials):
        raise SystemExit("Shell geometry or row virtualization check failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--browser", type=Path, default=Path("build/explorer"))
    parser.add_argument("--idle-seconds", default=60, type=int)
    parser.add_argument("--display", action="store_true", help="Use the current Wayland display")
    args = parser.parse_args()
    if args.idle_seconds < 1:
        parser.error("--idle-seconds must be positive")
    with tempfile.TemporaryDirectory(prefix="explorer-bench-") as temporary:
        run(args, Path(temporary))


if __name__ == "__main__":
    main()

"""Audit a complete DataLabAcceptance desktop journal. No external dependencies."""
import argparse
from datetime import datetime
import json
from pathlib import Path
from statistics import median


STAGES = ("generate", "import", "check_import", "analyze", "save",
          "reload", "check_reload", "desktop", "export_pdf")


def summarize(journal, hours, rows, exit_code):
    if exit_code != 0:
        raise ValueError(f"Acceptance process exited with {exit_code}")
    with journal.open(encoding="utf-8-sig") as stream:
        events = [json.loads(line) for line in stream if line.strip()]
    if len(events) < 3 or events[0]["event"] != "run" or events[-1]["event"] != "completed":
        raise ValueError("Incomplete journal or missing completed event")
    start, end = events[0], events[-1]
    if (start["mode"] != "synthetic" or not start["desktop"]
            or start["rows"] != rows or start["hours"] != hours):
        raise ValueError("Incorrect workload, duration or row count")
    elapsed = [item["elapsed_ms"] for item in events]
    if elapsed != sorted(elapsed):
        raise ValueError("Elapsed times are out of order")
    cycles = end["cycles"]
    if cycles < 1 or (hours and cycles < 2) or end["workload_ms"] < hours*3_600_000:
        raise ValueError("Insufficient active duration or cycle count")
    if not hours and cycles != start["requested_cycles"]:
        raise ValueError("Incorrect cycle count")
    order = [(stage, event) for stage in STAGES for event in ("start", "finish")]
    block = len(order) + 1
    if len(events) != cycles*block + 2:
        raise ValueError("Missing, unexpected or duplicated journal events")
    samples = []
    for i in range(cycles):
        cycle = events[1 + i*block : 1 + (i+1)*block]
        if (any(item["cycle"] != i+1 for item in cycle)
                or [(item["stage"], item["event"]) for item in cycle[:-1]] != order
                or cycle[-1]["event"] != "cycle_complete" or cycle[-1]["rows"] != rows):
            raise ValueError(f"Unexpected event or stage in cycle {i+1}")
        samples.append(cycle[-1])
    first = datetime.fromisoformat(start["utc"].replace("Z", "+00:00"))
    last = datetime.fromisoformat(end["utc"].replace("Z", "+00:00"))
    if (last-first).total_seconds() < hours*3600:
        raise ValueError("Journal UTC span shorter than requested")
    window = max(1, cycles//5)
    memory = [event["private_bytes"]/(1024**2) for event in samples]
    handles = [event["handles"] for event in samples]
    return {
        "binary_sha256": start["binary_sha256"], "first": start["utc"], "last": end["utc"],
        "workload_seconds": end["workload_ms"]/1000, "rows": rows, "cycles": cycles,
        "verified_stages": cycles*len(STAGES), "window": window,
        "private_mib_first_median": round(median(memory[:window]), 2),
        "private_mib_last_median": round(median(memory[-window:]), 2),
        "private_mib_highest_cycle": round(max(memory), 2),
        "private_mib_after_teardown": round(end["private_bytes"]/(1024**2), 2),
        "peak_working_set_mib": round(end["process_peak_bytes"]/(1024**2), 2),
        "cycle_handle_range": [min(handles), max(handles)], "exit_code": exit_code,
        "longest_cycle_gap_s": max((b["elapsed_ms"]-a["elapsed_ms"] for a, b in
                                    zip(samples, samples[1:])), default=0)/1000,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("journal", type=Path)
    parser.add_argument("--hours", type=int, choices=(0, 8, 24, 72), required=True)
    parser.add_argument("--rows", type=int, required=True)
    parser.add_argument("--exit-code", type=int, required=True)
    print(json.dumps(summarize(**vars(parser.parse_args())), indent=2))

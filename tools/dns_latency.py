"""Measure idle and steady-state DNS response times, including failures (stdlib only)."""

import argparse
import ipaddress
import json
import math
import secrets
import socket
import struct
import time


def query(name, qid):
    labels = name.rstrip(".").split(".")
    wire = b""
    for label in labels:
        chunk = label.encode("ascii")
        if not 1 <= len(chunk) <= 63:
            raise ValueError("invalid DNS label")
        wire += bytes([len(chunk)]) + chunk
    if len(wire) >= 255:
        raise ValueError("DNS name too long")
    return struct.pack("!6H", qid, 0x0100, 1, 0, 0, 0) + wire + b"\0\0\1\0\1"


def classify(packet, reply, expected_rcode):
    if len(reply) < len(packet):
        return "invalid"
    qid, flags, questions, *_ = struct.unpack_from("!6H", reply)
    if (
        qid != struct.unpack_from("!H", packet)[0]
        or flags & 0xFA00 != 0x8000  # QR set, standard opcode, not truncated
        or questions != 1
        or reply[12 : len(packet)] != packet[12:]
    ):
        return "invalid"
    if flags & 15 != expected_rcode:
        return "unexpected_rcode"
    return "ok"


def percentile(values, percent):
    if not values:
        return None
    ordered = sorted(values)
    return round(ordered[max(0, math.ceil(percent * len(ordered) / 100) - 1)], 3)


def measure(ip, port, name, count, interval, timeout, expected_rcode):
    outcomes = dict(ok=0, timeout=0, invalid=0, unexpected_rcode=0, socket_error=0)
    timings = []
    for i in range(count):
        if i:
            time.sleep(
                interval
            )  # deliberate quiet period, not an overlapping load test
        packet = query(name, secrets.randbits(16))
        try:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                sock.settimeout(timeout)
                sock.connect(
                    (ip, port)
                )  # accepts replies only from the selected server
                start = time.perf_counter_ns()
                sock.send(packet)
                reply = sock.recv(4096)
                elapsed = (time.perf_counter_ns() - start) / 1e6
            result = classify(packet, reply, expected_rcode)
            if result == "ok":
                timings.append(elapsed)
        except socket.timeout:
            result = "timeout"
        except OSError:
            result = "socket_error"
        outcomes[result] += 1
    return {
        "server": ip,
        "name": name,
        "samples": count,
        "interval_s": interval,
        "timeout_s": timeout,
        "expected_rcode": expected_rcode,
        "outcomes": outcomes,
        "success_pct": round(outcomes["ok"] * 100 / count, 3),
        "successful_latency_ms": {
            f"p{p}": percentile(timings, p) for p in (50, 95, 99, 100)
        },
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ip", type=lambda s: str(ipaddress.IPv4Address(s)))
    parser.add_argument("name", help="Known local, blocked, or cacheable A-record name")
    parser.add_argument("--samples", type=int, default=300)
    parser.add_argument(
        "--interval", type=float, default=1.0, help="Quiet seconds between queries"
    )
    parser.add_argument("--timeout", type=float, default=3.0)
    parser.add_argument("--expected-rcode", type=int, default=0)
    args = parser.parse_args()
    if (
        args.samples < 1
        or not math.isfinite(args.interval)
        or args.interval < 0
        or not math.isfinite(args.timeout)
        or args.timeout <= 0
        or not 0 <= args.expected_rcode <= 15
    ):
        parser.error("invalid measurement parameters")
    try:
        query(args.name, 0)
    except (ValueError, UnicodeError) as e:
        parser.error(str(e))
    report = measure(
        args.ip,
        53,
        args.name,
        args.samples,
        args.interval,
        args.timeout,
        args.expected_rcode,
    )
    print(json.dumps(report, indent=2))
    return 0 if report["outcomes"]["ok"] == args.samples else 1


if __name__ == "__main__":
    raise SystemExit(main())

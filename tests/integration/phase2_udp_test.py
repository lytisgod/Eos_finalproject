"""Run the C++ Phase 2 tools on loopback and check their packet accounting."""

import select
import socket
import struct
import subprocess
import sys


def fields(line):
    return dict(field.split("=", 1) for field in line.split()[1:])


def check_summary(output, label, **expected):
    line = next(line for line in output.splitlines() if line.startswith(label + " "))
    actual = fields(line)
    for key, value in expected.items():
        if int(actual[key]) != value:
            raise AssertionError(f"expected {key}={value}, got {line}")


def run_receiver(receiver, feed):
    process = subprocess.Popen(
        [receiver, "127.0.0.1", "0", "127.0.0.1", "--idle-ms", "1000", "--verbose"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    try:
        if not select.select([process.stdout], [], [], 3)[0]:
            raise AssertionError("receiver never announced its port")
        ready_line = process.stdout.readline()
        if not ready_line.startswith("listening "):
            raise AssertionError(f"receiver failed to bind: {process.stderr.read()}")
        feed(int(fields(ready_line)["port"]))
        output, error = process.communicate(timeout=5)
        if process.returncode:
            raise AssertionError(f"receiver exited {process.returncode}: {error}\n{output}")
        return output, error
    finally:
        if process.poll() is None:
            process.kill()
        process.communicate()


def sender_run(receiver, sender):
    def feed(port):
        result = subprocess.run(
            [sender, "127.0.0.1", "127.0.0.1", str(port), "--rate", "120", "--count", "12"],
            check=True, capture_output=True, text=True, timeout=3,
        )
        check_summary(result.stdout, "sender_summary", sent=12, send_errors=0, last_seq=12)

    output, _ = run_receiver(receiver, feed)
    check_summary(
        output, "receiver_summary", datagrams=12, unique=12, duplicates=0, reordered=0,
        highest_seq=12, missing_through_highest=0, receive_errors=0, gap_samples=11,
    )


def wire_snapshot(seq, *, kind=3, session=0, payload_length=6):
    return struct.pack("!HBBHHQQQQBBHH", 0x4450, 1, kind, payload_length, 0,
                       session, seq, 0, 0, 1, 0, 123, 456)


def receiver_run(receiver):
    def feed(port):
        target = ("127.0.0.1", port)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
            peer.bind(("127.0.0.1", 0))
            for payload in (
                wire_snapshot(2), wire_snapshot(1), wire_snapshot(2), wire_snapshot(4),
                wire_snapshot(5, kind=4), wire_snapshot(5, payload_length=5),
                wire_snapshot(5)[:-1], b"x" * 257, wire_snapshot(5, session=1),
                wire_snapshot(1028), wire_snapshot(4),
            ):
                peer.sendto(payload, target)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as other:
            other.bind(("127.0.0.2", 0))
            other.sendto(wire_snapshot(1029), target)

    output, error = run_receiver(receiver, feed)
    check_summary(
        output, "receiver_summary", datagrams=12, unique=4, duplicates=1, reordered=1,
        too_old=1, highest_seq=1028, missing_through_highest=1024,
        malformed=3, truncated=1, foreign=1, wrong_session=1, receive_errors=0,
    )
    if "reason=type" not in error or "reason=length" not in error:
        raise AssertionError(f"expected type and length diagnostics, got: {error}")


if __name__ == "__main__":
    receiver_path, sender_path = sys.argv[1:]
    sender_run(receiver_path, sender_path)
    receiver_run(receiver_path)

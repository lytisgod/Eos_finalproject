"""Run a real Host quiz and answer from a separate loopback endpoint."""

from contextlib import ExitStack
from pathlib import Path
import re
import socket
import struct
import sys
import tempfile
import time

from phase5_test import start, stop, wait_log, wire


def answer(session, event_id, round_id, question, choice):
    return struct.pack("!HBBHHQQQQBQQB", 0x4450, 1, 4, 18, 0, session, 0, event_id, 0,
                       2, round_id, question, choice)


def check(host):
    with tempfile.TemporaryDirectory() as directory, ExitStack() as stack:
        process, log = start(stack, Path(directory), "host",
                             [host, "--listen", "127.0.0.1", "127.0.0.2", "0",
                              "--auto-start", "--fps", "30", "--seconds", "25"])
        port = int(wait_log(log, r"network_listening port=(\d+)", 4)[1])
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
            peer.bind(("127.0.0.2", 0))
            peer.connect(("127.0.0.1", port))
            peer.settimeout(0.8)
            peer.send(wire(1, 0, 0, struct.pack("!Q", 87)))
            session = struct.unpack_from("!Q", peer.recv(256), 8)[0]
            deadline = time.monotonic() + 22
            sequence = 0
            while time.monotonic() < deadline:
                sequence += 1
                peer.send(wire(6, session, sequence))
                reply = peer.recv(256)
                round_id, question = struct.unpack_from("!QQ", reply, 40)
                peer.send(wire(3, session, sequence, struct.pack("!BBHH", 0, 0, 1000, 2000)))
                if round_id and question:
                    break
                time.sleep(0.08)
            else:
                raise AssertionError("the first question was never advertised")
            start_tick = wait_log(log, rf"quiz_started id={question} bank_index=1 elapsed=20 tick=(\d+)", 1)[1]
            time.sleep(0.55)
            peer.send(answer(session, 1, round_id, question + 1, 2))
            peer.send(answer(session, 2, round_id, question, 2))
            peer.send(answer(session, 3, round_id, question, 1))
            wait_log(log, rf"quiz_answer id={question} player=2 choice=2 correct=2 tick={start_tick}\b", 1)
        stop(process)
        if len(re.findall(r"^quiz_answer ", log.read_text(), re.MULTILINE)) != 1:
            raise AssertionError("the Host accepted more than one answer")


def check_time_limit(host):
    with tempfile.TemporaryDirectory() as directory, ExitStack() as stack:
        process, log = start(stack, Path(directory), "host",
                             [host, "--listen", "127.0.0.1", "127.0.0.2", "0",
                              "--auto-start", "--fps", "30", "--seconds", "104"])
        port = int(wait_log(log, r"network_listening port=(\d+)", 4)[1])
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
            peer.bind(("127.0.0.2", 0))
            peer.connect(("127.0.0.1", port))
            peer.settimeout(0.8)
            peer.send(wire(1, 0, 0, struct.pack("!Q", 87)))
            session = struct.unpack_from("!Q", peer.recv(256), 8)[0]
            start_time = time.monotonic()
            sequence = 0
            while "match_time_limit=100" not in log.read_text() and time.monotonic() < start_time + 102:
                sequence += 1
                peer.send(wire(6, session, sequence))
                peer.recv(256)
                peer.send(wire(3, session, sequence, struct.pack("!BBHH", 0, 0, 32768, 32768)))
                time.sleep(0.15)
            elapsed = time.monotonic() - start_time
        opened = wait_log(log, r"quiz_started id=\d+ bank_index=1 elapsed=20 tick=(\d+)", 1)[1]
        wait_log(log, rf"round_result=DRAW ticks={opened} p1_hp=100 p2_hp=100\b", 1)
        wait_log(log, r"match_time_limit=100", 1)
        if not 99 < elapsed < 102 or log.read_text().count("quiz_started ") != 1:
            raise AssertionError("the unanswered question must stay paused until the wall-clock limit")
        stop(process)
        print(f"time_limit=PASS elapsed={elapsed:.2f}s frozen_tick={opened}")


if __name__ == "__main__":
    if sys.argv[2:] == ["--time-limit"]:
        check_time_limit(sys.argv[1])
    else:
        check(sys.argv[1])

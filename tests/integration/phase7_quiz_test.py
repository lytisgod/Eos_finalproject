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
            peer.send(answer(session, 1, round_id, question, 2))
            time.sleep(1.0)
            peer.send(wire(6, session, sequence + 1))
            peer.recv(256)
            time.sleep(1.1)
            peer.send(answer(session, 2, round_id, question + 1, 2))
            peer.send(answer(session, 3, round_id, question, 1))
            peer.send(answer(session, 4, round_id, question, 1))
            wait_log(log, rf"quiz_answer id={question} player=2 choice=1 correct=2 tick={start_tick}"
                          r" p1_hp=9 p2_hp=8\b", 1)
        stop(process)
        if len(re.findall(r"^quiz_answer ", log.read_text(), re.MULTILINE)) != 1:
            raise AssertionError("the Host accepted more than one answer")


def check_time_limit(host):
    with tempfile.TemporaryDirectory() as directory, ExitStack() as stack:
        process, log = start(stack, Path(directory), "host",
                             [host, "--listen", "127.0.0.1", "127.0.0.2", "0",
                              "--auto-start", "--fps", "30", "--seconds", "116"])
        port = int(wait_log(log, r"network_listening port=(\d+)", 4)[1])
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
            peer.bind(("127.0.0.2", 0))
            peer.connect(("127.0.0.1", port))
            peer.settimeout(0.8)
            peer.send(wire(1, 0, 0, struct.pack("!Q", 87)))
            session = struct.unpack_from("!Q", peer.recv(256), 8)[0]
            start_time = time.monotonic()
            sequence = 0
            answered = set()
            opened_at = {}
            correct_choices = (2, 1, 3, 2)
            while "match_time_limit=100" not in log.read_text() and time.monotonic() < start_time + 115:
                sequence += 1
                peer.send(wire(6, session, sequence))
                round_id, question = struct.unpack_from("!QQ", peer.recv(256), 40)
                peer.send(wire(3, session, sequence, struct.pack("!BBHH", 0, 0, 32768, 32768)))
                if question and question not in answered:
                    now = time.monotonic()
                    opened_at.setdefault(question, now)
                    if now - opened_at[question] >= 2.1:
                        event_id = len(answered) + 1
                        peer.send(answer(session, event_id, round_id, question, correct_choices[event_id - 1]))
                        answered.add(question)
                time.sleep(0.08)
            elapsed = time.monotonic() - start_time
        wait_log(log, r"round_result=DRAW ticks=\d+ p1_hp=9 p2_hp=9\b", 1)
        wait_log(log, r"match_time_limit=100", 1)
        history = log.read_text()
        openings = re.findall(r"quiz_started id=(\d+) bank_index=\d+ elapsed=(\d+) tick=(\d+)", history)
        answers = re.findall(r"quiz_answer id=(\d+) player=2 choice=\d+ correct=\d+ tick=(\d+)", history)
        if [active for _, active, _ in openings] != ["20", "40", "60", "80"]:
            raise AssertionError("questions must open every twenty seconds of gameplay")
        if answers != [(question, tick) for question, _, tick in openings]:
            raise AssertionError("the game tick advanced during a question")
        if not 108.4 < elapsed < 115:
            raise AssertionError("the 100-second limit must exclude the four pauses")
        stop(process)
        print(f"time_limit=PASS elapsed={elapsed:.2f}s questions={len(openings)}")


if __name__ == "__main__":
    if sys.argv[2:] == ["--time-limit"]:
        check_time_limit(sys.argv[1])
    else:
        check(sys.argv[1])

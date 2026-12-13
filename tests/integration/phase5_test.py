"""Check the real Host and Client processes through UDP loopback."""

from contextlib import ExitStack
from pathlib import Path
import re
import socket
import struct
import subprocess
import sys
import tempfile
import time


def wait_log(path, pattern, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        match = re.search(pattern, path.read_text())
        if match:
            return match
        time.sleep(0.02)
    raise AssertionError(f"expected {pattern!r} in {path.name}:\n{path.read_text()}")


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()


def start(stack, directory, name, command):
    path = directory / name
    with path.open("w") as log:
        process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
    stack.callback(stop, process)
    return process, path


def check(host, client):
    with tempfile.TemporaryDirectory() as temporary, ExitStack() as stack:
        directory = Path(temporary)
        host_process, host_log = start(
            stack, directory, "host",
            [host, "--listen", "127.0.0.1", "127.0.0.2", "0", "--fps", "30", "--auto-start", "--seconds", "8"],
        )
        port = wait_log(host_log, r"network_listening port=(\d+)", 4)[1]
        client_command = [client, "127.0.0.2", "127.0.0.1", port, "--scripted"]
        first, first_log = start(stack, directory, "first-client", client_command)
        first_id = wait_log(first_log, r"client_session=connected id=(\d+)", 2)[1]
        wait_log(host_log, r"remote_input=active buttons=18", 2)
        stop(first)
        wait_log(host_log, r"remote_input=active buttons=18[\s\S]*remote_input=stale buttons=0", 1.5)
        wait_log(host_log, rf"remote_session=expired id={first_id}\b", 3)

        second, second_log = start(stack, directory, "second-client", client_command)
        second_id = wait_log(second_log, r"client_session=connected id=(\d+)", 2)[1]
        if first_id == second_id:
            raise AssertionError("Client restart reused the expired Session ID")
        if host_process.wait(timeout=8) != 0:
            raise AssertionError(f"Host did not exit cleanly:\n{host_log.read_text()}")
        result = wait_log(host_log, r"remote_player x=([\d.]+) y=[\d.]+ hp=100 p1_hp=(\d+)\b", 1)
        if not float(result[1]) < 720:
            raise AssertionError("remote input did not move P2 from its spawn")
        if int(result[2]) not in (70, 80):
            raise AssertionError("remote shots did not deal 10 HP at the expected cadence")
        wait_log(host_log, r"remote_summary connections=2\b", 1)
        wait_log(second_log, rf"client_session=expired id={second_id}\b", 3)
        stop(second)


def wire(kind, session, seq, payload=b""):
    return struct.pack("!HBBHHQQQQ", 0x4450, 1, kind, len(payload), 0, session, seq, 0, 0) + payload


def check_sequence(host):
    with tempfile.TemporaryDirectory() as temporary, ExitStack() as stack:
        process, log = start(stack, Path(temporary), "host",
                             [host, "--listen", "127.0.0.1", "127.0.0.1", "0", "--seconds", "4"])
        port = int(wait_log(log, r"network_listening port=(\d+)", 4)[1])
        endpoint = ("127.0.0.1", port)
        nonce = 82
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer, \
                socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as wrong_port:
            peer.settimeout(1)
            peer.sendto(wire(1, 0, 0, struct.pack("!Q", nonce)), endpoint)
            welcome = peer.recv(256)
            session = struct.unpack_from("!Q", welcome, 8)[0]
            if len(welcome) != 48 or welcome[3] != 2 or struct.unpack_from("!Q", welcome, 40)[0] != nonce:
                raise AssertionError("incorrect WELCOME format")
            peer.sendto(wire(1, 0, 0, struct.pack("!Q", nonce)), endpoint)
            if struct.unpack_from("!Q", peer.recv(256), 8)[0] != session:
                raise AssertionError("a repeated HELLO changed the outstanding Session ID")
            input_payload = struct.pack("!BBHH", 1, 0, 1000, 2000)
            peer.sendto(wire(3, 0, 1, input_payload), endpoint)
            peer.sendto(wire(6, session, 1), endpoint)
            reply = peer.recv(256)
            if len(reply) != 57 or reply[3] != 7 or struct.unpack_from("!QQ", reply, 8) != (session, 1):
                raise AssertionError("incorrect HEARTBEAT_REPLY format")
            peer.sendto(wire(3, session, 5, input_payload), endpoint)
            wait_log(log, r"remote_input=active buttons=1", 1)
            peer.sendto(wire(3, session, 4, input_payload), endpoint)
            peer.sendto(wire(3, session, 5, input_payload), endpoint)
            wrong_port.sendto(wire(3, session, 6, input_payload), endpoint)
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as wrong_address:
                wrong_address.bind(("127.0.0.2", 0))
                wrong_address.sendto(wire(3, session, 6, input_payload), endpoint)
            wait_log(log, r"remote_input=active buttons=1[\s\S]*remote_input=stale buttons=0", 1)
        stop(process)
        wait_log(log, r"remote_summary connections=1 snapshots=1 stale_packets=2 rejected=3\b", 1)


if __name__ == "__main__":
    check(*sys.argv[1:])
    check_sequence(sys.argv[1])

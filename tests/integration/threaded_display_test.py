"""Check that a slow display skips snapshots without slowing the game loop."""

import re
import subprocess
import sys


def check(server):
    result = subprocess.run(
        [server, "--demo", "--seconds", "2", "--display-work-ms", "50"],
        check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=10,
    )
    output = result.stdout
    game = re.search(r"^game_updates=(\d+) game_ticks=(\d+) overwritten_packets=(\d+)$", output, re.MULTILINE)
    display = re.search(r"^display_frames=(\d+) last_tick_id=(\d+)$", output, re.MULTILINE)
    if game is None or display is None:
        raise AssertionError(output)
    updates, ticks, overwritten = map(int, game.groups())
    frames, last_tick_id = map(int, display.groups())
    if ticks < 100 or not 1 < frames < updates or overwritten != updates - frames or last_tick_id != updates:
        raise AssertionError(output)
    print(output, end="")


if __name__ == "__main__":
    check(sys.argv[1])

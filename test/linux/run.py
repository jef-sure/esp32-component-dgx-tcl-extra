#!/usr/bin/env python3
"""Runs the program of test/linux with pseudo-terminals in place of wires: run.py build/dgx_tcl_extra_linux.elf"""
import os
import select
import subprocess
import sys
import threading
import tty
from concurrent.futures import ThreadPoolExecutor

LIMIT = 60


class Ports:
    """Two serial ports; what comes out of a port goes into the port `to` names, None: nobody reads it."""

    def __init__(self, to):
        self.pairs = [os.openpty() for _ in to]
        for _, end in self.pairs:
            tty.setraw(end)
        self.to, self.end = to, threading.Event()
        self.thread = threading.Thread(target=self.wires, daemon=True)
        self.thread.start()

    def names(self):
        return {f"DGX_UART{i + 1}": os.ttyname(end) for i, (_, end) in enumerate(self.pairs)}

    def wires(self):
        read = {self.pairs[i][0]: self.pairs[to][0] for i, to in enumerate(self.to) if to is not None}
        while not self.end.is_set():
            for line in select.select(list(read), [], [], 0.05)[0]:
                os.write(read[line], os.read(line, 4096))

    def close(self):
        self.end.set()
        self.thread.join()
        for line, end in self.pairs:
            os.close(line)
            os.close(end)


def run(program, test, last, **variables):
    environment = {k: v for k, v in os.environ.items() if not k.startswith("DGX_UART")}
    environment |= {"TEST": test, "SDL_VIDEODRIVER": "dummy", **variables}
    try:
        done = subprocess.run([program], env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=LIMIT)
        text, code = done.stdout.decode(errors="replace"), done.returncode
    except subprocess.TimeoutExpired as late:
        text, code = (late.stdout or b"").decode(errors="replace"), "no end"
    good = code == 0 and last in text
    return good, f"{'PASS' if good else 'FAIL'} {test}" + ("" if good else f" ({code})\n{text}")


def cut_wire(program):
    """The other end of UART 1 echoes a byte and closes; that of UART 2 is never read."""
    ends = [os.openpty(), os.openpty()]
    for _, end in ends:
        tty.setraw(end)
    names = {f"DGX_UART{i + 1}": os.ttyname(end) for i, (_, end) in enumerate(ends)}

    def play():
        line, end = ends[0]
        if select.select([line], [], [], LIMIT)[0]:
            os.write(line, os.read(line, 1))
            threading.Event().wait(0.15)
        os.close(end)
        os.close(line)

    player = threading.Thread(target=play)
    player.start()
    result = run(program, "cut_wire", "CUT WIRE DONE", **names)
    player.join()
    for end in ends[1]:
        os.close(end)
    return result


def wired(program, test, last, to):
    ports = Ports(to)
    try:
        return run(program, test, last, **ports.names())
    finally:
        ports.close()


def main():
    program = os.path.abspath(sys.argv[1])
    tests = [
        lambda: run(program, "unconnected", "Modbus RTU validation, timeout, broadcast, destroy and reopen checks passed"),
        lambda: run(program, "storage", "NVS persistence prepared for next boot"),
        lambda: wired(program, "uart_loopback", "ALL UART LOOPBACK TESTS PASSED", [0]),
        lambda: wired(program, "pair", "PAIR DONE", [1, 0]),
        lambda: run(program, "port_errors", "PORT ERRORS DONE", DGX_UART1="/dev/no-such-port", DGX_UART2=os.path.abspath(__file__)),
        lambda: cut_wire(program),
    ]
    good = True
    with ThreadPoolExecutor(3) as pool:
        for passed, text in pool.map(lambda test: test(), tests):
            print(text, flush=True)
            good = good and passed
    sys.exit(0 if good else 1)


if __name__ == "__main__":
    main()

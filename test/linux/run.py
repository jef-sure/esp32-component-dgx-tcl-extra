#!/usr/bin/env python3
"""Runs the program of test/linux with pseudo-terminals in place of wires, and as a client over the network: run.py build/dgx_tcl_extra_linux.elf"""
import http.client
import http.server
import os
import select
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
import tty
import wave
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


def run(program, test, last, never=None, **variables):
    environment = {k: v for k, v in os.environ.items() if not k.startswith("DGX_UART")}
    environment |= {"TEST": test, "SDL_VIDEODRIVER": "dummy",
                    "DGX_ROMFS_DIR": os.path.join(os.path.dirname(program), "dgx_romfs"), **variables}
    try:
        done = subprocess.run([program], env=environment, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=LIMIT)
        text, code = done.stdout.decode(errors="replace"), done.returncode
    except subprocess.TimeoutExpired as late:
        text, code = (late.stdout or b"").decode(errors="replace"), "no end"
    good = code == 0 and last in text and (never is None or never not in text)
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


def in_the_air(program):
    """Two programs with one script hear each other by ESP-NOW."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as free:
        free.bind(("", 0))
        port = str(free.getsockname()[1])
    with ThreadPoolExecutor(2) as pool:
        both = list(pool.map(lambda _: run(program, "esp_now_pair", "ESP-NOW pair checks passed", DGX_ESP_NOW=port), range(2)))
    return all(good for good, _ in both), "\n".join(text for _, text in both)


def wired(program, test, last, to):
    ports = Ports(to)
    try:
        return run(program, test, last, **ports.names())
    finally:
        ports.close()


class Secure(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", "6")
        self.end_headers()
        self.wfile.write(b"secure")

    def log_message(self, *_):
        pass


def ask(method, path, body=None):
    connection = http.client.HTTPConnection("127.0.0.1", 8090, timeout=20)
    try:
        connection.request(method, path, body)
        answer = connection.getresponse()
        return answer.status, answer.read()
    finally:
        connection.close()


def big(slowly):
    """Asks for a body the buffers of the system do not hold: reads it with pauses, or leaves it."""
    with socket.socket() as client:
        client.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 65536)
        client.settimeout(20)
        client.connect(("127.0.0.1", 8090))
        client.sendall(b"GET /big HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n")
        if not slowly:
            client.recv(100)
            client.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            return None
        text, pauses = b"", 4
        while len(text.partition(b"\r\n\r\n")[2]) < 4000000 and (part := client.recv(65536)):
            text += part
            if pauses:
                time.sleep(0.4)
                pauses -= 1
        return text.partition(b"\r\n\r\n")[2]


def visit():
    for _ in range(100):
        try:
            socket.create_connection(("127.0.0.1", 8090)).close()
            break
        except ConnectionRefusedError:
            time.sleep(0.1)
    if big(slowly=True) != b"0123456789" * 400000:
        return "a slow client has not got the whole body"
    for _ in range(5):
        big(slowly=False)
    with tempfile.TemporaryDirectory() as directory:
        certificates = []
        for name in "server", "other":
            files = [os.path.join(directory, name + end) for end in (".key", ".pem")]
            subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes",
                            "-days", "2", "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
                            "-keyout", files[0], "-out", files[1]], check=True, stderr=subprocess.DEVNULL)
            certificates.append(files)
        # the HTTP client of ESP-IDF tries only the first address of a name, which may be ::1
        family, _, _, _, address = socket.getaddrinfo("localhost", 0, type=socket.SOCK_STREAM)[0]
        server = type("Server", (http.server.ThreadingHTTPServer,), {"address_family": family})(address[:2], Secure)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificates[0][1], certificates[0][0])
        server.socket = context.wrap_socket(server.socket, server_side=True)
        server.handle_error = lambda *_: None
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            for files, good in zip(certificates, ((200, b"secure"), None)):
                with open(files[1], "rb") as file:
                    answer = ask("POST", f"/fetch?{server.server_port}", file.read())
                if good and answer != good or not good and answer[0] != 502:
                    return f"HTTPS with the certificate {os.path.basename(files[1])}: {answer}"
        finally:
            server.shutdown()
            server.server_close()
    return None


def outside(program):
    with ThreadPoolExecutor(1) as pool:
        ran = pool.submit(run, program, "outside", "OUTSIDE DONE")
        try:
            wrong = visit()
        except Exception as error:  # the program may have ended; what it printed tells more
            wrong = repr(error)
        try:
            ask("GET", "/end")
        except OSError:
            pass
        good, text = ran.result()
    return good and not wrong, text if not wrong else f"FAIL outside: {wrong}\n{text}"


def record(program, test, last):
    """What SDL would play goes to a file."""
    with tempfile.TemporaryDirectory() as directory:
        path = os.path.join(directory, "played")
        good, text = run(program, test, last, SDL_AUDIODRIVER="disk", SDL_DISKAUDIOFILE=path)
        if not good:
            return good, text, b""
        with open(path, "rb") as file:
            return good, text, file.read()


def sound(program, test, last, channels, wanted):
    """The samples wanted, one after another."""
    good, text, played = record(program, test, last)
    if not good:
        return good, text
    if struct.pack(f"<{len(wanted) * channels}h", *(s for s in wanted for _ in range(channels))) in played:
        return good, text
    return False, f"FAIL {test}: the samples are not in the {len(played)} bytes played\n{text}"


def beep(program, test, last):
    """The sound beep.wav out of the mixer, each sample twice: whole, as loud as it is, with silence around it."""
    good, text, played = record(program, test, last)
    if not good:
        return good, text
    with wave.open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../firmware/main/sounds/beep.wav")) as file:
        wanted = struct.unpack(f"<{file.getnframes()}h", file.readframes(file.getnframes()))
    samples = struct.unpack(f"<{len(played) // 2}h", played)
    left, right = samples[::2], samples[1::2]
    first = next((i for i, value in enumerate(left) if abs(value) > 512), 0)
    for start in range(max(first - 4, 0), first + 1):
        heard = (0,) * start + wanted + (0,) * (len(left) - start - len(wanted))
        # the file of sounds keeps 8 bits of a sample or fewer, and PWM sounds 8
        if left == right and len(heard) == len(left) and all(abs(a - b) <= 768 for a, b in zip(heard, left)):
            return good, text
    return False, f"FAIL {test}: the beep is not in the {len(played)} bytes played\n{text}"


def main():
    program = os.path.abspath(sys.argv[1])
    tests = [
        lambda: run(program, "mqtt", "MQTT destroy during connect checks passed"),  # the longest
        lambda: run(program, "unconnected", "Modbus RTU validation, timeout, broadcast, destroy and reopen checks passed"),
        lambda: run(program, "storage", "Power checks passed"),
        lambda: wired(program, "uart_loopback", "ALL UART LOOPBACK TESTS PASSED", [0]),
        lambda: wired(program, "pair", "PAIR DONE", [1, 0]),
        lambda: run(program, "port_errors", "PORT ERRORS DONE", DGX_UART1="/dev/no-such-port", DGX_UART2=os.path.abspath(__file__)),
        lambda: cut_wire(program),
        lambda: run(program, "network", "Captive DNS checks passed"),
        lambda: run(program, "portal", "Portal checks passed"),
        lambda: outside(program),
        lambda: run(program, "camera_checks", "Camera checks passed"),
        lambda: run(program, "peripherals", "BLE client constructor, argument and scan checks passed", SDL_AUDIODRIVER="dummy"),
        lambda: run(program, "silence", "SILENCE DONE"),
        lambda: run(program, "thermometers", "DS18B20 constructor checks passed", DGX_DS18B20="21.5 -10.125 85"),
        lambda: in_the_air(program),
        lambda: run(program, "restart", "before the restart", "after the restart"),
        lambda: run(program, "watchdog", "the script has not fed the watchdog"),
        lambda: run(program, "deep_sleep", "deep sleep ends the program", "still here"),
        lambda: run(program, "pack", "HTTP file of a pack checks passed", SDL_AUDIODRIVER="dummy"),
        lambda: run(program, "mixer", "Sounds and mixer checks passed", SDL_AUDIODRIVER="dummy"),
        lambda: sound(program, "sound_i2s", "SOUND I2S DONE", 2, range(1, 8001)),
        lambda: sound(program, "sound_pwm", "SOUND PWM DONE", 1, [(50 + i % 150 - 128) * 256 for i in range(4000) for _ in range(8)]),
        lambda: beep(program, "mixer_i2s", "MIXER I2S DONE"),
        lambda: beep(program, "mixer_pwm", "MIXER PWM DONE"),
        # no audio device: silence that lasts as long
        lambda: run(program, "mixer_i2s", "MIXER I2S DONE", SDL_AUDIODRIVER="none"),
        lambda: run(program, "sound_i2s", "SOUND I2S DONE", SDL_AUDIODRIVER="none"),
        lambda: run(program, "sound_pwm", "SOUND PWM DONE", SDL_AUDIODRIVER="none"),
    ]
    good = True
    with ThreadPoolExecutor(3) as pool:
        for passed, text in pool.map(lambda test: test(), tests):
            print(text, flush=True)
            good = good and passed
    sys.exit(0 if good else 1)


if __name__ == "__main__":
    main()

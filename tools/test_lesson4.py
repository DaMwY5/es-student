"""Run the course's USB checks over a virtual connection to the real firmware API."""
import argparse
from collections import deque
from contextlib import chdir, redirect_stdout
import importlib.util
import io
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import ModuleType, SimpleNamespace


ROOT = Path(__file__).resolve().parents[1]
BME = ROOT / "421-bme"
MODEL = ROOT / "tools/lesson4-host/model.c"
PROTOCOL = ROOT / "libs/stdio-text-protocol"
DRIVER = ROOT / "libs/bme280-driver"
HANDOUT = BME / "host-tests"


def build(binary, project):
    sources = [MODEL, PROTOCOL / "src/stdio-text-protocol.c", HANDOUT / "bme280-model.c"]
    sources.extend(sorted((project / "logic").rglob("*.c")))
    includes = [project, project / "logic", PROTOCOL / "include", HANDOUT,
                ROOT / "tools/lesson31-host/sdk"]
    flags = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-O2"]
    if project == BME:
        flags.append("-DMODEL_DRIVER")
        sources.append(DRIVER / "bme280-driver.c")
        includes.append(DRIVER)
    subprocess.run(["gcc", *flags, *(f"-I{path}" for path in includes),
                    *map(str, sources), "-o", str(binary)], check=True)


class VirtualSerial:
    def __init__(self, binary, wiring):
        self.binary = binary
        self.wiring = wiring
        self.now_us = 0
        self.replies = deque()

    def open(self, port, *, timeout, write_timeout):
        assert port == "MODEL"
        self.timeout = timeout
        self.process = subprocess.Popen([str(self.binary), self.wiring],
                                        stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        return self

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.stdin.close()
        self.process.stdout.close()
        self.process.wait(timeout=5)

    def transact(self, command=b""):
        self.process.stdin.write(f"{self.now_us} ".encode("ascii") + command + b"\n")
        self.process.stdin.flush()
        for line in self.process.stdout:
            if line.startswith(b"@DONE "):
                self.now_us = int(line[6:])
                return
            self.replies.append(line)
        raise RuntimeError("The firmware model exited before finishing a step")

    def write(self, data):
        self.transact(data.rstrip(b"\r\n") + b"\r")
        return len(data)

    def readline(self):
        if not self.replies:
            self.sleep(self.timeout)
        return self.replies.popleft() if self.replies else b""

    def reset_input_buffer(self):
        self.replies.clear()

    def monotonic(self):
        return self.now_us / 1e6

    def sleep(self, seconds):
        self.now_us += round(seconds * 1e6)
        self.transact()


def run_probe(binary, project, script, work, options=(), wiring="i2c"):
    link = VirtualSerial(binary, wiring)
    serial = ModuleType("serial")
    serial.Serial, serial.SerialException = link.open, OSError
    serial.tools = ModuleType("serial.tools")
    serial.tools.list_ports = SimpleNamespace(comports=lambda: [
        SimpleNamespace(vid=0x2E8A, pid=0x000A, device="MODEL", serial_number="0000000000000000"),
    ])
    sys.modules["serial"] = serial
    sys.modules["serial.tools"] = serial.tools

    path = project / script
    spec = importlib.util.spec_from_file_location("course_probe", path)
    probe = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(probe)
    probe.time = link
    sys.argv = [str(path), *options]
    transcript = io.StringIO()
    try:
        with chdir(work), redirect_stdout(transcript):
            probe.main()
    except BaseException:
        print(transcript.getvalue(), end="")
        raise
    print(f"PASS {script} {' '.join(options)}".rstrip())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate-model", action="store_true")
    args = parser.parse_args()
    if not shutil.which("gcc"):
        parser.error("Host GCC not found")
    with tempfile.TemporaryDirectory(prefix="lesson4-model-") as directory:
        work = Path(directory)
        for lesson, project, count in [(1, ROOT / "411-i2c-spi", 5), (2, BME, 4)]:
            binary = work / f"model{lesson}.exe"
            build(binary, project)
            for step in range(1, count + 1):
                task = f"4-{lesson}-{step}"
                script = f"check-{task}.py"
                if lesson == 1 and step == 2:
                    run_probe(binary, project, script, work, ("--without-sensor",))
                    run_probe(binary, project, script, work, wiring="spi-sensor")
                else:
                    run_probe(binary, project, script, work)
                name = f"device-{task}.log"
                log = work / name
                if args.generate_model and log.is_file():
                    lines = log.read_text(encoding="utf-8").splitlines()
                    lines = ["начало: виртуальное время 0" if line.startswith("начало: ")
                             else line for line in lines]
                    header = [
                        "режим: ПРОГРАММНАЯ МОДЕЛЬ",
                        "источник: штатный скрипт курса, код команд C и модели периферии",
                        "Pico и BME280 физически не подключались. Время и показания модельные.",
                    ]
                    (project / name).write_text("\n".join([*header, *lines, ""]),
                                                encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()

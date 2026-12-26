#!/usr/bin/env python3
"""Convert a plain OpenMware save containing one OMWS v1 snapshot to v2."""
import argparse
from pathlib import Path

from nutdec import Reader

TABLE, ARRAY, INSTANCE, CLOSURE, NATIVE, THREAD, GENERATOR = range(7)
V1 = b"OMWS\x01\x00\x00\x00"
V2 = b"OMWS\x02\x00\x00\x00"


class Converter:
    def __init__(self, data):
        if data.count(V1) != 1:
            raise ValueError("expected exactly one OMWS v1 snapshot")
        self.src = Reader(data)
        self.out = bytearray(self.src.take(data.index(V1)))
        self.src.take(len(V1))
        self.out.extend(V2)

    def copy(self, size):
        chunk = self.src.take(size)
        self.out.extend(chunk)
        return chunk

    def byte(self):
        return self.copy(1)[0]

    def u32(self):
        return int.from_bytes(self.copy(4), "little")

    def blob(self):
        self.copy(self.u32())

    def narrow(self, count=1):
        for _ in range(count):
            value, = self.src.unpack("q")
            if not -(1 << 31) <= value < (1 << 31):
                raise ValueError(f"integer {value} at {self.src.pos - 8:#x} exceeds int32")
            self.out.extend(value.to_bytes(4, "little", signed=True))

    def value(self):
        tag = self.byte()
        if tag == 1:
            self.narrow()
        elif tag == 2:
            self.copy(8)
        elif tag == 3:
            self.copy(1)
        elif tag in (4, 9):
            self.blob()
        elif tag in (5, 7):
            self.copy(4)
        elif tag not in (0, 6, 8):
            raise ValueError(f"unknown value tag {tag}")

    def values(self):
        for _ in range(self.u32()):
            self.value()

    def fields(self):
        for _ in range(self.u32()):
            self.blob()
            self.value()

    def frame(self):
        self.value()
        self.narrow()  # instruction offset
        self.copy(5 * 4 + 1 + 2 * 2)
        self.value()

    def shell(self, kind):
        if kind == ARRAY:
            return self.u32()
        if kind == GENERATOR:
            self.value()
        elif kind == INSTANCE:
            self.blob()
            if not self.byte():
                self.blob()  # script callback payload
        elif kind == CLOSURE:
            fresh = self.byte()
            self.copy(4)
            if fresh:
                start = self.src.pos
                self.src.proto()  # embedded bytecode already uses 32-bit integers
                self.out.extend(self.src.data[start:self.src.pos])
        elif kind == NATIVE:
            self.blob()
            self.narrow()
            self.narrow(self.u32())
            if self.byte():
                self.blob()
        elif kind not in (TABLE, THREAD):
            raise ValueError(f"unknown object kind {kind}")
        return 0

    def body(self, kind, length):
        if kind == TABLE:
            self.value()
            for _ in range(self.u32()):
                self.value()
                self.value()
        elif kind == ARRAY:
            for _ in range(length):
                self.value()
        elif kind == INSTANCE:
            self.fields()
        elif kind in (CLOSURE, NATIVE):
            self.value()
            self.values()
            if kind == CLOSURE:
                self.values()
        elif kind in (THREAD, GENERATOR):
            if kind == THREAD:
                self.copy(2)
                self.narrow(2)
                self.copy(4)
                self.narrow(2)
            else:
                self.copy(1)
            self.values()
            self.values()
            for _ in range(self.u32() if kind == THREAD else 1):
                self.frame()
            self.narrow(4 * self.u32())  # exception traps
            if kind == THREAD:
                self.value()

    def convert(self):
        count = self.u32()
        shells = {}
        for _ in range(count):
            index, kind = self.u32(), self.byte()
            if index >= count or index in shells:
                raise ValueError(f"invalid object id {index}")
            shells[index] = kind, self.shell(kind)
        for index in range(count):
            self.body(*shells[index])
        self.fields()  # root slots
        for _ in range(self.u32()):
            self.copy(4)
            self.blob()  # reset callback payload
        self.out.extend(self.src.data[self.src.pos:])
        return self.out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    try:
        result = Converter(args.source.read_bytes()).convert()
        with args.destination.open("xb") as output:
            output.write(result)
    except (OSError, ValueError, RecursionError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()

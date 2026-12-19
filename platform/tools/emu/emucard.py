# SPDX-License-Identifier: MIT
"""The emulator card: the autoexec.bas that starts an app, and edits of the FAT32 card image.

  emucard.py autoexec NEXNAME OUT              write the +3DOS BASIC file `10 .nexload /NEXNAME`
  emucard.py [--hdfmonkey EXE] put IMG SRC DEST      put the file SRC at DEST (a path on the card), replacing it
  emucard.py [--hdfmonkey EXE] rename IMG OLD NEW    move OLD to NEW on the card; nothing when OLD is not there

The card is an MBR image with one FAT32 partition at sector 63, which macOS cannot mount. Edits go through CSpect's
hdfmonkey; when that will not run, through mtools in a container (Docker).
"""
import argparse
import os
import subprocess
import sys
import tempfile

PART_OFFSET = 63 * 512
MTOOLS_IMAGE = "alpine:3.23"


def autoexec(nexname):
    """The +3DOS file of `10 .nexload /<nexname>`: 128 header bytes, then the one BASIC line."""
    text = (".nexload /" + nexname + "\r").encode()
    body = bytes([0x00, 0x0A]) + len(text).to_bytes(2, "little") + text      # line number 10 (big endian), length
    head = bytearray(b"PLUS3DOS" + bytes([0x1A, 1, 0]))                      # signature, EOF, issue 1, version 0
    head += (128 + len(body)).to_bytes(4, "little")
    head += bytes([0])                                                       # type 0: BASIC program
    head += len(body).to_bytes(2, "little")                                  # program length
    head += (10).to_bytes(2, "little")                                       # autostart line
    head += len(body).to_bytes(2, "little")                                  # vars offset = program length
    head += bytes(127 - len(head))
    head.append(sum(head) % 256)
    return bytes(head) + body


class Card:
    """One card image, edited with hdfmonkey (EXE) or, when that will not run, with mtools in Docker."""

    def __init__(self, img, hdfmonkey=None):
        self.img = os.path.abspath(img)
        self.hdf = hdfmonkey
        if hdfmonkey and self.run([hdfmonkey, "ls", img, "/"]).returncode != 0:
            print("emucard: " + hdfmonkey + " will not run, using mtools in " + MTOOLS_IMAGE, file=sys.stderr)
            self.hdf = None

    @staticmethod
    def run(cmd):
        try:
            return subprocess.run(cmd, capture_output=True, text=True, check=False)
        except OSError as e:                          # no such executable, or not executable
            return subprocess.CompletedProcess(cmd, 127, "", str(e))

    def mtools(self, *argv, mounts=()):
        """One mtools command on the image in a container; mounts are (host dir, container dir) pairs."""
        mount = ["-v", os.path.dirname(self.img) + ":/w"]
        for host, guest in mounts:
            mount += ["-v", host + ":" + guest + ":ro"]
        cmd = ["docker", "run", "--rm"] + mount + [MTOOLS_IMAGE, "sh", "-c",
               "apk add -q mtools && MTOOLS_SKIP_CHECK=1 " + " ".join(argv)]
        return self.run(cmd)

    def target(self):
        return "/w/" + os.path.basename(self.img) + "@@" + str(PART_OFFSET)

    def listing(self, directory):
        """The names in a directory of the card, or None when the listing failed."""
        if self.hdf:
            res = self.run([self.hdf, "ls", self.img, directory])
            if res.returncode != 0:
                return None
            return [line.split("\t")[-1] for line in res.stdout.splitlines()]
        res = self.mtools("mdir", "-b", "-i", self.target(), "::/" + directory)
        if res.returncode != 0:
            return None
        return [line.rsplit("/", 1)[-1] for line in res.stdout.splitlines()]

    def put(self, src, dest):
        src = os.path.abspath(src)
        if self.hdf:
            return self.run([self.hdf, "put", self.img, src, dest]).returncode
        mounts = [(os.path.dirname(src), "/s")]
        return self.mtools("mcopy", "-o", "-i", self.target(), "/s/" + os.path.basename(src), "::/" + dest,
                           mounts=mounts).returncode

    def rename(self, old, new):
        directory, name = os.path.split(old)
        names = self.listing(directory or "/")
        if names is None:
            print("emucard: cannot list " + (directory or "/") + " on " + self.img, file=sys.stderr)
            return 1
        if name.lower() not in [n.lower() for n in names]:
            return 0
        if not self.hdf:
            return self.mtools("mren", "-i", self.target(), "::/" + old, "::/" + new).returncode
        with tempfile.TemporaryDirectory() as tmp:
            part = os.path.join(tmp, "f")
            for cmd in ([self.hdf, "get", self.img, old, part], [self.hdf, "put", self.img, part, new],
                        [self.hdf, "rm", self.img, old]):
                if self.run(cmd).returncode != 0:
                    return 1
        return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--hdfmonkey", help="the hdfmonkey executable (default: mtools in Docker)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    a = sub.add_parser("autoexec")
    a.add_argument("nexname")
    a.add_argument("out")
    p = sub.add_parser("put")
    p.add_argument("img")
    p.add_argument("src")
    p.add_argument("dest")
    r = sub.add_parser("rename")
    r.add_argument("img")
    r.add_argument("old")
    r.add_argument("new")
    args = ap.parse_args(argv)
    if args.cmd == "autoexec":
        with open(args.out, "wb") as f:
            f.write(autoexec(args.nexname))
        return 0
    card = Card(args.img, args.hdfmonkey)
    rc = card.put(args.src, args.dest) if args.cmd == "put" else card.rename(args.old, args.new)
    if rc != 0:
        print("emucard: " + args.cmd + " failed on " + args.img, file=sys.stderr)
    return 1 if rc else 0


if __name__ == "__main__":
    sys.exit(main())

"""Use the same clang-format for the working tree, the index and CI."""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
VERSION = "23.1.8"
EXTENSIONS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".m", ".mm"}


def formatter():
    programs = [os.environ.get("CLANG_FORMAT"), "clang-format", "clang-format-23"]
    if sys.platform == "darwin" and shutil.which("brew"):
        prefix = subprocess.check_output(["brew", "--prefix"], text=True).strip()
        programs.extend(f"{prefix}/opt/{name}/bin/clang-format" for name in ("llvm", "llvm@23"))
    for program in programs:
        if program and shutil.which(program):
            info = subprocess.check_output([program, "--version"], text=True)
            if re.search(r"\bversion " + re.escape(VERSION) + r"\b", info):
                return program
    sys.exit(f"需要 clang-format {VERSION}，可运行 python3 -m pip install clang-format=={VERSION}")


def sources(staged):
    command = (["diff", "--cached", "--name-only", "--diff-filter=ACMR"] if staged
               else ["ls-files", "--cached", "--others", "--exclude-standard"])
    paths = subprocess.check_output(["git", *command, "-z"]).split(b"\0")
    return [path for path in map(os.fsdecode, paths) if Path(path).suffix in EXTENSIONS
            and (staged or Path(path).is_file())]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--fix", action="store_true", help="format working files in place")
    mode.add_argument("--staged", action="store_true", help="check the exact contents to be committed")
    args = parser.parse_args()
    os.chdir(ROOT)
    files = sources(args.staged)
    if not files:
        return
    command = [formatter(), "--style=file"]
    if args.fix:
        command.append("-i")
    else:
        command.extend(["--dry-run", "--Werror", "--ferror-limit=1"])
    failed = False
    if args.staged:
        for path in files:
            data = subprocess.check_output(["git", "show", ":" + path])
            result = subprocess.run([*command, "--assume-filename=" + path], input=data)
            if result.returncode:
                print(f"暂存文件需要整理  {path}", file=sys.stderr)
                failed = True
    else:
        for offset in range(0, len(files), 64):
            result = subprocess.run([*command, "--", *files[offset:offset + 64]])
            failed |= result.returncode != 0
    if failed:
        sys.exit("格式检查失败。运行 python3 tools/format.py --fix 后检查改动并重新暂存。")
    print(f"clang-format {VERSION} 通过，共 {len(files)} 个文件")


if __name__ == "__main__":
    main()

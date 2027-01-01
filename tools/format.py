"""Use the same clang-format for the working tree, the index and CI."""

import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
STYLE = ROOT / ".clang-format"
VERSION = "23.1.8"
EXTENSIONS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".m", ".mm",
              ".inl", ".ipp", ".tpp", ".ixx"}


def candidates():
    yield os.environ.get("CLANG_FORMAT")
    yield "clang-format"
    yield "clang-format-" + VERSION.split(".")[0]
    if sys.platform == "darwin" and shutil.which("brew"):
        prefix = subprocess.check_output(["brew", "--prefix"], text=True).strip()
        for name in ("llvm", "llvm@" + VERSION.split(".")[0]):
            yield f"{prefix}/opt/{name}/bin/clang-format"


def formatter():
    for program in candidates():
        if program and shutil.which(program):
            info = subprocess.check_output([program, "--version"], text=True)
            if re.search(r"\bversion " + re.escape(VERSION) + r"\b", info):
                return program
    sys.exit(f"需要 clang-format {VERSION}，可运行 python3 -m pip install clang-format=={VERSION}")


def git_paths(*args):
    output = subprocess.check_output(["git", *args, "-z"])
    return (os.fsdecode(entry) for entry in output.split(b"\0") if entry)


def sources(staged):
    if staged:
        # Treat a rename as deletion plus addition so moving the root style
        # out of the way cannot turn a commit into an empty format check.
        changed = set(git_paths("diff", "--cached", "--name-only", "--no-renames"))
        # A style change affects the whole tree. Check regular files in the
        # index even if the worktree version has since been edited or removed.
        regular = set()
        for entry in git_paths("ls-files", "--stage"):
            mode, _, name = entry.partition("\t")
            if mode.startswith("100"):
                regular.add(name)
        if STYLE.name not in regular:
            sys.exit("请保留仓库根目录的 .clang-format 文件并将它加入暂存区。")
        paths = sorted(regular if STYLE.name in changed else regular & changed)
    else:
        paths = [name for name in git_paths("ls-files", "--cached", "--others", "--exclude-standard")
                 if Path(name).is_file() and (ROOT / name).resolve() == ROOT / name]
    return [name for name in paths if Path(name).suffix.lower() in EXTENSIONS]


def index_blob(path):
    return subprocess.check_output(["git", "cat-file", "blob", ":" + path])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", action="version", version=VERSION)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--fix", action="store_true", help="format working files in place")
    mode.add_argument("--staged", action="store_true", help="check the exact contents to be committed")
    args = parser.parse_args()
    os.chdir(ROOT)
    if not STYLE.is_file() or STYLE.is_symlink():
        sys.exit("仓库根目录需要一份普通文件 .clang-format。")
    files = sources(args.staged)
    if not files:
        return
    if args.staged and STYLE.read_bytes() != index_blob(STYLE.name):
        sys.exit("请先确认 .clang-format 工作区与暂存区的内容一致，再检查暂存代码。")
    command = [formatter(), "--style=file:" + str(STYLE)]
    if args.fix:
        command.append("-i")
    else:
        command.extend(["--dry-run", "--Werror", "--ferror-limit=1"])
    failed = False
    if args.staged:
        for path in files:
            data = index_blob(path)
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

#!/usr/bin/env python3
"""Build lint.pack or chroma.pack with an open-field checkout's own tools and the pinned Blackfin compiler.

    python3 tools/build.py --effect lint --open-field <open-field checkout> --out <new folder>

The open-field checkout needs open-xy cloned inside it with its toolchain fetched (open-field docs/build.md:
`git clone https://github.com/etcetc000/open-xy open-xy`, then `python open-xy/sdk.py toolchain fetch`). Nothing is
written into it except its own `build/` folder's objects, which its .gitignore ignores; the pack goes to --out.

Why a script of our own: open-field's pack tool compiles a recipe's C++ with its module/ folder as the only include
path, and reads every path from its root. The effects include <opxy/...> from common/. So this script compiles the
C++ itself with open-field's own compile step (tools/module_build.py: the same flags and compiler as open-xy's
firmware builds) and both include folders, writes the card with `pack_build.py card`, and gives `pack_build.py
build3` a recipe whose sources are those objects. Cross-compiles only: it runs nothing it builds.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--effect", required=True, choices=["lint", "chroma"])
    ap.add_argument("--open-field", required=True)
    ap.add_argument("--out", required=True, help="a new folder for the effect's pack and what it was built from")
    ap.add_argument("--profile", default="profiles/op1f-1.7.3.json")
    ap.add_argument("--timing", action="store_true", help="a test build that logs process's and the page's cycles")
    args = ap.parse_args()
    root = os.path.abspath(args.open_field)
    out = os.path.abspath(args.out)
    if os.path.exists(out):
        sys.exit("refusing to write into %s: it exists" % out)
    build = os.path.join(out, "objects")
    os.makedirs(build)
    fx = os.path.join(HERE, args.effect)
    for check in ("make_art.py", "make_fx_data.py"):
        subprocess.run([sys.executable, "-I", os.path.join(HERE, "tools", check), args.effect, "--check"], check=True)

    sys.path.insert(0, os.path.join(root, "tools"))
    import module_build                                     # open-field's: open-xy's firmware flags, the pinned tools
    if args.timing:
        module_build.CXX_FLAGS = list(module_build.CXX_FLAGS) + ["-DFX_TIMING=1"]
    include = [os.path.join(root, "module"), os.path.join(HERE, "common"), fx]
    module_build.compile_sources([os.path.join(fx, "pack.cpp"), os.path.join(fx, "src", "fx.cpp"), os.path.join(fx, "src", "display.cpp"),
                                  os.path.join(HERE, "common", "opxy", "memory.cpp")], build, include)

    def where(path):
        if path.startswith("@build/"):
            return os.path.join(build, path[len("@build/"):])
        if path.startswith("@"):
            return os.path.join(HERE, path[1:])
        return path

    with open(os.path.join(fx, "recipe.json"), encoding="utf-8") as f:
        recipe = json.load(f)
    recipe["sources"] = [where(s) for s in recipe["sources"]]
    for ask in recipe["card"]["asks"]:
        for sound in ask.get("sounds", []):
            sound["file"] = where(sound["file"])
    staged = os.path.join(out, args.effect + ".json")
    with open(staged, "w", encoding="utf-8") as f:
        json.dump(recipe, f, indent=1)

    tool = [sys.executable, "-I", os.path.join(root, "tools", "pack_build.py")]
    card = where("@build/%s_card.s" % args.effect)
    subprocess.run(tool + ["card", "--recipe", staged, "--out", card], cwd=root, check=True)
    pack = os.path.join(out, args.effect + ".pack")
    subprocess.run(tool + ["build3", "--recipe", staged, "--profile", args.profile, "--out", pack,
                           "--build-dir", build], cwd=root, check=True)
    subprocess.run(tool + ["check", "--pack", pack], cwd=root, check=True)
    print("built", pack)


if __name__ == "__main__":
    main()

import pathlib, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

TOOL, CHECK = sys.argv[1], "--check" in sys.argv
MACRO_OR_ATTRIBUTE = re.compile(r"(?m)(^[ \t]*#(?:.*\\\n)*.*)|\n?[ \t]*\[(loop|branch|flatten|unroll|numthreads\([^)]*\))\][ \t]*\n?")
CODE = [p for d in ("src", "tests") for p in pathlib.Path(d).rglob("*") if p.suffix in (".h", ".cpp", ".hlsl")]


def formatted(path):
    old = path.read_text(encoding="utf-8")
    hidden = MACRO_OR_ATTRIBUTE.sub(lambda m: m[1] or f"\n//@{m[2]}\n", old) if path.suffix == ".hlsl" else old
    run = subprocess.run([TOOL, "--assume-filename=a.cpp"], input=hidden.encode(), capture_output=True, check=True)
    new = re.sub(r"//@(.*)", r"[\1]", run.stdout.decode())
    if new != old and not CHECK:
        path.write_text(new, encoding="utf-8", newline="\n")
    return new == old


with ThreadPoolExecutor(4) as pool:
    same = list(pool.map(formatted, CODE))
bad = [str(p) for p, ok in zip(CODE, same) if not ok] if CHECK else []
print("FAIL not formatted:" if bad else "ok   formatted", *bad)
sys.exit(bool(bad))

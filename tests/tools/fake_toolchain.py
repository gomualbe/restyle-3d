import json, os, sys, time


def main():
    args = sys.argv[1:]
    log = os.environ.get("FAKE_LOG")
    if log:
        with open(log, "a", encoding="utf-8") as fh:
            fh.write(json.dumps(args) + "\n")
    fail = os.environ.get("FAKE_FAIL")
    if fail and any(fail in a for a in args):
        sys.stderr.write("fake failure\n")
        return 1
    if os.environ.get("FAKE_SLEEP"):
        time.sleep(float(os.environ["FAKE_SLEEP"]))
    if "-o" in args:
        i = args.index("-o")
        if i + 1 < len(args):
            out = args[i + 1]
            parent = os.path.dirname(out)
            if parent:
                os.makedirs(parent, exist_ok=True)
            with open(out, "wb") as fh:
                fh.write(b"FAKE")
    return 0


if __name__ == "__main__":
    sys.exit(main())

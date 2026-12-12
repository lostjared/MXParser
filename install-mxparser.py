#!/usr/bin/env python3
"""Build MXParser with Pcons and install it to a local prefix."""

import argparse
import os
import shutil
import stat
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def install_files(stage: Path, prefix: Path) -> None:
    files = sorted(path for path in stage.rglob("*") if path.is_file())
    if not files:
        raise RuntimeError("Pcons staged no files to install")

    for source in files:
        target = prefix / source.relative_to(stage)
        if os.name == "nt":
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
            continue

        existing_dir = target.parent
        while not existing_dir.exists():
            existing_dir = existing_dir.parent

        command = [] if os.access(existing_dir, os.W_OK | os.X_OK) else ["sudo"]
        mode = format(stat.S_IMODE(source.stat().st_mode), "04o")
        subprocess.run(
            [*command, "install", "-D", "-m", mode, str(source), str(target)],
            check=True,
        )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    default_prefix = Path(r"C:\acmx\lsc") if os.name == "nt" else Path("/usr/local")
    parser.add_argument(
        "--prefix", type=Path, default=default_prefix,
        help="installation prefix (default: %(default)s)",
    )
    parser.add_argument(
        "--mxlex-prefix", type=Path,
        help="prefix where MXLex is installed (defaults to --prefix)",
    )
    args = parser.parse_args()
    prefix = args.prefix.expanduser().resolve()
    mxlex_prefix = (args.mxlex_prefix or prefix).expanduser().resolve()
    source = Path(__file__).resolve().parent
    pcons = shutil.which("pcons")
    if pcons:
        command = [pcons]
    elif shutil.which("uvx"):
        command = ["uvx", "--from", "pcons>=0.24", "pcons"]
    else:
        parser.error("Pcons or uvx must be available on PATH")

    try:
        with TemporaryDirectory(prefix="mxparser-install-") as work:
            stage = Path(work) / "stage"
            build_dir = "build/pcons-install-windows" if os.name == "nt" else "build/pcons-install"
            subprocess.run(
                [
                    *command,
                    "-B", build_dir,
                    "--reconfigure",
                    f"PREFIX={mxlex_prefix}",
                    f"PCONS_INSTALL_PREFIX={stage}",
                    f"PCONS_FINAL_PREFIX={prefix}",
                    "all", "install",
                ],
                cwd=source,
                check=True,
            )
            install_files(stage, prefix)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"MXParser installation failed: {error}", file=sys.stderr)
        return 1

    print(f"Installed MXParser under {prefix}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

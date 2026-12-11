#!/usr/bin/env python3
# /// script
# requires-python = ">=3.11"
# dependencies = ["pcons>=0.24"]
# ///
"""Pcons build for MXParser.

Install MXLex first, then build with::

    uvx pcons -B build/pcons --reconfigure

For dependencies installed outside standard system locations, pass their
common or path-separated prefixes with ``PREFIX=/path/to/prefix``.

Other options are ``VARIANT=debug``, ``PROGRAMS=0``,
``PCONS_INSTALL_PREFIX=<stage-prefix>``, and
``PCONS_FINAL_PREFIX=<runtime-prefix>``.
"""

import os
from pathlib import Path

from pcons import (
    ImportedTarget,
    PackageDescription,
    Project,
    find_c_toolchain,
    get_platform,
    get_var,
    write_file,
)
from pcons.core.subst import SourcePath, TargetPath

VERSION = "0.1.0"

project_dir = Path(__file__).parent.resolve()
platform = get_platform()


def option(name: str, default: bool = False) -> bool:
    """Read an ON/OFF build option."""
    return get_var(name, "1" if default else "0").lower() in (
        "1",
        "on",
        "true",
        "yes",
    )


extra_prefixes = [
    Path(prefix).expanduser()
    for prefix in (get_var("PREFIX") or "").split(os.pathsep)
    if prefix
]
if extra_prefixes:
    os.environ["PKG_CONFIG_PATH"] = os.pathsep.join(
        [str(prefix / "lib" / "pkgconfig") for prefix in extra_prefixes]
        + [os.environ.get("PKG_CONFIG_PATH", "")]
    )

search_prefixes = extra_prefixes
if not platform.is_windows:
    search_prefixes += [Path("/usr/local"), Path("/usr")]

project = Project("MXParser", root_dir=project_dir)
toolchain = find_c_toolchain()
windows_abi = toolchain.abi if platform.is_windows else None
env = project.Environment(toolchain=toolchain)
env.cxx.set_standard(23)
variant = get_var("VARIANT", "release")
env.set_variant(variant)
env.cxx.flags.extend(["/W4"] if windows_abi == "msvc" else ["-Wall", "-Wextra", "-pedantic"])

if platform.is_linux:
    env.install.copycmd = ["install", "-D", SourcePath(), TargetPath()]


def find_mxlex():
    """Find an installed MXLex package."""
    package = project.find_package("mxlex", required=False)
    if package is not None:
        return package

    for prefix in search_prefixes:
        header = prefix / "include" / "MXLex" / "token.hpp"
        filename = "mxlex.lib" if windows_abi == "msvc" else "libmxlex.a"
        libraries = [prefix / "lib" / filename, prefix / "lib64" / filename]
        library = next((path for path in libraries if path.is_file()), None)
        if header.is_file() and library is not None:
            return ImportedTarget.from_package(
                PackageDescription(
                    name="mxlex",
                    include_dirs=[str(prefix / "include")],
                    library_dirs=[str(library.parent)],
                    libraries=["mxlex"],
                )
            )

    raise SystemExit(
        "MXLex was not found. Install MXLex first and pass "
        "PREFIX=/path/to/prefix when it is outside a standard location."
    )


mxlex = find_mxlex()
native_modules = option("WITH_NATIVE_MODULES", default=True)
if native_modules:
    libffi = project.find_package("libffi", required=True)

mxparser = project.StaticLibrary(
    "mxparser",
    env,
    sources=[
        project_dir / "source" / "parser.cpp",
        project_dir / "source" / "sym_tab.cpp",
        project_dir / "source" / "ast.cpp",
        project_dir / "source" / "evaluate.cpp",
        project_dir / "source" / "functions.cpp",
        project_dir / "source" / "type.cpp",
        project_dir / "source" / "semantic.cpp",
        project_dir / "source" / "interpreter.cpp",
        project_dir / "source" / "native_module.cpp",
    ],
)
mxparser.public.include_dirs.append(project_dir)
mxparser.link(mxlex)
if native_modules:
    mxparser.private.defines.append("MXPARSER_NATIVE_MODULES")
    mxparser.link(libffi)
    if platform.is_linux:
        mxparser.link(ImportedTarget.from_package(PackageDescription(name="dl", libraries=["dl"])))

    cstd_dir = project_dir / "modules" / "cstd"
    cstd = project.SharedLibrary("cstd", env, sources=[cstd_dir / "cstd.cpp"])
    cstd.link(project.find_package("libpcre2-8", version=">=10.30", required=True))
    cstd.depends(project.Install(project.build_dir, [cstd_dir / "cstd.ls-h"], no_prefix=True))
    if platform.is_linux:
        cstd.link(ImportedTarget.from_package(PackageDescription(name="pthread", libraries=["pthread"])))

program_install = []
if option("PROGRAMS", default=True):
    test_parser = project.Program(
        "test-parser", env, sources=[project_dir / "test.cpp"]
    )
    parser_test = project.Program(
        "parser-test", env, sources=[project_dir / "parser-test.cpp"]
    )
    parse_expr = project.Program(
        "ls-c", env, sources=[project_dir / "examples" / "expr.cpp", project_dir / "examples" / "repl.cpp"]
    )
    program_install.append(project.Install("bin", [parse_expr], mode=0o755))
    test_parser.link(mxparser)
    parser_test.link(mxparser)
    parse_expr.link(mxparser)
    stack_reserve = 33554432 if variant == "debug" else 8388608
    if windows_abi == "msvc":
        parse_expr.private.link_flags.append(f"/STACK:{stack_reserve}")
    elif windows_abi == "mingw":
        parse_expr.private.link_flags.extend(["-municode", f"-Wl,--stack,{stack_reserve}"])
    if native_modules:
        parse_expr.depends(cstd)
    if os.name != "nt":
        readline = project.find_package("readline", required=True)
        parse_expr.link(readline)

final_prefix = Path(
    get_var(
        "PCONS_FINAL_PREFIX",
        get_var("PCONS_INSTALL_PREFIX", str(project_dir / "dist")),
    )
)
pc_file = project.build_dir / "mxparser.pc"
write_file(
    pc_file,
    f"prefix={final_prefix}\n"
    "exec_prefix=${prefix}\n"
    "libdir=${prefix}/lib\n"
    "includedir=${prefix}/include\n\n"
    "Name: mxparser\n"
    "Description: C++23 parser library\n"
    f"Version: {VERSION}\n"
    f"Requires: mxlex{' libffi' if native_modules else ''}\n"
    "Libs: -L${libdir} -lmxparser\n"
    f"Libs.private: {'-ldl' if native_modules and platform.is_linux else ''}\n"
    "Cflags: -I${includedir}\n",
)
public_headers = sorted((project_dir / "MXParser").glob("*.hpp"))

cstd_install = []
if native_modules:
    cstd_install = [
        project.Install("bin" if platform.is_windows else "lib", [cstd]),
        project.Install("share/ls-c", [cstd_dir / "cstd.ls-h"], mode=0o644),
    ]

project.Alias(
    "install",
    project.Install("lib", [mxparser], mode=0o644),
    project.Install("include/MXParser", public_headers, mode=0o644),
    project.Install("lib/pkgconfig", [pc_file], mode=0o644),
    *program_install,
    *cstd_install,
)

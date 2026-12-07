# SPDX-License-Identifier: MIT
"""Every program a ctest test runs is built by the target mevr-test-programs (ctest mevr-test-programs-listed).

CI (.github/workflows) and tools/package-release.ps1 build only that target before ctest, so a test whose program it
doesn't build fails there and nowhere else (2026-11-14, 11-16; 2026-12-06: mevr-scene-predict and mevr-vfx-shader failed
every CI run since they were added). This reads the build tree's CTestTestfile.cmake for the Release programs the tests
run and the Visual Studio projects for what mevr-test-programs builds, and names each missing one.

    python -I tools/check-test-programs.py <build tree>
"""
import pathlib
import re
import sys


def release_names(project: pathlib.Path) -> set[str]:
    """The file names (without extension) a project builds in Release: its TargetName, else the project's name."""
    text = project.read_text(encoding="utf-8", errors="replace")
    names = set(re.findall(r"<TargetName Condition=\"[^\"]*Release\|x64[^\"]*\">([^<]+)</TargetName>", text))
    return names or {project.stem}


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    build = pathlib.Path(sys.argv[1])
    ctest = (build / "CTestTestfile.cmake").read_text(encoding="utf-8", errors="replace")
    tree = build.resolve().as_posix().lower() + "/"
    programs: dict[str, set[str]] = {}
    for test, args in re.findall(r'add_test\(\[=\[([^\]]+)\]=\]\s+(.*)\)\s*$', ctest, re.MULTILINE):
        for arg in re.findall(r'"([^"]+)"', args):
            path = arg.replace("\\", "/")  # a program this tree builds, in its Release configuration
            if path.lower().startswith(tree) and path.lower().endswith(".exe") and "/Release/" in path:
                programs.setdefault(pathlib.PurePosixPath(path).stem, set()).add(test)
    target = build / "mevr-test-programs.vcxproj"
    if not target.exists():
        print(f"no {target.name} in {build} (not a Visual Studio tree): nothing to check")
        return 0
    built: set[str] = set()
    for reference in re.findall(r'<ProjectReference Include="([^"]+\.vcxproj)"', target.read_text(encoding="utf-8")):
        project = (build / reference).resolve() if not pathlib.Path(reference).is_absolute() else pathlib.Path(reference)
        built |= release_names(project) if project.exists() else {project.stem}
    missing = sorted((name, sorted(tests)) for name, tests in programs.items() if name not in built)
    for name, tests in missing:
        print(f"FAIL {name}.exe (run by {', '.join(tests)}) isn't built by mevr-test-programs: add its target there "
              f"(CMakeLists.txt)")
    print(f"{len(programs)} test programs, {len(missing)} not built by mevr-test-programs")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())

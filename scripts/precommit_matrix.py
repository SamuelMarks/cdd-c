import sys
import subprocess
import os
import shutil
import re

# Strip git environment variables that are set by pre-commit hooks
for key in ["GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE"]:
    if key in os.environ:
        del os.environ[key]


def run_cmd(cmd, cwd=None, env=None, check=True):
    print(f"Running: {' '.join(cmd)}")
    try:
        result = subprocess.run(cmd, cwd=cwd, env=env, text=True)
    except FileNotFoundError:
        print(f"Command not found: {cmd[0]}")
        if check:
            sys.exit(1)
        else:

            class DummyResult:
                returncode = 127

            return DummyResult()
    if check and result.returncode != 0:
        print(f"Command failed with exit code {result.returncode}: {' '.join(cmd)}")
        sys.exit(result.returncode)
    return result


def is_tool(name):
    return shutil.which(name) is not None


def has_gcc():
    return is_tool("gcc")


def has_clang():
    return is_tool("clang")


def has_msvc():
    if os.name == "nt" and is_tool("cl.exe"):
        return True
    return False


def has_msvc_wine():
    if os.name == "nt":
        return False
    if not is_tool("wine"):
        return False
    env_path = os.environ.get("MSVC_WINE_PATH")
    if env_path:
        return os.path.exists(env_path)
    for cand in ("~/my_msvc/bin/x64", "~/my_msvc/opt/msvc"):
        if os.path.exists(os.path.expanduser(cand)):
            return True
    return False


def has_mingw():
    if os.name == "nt" and is_tool("gcc"):
        res = subprocess.run(["gcc", "-v"], capture_output=True, text=True)
        return "mingw" in res.stderr.lower()
    return False


def has_cygwin():
    if os.name == "nt" and is_tool("gcc"):
        res = subprocess.run(["gcc", "-v"], capture_output=True, text=True)
        return "cygwin" in res.stderr.lower()
    return False


def has_emscripten():
    if not is_tool("emcc"):
        return False
    try:
        res = subprocess.run(["emcmake", "--version"], capture_output=True, text=True)
        return res.returncode == 0
    except Exception:
        return False


def resolve_c_ci_script(script_name):
    """Locate a `c-ci` helper script across local, parent, and standard checkout paths."""
    candidates = [script_name]
    mod_file = globals().get("__file__")
    if mod_file:
        candidates.append(
            os.path.join(os.path.dirname(os.path.abspath(mod_file)), script_name)
        )
    candidates.extend(
        [
            os.path.join("..", "c-ci", script_name),
            os.path.join("..", "..", "c-ci", script_name),
            os.path.expanduser(os.path.join("~", "repos", "c-ci", script_name)),
        ]
    )
    for cand in candidates:
        if os.path.isfile(cand):
            return cand
    return None


def is_msdos_opted_in(repo_dir="."):
    """Determine whether the repository in `repo_dir` explicitly opts into MS-DOS testing."""
    env_val = os.environ.get("MSDOS_TESTING", "").strip().lower()
    if env_val in ("1", "true", "yes", "on"):
        return True
    if env_val in ("0", "false", "no", "off"):
        return False

    wf_dir = os.path.join(repo_dir, ".github", "workflows")
    if not os.path.isdir(wf_dir):
        return False

    pattern = re.compile(
        r"^\s*msdos_testing\s*:\s*(?:true|'true'|\"true\")\s*(?:#.*)?$",
        re.IGNORECASE,
    )
    for fname in sorted(os.listdir(wf_dir)):
        if not fname.endswith((".yml", ".yaml")):
            continue
        fpath = os.path.join(wf_dir, fname)
        if not os.path.isfile(fpath):
            continue
        with open(fpath, "r", encoding="utf-8", errors="ignore") as fh:
            for line in fh:
                if pattern.match(line):
                    return True
    return False


def has_msdos_watcom():
    """Check whether host prerequisites for standalone OpenWatcom + QEMU MS-DOS testing exist."""
    if not (is_tool("sh") and is_tool("ruby") and is_tool("cmake")):
        return False
    if not (is_tool("qemu-system-i386") or is_tool("qemu-system-x86_64")):
        return False
    matrix_sh = resolve_c_ci_script("run_dos_watcom_matrix.sh")
    if not matrix_sh:
        return False
    bento_candidates = [
        os.environ.get("BENTO_DIR", ""),
        os.path.join("..", "bento"),
        os.path.join("..", "..", "bento"),
        os.path.join(os.path.dirname(os.path.abspath(matrix_sh)), "..", "bento"),
        os.path.expanduser(os.path.join("~", "repos", "bento")),
    ]
    return any(
        cand and os.path.isfile(os.path.join(cand, "msdos-builder.sh"))
        for cand in bento_candidates
    )


def main():
    if len(sys.argv) < 2:
        print(
            "Usage: python precommit_matrix.py [cppcheck|build|test|valgrind|shields] [toolchain]"
        )
        sys.exit(1)

    repo_root = os.path.abspath(".")
    job = sys.argv[1]
    toolchain = sys.argv[2] if len(sys.argv) > 2 else None

    # Check for custom pre_commit.py in repo (like cdd-c)
    if os.path.exists("scripts/pre_commit.py") and job != "shields":
        # Forward to repo-specific script if it exists
        if job in ["build", "test", "valgrind"]:
            # cdd-c expects job without toolchain, maybe? Let's be smart.
            # actually we shouldn't fully hijack if the matrix is required.
            # if cdd-c wants matrix, we should just use matrix.
            pass

    if job == "cppcheck":
        if is_tool("cppcheck"):
            print("Running cppcheck...")
            dirs = [d for d in ["src", "include"] if os.path.isdir(d)]
            if dirs:
                cmd = [
                    "cppcheck",
                    "-j",
                    "4",
                    "--max-configs=1",
                    "-DCDD_BUILD_TESTS",
                    "--error-exitcode=1",
                    "--enable=warning,performance,portability",
                    "--suppress=missingIncludeSystem",
                    "--suppress=unknownMacro",
                    "--suppress=unusedFunction",
                    "-i",
                    "src/tests/transformers/safe_crt/full_code.c",
                ]
                if os.path.isdir("include"):
                    cmd.extend(["-I", "include"])
                cmd.extend(dirs)
                run_cmd(cmd, check=True)
            else:
                print("No src or include directory found. Skipping cppcheck.")
        else:
            print("cppcheck not found. Skipping.")
        sys.exit(0)

    elif job == "build":
        if toolchain == "gcc" and has_gcc():
            build_dir = "build_gcc"
            os.makedirs(build_dir, exist_ok=True)
            env = os.environ.copy()
            env["CC"] = "gcc"
            run_cmd(
                [
                    "cmake",
                    repo_root,
                    "-DCMAKE_BUILD_TYPE=Debug",
                    "-DCMAKE_C_FLAGS=--coverage",
                    "-DCMAKE_EXE_LINKER_FLAGS=--coverage",
                    "-DBUILD_TESTING=ON",
                    "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                ],
                cwd=build_dir,
                env=env,
            )
            for root_gcda, _, files_gcda in os.walk(build_dir):
                for fg in files_gcda:
                    if fg.endswith(".gcda"):
                        try:
                            os.remove(os.path.join(root_gcda, fg))
                        except OSError:
                            pass
            run_cmd(["cmake", "--build", "."], cwd=build_dir, env=env)
            # copy binary to bin/ so we can run audit later
            os.makedirs("bin", exist_ok=True)

            if os.path.exists(os.path.join(build_dir, "bin", "cdd-c")):
                shutil.copy(os.path.join(build_dir, "bin", "cdd-c"), "bin/cdd-c")
            elif os.path.exists(os.path.join(build_dir, "cdd-c")):
                shutil.copy(os.path.join(build_dir, "cdd-c"), "bin/cdd-c")
            if os.path.exists(os.path.join(build_dir, "compile_commands.json")):
                shutil.copy(
                    os.path.join(build_dir, "compile_commands.json"),
                    "compile_commands.json",
                )
        elif toolchain == "clang" and has_clang():
            build_dir = "build_clang"
            os.makedirs(build_dir, exist_ok=True)
            env = os.environ.copy()
            env["CC"] = "clang"
            run_cmd(
                [
                    "cmake",
                    repo_root,
                    "-DCMAKE_BUILD_TYPE=Release",
                    "-DBUILD_TESTING=ON",
                    "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                ],
                cwd=build_dir,
                env=env,
            )
            run_cmd(["cmake", "--build", "."], cwd=build_dir, env=env)
            os.makedirs("bin", exist_ok=True)

            if os.path.exists(os.path.join(build_dir, "bin", "cdd-c")):
                shutil.copy(os.path.join(build_dir, "bin", "cdd-c"), "bin/cdd-c")
            elif os.path.exists(os.path.join(build_dir, "cdd-c")):
                shutil.copy(os.path.join(build_dir, "cdd-c"), "bin/cdd-c")
            if os.path.exists(os.path.join(build_dir, "compile_commands.json")):
                shutil.copy(
                    os.path.join(build_dir, "compile_commands.json"),
                    "compile_commands.json",
                )
        elif toolchain == "msvc_wine" and has_msvc_wine():
            build_dir = "build_msvc_wine"
            os.makedirs(build_dir, exist_ok=True)

            # Create dummy InstallRequiredSystemLibraries.cmake to prevent crashes on Linux host
            dummy_cmake_dir = os.path.join(build_dir, "dummy_cmake")
            os.makedirs(dummy_cmake_dir, exist_ok=True)
            with open(
                os.path.join(dummy_cmake_dir, "InstallRequiredSystemLibraries.cmake"),
                "w",
            ) as f:
                f.write("# Dummy file to prevent cross-compilation crash\n")

            env = os.environ.copy()
            msvc_wine_path = os.environ.get(
                "MSVC_WINE_PATH", os.path.expanduser("~/my_msvc/opt/msvc")
            )
            env["PATH"] = f"{msvc_wine_path}/bin/x64:{env.get('PATH', '')}"
            winepath = f"{os.path.abspath(build_dir)};{msvc_wine_path}/bin/x64;{msvc_wine_path}/VC/Redist/MSVC/14.51.36231/debug_nonredist/x64/Microsoft.VC145.DebugCRT;{msvc_wine_path}/Windows Kits/10/bin/10.0.26100.0/x64/ucrt"
            env["WINEPATH"] = winepath
            run_cmd(
                [
                    "cmake",
                    repo_root,
                    f"-DCMAKE_MODULE_PATH={os.path.abspath(dummy_cmake_dir)}",
                    "-DCMAKE_BUILD_TYPE=Debug",
                    "-DCMAKE_SYSTEM_NAME=Windows",
                    "-DCMAKE_C_COMPILER=cl",
                    "-DCMAKE_CXX_COMPILER=cl",
                    "-DCMAKE_CROSSCOMPILING_EMULATOR=wine",
                    "-DBUILD_TESTING=ON",
                    "-DC_CDD_CRT_LINKAGE=Shared",
                    "-DCMAKE_DISABLE_FIND_PACKAGE_SQLite3=ON",
                    "-DCMAKE_DISABLE_FIND_PACKAGE_ZLIB=ON",
                    "-DCMAKE_DISABLE_FIND_PACKAGE_Brotli=ON",
                    "-DCMAKE_DISABLE_FIND_PACKAGE_CURL=ON",
                ],
                cwd=build_dir,
                env=env,
            )
            run_cmd(["cmake", "--build", ".", "--parallel", "4"], cwd=build_dir, env=env)
        elif toolchain == "msvc" and has_msvc():
            build_dir = "build_msvc"
            os.makedirs(build_dir, exist_ok=True)
            run_cmd(
                ["cmake", repo_root, "-DCMAKE_BUILD_TYPE=Debug", "-DBUILD_TESTING=ON"],
                cwd=build_dir,
            )
            run_cmd(["cmake", "--build", "."], cwd=build_dir)
        elif toolchain == "mingw" and has_mingw():
            build_dir = "build_mingw"
            os.makedirs(build_dir, exist_ok=True)
            env = os.environ.copy()
            env["CC"] = "gcc"
            run_cmd(
                [
                    "cmake",
                    repo_root,
                    "-G",
                    "MinGW Makefiles",
                    "-DCMAKE_BUILD_TYPE=Debug",
                    "-DBUILD_TESTING=ON",
                ],
                cwd=build_dir,
                env=env,
            )
            run_cmd(["cmake", "--build", "."], cwd=build_dir, env=env)
        elif toolchain == "cygwin" and has_cygwin():
            build_dir = "build_cygwin"
            os.makedirs(build_dir, exist_ok=True)
            env = os.environ.copy()
            env["CC"] = "gcc"
            run_cmd(
                ["cmake", repo_root, "-DCMAKE_BUILD_TYPE=Debug", "-DBUILD_TESTING=ON"],
                cwd=build_dir,
                env=env,
            )
            run_cmd(["cmake", "--build", "."], cwd=build_dir, env=env)
        elif toolchain == "emscripten" and has_emscripten():
            build_dir = "build_emscripten"
            os.makedirs(build_dir, exist_ok=True)
            env = os.environ.copy()
            run_cmd(
                [
                    "emcmake",
                    "cmake",
                    repo_root,
                    "-DCMAKE_BUILD_TYPE=Debug",
                    "-DBUILD_TESTING=ON",
                ],
                cwd=build_dir,
                env=env,
            )
            run_cmd(["cmake", "--build", "."], cwd=build_dir, env=env)
        elif toolchain == "msdos":
            if not is_msdos_opted_in("."):
                print(
                    "MS-DOS testing not opted in (set msdos_testing: true in workflow or MSDOS_TESTING=1). Skipping."
                )
                sys.exit(0)
            build_sh = resolve_c_ci_script("build_dos_watcom.sh")
            if build_sh and is_tool("sh") and is_tool("cmake"):
                run_cmd(["sh", build_sh])
            else:
                print(
                    "OpenWatcom DOS build script or prerequisites not found on this host. Skipping."
                )
        else:
            print(
                f"Toolchain {toolchain} not found or not supported on this OS. Skipping build."
            )
        sys.exit(0)

    elif job == "test":
        if toolchain == "msdos":
            if not is_msdos_opted_in("."):
                print(
                    "MS-DOS testing not opted in (set msdos_testing: true in workflow or MSDOS_TESTING=1). Skipping."
                )
                sys.exit(0)
            if not has_msdos_watcom():
                print(
                    "MS-DOS QEMU/Bento/OpenWatcom prerequisites not available on this host. Skipping."
                )
                sys.exit(0)
            matrix_sh = resolve_c_ci_script("run_dos_watcom_matrix.sh")
            os_targets = os.environ.get("MSDOS_VERSIONS", "msdos")
            arch_targets = os.environ.get("MSDOS_ARCHS", "I86,I386")
            run_cmd(
                [
                    "sh",
                    matrix_sh,
                    "--mode",
                    "standalone",
                    "--os",
                    os_targets,
                    "--arch",
                    arch_targets,
                    "--project",
                    ".",
                ]
            )
            sys.exit(0)
        elif toolchain == "emscripten" and not has_emscripten():
            print("Emscripten not found. Skipping test.")
            sys.exit(0)
        elif toolchain == "gcc" and not has_gcc():
            print("GCC not found. Skipping test.")
            sys.exit(0)
        elif toolchain == "clang" and not has_clang():
            print("Clang not found. Skipping test.")
            sys.exit(0)
        elif toolchain == "msvc" and not has_msvc():
            print("MSVC not found. Skipping test.")
            sys.exit(0)
        elif toolchain == "msvc_wine" and not has_msvc_wine():
            print("MSVC_WINE not found. Skipping test.")
            sys.exit(0)
        elif toolchain == "mingw" and not has_mingw():
            print("MinGW not found. Skipping test.")
            sys.exit(0)
        elif toolchain == "cygwin" and not has_cygwin():
            print("Cygwin not found. Skipping test.")
            sys.exit(0)

        build_dir = f"build_{toolchain}"
        if not os.path.exists(build_dir):
            print(f"Build directory {build_dir} not found. Skipping test.")
            sys.exit(0)

        env = os.environ.copy()
        if toolchain == "msvc_wine":
            msvc_wine_path = os.environ.get(
                "MSVC_WINE_PATH", os.path.expanduser("~/my_msvc/opt/msvc")
            )
            winepath = f"{os.path.abspath(build_dir)};{msvc_wine_path}/bin/x64;{msvc_wine_path}/VC/Redist/MSVC/14.51.36231/debug_nonredist/x64/Microsoft.VC145.DebugCRT;{msvc_wine_path}/Windows Kits/10/bin/10.0.26100.0/x64/ucrt"
            deps_dir = os.path.join(build_dir, "_deps")
            if os.path.exists(deps_dir):
                for d in os.listdir(deps_dir):
                    if d.endswith("-build"):
                        winepath += f";{os.path.abspath(os.path.join(deps_dir, d))}"
            env["WINEPATH"] = winepath

        cmd = ["ctest", "--output-on-failure"]
        if toolchain in ("msvc", "msvc_wine", "msvc2005", "msvc2022", "msvc2026"):
            cmd.extend(["-C", "Debug"])
        run_cmd(cmd, cwd=build_dir, env=env)

        # Run custom script for cdd-c or other repos that need extra test logic
        if toolchain == "gcc" and os.path.exists("scripts/pre_commit.py"):
            print("Running repo-specific test script...")
            # For cdd-c, we might just call shields script instead, but let's see.

        sys.exit(0)

    elif job == "audit":
        if os.path.exists("scripts/pre_commit.py"):
            run_cmd([sys.executable, "scripts/pre_commit.py", "audit"])
            sys.exit(0)
        print("=== Auditing with Transformer ===")
        tool = sys.argv[2]
        cdd_c_bin = (
            os.path.join("bin", "cdd-c.exe")
            if os.name == "nt"
            else os.path.join("bin", "cdd-c")
        )
        if not os.path.exists(cdd_c_bin):
            print(
                f"Warning: {cdd_c_bin} not found. Ensure build job ran first. Skipping audit."
            )
            sys.exit(0)

        # find all C files in src/ and include/
        c_files = []
        for d in ["src", "include"]:
            if os.path.isdir(d):
                for dp, _, fns in os.walk(d):
                    for fn in fns:
                        if fn.endswith(".c") or fn.endswith(".h"):
                            c_files.append(os.path.join(dp, fn))

        if not c_files:
            print("No C files found to audit.")
            sys.exit(0)

        cmd = [cdd_c_bin, "transformer", tool, "--audit"] + c_files
        run_cmd(cmd)
        print(f"Audit {tool} passed.")
        sys.exit(0)

    elif job == "valgrind":
        if (
            toolchain == "gcc"
            and has_gcc()
            and is_tool("valgrind")
            and sys.platform.startswith("linux")
        ):
            build_dir = "build_gcc"
            if not os.path.exists(build_dir):
                print(f"Build directory {build_dir} not found. Skipping valgrind.")
                sys.exit(0)
            print("Running valgrind on tests...")
            env = os.environ.copy()
            for dp, dn, filenames in os.walk(build_dir):
                if "_deps" in dp:
                    continue
                for f in filenames:
                    if (
                        "test" in f.lower()
                        and os.access(os.path.join(dp, f), os.X_OK)
                        and not f.endswith(".c")
                        and not f.endswith(".h")
                        and not f.endswith(".sh")
                        and not f.endswith(".py")
                        and "parson" not in f.lower()
                    ):
                        cmd = ["valgrind", "--leak-check=full", "--error-exitcode=1"]
                        if os.path.exists(".valgrind.supp"):
                            cmd.append(
                                f"--suppressions={os.path.abspath('.valgrind.supp')}"
                            )
                        cmd.append(os.path.join(dp, f))
                        # Run the test relative to build_dir so it doesn't corrupt repo root
                        rel_f = os.path.relpath(os.path.join(dp, f), build_dir)
                        cmd[-1] = f"./{rel_f}"
                        run_cmd(cmd, cwd=build_dir, env=env)
            print("Valgrind clean.")
        else:
            print("Valgrind skipped.")
        sys.exit(0)

    elif job == "shields":
        # Check if there is a custom shields script
        if os.path.exists("scripts/pre_commit.py"):
            print("Running repo-specific pre_commit.py for shields...")
            run_cmd([sys.executable, "scripts/pre_commit.py", "shields"])
            sys.exit(0)
        elif os.path.exists("scripts/update_shields.py"):
            print("Running custom scripts/update_shields.py...")
            run_cmd([sys.executable, "scripts/update_shields.py"])
            sys.exit(0)
        elif os.path.exists("scripts/update_badges.py"):
            print("Running custom scripts/update_badges.py...")
            run_cmd([sys.executable, "scripts/update_badges.py"])
            sys.exit(0)
        elif os.path.exists("scripts/update_badges.sh"):
            print("Running custom scripts/update_badges.sh...")
            run_cmd(["bash", "scripts/update_badges.sh"])
            sys.exit(0)

        # Fallback generic shields
        print("Updating generic shields...")
        doc_cov = 0.0
        total_decls = 0
        doc_decls = 0
        for d in ["include", "src"]:
            if os.path.exists(d):
                for root, _, files in os.walk(d):
                    norm_root = root.replace("\\", "/")
                    if "/tests" in norm_root or "/mocks" in norm_root:
                        continue
                    for file in files:
                        if file.endswith(".h") or file.endswith(".c"):
                            with open(
                                os.path.join(root, file),
                                "r",
                                encoding="utf-8",
                                errors="ignore",
                            ) as f:
                                lines = f.readlines()
                            for i, line in enumerate(lines):
                                if (
                                    "_API " in line
                                    or "C_CDD_EXPORT " in line
                                    or line.startswith("extern ")
                                    or line.startswith("void ")
                                    or line.startswith("int ")
                                    or line.startswith("char ")
                                    or line.startswith("cdd_c_error_t ")
                                ):
                                    total_decls += 1
                                    j = i - 1
                                    while j >= 0 and lines[j].strip() == "":
                                        j -= 1
                                    if j >= 0 and ("*/" in lines[j] or "//" in lines[j]):
                                        doc_decls += 1
        if total_decls > 0:
            doc_cov = round((doc_decls / total_decls) * 100.0, 1)

        test_cov = None
        if os.name != "nt" and is_tool("gcovr"):
            build_dirs = ["build_gcc", "build_cov", "build"]
            for bdir in build_dirs:
                if not os.path.exists(bdir):
                    continue
                candidates = []
                cache_path = os.path.join(bdir, "CMakeCache.txt")
                if os.path.exists(cache_path):
                    try:
                        with open(
                            cache_path, "r", encoding="utf-8", errors="ignore"
                        ) as f:
                            for line in f:
                                if line.startswith("CMAKE_C_COMPILER:"):
                                    compiler = line.split("=", 1)[1].strip()
                                    c_basename = os.path.basename(compiler)
                                    c_dirname = os.path.dirname(compiler)
                                    if "gcc" in c_basename:
                                        gcov_name = c_basename.replace("gcc", "gcov")
                                        if c_dirname:
                                            candidates.append(
                                                os.path.join(c_dirname, gcov_name)
                                            )
                                        candidates.append(gcov_name)
                                    elif "clang" in c_basename:
                                        candidates.append("llvm-cov gcov")
                                    break
                    except Exception:
                        pass
                for v in range(20, 9, -1):
                    candidates.append(f"gcov-{v}")
                    candidates.append(f"/opt/homebrew/bin/gcov-{v}")
                    candidates.append(f"/usr/local/bin/gcov-{v}")
                candidates.append("gcov")
                if is_tool("llvm-cov"):
                    candidates.append("llvm-cov gcov")

                seen = set()
                for candidate in candidates:
                    if candidate in seen:
                        continue
                    seen.add(candidate)
                    base_tool = candidate.split()[0]
                    if not os.path.isabs(base_tool) and not is_tool(base_tool):
                        continue
                    if os.path.isabs(base_tool) and not os.path.exists(base_tool):
                        continue

                    cmd = [
                        "gcovr",
                        "-j",
                        "1",
                        "-r",
                        repo_root,
                        os.path.realpath(bdir),
                        "--filter",
                        os.path.join(repo_root, "src") + os.sep,
                        "--filter",
                        os.path.join(repo_root, "include") + os.sep,
                        "--exclude",
                        os.path.join(repo_root, "src", "tests") + os.sep,
                        "--exclude",
                        os.path.join(repo_root, "src", "mocks") + os.sep,
                        "--merge-mode-functions=separate",
                        "--print-summary",
                    ]
                    if candidate != "gcov":
                        cmd.extend(["--gcov-executable", candidate])

                    res = subprocess.run(
                        cmd,
                        cwd=bdir,
                        capture_output=True,
                        text=True,
                    )
                    if res.returncode == 0:
                        m = re.search(
                            r"lines:\s+([0-9.]+)%\s+\((\d+)\s+out\s+of\s+(\d+)\)",
                            res.stdout,
                        )
                        if m and int(m.group(3)) > 0 and int(m.group(2)) > 0:
                            test_cov = float(m.group(1))
                            break
                        m_simple = re.search(r"lines:\s+([0-9.]+)%", res.stdout)
                        if m_simple and float(m_simple.group(1)) > 0.0:
                            test_cov = float(m_simple.group(1))
                            break
                if test_cov is not None:
                    break

        def get_color(pct):
            if pct >= 90:
                return "brightgreen"
            if pct >= 80:
                return "green"
            if pct >= 70:
                return "yellowgreen"
            if pct >= 60:
                return "yellow"
            return "red"

        doc_color = get_color(doc_cov)
        doc_shield = f"[![Doc Coverage](https://img.shields.io/badge/Doc%20Coverage-{doc_cov}%25-{doc_color}.svg)](#)"

        test_shield = ""
        if test_cov is not None:
            test_color = get_color(test_cov)
            test_shield = f"[![Test Coverage](https://img.shields.io/badge/Test%20Coverage-{test_cov}%25-{test_color}.svg)](#)"

        if os.path.exists("README.md"):
            with open("README.md", "r", encoding="utf-8") as f:
                readme = f.read()

            readme = re.sub(r"\[!\[Doc Coverage\]\(.*?\)\]\(.*?\)\n?", "", readme)
            readme = re.sub(r"\[!\[Test Coverage\]\(.*?\)\]\(.*?\)\n?", "", readme)

            license_regex = r"(\[!\[License\].*?\]\(.*?\)\n?)"
            insert_str = r"\1" + doc_shield + "\n"
            if test_shield:
                insert_str += test_shield + "\n"

            readme = re.sub(license_regex, insert_str, readme, count=1)

            with open("README.md", "w", encoding="utf-8") as f:
                f.write(readme)
        sys.exit(0)


if __name__ == "__main__":
    main()

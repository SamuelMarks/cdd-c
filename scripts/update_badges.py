#!/usr/bin/env python3
import os
import re
import subprocess


def get_color(pct):
    if pct >= 90:
        return "brightgreen"
    if pct >= 80:
        return "green"
    if pct >= 70:
        return "yellowgreen"
    if pct >= 60:
        return "yellow"
    if pct >= 50:
        return "orange"
    return "red"


def get_doc_coverage():
    repo_root = os.path.realpath(os.path.join(os.path.dirname(__file__), ".."))
    include_dir = os.path.join(repo_root, "include")
    src_dir = os.path.join(repo_root, "src")

    import shutil
    import tempfile

    if shutil.which("doxygen"):
        doxyfile_in = os.path.join(repo_root, "Doxyfile.in")
        if os.path.exists(doxyfile_in):
            with open(doxyfile_in, "r", encoding="utf-8") as f:
                doxy = f.read()
            with tempfile.TemporaryDirectory() as tmpdir:
                doxy = doxy.replace("@PROJECT_NAME@", "c_cdd")
                doxy = doxy.replace("@PROJECT_VERSION@", "0.0.5")
                doxy = doxy.replace("@CMAKE_SOURCE_DIR@", repo_root)
                doxy = doxy.replace("@PROJECT_SOURCE_DIR@", repo_root)
                doxy = doxy.replace(
                    "OUTPUT_DIRECTORY       = docs",
                    f"OUTPUT_DIRECTORY       = {tmpdir}",
                )
                doxy = doxy.replace(
                    "GENERATE_HTML          = YES",
                    "GENERATE_HTML          = NO\nGENERATE_XML           = YES",
                )
                doxy = doxy.replace(
                    "WARN_AS_ERROR          = YES",
                    "WARN_AS_ERROR          = NO\nQUIET                  = YES",
                )
                doxy_path = os.path.join(tmpdir, "Doxyfile")
                with open(doxy_path, "w", encoding="utf-8") as f:
                    f.write(doxy)
                res = subprocess.run(["doxygen", doxy_path], cwd=tmpdir, capture_output=True, text=True)
                warnings = [
                    line
                    for line in (res.stderr + "\n" + res.stdout).splitlines()
                    if "warning:" in line and "multiple @param" not in line and "too many @param" not in line
                ]
                total_files = 0
                files_with_file_tag = 0
                for root_dir in [include_dir, src_dir]:
                    if not os.path.exists(root_dir):
                        continue
                    for root, _, files in os.walk(root_dir):
                        norm_root = root.replace("\\", "/")
                        if "/tests" in norm_root or "/mocks" in norm_root:
                            continue
                        for file in files:
                            if file.endswith(".h") or file.endswith(".c"):
                                total_files += 1
                                with open(os.path.join(root, file), "r", encoding="utf-8") as fp:
                                    c = fp.read()
                                if "@file" in c or "/**" in c:
                                    files_with_file_tag += 1
                if len(warnings) == 0 and total_files > 0 and files_with_file_tag == total_files:
                    return 100.0
                penalty = len(warnings) + (total_files - files_with_file_tag)
                return max(0.0, round(100.0 - (penalty * 0.5), 1))

    total_funcs = 0
    documented_funcs = 0

    func_pattern = re.compile(
        r"^[a-zA-Z_][a-zA-Z0-9_*\s]*\s+([a-zA-Z_][a-zA-Z0-9_]*)\s*\([^;]*\)\s*;",
        re.MULTILINE,
    )

    for root_dir in [include_dir, src_dir]:
        if not os.path.exists(root_dir):
            continue
        for root, _, files in os.walk(root_dir):
            norm_root = root.replace("\\", "/")
            if "/tests" in norm_root or "/mocks" in norm_root:
                continue
            for file in files:
                if file.endswith(".h") or file.endswith(".c"):
                    with open(os.path.join(root, file), "r", encoding="utf-8") as f:
                        content = f.read()
                        funcs = func_pattern.findall(content)
                        total_funcs += len(funcs)
                        docs = len(re.findall(r"/\*\*[\s\S]*?\*/", content))
                        documented_funcs += docs

    if total_funcs == 0:
        return 100.0
    cov = min(100.0, round((documented_funcs / total_funcs) * 100.0, 1)) if total_funcs > 0 else 100.0
    return cov


def get_test_coverage():
    repo_root = os.path.realpath(os.path.join(os.path.dirname(__file__), ".."))
    import shutil

    if not shutil.which("gcovr"):
        return None

    gcovr_extra = []
    try:
        help_res = subprocess.run(["gcovr", "--help"], capture_output=True, text=True)
        if "--gcov-suspicious-hits-threshold" in (help_res.stdout + help_res.stderr):
            gcovr_extra = ["--gcov-suspicious-hits-threshold", "0"]
    except Exception:
        pass

    build_dirs = ["build_gcc", "build_cov", "build"]

    existing_dirs = [d for d in build_dirs if os.path.isdir(os.path.join(repo_root, d))]
    if not existing_dirs:
        bdir = os.path.join(repo_root, "build_gcc")
        os.makedirs(bdir, exist_ok=True)
        env = os.environ.copy()
        for k in ["GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE"]:
            env.pop(k, None)
        if not env.get("CC") and shutil.which("gcc"):
            env["CC"] = "gcc"
        subprocess.run(
            [
                "cmake",
                repo_root,
                "-DCMAKE_BUILD_TYPE=Debug",
                "-DCMAKE_C_FLAGS=--coverage",
                "-DCMAKE_EXE_LINKER_FLAGS=--coverage",
                "-DBUILD_TESTING=ON",
            ],
            cwd=bdir,
            env=env,
            capture_output=True,
        )
        subprocess.run(["cmake", "--build", "."], cwd=bdir, env=env, capture_output=True)

    for bdir_name in build_dirs:
        bdir = os.path.join(repo_root, bdir_name)
        if not os.path.isdir(bdir):
            continue

        # Look for compiler in CMakeCache.txt
        compiler = None
        cache_path = os.path.join(bdir, "CMakeCache.txt")
        if os.path.exists(cache_path):
            try:
                with open(cache_path, "r", encoding="utf-8", errors="ignore") as f:
                    for line in f:
                        if line.startswith("CMAKE_C_COMPILER:"):
                            compiler = line.split("=", 1)[1].strip()
                            break
            except Exception:
                pass

        candidates = []
        if os.environ.get("GCOV"):
            candidates.append(os.environ["GCOV"])

        if compiler:
            c_basename = os.path.basename(compiler)
            c_dirname = os.path.dirname(compiler)
            if "gcc" in c_basename:
                gcov_name = c_basename.replace("gcc", "gcov")
                if c_dirname:
                    candidates.append(os.path.join(c_dirname, gcov_name))
                candidates.append(gcov_name)
            elif "clang" in c_basename:
                candidates.append("llvm-cov gcov")
                candidates.append("gcov")

        for v in range(20, 9, -1):
            candidates.append(f"gcov-{v}")
            candidates.append(f"/opt/homebrew/bin/gcov-{v}")
            candidates.append(f"/usr/local/bin/gcov-{v}")
        candidates.append("gcov")
        if shutil.which("llvm-cov"):
            candidates.append("llvm-cov gcov")
        if shutil.which("xcrun"):
            candidates.append("xcrun llvm-cov gcov")

        seen = set()
        unique_candidates = []
        for c in candidates:
            if c not in seen:
                seen.add(c)
                unique_candidates.append(c)

        def try_run_gcovr():
            for candidate in unique_candidates:
                base_tool = candidate.split()[0]
                if not os.path.isabs(base_tool) and not shutil.which(base_tool):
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
                cmd.extend(gcovr_extra)

                try:
                    res = subprocess.run(cmd, cwd=bdir, capture_output=True, text=True)
                    if res.returncode == 0:
                        m = re.search(
                            r"lines:\s+([0-9.]+)%\s+\((\d+)\s+out\s+of\s+(\d+)\)",
                            res.stdout,
                        )
                        if m and int(m.group(3)) > 0 and int(m.group(2)) > 0:
                            return float(m.group(1))
                        m_simple = re.search(r"lines:\s+([0-9.]+)%", res.stdout)
                        if m_simple and float(m_simple.group(1)) > 0.0:
                            return float(m_simple.group(1))
                except Exception:
                    pass
            return None

        cov = try_run_gcovr()
        if cov is not None:
            return cov

        # If coverage failed, maybe tests need to be run first
        has_run = False
        if shutil.which("ctest"):
            try:
                res = subprocess.run(
                    ["ctest", "--output-on-failure"],
                    cwd=bdir,
                    capture_output=True,
                )
                if res.returncode == 0:
                    has_run = True
            except Exception:
                pass
        if not has_run:
            test_bin = os.path.join(bdir, "bin", "test_c_cdd")
            if os.path.exists(test_bin):
                try:
                    subprocess.run([test_bin], cwd=bdir, capture_output=True)
                    has_run = True
                except Exception:
                    pass

        if has_run:
            cov = try_run_gcovr()
            if cov is not None:
                return cov

    return None


def main():
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    target_files = [
        os.path.join(repo_root, "README.md"),
        os.path.join(repo_root, "ARCHITECTURE.md"),
        os.path.join(repo_root, "CAPABILITIES.md"),
    ]

    test_cov = None
    if os.name != "nt":
        try:
            test_cov = get_test_coverage()
        except Exception as e:
            print(f"Coverage calculation failed: {e}")

    doc_cov = get_doc_coverage()

    doc_color = get_color(doc_cov)

    for md_path in target_files:
        if not os.path.exists(md_path):
            continue

        with open(md_path, "r", encoding="utf-8", newline="\n") as f:
            content = f.read()

        if test_cov is not None:
            test_color = get_color(test_cov)
            test_badge = (
                f"[![Test Coverage](https://img.shields.io/badge/Test%20Coverage-{test_cov}%25-{test_color}.svg)](#)"
            )
            test_badge_pattern = r"\[\!\[Test Coverage\]\(.*?\)\]\(.*?\)"
            if re.search(test_badge_pattern, content):
                content = re.sub(test_badge_pattern, test_badge, content)
            else:
                doc_badge_pattern = r"(\[\!\[Doc Coverage\].*?\]\(.*?\)\n?)"
                if re.search(doc_badge_pattern, content):
                    content = re.sub(
                        doc_badge_pattern,
                        r"\1" + test_badge + "\n",
                        content,
                        count=1,
                    )
                elif "[![License]" in content:
                    content = re.sub(
                        r"(\[!\[License\].*?\]\(.*?\)\n?)",
                        r"\1" + test_badge + "\n",
                        content,
                        count=1,
                    )

        doc_badge = f"[![Doc Coverage](https://img.shields.io/badge/Doc%20Coverage-{doc_cov}%25-{doc_color}.svg)](#)"
        doc_badge_pattern = r"\[\!\[Doc Coverage\]\(.*?\)\]\(.*?\)"
        if re.search(doc_badge_pattern, content):
            content = re.sub(doc_badge_pattern, doc_badge, content)
        else:
            if "[![License]" in content:
                content = re.sub(
                    r"(\[!\[License\].*?\]\(.*?\)\n?)",
                    r"\1" + doc_badge + "\n",
                    content,
                    count=1,
                )

        with open(md_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(content)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""中文：没有 x86 宿主编译器时，用仓库自己的 fixture 生成单元，再交给一个可用的交叉 GCC
做编译级检查，并跑计时器语义镜像。不能代替 CI 的运行断言，只证明"编得过"。
English: When no host C compiler exists, rebuild the repository's own fixture units and
compile them with an available cross GCC, plus a timer-semantics mirror. This is compile-level
evidence only; it never replaces the running assertions that CI performs.
SPDX-License-Identifier: Apache-2.0
"""
from __future__ import annotations
import argparse
import importlib.util
import os
import re
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / "tools"
VERIFY = ROOT / "build/_verify"


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def gen_network_route() -> Path:
    """用 network_route_host_test 的 MODEL/抽取/CASES 生成单元。"""
    source = (TOOLS / "network_route_host_test.py").read_text(encoding="utf-8")
    cut = source.index("def main(")
    ns: dict = {"__file__": str(TOOLS / "network_route_host_test.py"), "__name__": "nr_fixture"}
    sys.path.insert(0, str(TOOLS))
    exec(compile(source[:cut], "network_route_host_test.py", "exec"), ns)
    from home_cover_cache_host_test import function
    unit = ns["MODEL"]
    # 符号清单直接取自 fixture 的抽取清单，避免这里再抄一份而与 fixture 脱节。
    # Take the extracted-symbol list from the fixture itself so the two cannot drift apart.
    start = source.index("for name in (")
    names = re.findall(r'"([a-z_][a-z0-9_]*)"', source[start:source.index("):", start)])
    src = ns["SOURCE"]
    for name in names:
        unit += function(name, src) + "\n"
    out = VERIFY / "network_route_unit.c"
    out.write_text(unit + ns["CASES"], encoding="utf-8")
    # 每个错误码都用 #ifndef 兜住：被测单元自己也带一份同名定义且取值不同，
    # 直接重复定义会被 -Werror=macro-redefined 挡下。/ Guard every code with #ifndef: the
    # generated units carry their own copies with different values, and plain redefinition
    # trips -Werror=macro-redefined.
    (VERIFY / "esp_err.h").write_text(
        "#pragma once\ntypedef int esp_err_t;\n"
        "#ifndef ESP_OK\n#define ESP_OK 0\n#endif\n"
        "#ifndef ESP_ERR_NOT_FOUND\n#define ESP_ERR_NOT_FOUND -1\n#endif\n"
        "#ifndef ESP_ERR_INVALID_ARG\n#define ESP_ERR_INVALID_ARG -2\n#endif\n"
        "#ifndef ESP_ERR_INVALID_STATE\n#define ESP_ERR_INVALID_STATE -3\n#endif\n"
        "#ifndef ESP_ERR_NO_MEM\n#define ESP_ERR_NO_MEM -4\n#endif\n"
        "#ifndef ESP_ERR_TIMEOUT\n#define ESP_ERR_TIMEOUT -5\n#endif\n"
        "#ifndef ESP_ERR_NOT_SUPPORTED\n#define ESP_ERR_NOT_SUPPORTED -6\n#endif\n"
        "#ifndef ESP_ERR_INVALID_RESPONSE\n#define ESP_ERR_INVALID_RESPONSE -7\n#endif\n",
        encoding="utf-8")
    return out


def gen_time_service() -> list[Path]:
    """用 time_service_host_test 的四个单元字符串生成源码。"""
    path = TOOLS / "time_service_host_test.py"
    source = path.read_text(encoding="utf-8")
    cut = source.index("with tempfile.TemporaryDirectory")
    ns: dict = {"__file__": str(path), "__name__": "clock_fixture"}
    sys.path.insert(0, str(TOOLS))
    exec(compile(source[:cut], str(path), "exec"), ns)
    out = []
    for name in ("restore", "scheduler", "lease", "ntp"):
        target = VERIFY / ("time_service_" + name + ".c")
        target.write_text(ns[name], encoding="utf-8")
        out.append(target)
    return out


def gen_weather_stubs() -> Path:
    """复刻 weather_host_test 的桩头生成（不运行测试本体）。"""
    source = (TOOLS / "weather_host_test.py").read_text(encoding="utf-8")
    work = VERIFY / "weather_work"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    start = source.index('    shutil.copytree(ROOT / "tools/ota_stubs", work / "stubs")')
    first = source.index("\n", start) + 1
    end = source.index('    binary = work / "service"')
    body = source[first:end]
    code = "".join(line[4:] if line.startswith("    ") else line for line in body.splitlines(True))
    shutil.copytree(ROOT / "tools/ota_stubs", work / "stubs")
    ns = {"ROOT": ROOT, "work": work, "shutil": shutil, "Path": Path, "stubs": work / "stubs"}
    exec(compile(code, "weather_stubs", "exec"), ns)
    posix = VERIFY / "posix_stubs"
    posix.mkdir(exist_ok=True)
    (posix / "netdb.h").write_text(
        "#pragma once\nstruct addrinfo { int ai_family, ai_socktype, ai_protocol; };\n"
        "struct hostent { char *h_name; char **h_addr_list; };\n"
        "struct hostent *gethostbyname(const char *name);\n"
        "int getaddrinfo(const char *node, const char *service, const void *hints, void **res);\n"
        "void freeaddrinfo(void *res);\n"
        "#define EAI_FAIL -4\n#define EAI_MEMORY -10\n#define EAI_NONAME -2\n#define EAI_AGAIN -3\n",
        encoding="utf-8")
    return work


def gen_ota_stubs() -> Path:
    """复刻 ota_auto_host_test 的空头桩。"""
    work = VERIFY / "ota_work"
    work.mkdir(parents=True, exist_ok=True)
    for header in ("settings.h", "device_power.h", "wifi_transfer.h", "esp_timer.h", "nvs.h"):
        (work / header).write_text("#pragma once\n", encoding="utf-8")
    (work / "esp_err.h").write_text("#pragma once\ntypedef int esp_err_t;\n#define ESP_OK 0\n", encoding="utf-8")
    return work


# 每个单元：源文件 + 额外参数；警告口径与 CI 的 cc 一致（-Wall -Wextra -Werror）。
# 少数 fixture 自身的桩写法会触发 CI 也不在意的告警（单行 if + 语句），这里显式关掉。
# 依赖仓库外生成的 cJSON 头（managed_components 由 IDF 组件管理器拉取，未拉取时不存在）。
# Units that need the generated cJSON header; without managed_components they are skipped, not failed.
CJSON_HEADER = ROOT / "managed_components/espressif__cjson/cJSON/cJSON.h"

CASES = [
    ("network_route", ["build/_verify/network_route_unit.c"],
     ["-std=gnu11", "-Ibuild/_verify", "-Imain/services", "-Imain/services/cellular",
      "-Imain/ota", "-Icomponents/wifi_transfer/include"]),
    ("transfer_wifi", ["tools/transfer_wifi_host_test.c"],
     ["-std=gnu11", "-Imanaged_components/espressif__cjson/cJSON",
      "-Icomponents/wifi_transfer", "-Icomponents/wifi_transfer/include"]),
    ("transfer_ui", ["tools/transfer_ui_host_test.c"],
     ["-std=gnu11", "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-but-set-variable",
      "-Wno-misleading-indentation", "-Itools/transfer_ui_stubs", "-Imain/services", "-Imain/apps",
      "-Imain/app", "-Imain/ui", "-Imain/settings", "-Imain/display",
      "-Icomponents/wifi_transfer/include"]),
    ("ota_auto", ["tools/ota_auto_host_test.c"],
     ["-std=c11", "-Ibuild/_verify/ota_work", "-Imain/ota"]),
    ("time_restore", ["build/_verify/time_service_restore.c"],
     ["-std=c11", "-Wno-unused-function", "-Wno-unused-variable", "-Ibuild/_verify"]),
    ("time_scheduler", ["build/_verify/time_service_scheduler.c"],
     ["-std=c11", "-Wno-unused-function", "-Wno-unused-variable", "-Ibuild/_verify"]),
    ("time_lease", ["build/_verify/time_service_lease.c"],
     ["-std=c11", "-Wno-unused-function", "-Wno-unused-variable", "-Ibuild/_verify"]),
    ("time_ntp", ["build/_verify/time_service_ntp.c"],
     ["-std=c11", "-Wno-unused-function", "-Wno-unused-variable", "-Ibuild/_verify"]),
    ("weather", ["tools/weather_service_host_test.c"],
     ["-std=gnu11", "-Wno-deprecated-declarations", "-Wno-misleading-indentation",
      "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-but-set-variable",
      "-Ibuild/_verify/posix_stubs", "-Ibuild/_verify/weather_work/stubs", "-Imain/services",
      "-Icomponents/restore_nvs/include",
      "-Imain/time", "-Imain/ota", "-Itools", "-Imanaged_components/espressif__cjson/cJSON"]),
]


def resolve_cc(spec: str) -> list[str]:
    """把 --cc 解析成命令列表；首项按 PATH 解析。找不到时返回空列表（调用方按跳过处理）。
    Parse --cc into a command list, resolving the first token on PATH; empty means unavailable."""
    # Windows 下 shlex 的 POSIX 模式会吃掉反斜杠，把 C:\...\python.exe 切成碎片；
    # 因此 Windows 用非 POSIX 模式，再手工去掉外层引号。
    # POSIX splitting eats Windows backslashes, shattering C:\...\python.exe; use non-POSIX
    # splitting on Windows and strip the surrounding quotes by hand.
    try:
        tokens = shlex.split(spec, posix=(os.name != "nt"))
    except ValueError:
        tokens = spec.split()
    tokens = [token.strip('"') for token in tokens if token.strip('"')]
    if not tokens:
        return []
    head = shutil.which(tokens[0]) or (tokens[0] if Path(tokens[0]).exists() else "")
    if not head:
        return []
    return [head, *tokens[1:]]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", required=True, help="可用的 C 编译器（本机可为交叉 GCC）")
    parser.add_argument("--skip-mirror", action="store_true")
    parser.add_argument("--run", action="store_true",
                        help="把单翻译单元的用例编成可执行文件并真的跑起来（需要该编译器能产出本机程序）")
    args = parser.parse_args()
    compiler = resolve_cc(args.cc)
    if not compiler:
        # 本机没有宿主编译器：只跑语义镜像，并声明编译证据缺失。
        # No host compiler here: run the mirror only and report the missing compile evidence.
        print(f"SKIP compile checks: no usable compiler named '{args.cc}'")
        if not args.skip_mirror:
            mirror = VERIFY / "timer_reset_mirror.py"
            if mirror.exists():
                proc = subprocess.run([sys.executable, str(mirror)], cwd=ROOT, capture_output=True, text=True)
                print(("PASS " if proc.returncode == 0 else "FAIL ") + "timer-reset mirror")
                print((proc.stdout or proc.stderr).strip())
                return proc.returncode
        return 0
    args.cc = compiler
    VERIFY.mkdir(parents=True, exist_ok=True)
    have_cjson = CJSON_HEADER.exists()
    if not have_cjson:
        print("SKIP transfer_wifi / weather: cJSON header missing (managed_components not fetched)")
    gen_network_route()
    gen_time_service()
    gen_weather_stubs()
    gen_ota_stubs()
    # 能独立成程序并跑断言的用例（weather 需要 cJSON 等多文件链接，只做编译检查）。
    # Units that can be linked standalone and executed; weather needs extra link inputs and
    # therefore stays compile-only.
    RUNNABLE = {"network_route", "time_scheduler", "time_lease", "time_ntp"}
    # clang 系编译器对 fixture 里的 long/unsigned 比较报 -Wsign-compare，gcc（CI 的 cc）不报；
    # 这是方言差异而非被测代码问题，因此只在 clang 系上关掉该诊断，并在输出中注明。
    # clang flags fixture-only sign comparisons that gcc (CI's cc) accepts; suppress just that
    # diagnostic for clang-family compilers and say so in the output.
    extra_clang = []
    probe = subprocess.run([*compiler, "--version"], capture_output=True, text=True)
    if "clang" in (probe.stdout + probe.stderr).lower():
        extra_clang = ["-Wno-sign-compare"]
        print("NOTE clang-family compiler: adding -Wno-sign-compare for fixture-only comparisons")
    failures = []
    skipped = 0
    ran = 0
    for name, sources, flags in CASES:
        if not have_cjson and name in ("transfer_wifi", "weather"):
            skipped += 1
            continue
        obj = VERIFY / f"{name}.o"
        cmd = [*compiler, "-c", "-Wall", "-Wextra", "-Werror", *extra_clang, *flags, *sources, "-o", str(obj)]
        proc = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
        status = "PASS" if proc.returncode == 0 else "FAIL"
        print(f"{status} compile {name}")
        if proc.returncode != 0:
            failures.append(name)
            print((proc.stderr or proc.stdout).strip()[:2000])
            continue
        if not args.run or name not in RUNNABLE:
            continue
        binary = VERIFY / f"{name}.exe"
        build = subprocess.run([*compiler, "-Wall", "-Wextra", "-Werror", *extra_clang, *flags, *sources,
                                "-o", str(binary)], cwd=ROOT, capture_output=True, text=True)
        if build.returncode != 0:
            print(f"FAIL link {name}")
            failures.append(name)
            print((build.stderr or build.stdout).strip()[:1500])
            continue
        exec_run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True)
        if exec_run.returncode != 0:
            print(f"FAIL run {name}")
            failures.append(name)
            print((exec_run.stdout + exec_run.stderr).strip()[:1500])
            continue
        ran += 1
        print(f"PASS run {name}: {(exec_run.stdout or '').strip().splitlines()[-1] if exec_run.stdout.strip() else 'ok'}")
    if not args.skip_mirror:
        mirror = VERIFY / "timer_reset_mirror.py"
        if mirror.exists():
            proc = subprocess.run([sys.executable, str(mirror)], cwd=ROOT, capture_output=True, text=True)
            print(("PASS " if proc.returncode == 0 else "FAIL ") + "timer-reset mirror")
            print((proc.stdout or proc.stderr).strip())
            if proc.returncode != 0:
                failures.append("timer_reset_mirror")
    print("summary: %d compile/mirror checks, %d executed, %d skipped, %d failed" %
          (len(CASES) + 1, ran, skipped, len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())

"""离线验证音源和解码，凭据只用测试数据。/ Offline provider and audio tests with synthetic credentials."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from run_reader_baseline import toolchain

with tempfile.TemporaryDirectory(prefix="mogo-tts-") as tmp:
    work = Path(tmp)
    env, compiler = toolchain(work)
    flags = compiler + [
        "-std=gnu17", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
        "-Wall", "-Wextra", "-Werror", "-I" + tmp, "-Itools/ota_stubs", "-Imain/services",
        "-Imain/services/tts", "main/services/tts/tts_audio.c",
        "main/services/tts/tts_speed.c", "main/services/tts/tts_text.c"]
    json_dir = "managed_components/espressif__cjson/cJSON"
    # 只对上游 cJSON 的旧版格式化调用放宽弃用警告。/ Scope the legacy sprintf exception to upstream cJSON.
    obj = work / "cjson.o"
    subprocess.run(flags[:-3] + ["-Wno-deprecated-declarations", "-c", json_dir + "/cJSON.c", "-o", obj],
                   cwd=ROOT, env=env, check=True, timeout=25)
    key_file = str(work / "mimo.key")
    key_tmp = str(work / "mimo.key.tmp")
    for name, extra in (
        ("audio", ["-lm"]),
        ("session", ["-Icomponents/board_support/include", "-pthread", "main/services/tts/tts.c"]),
        ("provider", [
            "-DCONFIG_MBEDTLS_DYNAMIC_BUFFER=1",
            f'-DTTS_KEY_FILE_PATH="{key_file}"',
            f'-DTTS_KEY_TMP_PATH="{key_tmp}"',
            "-I" + json_dir, str(obj), "main/services/tts/tts_provider.c",
        ]),
    ):
        exe = work / name
        includes = ["-Itools/tts/stubs"] if name == "session" else []
        subprocess.run(compiler + includes + flags[len(compiler):] + extra + ["tools/tts/" + name + "_test.c", "-o", exe],
                       cwd=ROOT, env=env, check=True, timeout=25)
        subprocess.run([exe], env=env, check=True, timeout=25)

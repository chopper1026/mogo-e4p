#!/usr/bin/env python3
"""用 IDF 自带 PSA 软件后端测试真实验签路径。/ Test the firmware verifier against IDF's software PSA implementation."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PSA = Path(os.environ['IDF_PATH']) / 'components/mbedtls/mbedtls/tf-psa-crypto'
BUILD = ROOT / 'build/theme-release-host'
BUILD.mkdir(parents=True, exist_ok=True)
# ESP 增补头在宿主无硬件入口；复用上游私有声明。/ Map ESP port aliases to the unmodified software declarations.
for header in ('bignum', 'ecp'):
    path = BUILD / f'compat/mbedtls/{header}.h'
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(f'#include "mbedtls/private/{header}.h"\n')
env = dict(os.environ, CC=os.environ.get('CC') or shutil.which('cc'))
flags = f'-fsanitize=address,undefined -I{BUILD}/compat'
subprocess.run(['cmake', '-G', 'Ninja', '-S', PSA, '-B', BUILD, '-DENABLE_TESTING=OFF',
                '-DENABLE_PROGRAMS=OFF', '-DGEN_FILES=OFF', f'-DCMAKE_C_FLAGS={flags}'], env=env, check=True)
subprocess.run(['cmake', '--build', BUILD], check=True)
# Python cryptography 由 IDF 环境提供；独立实现生成临时签名向量。/ IDF's Python cryptography produces independent, ephemeral test vectors.
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils
key = ec.generate_private_key(ec.SECP256R1())
point = key.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
def signed(schema, version, catalog, packs):
    data = json.dumps(dict(schema=schema, version=version, issued=1800000000, expires=1800086400,
                           catalog=hashlib.sha256(catalog).hexdigest(), packs=packs)).encode()
    r, s = utils.decode_dss_signature(key.sign(data, ec.ECDSA(hashes.SHA256())))
    return f'{r:064x}{s:064x}\n'.encode() + data

with tempfile.TemporaryDirectory() as tmp:
    wire = Path(tmp) / 'index'
    wire.write_bytes(signed('mogo-theme-v1', 123, b'catalog', {'city': hashlib.sha256(b'city').hexdigest()}))
    weather = Path(tmp) / 'weather-index'
    weather.write_bytes(signed('mogo-weather-bg-v1', 9, b'weather', {}))
    nav = Path(tmp) / 'nav-index'
    nav.write_bytes(signed('mogo-nav-bg-v1', 45, b'nav-cat', {'mogo_nav_bar': hashlib.sha256(b'mogo_nav_bar').hexdigest()}))
    nav_empty = Path(tmp) / 'nav-empty-index'
    nav_empty.write_bytes(signed('mogo-nav-bg-v1', 46, b'nav-empty', {}))
    cjson = ROOT / 'managed_components/espressif__cjson/cJSON'
    subprocess.run(['cc','-std=c11','-fsanitize=address,undefined','-Wno-deprecated-declarations',
                    '-I'+str(PSA/'include'),'-I'+str(PSA/'drivers/builtin/include'),'-I'+str(HERE),'-I'+str(cjson),'-Imain/services',
                    HERE/'check.c', ROOT/'main/services/theme_bg_release.c',ROOT/'main/services/theme_bg_model.c',
                    cjson/'cJSON.c',BUILD/'core/libtfpsacrypto.a','-lm','-o',Path(tmp)/'test'],cwd=ROOT,check=True)
    subprocess.run([Path(tmp)/'test',wire, point.hex(), weather, nav, nav_empty],check=True)
    # 只抽取纯选线边界；实际 HTTP 与硬件联网另验。/ Isolate routing decisions; transport requires separate device acceptance.
    service = (ROOT / 'main/services/theme_bg_service.c').read_text()
    (Path(tmp) / 'route_impl.inc').write_text(service[service.index('static bool switch_to_mirror('):
                                                     service.index('static bool download_item_once(')])
    subprocess.run(['cc', '-std=c11', '-Wall', '-Werror', '-fsanitize=address,undefined',
                    '-Imain/services', '-I'+tmp, HERE/'route.c', '-o', Path(tmp)/'route'], cwd=ROOT, check=True)
    subprocess.run([Path(tmp)/'route'], check=True)

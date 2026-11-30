#!/usr/bin/env bash
# 宿主测试使用固定 IDF 自带的 PSA 实现；仅适配宿主头文件路径。/ Exercise IDF's own PSA implementation on the host; adapt host-only include paths.
set -euo pipefail
: "${IDF_PATH:?activate the fixed ESP-IDF v6.1 environment first}"
: "${CC:?run with tools/run_reader_baseline.py and the verified host compiler}"
D="$PWD/build/sync-host-crypto"; S="$D/shim"; T="$IDF_PATH/components/mbedtls/mbedtls/tf-psa-crypto"
mkdir -p "$S/lwip" "$S/mbedtls"
printf '#ifndef MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS\n#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS\n#endif\n#include "mbedtls/private/bignum.h"\n' > "$S/mbedtls/bignum.h"
printf '#include "mbedtls/private/ecp.h"\n' > "$S/mbedtls/ecp.h"
printf '#pragma once\n#include <arpa/inet.h>\n' > "$S/lwip/def.h"
cmake -S "$T" -B "$D" -G Ninja -DCMAKE_C_COMPILER="$CC" -DCMAKE_C_FLAGS="-I$S" -DGEN_FILES=OFF -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF
cmake --build "$D" --parallel 4
"$CC" -std=gnu11 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all \
    -I"$S" -Imain/services -I"$T/include" -I"$T/drivers/builtin/include" \
    tools/read_sync_pair_host_test.c main/services/read_sync_secure.c "$D/core/libtfpsacrypto.a" -o "$D/test-pair"
"$D/test-pair"

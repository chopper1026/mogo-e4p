#!/usr/bin/env python3
"""在 CI 断网复验发布归档，本地核对回执。/ Replay the archive offline in CI and verify its receipt locally."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

from release_fetch import ROOT, extract, require, sha

WORKSPACE = '/__w/mogo-e4p/mogo-e4p'


def identity(inputs, image, source, workflow, run_id, artifact_id, archive_sha, candidate):
    require(re.fullmatch('espressif/idf@sha256:[a-f0-9]{64}', image)
            and all(re.fullmatch('[a-f0-9]{40}', s) for s in (source, workflow))
            and all(re.fullmatch('[a-f0-9]{64}', s) for s in (archive_sha, candidate))
            and all(type(n) is int and n > 0 for n in (run_id, artifact_id)), 'Invalid relink identity')
    env = (inputs / 'build/relink-environment.txt').read_text().splitlines()
    require(env[:3] == ['workspace='+WORKSPACE, 'idf_path=/opt/esp/idf', 'container=espressif/idf:v6.1']
            and re.fullmatch('[a-f0-9]{40}', env[-1]), 'Unexpected build environment')
    return dict(sourceCommit=source, workflowCommit=workflow, officialRunId=run_id, artifactId=artifact_id,
                candidateSha256=candidate, distributionArchiveSha256=archive_sha, container=image,
                idfCommit=env[-1], elfSha256=sha(inputs / 'build/Read_Pico.elf'))


def verify_receipt(base, run, meta, artifact):
    validation = json.loads((base/'official-build/validation-provenance.json').read_text())
    require(validation['sourceCommit'] == meta['commit'] and validation['workflowCommit'] == run['headSha']
            and validation['verifiedAfterTests'] is True, 'Host validation identity mismatch')
    expected = identity(base/'official-relink', run['image'], meta['commit'], run['headSha'], run['databaseId'],
                        artifact['id'], artifact['digest'].removeprefix('sha256:'), validation['candidateSha256'])
    receipt = json.loads((base/'official-build/relink-receipt.json').read_text())
    require(receipt == dict(expected, relinkedElfSha256=expected['elfSha256'], matches=True)
            and receipt['matches'] is True, 'Invalid CI relink receipt')
    return receipt


def replay(archive, image, source, workflow, run_id, artifact_id, archive_sha, candidate):
    require(sha(archive) == archive_sha, 'Relink archive digest mismatch')
    with tempfile.TemporaryDirectory(dir=archive.parent) as tmp:
        work = Path(tmp) / 'work'
        inputs = Path(tmp) / 'inputs'
        extract(archive, inputs)
        proof = identity(inputs, image, source, workflow, run_id, artifact_id, archive_sha, candidate)
        src = Path(tmp) / 'source.tar'
        subprocess.run(['git', 'archive', '-o', str(src), source], cwd=ROOT, check=True, timeout=30)
        with tarfile.open(src) as tf:
            tf.extractall(work, filter='data')
        shutil.copytree(inputs, work, dirs_exist_ok=True)
        # 仅挂载标签源码及已核对的归档，不挂载凭据或构建缓存。/ Mount only tagged sources and verified inputs.
        cmd = ['docker', 'run', '--rm', '--network', 'none', '--platform', 'linux/amd64', '--pull', 'never',
               '--mount', f'type=bind,src={work},dst={WORKSPACE}', '-w', WORKSPACE, '--entrypoint', '/bin/bash',
               image, '-ec', f'''. "$IDF_PATH/export.sh"
test "$(git -c safe.directory="$IDF_PATH" -C "$IDF_PATH" rev-parse HEAD)" = {proof['idfCommit']}
cd build
rm Read_Pico.elf
bash relink-command.sh''']
        subprocess.run(cmd, check=True, timeout=120)
        actual = sha(work / 'build/Read_Pico.elf')
        require(actual == proof['elfSha256'], 'ELF mismatch')
        return dict(proof, relinkedElfSha256=actual, matches=True)


if __name__ == '__main__':
    env = os.environ
    result = replay(Path(env['RUNNER_TEMP'])/'official-relink.zip', env['RELEASE_IDF_IMAGE'], env['SOURCE_COMMIT'],
                    env['GITHUB_SHA'], int(env['GITHUB_RUN_ID']), int(env['RELINK_ID']),
                    env['RELINK_DIGEST'].removeprefix('sha256:'), env['CANDIDATE_SHA256'])
    with open(env['GITHUB_OUTPUT'], 'a') as output:
        print('receipt=' + json.dumps(result, separators=(',', ':')), file=output)

"""Switch the existing cloud runner from its v1.5.0 checkout to v1.5.3."""
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NX = ROOT / 'nx2apple'
COMMIT = 'f1d578f707cefb2f61e1bc5e77aa1a2004441acd'
TARGET = 'ci/build_games_v153.py'


def run(*args):
    subprocess.run(args, check=True)


def main():
    mode = 'bananza'
    os.environ['BUILD_GAME'] = mode
    for attempt in range(3):
        fetched = subprocess.run(['git', '-C', str(NX), 'fetch', '--depth', '1', 'origin', COMMIT])
        if fetched.returncode == 0:
            break
        if attempt == 2:
            raise RuntimeError('Unable to fetch the pinned NX2Apple v1.5.3 source after three attempts')
        time.sleep(10 * (attempt + 1))
    run('git', '-C', str(NX), 'checkout', '--detach', COMMIT)
    shutil.rmtree(NX / 'engine')
    run(sys.executable, str(NX / 'tools/engine.py'), 'sync')
    if mode == 'bananza':
        script = 'ci/build_bananza_v153.py'
    elif mode == 'shell':
        script = 'ci/build_shell_v153.py'
    else:
        script = TARGET
    run(sys.executable, str(ROOT / script))


if __name__ == '__main__':
    main()

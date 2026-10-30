#!/usr/bin/env python3
"""Run authserver and worldserver in the foreground on Windows, macOS or Linux."""

import argparse
import os
from pathlib import Path
import signal
import subprocess
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server-root', required=True, type=Path)
    args = parser.parse_args()
    root = args.server_root.resolve()
    suffix = '.exe' if os.name == 'nt' else ''
    commands = []
    for name in ('authserver', 'worldserver'):
        executable = root / 'bin' / (name + suffix)
        config = root / 'etc' / (name + '.conf')
        if not executable.is_file() or not config.is_file():
            raise SystemExit('Missing executable or configuration: ' + name)
        commands.append([str(executable), '-c', str(config)])
    processes = []
    result = 0
    try:
        for index, command in enumerate(commands):
            options = {'creationflags': subprocess.CREATE_NEW_PROCESS_GROUP} if os.name == 'nt' else {}
            processes.append(subprocess.Popen(command, cwd=root,
                                               stdin=subprocess.DEVNULL if index == 0 else None,
                                               **options))
        print('Servers running. Use the world console, or Ctrl+C to request shutdown.', flush=True)
        while all(process.poll() is None for process in processes):
            time.sleep(0.5)
        result = next((process.returncode for process in processes if process.returncode is not None), 0)
    except KeyboardInterrupt:
        pass
    finally:
        for process in reversed(processes):
            if process.poll() is None:
                try:
                    process.send_signal(signal.CTRL_BREAK_EVENT if os.name == 'nt' else signal.SIGTERM)
                except ProcessLookupError:
                    pass
        for process in processes:
            try:
                process.wait(timeout=60)
            except subprocess.TimeoutExpired:
                print(f'Process {process.pid} is still shutting down; inspect its console.')
    return result


if __name__ == '__main__':
    raise SystemExit(main())

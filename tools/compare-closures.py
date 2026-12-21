# SPDX-License-Identifier: GPL-2.0-only
"""Show the changes between two built system and application profiles."""
from pathlib import Path
import subprocess as sp
import sys


def show_changes(old, new):
    """Compare the selected generation and active apps to the exact built outputs."""
    for key, label in (('system', 'System'), ('apps', 'Applications')):
        print(label, flush=True)
        if old[key] == new[key]:
            print('  Unchanged', flush=True)
            continue
        print(' ', Path(old[key]).name, '→', Path(new[key]).name, flush=True)
        result = sp.run(['nix', 'store', 'diff-closures', old[key], new[key]],
                        text=True, stdout=sp.PIPE, check=True)
        print(result.stdout.rstrip() or '  Outputs changed without a reported version or size difference', flush=True)


if __name__ == '__main__':
    if len(sys.argv) != 5:
        sys.exit('Usage: compare-closures.py OLD_SYSTEM NEW_SYSTEM OLD_APPS NEW_APPS')
    _, old, new, apps, updated = sys.argv
    show_changes(dict(system=old, apps=apps), dict(system=new, apps=updated))

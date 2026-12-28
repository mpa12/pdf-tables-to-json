"""Report line coverage for the library and CLI tools in the coverage image."""

import json
from pathlib import Path
import subprocess
import sys


sources = (Path.cwd() / 'src', Path.cwd() / 'apps')
notes = list(Path('/build').rglob('*.gcno'))
hits = {}
with subprocess.Popen(['gcov', '--json-format', '--stdout', *notes], stdout=subprocess.PIPE) as gcov:
    for record in gcov.stdout:
        report = json.loads(record)
        for source in report['files']:
            path = (Path(report['current_working_directory']) / source['file']).resolve()
            if not any(path.is_relative_to(folder) for folder in sources):
                continue
            # Headers and template instantiations can appear in multiple reports.
            for line in source['lines']:
                key = (path, line['line_number'])
                hits[key] = hits.get(key, False) or line['count'] > 0
    if gcov.wait():
        sys.exit('gcov failed')

if not hits:
    sys.exit('No executable lines found in src/ or apps/')
covered = sum(hits.values())
print(f'Covered {covered} of {len(hits)} executable lines', file=sys.stderr)
print(f'{100 * covered / len(hits):.1f}%')

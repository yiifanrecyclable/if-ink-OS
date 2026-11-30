#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 mindreset
# SPDX-License-Identifier: Apache-2.0
"""Run the shelf and reader controls against the native simulator and host regressions."""
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]


def main():
    subprocess.run(['bash', 'tools/simulator/build.sh'], cwd=ROOT, check=True)
    tests = (
        'test_shelf_index_ui.py',
        'test_shelf_document_demand.py',
        'test_shelf_progress_reuse.py',
        'test_files_books_batch.py',
        'test_reader_controls.py',
        'test_reader_headers.py',
        'test_reader_present_typography.py',
        'test_reader_landscape.py',
        'test_reader_bookmarks.py',
        'test_reader_records.py',
        'test_sleep_save_failure.py',
    )
    for test in tests:
        subprocess.run([sys.executable, f'tools/{test}'], cwd=ROOT, check=True)


if __name__ == '__main__':
    main()

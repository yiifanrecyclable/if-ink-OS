#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the current OTA progress, dual-channel selection, and reader-header checks."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
for script in ("test_online_update_progress.py", "test_online_update_ui.py", "test_reader_headers.py"):
    subprocess.run([sys.executable, str(ROOT / "tools" / script)], cwd=ROOT, check=True)

"""Shared entry point for repository test modules."""
from pathlib import Path
import sys

TESTS = Path(__file__).resolve().parent
ROOT = TESTS.parent

# Repository tools import their siblings as standalone modules.
scripts = str(ROOT / "scripts")
if scripts not in sys.path:
    sys.path.insert(0, scripts)

"""Run the Meow-owned inventory using the repository's shared verification engine."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support import runner

if __name__ == '__main__':
    runner.INVENTORY = Path(__file__).with_name('test_inventory.json')
    raise SystemExit(runner.main())

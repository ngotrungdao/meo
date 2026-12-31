"""Run the shared package tool's owned inventory."""
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT))
from tests.support import runner
runner.INVENTORY=ROOT/"tools/packages/tests/test_inventory.json"
if __name__=="__main__":raise SystemExit(runner.main())

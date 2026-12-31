"""Build/install the shared package tool using an explicitly selected qualified Meo."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--pin",type=Path,help="shared qualified compiler pin metadata")
    parser.add_argument("--candidate", action="store_true", help="qualify explicit development compiler before its pin promotion")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    host = "windows-x64" if os.name == "nt" else "macos-arm64" if platform.system() == "Darwin" else "linux-x64"
    env=os.environ.copy()
    if not args.candidate:
        if not args.pin: parser.error("--pin is required outside explicit candidate qualification")
        pin = json.loads(args.pin.read_text())["hosts"][host]
        sys.path.insert(0,str(ROOT/"scripts"))
        from bootstrap_seed import verify_seed
        from compiler_fingerprint import fingerprint
        if pin["compiler_inputs"]!=fingerprint(ROOT):raise RuntimeError("qualify and refresh the shared compiler pin")
        env=verify_seed(compiler,pin)
    subprocess.run([compiler,"build","--locked","--offline"],cwd=ROOT/"tools/packages",env=env,check=True)
    built=ROOT/"tools/packages/build"/("meopackage.exe" if os.name=="nt" else "meopackage")
    if args.output:
        output=args.output.resolve();output.parent.mkdir(parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=".package-install-",dir=output.parent) as directory:
            staged=Path(directory)/output.name;shutil.copy2(built,staged);os.replace(staged,output)
        receipt={"schema":1,"protocol":1,"compiler_sha256":hashlib.sha256(compiler.read_bytes()).hexdigest(),"tool_sha256":hashlib.sha256(output.read_bytes()).hexdigest()}
        output.with_suffix(output.suffix+".json").write_text(json.dumps(receipt,indent=2)+"\n")
        print("PASS installed shared package tool",output)

if __name__ == "__main__":
    main()

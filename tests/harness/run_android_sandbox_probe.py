#!/usr/bin/env python3
"""Probe generated Vo4 code inside a disposable Android application sandbox."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import time
import uuid
import zipfile


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("ndk", "sdk", "java-home", "adb", "serial"):
        parser.add_argument("--" + argument, required=True)
    parser.add_argument("--compiler", type=Path)
    parser.add_argument("--build-tools-version", default="36.0.0")
    parser.add_argument("--platform", default="android-35")
    parser.add_argument("--abi", choices=("x86_64", "arm64-v8a"))
    bundles = parser.add_mutually_exclusive_group()
    bundles.add_argument("--library-bundle", type=Path,
                         help="Use a calculator C library bundle instead of generated executable code")
    bundles.add_argument("--stock-library-bundle", type=Path,
                         help="Use the stock example C library bundle")
    args = parser.parse_args()
    if not args.library_bundle and not args.stock_library_bundle and not args.compiler:
        parser.error("--compiler is required without a library bundle")
    sdk, ndk, java = Path(args.sdk).resolve(), Path(args.ndk).resolve(), Path(args.java_home).resolve()
    compiler = args.compiler.resolve() if args.compiler else None
    adb = Path(args.adb).resolve()
    host = "windows-x86_64" if os.name == "nt" else "linux-x86_64"
    exe = ".exe" if os.name == "nt" else ""
    batch = ".bat" if os.name == "nt" else ""
    build = sdk / "build-tools" / args.build_tools_version
    android_jar = sdk / "platforms" / args.platform / "android.jar"
    clang = ndk / "toolchains" / "llvm" / "prebuilt" / host / "bin" / ("clang" + exe)
    environment = dict(os.environ, JAVA_HOME=str(java))
    environment["PATH"] = str(java / "bin") + os.pathsep + environment.get("PATH", "")

    def run(*command):
        result = subprocess.run([str(x) for x in command], env=environment,
                                capture_output=True, text=True, timeout=120)
        if result.returncode:
            raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
        return result.stdout.strip()

    device = (adb, "-s", args.serial)
    primary_abi = run(*device, "shell", "getprop", "ro.product.cpu.abi")
    supported_abis = run(*device, "shell", "getprop", "ro.product.cpu.abilist").split(",")
    abi = args.abi or primary_abi
    if abi not in supported_abis:
        raise RuntimeError(f"Android device does not advertise ABI {abi}: {supported_abis}")
    arch = {"x86_64": "x86_64", "arm64-v8a": "aarch64"}.get(abi)
    if arch is None:
        raise RuntimeError(f"Unsupported Android device ABI: {abi}")
    package = "org.vo4.probe.p" + uuid.uuid4().hex
    jni_symbol = "Java_" + package.replace(".", "_") + "_ProbeActivity_runVo4"
    with tempfile.TemporaryDirectory(prefix="vo4-android-app-") as directory:
        root = Path(directory)
        manifest, activity, shim = root / "AndroidManifest.xml", root / "ProbeActivity.java", root / "shim.c"
        manifest.write_text(
            f'<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="{package}">'
            '<uses-sdk android:minSdkVersion="35" android:targetSdkVersion="35"/>'
            '<application android:debuggable="true" android:extractNativeLibs="true" '
            'android:label="Vo4 sandbox probe">'
            '<activity android:name=".ProbeActivity" android:exported="true"/>'
            '</application></manifest>', encoding="utf-8")
        library_name = "calculator" if args.library_bundle else "stock" if args.stock_library_bundle else None
        load_library = f'System.loadLibrary("{library_name}"); ' if library_name else ''
        activity.write_text(f"""\
package {package};
import android.app.Activity;
import android.os.Bundle;
import java.io.File;
import java.io.FileOutputStream;

public class ProbeActivity extends Activity {{
    static {{ {load_library}System.loadLibrary("vo4sandbox"); }}
    private static native int runVo4(String directory);
    public void onCreate(Bundle state) {{
        super.onCreate(state);
        try {{
            int result = runVo4(getFilesDir().getAbsolutePath());
            try (FileOutputStream output = new FileOutputStream(new File(getFilesDir(), "status"))) {{
                output.write(Integer.toString(result).getBytes("UTF-8"));
            }}
        }} catch (Exception error) {{
            throw new RuntimeException(error);
        }}
        finish();
    }}
}}
""", encoding="utf-8")
        shim.write_text(f"""\
#include <jni.h>
#include <unistd.h>
int vo4_probe_main(void);
JNIEXPORT jint JNICALL {jni_symbol}(JNIEnv *env, jclass type, jstring directory) {{
    (void)type;
    const char *path = (*env)->GetStringUTFChars(env, directory, 0);
    if (!path) return -1;
    int status = chdir(path);
    (*env)->ReleaseStringUTFChars(env, directory, path);
    return status ? -2 : vo4_probe_main();
}}
""", encoding="utf-8")
        generated, library = root / "program.c", root / "libvo4sandbox.so"
        app = root / "app"
        app.mkdir()
        fixture = app / "main.vo4"
        fixture.write_text("""\
module app; import builtin.filesystem as fs; import builtin.process as p;
void main() {
    fs.writeText("vo4-write-text-example.txt", "Hello, Vo4!");
    try {
        List<string> s_args = new List<string>();
        p.ChildProcess s_child = new p.ChildProcess("/system/bin/true", s_args);
        s_child.wait(p.StreamReady.Exit, -1);
        if ((s_child.exitCode() ?? -1) == 0) { fs.writeText("child-status", "ok"); }
        else { fs.writeText("child-status", "nonzero"); }
    } catch (p.ProcessError v_error) {
        fs.writeText("child-status", `error:${v_error.v_operation}:${v_error.v_code}`);
    }
}
""", encoding="utf-8")
        bundled_library = None
        if args.library_bundle:
            bundle = args.library_bundle.resolve()
            calculator = bundle / "libcalculator.so"
            if not (bundle / "calculator.h").is_file() or not calculator.is_file():
                raise RuntimeError(f"Missing calculator header or library in {bundle}")
            shim.write_text(f"""\
#include <jni.h>
#include <string.h>
#include "calculator.h"
JNIEXPORT jint JNICALL {jni_symbol}(JNIEnv *env, jclass type, jstring directory) {{
    (void)env; (void)type; (void)directory;
    vo4_context *context = 0;
    int64_t value = 0;
    vo4_buffer greeting = {{0}}, bytes = {{0}};
    const unsigned char input[] = {{0, 255}};
    if (vo4_p10_calculator_context_create(&context) != VO4_OK) return 1;
    vo4_status status = vo4_p10_calculator_add(context, 19, 23, &value);
    if (status == VO4_OK)
        status = vo4_p10_calculator_greet(context, (const unsigned char *)"Vo4", 3, &greeting);
    if (status == VO4_OK)
        status = vo4_p10_calculator_invert_bytes(context, input, sizeof(input), &bytes);
    int correct = status == VO4_OK && value == 42 && greeting.length == 11 &&
                  !memcmp(greeting.data, "Hello, Vo4!", 11) &&
                  bytes.length == 2 && bytes.data[0] == 255 && bytes.data[1] == 0;
    if (correct) {{
        char message[1024];
        size_t required = 0;
        correct = vo4_p10_calculator_fail(context) == VO4_EXCEPTION &&
                  vo4_p10_calculator_last_error_message(context, message, sizeof(message), &required) == VO4_OK &&
                  strstr(message, "CalculatorError") != NULL;
    }}
    int released = vo4_p10_calculator_buffer_release(&greeting) == VO4_OK;
    released = vo4_p10_calculator_buffer_release(&bytes) == VO4_OK && released;
    int destroyed = vo4_p10_calculator_context_destroy(context) == VO4_OK;
    return correct && released && destroyed ? 0 : 2;
}}
""", encoding="utf-8")
            run(clang, f"--target={arch}-linux-android35", "-std=c99", "-shared", "-fPIC",
                "-I", bundle, shim, "-L", bundle, "-lcalculator", "-o", library)
            bundled_library = calculator
        elif args.stock_library_bundle:
            bundle = args.stock_library_bundle.resolve()
            bundled_library = bundle / "libstock.so"
            if not (bundle / "stock.h").is_file() or not bundled_library.is_file():
                raise RuntimeError(f"Missing stock header or library in {bundle}")
            shim.write_text(f"""\
#include <jni.h>
int vo4_probe_main(void);
JNIEXPORT jint JNICALL {jni_symbol}(JNIEnv *env, jclass type, jstring directory) {{
    (void)env; (void)type; (void)directory;
    return vo4_probe_main();
}}
""", encoding="utf-8")
            run(clang, f"--target={arch}-linux-android35", "-std=c99", "-shared", "-fPIC",
                "-Dmain=vo4_probe_main", "-I", bundle,
                ROOT / "examples" / "95_stock_library" / "consumer.c", shim,
                "-L", bundle, "-lstock", "-o", library)
        else:
            run(compiler, "--emit-c", fixture, generated)
            run(clang, f"--target={arch}-linux-android35", "-std=c99", "-shared", "-fPIC",
                "-Dmain=vo4_probe_main", generated, shim, "-lm", "-o", library)
        image = library.read_bytes()
        machine = 62 if arch == "x86_64" else 183
        if image[:6] != b"\x7fELF\x02\x01" or int.from_bytes(image[18:20], "little") != machine:
            raise RuntimeError(f"Incorrect Android sandbox library architecture: {abi}")
        classes, dex = root / "classes", root / "dex"
        classes.mkdir()
        dex.mkdir()
        run(java / "bin" / ("javac" + exe), "-source", "8", "-target", "8",
            "-classpath", android_jar, "-d", classes, activity)
        class_file = classes.joinpath(*package.split("."), "ProbeActivity.class")
        run(build / ("d8" + batch), "--min-api", "35", "--output", dex, class_file)
        unsigned, aligned, signed = root / "unsigned.apk", root / "aligned.apk", root / "signed.apk"
        run(build / ("aapt" + exe), "package", "-f", "-M", manifest, "-I", android_jar, "-F", unsigned)
        with zipfile.ZipFile(unsigned, "a") as apk:
            apk.write(dex / "classes.dex", "classes.dex")
            apk.write(library, f"lib/{abi}/libvo4sandbox.so")
            if bundled_library:
                apk.write(bundled_library, f"lib/{abi}/{bundled_library.name}")
        run(build / ("zipalign" + exe), "-f", "4", unsigned, aligned)
        keystore = root / "debug.keystore"
        run(java / "bin" / ("keytool" + exe), "-genkeypair", "-keystore", keystore,
            "-storepass", "android", "-keypass", "android", "-alias", "probe",
            "-dname", "CN=Vo4 sandbox probe", "-keyalg", "RSA", "-validity", "1")
        run(build / ("apksigner" + batch), "sign", "--ks", keystore, "--ks-pass", "pass:android",
            "--key-pass", "pass:android", "--out", signed, aligned)
        run(*device, "install", signed)
        try:
            run(*device, "shell", "am", "start", "-n", package + "/.ProbeActivity")
            for _ in range(60):
                result = subprocess.run([str(x) for x in (*device, "shell", "run-as", package,
                                                          "cat", "files/status")],
                                        env=environment, capture_output=True, text=True, timeout=10)
                if result.returncode == 0:
                    if result.stdout.strip() != "0":
                        raise RuntimeError(f"Vo4 sandbox entry returned {result.stdout!r}")
                    break
                time.sleep(1)
            else:
                raise RuntimeError(f"Android sandbox probe did not finish: {result.stderr}")
            execution = "native" if abi == primary_abi else f"translated on {primary_abi}"
            if bundled_library:
                print(f"PASS Android {abi} ({execution}) app consumed {library_name} library exports")
            else:
                output = run(*device, "shell", "run-as", package, "cat",
                             "files/vo4-write-text-example.txt")
                if output != "Hello, Vo4!":
                    raise RuntimeError(f"Unexpected Android sandbox file contents: {output!r}")
                output = run(*device, "shell", "run-as", package, "cat", "files/child-status")
                if output != "ok":
                    raise RuntimeError(f"Android sandbox child launch failed: {output!r}")
                print(f"PASS Android {abi} ({execution}) sandbox loaded generated Vo4 code, "
                      "used private storage, and launched a child")
        finally:
            run(*device, "uninstall", package)


if __name__ == "__main__":
    main()

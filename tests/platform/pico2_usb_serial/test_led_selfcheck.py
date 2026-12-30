"""Host checks of generated Meo semantics and the actual LED wrapper."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent

if not __package__:
    sys.path.append(str(ROOT))
from tests.support.test_support import build_windows_executable

HEADER = """\
#ifndef MEO_LED_CYW43
#define PICO_DEFAULT_LED_PIN 25
#endif
#define GPIO_OUT 1
#include <stdint.h>
void gpio_init(unsigned pin);
void gpio_put(unsigned pin, int value);
void gpio_set_dir(unsigned pin, int value);
void sleep_ms(unsigned ms);
uint64_t time_us_64(void);
"""
CYW_HEADER = """\
#define CYW43_WL_GPIO_LED_PIN 0
int cyw43_arch_init(void);
void cyw43_arch_gpio_put(unsigned pin, int value);
"""
STUBS = """\
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
static int led;
static int initialized;
static int clock_step;
void gpio_init(unsigned pin) {
#ifdef MEO_LED_CYW43
    abort();
#else
    if (pin != 25) abort();
    initialized = 1;
#endif
}
void gpio_put(unsigned pin, int value) {
    if (pin != 25 || !initialized) abort();
    led = value;
}
void gpio_set_dir(unsigned pin, int value) {
    if (pin != 25 || value != 1 || !initialized) abort();
}
int cyw43_arch_init(void) {
    if (initialized) abort();
    if (getenv("FAIL_CYW43_INIT")) return -1;
    initialized = 1;
    return 0;
}
void cyw43_arch_gpio_put(unsigned pin, int value) {
    if (pin != 0 || !initialized) abort();
    led = value;
}
uint64_t time_us_64(void) {
    if (clock_step == 0) {
        clock_step = 1;
        return 5000;
    }
    if (clock_step != 2) abort();
    clock_step = 3;
    return getenv("FAIL_INTEROP_CLOCK") ? 5000 : 25000;
}
void sleep_ms(unsigned ms) {
    static int count;
    if (clock_step == 1) {
        if (ms != 20) abort();
        clock_step = 2;
        return;
    }
#if defined(MEO_BUFFER_MODE) && MEO_BUFFER_MODE == 3
    if (ms == 10) {
        printf("10:%d\\n", led);
        fflush(stdout);
        return;
    }
#endif
    printf("%u:%d\\n", ms, led);
    fflush(stdout);
#ifdef MEO_LED_PULSES
    if (++count == 7 + 4 * MEO_LED_PULSES + 1) exit(90);
#elif defined(MEO_LED_BUFFER)
    if (++count == 16) exit(90);
#elif defined(MEO_LED_INTEROP)
    if (++count == 14) exit(90);
#else
    if (++count == 12) exit(90);
#endif
}
"""
START = [(600, 1), (600, 0)] * 3 + [(1500, 0)]


class LedFixtureTests(unittest.TestCase):
    wireless = False

    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix="meo-led-test-")
        cls.addClassCleanup(cls.temp.cleanup)
        cls.root = Path(cls.temp.name)
        (cls.root / "pico").mkdir()
        (cls.root / "pico" / "stdlib.h").write_text(HEADER)
        (cls.root / "pico" / "cyw43_arch.h").write_text(CYW_HEADER)
        (cls.root / "stubs.c").write_text(STUBS)
        cls.compiler = ROOT / "dist" / "meo.exe"
        cls.source = (HERE / "led_selfcheck.meo").read_text(encoding="utf-8")

    def build(self, source, tag, interop=False):
        root = self.root
        program = root / (tag + ".meo")
        generated = root / (tag + ".c")
        shim = root / (tag + "_shim.c")
        exe = root / (tag + (".exe" if os.name == "nt" else ""))
        program.write_text(source, encoding="utf-8")
        header = ["--c-header", str(HERE / "interop_bridge.h")] if interop else []
        subprocess.run([str(self.compiler), "--emit-c", *header, str(program), str(generated)],
                       cwd=ROOT, check=True, capture_output=True, timeout=60)
        regenerated = root / (tag + "_regenerated.c")
        subprocess.run([str(self.compiler), "--emit-c", *header, str(program), str(regenerated)],
                       cwd=ROOT, check=True, capture_output=True, timeout=60)
        self.assertEqual(generated.read_bytes(), regenerated.read_bytes())
        prelude = f'#include "{(HERE / "interop_bridge.h").as_posix()}"\n' if interop else ""
        shim.write_text(prelude + '#define MEO_RUNTIME_VALIDATE\n#define main meo_generated_main\n'
                        f'#include "{generated.as_posix()}"\n')
        self.link(exe, shim, interop=interop)
        return exe

    def link(self, exe, entry, wrapper=True, interop=False, buffer=False, mode=0):
        sources = [self.root / "stubs.c", entry]
        if wrapper:
            sources.insert(0, HERE / "led_wrapper.c")
        flags = ["-DMEO_LED_CYW43=1"] if self.wireless else []
        if interop:
            sources.append(HERE / "interop_bridge.c")
            flags.append("-DMEO_LED_INTEROP=1")
        if buffer:
            sources.append(HERE / "buffer_bridge.c")
            flags.append("-DMEO_LED_BUFFER=1")
            # Keep libc's real registration, but reject a second generated
            # main entry even if the allocator counters otherwise balance.
            probe = entry.read_text(encoding="utf-8")
            marker = "#define main meo_buffer_generated_main"
            self.assertEqual(probe.count(marker), 1)
            guarded = self.root / (exe.stem + "_guarded.c")
            guarded.write_text(probe.replace(marker, """
static int registration_count;
static int checked_atexit(void (*callback)(void)) {
    if (++registration_count != 1) abort();
    return atexit(callback);
}
#define atexit checked_atexit
""" + marker), encoding="utf-8")
            sources[sources.index(entry)] = guarded
        if mode:
            flags.extend([f"-DMEO_BUFFER_MODE={mode}", f"-DMEO_LED_PULSES={mode + 4}"])
        if os.name == "nt":
            build_windows_executable(self.compiler, exe, sources, self.root,
                                     include_dirs=[self.root, HERE], extra_flags=flags)
        else:
            cc = shutil.which("cc")
            if not cc:
                self.skipTest("host C compiler not found")
            subprocess.run([cc, "-std=c99", *flags, "-I", str(self.root), "-I", str(HERE),
                            "-o", str(exe), *map(str, sources)],
                           check=True, capture_output=True, timeout=120)

    def run_exe(self, exe, env=None):
        result = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10,
                                env=env)
        return result, [tuple(map(int, line.split(":"))) for line in result.stdout.splitlines()]

    def test_positive_and_mutated_semantic_checks(self):
        result, timing = self.run_exe(self.build(self.source, "positive"))
        self.assertEqual(result.returncode, 90, result.stderr)
        self.assertEqual(timing, START + [(120, 1), (180, 0), (120, 1),
                                          (2000, 0), (120, 1)])
        # The final startup off interval and extra delay are contiguous.
        self.assertEqual(timing[5:7], [(600, 0), (1500, 0)])
        self.assertEqual(sum(ms for ms, _ in timing[5:7]), 2100)
        mutations = (
            ("w_lần_trước != null", "w_lần_trước == null"),
            ("v_lượt != 3", "v_lượt != 4"),
            ("v_tổng != 5", "v_tổng != 6"),
            ("if (w_lần_trước != null) { print(lỗi()); }\n    if",
             "if (w_lần_trước == null) { print(lỗi()); }\n    if"),
            ("?? 42) != 42", "?? 42) != 43"),
            ("s_hộp.v_giá_trị = v_lượt", "s_hộp.v_giá_trị = 10"),
            ("return w_bản_sao?.v_giá_trị ?? lỗi();",
             "return (w_bản_sao?.v_giá_trị ?? lỗi()) + 1;"),
        )
        for index, (old, new) in enumerate(mutations):
            with self.subTest(mutation=old):
                self.assertEqual(self.source.count(old), 1 if index != 0 else 2)
                mutated = self.source.replace(old, new, 1)
                result, timing = self.run_exe(self.build(mutated, f"negative{index}"))
                self.assertNotEqual(result.returncode, 0)
                self.assertNotEqual(result.returncode, 90, result.stderr)
                self.assertIn("MEO integer arithmetic error", result.stderr)
                self.assertEqual(timing, START)

    def test_isolated_allocation_failure_resize_and_finite_batch(self):
        source = (HERE / "buffer_selfcheck.meo").read_text(encoding="utf-8")
        program = self.root / "buffer_modes.meo"
        program.write_text(source, encoding="utf-8")
        generated = self.root / "program.c"
        subprocess.run([str(self.compiler), "--emit-c", "--c-header",
                        str(HERE / "buffer_bridge.h"), str(program), str(generated)],
                       cwd=ROOT, check=True, capture_output=True, timeout=60)
        original_c = generated.read_text(encoding="utf-8")
        probe = (HERE / "buffer_probe.c").read_text(encoding="utf-8")

        def run(mode, tag, modified_probe=None):
            entry = HERE / "buffer_probe.c"
            if modified_probe is not None:
                entry = self.root / (tag + ".c")
                entry.write_text(modified_probe, encoding="utf-8")
            exe = self.root / (tag + (".exe" if os.name == "nt" else ""))
            self.link(exe, entry, buffer=True, mode=mode)
            return self.run_exe(exe)

        for mode in (1, 2, 3):
            with self.subTest(mode=mode):
                result, timing = run(mode, f"mode{mode}")
                self.assertEqual(result.returncode, 90, result.stderr)
                pulses = mode + 4
                cycle = [(120, 1), (180, 0)] * (pulses - 1) + [(120, 1), (2000, 0)]
                if mode == 3:
                    self.assertEqual(timing, START + [(10, 0)] * 128 + cycle +
                                     cycle + [(120, 1)])
                    self.assertNotIn("allocation failed", result.stderr)
                else:
                    message = "MEO object allocation failed" if mode == 1 else "MEO native buffer allocation failed"
                    self.assertIn(message, result.stderr)
                    self.assertEqual(timing, START + cycle + cycle + [(120, 1)])

        mutations = (
            (1, "probe_fail_at = 1;", "probe_fail_at = 0;"),
            (2, "probe_fail_at = probe_attempts + 1;", "probe_fail_at = 0;"),
            (2, "if (!pointer) return;\n", "if (!pointer) return;\n    if (probe_failed) return;\n"),
            (2, "probe_resize_released = 1;", "probe_resize_released = 0;"),
            (2, "if (probe_sizes[i] != sizeof(expected) ||",
             "((unsigned char *)pointer)[0] ^= 1;\n                if (probe_sizes[i] != sizeof(expected) ||"),
            (3, "probe_bytes -= probe_sizes[i];", "probe_bytes -= 0;"),
            (3, "--probe_count;", "probe_count -= 0;"),
            (3, "return MEO_BUFFER_MODE == 3 ? 128", "return MEO_BUFFER_MODE == 3 ? 127"),
            (3, "return MEO_BUFFER_MODE == 3 ? 128", "return MEO_BUFFER_MODE == 3 ? 129"),
            (2, "free(pointer);\n            return;", "free(pointer);\n            probe_free(pointer);\n            return;"),
            (2, "if (!pointer) return;\n", "if (!pointer) return;\n    pointer = (void *)1;\n"),
        )
        for index, (mode, old, new) in enumerate(mutations):
            with self.subTest(mutation=index):
                self.assertEqual(probe.count(old), 1)
                result, timing = run(mode, f"probe_mutation{index}", probe.replace(old, new))
                self.assertNotIn((120, 1), timing[len(START):])
                if result.returncode == 90:
                    tail = timing[len(START):]
                    # A wrong finite batch length fails only after its measured
                    # iterations; those checkpoint sleeps are not LED success.
                    checkpoints = 127 if index == 7 else (129 if index == 8 else 0)
                    self.assertEqual(tail[:checkpoints], [(10, 0)] * checkpoints)
                    self.assertEqual(tail[checkpoints:],
                                     [(1000, 0)] * (len(tail) - checkpoints))

        # A wrong resize result must prevent the finite-batch success pattern.
        old, new = "s_bytes[15] != 0", "s_bytes[15] != 1"
        self.assertGreater(source.count(old), 0)
        program.write_text(source.replace(old, new, 1), encoding="utf-8")
        subprocess.run([str(self.compiler), "--emit-c", "--c-header",
                        str(HERE / "buffer_bridge.h"), str(program), str(generated)],
                       cwd=ROOT, check=True, capture_output=True, timeout=60)
        result, timing = run(3, "bad_resize")
        self.assertNotEqual(result.returncode, 90, result.stderr)
        self.assertEqual(timing, START)
        self.assertIn("MEO integer arithmetic error", result.stderr)

        program.write_text(source.replace(old, "s_bytes[16] != 0", 1), encoding="utf-8")
        subprocess.run([str(self.compiler), "--emit-c", "--c-header",
                        str(HERE / "buffer_bridge.h"), str(program), str(generated)],
                       cwd=ROOT, check=True, capture_output=True, timeout=60)
        result, timing = run(3, "bad_bounds")
        self.assertNotEqual(result.returncode, 90, result.stderr)
        self.assertEqual(timing, START)
        self.assertIn("MEO native buffer index out of bounds", result.stderr)
        generated.write_text(original_c, encoding="utf-8")

    def test_meo_calls_sdk_bridge_and_checks_result(self):
        source = (HERE / "interop_selfcheck.meo").read_text(encoding="utf-8")
        exe = self.build(source, "interop", interop=True)
        result, timing = self.run_exe(exe)
        self.assertEqual(result.returncode, 90, result.stderr)
        self.assertEqual(timing, START + [(120, 1), (180, 0), (120, 1),
                                          (180, 0), (120, 1), (2000, 0),
                                          (120, 1)])
        result, timing = self.run_exe(exe, dict(os.environ, FAIL_INTEROP_CLOCK="1"))
        self.assertNotEqual(result.returncode, 0)
        self.assertNotEqual(result.returncode, 90)
        self.assertIn("MEO integer arithmetic error", result.stderr)
        self.assertEqual(timing, START)

    def test_interop_bridge_rejects_out_of_range_delays(self):
        entry = self.root / "interop_bounds.c"
        entry.write_text(f'#include "{(HERE / "interop_bridge.h").as_posix()}"\n'
                         'int main(void) { return meo_pico_elapsed_us(-1) != -1 || '
                         'meo_pico_elapsed_us(0) != -1 || meo_pico_elapsed_us(101) != -1; }\n')
        exe = self.root / ("interop_bounds.exe" if os.name == "nt" else "interop_bounds")
        self.link(exe, entry, wrapper=False, interop=True)
        result = subprocess.run([str(exe)], capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, b"")

    def test_native_buffer_round_trip_and_allocation_failure_cleanup(self):
        source = (HERE / "buffer_selfcheck.meo").read_text(encoding="utf-8")
        program = self.root / "buffer.meo"
        program.write_text(source, encoding="utf-8")
        subprocess.run([str(self.compiler), "--emit-c", "--c-header",
                        str(HERE / "buffer_bridge.h"), str(program),
                        str(self.root / "program.c")],
                       cwd=ROOT, check=True, capture_output=True, timeout=60)
        exe = self.root / ("buffer.exe" if os.name == "nt" else "buffer")
        self.link(exe, HERE / "buffer_probe.c", buffer=True)
        result, timing = self.run_exe(exe)
        self.assertEqual(result.returncode, 90, result.stderr)
        self.assertIn("MEO native buffer allocation failed", result.stderr)
        self.assertEqual(timing, START + [(120, 1), (180, 0)] * 3 +
                         [(120, 1), (2000, 0), (120, 1)])

        probe = (HERE / "buffer_probe.c").read_text(encoding="utf-8")
        marker = "static void probe_free(void *pointer) {\n"
        self.assertEqual(probe.count(marker), 1)
        broken = self.root / "buffer_leak.c"
        broken.write_text(probe.replace(marker, marker +
                          "    if (probe_failed && pointer) return;\n"), encoding="utf-8")
        leak_exe = self.root / ("buffer_leak.exe" if os.name == "nt" else "buffer_leak")
        self.link(leak_exe, broken, buffer=True)
        result, timing = self.run_exe(leak_exe)
        self.assertEqual(result.returncode, 90, result.stderr)
        self.assertIn("MEO native buffer allocation failed", result.stderr)
        self.assertEqual(timing, START + [(1000, 0)] * 9)

        for tag, old, new in (("bad_output", "v_result != 8 || s_bytes[0] != 165",
                               "v_result != 8 || s_bytes[0] != 166"),
                              ("bad_input", "s_bytes[3] = 128", "s_bytes[3] = 129")):
            with self.subTest(tag=tag):
                self.assertEqual(source.count(old), 1)
                program.write_text(source.replace(old, new), encoding="utf-8")
                subprocess.run([str(self.compiler), "--emit-c", "--c-header",
                                str(HERE / "buffer_bridge.h"), str(program),
                                str(self.root / "program.c")],
                               cwd=ROOT, check=True, capture_output=True, timeout=60)
                bad_exe = self.root / (tag + (".exe" if os.name == "nt" else ""))
                self.link(bad_exe, HERE / "buffer_probe.c", buffer=True)
                result, timing = self.run_exe(bad_exe)
                # Mode 0 now also enters generated main under the exit
                # boundary, so an unexpected semantic exit returns nonzero to
                # the wrapper instead of terminating the host process.
                self.assertEqual(result.returncode, 90, result.stderr)
                self.assertIn("MEO integer arithmetic error", result.stderr)
                self.assertEqual(timing, START + [(1000, 0)] * 9)

    def test_actual_meo_stall_cannot_emit_success_before_full_return(self):
        # Stall after the real loop but before the final semantic checks.
        source = self.source.replace("    if (v_lượt != 3)",
                                     "    while (true) {}\n    if (v_lượt != 3)")
        self.assertNotEqual(source, self.source)
        exe = self.build(source, "meo_stall")
        with self.assertRaises(subprocess.TimeoutExpired) as raised:
            subprocess.run([str(exe)], capture_output=True, timeout=1)
        timing = [tuple(map(int, line.split(b":")))
                  for line in raised.exception.stdout.splitlines()]
        self.assertEqual(timing, START)

    def test_nonzero_and_stalled_entry_do_not_emit_success_pattern(self):
        for tag, body, expected in (
            ("nonzero", "return 7;", [(1000, 0)] * 5),
            ("stall", "for (;;) sleep_ms(3333);", [(3333, 0)] * 5),
        ):
            entry = self.root / (tag + "_entry.c")
            entry.write_text('#include "pico/stdlib.h"\n'
                             f'int meo_generated_main(void) {{ {body} }}\n')
            exe = self.root / (tag + (".exe" if os.name == "nt" else ""))
            self.link(exe, entry)
            result, timing = self.run_exe(exe)
            self.assertEqual(result.returncode, 90)
            self.assertEqual(timing, START + expected)

    def test_finite_batch_signal_never_reenters_generated_main(self):
        entry = self.root / "single_entry.c"
        entry.write_text('#include <stdlib.h>\n'
                         'int meo_generated_main(void) {\n'
                         '    static int calls;\n'
                         '    if (++calls != 1) abort();\n'
                         '    return 0;\n}\n')
        exe = self.root / ("single_entry.exe" if os.name == "nt" else "single_entry")
        self.link(exe, entry, mode=3)
        result, timing = self.run_exe(exe)
        cycle = [(120, 1), (180, 0)] * 6 + [(120, 1), (2000, 0)]
        self.assertEqual(result.returncode, 90, result.stderr)
        self.assertEqual(timing, START + cycle + cycle + [(120, 1)])

    def test_heartbeat_is_not_the_selfcheck_pattern(self):
        exe = self.root / ("heartbeat.exe" if os.name == "nt" else "heartbeat")
        self.link(exe, HERE / "led" / "heartbeat.c", wrapper=False)
        result, timing = self.run_exe(exe)
        self.assertEqual(result.returncode, 90)
        self.assertEqual(timing, [(1000, 1), (1000, 0)] * 6)

    def test_wireless_init_failure_never_signals_or_runs_entry(self):
        if not self.wireless:
            self.skipTest("CYW43-specific")
        entry = self.root / "must_not_run.c"
        entry.write_text('#include <stdlib.h>\nint meo_generated_main(void) { abort(); }\n')
        env = dict(os.environ, FAIL_CYW43_INIT="1")
        for name, source, wrapper in (
            ("failed_selfcheck", entry, True),
            ("failed_heartbeat", HERE / "led" / "heartbeat.c", False),
        ):
            exe = self.root / (name + (".exe" if os.name == "nt" else ""))
            self.link(exe, source, wrapper=wrapper)
            result, timing = self.run_exe(exe, env)
            self.assertEqual(result.returncode, 90, result.stderr)
            self.assertEqual(timing, [(1000, 0)] * 12)


class WirelessLedFixtureTests(LedFixtureTests):
    wireless = True


if __name__ == "__main__":
    unittest.main()

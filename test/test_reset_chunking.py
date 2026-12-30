"""Check reset chunking and register updates across generated source files.

Run after make build-gsim: python3 test/test_reset_chunking.py
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
GSIM = ROOT / "build/gsim/gsim"


def run(command, env):
    result = subprocess.run(list(map(str, command)), env=env, text=True,
                            capture_output=True, timeout=90)
    if result.returncode:
        raise AssertionError(f"{command} failed:\n{result.stdout}\n{result.stderr}")
    return result


class ResetChunkingTest(unittest.TestCase):
    def test_reset_then_register_updates(self):
        # Cover both the original small reset path and resets spanning chunks.
        # Distinct reset values prevent common-expression and alias passes from
        # merging the registers whose values we check after reset is released.
        for reset_type in ("UInt<1>", "AsyncReset"):
            for register_count in (16, 1200):
                with self.subTest(reset=reset_type, registers=register_count):
                    self.check_reset(reset_type, register_count)

    def check_reset(self, reset_type, register_count):
        fir = ["FIRRTL version 3.3.0", "circuit ResetChunks :",
               "  module ResetChunks :", "    input clock : Clock",
               f"    input reset : {reset_type}", "    input data : UInt<16>"]
        fir.extend(f"    output out{i} : UInt<16>" for i in range(register_count))
        for i in range(register_count):
            fir.extend([f"    regreset r{i} : UInt<16>, clock, reset, UInt<16>({i + 1})",
                        f"    connect r{i}, data", f"    connect out{i}, r{i}"])
        harness = [
            '#include "ResetChunks.h"', '#include <cstdio>',
            "int main() { SResetChunks dut; unsigned previous = 0;",
            "for (unsigned cycle = 0; cycle < 40; ++cycle) {",
            ("const bool reset = cycle == 0 || cycle == 17 || cycle == 18;"
             if reset_type == "UInt<1>" else "const bool reset = cycle == 0;"),
            "const unsigned data = cycle * 31 + 7;",
            "dut.set_clock(cycle & 1); dut.set_reset(reset); dut.set_data(data);",
            "dut.step();",
        ]
        for i in range(register_count):
            harness.append(
                f"if (dut.get_out{i}() != (reset ? {i + 1} : previous)) {{"
                f' std::fprintf(stderr, "cycle %u register {i}: %u\\n", cycle,'
                f" static_cast<unsigned>(dut.get_out{i}())); return 1; }}")
        harness.append('previous = data; } std::puts("ok"); }')

        with tempfile.TemporaryDirectory(prefix="gsim-reset-chunks-") as directory:
            out = Path(directory)
            design = out / "design.fir"
            design.write_text("\n".join(fir) + "\n")
            main = out / "main.cpp"
            main.write_text("\n".join(harness) + "\n")
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
            run([GSIM, "--cpp-max-size-KB=8", "--dir", out, design], env)
            sources = sorted(out.glob("ResetChunks*.cpp"))
            # Confirm that large reset bodies really span functions and files;
            # runtime checks verify initialization and subsequent updates;
            # the synchronous case also asserts reset again during execution.
            chunk_files = [source for source in sources if re.search(
                r"void SResetChunks::subReset\d+Chunk\d+\(\)", source.read_text())]
            if register_count == 1200:
                self.assertGreater(len(chunk_files), 1)
            else:
                self.assertEqual(chunk_files, [])
            run(["clang++", "-std=c++17", "-O1", "-pthread",
                 "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                 "-I" + str(out), *sources, main, "-o", out / "emu"], env)
            self.assertEqual(run([out / "emu"], env).stdout.strip(), "ok")

    def test_register_driven_reset_chunking(self):
        register_count = 1200
        fir = [
            "FIRRTL version 3.3.0",
            "circuit ResetChunks :",
            "  module ResetChunks :",
            "    input clock : Clock",
            "    input clear : UInt<1>",
            "    input req : UInt<1>",
            "    input data : UInt<16>",
        ]
        fir.extend(f"    output out{i} : UInt<16>" for i in range(register_count))
        fir.extend([
            "    regreset q : UInt<1>, clock, clear, UInt<1>(0)",
            "    connect q, req",
        ])
        for i in range(register_count):
            fir.extend([
                f"    regreset r{i} : UInt<16>, clock, q, UInt<16>({i + 1})",
                f"    connect r{i}, data",
                f"    connect out{i}, r{i}",
            ])

        with tempfile.TemporaryDirectory(prefix="gsim-reg-reset-chunks-") as directory:
            out = Path(directory)
            design = out / "design.fir"
            design.write_text("\n".join(fir) + "\n")
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
            run([GSIM, "--cpp-max-size-KB=8", "--dir", out, design], env)
            sources = sorted(out.glob("ResetChunks*.cpp"))
            reset_id = self._find_reset_func_for(sources, "q", "if (q) {")
            chunk_files = [source for source in sources if re.search(
                rf"void SResetChunks::subReset{reset_id}Chunk\d+\(\)", source.read_text())]
            self.assertGreater(len(chunk_files), 1)
            chunk_defs = re.findall(
                rf"void SResetChunks::subReset{reset_id}Chunk\d+\(\)",
                "\n".join(source.read_text() for source in sources))
            self.assertGreater(len(chunk_defs), 1)

            last = register_count - 1
            harness = [
                '#include "ResetChunks.h"',
                '#include <cstdio>',
                "int main() {",
                "  SResetChunks dut;",
                "  dut.q = 1;",
            ]
            for i in range(register_count):
                harness.append(f"  dut.r{i} = 0xaaaa; dut.r{i}$NEXT = 0xbbbb;")
            harness.append(f"  dut.subReset{reset_id}();")
            for i in range(register_count):
                harness.append(
                    f"  if (dut.r{i} != {i + 1} || dut.r{i}$NEXT != {i + 1}) {{"
                    f' std::fprintf(stderr, "reset failed r{i}: %u/%u\\n", dut.r{i}, dut.r{i}$NEXT); return 1; }}')
            harness.append("  dut.q = 0;")
            for i in range(register_count):
                harness.append(f"  dut.r{i} = 0x5555; dut.r{i}$NEXT = 0x6666;")
            harness.append(f"  dut.subReset{reset_id}();")
            for i in range(register_count):
                harness.append(
                    f"  if (dut.r{i} != 0x5555 || dut.r{i}$NEXT != 0x6666) {{"
                    f' std::fprintf(stderr, "unexpected reset r{i}: %u/%u\\n", dut.r{i}, dut.r{i}$NEXT); return 1; }}')
            harness.extend([
                "  SResetChunks live;",
                "  live.set_data(42);",
                "  live.set_clear(1); live.set_req(0); live.step();",
                "  live.set_clear(0); live.set_req(1); live.step();",
                "  if (live.get_out0() != 42 || live.get_out" + str(last) + "() != 42) { std::fprintf(stderr, \"c1 unexpected\\n\"); return 1; }",
                "  live.step();",
                "  if (live.get_out0() != 42 || live.get_out" + str(last) + "() != 42) { std::fprintf(stderr, \"c2 premature reset\\n\"); return 1; }",
                "  live.step();",
                "  if (live.get_out0() != 1 || live.get_out" + str(last) + f"() != {last + 1}) {{ std::fprintf(stderr, \"c3 stale reset output\\n\"); return 1; }}",
                "  live.set_req(0); live.step();",
                "  if (live.get_out0() != 1 || live.get_out" + str(last) + f"() != {last + 1}) {{ std::fprintf(stderr, \"c4 reset dropped early\\n\"); return 1; }}",
                "  live.step();",
                "  if (live.get_out0() != 1 || live.get_out" + str(last) + f"() != {last + 1}) {{ std::fprintf(stderr, \"c5 reset dropped early\\n\"); return 1; }}",
                "  live.step();",
                "  if (live.get_out0() != 42 || live.get_out" + str(last) + "() != 42) { std::fprintf(stderr, \"c6 did not recover\\n\"); return 1; }",
                '  std::puts("ok"); }',
            ])

            main = out / "main.cpp"
            main.write_text("\n".join(harness) + "\n")
            run(["clang++", "-std=c++17", "-O1", "-pthread",
                 "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                 "-I" + str(out), *sources, main, "-o", out / "emu"], env)
            self.assertEqual(run([out / "emu"], env).stdout.strip(), "ok")

    def test_self_resetting_guard_evaluated_once(self):
        register_count = 1200
        fir = [
            "FIRRTL version 3.3.0",
            "circuit ResetChunks :",
            "  module ResetChunks :",
            "    input clock : Clock",
            "    input req : UInt<1>",
            "    input data : UInt<16>",
        ]
        fir.extend(f"    output out{i} : UInt<16>" for i in range(register_count))
        fir.extend([
            "    wire w : UInt<1>",
            "    regreset q : UInt<1>, clock, w, UInt<1>(0)",
            "    connect q, req",
            "    connect w, q",
        ])
        for i in range(register_count):
            fir.extend([
                f"    regreset r{i} : UInt<16>, clock, q, UInt<16>({i + 1})",
                f"    connect r{i}, data",
                f"    connect out{i}, r{i}",
            ])

        with tempfile.TemporaryDirectory(prefix="gsim-self-reset-chunks-") as directory:
            out = Path(directory)
            design = out / "design.fir"
            design.write_text("\n".join(fir) + "\n")
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
            run([GSIM, "--cpp-max-size-KB=8", "--dir", out, design], env)
            sources = sorted(out.glob("ResetChunks*.cpp"))
            reset_id = self._find_reset_func_for(sources, "q", "if (q) {")
            chunk_files = [source for source in sources if re.search(
                rf"void SResetChunks::subReset{reset_id}Chunk\d+\(\)", source.read_text())]
            self.assertGreater(len(chunk_files), 1)

            last = register_count - 1
            harness = [
                '#include "ResetChunks.h"',
                '#include <cstdio>',
                "int main() {",
                "  SResetChunks dut;",
                "  dut.q = 1; dut.q$NEXT = 1;",
            ]
            for i in range(register_count):
                harness.append(f"  dut.r{i} = 0xaaaa; dut.r{i}$NEXT = 0xbbbb;")
            harness.append(f"  dut.subReset{reset_id}();")
            harness.append('  if (dut.q != 0 || dut.q$NEXT != 0) { std::fprintf(stderr, "q not reset\\n"); return 1; }')
            harness.append(
                f"  if (dut.r{last} != {last + 1} || dut.r{last}$NEXT != {last + 1}) {{"
                f' std::fprintf(stderr, "final reg r{last} not reset: %u/%u\\n", dut.r{last}, dut.r{last}$NEXT); return 1; }}')
            harness.extend([
                "  SResetChunks live;",
                "  live.q = 0; live.q$NEXT = 0;",
                "  live.set_data(42);",
                "  live.set_req(0); live.step();",
                "  live.set_req(1); live.step();",
                "  if (live.get_out0() != 42 || live.get_out" + str(last) + "() != 42) { std::fprintf(stderr, \"c1 unexpected\\n\"); return 1; }",
                "  live.set_req(0); live.step();",
                "  if (live.get_out0() != 42 || live.get_out" + str(last) + "() != 42) { std::fprintf(stderr, \"c2 premature self-reset\\n\"); return 1; }",
                "  live.step();",
                "  if (live.q != 0) { std::fprintf(stderr, \"c3 self-reset q not cleared\\n\"); return 1; }",
                "  if (live.get_out0() != 1 || live.get_out" + str(last) + f"() != {last + 1}) {{ std::fprintf(stderr, \"c3 stale self-reset output\\n\"); return 1; }}",
                "  live.step();",
                "  if (live.get_out0() != 42 || live.get_out" + str(last) + "() != 42) { std::fprintf(stderr, \"c4 did not recover after self-reset\\n\"); return 1; }",
                '  std::puts("ok"); }',
            ])

            main = out / "main.cpp"
            main.write_text("\n".join(harness) + "\n")
            run(["clang++", "-std=c++17", "-O1", "-pthread",
                 "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                 "-I" + str(out), *sources, main, "-o", out / "emu"], env)
            self.assertEqual(run([out / "emu"], env).stdout.strip(), "ok")

    def test_sibling_reset_guards_preserved(self):
        register_count = 1200
        half = register_count // 2
        fir = [
            "FIRRTL version 3.3.0",
            "circuit ResetChunks :",
            "  module ResetChunks :",
            "    input clock : Clock",
            "    input flags : UInt<2>",
            "    input data : UInt<16>",
        ]
        fir.extend(f"    output out{i} : UInt<16>" for i in range(register_count))
        for i in range(register_count):
            bit = 0 if i < half else 1
            fir.extend([
                f"    regreset r{i} : UInt<16>, clock, bits(flags, {bit}, {bit}), UInt<16>({i + 1})",
                f"    connect r{i}, data",
                f"    connect out{i}, r{i}",
            ])

        harness = [
            '#include "ResetChunks.h"',
            '#include <cstdio>',
            "int main() { SResetChunks dut; unsigned previous = 0;",
            "for (unsigned cycle = 0; cycle < 12; ++cycle) {",
            "const unsigned flags = cycle % 4;",
            "const unsigned data = cycle * 31 + 7;",
            "dut.set_clock(cycle & 1); dut.set_flags(flags); dut.set_data(data);",
            "dut.step();",
        ]
        for i in range(register_count):
            bit = 0 if i < half else 1
            harness.append(
                f"if (dut.get_out{i}() != (((flags >> {bit}) & 1) ? {i + 1} : previous)) {{"
                f' std::fprintf(stderr, "cycle %u flags %u register {i}: %u\\n", cycle, flags,'
                f" static_cast<unsigned>(dut.get_out{i}())); return 1; }}")
        harness.append('previous = data; } std::puts("ok"); }')

        with tempfile.TemporaryDirectory(prefix="gsim-sibling-reset-chunks-") as directory:
            out = Path(directory)
            design = out / "design.fir"
            design.write_text("\n".join(fir) + "\n")
            main = out / "main.cpp"
            main.write_text("\n".join(harness) + "\n")
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
            run([GSIM, "--cpp-max-size-KB=8", "--dir", out, design], env)
            sources = sorted(out.glob("ResetChunks*.cpp"))
            chunk_files = [source for source in sources if re.search(
                r"void SResetChunks::subReset\d+Chunk\d+\(\)", source.read_text())]
            self.assertGreater(len(chunk_files), 1)
            run(["clang++", "-std=c++17", "-O1", "-pthread",
                 "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                 "-I" + str(out), *sources, main, "-o", out / "emu"], env)
            self.assertEqual(run([out / "emu"], env).stdout.strip(), "ok")

    def _find_reset_func_for(self, sources, activation_name, outer_guard):
        pattern = re.compile(
            r"void SResetChunks::subReset(\d+)\(\)\{[^\n]*\n(.*?)\n\}",
            re.DOTALL,
        )
        for source in sources:
            for match in pattern.finditer(source.read_text()):
                body = match.group(2)
                if f"if(unlikely({activation_name}))" in body:
                    self.assertEqual(body.count(outer_guard), 1, body)
                    self.assertRegex(body, rf"subReset{match.group(1)}Chunk0\(\);")
                    self.assertRegex(body, rf"subReset{match.group(1)}Chunk1\(\);")
                    return match.group(1)
        self.fail(f"could not find reset function for {activation_name}")


if __name__ == "__main__":
    unittest.main()

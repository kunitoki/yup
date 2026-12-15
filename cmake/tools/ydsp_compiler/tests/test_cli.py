# Copyright (c) 2026 - kunitoki@gmail.com
# ISC license: https://www.isc.org/licenses/
"""Run manually: python3 test_cli.py /absolute/path/to/yup_dsp_compiler"""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

BINARY = str(Path(sys.argv.pop(1)).resolve())


class CompilerCliTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        (self.root / "lib").mkdir()
        self.gain = "processor Gain { input stream in; output stream out; process { out = in * 2.0; } }"
        self.source = "import lib.Gain as lib; graph Main { input stream in; output stream out; node p = lib.Gain; connection { in -> p.in; p.out -> out; } }"
        self.manifest = "formatVersion: 1\nmain: Main\nsources: [Main.ydsp, lib/Gain.ydsp]\n"
        (self.root / "Main.ydsp").write_text(self.source)
        (self.root / "lib/Gain.ydsp").write_text(self.gain)
        (self.root / "Patch.ydsp-project").write_text(self.manifest)

    def invoke(self, *args):
        return subprocess.run([BINARY, *args], cwd=self.root, capture_output=True, text=True, timeout=60)

    def lsp(self, messages):
        stream = bytearray()
        for message in messages:
            body = json.dumps({"jsonrpc": "2.0", **message}, ensure_ascii=False).encode()
            stream.extend(f"Content-Length: {len(body)}\r\nContent-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n".encode())
            stream.extend(body)
        result = subprocess.run([BINARY, "--lsp"], input=stream, cwd=self.root, capture_output=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stderr.decode())
        responses = []
        data = result.stdout
        while data:
            header, data = data.split(b"\r\n\r\n", 1)
            length = int(header.split(b":", 1)[1])
            responses.append(json.loads(data[:length]))
            data = data[length:]
        return responses

    def test_both_input_formats_compile_and_inspect(self):
        for source in ("Main.ydsp", "Patch.ydsp-project"):
            with self.subTest(source=source):
                result = self.invoke(source, "--output", "patch.ydsb")
                self.assertEqual(result.returncode, 0, result.stderr)
                inspected = self.invoke("--inspect", "patch.ydsb", "--list")
                self.assertEqual(inspected.returncode, 0, inspected.stderr)
                self.assertIn("sources: 2", inspected.stdout)
                self.assertIn("source-0 (root)", inspected.stdout)

    def test_invalid_project_has_path_excerpt_and_caret(self):
        result = self.invoke("Patch.ydsp-project", "--output", "patch.ydsb", "--main", "Missing")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(str(self.root / "Patch.ydsp-project") + ":", result.stderr)
        self.assertIn("^", result.stderr)
        self.assertIn("formatVersion", result.stderr)

    def test_generate_writes_kernels_program_and_dependencies(self):
        for source in ("Main.ydsp", "Patch.ydsp-project"):
            with self.subTest(source=source):
                result = self.invoke("generate", source, "--output", "generated", "--name", "Patch", "--depfile", "generated/Patch.d")
                self.assertEqual(result.returncode, 0, result.stderr)
                kernels = (self.root / "generated/Patch.c").read_text()
                program = (self.root / "generated/Patch.h").read_text()
                dependencies = (self.root / "generated/Patch.d").read_text()
                self.assertNotIn("yup_dsp_jit", "".join(line for line in kernels.splitlines() if line.startswith("#include")))
                self.assertIn("void Patch_kernel0 (void* context)", kernels)
                self.assertIn('#line', kernels)
                self.assertIn("lib/Gain.ydsp", kernels)
                self.assertIn("class Patch", program)
                self.assertIn("void Patch_kernel0 (void* context);", program)
                self.assertNotIn("#include", program)
                self.assertNotIn("yup::", "".join(line for line in program.splitlines() if not line.startswith("//")))
                target = (self.root / "generated/Patch.c").resolve().as_posix().replace(" ", "\\ ")
                self.assertTrue(dependencies.startswith(target + ":"), dependencies)
                self.assertIn("Main.ydsp", dependencies)
                self.assertIn("lib/Gain.ydsp", dependencies)

    def test_generate_without_line_directives_is_plain_c(self):
        result = self.invoke("generate", "Main.ydsp", "--output", "generated", "--no-line-directives")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("#line", (self.root / "generated/Main.c").read_text())

    def test_generate_rejects_a_name_that_is_no_identifier(self):
        result = self.invoke("generate", "Main.ydsp", "--output", "generated", "--name", "1-patch")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("C identifier", result.stderr)
        self.assertFalse((self.root / "generated").exists())

    def test_run_rejects_invalid_options_before_opening_devices(self):
        for extra in (("--block-size", "oops"), ("--unknown", "value"), ("--test-note", "128"), ("--test-note", "oops")):
            result = self.invoke("run", "Patch.ydsp-project", *extra)
            self.assertEqual(result.returncode, 2, result.stderr)

    def test_verbose_run_preserves_compile_diagnostics(self):
        (self.root / "Broken.ydsp").write_text("processor P { output stream out; process { out = missing; } } graph G { output stream out; node p = P; connection { p.out -> out; } }")
        result = self.invoke("run", "Broken.ydsp", "--verbose")
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn("Playback error:", result.stderr)
        self.assertIn("Broken.ydsp:", result.stderr)
        self.assertIn("missing", result.stderr)
        self.assertIn("^", result.stderr)
        self.assertNotIn("Opening audio:", result.stderr)

    def test_run_accepts_hotreload_for_standalone_source(self):
        (self.root / "Broken.ydsp").write_text("processor P { output stream out; process { out = missing; } } graph G { output stream out; node p = P; connection { p.out -> out; } }")
        result = self.invoke("run", "Broken.ydsp", "--hotreload")
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn("Playback error:", result.stderr)
        self.assertIn("missing", result.stderr)
        self.assertNotIn("require a project", result.stderr)

    def test_run_requires_a_project_for_main(self):
        result = self.invoke("run", "Main.ydsp", "--main", "Main")
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn("--main requires a project", result.stderr)

    def test_lsp_reports_unsaved_import_and_clears_it(self):
        project_uri = (self.root / "Patch.ydsp-project").as_uri()
        library_uri = (self.root / "lib/Gain.ydsp").as_uri()
        broken = self.gain.replace("out = in * 2.0", "/* 🎵 */ out = missing")
        messages = [
            {"id": "init", "method": "initialize", "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": project_uri, "languageId": "yaml", "version": 1, "text": self.manifest}}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": library_uri, "languageId": "ydsp", "version": 1, "text": broken}}},
            {"method": "textDocument/didChange", "params": {"textDocument": {"uri": library_uri, "version": 2}, "contentChanges": [{"text": self.gain}]}},
            {"id": 2, "method": "shutdown"},
            {"method": "exit"},
        ]
        responses = self.lsp(messages)
        self.assertEqual(responses[0]["id"], "init")
        diagnostics = [r["params"] for r in responses if r.get("method") == "textDocument/publishDiagnostics"]
        errors = [d for d in diagnostics if d["uri"] == library_uri and d["diagnostics"]]
        self.assertTrue(errors, responses)
        item = errors[0]["diagnostics"][0]
        expected_column = len(broken[:broken.index("missing")].encode("utf-16-le")) // 2
        self.assertEqual(item["range"]["start"], {"line": 0, "character": expected_column})
        self.assertEqual(item["range"]["end"]["character"], expected_column + len("missing"))
        self.assertTrue(any(d["uri"] == library_uri and not d["diagnostics"] for d in diagnostics))

    def test_lsp_symbols_follow_unsaved_edits_and_utf16_positions(self):
        uri = (self.root / "Functions.ydsp").as_uri()
        document = {"uri": uri}
        prefix = "/* \U0001f3b5 */ func "
        source = prefix + "twice (x: float) : float { return x * 2.0; }"
        responses = self.lsp([
            {"method": "initialize", "id": 1, "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {**document, "version": 1, "text": source}}},
            {"method": "textDocument/documentSymbol", "id": 2, "params": {"textDocument": document}},
            {"method": "textDocument/didChange", "params": {"textDocument": {**document, "version": 2},
                                                            "contentChanges": [{"text": "enum Mode { mute, bypass }\n" + self.gain}]}},
            {"method": "textDocument/documentSymbol", "id": 3, "params": {"textDocument": document}},
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        self.assertTrue(results[1]["capabilities"]["documentSymbolProvider"])
        symbol, = results[2]
        self.assertEqual((symbol["name"], symbol["kind"]), ("twice", 12))
        start = len(prefix.encode("utf-16-le")) // 2
        self.assertEqual(symbol["location"], {"uri": uri, "range": {
            "start": {"line": 0, "character": start}, "end": {"line": 0, "character": start + 5}}})
        self.assertIn("Gain", [item["name"] for item in results[3]])
        symbols = [(item["name"], item["kind"], item["containerName"]) for item in results[3]]
        self.assertIn(("Mode", 10, ""), symbols)
        self.assertIn(("bypass", 22, "Mode"), symbols)
        self.assertNotIn("twice", [item["name"] for item in results[3]])

    def test_lsp_accepts_standalone_processors_and_functions(self):
        # Neither document is listed by Patch.ydsp-project.
        processor_uri = (self.root / "Standalone.ydsp").as_uri()
        library_uri = (self.root / "Functions.ydsp").as_uri()
        messages = [
            {"id": 1, "method": "initialize", "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": processor_uri, "version": 1, "text": self.gain}}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": library_uri, "version": 1, "text": "func twice (x: float) : float { return x * 2.0; }"}}},
            {"method": "textDocument/didChange", "params": {"textDocument": {"uri": library_uri, "version": 2}, "contentChanges": [{"text": "func twice (x: float) : float { return missing; }"}]}},
            {"method": "textDocument/didChange", "params": {"textDocument": {"uri": library_uri, "version": 3}, "contentChanges": [{"text": "func twice (x: float) : float { return x * 2.0; }"}]}},
            {"id": 2, "method": "shutdown"},
            {"method": "exit"},
        ]
        responses = self.lsp(messages)
        diagnostics = [r["params"] for r in responses if r.get("method") == "textDocument/publishDiagnostics"]
        errors = [d for d in diagnostics if d["diagnostics"]]
        self.assertTrue(errors)
        for result in errors:
            self.assertEqual(result["uri"], library_uri)
            for item in result["diagnostics"]:
                self.assertIn("missing", item["message"])
                self.assertNotIn("at least one graph", item["message"])
        self.assertTrue(any(d["uri"] == library_uri and not d["diagnostics"] for d in diagnostics))


if __name__ == "__main__":
    unittest.main()

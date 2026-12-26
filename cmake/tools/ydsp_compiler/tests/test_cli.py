# Copyright (c) 2026 - kunitoki@gmail.com
# ISC license: https://www.isc.org/licenses/
"""Run manually: python3 test_cli.py /absolute/path/to/yup_dsp_compiler"""

import json
from pathlib import Path
import struct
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
            # The server escapes the colon of a Windows drive, as_uri() does not.
            responses.append(json.loads(data[:length].replace(b"%3A", b":")))
            data = data[length:]
        return responses

    def test_standard_library_is_self_contained(self):
        source = """import std.math.Wavetable as wave;
            processor Player { input stream x; output stream y;
                process { y = wave.linear (0, 0, x); }
            }
            graph Main { node p = Player; input p.x; output p.y; }"""
        (self.root / "Main.ydsp").write_text(source)
        (self.root / "Patch.ydsp-project").write_text("formatVersion: 1\nmain: Main\nsources: [Main.ydsp]\n")
        for patch in ("Main.ydsp", "Patch.ydsp-project"):
            with self.subTest(patch=patch):
                result = self.invoke("generate", patch, "--output", "gen", "--depfile", "gen/Main.d")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertNotIn("Wavetable", (self.root / "gen/Main.d").read_text())
                result = self.invoke(patch, "--output", "Main.ydsb")
                self.assertEqual(result.returncode, 0, result.stderr)
                # Main -> Wavetable -> SamplePlayback -> Interpolation, no unrelated modules.
                self.assertIn("sources: 4\n", self.invoke("--inspect", "Main.ydsb").stdout)

    def test_standard_library_does_not_shadow_relative_imports_or_fall_back_to_disk(self):
        for name in ("math", "std/math"):
            folder = self.root / name
            folder.mkdir(parents=True)
            (folder / "Local.ydsp").write_text(self.gain)
        for prefix in ("", "std."):
            (self.root / "Main.ydsp").write_text(self.source.replace("lib.Gain", prefix + "math.Local", 1))
            result = self.invoke("graph", "Main.ydsp")
            if prefix:
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("Unknown standard library module 'std.math.Local'", result.stderr)
            else:
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_version_matches_bundle_metadata_and_generated_kernel(self):
        result = self.invoke("--version")
        self.assertEqual(result.returncode, 0, result.stderr)
        versions = dict(line.split(": ", 1) for line in result.stdout.splitlines())
        result = self.invoke("Main.ydsp", "--output", "patch.ydsb")
        self.assertEqual(result.returncode, 0, result.stderr)
        data = (self.root / "patch.ydsb").read_bytes()
        metadata = struct.unpack_from("<4i", data, data.index(b"META") + 8)
        for key, value in zip(("language", "runtime ABI", "native ABI", "codegen revision"), metadata):
            self.assertEqual(versions[key], str(value))
        result = self.invoke("generate", "Main.ydsp", "--output", "generated", "--name", "Patch")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"kernelAbiVersion = {versions['C11 kernel ABI']};", (self.root / "generated/Patch.h").read_text())
        self.assertEqual(self.invoke("--version", "Main.ydsp").returncode, 2)

    def test_recompiling_to_same_path_replaces_the_bundle(self):
        for source, version in (("Main.ydsp", 2), ("Patch.ydsp-project", 3)):
            with self.subTest(source=source):
                result = self.invoke(source, "--output", "patch.ydsb")
                self.assertEqual(result.returncode, 0, result.stderr)
                data = (self.root / "patch.ydsb").read_bytes()
                self.assertEqual(len(data), struct.unpack_from("<I", data, 4)[0] + 8)
                inspected = self.invoke("--inspect", "patch.ydsb", "--list")
                self.assertEqual(inspected.returncode, 0, inspected.stderr)
                self.assertIn(f"bundle format: {version}\n", inspected.stdout)
                self.assertIn("sources: 2", inspected.stdout)
                self.assertIn("source-0 (root)", inspected.stdout)

    def test_graph_reports_resolved_ports_latency_and_execution(self):
        (self.root / "lib/Gain.ydsp").write_text(self.gain.replace("Gain {", "Gain [[ latency: 8 ]] {"))
        for source in ("Main.ydsp", "Patch.ydsp-project"):
            with self.subTest(source=source):
                result = self.invoke("graph", source, "--json")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stdout, self.invoke("graph", source, "--json").stdout)
                graph = json.loads(result.stdout)
                self.assertEqual(graph["latencySamples"], 8)
                self.assertEqual(graph["topologicalOrder"], [0])
                self.assertEqual(graph["nodes"][0]["name"], "p")
                self.assertEqual(graph["nodes"][0]["latencySamples"], 8)
                self.assertEqual(graph["ports"], graph["nodes"][0]["ports"])
                self.assertEqual(graph["ports"][0], {"name": "in", "kind": "inputStream", "type": "float32", "channelCount": 1})
                self.assertEqual([(e["srcNode"], e["srcPort"], e["dstNode"], e["dstPort"])
                                  for e in graph["edges"]], [(-1, 0, 0, 0), (0, 0, -1, 0)])
                report = graph["executionReport"]
                self.assertTrue(report["provenRealtimeSafe"])
                self.assertGreater(report["kernels"][0]["instructionCount"], 0)
                self.assertTrue(report["kernels"][0]["iterationExpression"])

    def test_graph_and_generation_report_voice_costs_without_assuming_host_limits(self):
        (self.root / "Voice.ydsp").write_text("""
            processor Voice {
                input event notes;
                input stream previous;
                output stream out;
                state float level;
                event notes (e: noteOn) { level = e.velocity; }
                process { out = level + previous * 0.25; }
            }
            graph Main {
                node v = Voice[2] / 4;
                input v.notes; output v.out;
                connection { v.out -> [1] -> v.previous; }
            }
        """)
        for args in (("graph", "Voice.ydsp", "--json"),
                     ("generate", "Voice.ydsp", "--output", "generated", "--optimization-report")):
            result = self.invoke(*args)
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)["executionReport"]
            self.assertIsNone(report["prepared"])
            self.assertIn("resamplerInternals", report["unknownCosts"])
            self.assertEqual(report["eventHandlers"][0]["eventInput"], "notes")
            node, = report["nodes"]
            self.assertEqual((node["voiceCount"], node["rateDivider"], node["voiceScratchChannels"]), (2, 4, 1))
            self.assertGreaterEqual(node["feedbackRegion"], 0)

    def test_graph_reports_transform_sizes_and_directions(self):
        (self.root / "Spectrum.ydsp").write_text("""
            processor Spectral {
                output stream out;
                state float frame[128], bins[256];
                process { fft (frame, bins); ifft (bins, frame); out = frame[0]; }
            }
            graph Main { node p = Spectral; output p.out; }
        """)
        result = self.invoke("graph", "Spectrum.ydsp", "--json")
        self.assertEqual(result.returncode, 0, result.stderr)
        kernel = json.loads(result.stdout)["executionReport"]["kernels"][0]
        self.assertEqual(kernel["transforms"], [
            dict(operation=op, size=128, bounded=True, iterationExpression=kernel["iterationExpression"])
            for op in ("fft", "ifft")
        ])
        generated = self.invoke("generate", "Spectrum.ydsp", "--output", "generated", "--optimization-report")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        exported = json.loads(generated.stdout)["executionReport"]["kernels"][0]
        self.assertEqual(exported["transforms"], kernel["transforms"])

    def test_graph_selects_project_main_and_rejects_invalid_inputs(self):
        result = self.invoke("graph", "Patch.ydsp-project", "--main", "Gain")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout)["nodes"][0]["processor"], "Gain")
        for args in ((), ("Main.ydsp", "--main", "Main"), ("Patch.ydsp-project", "--main"),
                     ("Patch.ydsp-project", "--main", "--json"), ("Main.ydsp", "--unknown"),
                     ("missing.ydsp",), ("Patch.ydsp-project", "--main", "Missing")):
            with self.subTest(args=args):
                result = self.invoke("graph", *args)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertTrue(result.stderr)

    def render(self, request, source="Main.ydsp", *args):
        (self.root / "probe.json").write_text(json.dumps(request))
        return self.invoke("render", source, "--request", "probe.json", *args)

    def test_tune_replays_the_probe_and_reports_a_reusable_schedule(self):
        request = dict(sampleRate=44100, blocks=[1, 17, 3], inputs=[[0.125] * 21],
                       reference=[[0.25] * 21], absTolerance=0, relTolerance=0)
        (self.root / "probe.json").write_text(json.dumps(request))
        args = ("tune", "Patch.ydsp-project", "--main", "Main", "--request", "probe.json")
        result = self.invoke(*args)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report["sampleRate"], 44100)
        self.assertEqual(report["frames"], 21)
        self.assertFalse(report["fastMath"])
        ratios = {item["schedule"]: item["relativeToAutomatic"] for item in report["candidates"] if "nsPerSample" in item}
        policies = ["automatic", "natural", "latency", "pressure", "mix2", "mix4"]
        winner = min(policies, key=ratios.__getitem__)
        prefix = "" if winner == "automatic" else winner + "+"
        flags = ["separate", "rolled", "separate+rolled", "samples", "separate+samples",
                 "rolled+samples", "separate+rolled+samples"]
        self.assertCountEqual([item["schedule"] for item in report["candidates"]],
                              policies + [prefix + flag for flag in flags])
        self.assertEqual(len(ratios), 13)
        self.assertEqual(ratios["automatic"], 1.0)
        fastest = min(ratios.values())
        if fastest >= 0.95:
            self.assertEqual(report["schedule"], "automatic")
        else:
            self.assertEqual(ratios[report["schedule"]], fastest)
        generated = self.invoke("generate", "Patch.ydsp-project", "--output", "gen", "--no-fast-math",
                                "--loop-schedule", report["schedule"], "--optimization-report")
        self.assertEqual(generated.returncode, 0, generated.stderr)
        self.assertEqual(json.loads(generated.stdout)["loopSchedule"], report["schedule"])

        request["reference"][0][-1] = 0
        (self.root / "probe.json").write_text(json.dumps(request))
        rejected = self.invoke(*args)
        self.assertEqual(rejected.returncode, 1)
        self.assertIn("differs from reference", rejected.stderr)
        self.assertFalse(rejected.stdout)

    def test_tune_fast_math_and_reject_unknown_schedule(self):
        result = self.invoke("tune", "Main.ydsp", "--fast-math")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(json.loads(result.stdout)["fastMath"])
        for name in ("unknown", "mix2+mix4", "rolled+rolled", "latency+", "pressure+unknown"):
            invalid = self.invoke("generate", "Main.ydsp", "--output", "gen", "--loop-schedule", name)
            self.assertEqual(invalid.returncode, 2, name)
            self.assertFalse((self.root / "gen").exists())

    def test_generate_pins_combined_schedule(self):
        for name in ("rolled", "mix2+rolled", "mix4+separate+rolled+samples"):
            result = self.invoke("generate", "Main.ydsp", "--output", "gen",
                                 "--loop-schedule", name, "--optimization-report")
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["loopSchedule"], name)
            self.assertFalse(report["unrollingEnabled"])

    def test_render_replays_irregular_blocks_and_compares_reference(self):
        request = dict(sampleRate=48000, blocks=[1, 3, 2], inputs=[[0, 1, -1, 0.25, 2, 0]])
        result = self.render(request)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, self.render(request, "Patch.ydsp-project", "--main", "Main").stdout)
        outputs = json.loads(result.stdout)["outputs"]
        self.assertEqual(outputs, [[0, 2, -2, 0.5, 4, 0]])
        request.update(reference=outputs, absTolerance=0.125, relTolerance=0.25)
        outputs[0][:2] = [0.125, 1.5]
        result = self.render(request)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(json.loads(result.stdout)["comparison"]["passed"])
        request["relTolerance"] = 0
        result = self.render(request)
        self.assertEqual(result.returncode, 1)
        comparison = json.loads(result.stdout)["comparison"]
        self.assertFalse(comparison["passed"])
        self.assertEqual(comparison["firstMismatch"]["sample"], 1)
        self.assertEqual(comparison["maxAbsoluteError"], 0.5)

    def test_render_compares_previous_output_across_block_partitions(self):
        request = dict(sampleRate=48000, blocks=[1, 2], inputs=[[0, 1, -1]])
        original = self.render(request)
        self.assertEqual(original.returncode, 0, original.stderr)
        (self.root / "baseline.json").write_text(original.stdout)
        request.update(blocks=[3], absTolerance=0.125, relTolerance=0.25)
        args = ("Patch.ydsp-project", "--main", "Main", "--reference", "baseline.json")
        result = self.render(request, *args)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(json.loads(result.stdout)["comparison"]["passed"])
        request["inputs"][0][2] = 0
        result = self.render(request, *args)
        self.assertEqual(result.returncode, 1)
        mismatch = json.loads(result.stdout)["comparison"]["firstMismatch"]
        self.assertEqual((mismatch["sample"], mismatch["absoluteError"], mismatch["allowedError"]), (2, 2, 0.625))
        for change in (dict(sampleRate=44100), dict(reference=[[0, 2, -2]]), dict(blocks=[1], inputs=[[0]])):
            with self.subTest(change=change):
                result = self.render({**request, **change}, *args)
                self.assertEqual(result.returncode, 1)
                self.assertEqual(result.stdout, "")
                self.assertTrue(result.stderr)
        request["inputs"][0][2] = -1
        (self.root / "baseline.json").write_text(json.dumps(json.loads(original.stdout) | dict(blocks=[2])))
        result = self.render(request, *args)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        self.assertIn("Reference", result.stderr)

    def test_render_checks_reference_blocks_without_audio_outputs(self):
        (self.root / "Main.ydsp").write_text("""
            processor Relay {
                input event notes;
                output event bus;
                event notes (e: noteOn) { emit noteOn (pitch: e.pitch, velocity: e.velocity) -> bus; }
                process {}
            }
            graph Main { node p = Relay; input p.notes; output p.bus; }
        """)
        request = dict(sampleRate=48000, blocks=[1, 2], inputs=[], events=[dict(sample=1, input=0, midi=[144, 60, 127])])
        original = self.render(request)
        self.assertEqual(original.returncode, 0, original.stderr)
        baseline = json.loads(original.stdout)
        self.assertEqual(baseline["outputs"], [])
        path = self.root / "baseline.json"
        path.write_text(original.stdout)
        args = ("Main.ydsp", "--reference", path.name)
        request.update(blocks=[3], absTolerance=0, relTolerance=0)
        result = self.render(request, *args)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(json.loads(result.stdout)["comparison"]["passed"])
        del baseline["blocks"]
        for change in ({}, dict(blocks=[]), dict(blocks=[2]), dict(blocks=[0, 3]), dict(blocks=[True, 2])):
            with self.subTest(change=change):
                path.write_text(json.dumps(baseline | change))
                result = self.render(request, *args)
                self.assertEqual(result.returncode, 1)
                self.assertEqual(result.stdout, "")
                self.assertIn("Reference", result.stderr)

    def test_render_midi_and_parameter_steps_use_absolute_samples(self):
        (self.root / "Main.ydsp").write_text("""
            processor Gate {
                input event midi; input parameter float gain = 1.0; output stream out;
                state float level;
                event midi (e: noteOn) { level = 1.0; }
                event midi (e: noteOff) { level = 0.0; }
                process { out = level * gain; }
            }
            graph Main {
                input event midi; output stream out; node p = Gate;
                connection { midi -> p.midi; p.out -> out; }
            }""")
        events = [dict(sample=1, input=0, midi=[144, 60, 127]),
                  dict(sample=3, parameter="p.gain", value=0.5),
                  dict(sample=4, parameter="p.gain", value=0.25),
                  dict(sample=6, input=0, midi=[128, 60, 0])]
        for blocks in ([3, 2, 1, 1], [7]):
            result = self.render(dict(sampleRate=44100, blocks=blocks, inputs=[], events=events))
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout)["outputs"], [[0, 1, 1, 0.5, 0.25, 0.25, 0]])

    def test_render_transport_tracks_blocks_and_event_splits(self):
        (self.root / "Main.ydsp").write_text("""
            processor Clock {
                input event notes;
                output stream elapsed, beat;
                state int64 origin;
                event notes (e: noteOn) { origin = hostTimeInSamples; }
                process {
                    elapsed = float (hostTimeInSamples - origin);
                    beat = float (hostPpq);
                }
            }
            graph Main { node c = Clock; input c.notes; output c.elapsed; output c.beat; }
        """)
        position = dict(playing=True, bpm=120, ppq=1.5, timeInSamples=-3)
        probe = dict(sampleRate=32768, inputs=[], transport=position,
                     events=[dict(sample=3, input=0, midi=[144, 60, 127])])
        for blocks in ([6], [2, 3, 1]):
            result = self.render(dict(probe, blocks=blocks))
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(json.loads(result.stdout)["outputs"],
                             [[-3, -2, -1, 0, 1, 2], [1.5 + i / 16384 for i in range(6)]])
        position.update(playing=False, timeInSamples=9007199254740993)
        result = self.render(dict(probe, blocks=[2, 4]))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads(result.stdout)["outputs"][0][3:], [0, 0, 0])
        for invalid in (dict(bpm=0), dict(playing=1), dict(timeInSamples=1.5), dict(tempo=120)):
            result = self.render(dict(probe, blocks=[6], transport=position | invalid))
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(result.stdout)

    def test_render_rejects_unbound_project_samples(self):
        (self.root / "sample.raw").write_bytes(b"\x00\x00")
        (self.root / "Patch.ydsp-project").write_text(self.manifest + "samples: [{slot: 0, path: sample.raw}]\n")
        result = self.render(dict(sampleRate=48000, blocks=[1], inputs=[[0]]), "Patch.ydsp-project")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        self.assertIn("sample PCM data", result.stderr)

    def test_render_binds_planar_pcm_and_reports_midi_across_blocks(self):
        (self.root / "Main.ydsp").write_text("""
            processor P {
                input stream x;
                output stream y;
                output event notes;
                process {
                    y = x * readSample (0, 1, 1) * sampleSourceRate (0) / sampleRate;
                    if (x > 0.0) { emit noteOn (pitch: 60, velocity: 1.0) -> notes; }
                }
            }
            graph Main { node p = P; input p.x; output p.y; output p.notes; }
        """)
        (self.root / "Patch.ydsp-project").write_text(self.manifest + "samples: [{slot: 0, path: room.raw}]\n")
        probe = dict(sampleRate=48000, blocks=[1, 2], inputs=[[1, 0, 2]],
                     samples=[dict(sampleRate=24000, channels=[[0, 0], [0, 0.5]])])
        result = self.render(probe, "Patch.ydsp-project")
        self.assertEqual(result.returncode, 0, result.stderr)
        rendered = json.loads(result.stdout)
        self.assertEqual(rendered["outputs"], [[0.25, 0, 0.5]])
        self.assertEqual(rendered["midiOut"], [dict(sample=i, midi=[144, 60, 127]) for i in (0, 2)])
        for channels in ([], [[]], [[1, 2], [3]], [[1e40]]):
            probe["samples"][0]["channels"] = channels
            self.assertNotEqual(self.render(probe, "Patch.ydsp-project").returncode, 0)

    def test_render_quantized_automation_preserves_partial_groups(self):
        (self.root / "Main.ydsp").write_text("""
            processor Control {
                input parameter float value = 0.0;
                output stream out;
                process { out = value; }
            }
            graph Main { node c = Control / 4; output c.out; }
        """)
        events = [dict(sample=i, parameter="c.value", value=v) for i, v in ((1, 9), (3, 1), (7, 0))]
        probe = dict(sampleRate=48000, blocks=[512], inputs=[], events=events)
        self.assertNotEqual(self.render(probe).returncode, 0)
        probe["allowQuantizedAutomation"] = True
        whole = self.render(probe)
        self.assertEqual(whole.returncode, 0, whole.stderr)
        audio = json.loads(whole.stdout)["outputs"]
        self.assertGreater(max(map(abs, audio[0])), 0)
        split = self.render(dict(probe, blocks=[1, 2, 1, 2, 1, 505], events=events[1:]))
        self.assertEqual(split.returncode, 0, split.stderr)
        self.assertEqual(audio, json.loads(split.stdout)["outputs"])

    def test_render_rejects_invalid_probes_without_output(self):
        for invalid in (dict(blocks=[0]), dict(blocks=[65537]), dict(inputs=[]),
                        dict(inputs=[[1e40]]), dict(inputs=[[False]]), dict(inputs=[[1, 2]]),
                        dict(allowQuantizedAutomation=1),
                        dict(reference=[[0]]), dict(reference=[], absTolerance=0, relTolerance=0),
                        dict(reference=[[0]], absTolerance=-1, relTolerance=0),
                        dict(events=[dict(sample=1, parameter="missing", value=1)]),
                        dict(events=[dict(sample=0, input=0, midi=[144, 60, 127])])):
            with self.subTest(invalid=invalid):
                result = self.render(dict(sampleRate=48000, blocks=[1], inputs=[[1]]) | invalid)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertTrue(result.stderr)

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

    def test_generate_escapes_depfile_paths(self):
        folder = "Patch $1#2" if sys.platform == "win32" else r"Patch $1#2\mix"
        project = self.root / folder
        project.mkdir()
        (self.root / "Main.ydsp").rename(project / "Main.ydsp")
        (self.root / "lib").rename(project / "lib")
        (project / "room $3#4.raw").write_bytes(b"\xff\x00")
        (project / "Patch.ydsp-project").write_text(self.manifest + 'samples: [{slot: 0, path: "room $3#4.raw"}]\n')

        result = self.invoke("generate", Path(folder) / "Patch.ydsp-project", "--output", folder,
                             "--name", "Patch", "--depfile", "Patch.d")
        self.assertEqual(result.returncode, 0, result.stderr)
        lines = (self.root / "Patch.d").read_text().splitlines()
        prefix = project.resolve().as_posix().replace(" ", "\\ ").replace("$", "$$").replace("#", "\\#")
        self.assertEqual(lines[0], prefix + "/Patch.c: \\")
        self.assertCountEqual([line.removesuffix(" \\").strip() for line in lines[1:]],
                              [prefix + "/" + name for name in ("Patch.ydsp-project", "Main.ydsp", "lib/Gain.ydsp", r"room\ $$3\#4.raw")])

    def test_sample_dependencies_are_not_dsp_sources(self):
        (self.root / "room ir.raw").write_bytes(b"\xff\x00")
        (self.root / "Patch.ydsp-project").write_text(self.manifest + "samples: [{slot: 0, path: room ir.raw}]\n")
        for args in (("generate", "Patch.ydsp-project", "--output", "generated"), ("Patch.ydsp-project", "--output", "Patch.ydsb")):
            result = self.invoke(*args, "--depfile", "Patch.d")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn(r"room\ ir.raw", (self.root / "Patch.d").read_text())
        inspected = self.invoke("graph", "Patch.ydsp-project", "--json")
        self.assertEqual(inspected.returncode, 0, inspected.stderr)
        self.assertEqual(json.loads(inspected.stdout)["samples"], [{"slot": 0, "path": "room ir.raw"}])
        bundled = self.invoke("--inspect", "Patch.ydsb", "--list")
        self.assertEqual(bundled.returncode, 0, bundled.stderr)
        self.assertIn("bundle format: 4\n", bundled.stdout)
        self.assertIn("sample 0: room ir.raw, 2 bytes", bundled.stdout)
        result = self.invoke("run", "Patch.ydsp-project")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("host sample decoder", result.stderr)

    def test_generate_reports_portable_c_without_changing_output(self):
        for source in ("Main.ydsp", "Patch.ydsp-project"):
            args = ("generate", source, "--output", "generated", "--name", "Probe", "--no-fast-math")
            plain = self.invoke(*args)
            self.assertEqual(plain.returncode, 0, plain.stderr)
            self.assertFalse(plain.stdout)
            kernel = self.root / "generated/Probe.c"
            before = kernel.read_bytes()
            result = self.invoke(*args, "--optimization-report")
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["target"], "Portable C11")
            self.assertFalse(report["fastMath"])
            self.assertEqual(report["kernelSourceBytes"], len(before.replace(b"\r\n", b"\n")))
            self.assertEqual(kernel.read_bytes(), before)

    def test_generate_selects_c11_target_independently_of_host(self):
        args = ("generate", "Patch.ydsp-project", "--output", "generated", "--optimization-report", "--c11-target")
        for target, name, width in (("avx2", "AVX2 C11", 8), ("portable", "Portable C11", 4)):
            result = self.invoke(*args, target)
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["target"], name)
            self.assertEqual(report["vectorWidth"], width)
            self.assertEqual(report["executionReport"]["kernels"][0]["vectorWidth"], width)
            kernel = (self.root / "generated/Patch.c").read_text()
            self.assertEqual("This YDSP patch requires AVX2" in kernel, target == "avx2")

        self.assertEqual(self.invoke(*args, "host").returncode, 2)
        self.assertEqual(self.invoke(*args).returncode, 2)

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

    def test_lsp_reports_project_errors_found_after_the_analysis(self):
        uri = (self.root / "lib/Gain.ydsp").as_uri()
        source = ("func first (a: float[]) : float { return a[0]; }\n"
                  "func read (a: float[]) : float { return first (slice (a, 1, 2)); }\n"
                  "processor Gain { input stream in; output stream out; state float table[2]; process { out = in * read (table); } }")
        responses = self.lsp([
            {"method": "initialize", "id": 1, "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": uri, "version": 1, "text": source}}},
            {"method": "exit"},
        ])
        errors = [(d["params"]["uri"], item["range"]["start"]["line"], item["message"]) for d in responses
                  if d.get("method") == "textDocument/publishDiagnostics" for item in d["params"]["diagnostics"]]
        self.assertIn((uri, 1, "Slice range is out of bounds for view of length 2"), errors)

    def test_lsp_symbols_follow_unsaved_edits_and_utf16_positions(self):
        uri = (self.root / "Functions.ydsp").as_uri()
        document = {"uri": uri}
        prefix = "/* \U0001f3b5 */ func "
        source = prefix + "twice<T> (x: T) : T { return x + x; }"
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

    def test_lsp_semantic_tokens_follow_unsaved_edits_and_utf16_ranges(self):
        document = {"uri": (self.root / "lib/Gain.ydsp").as_uri()}
        request = {"method": "textDocument/semanticTokens/full", "params": {"textDocument": document}}
        main_request = {**request, "params": {"textDocument": {"uri": (self.root / "Main.ydsp").as_uri()}}}
        source = ('/* 🎵 */ func twice (x: float) : float { return sin (x) * 2.0; }\n'
                  'processor Tone { output stream out; state float phase;\n'
                  '  process { out = twice (phase / sampleRate); } }')
        changed = 'declare name "🎵"; enum Mode { mute, bypass }'
        responses = self.lsp([
            {"method": "initialize", "id": 1, "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {**document, "version": 1, "text": source}}},
            {**request, "id": 2},
            {"method": "textDocument/didChange", "params": {"textDocument": {**document, "version": 2},
                                                            "contentChanges": [{"text": changed}]}},
            {**request, "id": 3},
            {**main_request, "id": 5},
            {"method": "textDocument/didClose", "params": {"textDocument": document}},
            {**request, "id": 4},
            {**main_request, "id": 6},
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        provider = results[1]["capabilities"]["semanticTokensProvider"]
        self.assertTrue(provider["full"])
        legend = provider["legend"]

        def decode(result, text):
            lines = [line.encode("utf-16-le") for line in text.splitlines()]
            data = results[result]["data"]
            self.assertEqual(len(data) % 5, 0)
            line = start = end = 0
            tokens = []
            for i in range(0, len(data), 5):
                delta, offset, length, kind, flags = data[i:i + 5]
                line += delta
                start = offset if delta else start + offset
                self.assertGreaterEqual(start, 0 if delta else end)
                self.assertGreater(length, 0)
                end = start + length
                self.assertLessEqual(end * 2, len(lines[line]))
                modifiers = {name for bit, name in enumerate(legend["tokenModifiers"]) if flags & (1 << bit)}
                tokens.append((lines[line][start * 2:end * 2].decode("utf-16-le"), legend["tokenTypes"][kind], modifiers))
            return tokens

        tokens = decode(2, source)
        for expected in [("func", "keyword", set()), ("twice", "function", {"declaration"}),
                         ("twice", "function", set()), ("x", "parameter", set()),
                         ("sin", "function", {"defaultLibrary"}), ("*", "operator", set()),
                         ("2.0", "number", set()), ("Tone", "class", {"declaration"}),
                         ("phase", "property", {"declaration"}), ("out", "property", set()),
                         ("sampleRate", "variable", {"defaultLibrary", "readonly"})]:
            self.assertIn(expected, tokens)
        tokens = decode(3, changed)
        self.assertIn(('"🎵"', "string", set()), tokens)
        self.assertIn(("Mode", "enum", {"declaration"}), tokens)
        self.assertIn(("mute", "enumMember", {"declaration"}), tokens)
        self.assertIn(("Gain", "class", {"declaration"}), decode(4, self.gain))
        self.assertNotIn(("Gain", "class", set()), decode(5, self.source))
        main = decode(6, self.source)
        self.assertIn(("Gain", "class", set()), main)
        self.assertIn(("Main", "class", {"declaration"}), main)
        self.assertIn(("p", "variable", {"declaration"}), main)

    def test_lsp_definition_follows_import_overlays_and_close(self):
        main = (self.root / "Main.ydsp").as_uri()
        library = (self.root / "lib/Gain.ydsp").as_uri()
        source = self.source.replace("node p", "/* 🎵 */ node p")
        prefix = "\n/* 🎵 */ processor "
        changed = self.gain.replace("processor ", prefix)

        def definition(request, word):
            column = len(source[:source.index(word)].encode("utf-16-le")) // 2
            return {"id": request, "method": "textDocument/definition", "params": {
                "textDocument": {"uri": main}, "position": {"line": 0, "character": column}}}

        responses = self.lsp([
            {"method": "initialize", "id": 1, "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": main, "version": 1, "text": source}}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": library, "version": 1, "text": self.gain}}},
            {"method": "textDocument/didChange", "params": {"textDocument": {"uri": library, "version": 2},
                                                            "contentChanges": [{"text": changed}]}},
            definition(2, "Gain;"),
            definition(3, "out ->"),
            definition(4, "p.out"),
            {"method": "textDocument/didClose", "params": {"textDocument": {"uri": library}}},
            definition(5, "Gain;"),
            {"method": "textDocument/didOpen", "params": {"textDocument": {
                "uri": (self.root / "Patch.ydsp-project").as_uri(), "version": 1,
                "text": self.manifest.replace(", lib/Gain.ydsp", "")}}},
            definition(6, "Gain;"),
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        self.assertTrue(results[1]["capabilities"]["definitionProvider"])
        start = len(prefix.splitlines()[1].encode("utf-16-le")) // 2
        self.assertEqual(results[2], {"uri": library, "range": {
            "start": {"line": 1, "character": start}, "end": {"line": 1, "character": start + 4}}})
        self.assertEqual(results[3]["uri"], library)
        self.assertEqual(results[3]["range"]["start"], {"line": 1, "character": start + self.gain.index("out;") - len("processor ")})
        self.assertEqual(results[4]["uri"], main)
        self.assertEqual(results[4]["range"]["start"]["character"], source.index("p =") + 1)
        self.assertEqual(results[5]["range"]["start"], {"line": 0, "character": len("processor ")})
        self.assertIsNone(results[6])

    def test_lsp_definition_uses_active_scope_and_ignores_comments(self):
        uri = (self.root / "Functions.ydsp").as_uri()
        source = ("func first (x: float) : float { let y = x; return y; }\n"
                  "func second (x: float) : float {\n"
                  "    let y = x;\n"
                  "    return y; // y\n}")
        messages = [{"method": "initialize", "id": 1, "params": {}},
                    {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": uri, "version": 1, "text": source}}}]
        for request, line, column in [(2, 2, 12), (3, 3, 11), (4, 3, 17), (5, 99, 0)]:
            messages.append({"id": request, "method": "textDocument/definition", "params": {
                "textDocument": {"uri": uri}, "position": {"line": line, "character": column}}})
        results = {r["id"]: r["result"] for r in self.lsp(messages + [{"method": "exit"}]) if "id" in r}
        self.assertEqual(results[2]["range"]["start"], {"line": 1, "character": 13})
        self.assertEqual(results[3]["range"]["start"], {"line": 2, "character": 8})
        self.assertIsNone(results[4])
        self.assertIsNone(results[5])

    def test_lsp_definition_of_tuple_and_vector_locals_and_scheduled_events(self):
        uri = (self.root / "Keys.ydsp").as_uri()
        source = ("func split (x: float) : (float, float) { return (x, x * 0.5); }\n"
                  "processor Keys {\n"
                  "    input event midi; input stream in; output stream out; output event gate;\n"
                  "    state int hold = 4;\n"
                  "    event midi (e: noteOn) {\n"
                  "        cancel gate;\n"
                  "        emit controlChange (control: 64, value: 1.0) -> gate after hold;\n"
                  "    }\n"
                  "    process {\n"
                  "        let (a, b) = split (in);\n"
                  "        float<4> v = float<4>(a);\n"
                  "        out = b + v[0];\n"
                  "    }\n}")
        lines = source.splitlines()
        uses = [(2, 5, "gate", 2, "gate"), (3, 6, "gate", 2, "gate"), (4, 6, "hold", 3, "hold"),
                (5, 10, "a)", 9, "a,"), (6, 11, "b +", 9, "b)"), (7, 11, "v[", 10, "v =")]
        messages = [{"method": "initialize", "id": 1, "params": {}},
                    {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": uri, "version": 1, "text": source}}}]
        for request, line, use, _, _ in uses:
            messages.append({"id": request, "method": "textDocument/definition", "params": {
                "textDocument": {"uri": uri}, "position": {"line": line, "character": lines[line].index(use)}}})
        results = {r["id"]: r["result"] for r in self.lsp(messages + [{"method": "exit"}]) if "id" in r}
        for request, use_line, use, line, declaration in uses:
            with self.subTest(line=use_line, use=use):
                self.assertEqual(results[request]["range"]["start"], {"line": line, "character": lines[line].index(declaration)})

    def test_lsp_transform_help_tracks_unsaved_statements(self):
        document = {"uri": (self.root / "Transforms.ydsp").as_uri()}
        prefix = "processor Test { state float frame[64], bins[128]; process block { /* 🎵 */ "
        source = prefix + "fft (frame, bins); // ifft (bins, frame);\n} }"

        def request(number, method, text):
            return {"id": number, "method": "textDocument/" + method, "params": {
                "textDocument": document, "position": {"line": 0, "character": len((prefix + text).encode("utf-16-le")) // 2}}}

        responses = self.lsp([
            {"method": "initialize", "id": 1, "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {**document, "version": 1, "text": source}}},
            request(2, "completion", ""),
            request(3, "hover", "ff"),
            request(4, "signatureHelp", "fft ("),
            request(5, "hover", "fft (frame, bins); // if"),
            request(9, "completion", "fft (frame, bins); // if"),
            request(10, "completion", "fft ("),
            {"method": "textDocument/didChange", "params": {"textDocument": {**document, "version": 2},
                                                            "contentChanges": [{"text": prefix + "ifft (bins, "}]}},
            request(6, "completion", "if"),
            request(7, "hover", "if"),
            request(8, "signatureHelp", "ifft (bins, "),
            {"method": "textDocument/didChange", "params": {"textDocument": {**document, "version": 3},
                                                            "contentChanges": [{"text": prefix + "for i in 0..2 ff"}]}},
            request(11, "completion", "for i in 0..2 ff"),
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        self.assertIn("completionProvider", results[1]["capabilities"])
        self.assertTrue(results[1]["capabilities"]["hoverProvider"])
        self.assertEqual({item["label"] for item in results[2]}, {"fft", "ifft"})
        self.assertIsNone(results[5])
        self.assertEqual(results[9], [])
        self.assertEqual(results[10], [])
        self.assertEqual([item["label"] for item in results[11]], ["fft"])
        self.assertEqual([item["label"] for item in results[6]], ["ifft"])
        for index, name, args, active in [(3, "fft", ["frame: float32[N]", "bins: float32[2N]"], 0),
                                          (7, "ifft", ["bins: float32[2N]", "frame: float32[N]"], 1)]:
            label = f"{name} ({', '.join(args)})"
            self.assertIn(label, results[index]["contents"]["value"])
            help_result = results[index + 1]
            self.assertEqual(help_result["activeParameter"], active)
            signature = help_result["signatures"][0]
            self.assertEqual(signature["label"], label)
            self.assertEqual([p["label"] for p in signature["parameters"]], args)

    def test_lsp_completion_filters_helpers_in_unsaved_scopes(self):
        (self.root / "Patch.ydsp-project").write_text(self.manifest.replace("lib/Gain.ydsp]", "lib/Gain.ydsp, lib/Math.ydsp]"))
        document = {"uri": (self.root / "Main.ydsp").as_uri()}
        library = {"uri": (self.root / "lib/Gain.ydsp").as_uri()}
        source = ("import lib.Gain as g;\n"
                  "func scale (x: float) : float { return x; }\n"
                  "func scale (x: int) : int { return x; }\n"
                  "processor Other { func scatter (x: float) : float { return x; } process {} }\n"
                  "processor Test {\n"
                  "    func scan (x: float) : float { return g.scale(x); }\n"
                  "    process { /* 🎵 */ let y = scale(1.0); // sc\n} }")
        helper = "import Math; func scale<T> (x: T) : T { return x; } func twice (x: float) : float { return x + x; }"

        def complete(number, line, prefix):
            return {"id": number, "method": "textDocument/completion", "params": {
                "textDocument": document, "position": {"line": line, "character": len(prefix.encode("utf-16-le")) // 2}}}

        call = source.splitlines()[5].split("scale")[0]
        expression = source.splitlines()[6]
        changed = call + "Math.sq"
        responses = self.lsp([
            {"method": "textDocument/didOpen", "params": {"textDocument": {**document, "version": 1, "text": source}}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {**library, "version": 1, "text": helper}}},
            complete(1, 6, expression.split("scale")[0] + "sc"),
            complete(2, 6, expression),
            complete(3, 5, call),
            complete(4, 5, call + "sc"),
            {"method": "textDocument/didChange", "params": {"textDocument": {**library, "version": 2},
                                                            "contentChanges": [{"text": helper.replace("scale", "score")}]}},
            complete(5, 5, call + "sc"),
            {"method": "textDocument/didOpen", "params": {"textDocument": {
                "uri": (self.root / "lib/Math.ydsp").as_uri(), "version": 1,
                "text": "func square (x: float) : float { return x * x; }"}}},
            {"method": "textDocument/didChange", "params": {"textDocument": {**document, "version": 2},
                                                            "contentChanges": [{"text": "\n".join(source.splitlines()[:5] + [changed])}]}},
            complete(6, 5, changed),
            {"method": "textDocument/didClose", "params": {"textDocument": library}},
            complete(7, 5, call),
            {"method": "exit"},
        ])
        labels = {r["id"]: sorted(item["label"] for item in r["result"]) for r in responses if "id" in r}
        self.assertEqual(labels, {1: ["scale", "scan"], 2: [], 3: ["scale", "twice"], 4: ["scale"],
                                  5: ["score"], 6: ["square"], 7: []})

    def test_lsp_signature_help_tracks_nested_calls_and_unsaved_overloads(self):
        document = {"uri": (self.root / "Functions.ydsp").as_uri()}
        source = ("func scale (x: float) : float { return x; }\n"
                  "func scale (x: float, gain: float) : float { return x * gain; }\n"
                  "processor Test {\n"
                  "    func pair (a: float, b: float) : float { return a + b; }\n"
                  "    process { /* 🎵 */ let y = scale(pair(1.0, 2.0), /* , */ 3.0); }\n}")

        def signature(request, line, prefix):
            return {"id": request, "method": "textDocument/signatureHelp", "params": {
                "textDocument": document, "position": {"line": line, "character": len(prefix.encode("utf-16-le")) // 2}}}

        call = source.splitlines()[4]
        changed = source[:source.index("3.0")].replace("gain", "factor")
        responses = self.lsp([
            {"method": "initialize", "id": 1, "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {**document, "version": 1, "text": source}}},
            signature(2, 4, call.split("pair")[0]),
            signature(3, 4, call.split(" 2.0")[0]),
            signature(4, 4, call.split(", /*")[0]),
            signature(5, 4, call.split(";")[0]),
            signature(6, 0, "func scale ("),
            {"method": "textDocument/didChange", "params": {"textDocument": {**document, "version": 2},
                                                            "contentChanges": [{"text": changed}]}},
            signature(7, 4, changed.splitlines()[4]),
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        self.assertEqual(results[1]["capabilities"]["signatureHelpProvider"]["triggerCharacters"], ["(", ","])
        self.assertEqual([s["label"] for s in results[2]["signatures"]],
                         ["scale (x: float) : float", "scale (x: float, gain: float) : float"])
        self.assertEqual(results[3]["signatures"][0]["label"], "pair (a: float, b: float) : float")
        self.assertEqual(results[3]["activeParameter"], 1)
        self.assertEqual(results[4]["activeParameter"], 0)
        self.assertIsNone(results[5])
        self.assertIsNone(results[6])
        self.assertEqual(results[7]["activeSignature"], 1)
        self.assertEqual(results[7]["activeParameter"], 1)
        self.assertEqual(results[7]["signatures"][1]["parameters"], [{"label": "x: float"}, {"label": "factor: float"}])

    def test_lsp_completes_and_describes_standard_functions(self):
        document = {"uri": (self.root / "Main.ydsp").as_uri()}
        source = "import std.math.Units as u; func hz (x: float): float { return u.midiToHz (x); }"
        messages = [{"method": "textDocument/didOpen", "params": {
            "textDocument": {**document, "version": 1, "text": source}}}]
        for method, prefix in (("completion", "u.mi"), ("signatureHelp", "u.midiToHz (")):
            messages.append({"id": method, "method": "textDocument/" + method, "params": {
                "textDocument": document, "position": {"line": 0, "character": source.index(prefix) + len(prefix)}}})
        results = {r["id"]: r["result"] for r in self.lsp(messages + [{"method": "exit"}]) if "id" in r}
        self.assertIn("midiToHz", [item["label"] for item in results["completion"]])
        self.assertIn("pitch: T", results["signatureHelp"]["signatures"][0]["label"])

    def test_lsp_signature_help_follows_qualified_import_overlays(self):
        document = {"uri": (self.root / "Main.ydsp").as_uri()}
        library = {"uri": (self.root / "lib/Gain.ydsp").as_uri()}
        source = "import lib.Gain as g; func use (x: float) : float { return g.twice(x); }"
        helper = "func twice<T> (x: T) : T { return x + x; }"
        request = {"method": "textDocument/signatureHelp", "params": {
            "textDocument": document, "position": {"line": 0, "character": source.index("twice(") + 6}}}
        responses = self.lsp([
            {"method": "textDocument/didOpen", "params": {"textDocument": {**document, "version": 1, "text": source}}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {**library, "version": 1, "text": helper}}},
            {**request, "id": 1},
            {"method": "textDocument/didClose", "params": {"textDocument": library}},
            {**request, "id": 2},
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        self.assertEqual([s["label"] for s in results[1]["signatures"]], ["twice<T> (x: T) : T"])
        self.assertIsNone(results[2])

    def test_lsp_references_resolve_project_sources_and_unsaved_imports(self):
        main = (self.root / "Main.ydsp").as_uri()
        library = (self.root / "lib/Gain.ydsp").as_uri()
        source = self.source.replace("node p", "/* 🎵 */ node p")
        changed = self.gain.replace("process { ", "process {\n")

        def references(request, uri, column, include):
            return {"id": request, "method": "textDocument/references", "params": {
                "textDocument": {"uri": uri}, "position": {"line": 0, "character": column},
                "context": {"includeDeclaration": include}}}

        responses = self.lsp([
            {"method": "initialize", "id": 1, "params": {}},
            references(2, library, self.gain.index("out;"), False),
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": main, "version": 1, "text": source}}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": library, "version": 1, "text": self.gain}}},
            {"method": "textDocument/didChange", "params": {"textDocument": {"uri": library, "version": 2},
                                                            "contentChanges": [{"text": changed}]}},
            references(3, main, source.index("out ->") + 1, True),
            {"method": "textDocument/didClose", "params": {"textDocument": {"uri": library}}},
            references(4, main, source.index("out ->") + 1, False),
            references(5, main, source.index("lib.Gain;") + 1, True),
            references(6, main, source.index("Gain;") + 1, False),
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        self.assertTrue(results[1]["capabilities"]["referencesProvider"])

        def starts(request):
            return sorted((r["uri"], r["range"]["start"]["line"], r["range"]["start"]["character"])
                          for r in results[request])

        disk = (library, 0, self.gain.index("out ="))
        edited = (main, 0, source.index("out ->") + 1)
        self.assertEqual(starts(2), sorted([disk, (main, 0, self.source.index("out ->"))]))
        self.assertEqual(starts(3), sorted([edited, (library, 0, self.gain.index("out;")), (library, 1, 0)]))
        self.assertEqual(starts(4), sorted([edited, disk]))
        self.assertEqual(starts(5), [(main, 0, source.index("lib;")), (main, 0, source.index("lib.Gain;") + 1)])
        self.assertEqual(starts(6), [(main, 0, source.index("Gain;") + 1)])

    def test_lsp_references_distinguish_shadowed_names(self):
        uri = (self.root / "Functions.ydsp").as_uri()
        source = ("func first (x: float) : float { return x; }\n"
                  "func second (x: float) : float {\n"
                  "    if (x > 0.0) { let x = 1.0; return x; }\n"
                  "    return x; // x\n}")
        messages = [{"method": "textDocument/didOpen", "params": {"textDocument": {"uri": uri, "version": 1, "text": source}}}]
        for request, line, column, include in [(1, 1, 13, True), (2, 2, 23, False), (3, 3, 17, True)]:
            messages.append({"id": request, "method": "textDocument/references", "params": {
                "textDocument": {"uri": uri}, "position": {"line": line, "character": column},
                "context": {"includeDeclaration": include}}})
        results = {r["id"]: r["result"] for r in self.lsp(messages + [{"method": "exit"}]) if "id" in r}

        def location(line, column):
            return {"uri": uri, "range": {"start": {"line": line, "character": column},
                                          "end": {"line": line, "character": column + 1}}}

        self.assertCountEqual(results[1], [location(1, 13), location(2, 8), location(3, 11)])
        self.assertEqual(results[2], [location(2, source.splitlines()[2].index("x;"))])
        self.assertEqual(results[3], [])

    def test_lsp_navigates_each_overload_and_reports_ambiguous_candidates(self):
        library = (self.root / "lib/Gain.ydsp").as_uri()
        main = (self.root / "Main.ydsp").as_uri()
        helpers = ("func scale<T> (x: T) : T { return x; }\n"
                   "func scale (x: int) : int { return x; }\n"
                   "func scale (x: float, gain: float) : float { return x * gain; }")
        source = ("import lib.Gain as g;\n"
                  "func first () : float { return g.scale(1.0); }\n"
                  "func second () : int { return g.scale(1); }\n"
                  "func pair () : float { return g.scale(max(1.0, 2.0), 3.0); }\n"
                  "func editing () : float { return g.scale(missing); }")
        messages = [{"method": "textDocument/didOpen", "params": {
            "textDocument": {"uri": uri, "version": 1, "text": text}}}
            for uri, text in ((main, source), (library, helpers))]

        def request(number, method, uri, line, include=False):
            text = helpers if uri == library else source
            messages.append({"id": number, "method": "textDocument/" + method, "params": {
                "textDocument": {"uri": uri}, "position": {"line": line, "character": text.splitlines()[line].index("scale")},
                "context": {"includeDeclaration": include}}})

        for line in range(1, 5):
            request(line, "definition", main, line)
        request(5, "definition", library, 0)
        request(6, "references", library, 0)
        request(7, "references", main, 3, True)
        request(8, "references", main, 4, True)
        results = {r["id"]: r["result"] for r in self.lsp(messages + [{"method": "exit"}]) if "id" in r}

        def start(location):
            return location["uri"], location["range"]["start"]["line"]

        for number, line in ((1, 0), (2, 1), (3, 2), (5, 0)):
            self.assertEqual(start(results[number]), (library, line))
        self.assertEqual(list(map(start, results[4])), [(library, 0), (library, 1)])
        self.assertCountEqual(map(start, results[6]), [(main, 1), (main, 4)])
        self.assertCountEqual(map(start, results[7]), [(library, 2), (main, 3)])
        self.assertCountEqual(map(start, results[8]), [(library, 0), (library, 1), (main, 1), (main, 2), (main, 4)])

    def test_lsp_processor_overloads_hide_top_level_helpers(self):
        file = self.root / "Functions.ydsp"
        source = ("func scale (x: float) : float { return x; }\n"
                  "processor Test {\n"
                  "    func scale (x: float) : float { return x; }\n"
                  "    func scale (x: int) : int { return x; }\n"
                  "    func use (x: float) : float { return scale(x); }\n"
                  "    input stream signal; output stream out;\n"
                  "    process { out = scale(signal); }\n}")
        file.write_text(source)
        messages = [{"method": "textDocument/definition", "id": line, "params": {
            "textDocument": {"uri": file.as_uri()},
            "position": {"line": line, "character": source.splitlines()[line].index("scale")}}}
            for line in (4, 6)]
        results = self.lsp(messages + [{"method": "exit"}])
        self.assertEqual([r["result"]["range"]["start"]["line"] for r in results], [2, 2])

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

    def test_lsp_document_symbols_include_individual_endpoints_and_only_local_declarations(self):
        main = (self.root / "Main.ydsp").as_uri()
        library = (self.root / "lib/Gain.ydsp").as_uri()
        source = "processor Gain { input stream left, right; output stream mix; process { mix = left + right; } }"
        responses = self.lsp([
            {"id": 1, "method": "initialize", "params": {}},
            {"method": "textDocument/didOpen", "params": {"textDocument": {"uri": library, "version": 1, "text": source}}},
            {"id": 2, "method": "textDocument/documentSymbol", "params": {"textDocument": {"uri": library}}},
            {"id": 3, "method": "textDocument/documentSymbol", "params": {"textDocument": {"uri": main}}},
            {"method": "exit"},
        ])
        results = {r["id"]: r["result"] for r in responses if "id" in r}
        members = {item["name"]: item for item in results[2] if item["containerName"] == "Gain"}
        for name in ("left", "right", "mix"):
            start = source.index(name)
            self.assertEqual(members[name]["location"], {"uri": library, "range": {
                "start": {"line": 0, "character": start}, "end": {"line": 0, "character": start + len(name)}}})
        self.assertEqual({item["name"] for item in results[3] if item["containerName"] == "Main"}, {"in", "out", "p"})
        self.assertNotIn("Gain", [item["name"] for item in results[3]])


if __name__ == "__main__":
    unittest.main()

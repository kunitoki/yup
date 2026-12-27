# Copyright (c) 2026 - kunitoki@gmail.com
# ISC license: https://www.isc.org/licenses/
"""Run manually: python3 test_cli.py /absolute/path/to/yup_yui_tool"""

import base64
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

BINARY = str(Path(sys.argv.pop(1)).resolve())

VALID = "Component { Slider { id: knob; } }\n"
SYNTAX_ERROR = "Component {\n    Slider { id: ; }\n}\n"
UNKNOWN_TYPE = "Component { Slidr { id: knob; } }\n"
# The audio components, which are shown with no state when nothing gives them one
AUDIO = ('Column {\n'
         '    SpectrumAnalyzer { displayType: SpectrumDisplay.lines; minFrequency: 30; maxFrequency: 18000; }\n'
         '    Spectrogram { colorMap: SpectrogramColorMap.viridis; }\n'
         '    CartesianPlane { title: "Response"; xMin: 20; xMax: 20000; xScaleType: AxisScale.logarithmic; }\n'
         '    AudioView { channelLabelsVisible: false; }\n'
         '    Row {\n'
         '        KMeter { channel: 0; }\n'
         '        ModWheel { }\n'
         '        PitchWheel { resetOnRelease: false; }\n'
         '        MidiKeyboard { id: keys; lowestVisibleKey: 36; highestVisibleKey: 84; onVisibleRangeChanged: action ("scrolled"); }\n'
         '    }\n'
         '}\n')
UNDECLARED_PROPERTY = "Column {\n    Slider { id: a; mysterySetting: 123; }\n}\n"
# Components an application creates: the tool has none of them, and shows what stands in for each
CUSTOM = ('drawing ScopePreview {\n    rect { bounds: bounds; fill: palette.surface; }\n}\n\n'
          'Column {\n'
          '    Component { custom: Scope; placeholder: ScopePreview; peakHold: 2; }\n'
          '    Component { custom: Meter; }\n'
          '}\n')
STYLE_ONLY = "style {\n    .knob { trackWidth: 4; }\n}\n"
STYLE_ERROR = "style {\n    Slider::before { opacity: 1; }\n}\n"
# A row of what tells no size has none in a column: a label would give it the height of its text
NO_HEIGHT = 'Column {\n    Row { id: bar;\n        Slider { }\n    }\n}\n'
HOVER = ("palette Signal {\n    colors: #ff0000, #00ff00;\n    background: #ff0000;\n}\n\n"
         "style {\n    #panel:hover { palette: Signal; }\n}\n\nComponent { id: panel; }\n")
HALVES = ("drawing Fill {\n    property tone: color = #ff0000;\n    rect { bounds: bounds; fill: tone; }\n}\n\n"
          "style {\n    #left { drawing: Fill; }\n    #right { drawing: Fill; tone: TONE; }\n}\n\n"
          "Component { width: 40; height: 20;\n"
          "    Component { id: left; x: 0; y: 0; width: 20; height: 20; }\n"
          "    Component { id: right; x: 20; y: 0; width: 20; height: 20; }\n}\n")
# A red component a rule only shows in an interface wider than 4, which the interface is not while it has no size
SIZED = ("drawing Fill {\n    rect { bounds: bounds; fill: #ff0000; }\n}\n\n"
         "style {\n    #mark { drawing: Fill; opacity: parent.width > 4 ? 1 : 0; }\n}\n\n"
         "Component {\n    Component { id: mark; x: 0; y: 0; width: 4; height: 4; }\n}\n")
INTERACTIVE = ('Column { width: 200; height: 120;\n'
               '    ToggleButton { id: power; preferredHeight: 30; checked <=> model.power; }\n'
               '    Slider { id: gain; preferredHeight: 30; value <=> model.gain; }\n'
               '    TextButton { id: save; preferredHeight: 30; text: "Save"; onClick: action ("save", model.gain, "now"); }\n'
               '}\n')
REPEATED = ('Column { width: 200; height: 120;\n'
            '    ToggleButton { id: wide; preferredHeight: 30; checked <=> seq.wide; }\n'
            '    Row { id: steps; preferredHeight: 30;\n'
            '        repeat i in 0 .. (seq.wide ? 4 : 2) { ToggleButton { checked <=> seq.steps[i]; onClick: action ("step", i); } }\n'
            '    }\n'
            '}\n')
# Two buttons standing for the values of one property of a model, and one whose handler writes another
SELECTED = ('Component { width: 200; height: 60;\n'
            '    repeat note in 1 .. 3 {\n'
            '        ToggleButton { x: (note - 1) * 100; y: 0; width: 100; height: 30; value: note; selection <=> keys.note; offValue: 0; }\n'
            '    }\n'
            '    TextButton { id: up; x: 0; y: 30; width: 100; height: 30; onClick: set (keys.octave, keys.octave + 1); }\n'
            '}\n')
# A label whose double click edits a property of a model as text, and a slider whose double click is its own
EDITED = ('Component { width: 200; height: 60;\n'
          '    Label { id: readout; x: 0; y: 0; width: 200; height: 30; onDoubleClick: edit (keys.octave); }\n'
          '    Slider { id: dial; x: 0; y: 30; width: 200; height: 30; sliderType: SliderType.rotaryVerticalDrag; fineDragScale: 0.2; fineDragModifier: FineDragModifier.command;\n'
          '             resetModifier: ResetModifier.none; defaultValue: 0.5; value <=> keys.level; }\n'
          '}\n')
COVERED = ('Component { width: 100; height: 100;\n'
           '    TextButton { id: under; x: 0; y: 0; width: 100; height: 100; onClick: action ("never"); }\n'
           '    Component { id: cover; x: 0; y: 0; width: 100; height: 100; }\n'
           '    TextButton { id: off; x: 0; y: 0; width: 100; height: 100; enabled: false; onClick: action ("never"); }\n'
           '}\n')
DRAWN = ('drawing Meter {\n'
         '    rect { id: track; bounds: rect (2, 4, 20, 10); fill: #333333; }\n'
         '    group { transform: transform.translation (10, 20);\n'
         '        circle { id: dot; center: point (5, 5); radius: 3; fill: #00ff00; }\n    }\n'
         '    repeat i in 0 .. 3 { rect { id: tick; bounds: rect (i * 10, 40, 4, 4); fill: #ffffff; } }\n'
         '    text { id: caption; bounds: rect (0, 0, 60, 20); text: "Hi"; fill: #ffffff; justification: Justification.topLeft; }\n'
         '    rect { bounds: bounds; fill: none; stroke: #ffffff; }\n'
         '}\n\n'
         'style {\n    #meter { drawing: Meter; }\n}\n\n'
         'Component { width: 100; height: 80;\n    Component { id: meter; x: 20; y: 10; width: 60; height: 50; }\n}\n')
USED = ('palette Signal {\n    colors: #ff0000, #00ff00;\n    background: #ff0000;\n}\n\n'
        'drawing Dial {\n    rect { bounds: bounds; fill: #0000ff; }\n'
        '    circle { center: bounds.center; radius: 2 + 4 * normalized; fill: #ffffff; }\n}\n\n'
        'drawing Spare {\n    viewBox: rect (0, 0, 48, 24);\n    rect { bounds: bounds; fill: palette.background; }\n}\n\n'
        'component Caption : Label { text: "Imported"; }\n'
        'component Unused : Label { text: "Unused"; }\n\n'
        'style {\n    .dial { drawing: Dial; }\n}\n\n'
        'Component { width: 100; height: 80;\n'
        '    Slider { id: first; class: dial; x: 10; y: 20; width: 30; height: 30; paintMargin: 4; }\n'
        '    Slider { id: second; class: dial; x: 60; y: 20; width: 20; height: 20; }\n'
        '    Caption { id: caption; x: 10; y: 60; width: 60; height: 16; }\n'
        '}\n')
# A document as it is while it is typed: its last component is not closed, so it does not load
TYPED = ('import "parts.yui";\n\n'
         'tokens { gap: 8; }\n\n'
         'palette Ember { mode: PaletteMode.dark; colors: #1b1b1e, #ff8800; glow: #ffcc00; }\n\n'
         'drawing Knob {\n'
         '    property ring: color = palette.glow;\n'
         '    drawing Cap { circle { center: bounds.center; radius: 4; } }\n'
         '    use Cap { bounds: bounds; }\n'
         '    circle {\n        ra\n    }\n'
         '}\n\n'
         'component Dial : Slider {\n    property caption: string = "Dial";\n    signal turned (amount);\n}\n\n'
         'style {\n    #add, .knob { drawing: Knob; ring: #abc; }\n    .bar { drawing: Bar; }\n}\n\n'
         'Column {\n    id: panel;\n'
         '    Dial { id: cutoff; sliderType: SliderType.rotaryVerticalDrag; value <=> params.cutoff; }\n'
         '    Dial {\n        id: other;\n        cap\n    }\n'
         '    Slider { wid\n')
PARTS = 'drawing Bar { rect { bounds: bounds; fill: #ff0000; } }\ncomponent Toolbar : Row { }\n'
# A document writing the path it imports and a string between single quotes. The string holds a quote, and what
# would end its statement and open a block were it not in one
QUOTED = ("import 'parts.yui';\n\n"
          "shader Glow {\n"
          "    fragment: 'fx/it\\'s; {.frag';\n"
          "    property tint: color = #ff8800;\n"
          "}\n\n"
          "Column {\n    id: panel;\n"
          "    Slider { wid\n")
NEEDLE = "drawing Needle {\n    circle { center: bounds.center; radius: 4 * normalized; fill: #ff0000; }\n}\n"
# An image shader tinting the picture it reads, and one whose third line does not compile
TINT_FRAGMENT = ('#version 450\n'
                 'layout(set = 0, binding = 0) uniform Parameters\n{\n    vec4 tint;\n    float intensity;\n} params;\n'
                 'layout(set = 0, binding = 1) uniform texture2D source;\n'
                 'layout(set = 0, binding = 2) uniform sampler sourceSampler;\n'
                 'layout(location = 0) in vec2 uv;\n'
                 'layout(location = 0) out vec4 color;\n'
                 'void main()\n{\n    vec4 pixel = texture (sampler2D (source, sourceSampler), uv);\n'
                 '    color = mix (pixel, pixel * params.tint, params.intensity);\n}\n')
BROKEN_FRAGMENT = '#version 450\nlayout(location = 0) out vec4 color;\nvoid main() { color = vec4 (missingValue); }\n'
# A fragment every graphics API compiles but WebGPU, which does not compare structures
NOT_FOR_WEBGPU_FRAGMENT = ('#version 450\n'
                           'struct Level { float value; };\n'
                           'layout(location = 0) out vec4 color;\n'
                           'void main()\n{\n'
                           '    Level low = Level (0.0);\n'
                           '    Level high = Level (1.0);\n'
                           '    color = low == high ? vec4 (1.0) : vec4 (0.0, 0.0, 0.0, 1.0);\n}\n')
# A material lit at its rim, and one whose third line does not compile
RIM_MATERIAL = ('YUP_MATERIAL_PARAMS\n{\n    vec4 rim;\n    float strength;\n} params;\n\n'
                'vec4 yupMaterial (YupSurface surface)\n{\n'
                '    float fresnel = pow (1.0 - max (dot (surface.normal, surface.view), 0.0), 3.0);\n'
                '    return vec4 (params.rim.rgb * fresnel, fresnel * params.strength);\n}\n')
BROKEN_MATERIAL = 'vec4 yupMaterial (YupSurface surface)\n{\n    return vec4 (missingValue);\n}\n'
# A shader two components are drawn through, where EXTRA is what else the shader declares
EFFECT = ('shader Tint {\n'
          '    fragment: "fx/tint.frag";\n'
          '    property tint: color = #ff0000;\n'
          '    property intensity: number = 0.5;\nEXTRA'
          '}\n\n'
          'style {\n    .tinted { effect: Tint; intensity: 0.8; }\n}\n\n'
          'Component {\n    Component { class: tinted; }\n    Component { class: tinted; }\n}\n')
# Shaders nothing uses, of a file other files import
UNUSED = 'shader Tint {\n    fragment: "fx/tint.frag";\n}\n'
MATERIAL = ('shader Rim {\n'
            '    material: "fx/rim.glsl";\n'
            '    property rim: color = #00ffff;\n'
            '    property strength: number = 1;\nEXTRA'
            '}\n\n'
            'Component { }\n')
# A red square facing the camera in the middle of a black scene, where GEOMETRY is what the square is made of
QUAD = 'vertices: [-1, -1, 0,  1, -1, 0,  1, 1, 0,  -1, 1, 0]; indices: [0, 1, 2,  0, 2, 3];'
SCENE = ('Scene3D {\n'
         '    background: #000000;\n\n'
         '    Camera3D { position: [0, 0, 3]; }\n\n'
         '    Mesh3D {\n'
         '        GEOMETRY\n\n'
         '        Material3D { baseColor: #000000; emissive: #ff0000; doubleSided: true; }\n'
         '    }\n'
         '}\n')
# A model of one triangle that holds its vertices itself, as a file a document embeds does
MODEL = json.dumps({"asset": {"version": "2.0"},
                    "scene": 0,
                    "scenes": [{"name": "Main", "nodes": [0]}],
                    "nodes": [{"name": "Knob", "mesh": 0}],
                    "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
                    "buffers": [{"uri": "data:application/octet-stream;base64,"
                                        + base64.b64encode(struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0)).decode(),
                                 "byteLength": 36}],
                    "bufferViews": [{"buffer": 0, "byteLength": 36}],
                    "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"}]})
# A document reading a file it imports, a shader and a model, all of the folder a build embeds them from
EMBEDDED = ('import "parts/caption.yui";\n\n'
            'shader Tint {\n'
            '    fragment: "fx/tint.frag";\n'
            '}\n\n'
            'style {\n    #title { effect: Tint; }\n}\n\n'
            'Scene3D {\n'
            '    Model3D { source: "models/triangle.gltf"; }\n\n'
            '    Caption { id: title; }\n'
            '}\n')
# An opaque red image of one pixel
RED_PNG = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DwHwAFAAH/iZk9HQAAAABJRU5ErkJggg==")
# What an editor is asked about of shaders and of a scene: nothing of it is loaded
SHADERS = ('shader Crt {\n'
           '    fragment: "fx/crt.frag";\n'
           '    property intensity: number = 0.5;\n'
           '    property tint: color = #ff8800;\n'
           '}\n\n'
           'shader Hologram {\n'
           '    material: "fx/hologram.glsl";\n'
           '    property rim: color = #00ffff;\n'
           '}\n\n'
           'drawing Screen {\n'
           '    use Crt { bounds: bounds; }\n'
           '}\n\n'
           'style {\n'
           '    .display { effect: Crt; intensity: 0.8; }\n'
           '}\n\n'
           'Scene3D {\n'
           '    toneMapping: ToneMapping.agx;\n'
           '    Mesh3D {\n'
           '        Material3D { shader: "Hologram"; }\n'
           '    }\n'
           '}\n')
SVG = '<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10" fill="#ff0000"/></svg>\n'


def node(name, properties=None, *children):
    return {"type": name, "properties": properties or {}, "children": list(children)}


def models_json(*models):
    return json.dumps(node("models", {}, *models))


class YuiToolCliTests(unittest.TestCase):
    def assertMissing(self, result, *models):
        tree = result["missingModels"]
        self.assertEqual(tree["type"], "models")
        self.assertCountEqual(tree["children"], models)

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def invoke(self, *args, stdin=None):
        return subprocess.run([BINARY, *args], cwd=self.root, input=stdin, capture_output=True, text=True, timeout=60)

    def diagnostics(self, *args, stdin=None, code=None):
        result = self.invoke(*args, "--json", stdin=stdin)
        if code is not None:
            self.assertEqual(result.returncode, code, result.stderr)
        return json.loads(result.stdout)["diagnostics"]

    # ==========================================================================
    # Usage

    def test_help_and_usage_errors(self):
        # The usage that is asked for is printed on the standard output, by the tool and by each of its commands
        for args in (("--help",), ("-h",), ("render", "--help"), ("lint", "ui.yui", "-h"), ("mcp", "--help")):
            with self.subTest(args=args):
                result = self.invoke(*args)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("yup_yui_tool render <file.yui>", result.stdout)
                self.assertNotIn("yup_yui_tool", result.stderr)

        # The one a mistake is answered with is an error
        result = self.invoke()
        self.assertEqual(result.returncode, 2)
        self.assertIn("yup_yui_tool render <file.yui>", result.stderr)
        self.assertEqual(result.stdout, "")
        self.assertEqual(self.invoke("format", "--help").returncode, 2)

        self.assertEqual(self.invoke("--version").returncode, 0)
        self.assertTrue(self.invoke("--version").stdout.startswith("yup_yui_tool "))
        self.assertEqual(self.invoke("format", "ui.yui").returncode, 2)
        self.assertEqual(self.invoke("verify").returncode, 2)
        self.assertEqual(self.invoke("verify", "--unknown", "ui.yui").returncode, 2)
        self.assertEqual(self.invoke("verify", "missing.yui").returncode, 2)
        self.assertEqual(self.invoke("lint", "--stdin").returncode, 2)
        self.assertEqual(self.invoke("schema", "extra").returncode, 2)
        self.assertEqual(self.invoke("import-svg").returncode, 2)
        self.assertEqual(self.invoke("import-svg", "missing.svg").returncode, 2)

    def test_strict_and_stdin_belong_to_lint(self):
        self.write("ui.yui", VALID)
        self.assertEqual(self.invoke("verify", "--strict", "ui.yui").returncode, 2)
        self.assertEqual(self.invoke("verify", "--stdin", "--path", "ui.yui", stdin=VALID).returncode, 2)

    # ==========================================================================
    # verify

    def test_verify_accepts_a_valid_document(self):
        self.write("ui.yui", VALID)
        result = self.invoke("verify", "ui.yui")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("ui.yui", result.stderr)
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

    def test_verify_accepts_the_audio_components(self):
        self.write("ui.yui", AUDIO)
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

    def test_verify_accepts_the_components_an_application_creates(self):
        self.write("ui.yui", CUSTOM)
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

        # What they are written with that their type does not declare is theirs: it is not warned about
        self.assertEqual(self.diagnostics("lint", "ui.yui", code=0), [])

        # The drawing standing in for one is checked as any other
        self.write("lost.yui", CUSTOM.replace("placeholder: ScopePreview", "placeholder: Lost"))
        found = self.diagnostics("verify", "lost.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["line"], found[0]["column"]), (6, 32))
        self.assertIn("Component.placeholder: unknown drawing 'Lost'", found[0]["message"])

    def test_verify_reports_where_a_syntax_error_is(self):
        path = self.write("ui.yui", SYNTAX_ERROR)
        result = self.invoke("verify", "ui.yui")
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn(f"{path}:2:", result.stderr)
        self.assertIn(": error: ", result.stderr)

    def test_verify_reports_an_unknown_component_type(self):
        path = self.write("ui.yui", UNKNOWN_TYPE)
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["file"], str(path))
        self.assertEqual((found[0]["line"], found[0]["column"]), (1, 13))
        self.assertEqual(found[0]["severity"], "error")
        self.assertIn("Slidr", found[0]["message"])

    def test_verify_checks_every_file(self):
        self.write("good.yui", VALID)
        bad = self.write("bad.yui", UNKNOWN_TYPE)
        found = self.diagnostics("verify", "good.yui", "bad.yui", code=1)
        self.assertEqual([entry["file"] for entry in found], [str(bad)])

    def test_verify_ignores_warnings(self):
        self.write("ui.yui", UNDECLARED_PROPERTY)
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

    # ==========================================================================
    # Imports and files without a root component

    def test_imports_resolve_next_to_the_file(self):
        self.write("parts/caption.yui", 'component Caption : Label { text: "Imported"; }\n')
        self.write("ui.yui", 'import "parts/caption.yui";\n\nColumn { Caption { id: caption; } }\n')
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

    def test_a_missing_import_is_an_error(self):
        self.write("ui.yui", 'import "missing.yui";\n\nComponent { }\n')
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertIn("missing.yui", found[0]["message"])

    def test_an_error_in_an_import_is_reported_in_that_file(self):
        part = self.write("parts/style.yui", STYLE_ERROR)
        self.write("ui.yui", 'import "parts/style.yui";\n\nComponent { }\n')
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["file"], str(part))
        self.assertEqual(found[0]["line"], 2)

    def test_a_file_of_declarations_is_valid_without_a_root(self):
        self.write("style.yui", STYLE_ONLY)
        self.write("empty.yui", "")
        self.assertEqual(self.diagnostics("verify", "style.yui", "empty.yui", code=0), [])

    def test_a_file_of_declarations_still_reports_its_errors(self):
        path = self.write("style.yui", STYLE_ERROR)
        found = self.diagnostics("verify", "style.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["file"], str(path))
        self.assertEqual(found[0]["line"], 2)

    # ==========================================================================
    # Models

    def test_a_binding_to_an_undeclared_model_is_an_error(self):
        self.write("ui.yui", "Slider { id: gain; value <=> model.gain; }\n")
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertIn("model", found[0]["message"])

    def test_models_declare_what_a_document_binds_to(self):
        self.write("ui.yui", "Slider { id: gain; value <=> model.gain; }\n")
        self.write("models.json", models_json(node("model", {"gain": 0.5})))
        self.assertEqual(self.diagnostics("verify", "--models", "models.json", "ui.yui", code=0), [])
        self.assertEqual(self.diagnostics("lint", "--models", "models.json", "--stdin", "--path", "ui.yui",
                                          stdin="Slider { id: gain; value <=> model.gain; }\n", code=0), [])

    def test_a_property_missing_from_a_model_is_an_error(self):
        self.write("ui.yui", "Slider { id: gain; value <=> model.gain; }\n")
        self.write("models.json", models_json(node("model", {"level": 0.5})))
        found = self.diagnostics("verify", "--models", "models.json", "ui.yui", code=1)
        self.assertIn("gain", found[0]["message"])

    def test_an_unusable_models_file_is_a_usage_error(self):
        self.write("ui.yui", VALID)
        self.write("broken.json", "{ not json")
        self.write("list.json", "[1, 2]")
        self.write("flat.json", json.dumps({"model": {"gain": 0.5}}))
        for models in ("missing.json", "broken.json", "list.json", "flat.json"):
            with self.subTest(models=models):
                self.assertEqual(self.invoke("verify", "--models", models, "ui.yui").returncode, 2)
        self.assertEqual(self.invoke("verify", "ui.yui", "--models").returncode, 2)

    def test_init_models_generates_usable_sidecars_without_overwriting(self):
        for fmt in ("json", "yaml"):
            document = f"{fmt}.yui"
            self.write(document, "ToggleButton { checked <=> params.power; }\n")
            args = () if fmt == "json" else ("--format", fmt)
            result = self.invoke("init-models", document, *args)
            self.assertEqual(result.returncode, 0, result.stderr)
            sidecar = self.root / f"{fmt}.models.{fmt}"
            text = sidecar.read_text()
            if fmt == "json":
                self.assertEqual(json.loads(text), node("models", {}, node("params", {"power": False})))
            self.assertEqual(self.invoke("verify", document).returncode, 0)
            self.assertNotEqual(self.invoke("init-models", document, *args).returncode, 0)
            self.assertNotEqual(self.invoke("init-models", document, "--format", "json" if fmt == "yaml" else "yaml").returncode, 0)
            self.assertEqual(sidecar.read_text(), text)
            self.assertEqual(list(self.root.glob(f"{fmt}.models.*")), [sidecar])

    def test_init_models_rejects_invalid_documents(self):
        self.write("ui.yui", SYNTAX_ERROR)
        self.assertNotEqual(self.invoke("init-models", "ui.yui").returncode, 0)
        self.assertFalse((self.root / "ui.models.json").exists())

    def test_init_models_with_no_bindings_creates_an_empty_root(self):
        self.write("ui.yui", VALID)
        result = self.invoke("init-models", "ui.yui")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(json.loads((self.root / "ui.models.json").read_text()), node("models"))

    def test_ambiguous_siblings_require_explicit_models(self):
        self.write("ui.yui", "Slider { value <=> model.gain; }\n")
        self.write("ui.models.json", models_json(node("model", {"gain": 0.5})))
        self.write("ui.models.yaml", "type: models\nchildren:\n  - type: model\n    properties:\n      gain: 0.5\n")
        result = self.invoke("verify", "ui.yui")
        self.assertEqual(result.returncode, 2)
        self.assertIn("ui.models.json", result.stderr)
        self.assertIn("ui.models.yaml", result.stderr)
        self.assertEqual(self.invoke("verify", "--models", "ui.models.yaml", "ui.yui").returncode, 0)

    def test_the_models_next_to_a_file_are_used_when_none_are_given(self):
        document = "Slider { id: gain; value <=> model.gain; }\n"
        self.write("ui.yui", document)
        self.write("ui.models.json", models_json(node("model", {"gain": 0.5})))
        plain = self.write("plain.yui", document)

        # A <name>.yui file is checked with the <name>.models.json next to it, and one that has none as before
        self.assertEqual(self.diagnostics("lint", "ui.yui", code=0), [])
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])
        self.assertEqual(self.diagnostics("lint", "--stdin", "--path", "ui.yui", stdin=document, code=0), [])

        found = self.diagnostics("verify", "plain.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertIn("model", found[0]["message"])
        self.diagnostics("lint", "plain.yui", code=1)

        # Each of several files is checked with its own
        found = self.diagnostics("verify", "ui.yui", "plain.yui", code=1)
        self.assertEqual([entry["file"] for entry in found], [str(plain)])

        # What shows a file reads them as well
        shown = self.invoke("inspect", "ui.yui")
        self.assertEqual(shown.returncode, 0, shown.stderr)
        self.assertNotIn(": error: ", shown.stderr)
        self.assertIn(": error: ", self.invoke("inspect", "plain.yui").stderr)

        drawn = self.invoke("render", "ui.yui", "--output", "out.png")
        self.assertIn(drawn.returncode, (0, 3), drawn.stderr)
        self.assertNotIn(": error: ", drawn.stderr)
        self.assertIn(": error: ", self.invoke("render", "plain.yui", "--output", "out.png").stderr)

    def test_the_models_given_win_over_those_next_to_a_file(self):
        self.write("ui.yui", "Slider { id: gain; value <=> model.gain; }\n")
        self.write("ui.models.json", models_json(node("model", {"gain": 0.5})))
        self.write("other.json", models_json(node("model", {"level": 0.5})))

        # Those next to the file declare what the document binds to and the ones given do not: these are the ones used
        for command in ("verify", "lint"):
            with self.subTest(command=command):
                found = self.diagnostics(command, "--models", "other.json", "ui.yui", code=1)
                self.assertTrue(any("gain" in entry["message"] for entry in found), found)

        self.assertIn(": error: ", self.invoke("inspect", "ui.yui", "--models", "other.json").stderr)
        self.assertIn(": error: ", self.invoke("render", "ui.yui", "--models", "other.json", "--output", "out.png").stderr)

    def test_unusable_models_next_to_a_file_are_a_usage_error(self):
        self.write("ui.yui", VALID)
        models = self.write("ui.models.json", "{ not json")
        self.write("good.json", models_json(node("model", {"gain": 0.5})))

        # As the ones given are, and told with their file
        for args in (("verify", "ui.yui"), ("lint", "ui.yui"), ("inspect", "ui.yui"), ("render", "ui.yui", "--output", "out.png")):
            with self.subTest(args=args):
                result = self.invoke(*args)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertIn(f"{models}: error: ", result.stderr)

        # They are left unread when others are given, and an editor is answered without them
        self.assertEqual(self.invoke("lint", "--models", "good.json", "ui.yui").returncode, 0)
        self.assertEqual(self.invoke("outline", "ui.yui").returncode, 0)

    # ==========================================================================
    # lint

    def test_lint_reports_warnings_without_failing(self):
        path = self.write("ui.yui", UNDECLARED_PROPERTY)
        found = self.diagnostics("lint", "ui.yui", code=0)
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["severity"], "warning")
        self.assertEqual(found[0]["file"], str(path))
        self.assertEqual(found[0]["line"], 2)
        self.assertIn("mysterySetting", found[0]["message"])

        result = self.invoke("lint", "ui.yui")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(": warning: ", result.stderr)

    def test_strict_lint_fails_on_warnings(self):
        self.write("ui.yui", UNDECLARED_PROPERTY)
        self.assertEqual(self.invoke("lint", "--strict", "ui.yui").returncode, 1)
        self.write("clean.yui", VALID)
        self.assertEqual(self.invoke("lint", "--strict", "clean.yui").returncode, 0)

    def test_lint_reads_unsaved_text_from_stdin(self):
        path = self.write("ui.yui", VALID)
        found = self.diagnostics("lint", "--stdin", "--path", "ui.yui", stdin=UNKNOWN_TYPE, code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["file"], str(path))
        self.assertEqual((found[0]["line"], found[0]["column"]), (1, 13))

        self.write("ui.yui", UNKNOWN_TYPE)
        self.assertEqual(self.diagnostics("lint", "--stdin", "--path", "ui.yui", stdin=VALID, code=0), [])

    def test_stdin_lints_a_file_that_is_not_saved_yet(self):
        self.write("parts/caption.yui", 'component Caption : Label { text: "Imported"; }\n')
        text = 'import "parts/caption.yui";\n\nColumn { Caption { id: caption; } }\n'
        self.assertEqual(self.diagnostics("lint", "--stdin", "--path", "unsaved.yui", stdin=text, code=0), [])
        self.assertEqual(self.diagnostics("lint", "--stdin", "--path", "unsaved.yui", stdin=STYLE_ONLY, code=0), [])

    # ==========================================================================
    # Shaders

    def test_verify_compiles_the_shader_an_effect_runs(self):
        self.write("fx/tint.frag", TINT_FRAGMENT)
        self.write("ui.yui", EFFECT.replace("EXTRA", ""))
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

    def test_verify_reports_what_the_compiler_of_a_shader_says(self):
        self.write("fx/tint.frag", BROKEN_FRAGMENT)
        path = self.write("ui.yui", EFFECT.replace("EXTRA", ""))

        # Once, where the shader names its file, however many components it is the effect of
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["file"], found[0]["line"], found[0]["column"], found[0]["severity"]), (str(path), 2, 5, "error"))

        # The message of the compiler, with the line of the shader it is about, told on one line
        message = found[0]["message"]
        self.assertTrue(message.startswith("shader Tint: "), message)
        self.assertRegex(message, r":3: .*missingValue")
        self.assertNotIn("\n", message)

        result = self.invoke("verify", "ui.yui")
        self.assertEqual(result.returncode, 1, result.stderr)
        errors = [line for line in result.stderr.splitlines() if ": error: " in line]
        self.assertEqual(len(errors), 1, result.stderr)
        self.assertTrue(errors[0].startswith(f"{path}:2:5: error: shader Tint: "), errors[0])

    def test_verify_reports_a_shader_file_that_is_missing(self):
        self.write("ui.yui", EFFECT.replace("EXTRA", ""))
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["line"], found[0]["column"]), (2, 5))
        self.assertIn("'fx/tint.frag'", found[0]["message"])

    def test_verify_reports_a_property_the_uniforms_of_a_shader_lack(self):
        self.write("fx/tint.frag", TINT_FRAGMENT)
        self.write("ui.yui", EFFECT.replace("EXTRA", "    property gain: number = 1;\n"))
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["line"], found[0]["column"]), (5, 14))
        self.assertIn("'gain'", found[0]["message"])

    def test_verify_loads_the_shaders_nothing_uses(self):
        self.write("fx/tint.frag", TINT_FRAGMENT)
        path = self.write("parts/fx.yui", UNUSED)
        self.write("ui.yui", 'import "parts/fx.yui";\n\nComponent { }\n')
        self.assertEqual(self.diagnostics("verify", "ui.yui", "parts/fx.yui", code=0), [])

        # A shader is told where it is declared, in the file imported
        self.write("fx/tint.frag", BROKEN_FRAGMENT)
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["file"], found[0]["line"], found[0]["column"]), (str(path), 2, 5))
        self.assertIn("missingValue", found[0]["message"])

        # A file of declarations names its files from the folder of the file importing it, so it is checked with that file
        self.assertEqual(self.diagnostics("verify", "parts/fx.yui", code=0), [])

    def test_verify_compiles_the_source_of_a_shader_for_every_graphics_api(self):
        self.write("fx/tint.frag", NOT_FOR_WEBGPU_FRAGMENT)
        path = self.write("parts/fx.yui", UNUSED)
        self.write("ui.yui", 'import "parts/fx.yui";\n\nComponent { }\n')

        # An interface compiles the source for the graphics API it is drawn with: what another one refuses is told here
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["file"], found[0]["line"], found[0]["column"]), (str(path), 2, 5))
        self.assertTrue(found[0]["message"].startswith("shader Tint: "), found[0]["message"])
        self.assertIn("wgsl", found[0]["message"].lower())

    def test_verify_compiles_a_material(self):
        self.write("fx/rim.glsl", RIM_MATERIAL)
        self.write("ui.yui", MATERIAL.replace("EXTRA", ""))
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

        # A property fills the member of its name in the uniforms of the material
        self.write("ui.yui", MATERIAL.replace("EXTRA", "    property glow: number = 1;\n"))
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["line"], found[0]["column"]), (5, 14))
        self.assertIn("'glow'", found[0]["message"])

    def test_verify_reports_what_is_wrong_with_a_material(self):
        path = self.write("ui.yui", MATERIAL.replace("EXTRA", ""))
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["file"], found[0]["line"], found[0]["column"]), (str(path), 2, 5))
        self.assertIn("'fx/rim.glsl'", found[0]["message"])

        # The compiler tells the lines of the material from its first one
        self.write("fx/rim.glsl", BROKEN_MATERIAL)
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["line"], found[0]["column"]), (2, 5))
        self.assertTrue(found[0]["message"].startswith("shader Rim: "), found[0]["message"])
        self.assertIn("missingValue", found[0]["message"])
        self.assertIn("material:3", found[0]["message"])
        self.assertNotIn("\n", found[0]["message"])

    def test_verify_checks_the_shader_a_material_is_drawn_by(self):
        scene = SCENE.replace("GEOMETRY", QUAD).replace("Material3D {", 'Material3D { shader: "Rim";')
        self.write("fx/rim.glsl", RIM_MATERIAL)
        self.write("ui.yui", MATERIAL.replace("EXTRA", "").replace("Component { }\n", scene))
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

        # What is wrong with the shader is told once where it is declared, whatever the material it leaves undrawn tells
        self.write("fx/rim.glsl", BROKEN_MATERIAL)
        declared = [entry for entry in self.diagnostics("verify", "ui.yui", code=1) if (entry["line"], entry["column"]) == (2, 5)]
        self.assertEqual(len(declared), 1, declared)
        self.assertTrue(declared[0]["message"].startswith("shader Rim: "), declared[0]["message"])

        # A material names a shader the document declares
        self.write("fx/rim.glsl", RIM_MATERIAL)
        self.write("ui.yui", MATERIAL.replace("EXTRA", "").replace("Component { }\n", scene.replace('"Rim"', '"Missing"')))
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["line"], 15)
        self.assertIn("'Missing'", found[0]["message"])

    # ==========================================================================
    # 3D scenes

    def test_verify_accepts_a_scene(self):
        self.write("ui.yui", SCENE.replace("GEOMETRY", QUAD))
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

    def test_verify_reports_the_arrays_of_a_mesh_that_dont_fit(self):
        path = self.write("ui.yui", SCENE.replace("GEOMETRY", "vertices: [0, 0, 0,  1, 0, 0,  0, 1, 0]; indices: [0, 1, 7];"))
        found = self.diagnostics("verify", "ui.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["file"], found[0]["line"], found[0]["severity"]), (str(path), 7, "error"))
        self.assertTrue(found[0]["message"].startswith("Mesh3D.indices: "), found[0]["message"])

    def test_verify_loads_the_models_and_the_textures_of_a_scene(self):
        scene = ('Scene3D {\n'
                 '    Model3D { source: "models/triangle.gltf"; }\n\n'
                 '    Mesh3D {\n'
                 '        ' + QUAD + '\n'
                 '        Material3D { baseColorTexture: "textures/red.png"; }\n'
                 '    }\n'
                 '}\n')

        self.write("models/triangle.gltf", MODEL)
        (self.root / "textures").mkdir()
        (self.root / "textures" / "red.png").write_bytes(RED_PNG)
        self.write("ui.yui", scene)
        self.assertEqual(self.diagnostics("verify", "ui.yui", code=0), [])

        # What can't be read is told where it is named, and so is what is not what it is named as
        self.write("ui.yui", scene.replace("triangle", "missing").replace("red.png", "missing.png"))
        found = {entry["line"]: entry["message"] for entry in self.diagnostics("verify", "ui.yui", code=1)}
        self.assertEqual(sorted(found), [2, 6], found)
        self.assertIn("Model3D.source: ", found[2])
        self.assertIn("'models/missing.gltf'", found[2])
        self.assertIn("Material3D.baseColorTexture: ", found[6])
        self.assertIn("'textures/missing.png'", found[6])

        self.write("models/missing.gltf", "not a model")
        (self.root / "textures" / "missing.png").write_bytes(b"not an image")
        found = {entry["line"]: entry["message"] for entry in self.diagnostics("verify", "ui.yui", code=1)}
        self.assertEqual(sorted(found), [2, 6], found)
        self.assertNotIn("'models/missing.gltf'", found[2])
        self.assertNotIn("'textures/missing.png'", found[6])

    # ==========================================================================
    # verify of what a build embeds

    def embed(self, *listed):
        """Writes a document and what it reads in the folder a build embeds them from, with the list of what is embedded."""
        self.write("ui/main.yui", EMBEDDED)
        self.write("ui/parts/caption.yui", 'component Caption : Label { text: "Imported"; }\n')
        self.write("ui/fx/tint.frag", TINT_FRAGMENT)
        self.write("ui/models/triangle.gltf", MODEL)
        self.write("embedded.txt", "\n\n".join(listed) + "\n")

    def embedded(self, *files, code=None):
        return self.diagnostics("verify", "--embedded-base", "ui", "--embedded", "embedded.txt", *files, code=code)

    def test_verify_checks_a_document_as_it_is_loaded_from_what_is_embedded(self):
        everything = ("main.yui", "parts/caption.yui", "fx/tint.frag", "models/triangle.gltf")
        main = str(self.root / "ui" / "main.yui")

        self.embed(*everything)
        self.assertEqual(self.embedded("ui/main.yui", "ui/parts/caption.yui", code=0), [])

        # What the document reads that is there and is not embedded is told as that, before what follows from it
        for left_out in everything[1:]:
            with self.subTest(left_out=left_out):
                self.embed(*(path for path in everything if path != left_out))
                found = self.embedded("ui/main.yui", code=1)
                self.assertGreater(len(found), 1, found)
                self.assertEqual((found[0]["file"], found[0]["line"], found[0]["severity"]), (main, 0, "error"))
                self.assertEqual(found[0]["message"], f"'{left_out}' is read by 'main.yui' but is not embedded")
                self.assertEqual(len([entry for entry in found if "is not embedded" in entry["message"]]), 1, found)

        result = self.invoke("verify", "--embedded-base", "ui", "--embedded", "embedded.txt", "ui/main.yui")
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertIn(f"{main}: error: 'models/triangle.gltf' is read by 'main.yui' but is not embedded\n", result.stderr)

    def test_verify_checks_the_active_runtime_page_and_its_imports_in_the_bundle(self):
        self.write("ui/main.yui", 'PageSlot { source: "parts/page.yui"; }')
        self.write("ui/parts/page.yui", 'import "theme.yui"; Label {}')
        self.write("ui/parts/theme.yui", "style {}")
        self.write("embedded.txt", "main.yui\nparts/page.yui\n")
        found = self.embedded("ui/main.yui", code=1)
        self.assertIn("'parts/theme.yui' is read by 'main.yui' but is not embedded", found[0]["message"])
        self.write("embedded.txt", "main.yui\nparts/page.yui\nparts/theme.yui\n")
        self.assertEqual(self.embedded("ui/main.yui", code=0), [])

    def test_precompile_rejects_check_options_and_extra_inputs(self):
        self.write("ui/main.yui", VALID)
        self.write("embedded.txt", "main.yui\n")
        args = ("precompile", "ui/main.yui", "--embedded-base", "ui", "--embedded", "embedded.txt", "--output", "panel.bin")
        for extra in ("--json", "--strict", "ui/main.yui"):
            with self.subTest(extra=extra):
                self.assertEqual(self.invoke(*args, extra).returncode, 2)
        self.assertFalse((self.root / "panel.bin").exists())

    def test_precompile_preserves_manifest_and_sources_through_directory_aliases(self):
        self.write("ui/main.yui", VALID)
        style = self.write("ui/style.yui", STYLE_ONLY)
        listing = self.write("embedded.txt", "main.yui\nstyle.yui\n")
        args = ("precompile", "ui/main.yui", "--embedded-base", "ui", "--embedded", "embedded.txt", "--output")
        self.assertNotEqual(self.invoke(*args, "embedded.txt").returncode, 0)
        self.assertEqual(listing.read_text(), "main.yui\nstyle.yui\n")

        try:
            (self.root / "alias").symlink_to(self.root / "ui", target_is_directory=True)
        except OSError as error:
            self.skipTest(str(error))
        self.assertNotEqual(self.invoke(*args, "alias/style.yui").returncode, 0)
        self.assertEqual(style.read_text(), STYLE_ONLY)

    def test_precompile_resolves_only_listed_imports_and_rebuilds_the_tree(self):
        self.write("ui/parts/main.yui", 'import "../style.yui"; Slider { class: knob; }')
        style = self.write("ui/style.yui", "style { .knob { trackWidth: 3; } }")
        listing = self.write("embedded.txt", "parts/main.yui\n")
        args = ("precompile", "ui/parts/main.yui", "--embedded-base", "ui", "--embedded", "embedded.txt", "--output", "panel.bin")
        output = self.root / "panel.bin"
        self.assertIn("style.yui", self.invoke(*args).stderr)
        self.assertFalse(output.exists())
        listing.write_text("parts/main.yui\nstyle.yui\n")
        result = self.invoke(*args)
        self.assertEqual(result.returncode, 0, result.stderr)
        original = output.read_bytes()
        self.assertTrue(original.startswith(b"\0YUI"))

        # Load the generated bytes under the original resource name, without the imported file.
        panel = self.write("shipped/parts/main.yui", "")
        panel.write_bytes(original)
        self.write("shipped.txt", "parts/main.yui\n")
        verify = ("verify", "--embedded-base", "shipped", "--embedded", "shipped.txt", "shipped/parts/main.yui")
        loaded = self.invoke(*verify)
        self.assertEqual(loaded.returncode, 0, loaded.stderr)
        panel.write_bytes(original[:-1])
        self.assertNotEqual(self.invoke(*verify).returncode, 0)

        style.write_text("style { .knob { trackWidth: 8; } }")
        self.assertEqual(self.invoke(*args).returncode, 0)
        self.assertNotEqual(output.read_bytes(), original)
        style.write_text("style {")
        self.assertNotEqual(self.invoke(*args).returncode, 0)

    def test_verify_of_what_is_embedded_compiles_the_shaders_from_their_source(self):
        self.embed("main.yui", "parts/caption.yui", "fx/tint.frag", "models/triangle.gltf")
        self.write("ui/fx/tint.frag", BROKEN_FRAGMENT)
        found = self.embedded("ui/main.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual((found[0]["line"], found[0]["column"]), (4, 5))
        self.assertIn("missingValue", found[0]["message"])

        # A bundle is what a build makes of the source: one lying next to it is neither read nor told to be missing
        self.write("ui/fx/tint.frag", TINT_FRAGMENT)
        self.write("ui/fx/tint.frag.ysl", "not a bundle")
        self.assertEqual(self.embedded("ui/main.yui", code=0), [])

    def test_verify_of_what_is_embedded_leaves_what_is_missing_to_what_reads_it(self):
        self.embed("main.yui", "parts/caption.yui", "fx/tint.frag", "models/triangle.gltf")
        (self.root / "ui" / "models" / "triangle.gltf").unlink()
        found = self.embedded("ui/main.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertEqual(found[0]["line"], 12)
        self.assertIn("'models/triangle.gltf'", found[0]["message"])
        self.assertNotIn("is not embedded", found[0]["message"])

    def test_verify_of_what_is_embedded_takes_the_files_embedded(self):
        self.embed("main.yui", "parts/caption.yui", "fx/tint.frag", "models/triangle.gltf")
        self.write("ui/spare.yui", VALID)
        self.write("other.yui", VALID)

        # A file is one of those embedded, which are in their folder
        self.assertEqual([entry["message"] for entry in self.embedded("ui/spare.yui", code=1)], ["'spare.yui' is not one of the embedded files"])
        found = self.embedded("other.yui", code=1)
        self.assertEqual(len(found), 1, found)
        self.assertIn("the folder of the embedded files", found[0]["message"])

        # The folder and the list go together, and are told to verify
        self.assertEqual(self.invoke("verify", "--embedded-base", "ui", "ui/main.yui").returncode, 2)
        self.assertEqual(self.invoke("verify", "--embedded", "embedded.txt", "ui/main.yui").returncode, 2)
        self.assertEqual(self.invoke("verify", "--embedded-base", "ui", "--embedded", "missing.txt", "ui/main.yui").returncode, 2)
        self.assertEqual(self.invoke("verify", "--embedded-base", "missing", "--embedded", "embedded.txt", "ui/main.yui").returncode, 2)
        self.assertEqual(self.invoke("lint", "--embedded-base", "ui", "--embedded", "embedded.txt", "ui/main.yui").returncode, 2)

    # ==========================================================================
    # schema

    def test_schema_describes_the_registered_types(self):
        result = self.invoke("schema")
        self.assertEqual(result.returncode, 0, result.stderr)
        schema = json.loads(result.stdout)
        self.assertEqual(schema["version"], 1)

        types = {entry["name"]: entry for entry in schema["types"]}
        self.assertNotIn("base", types["Component"])

        slider = types["Slider"]
        self.assertTrue(slider["instantiable"])

        base = slider
        while "base" in base:
            base = types[base["base"]]
        self.assertEqual(base["name"], "Component")

        properties = {entry["name"]: entry for entry in slider["properties"]}
        self.assertEqual(properties["value"]["type"], "number")
        self.assertFalse(properties["value"]["readOnly"])
        self.assertTrue(properties["dragging"]["state"])
        self.assertTrue(properties["dragging"]["readOnly"])
        self.assertEqual(properties["sliderType"]["type"], "enumeration")
        self.assertGreater(len(properties["sliderType"]["values"]), 1)

        signals = {entry["name"]: entry for entry in slider["signals"]}
        self.assertEqual([argument["name"] for argument in signals["onValueChanged"]["arguments"]], ["value"])

        # The signals of every component are told once, for the type they all derive from, each with the fields of its event
        self.assertNotIn("onDoubleClick", signals)
        shared = {entry["name"]: entry for entry in base["signals"]}
        self.assertTrue({"onPress", "onDrag", "onRelease", "onClick", "onDoubleClick", "onWheel", "onKeyPress", "onDrop"} <= set(shared))
        fields = {field["name"]: field["type"] for field in shared["onDrag"]["arguments"][0]["fields"]}
        self.assertEqual(fields["dx"], "number")
        self.assertEqual(fields["right"], "boolean")
        self.assertEqual(fields["position"], "point")
        self.assertEqual(properties["fineDragModifier"]["values"], ["FineDragModifier." + key for key in ("none", "shift", "ctrl", "alt", "command")])
        self.assertEqual(properties["fineDragModifier"]["default"], "FineDragModifier.shift")
        self.assertEqual(properties["resetModifier"]["default"], "ResetModifier.alt")

        self.assertFalse(types["DocumentWindow"]["instantiable"])

    def test_schema_lists_the_palette_roles(self):
        schema = json.loads(self.invoke("schema").stdout)
        self.assertIn("accent", schema["paletteRoles"])
        self.assertEqual(len(schema["paletteRoles"]), 8)

    def test_schema_lists_the_named_colors(self):
        schema = json.loads(self.invoke("schema").stdout)
        self.assertIn("transparentBlack", schema["namedColors"])
        self.assertIn("aliceblue", schema["namedColors"])

    def test_schema_writes_to_a_file(self):
        result = self.invoke("schema", "--output", "schema.json")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, "")
        self.assertEqual(json.loads((self.root / "schema.json").read_text())["version"], 1)

    def test_schema_describes_the_audio_types(self):
        schema = json.loads(self.invoke("schema").stdout)
        types = {entry["name"]: entry for entry in schema["types"]}

        self.assertTrue({"MidiKeyboard", "PitchWheel", "ModWheel", "SpectrumAnalyzer", "Spectrogram", "KMeter", "AudioView", "CartesianPlane"} <= set(types))
        self.assertEqual((types["MidiKeyboard"]["base"], types["KMeter"]["base"]), ("Component", "Component"))
        self.assertTrue(types["MidiKeyboard"]["instantiable"])

        keyboard = {entry["name"]: entry for entry in types["MidiKeyboard"]["properties"]}
        self.assertEqual(keyboard["lowestVisibleKey"]["type"], "integer")
        self.assertIn("KeyboardOrientation.verticalFacingLeft", keyboard["orientation"]["values"])

        signals = {entry["name"]: entry for entry in types["PitchWheel"]["signals"]}
        self.assertEqual([argument["name"] for argument in signals["onValueChanged"]["arguments"]], ["value"])

    def test_schema_tells_the_series_and_the_parts_a_drawing_reads_and_places(self):
        schema = json.loads(self.invoke("schema").stdout)
        types = {entry["name"]: entry for entry in schema["types"]}

        # A series is an array a drawing reads where the component keeps it
        analyzer = {entry["name"]: entry for entry in types["SpectrumAnalyzer"]["properties"]}
        self.assertEqual((analyzer["levels"]["type"], analyzer["levels"]["elementType"]), ("array", "number"))
        self.assertTrue(analyzer["levels"]["series"])
        self.assertTrue(analyzer["levels"]["readOnly"])

        menu = {entry["name"]: entry for entry in types["PopupMenu"]["properties"]}
        self.assertEqual(menu["itemBounds"]["elementType"], "rectangle")
        self.assertEqual(menu["itemTexts"]["elementType"], "string")
        self.assertEqual(menu["itemTicked"]["elementType"], "boolean")

        # An array kept as a value is not one
        combo = {entry["name"]: entry for entry in types["ComboBox"]["properties"]}
        self.assertNotIn("series", combo["items"])

        # The parts a `part` element names, and whether it can give them bounds
        editor = {entry["name"]: entry for entry in types["TextEditor"]["parts"]}
        self.assertEqual(set(editor), {"selection", "text", "caret"})
        self.assertFalse(editor["text"]["placeable"])

        item = {entry["name"]: entry for entry in types["ListBoxItem"]["parts"]}
        self.assertTrue(item["icon"]["placeable"])

        self.assertNotIn("parts", types["Slider"])

        # What a drawing reads of a widget to paint it
        scroll_bar = {entry["name"]: entry for entry in types["ScrollBar"]["properties"]}
        self.assertEqual(scroll_bar["thumbBounds"]["type"], "rectangle")
        self.assertTrue(scroll_bar["thumbBounds"]["readOnly"])
        self.assertTrue(scroll_bar["thumbHovered"]["state"])

    def test_verify_accepts_a_drawing_reading_a_series_and_placing_parts(self):
        self.write("ui/main.yui", '''
            drawing Spectrum {
                rect { bounds: bounds; fill: palette.surface; }

                repeat i in 0 .. bounds.width {
                    vertex {
                        at: point (bounds.x + i, bounds.bottom - sample (levels, i / bounds.width) * bounds.height);
                        base: point (bounds.x + i, bounds.bottom);
                        smooth: 0.5;
                        fill: palette.accent.withAlpha (0.25);
                        stroke: palette.accent;
                    }
                }
            }

            drawing Field {
                rect { bounds: bounds; fill: palette.surface; stroke: focused ? palette.accent : palette.outline; }
                part selection { fill: palette.accent.withAlpha (0.4); }
                part text { fill: palette.text; }
                part caret { fill: palette.text; }
            }

            style {
                SpectrumAnalyzer { drawing: Spectrum; }
                TextEditor { drawing: Field; }
            }

            Column {
                SpectrumAnalyzer { height: 80; }
                TextEditor { height: 24; }
            }
        ''')

        result = self.invoke("verify", "ui/main.yui")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

        # A part the type doesn't have is told where it is written
        self.write("ui/broken.yui", '''
            drawing Knob { part caret { fill: palette.text; } }
            style { Slider { drawing: Knob; } }
            Slider { }
        ''')

        broken = self.invoke("verify", "ui/broken.yui")
        self.assertNotEqual(broken.returncode, 0)
        self.assertIn("the component has no part 'caret'", broken.stdout + broken.stderr)

    def test_schema_describes_the_3d_types(self):
        schema = json.loads(self.invoke("schema").stdout)
        types = {entry["name"]: entry for entry in schema["types"]}

        self.assertTrue({"Scene3D", "Node3D", "Camera3D", "Light3D", "Mesh3D", "Model3D", "Material3D"} <= set(types))
        self.assertEqual((types["Scene3D"]["base"], types["Model3D"]["base"], types["Material3D"]["base"]), ("Component", "Node3D", "Component"))
        self.assertTrue(types["Scene3D"]["instantiable"])

        model = {entry["name"]: entry for entry in types["Model3D"]["properties"]}
        self.assertEqual(model["source"]["type"], "string")
        self.assertIn("ToneMapping.agx", {entry["name"]: entry for entry in types["Scene3D"]["properties"]}["toneMapping"]["values"])
        self.assertEqual({entry["name"]: entry for entry in types["Mesh3D"]["properties"]}["vertices"]["type"], "array")

        # A type tells what it is, when it says so
        self.assertIn("Node3D", types["Model3D"]["description"])
        self.assertNotIn("description", types["Slider"])

    # ==========================================================================
    # import-svg

    def test_import_svg_writes_a_drawing_that_verifies(self):
        self.write("logo.svg", SVG)
        result = self.invoke("import-svg", "logo.svg", "--name", "Logo", "--output", "logo.yui")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("drawing Logo", (self.root / "logo.yui").read_text())
        self.assertEqual(self.diagnostics("verify", "logo.yui", code=0), [])

    def test_import_svg_prints_to_stdout_by_default(self):
        self.write("logo.svg", SVG)
        result = self.invoke("import-svg", "logo.svg")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("drawing Imported", result.stdout)

    def test_import_svg_declares_color_properties(self):
        self.write("logo.svg", SVG)
        result = self.invoke("import-svg", "logo.svg", "--color-properties")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("color1", result.stdout)

    def test_import_svg_keeps_the_drawing_and_adds_independent_components(self):
        self.write("panel.svg", """<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 80 40">
            <defs><linearGradient id="paint"><stop stop-color="red"/><stop offset="1" stop-color="blue"/></linearGradient>
            <path id="mark" d="M0 0L10 0L5 10Z"/></defs>
            <g id="Controls"><g id="Power"><use href="#mark" fill="url(#paint)"/></g>
            <circle cx="40" cy="20" r="5"/></g></svg>""")
        args = ("import-svg", "panel.svg", "--name", "Panel")
        listing = self.invoke(*args, "--list-groups")
        self.assertEqual(listing.returncode, 0, listing.stderr)
        parent, child = json.loads(listing.stdout)
        self.assertEqual(child["label"], "Controls / Power")
        self.assertEqual(child["name"], "PanelPower")
        result = self.invoke(*args, "--color-properties", "--component-group", parent["key"],
                             "--component-group", child["key"])
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(result.stdout.startswith(self.invoke(*args, "--color-properties").stdout))
        self.assertIn("component PanelControls : Component", result.stdout)
        self.assertIn("component PanelPower : Component", result.stdout)
        face = result.stdout.split("drawing PanelPowerFace", 1)[1]
        self.assertNotIn("circle {", face)
        self.assertIn("color1", face)
        self.write("panel.yui", result.stdout + "\nRow { PanelPower {} PanelPower { color1: #ff8800; } }\n")
        self.assertEqual(self.diagnostics("verify", "panel.yui", code=0), [])

    def test_svg_image_inspection_and_extraction_share_the_original_png(self):
        data = base64.b64encode(RED_PNG).decode()
        self.write("cover.svg", f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100" fill="none">
            <g id="Cover"><rect width="70" height="70" fill="url(#paint)"/>
            <rect width="90" height="90" fill="url(#paint)"/></g>
            <defs><pattern id="paint" patternContentUnits="objectBoundingBox" width="1" height="1">
              <use href="#art" transform="scale(0.002)"/></pattern>
            <image id="art" width="500" height="500" href="data:image/png;base64,{data}"/></defs></svg>""")
        args = ("import-svg", "cover.svg")
        info = json.loads(self.invoke(*args, "--inspect-svg").stdout)
        self.assertEqual(info["images"], [{"name": "image1.png", "data": data}])
        embedded = self.invoke(*args)
        self.assertEqual(embedded.stdout.count(data), 1)
        self.write("embedded.yui", embedded.stdout)
        self.assertEqual(self.diagnostics("verify", "embedded.yui", code=0), [])
        extracted = self.invoke(*args, "--component-group", info["groups"][0]["key"], "--image-folder", "assets/Cover")
        self.assertEqual(extracted.returncode, 0, extracted.stderr)
        self.assertNotIn(data, extracted.stdout)
        self.assertIn('"assets/Cover/image1.png"', extracted.stdout)
        self.assertFalse((self.root / "assets").exists())
        self.assertEqual(self.invoke(*args, "--image-folder", "../outside").returncode, 2)

    def test_invalid_group_does_not_replace_output(self):
        self.write("logo.svg", SVG)
        self.write("logo.yui", VALID)
        result = self.invoke("import-svg", "logo.svg", "--component-group", "missing", "--output", "logo.yui")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        self.assertEqual((self.root / "logo.yui").read_text(), VALID)

    def test_import_svg_rejects_what_is_not_an_svg(self):
        self.write("notes.svg", "not an svg\n")
        result = self.invoke("import-svg", "notes.svg")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        self.assertIn(": error: ", result.stderr)


    # ==========================================================================
    # render

    def render(self, *args, code=0):
        """Renders into out.png and returns its size in pixels, skipping where nothing can draw."""
        result = self.invoke("render", *args, "--output", "out.png")
        if result.returncode == 3:
            # Where nothing can draw, the tool says so and tells of no image
            self.assertIn("no graphics device to render with", result.stderr)
            self.assertEqual(result.stdout, "")
            self.skipTest("no graphics device to render with")
        self.assertEqual(result.returncode, code, result.stderr)
        if code != 0:
            self.assertFalse((self.root / "out.png").exists())
            return result
        data = (self.root / "out.png").read_bytes()
        self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
        return tuple(int.from_bytes(data[offset:offset + 4], "big") for offset in (16, 20))

    def first_pixel(self):
        """Returns the top left pixel of out.png, which no filter changes as it has no neighbour."""
        data = (self.root / "out.png").read_bytes()
        channels = {2: 3, 6: 4}[data[25]]
        position, compressed = 8, b""
        while position < len(data):
            length = int.from_bytes(data[position:position + 4], "big")
            if data[position + 4:position + 8] == b"IDAT":
                compressed += data[position + 8:position + 8 + length]
            position += 12 + length
        return tuple(zlib.decompress(compressed)[1:1 + channels][:3])

    def test_render_fills_behind_the_interface_with_the_palette_of_the_root(self):
        self.write("ui.yui", "palette Signal {\n    colors: #ff0000, #00ff00;\n    background: #ff0000;\n}\n\n"
                             "style {\n    #panel { palette: Signal; }\n}\n\nComponent { id: panel; }\n")
        self.render("ui.yui", "--size", "8x8", "--scale", "1")
        self.assertEqual(self.first_pixel(), (255, 0, 0))

        self.write("plain.yui", "Component { }\n")
        self.render("plain.yui", "--size", "8x8", "--scale", "1", "--theme", "light")
        light = self.first_pixel()
        self.render("plain.yui", "--size", "8x8", "--scale", "1", "--theme", "dark")
        self.assertGreater(sum(light), sum(self.first_pixel()))

    def test_render_draws_the_root_at_the_size_and_scale_asked(self):
        self.write("ui.yui", 'Column { padding: 8; TextButton { text: "OK"; preferredHeight: 28; } }\n')
        self.assertEqual(self.render("ui.yui"), (1280, 800))
        self.assertEqual(self.render("ui.yui", "--size", "120x60"), (240, 120))
        self.assertEqual(self.render("ui.yui", "--size", "120x60", "--scale", "1", "--theme", "light"), (120, 60))

    def test_render_uses_the_size_the_root_asks_for(self):
        self.write("ui.yui", "Window { width: 320; height: 200; }\n")
        self.assertEqual(self.render("ui.yui", "--scale", "1"), (320, 200))
        self.assertEqual(self.render("ui.yui", "--scale", "1", "--default-size", "100x80"), (320, 200))
        self.assertEqual(self.render("ui.yui", "--scale", "1", "--size", "100x80"), (100, 80))

    def test_render_falls_back_to_the_default_size_given(self):
        self.write("ui.yui", "Column { }\n")
        self.assertEqual(self.render("ui.yui", "--scale", "1", "--default-size", "100x80"), (100, 80))
        self.assertEqual(self.render("ui.yui", "--scale", "1", "--default-size", "100x80", "--size", "50x40"), (50, 40))
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--default-size", "0x10").returncode, 2)

    def test_render_previews_what_a_file_of_declarations_declares(self):
        self.write("dot.yui", "drawing Dot {\n    circle { center: bounds.center; radius: 20; fill: #ff0000; }\n}\n")
        self.write("colors.yui", "palette Ember {\n    colors: #1b1b1e, #2b2b31, #ff8800, #f4f4f6;\n}\n")
        self.assertEqual(self.render("dot.yui", "--scale", "1"), (200, 200))
        self.assertEqual(self.render("dot.yui", "--drawing", "Dot", "--as", "Slider", "--scale", "1"), (200, 200))
        self.assertEqual(self.render("colors.yui", "--scale", "1"), (360, 300))
        self.assertEqual(self.render("colors.yui", "--palette", "Ember", "--scale", "1"), (360, 300))

    def test_render_previews_a_declaration_where_the_interface_uses_it(self):
        self.write("ui.yui", USED)

        # The first component the drawing paints, with its paint margin, and the first one of the type
        self.assertEqual(self.render("ui.yui", "--drawing", "Dial", "--scale", "1"), (38, 38))
        self.assertEqual(self.render("ui.yui", "--as", "Caption", "--scale", "1"), (60, 16))

    def test_render_previews_a_declaration_the_interface_does_not_use_alone(self):
        self.write("ui.yui", USED)

        # A drawing is given the size of its view box and the first palette of the file
        self.assertEqual(self.render("ui.yui", "--drawing", "Spare", "--scale", "1"), (48, 24))
        self.assertEqual(self.first_pixel(), (255, 0, 0))

        self.assertEqual(self.render("ui.yui", "--as", "Unused", "--scale", "1"), (200, 200))
        self.assertEqual(self.render("ui.yui", "--drawing", "Dial", "--as", "Slider", "--scale", "1"), (200, 200))

    def test_render_draws_an_element_or_a_region(self):
        self.write("ui.yui", USED)
        self.assertEqual(self.render("ui.yui", "--element", "second", "--margin", "0", "--scale", "1"), (20, 20))
        self.assertEqual(self.first_pixel(), (0, 0, 255))
        self.assertEqual(self.render("ui.yui", "--element", "second", "--scale", "1"), (36, 36))
        self.assertEqual(self.render("ui.yui", "--drawing", "Dial", "--element", "1", "--margin", "0", "--scale", "1"), (20, 20))
        self.assertEqual(self.render("ui.yui", "--region", "90,70,50,40", "--scale", "1"), (10, 10))

    def test_render_draws_guides_over_the_components_named(self):
        self.write("ui.yui", USED)
        self.assertEqual(self.render("ui.yui", "--scale", "1"), (100, 80))
        plain = (self.root / "out.png").read_bytes()

        self.assertEqual(self.render("ui.yui", "--guides", "first,1", "--scale", "1"), (100, 80))
        self.assertNotEqual((self.root / "out.png").read_bytes(), plain)

    def test_render_draws_guides_where_a_scene_shows_its_parts(self):
        self.write("scene.yui", SCENE.replace("GEOMETRY", "id: square; " + QUAD))
        self.render("scene.yui", "--size", "64x64", "--scale", "1")
        plain = (self.root / "out.png").read_bytes()
        corner = self.first_pixel()

        # The square is outlined where the scene shows it. As a component it has the area of its scene, whose corner
        # stays as it is
        self.render("scene.yui", "--size", "64x64", "--scale", "1", "--guides", "square")
        self.assertNotEqual((self.root / "out.png").read_bytes(), plain)
        self.assertLess(self.first_pixel()[2], corner[2] + 64)

    def test_render_draws_a_scene_once_it_has_settled(self):
        self.write("scene.yui", SCENE.replace("GEOMETRY", QUAD))
        self.assertEqual(self.render("scene.yui", "--size", "64x64", "--scale", "1"), (64, 64))

        # The square shows in the middle of the scene, and the background of the scene around it
        self.render("scene.yui", "--size", "64x64", "--scale", "1", "--region", "0,0,8,8")
        corner = self.first_pixel()
        self.render("scene.yui", "--size", "64x64", "--scale", "1", "--region", "28,28,8,8")
        self.assertGreater(self.first_pixel()[0], corner[0])

        # A scene standing still is drawn until it shows its final picture, so nothing is told about it
        result = self.invoke("render", "scene.yui", "--output", "out.png", "--size", "64x64", "--scale", "1")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("Scene3D", result.stderr)

    def test_render_reports_what_cant_be_drawn(self):
        self.write("broken.yui", UNKNOWN_TYPE)
        self.write("empty.yui", "")
        self.write("style.yui", STYLE_ONLY)
        self.write("dot.yui", "drawing Dot {\n    circle { center: bounds.center; radius: 20; fill: #ff0000; }\n}\n")

        result = self.render("broken.yui", code=1)
        self.assertIn(":1:13: error: ", result.stderr)

        self.assertIn("nothing to render", self.render("empty.yui", code=1).stderr)
        self.assertIn("nothing to render", self.render("style.yui", code=1).stderr)
        self.assertIn("Missing", self.render("dot.yui", "--drawing", "Missing", code=1).stderr)
        self.assertIn("Missing", self.render("dot.yui", "--palette", "Missing", code=1).stderr)

        self.write("used.yui", USED)
        self.assertIn("nobody", self.render("used.yui", "--element", "nobody", code=1).stderr)
        self.assertIn("nobody", self.render("used.yui", "--guides", "first,nobody", code=1).stderr)
        self.assertIn("nothing of the interface", self.render("used.yui", "--region", "500,500,10,10", code=1).stderr)

    def test_render_styles_the_interface_at_the_size_it_is_drawn_at(self):
        self.write("ui.yui", SIZED)

        # The rules are applied when the file is loaded, before the interface has its size: those reading it follow it
        self.render("ui.yui", "--size", "8x8", "--scale", "1")
        self.assertEqual(self.first_pixel(), (255, 0, 0))
        self.render("ui.yui", "--size", "4x4", "--scale", "1")
        self.assertNotEqual(self.first_pixel(), (255, 0, 0))

    def test_render_reports_the_warnings_of_a_document(self):
        path = self.write("ui.yui", UNDECLARED_PROPERTY)
        result = self.invoke("render", "ui.yui", "--output", "out.png")

        # They are told once the file is loaded, so where nothing can draw too, and they fail nothing
        self.assertIn(result.returncode, (0, 3), result.stderr)
        self.assertIn(f"{path}:2:", result.stderr)
        self.assertIn(": warning: ", result.stderr)
        self.assertIn("mysterySetting", result.stderr)

    def test_render_replaces_the_image_that_was_there(self):
        self.write("ui.yui", VALID)
        self.write("out.png", "not an image")
        self.assertEqual(self.render("ui.yui", "--size", "8x8", "--scale", "1"), (8, 8))

        # The image is written beside the file it replaces, then takes its place: none is left beside it
        self.assertEqual(sorted(path.name for path in self.root.iterdir() if path.suffix == ".png"), ["out.png"])

        # One that can't be written is told
        self.write("taken", "a file, not a folder")
        result = self.invoke("render", "ui.yui", "--output", "taken/out.png", "--size", "8x8")
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn("can't write", result.stderr)

    def test_render_usage_errors(self):
        self.write("ui.yui", VALID)
        self.assertEqual(self.invoke("render", "ui.yui").returncode, 2)
        self.assertEqual(self.invoke("render", "--output", "out.png").returncode, 2)
        self.assertEqual(self.invoke("render", "missing.yui", "--output", "out.png").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--size", "big").returncode, 2)
        for size in ("640x400abc", "640x400x2", "x400", "-640x400", "4097x10"):
            with self.subTest(size=size):
                self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--size", size).returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--default-size", "10x4097").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--scale", "0").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--theme", "sepia").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--drawing", "A", "--palette", "B").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--as", "}").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--region", "1,2,3").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--region", ".,0,4,4").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--margin", "wide").returncode, 2)
        self.assertEqual(self.invoke("render", "ui.yui", "--output", "out.png", "--element", "knob", "--region", "0,0,4,4").returncode, 2)

    # ==========================================================================
    # inspect

    def inspect(self, *args, code=0):
        """Returns the layout inspect prints, or what it ran into when it is expected to fail."""
        result = self.invoke("inspect", *args)
        self.assertEqual(result.returncode, code, result.stderr)
        return json.loads(result.stdout) if code == 0 else result

    def test_inspect_describes_the_components_with_their_place(self):
        path = self.write("ui.yui", 'Column {\n    padding: 10;\n    Label { id: title; text: "Hello"; preferredHeight: 20; }\n'
                                    '    Slider { flexGrow: 1; }\n}\n')
        layout = self.inspect("ui.yui", "--size", "200x100")
        self.assertEqual(layout["file"], str(path))
        self.assertEqual((layout["width"], layout["height"]), (200, 100))
        self.assertEqual(layout["warnings"], [])

        root = layout["root"]
        self.assertEqual((root["type"], root["path"], root["line"], root["bounds"]), ("Column", "", 1, [0, 0, 200, 100]))
        self.assertNotIn("id", root)

        title, slider = root["children"]
        self.assertEqual((title["type"], title["id"], title["path"], title["line"], title["text"]), ("Label", "title", "0", 3, "Hello"))
        self.assertEqual((slider["type"], slider["path"], slider["line"]), ("Slider", "1", 4))
        self.assertEqual(title["bounds"][3], 20)
        self.assertGreaterEqual(slider["bounds"][1], title["bounds"][1] + 20)
        self.assertGreater(slider["bounds"][3], 20)

    def test_inspect_warns_about_what_has_no_size(self):
        self.write("ui.yui", NO_HEIGHT)
        layout = self.inspect("ui.yui", "--size", "200x100")
        self.assertEqual(len(layout["warnings"]), 1, layout["warnings"])
        self.assertIn("Row #bar has no ", layout["warnings"][0]["message"])
        self.assertEqual((layout["warnings"][0]["path"], layout["warnings"][0]["line"]), ("0", 2))

    def test_inspect_describes_a_scene(self):
        self.write("scene.yui", SCENE.replace("GEOMETRY", QUAD))
        layout = self.inspect("scene.yui", "--size", "64x64")

        # What is of a scene is not laid out, so it is not told to lack a size
        self.assertEqual(layout["warnings"], [])

        camera, mesh = layout["root"]["children"]
        self.assertEqual((layout["root"]["type"], camera["type"], mesh["type"], mesh["children"][0]["type"]), ("Scene3D", "Camera3D", "Mesh3D", "Material3D"))

    def test_inspect_lays_out_what_a_file_declares(self):
        self.write("dot.yui", "drawing Dot {\n    circle { center: bounds.center; radius: 20; fill: #ff0000; }\n}\n")
        layout = self.inspect("dot.yui", "--drawing", "Dot", "--as", "Slider")
        self.assertEqual((layout["root"]["type"], layout["width"], layout["height"]), ("Slider", 200, 200))

    def test_inspect_describes_a_declaration_where_the_interface_uses_it(self):
        self.write("ui.yui", USED)

        first, second, caption = self.inspect("ui.yui")["root"]["children"]
        self.assertEqual(first["paintBounds"], [6, 16, 38, 38])
        self.assertNotIn("paintBounds", second)

        used = self.inspect("ui.yui", "--drawing", "Dial")
        self.assertEqual((used["root"]["type"], used["root"]["id"], used["root"]["path"], used["root"]["bounds"]), ("Slider", "first", "0", [10, 20, 30, 30]))
        self.assertEqual((used["width"], used["height"]), (100, 80))
        self.assertEqual(self.inspect("ui.yui", "--as", "Caption")["root"]["id"], "caption")

        # A component is described alone when named, another use of the drawing as well
        self.assertEqual(self.inspect("ui.yui", "--element", "second")["root"]["bounds"], [60, 20, 20, 20])
        self.assertEqual(self.inspect("ui.yui", "--drawing", "Dial", "--element", "1")["root"]["id"], "second")
        self.assertIn("nobody", self.inspect("ui.yui", "--element", "nobody", code=1).stderr)

        # What the interface does not use stands alone in place of it
        self.assertEqual((self.inspect("ui.yui", "--drawing", "Spare")["width"], self.inspect("ui.yui", "--as", "Unused")["width"]), (48, 200))

    def test_inspect_tells_when_a_drawing_needs_the_widget_it_is_made_for(self):
        self.write("needle.yui", NEEDLE)

        alone = self.invoke("inspect", "needle.yui")
        self.assertEqual(alone.returncode, 0, alone.stderr)
        self.assertIn("Unknown symbol 'normalized'", alone.stderr)
        self.assertIn("hint: ", alone.stderr)

        hosted = self.invoke("inspect", "needle.yui", "--as", "Slider")
        self.assertEqual(hosted.returncode, 0, hosted.stderr)
        self.assertNotIn("hint: ", hosted.stderr)

    def test_inspect_reports_what_cant_be_laid_out(self):
        self.write("broken.yui", UNKNOWN_TYPE)
        self.write("style.yui", STYLE_ONLY)
        result = self.inspect("broken.yui", code=1)
        self.assertIn(":1:13: error: ", result.stderr)
        self.assertEqual(result.stdout, "")
        self.assertIn("nothing to inspect", self.inspect("style.yui", code=1).stderr)

    def test_inspect_usage_errors(self):
        self.write("ui.yui", VALID)
        self.assertEqual(self.invoke("inspect").returncode, 2)
        self.assertEqual(self.invoke("inspect", "missing.yui").returncode, 2)
        self.assertEqual(self.invoke("inspect", "ui.yui", "--size", "big").returncode, 2)
        self.assertEqual(self.invoke("inspect", "ui.yui", "--size", "640x400abc").returncode, 2)
        self.assertEqual(self.invoke("inspect", "ui.yui", "--size", "4097x10").returncode, 2)
        self.assertEqual(self.inspect("ui.yui", "--size", "4096x10")["width"], 4096)
        self.assertEqual(self.invoke("inspect", "ui.yui", "--scale", "2").returncode, 2)
        self.assertEqual(self.invoke("inspect", "ui.yui", "--drawing", "A", "--palette", "B").returncode, 2)

    # ==========================================================================
    # outline, complete, definition, hover

    def ask(self, command, *args, code=0):
        """Returns what a command of an editor answers."""
        result = self.invoke(command, *args)
        self.assertEqual(result.returncode, code, result.stderr)
        return json.loads(result.stdout) if code == 0 else result

    @staticmethod
    def place(text, marker, inside=0):
        """Returns the place right after a marker of a text, or that many characters before its end, as <line>:<column>."""
        index = text.index(marker) + len(marker) - inside
        return f"{text.count(chr(10), 0, index) + 1}:{index - text.rfind(chr(10), 0, index)}"

    def labels(self, marker, inside=0):
        found = self.ask("complete", "ui.yui", "--at", self.place(TYPED, marker, inside))
        return {item["label"]: item for item in found["items"]}

    def test_outline_tells_what_a_file_that_does_not_load_is_made_of(self):
        self.write("ui.yui", TYPED)
        parts = self.write("parts.yui", PARTS)
        self.assertEqual(self.invoke("verify", "ui.yui").returncode, 1)

        outline = self.ask("outline", "ui.yui")
        symbols = outline["symbols"]
        self.assertEqual([(symbol["name"], symbol["kind"]) for symbol in symbols],
                         [("tokens", "tokens"), ("Ember", "palette"), ("Knob", "drawing"), ("Dial", "component"), ("style", "style"), ("Column #panel", "element")])
        self.assertEqual([child["name"] for child in symbols[2]["children"]], ["ring"])
        self.assertEqual([child["name"] for child in symbols[4]["children"]], ["#add, .knob", ".bar"])
        self.assertEqual([child["name"] for child in symbols[5]["children"]], ["Dial #cutoff", "Dial #other", "Slider"])
        self.assertEqual((symbols[2]["range"][:2], symbols[2]["selection"]), ([7, 1], [7, 1, 7, 13]))

        self.assertEqual(outline["imports"], [{"path": "parts.yui", "range": [1, 9, 1, 18], "file": str(parts)}])

        # The colors are those written as values: the id of a selector is not one
        lines = TYPED.split("\n")
        written = [lines[color["range"][0] - 1][color["range"][1] - 1:color["range"][3] - 1] for color in outline["colors"]]
        self.assertEqual(written, ["#1b1b1e", "#ff8800", "#ffcc00", "#abc"])
        self.assertEqual([round(part * 255) for part in outline["colors"][3]["color"]], [0xaa, 0xbb, 0xcc, 255])

        # What it can show is its interface, what it declares and what the files it imports declare
        self.assertEqual([target["id"] for target in outline["targets"]],
                         ["root", "drawing:Knob", "palette:Ember", "component:Dial", "drawing:Bar", "component:Toolbar"])
        self.assertEqual(outline["targets"][4], {"id": "drawing:Bar", "label": "Drawing: Bar (parts.yui)", "drawing": "Bar", "palette": "", "component": ""})
        self.assertEqual(outline["hosts"][0], "Component")
        self.assertTrue({"Slider", "Dial", "Toolbar"} <= set(outline["hosts"]))

    def test_complete_tells_what_can_be_written_at_a_place(self):
        self.write("ui.yui", TYPED)
        self.write("parts.yui", PARTS)
        self.write("ui.models.json", models_json(node("params", {"cutoff": 0.5, "name": "Init"})))

        # Where a statement starts: the properties and signals of the component, and the types it can hold
        statements = self.labels("Slider { wid")
        self.assertEqual((statements["width"]["kind"], statements["onValueChanged"]["kind"], statements["Dial"]["kind"]), ("property", "signal", "type"))
        self.assertIn("Toolbar", statements)

        # A component declared adds its own to those of the type it is made from
        declared = self.labels("        cap")
        self.assertEqual((declared["caption"]["detail"], declared["turned"]["kind"]), ("string", "signal"))
        self.assertIn("value", declared)

        # The body of a component declared tells where the children of its uses go, which nothing else does
        self.assertEqual(self.labels("signal turned (amount);\n")["children"]["kind"], "keyword")
        self.assertNotIn("children", declared)

        # In a drawing: what an element holds and takes, and the drawings it can use
        shape = self.labels("        ra")
        self.assertTrue({"radius", "center", "fill"} <= set(shape))
        self.assertNotIn("width", shape)
        self.assertTrue({"Cap", "Knob", "Bar"} <= set(self.labels("    use ")))

        # After a dot: the colors of the palettes, and the properties of a model
        self.assertTrue({"accent", "glow"} <= set(self.labels("= palette.")))
        self.assertEqual(sorted(self.labels("<=> params.")), ["cutoff", "name"])

        # The value of a property: the drawings declared, or what an enumeration takes
        self.assertTrue({"Knob", "Bar", "none"} <= set(self.labels(".knob { drawing: ")))
        self.assertIn("SliderType.rotaryVerticalDrag", self.labels("sliderType: "))
        self.assertEqual(set(self.labels("palette Ember { mode: ")), {"PaletteMode.light", "PaletteMode.dark"})
        self.assertEqual(set(self.labels("mode: PaletteMode.")), {"light", "dark"})

        # At the top of a file: what it is made of
        self.assertTrue({"import", "style", "Slider"} <= set(self.labels('import "parts.yui";\n')))

    def test_machine_references_resolve_in_their_own_scope(self):
        self.write("main.yui", 'machine job { initial: idle; state idle { transition done { event: go; } } state done {} }\n'
                   'machine other { initial: done; state done {} }\n'
                   'TextButton { text: root.job; onClick: send ("job", "go"); }\n')
        symbols = self.ask("symbols", "main.yui")["symbols"]
        job = next(symbol for symbol in symbols if symbol["name"] == "job")
        self.assertEqual([ref["range"][0] for ref in job["references"]], [3, 3])
        for state in (symbol for symbol in symbols if symbol["name"] == "done"):
            self.assertEqual([ref["range"][0] for ref in state["references"]], [state["selection"][0]])

    def test_symbols_resolve_a_shared_fragment_in_each_importing_root(self):
        fragment = ('Column {\n    Dial { id: cutoff; }\n'
                    '    Label { text: format ("cutoff.level", cutoff.level); } // cutoff.level\n}\n')
        panel = self.write("parts/panel.yui", fragment)
        self.write("shared.yui", 'import "parts/panel.yui";\n')
        for name in ("first", "second"):
            root = self.write(f"{name}.yui", 'import "shared.yui";\ncomponent Dial : Slider { property level: number = 0; }\n')
            answer = self.ask("symbols", root.name)
            self.assertTrue(answer["complete"])
            self.assertIn(str(panel), answer["files"])
            symbols = {symbol["name"]: symbol for symbol in answer["symbols"]}
            self.assertEqual(symbols["cutoff"]["selection"], [2, 16, 2, 22])
            self.assertEqual(symbols["level"]["file"], str(root))
            for member in ("cutoff", "level"):
                references = symbols[member]["references"]
                self.assertEqual(len(references), 1)
                self.assertEqual(references[0]["file"], str(panel))
                self.assertEqual(references[0]["range"][0], 3)

            target = self.ask("definition", root.name, "--source", "parts/panel.yui",
                              "--at", self.place(fragment, ", cutoff.level", 2))
            self.assertEqual(target["file"], str(root))
            self.assertEqual(target["line"], 2)

    def test_symbols_do_not_treat_missing_imports_as_complete(self):
        self.write("main.yui", 'import "missing.yui";\nColumn { id: panel; }\n')
        self.assertFalse(self.ask("symbols", "main.yui")["complete"])

    def test_symbols_distinguish_private_ids_aliases_and_signal_uses(self):
        self.write("parts.yui", 'component Dial : Column {\n'
                                '    property alias level <=> knob.value;\n'
                                '    signal turned (amount: number);\n'
                                '    Slider { id: knob; onValueChanged: root.turned (value); }\n'
                                '}\n')
        self.write("ui.yui", 'import "parts.yui";\n'
                             'Column { Dial { id: knob; turned: action ("turn"); }\n'
                             '    Slider { value: knob.level; } }\n')
        answer = self.ask("symbols", "ui.yui")
        symbols = {(Path(item["file"]).name, item["name"]): item for item in answer["symbols"]}

        def uses(file, name):
            return [(Path(ref["file"]).name, ref["range"][0]) for ref in symbols[file, name]["references"]]

        self.assertEqual(uses("parts.yui", "knob"), [("parts.yui", 2)])
        self.assertEqual(uses("ui.yui", "knob"), [("ui.yui", 3)])
        self.assertEqual(uses("parts.yui", "level"), [("ui.yui", 3)])
        self.assertCountEqual(uses("parts.yui", "turned"), [("ui.yui", 2), ("parts.yui", 4)])
        self.assertIn("Slider", answer["reservedNames"])

    def test_complete_and_hover_follow_the_receiver_and_expression_scope(self):
        self.write("parts.yui", 'component Dial : Slider { property caption: string; signal turned (amount); }\n'
                                'function scale (level, gain): level * gain;\n')
        text = ('import "parts.yui";\n'
                'component Panel : Column { property active: boolean; Label { visible: root.active; } }\n'
                'drawing Face { let dialSize: 10; circle { radius: di; cap: ro; fill: palette.accent.withAlpha (1); } }\n'
                'style { Slider { transition: value 120ms; } }\n'
                'Column { direction: FlexDirection.column; Dial { id: cutoff; } Label { visible: tr; text: cutoff.caption; }\n'
                '    Slider { value: scale (cutoff.value, 2); } }\n'
                '// import "ignored"\n')
        self.write("ui.yui", text)

        def ask(command, marker, inside=0):
            return self.ask(command, "ui.yui", "--at", self.place(text, marker, inside))

        def labels(marker):
            return {item["label"] for item in ask("complete", marker)["items"]}

        members = labels("cutoff.ca")
        self.assertTrue({"value", "caption", "turned"} <= members)
        self.assertNotIn("active", members)
        self.assertIn("active", labels("root."))
        self.assertTrue({"true", "false"} <= labels("visible: tr"))
        self.assertIn("dialSize", labels("radius: di"))
        self.assertTrue({"StrokeCap.round", "StrokeCap.square"} <= labels("cap: ro"))
        self.assertTrue({"row", "column"} <= labels("FlexDirection."))
        self.assertNotIn("dialSize", labels("value: sc"))
        self.assertIn("scale", labels("value: sc"))
        self.assertIn("withAlpha", labels("palette.accent.w"))
        self.assertIn("ms", labels("120m"))
        self.assertEqual(ask("complete", 'import "pa')["importPrefix"], "pa")
        self.assertEqual(ask("complete", '// import "ig'), {"items": []})
        self.assertIn("caption: string", ask("hover", "cutoff.caption", 1)["code"])
        self.assertIn("scale (level, gain)", ask("hover", "value: scale", 1)["code"])
        self.assertIn("withAlpha (", ask("hover", "withAlpha", 1)["code"])

    def test_hover_shows_model_and_event_field_types(self):
        text = 'Slider { value: params.gain; onPress: (e) => action ("clicked", e.right); }'
        self.write("ui.yui", text)
        self.write("ui.models.json", models_json(node("params", {"gain": 0.5})))
        for field, code in (("params.gain", "gain: number"), ("e.right", "right: boolean")):
            self.assertEqual(self.ask("hover", "ui.yui", "--at", self.place(text, field, 1))["code"], code)

    def test_complete_marks_only_import_strings_for_path_suggestions(self):
        for text, prefix in (("import 'parts/di", "parts/di"), ('import "parts.yui"', None),
                             ('Label { text: "parts/di', None), ('/* import "parts/di', None)):
            with self.subTest(text=text):
                self.write("ui.yui", text)
                found = self.ask("complete", "ui.yui", "--at", "1:99")
                self.assertEqual(found.get("importPrefix"), prefix)

    def test_signature_tracks_the_innermost_call_and_ignores_quoted_commas(self):
        self.write("parts.yui", "function pair (first, second): first + second;\n")
        text = ('import "parts.yui";\n'
                'Label { text: pair (format ("a,)", clamp (1, 2, 3)), /* , */ pair ("x,y", "z")); }\n')
        self.write("ui.yui", text)

        def signature(marker):
            return self.ask("signature", "ui.yui", "--at", self.place(text, marker))

        inner = signature("clamp (1, 2,")
        self.assertEqual(inner["activeParameter"], 2)
        self.assertTrue(any(item["label"].startswith("clamp (") for item in inner["signatures"]))
        outer = signature("3)), /* , */ ")
        self.assertEqual(outer["activeParameter"], 1)
        self.assertEqual(outer["signatures"][0]["parameters"], ["first", "second"])
        self.assertEqual(signature('pair ("x,y"')["activeParameter"], 0)
        self.assertEqual(signature('"z"))')["signatures"], [])

    def test_definition_tells_where_what_is_named_is_declared(self):
        ui = self.write("ui.yui", TYPED)
        parts = self.write("parts.yui", PARTS)

        def definition(marker, inside=1):
            return self.ask("definition", "ui.yui", "--at", self.place(TYPED, marker, inside))

        self.assertEqual(definition(".knob { drawing: Knob"), {"file": str(ui), "line": 7, "column": 9})
        self.assertEqual(definition(".bar { drawing: Bar"), {"file": str(parts), "line": 1, "column": 9})
        self.assertEqual(definition('import "parts'), {"file": str(parts), "line": 1, "column": 1})
        self.assertEqual(definition("    use Cap"), {"file": str(ui), "line": 9, "column": 13})
        self.assertEqual(definition("= palette.glow"), {"file": str(ui), "line": 5, "column": 67})
        self.assertEqual(definition("    Dial { id: cutoff", inside=14), {"file": str(ui), "line": 16, "column": 11})
        self.assertEqual(definition("id: panel"), {})

    def test_hover_tells_what_a_property_is(self):
        self.write("ui.yui", TYPED)
        self.write("parts.yui", PARTS)

        told = self.ask("hover", "ui.yui", "--at", self.place(TYPED, "id: cutoff; sliderType", 1))
        self.assertEqual(told["code"], "sliderType: enumeration")
        self.assertIn("SliderType.rotaryVerticalDrag", told["values"])
        self.assertEqual(told["range"], [28, 24, 28, 34])

        # Only what a statement starts with is one
        self.assertEqual(self.ask("hover", "ui.yui", "--at", self.place(TYPED, "id: cutoff", 1)), {})

        # A type that does not tell what it is tells nothing
        self.assertEqual(self.ask("hover", "ui.yui", "--at", self.place(TYPED, "Column", 1)), {})

    def test_editor_commands_tell_the_shaders_of_a_file(self):
        path = self.write("fx.yui", SHADERS)
        crt = 'shader Crt {\n    fragment: "fx/crt.frag";\n    property intensity: number;\n    property tint: color;\n}'

        def ask(command, marker, inside=1):
            return self.ask(command, "fx.yui", "--at", self.place(SHADERS, marker, inside))

        # A shader is outlined with what it declares, and is nothing that is shown by itself
        outline = self.ask("outline", "fx.yui")
        symbols = outline["symbols"]
        self.assertEqual([(symbol["name"], symbol["kind"]) for symbol in symbols],
                         [("Crt", "shader"), ("Hologram", "shader"), ("Screen", "drawing"), ("style", "style"), ("Scene3D", "element")])
        self.assertEqual([(child["name"], child["kind"], child["detail"]) for child in symbols[0]["children"]],
                         [("intensity", "property", "number"), ("tint", "property", "color")])
        self.assertEqual((symbols[0]["range"][:2], symbols[0]["selection"]), ([1, 1], [1, 1, 1, 11]))
        self.assertEqual([target["id"] for target in outline["targets"]], ["root", "drawing:Screen"])

        # It is declared where its name is written, wherever it is named from
        declared = {"file": str(path), "line": 1, "column": 8}
        self.assertEqual(ask("definition", ".display { effect: Crt"), declared)
        self.assertEqual(ask("definition", "    use Crt"), declared)
        self.assertEqual(ask("definition", 'Material3D { shader: "Hologram'), {"file": str(path), "line": 7, "column": 8})

        # And told there as it is declared: the file it is made from and what it takes
        told = ask("hover", ".display { effect: Crt")
        self.assertEqual((told["code"], told["range"]), (crt, [17, 24, 17, 27]))
        self.assertEqual(ask("hover", "    use Crt")["code"], crt)
        self.assertEqual(ask("hover", "shader Crt")["code"], crt)
        told = ask("hover", 'Material3D { shader: "Hologram')
        self.assertEqual((told["code"], told["range"]),
                         ('shader Hologram {\n    material: "fx/hologram.glsl";\n    property rim: color;\n}', [23, 31, 23, 39]))

        # A string that names no shader is nothing
        self.assertEqual(ask("hover", 'fragment: "fx/crt'), {})
        self.assertEqual(ask("definition", 'fragment: "fx/crt'), {})

    def test_complete_tells_the_fields_of_the_event_a_handler_names(self):
        handlers = ('Column {\n'
                    '    Slider { onPress: (e) => if (e.) take (); }\n'
                    '    Slider { onDrag: (e) => { action ("moved", e.); } }\n'
                    '    Slider { onValueChanged: (v) => action ("a", v.); }\n'
                    '    Slider { onPress: (e) => { } }\n'
                    '    Component { onKeyPress: root.moveFocus (FocusMove.next); }\n'
                    '}\n')
        self.write("handlers.yui", handlers)

        def labels(marker, inside=0):
            found = self.ask("complete", "handlers.yui", "--at", self.place(handlers, marker, inside))
            return {item["label"]: item for item in found["items"]}

        # After the name a handler gives the event of its signal: the fields of that event
        pressed = labels("if (e.")
        self.assertEqual((pressed["x"]["detail"], pressed["right"]["detail"], pressed["position"]["detail"]), ("number", "boolean", "point"))
        self.assertEqual(pressed["x"]["kind"], "field")
        self.assertNotIn("dx", pressed)
        self.assertIn("dx", labels('"moved", e.'))

        # An argument that is a value has none
        self.assertEqual(labels('"a", v.'), {})

        # In the block of a handler: what it can call
        self.assertTrue({"action", "set", "take", "drag", "if"} <= set(labels("(e) => { }", 2)))
        self.assertTrue({"focus", "moveFocus"} <= set(labels("onKeyPress: root.")))
        self.assertTrue({"FocusMove.first", "FocusMove.last"} <= set(labels("moveFocus (")))
        self.assertEqual(set(labels("moveFocus (FocusMove.")), {"first", "last", "next", "previous", "left", "right", "up", "down"})

    def test_complete_tells_the_shaders_and_what_they_take(self):
        self.write("fx.yui", SHADERS)

        def labels(marker):
            found = self.ask("complete", "fx.yui", "--at", self.place(SHADERS, marker))
            return {item["label"]: item for item in found["items"]}

        # A shader is declared at the top of a file, and names in its block what it is made from and what it takes
        self.assertIn("shader", {item["label"] for item in self.ask("complete", "fx.yui", "--at", "99:99")["items"]})
        self.assertEqual(sorted(labels("property tint: color = #ff8800;\n")), ["fragment", "material", "property"])

        # An effect and a drawing run a shader made from a fragment, a material is drawn by one made from a material
        effects = labels(".display { effect: ")
        self.assertEqual((effects["Crt"]["kind"], effects["Crt"]["detail"]), ("shader", 'fragment: "fx/crt.frag"'))
        self.assertIn("none", effects)
        self.assertNotIn("Hologram", effects)

        used = labels("    use ")
        self.assertTrue({"Crt", "Screen"} <= set(used))
        self.assertNotIn("Hologram", used)

        # Which it names bare, as a drawing is named, and still in a string being typed, where nothing else is told
        materials = labels("Material3D { shader: ")
        self.assertEqual((materials["Hologram"]["kind"], materials["Hologram"]["detail"]), ("shader", 'material: "fx/hologram.glsl"'))
        self.assertNotIn("Crt", materials)
        self.assertEqual(list(labels('Material3D { shader: "')), ["Hologram"])

        # What a shader declares is set where it is used: in the rule picking it, in a `use` and on a material
        self.assertEqual(labels("effect: Crt; intensity: 0.8;")["tint"]["detail"], "color")
        self.assertTrue({"intensity", "tint", "bounds"} <= set(labels("use Crt { bounds: bounds;")))

        material = labels('Material3D { shader: "Hologram";')
        self.assertEqual(material["rim"]["detail"], "color")
        self.assertIn("roughness", material)

    def test_editor_commands_tell_the_3d_types(self):
        self.write("fx.yui", SHADERS)

        def ask(command, marker, inside=0):
            return self.ask(command, "fx.yui", "--at", self.place(SHADERS, marker, inside))

        # They are types as any other: what a scene holds, and the properties of each
        labels = {item["label"]: item for item in ask("complete", "Scene3D {\n")["items"]}
        self.assertEqual((labels["Mesh3D"]["kind"], labels["background"]["kind"], labels["background"]["detail"]), ("type", "property", "color"))
        self.assertTrue({"Camera3D", "Light3D", "Model3D", "Node3D", "Material3D", "toneMapping"} <= set(labels))
        self.assertIn("ToneMapping.agx", {item["label"] for item in ask("complete", "toneMapping: ")["items"]})

        told = ask("hover", "    toneMapping", 1)
        self.assertEqual(told["code"], "toneMapping: enumeration")
        self.assertIn("ToneMapping.agx", told["values"])

        # A type that tells what it is tells it where it is offered, and where a component of it starts
        self.assertIn("Node3D", labels["Mesh3D"]["documentation"])

        told = ask("hover", "    Mesh3D", 1)
        self.assertEqual((told["code"], told["range"]), ("Mesh3D", [22, 5, 22, 11]))
        self.assertIn("triangles", told["text"])

    def test_editor_commands_read_what_is_written_between_single_quotes(self):
        self.write("ui.yui", QUOTED)
        parts = self.write("parts.yui", PARTS)

        # A string is no code, between single quotes as between double ones: what it holds, a quote written
        # after a backslash included, neither ends its statement nor opens a block
        outline = self.ask("outline", "ui.yui")
        symbols = outline["symbols"]
        self.assertEqual([(symbol["name"], symbol["kind"]) for symbol in symbols], [("Glow", "shader"), ("Column #panel", "element")])
        self.assertEqual([(child["name"], child["detail"]) for child in symbols[0]["children"]], [("tint", "color")])
        self.assertEqual([child["name"] for child in symbols[1]["children"]], ["Slider"])
        self.assertEqual(len(outline["colors"]), 1)

        # The file imported is followed, and told where its path is written
        self.assertEqual(outline["imports"], [{"path": "parts.yui", "range": [1, 9, 1, 18], "file": str(parts)}])
        self.assertEqual([target["id"] for target in outline["targets"]], ["root", "drawing:Bar", "component:Toolbar"])
        self.assertEqual(self.ask("definition", "ui.yui", "--at", "1:10"), {"file": str(parts), "line": 1, "column": 1})

        # What follows the string is completed as what it is written in, a component of the interface
        found = self.ask("complete", "ui.yui", "--at", self.place(QUOTED, "Slider { wid"))
        labels = {item["label"] for item in found["items"]}
        self.assertTrue({"width", "Toolbar"} <= labels, labels)
        self.assertNotIn("fragment", labels)

    def test_editor_commands_usage_errors(self):
        self.write("ui.yui", VALID)
        self.assertEqual(self.invoke("outline").returncode, 2)
        self.assertEqual(self.invoke("outline", "missing.yui").returncode, 2)
        self.assertEqual(self.invoke("complete", "ui.yui").returncode, 2)
        self.assertEqual(self.invoke("complete", "ui.yui", "--at", "3").returncode, 2)
        for place in ("3:4x", "3x:4", "1:1:1", " 1:1", "-1:1", "1:"):
            with self.subTest(place=place):
                self.assertEqual(self.invoke("complete", "ui.yui", "--at", place).returncode, 2)
        self.assertEqual(self.invoke("definition", "ui.yui", "--at", "0:1").returncode, 2)
        self.assertEqual(self.invoke("hover", "ui.yui", "--unknown").returncode, 2)
        # A place past the end of the file is its end
        self.assertIn("import", {item["label"] for item in self.ask("complete", "ui.yui", "--at", "99:99")["items"]})

    # ==========================================================================
    # mcp

    def mcp(self, *requests):
        """Sends requests to the server, each a method with its params, and returns the result of each."""
        messages = [{"jsonrpc": "2.0", "id": 0, "method": "initialize",
                     "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "test", "version": "1"}}},
                    {"jsonrpc": "2.0", "method": "notifications/initialized"}]
        messages += [{"jsonrpc": "2.0", "id": index + 1, "method": method, "params": params}
                     for index, (method, params) in enumerate(requests)]

        result = self.invoke("mcp", stdin="".join(json.dumps(message) + "\n" for message in messages))
        self.assertEqual(result.returncode, 0, result.stderr)

        # The output holds the answers and nothing else, one per line
        answers = {answer["id"]: answer for answer in map(json.loads, result.stdout.splitlines())}
        self.assertEqual(answers[0]["result"]["serverInfo"]["name"], "yup_yui_tool")
        return [answers[index + 1]["result"] for index in range(len(requests))]

    def call(self, name, **arguments):
        """Calls a tool of the server: returns whether it failed, its text, and its image when it gives one."""
        result, = self.mcp(("tools/call", {"name": name, "arguments": arguments}))
        image = next((base64.b64decode(block["data"]) for block in result["content"] if block["type"] == "image"), None)
        return result.get("isError", False), result["content"][0]["text"], image

    def test_mcp_lists_the_tools(self):
        listed, = self.mcp(("tools/list", {}))
        tools = {tool["name"]: tool for tool in listed["tools"]}
        self.assertEqual(sorted(tools), ["yui_check", "yui_inspect", "yui_render", "yui_schema"])
        self.assertEqual(tools["yui_check"]["inputSchema"]["required"], ["file"])
        self.assertIn("states", tools["yui_render"]["inputSchema"]["properties"])
        self.assertEqual(self.invoke("mcp", "extra").returncode, 2)

    def test_mcp_checks_a_file(self):
        path = self.write("ui.yui", UNKNOWN_TYPE)
        failed, text, image = self.call("yui_check", file="ui.yui")
        found = json.loads(text)
        self.assertFalse(failed)
        self.assertIsNone(image)
        self.assertEqual((found["file"], found["errors"], found["warnings"]), (str(path), 1, 0))
        self.assertEqual((found["problems"][0]["line"], found["problems"][0]["column"]), (1, 13))

    def test_mcp_uses_the_models_next_to_a_file(self):
        self.write("ui.yui", "Slider { id: gain; value <=> model.gain; }\n")
        self.assertEqual(json.loads(self.call("yui_check", file="ui.yui")[1])["errors"], 1)

        self.write("ui.models.json", models_json(node("model", {"gain": 0.5})))
        self.assertEqual(json.loads(self.call("yui_check", file="ui.yui")[1])["errors"], 0)
        self.assertFalse(self.call("yui_inspect", file="ui.yui", values={"model": {"gain": 0.9}})[0])
        self.assertTrue(self.call("yui_inspect", file="ui.yui", values={"model": {"level": 0.9}})[0])
        self.assertTrue(self.call("yui_check", file="ui.yui", models="missing.json")[0])

    def test_mcp_lists_the_models_a_file_lacks(self):
        self.write("ui.yui", 'component Knob : Slider {\n    property label: string = "x";\n    value <=> params.inner;\n}\n\n'
                             'Column {\n'
                             '    Slider { id: gain; value <=> params.cutoff; enabled: params.power && other.flag; }\n'
                             '    Label { text: "Level " + seq.name; opacity: seq.level * 0.5; }\n'
                             '    ToggleButton { checked <=> seq.on; onClick: action ("go", params.cutoff); }\n'
                             '    Knob { label: params.title; }\n'
                             '    Label { text: gain.valu; visible: seq.steps[2]; }\n'
                             '}\n')

        # With no models at all, every binding is told with a sample value of the type it feeds
        found = json.loads(self.call("yui_check", file="ui.yui")[1])
        self.assertMissing(found, node("params", {"cutoff": 0, "power": False, "inner": 0, "title": ""}),
                           node("other", {"flag": False}), node("seq", {"name": "", "level": 0, "on": False, "steps": [False]}))

        # What is left once they are added is not theirs to fix: here a property a component does not have
        self.assertEqual(found["errorsWithMissingModels"], 1)

        # What the models file declares is left out, and its values are kept
        self.write("ui.models.json", models_json(node("params", {"cutoff": 0.5, "power": True}), node("seq", {"name": "A", "level": 1, "on": True, "steps": [True]})))
        found = json.loads(self.call("yui_check", file="ui.yui")[1])
        self.assertMissing(found, node("params", {"inner": 0, "title": ""}), node("other", {"flag": False}))

        # A file lacking nothing says nothing of it
        self.write("plain.yui", VALID)
        self.assertNotIn("missingModels", json.loads(self.call("yui_check", file="plain.yui")[1]))

    def test_mcp_inspects_the_layout(self):
        self.write("ui.yui", NO_HEIGHT)
        failed, text, image = self.call("yui_inspect", file="ui.yui", size="200x100")
        layout = json.loads(text)
        self.assertFalse(failed)
        self.assertIsNone(image)
        self.assertEqual(layout["root"]["children"][0]["id"], "bar")
        self.assertEqual([warning["path"] for warning in layout["warnings"]], ["0"])
        self.assertEqual(layout["problems"], [])

    def test_mcp_inspects_the_elements_of_drawings(self):
        self.write("ui.yui", DRAWN)

        meter = json.loads(self.call("yui_inspect", file="ui.yui")[1])["root"]["children"][0]
        self.assertNotIn("drawing", meter)

        # The elements with an id, where they land in the interface
        meter = json.loads(self.call("yui_inspect", file="ui.yui", drawings=True)[1])["root"]["children"][0]
        elements = {element["id"]: element for element in meter["drawing"]}
        self.assertEqual(sorted(elements), ["caption", "dot", "tick", "track"])
        self.assertEqual((elements["track"]["type"], elements["track"]["bounds"], elements["track"]["line"]), ("rect", [22, 14, 20, 10], 2))
        self.assertEqual((elements["dot"]["bounds"], elements["dot"]["line"]), ([32, 32, 6, 6], 4))
        self.assertNotIn("rows", elements["dot"])

        # A component is described alone when asked, at the path it has in the interface
        alone = json.loads(self.call("yui_inspect", file="ui.yui", element="meter", drawings=True)[1])
        self.assertEqual((alone["root"]["id"], alone["root"]["path"], alone["root"]["bounds"]), ("meter", "0", [20, 10, 60, 50]))
        self.assertEqual(len(alone["root"]["drawing"]), 4)
        self.assertTrue(self.call("yui_inspect", file="ui.yui", element="nobody")[0])

        # What is repeated covers all its copies, and a text tells where its glyphs are
        self.assertEqual((elements["tick"]["bounds"], elements["tick"]["rows"]), ([20, 50, 24, 4], 3))
        self.assertEqual(elements["caption"]["bounds"], [20, 10, 60, 20])
        self.assertEqual(elements["caption"]["text"][:2], [20, 10])
        self.assertTrue(0 < elements["caption"]["text"][2] < 60)
        self.assertNotIn("text", elements["track"])

    def test_mcp_shows_a_declaration_where_the_interface_uses_it(self):
        self.write("ui.yui", USED)
        self.write("needle.yui", NEEDLE)

        used = json.loads(self.call("yui_inspect", file="ui.yui", drawing="Dial")[1])
        self.assertEqual(used["use"], {"type": "Slider", "id": "first", "path": "0"})
        self.assertEqual((used["root"]["id"], used["problems"]), ("first", []))
        self.assertEqual(json.loads(self.call("yui_inspect", file="ui.yui", drawing="Dial", element="second")[1])["root"]["id"], "second")
        self.assertNotIn("use", json.loads(self.call("yui_inspect", file="ui.yui", drawing="Spare")[1]))

        # A drawing made for a widget says so when it is shown on a plain component
        self.assertIn("hint", json.loads(self.call("yui_inspect", file="needle.yui")[1]))
        self.assertNotIn("hint", json.loads(self.call("yui_inspect", file="needle.yui", **{"as": "Slider"})[1]))

        failed, text, _ = self.call("yui_render", file="ui.yui", drawing="Dial")
        if failed and "no graphics device" in text:
            self.skipTest("no graphics device to render with")
        self.assertFalse(failed, text)

        drawn = json.loads(text)
        self.assertEqual((drawn["width"], drawn["height"], drawn["region"], drawn["use"]["id"]), (38, 38, [6, 16, 38, 38], "first"))

        # Guides are drawn over the components named
        plain = self.call("yui_render", file="ui.yui")[2]
        failed, _, guided = self.call("yui_render", file="ui.yui", guides=["first", "1"])
        self.assertFalse(failed)
        self.assertNotEqual(guided, plain)
        self.assertTrue(self.call("yui_render", file="ui.yui", guides=["nobody"])[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", guides="first")[0])

    def test_mcp_tells_why_a_tool_cant_answer(self):
        self.write("broken.yui", UNKNOWN_TYPE)
        self.write("ui.yui", VALID)

        failed, text, _ = self.call("yui_inspect", file="broken.yui")
        self.assertTrue(failed)
        self.assertIn(":1:13: error: ", text)

        self.assertTrue(self.call("yui_inspect", file="missing.yui")[0])
        self.assertTrue(self.call("yui_inspect", file="ui.yui", size="big")[0])
        self.assertTrue(self.call("yui_inspect", file="ui.yui", theme="sepia")[0])
        self.assertTrue(self.call("yui_inspect", file="ui.yui", states=[{"id": "nobody", "state": "hover"}])[0])
        self.assertTrue(self.call("yui_inspect", file="ui.yui", states=[{"id": "knob", "state": "focus"}])[0])
        self.assertTrue(self.call("yui_inspect", file="ui.yui", states=[{"path": "7", "state": "hover"}])[0])
        self.assertFalse(self.call("yui_inspect", file="ui.yui", states=[{"id": "knob", "state": "hover"}, {"path": "0", "state": "pressed"}])[0])
        self.assertTrue(self.call("yui_capture_preview")[0])
        self.assertTrue(self.call("yui_bogus")[0])

    def test_mcp_describes_what_a_file_can_name(self):
        described = json.loads(self.call("yui_schema")[1])
        self.assertIn("Slider", [entry["name"] for entry in described["types"]])
        self.assertIn("accent", described["paletteRoles"])

        # A type is described by what it declares itself, with the bases declaring the rest
        slider = json.loads(self.call("yui_schema", type="Slider")[1])
        properties = {entry["name"]: entry for entry in slider["properties"]}
        self.assertIn("value", properties)
        self.assertNotIn("visible", properties)
        self.assertEqual(slider["bases"], ["Component"])

        slider = json.loads(self.call("yui_schema", type="Slider", inherited=True)[1])
        properties = {entry["name"]: entry for entry in slider["properties"]}
        self.assertNotIn("from", properties["value"])
        self.assertEqual(properties["visible"]["from"], "Component")
        self.assertTrue(self.call("yui_schema", type="Slidr")[0])

    def test_mcp_describes_drawings_styles_and_expressions(self):
        self.assertEqual(json.loads(self.call("yui_schema")[1])["topics"], ["components", "drawing", "styles", "expressions", "shaders", "scenes"])
        self.assertIn("types", json.loads(self.call("yui_schema", topic="components")[1]))

        drawing = json.loads(self.call("yui_schema", topic="drawing")[1])
        elements = {(entry["type"], entry.get("geometry", [""])[0]): entry for entry in drawing["elements"]}
        self.assertEqual(elements[("rect", "bounds")]["role"], "shape")
        self.assertIn("cornerRadius", elements[("rect", "bounds")]["properties"])
        self.assertIn(("text", "anchor"), elements)
        self.assertIn("rect", elements[("group", "")]["holds"])
        self.assertNotIn("holds", elements[("rect", "bounds")])
        self.assertIn("deviation", elements[("blur", "")]["properties"])
        self.assertIn("blur", elements[("filter", "")]["holds"])
        self.assertIn("fill", drawing["shapePaint"])

        styles = json.loads(self.call("yui_schema", topic="styles")[1])
        self.assertIn("transition", styles["declarations"])
        self.assertIn("hover", styles["pseudoClasses"])
        self.assertTrue({"first-child", "nth-child", "not"} <= set(styles["pseudoClasses"]))
        self.assertIn("accent", styles["paletteRoles"])

        expressions = json.loads(self.call("yui_schema", topic="expressions")[1])
        self.assertTrue(any(entry.startswith("clamp (") for entry in expressions["functions"]))
        self.assertTrue(any(entry.startswith("withAlpha (") for entry in expressions["members"]["color"]))
        self.assertFalse(any(entry.startswith(("operator", "@", "_", ".")) for entry in expressions["functions"]))
        self.assertTrue(expressions["enumerations"])

        # Each topic names the page explaining what it lists
        self.assertTrue(all(topic["docs"].endswith(".md") for topic in (drawing, styles, expressions)))
        self.assertTrue(self.call("yui_schema", topic="colors")[0])
        self.assertTrue(self.call("yui_schema", topic="drawing", type="Slider")[0])

    def test_mcp_tells_how_shaders_and_scenes_are_written(self):
        shaders = json.loads(self.call("yui_schema", topic="shaders")[1])
        scenes = json.loads(self.call("yui_schema", topic="scenes")[1])

        self.assertTrue({"number", "color", "number[]"} <= set(shaders["propertyTypes"]))
        self.assertNotIn("string", shaders["propertyTypes"])
        self.assertEqual(len(shaders["uses"]), 4)
        self.assertIn("vec3 normal", " ".join(shaders["surface"]))
        self.assertEqual([entry["name"] for entry in scenes["types"]], ["Scene3D", "Node3D", "Camera3D", "Light3D", "Mesh3D", "Model3D", "Material3D"])
        self.assertTrue(all(entry["what"] for entry in scenes["types"]))
        self.assertTrue(all(topic["docs"].endswith(".md") and topic["notes"] for topic in (shaders, scenes)))

        # What they give as an example is what the tool accepts
        self.write("fx/name.frag", shaders["fragment"])
        self.write("fx/glow.glsl", shaders["material"])
        self.write("fx.yui", shaders["block"] + '\n\nshader Glow { material: "fx/glow.glsl"; property rim: color = #00ffff; }\n\nComponent { }\n')
        self.assertEqual(self.diagnostics("verify", "fx.yui", code=0), [])

        # They are compiled: the same document with nothing to compile from does not verify
        (self.root / "fx" / "name.frag").unlink()
        (self.root / "fx" / "glow.glsl").unlink()
        self.assertEqual(len(self.diagnostics("verify", "fx.yui", code=1)), 2)

        self.write("models/device.glb", MODEL)
        self.write("scene.yui", scenes["example"])
        self.assertEqual(self.diagnostics("verify", "scene.yui", code=0), [])

    def test_mcp_renders_an_image_in_the_states_asked(self):
        self.write("ui.yui", HOVER)
        failed, text, image = self.call("yui_render", file="ui.yui", size="8x8")
        if failed and "no graphics device" in text:
            self.skipTest("no graphics device to render with")
        self.assertFalse(failed, text)
        self.assertEqual((json.loads(text)["width"], json.loads(text)["height"]), (8, 8))

        (self.root / "out.png").write_bytes(image)
        self.assertNotEqual(self.first_pixel(), (255, 0, 0))

        (self.root / "out.png").write_bytes(self.call("yui_render", file="ui.yui", size="8x8", states=[{"id": "panel", "state": "hover"}])[2])
        self.assertEqual(self.first_pixel(), (255, 0, 0))

        scaled = self.call("yui_render", file="ui.yui", size="8x8", scale=2)[2]
        self.assertEqual(tuple(int.from_bytes(scaled[offset:offset + 4], "big") for offset in (16, 20)), (16, 16))
        self.assertTrue(self.call("yui_render", file="ui.yui", scale=9)[0])

    def test_mcp_plays_the_button_and_the_keys_of_a_pointer_event(self):
        self.write("ui.yui", 'Component {\n'
                             '    width: 200; height: 100;\n'
                             '    Component { id: pad; x: 0; y: 0; width: 100; height: 100;\n'
                             '                onPress: (e) => if (e.right && e.shift) action ("menu", e.x); else if (e.middle) action ("middle", 0);\n'
                             '                onLongPress: (e) => action ("held", e.x);\n'
                             '                onRelease: (e) => action ("released", e.x - e.startX); }\n'
                             '}\n')

        def play(*events):
            failed, text, _ = self.call("yui_inspect", file="ui.yui", events=list(events))
            self.assertFalse(failed, text)
            return [(action["name"], action["arguments"]) for action in json.loads(text)["actions"]]

        # The handlers of the interface read the button pressed and the keys held
        self.assertEqual(play({"id": "pad", "type": "click"}), [("released", [0])])
        self.assertEqual(play({"id": "pad", "type": "click", "at": [20, 30], "button": "right", "modifiers": ["shift"]}), [("menu", [20]), ("released", [0])])
        self.assertEqual(play({"id": "pad", "type": "drag", "by": [40, 0], "button": "middle"})[0], ("middle", [0]))

        # A long press is not waited for
        self.assertEqual(play({"id": "pad", "type": "longPress", "at": [20, 30]}), [("held", [20]), ("released", [0])])

        # A press and its release are two events, with what is between them
        self.assertEqual(play({"id": "pad", "type": "press", "at": [10, 10]}, {"id": "pad", "type": "release", "at": [60, 10]}), [("released", [50])])

        for events in ([{"id": "pad", "type": "click", "button": "fourth"}], [{"id": "pad", "type": "click", "modifiers": ["hyper"]}]):
            self.assertTrue(self.call("yui_inspect", file="ui.yui", events=events)[0], events)

    def test_mcp_plays_pointer_events_and_tells_what_they_did(self):
        self.write("ui.yui", INTERACTIVE)
        self.write("ui.models.json", models_json(node("model", {"power": False, "gain": 0.25})))

        def play(*events):
            failed, text, _ = self.call("yui_inspect", file="ui.yui", events=list(events))
            self.assertFalse(failed, text)
            return json.loads(text)

        # A click goes where a pointer would, and what it changed in the models is told with the value before
        told = play({"id": "power", "type": "click"})
        self.assertEqual(told["changed"], {"model": {"power": [False, True]}})
        self.assertEqual((told["events"][0]["received"]["id"], told["events"][0]["received"]["type"]), ("power", "ToggleButton"))
        self.assertNotIn("warning", told["events"][0])
        self.assertEqual(told["actions"], [])

        told = play({"id": "gain", "type": "drag", "by": [60, 0]})
        self.assertGreater(told["changed"]["model"]["gain"][1], 0.25)
        self.assertEqual(told["changed"]["model"]["gain"][0], 0.25)

        told = play({"id": "gain", "type": "drag", "at": [10, 15], "to": [190, 15]})
        self.assertGreater(told["changed"]["model"]["gain"][1], 0.8)

        self.assertIn("gain", play({"id": "gain", "type": "wheel", "delta": [0, 2]})["changed"]["model"])
        self.assertEqual(play({"id": "gain", "type": "hover"})["changed"], {})

        # The actions the interface calls are told in order, with their arguments, after the events before them
        told = play({"path": "0", "type": "click"}, {"id": "save", "type": "click"}, {"id": "save", "type": "doubleClick"})
        self.assertEqual(told["changed"], {"model": {"power": [False, True]}})
        self.assertEqual([action["name"] for action in told["actions"]], ["save", "save", "save"])
        self.assertEqual(told["actions"][0]["arguments"], [0.25, "now"])
        self.assertEqual(len(told["events"]), 3)

        for events in ("click", [{"id": "nobody", "type": "click"}], [{"id": "gain", "type": "shake"}], [{"id": "gain", "type": "drag"}],
                       [{"type": "click"}], [{"id": "gain", "type": "wheel"}], [{"id": "gain", "type": "click", "at": [1]}]):
            self.assertTrue(self.call("yui_inspect", file="ui.yui", events=events)[0], events)

    def test_mcp_follows_a_repeat_of_components(self):
        self.write("ui.yui", REPEATED)

        # What the document binds to is found through the repeat, each element of a list as a list
        self.assertMissing(json.loads(self.call("yui_check", file="ui.yui")[1]), node("seq", {"wide": False, "steps": [False]}))

        self.write("ui.models.json", models_json(node("seq", {"wide": False, "steps": [False, False, False, False]})))

        def steps(told):
            return told["root"]["children"][1].get("children", [])

        failed, text, _ = self.call("yui_inspect", file="ui.yui")
        self.assertFalse(failed, text)
        self.assertEqual(len(steps(json.loads(text))), 2)

        # An event changing the range has the components made again, and the next event reaches the new ones
        failed, text, _ = self.call("yui_inspect", file="ui.yui", events=[{"id": "wide", "type": "click"}, {"path": "1/3", "type": "click"}])
        self.assertFalse(failed, text)
        told = json.loads(text)

        self.assertEqual(len(steps(told)), 4)
        self.assertEqual(told["changed"], {"seq": {"wide": [False, True], "steps": {"3": [False, True]}}})
        self.assertEqual([(action["name"], action["arguments"]) for action in told["actions"]], [("step", [3])])

    def test_mcp_follows_the_conditions_components_are_made_by(self):
        conditional = ('Column {\n'
                       '    if (ui.advanced) {\n'
                       '        Slider { onPress: (e) => { if (e.right) { } } }\n'
                       '    }\n'
                       '    else { Label { text: "plain"; } }\n'
                       '}\n')
        self.write("ui.yui", conditional)

        # What a condition reads is found lacking as holding, so that what its block reads is found too
        self.assertMissing(json.loads(self.call("yui_check", file="ui.yui")[1]), node("ui", {"advanced": True}))

        def children(advanced):
            self.write("ui.models.json", models_json(node("ui", {"advanced": advanced})))
            failed, text, _ = self.call("yui_inspect", file="ui.yui")
            self.assertFalse(failed, text)
            return [child["type"] for child in json.loads(text)["root"]["children"]]

        self.assertEqual(children(True), ["Slider"])
        self.assertEqual(children(False), ["Label"])

        def labels(marker, inside=0):
            found = self.ask("complete", "ui.yui", "--at", self.place(conditional, marker, inside))
            return {item["label"] for item in found["items"]}

        # In the block of a condition: what the element around it holds
        self.assertTrue({"Slider", "gap", "if", "repeat"} <= labels("if (ui.advanced) {"))

        # In the block of a condition of a handler: what a handler calls
        self.assertTrue({"action", "take", "if"} <= labels("if (e.right) { }", 2))
        self.assertNotIn("Slider", labels("if (e.right) { }", 2))

    def test_a_document_calls_the_functions_it_declares(self):
        functions = ('tokens { property unit: number = 10; }\n\n'
                     'function steps (count): count * unit;\n'
                     'function decibels (level): lerp (-60, 6, level);\n\n'
                     'drawing Bar { rect { bounds: rect (0, 0, steps (3), 4); fill: #ffffff; } }\n\n'
                     'style {\n    .knob { trackWidth: steps (0.4); }\n}\n\n'
                     'Column {\n'
                     '    Slider { id: gain; class: knob; value: params.gain; preferredHeight: 20; }\n'
                     '    Label { id: readout; text: format ("%.0f dB", decibels (gain.value)); preferredHeight: 20; }\n'
                     '    Component { id: bar; drawing: Bar; preferredHeight: 20; }\n'
                     '}\n')
        self.write("ui.yui", functions)

        # What a function names its parameters is no model: the one its argument reads is what lacks
        checked = json.loads(self.call("yui_check", file="ui.yui")[1])
        self.assertMissing(checked, node("params", {"gain": 0}))

        self.write("ui.models.json", models_json(node("params", {"gain": 1})))
        self.assertEqual(self.invoke("lint", "ui.yui").returncode, 0)

        failed, text, _ = self.call("yui_inspect", file="ui.yui", size="200x100")
        self.assertFalse(failed, text)
        readout = json.loads(text)["root"]["children"][1]
        self.assertEqual((readout["id"], readout["text"]), ("readout", "6 dB"))

        # A call giving another number of arguments is told where it is written
        self.write("ui.yui", functions.replace("decibels (gain.value)", "decibels (gain.value, 2)"))
        result = self.invoke("lint", "ui.yui")
        self.assertEqual(result.returncode, 1)
        self.assertIn("'decibels' takes 1 argument, not 2", result.stdout + result.stderr)

        # It is declared among the blocks of a document
        self.assertIn("function", {item["label"] for item in self.ask("complete", "ui.yui", "--at", "99:99")["items"]})

    def test_a_repeat_runs_over_the_records_of_a_list_of_a_model(self):
        self.write("ui.yui", 'Column {\n'
                             '    repeat track in session.tracks {\n'
                             '        Row {\n'
                             '            Label { text: track.name; preferredWidth: 60; }\n'
                             '            Slider { value <=> track.volume; flexGrow: 1; }\n'
                             '            ToggleButton { text: "M"; checked <=> track.muted; }\n'
                             '            repeat clip in track.clips { Label { text: clip.name; } }\n'
                             '        }\n'
                             '    }\n'
                             '    Label { text: format ("%d bpm", session.tempo); }\n'
                             '}\n')

        # What lacks is the list, with one record holding what the document reads of each, down the lists of a record
        checked = json.loads(self.call("yui_check", file="ui.yui")[1])
        clips = node("clips", {}, node("record", {"name": ""}))
        track = node("record", {"name": "", "volume": 0, "muted": False}, clips)
        self.assertMissing(checked, node("session", {"tempo": 0}, node("tracks", {}, track)))

        kick = node("track", {"name": "Kick", "volume": 0.5, "muted": False},
                    node("clips", {}, node("clip", {"name": "Intro"}), node("clip", {"name": "Verse"})))
        snare = node("track", {"name": "Snare", "volume": 0.25, "muted": True}, node("clips"))
        self.write("ui.models.json", models_json(node("session", {"tempo": 120}, node("tracks", {}, kick, snare))))

        self.assertEqual(self.invoke("lint", "ui.yui").returncode, 0)

        failed, text, _ = self.call("yui_inspect", file="ui.yui", size="300x120")
        self.assertFalse(failed, text)
        rows = json.loads(text)["root"]["children"]
        self.assertEqual([child["type"] for child in rows], ["Row", "Row", "Label"])
        self.assertEqual([child.get("text") for child in rows[0]["children"]], ["Kick", None, "M", "Intro", "Verse"])
        self.assertEqual(rows[2]["text"], "120 bpm")

        # The records of the file that lack what the document reads are given it, and stay the ones of the file
        tracks = node("tracks", {}, node("track", {"name": "Kick"}), node("track", {"name": "Snare"}))
        self.write("ui.models.json", models_json(node("session", {"tempo": 120}, tracks)))
        checked = json.loads(self.call("yui_check", file="ui.yui")[1])
        self.assertMissing(checked, node("session", {}, node("tracks", {}, node("record", {"volume": 0, "muted": False}, clips))))

        failed, text, _ = self.call("yui_inspect", file="ui.yui", size="300x120")
        self.assertEqual([child["type"] for child in json.loads(text)["root"]["children"]], ["Row", "Row", "Label"])

    def test_mcp_follows_what_buttons_select_and_handlers_set(self):
        self.write("ui.yui", SELECTED)

        # A property a selection is linked to, or one a handler only writes, is found lacking as one that is read
        self.assertMissing(json.loads(self.call("yui_check", file="ui.yui")[1]), node("keys", {"note": 0, "octave": 0}))

        self.write("ui.models.json", models_json(node("keys", {"note": 0, "octave": 2})))

        def play(*events):
            failed, text, _ = self.call("yui_inspect", file="ui.yui", events=list(events))
            self.assertFalse(failed, text)
            return json.loads(text)

        # A click on a button selects its value, and the handler of the other one writes what it computes
        told = play({"path": "1", "type": "click"}, {"id": "up", "type": "click"})
        self.assertEqual(told["changed"], {"keys": {"note": [0, 2], "octave": [2, 3]}})
        self.assertEqual(told["actions"], [])

        # A second click on the button that is on selects its off value, and another button takes the selection over
        self.assertEqual(play({"path": "1", "type": "click"}, {"path": "1", "type": "click"})["changed"], {})
        self.assertEqual(play({"path": "1", "type": "click"}, {"path": "0", "type": "click"})["changed"], {"keys": {"note": [0, 1]}})

    def test_mcp_checks_and_plays_the_double_clicks_that_edit_a_value(self):
        self.write("ui.yui", EDITED)

        # A property an edit names is found lacking as one that is read, and the handler is one of any component
        checked = json.loads(self.call("yui_check", file="ui.yui")[1])
        self.assertMissing(checked, node("keys", {"level": 0, "octave": 0}))

        self.write("ui.models.json", models_json(node("keys", {"level": 0.25, "octave": 2})))
        self.assertNotIn("missingModels", json.loads(self.call("yui_check", file="ui.yui")[1]))

        def play(*events):
            failed, text, _ = self.call("yui_inspect", file="ui.yui", events=list(events))
            self.assertFalse(failed, text)
            return json.loads(text)

        # The editor opens over the label and a press elsewhere closes it: nothing was typed, so nothing is written
        told = play({"id": "readout", "type": "doubleClick"}, {"id": "dial", "type": "click"})
        self.assertEqual(told["changed"], {})

        # With no handler the double click is the one of the slider, which goes back to its default value
        self.assertEqual(play({"id": "dial", "type": "doubleClick"})["changed"], {"keys": {"level": [0.25, 0.5]}})

    def test_mcp_warns_when_an_event_does_not_reach_its_component(self):
        self.write("ui.yui", COVERED)

        failed, text, _ = self.call("yui_inspect", file="ui.yui", events=[{"id": "under", "type": "click"}, {"id": "off", "type": "click"}])
        self.assertFalse(failed, text)
        told = json.loads(text)

        self.assertEqual(told["events"][0]["received"]["id"], "off")
        self.assertIn("off", told["events"][0]["warning"])
        self.assertIn("disabled", told["events"][1]["warning"])

        # A button that is covered or disabled is not clicked
        self.assertEqual(told["actions"], [])

    def test_mcp_renders_what_the_pointer_left(self):
        self.write("ui.yui", HOVER)
        self.draw(file="ui.yui", size="8x8", events=[{"id": "panel", "type": "hover"}])
        self.assertEqual(self.first_pixel(), (255, 0, 0))

    def test_mcp_renders_a_scene_once_it_has_settled(self):
        self.write("scene.yui", SCENE.replace("GEOMETRY", QUAD))

        told, _ = self.draw(file="scene.yui", size="64x64", region=[0, 0, 8, 8])
        corner = self.first_pixel()
        self.assertEqual(told["problems"], [])

        self.draw(file="scene.yui", size="64x64", region=[28, 28, 8, 8])
        self.assertGreater(self.first_pixel()[0], corner[0])

    def draw(self, **arguments):
        """Calls yui_render: returns what it tells and its image, skipping where nothing can draw."""
        failed, text, image = self.call("yui_render", **arguments)
        if failed and "no graphics device" in text:
            self.skipTest("no graphics device to render with")
        self.assertFalse(failed, text)
        (self.root / "out.png").write_bytes(image)
        return json.loads(text), image

    def test_mcp_renders_a_region_or_an_element(self):
        self.write("ui.yui", HALVES.replace("TONE", "#0000ff"))

        told, _ = self.draw(file="ui.yui", region=[20, 0, 20, 20])
        self.assertEqual((told["width"], told["height"], told["region"]), (20, 20, [20, 0, 20, 20]))
        self.assertEqual(self.first_pixel(), (0, 0, 255))

        told, _ = self.draw(file="ui.yui", element="left", margin=0)
        self.assertEqual((told["width"], told["height"], told["region"]), (20, 20, [0, 0, 20, 20]))
        self.assertEqual(self.first_pixel(), (255, 0, 0))

        # The margin around an element stops at the edges of the interface, and a path names one as an id does
        self.assertEqual(self.draw(file="ui.yui", element="1")[0]["region"], [12, 0, 28, 20])

        told, _ = self.draw(file="ui.yui", region=[30, 5, 100, 100], scale=8)
        self.assertEqual((told["width"], told["height"], told["region"]), (80, 120, [30, 5, 10, 15]))

        self.assertTrue(self.call("yui_render", file="ui.yui", scale=8)[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", region=[40, 0, 10, 10])[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", region=[0, 0, 10])[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", region=[0, 0, 10, 10], element="left")[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", element="nobody")[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", size="4096x10", scale=2)[0])

    def test_mcp_renders_a_grid_of_coordinates(self):
        self.write("ui.yui", HALVES.replace("TONE", "#0000ff"))

        _, plain = self.draw(file="ui.yui", scale=4)
        told, ruled = self.draw(file="ui.yui", scale=4, grid=10)
        self.assertEqual((told["width"], told["height"], told["grid"]), (160, 80, 10))
        self.assertNotEqual(plain, ruled)

        self.assertTrue(self.call("yui_render", file="ui.yui", grid=1)[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", grid=-10)[0])

    def test_mcp_saves_the_image_where_asked(self):
        self.write("ui.yui", HALVES.replace("TONE", "#0000ff"))

        told, image = self.draw(file="ui.yui", output="shots/first.png")
        self.assertEqual(told["output"], str(self.root / "shots" / "first.png"))
        self.assertEqual((self.root / "shots" / "first.png").read_bytes(), image)

        self.assertTrue(self.call("yui_render", file="ui.yui", output="../outside.png")[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", output="shots/first.jpg")[0])
        self.assertFalse((self.root / "shots" / "first.jpg").exists())

    def test_mcp_compares_a_render_with_a_reference(self):
        self.write("ui.yui", HALVES.replace("TONE", "#0000ff"))
        self.write("other.yui", HALVES.replace("TONE", "#00ff00"))
        self.draw(file="ui.yui", output="reference.png")

        # Three panels, one above the other for an interface wider than tall
        told, _ = self.draw(file="ui.yui", reference="reference.png")
        compared = told["comparison"]
        self.assertEqual((told["width"], told["height"]), (40, 76))
        self.assertEqual((compared["similarity"], compared["differentPixels"], compared["worst"]), (1, 0, []))
        self.assertEqual((compared["reference"], compared["resized"], compared["panel"]), ([40, 20], False, [40, 20]))
        self.assertEqual((compared["panels"], compared["arrangement"]), (["reference", "render", "difference"], "column"))

        # What differs is told by how much and where, as regions to draw next
        compared = self.draw(file="other.yui", reference="reference.png")[0]["comparison"]
        self.assertEqual(compared["differentPixels"], 0.5)
        self.assertLess(compared["similarity"], 0.9)
        self.assertTrue(compared["worst"])
        self.assertTrue(all(cell["region"][0] >= 20 and cell["error"] > 0 for cell in compared["worst"]))

        # A region is compared with the same region of the reference
        compared = self.draw(file="other.yui", reference="reference.png", region=[0, 0, 20, 20])[0]["comparison"]
        self.assertEqual((compared["similarity"], compared["arrangement"]), (1, "row"))

        # A reference of another size is brought to the size of the render
        self.draw(file="ui.yui", scale=2, output="double.png")
        compared = self.draw(file="ui.yui", reference="double.png")[0]["comparison"]
        self.assertEqual((compared["reference"], compared["resized"]), ([80, 40], True))
        self.assertGreater(compared["similarity"], 0.95)

        # An interface with no size of its own takes the one of the reference
        self.write("bare.yui", "Component { }\n")
        self.assertEqual(self.draw(file="bare.yui", reference="reference.png")[0]["comparison"]["panel"], [40, 20])

        self.write("notes.png", "not an image")
        self.assertTrue(self.call("yui_render", file="ui.yui", reference="missing.png")[0])
        self.assertTrue(self.call("yui_render", file="ui.yui", reference="notes.png")[0])

    def test_mcp_reads_and_writes_images_inside_its_folder_only(self):
        self.write("ui.yui", HALVES.replace("TONE", "#0000ff"))
        self.draw(file="ui.yui", output="reference.png")

        elsewhere = tempfile.TemporaryDirectory()
        self.addCleanup(elsewhere.cleanup)
        outside = Path(elsewhere.name).resolve()
        (outside / "reference.png").write_bytes((self.root / "reference.png").read_bytes())
        (self.root / "link").symlink_to(outside, target_is_directory=True)

        for reference in (str(outside / "reference.png"), "link/reference.png"):
            failed, text, _ = self.call("yui_render", file="ui.yui", reference=reference)
            self.assertTrue(failed and "'reference'" in text, text)

        # A link is not followed out of the folder
        failed, text, _ = self.call("yui_render", file="ui.yui", output="link/shot.png")
        self.assertTrue(failed and "'output'" in text, text)
        self.assertFalse((outside / "shot.png").exists())

    def test_mcp_reads_documents_and_models_inside_its_folder_only(self):
        document = "Slider { id: gain; value <=> model.gain; }\n"
        models = models_json(node("model", {"gain": 0.5}))
        self.write("ui.yui", document)
        self.write("models.json", models)

        # A path is relative to the folder or absolute, as long as it leads inside it
        for file, given in (("ui.yui", "models.json"), (str(self.root / "ui.yui"), str(self.root / "models.json"))):
            failed, text, _ = self.call("yui_check", file=file, models=given)
            self.assertFalse(failed, text)
            self.assertEqual(json.loads(text)["errors"], 0)

        elsewhere = tempfile.TemporaryDirectory()
        self.addCleanup(elsewhere.cleanup)
        outside = Path(elsewhere.name).resolve()
        (outside / "ui.yui").write_text(document)
        (outside / "models.json").write_text(models)
        (self.root / "link").symlink_to(outside, target_is_directory=True)

        for file in (str(outside / "ui.yui"), "link/ui.yui"):
            for tool in ("yui_check", "yui_inspect"):
                failed, text, _ = self.call(tool, file=file)
                self.assertTrue(failed and "'file'" in text and "can't read" not in text, text)

        for given in (str(outside / "models.json"), "link/models.json"):
            failed, text, _ = self.call("yui_check", file="ui.yui", models=given)
            self.assertTrue(failed and "'models'" in text and "can't read" not in text, text)

        # Nor are the models next to a file read through a link
        (self.root / "ui.models.json").symlink_to(outside / "models.json")
        failed, text, _ = self.call("yui_check", file="ui.yui")
        self.assertTrue(failed and "'models'" in text, text)

    def test_mcp_refuses_what_is_not_a_number(self):
        self.write("ui.yui", HALVES.replace("TONE", "#0000ff"))

        for name, value in (("scale", "nan"), ("grid", "nan"), ("region", ["nan", 0, 10, 10])):
            failed, text, _ = self.call("yui_render", file="ui.yui", **{name: value})
            self.assertTrue(failed and f"'{name}'" in text, text)


if __name__ == "__main__":
    unittest.main()

// Tests of the page of the preview, run by `npm test` with Node: the script written in it is one a page can
// compile, and it is given the values the page is set up with.

import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as os from "node:os";
import { once } from "node:events";
import * as path from "node:path";
import { test } from "node:test";
import { setImmediate } from "node:timers/promises";
import * as vm from "node:vm";
import * as vscode from "vscode";
import { setUnsavedTexts } from "../src/documentFiles";
import { YuiPreview } from "../src/preview";
import { keepPreview, previewPage } from "../src/previewPage";
import { events, Uri, window } from "./vscode";

const nonce = "0123456789abcdef0123456789abcdef";

// Where the page finds the tool, as the addresses a panel gives its files
const tool = {
    script: "https://file+.vscode-resource.vscode-cdn.net/extension/tool/yup_yui_tool.js",
    folder: "https://file+.vscode-resource.vscode-cdn.net/extension/tool/",
    source: "https://*.vscode-cdn.net"
};

// The script of a page: what is written in its one script element, which ends where a browser ends it
function scriptOf (page: string): string {
    const scripts = Array.from (page.matchAll (/<script nonce="([^"]*)">\n([\s\S]*?)<\/script>/g));

    assert.equal (scripts.length, 1);
    assert.equal (scripts[0][1], nonce);
    return scripts[0][2];
}

// What the script is given: the object written before it, on its first line
function settingsOf (page: string): unknown {
    return JSON.parse (/^const settings = (.*);\n/.exec (scriptOf (page))?.[1] ?? "null");
}

test ("a failed outline or unfinished edit keeps only the same document's preview", () => {
    assert.equal (keepPreview ("a", undefined, { parseFailed: true }), false);
    assert.equal (keepPreview ("a", "a", { parseFailed: true }), true);
    assert.equal (keepPreview ("b", "a", { parseFailed: true }), false);
    assert.equal (keepPreview ("a", "a", { parseFailed: false }), false);
    assert.equal (keepPreview ("a", "a", undefined), true);
    assert.equal (keepPreview ("b", "a", undefined), false);
    assert.equal (keepPreview ("a", undefined, undefined), false);
    assert.equal (keepPreview ("a", "a", { targets: [] }), false);
});

test ("a save shows the snapshot that was outlined despite a watcher event, and ignores late answers", async t => {
    const document = window.activeTextEditor.document;
    document.uri = Uri.file (path.resolve ("preview.yui"));
    let text = "component Original {}";
    document.getText = () => text;
    const messages: Array<{ type: string; target?: string; files?: Array<{ path: string; data: Uint8Array }> }> = [];
    events.on ("post", message => messages.push (message));

    const preview = new YuiPreview ({
        log: () => {},
        modelsPath: () => undefined,
        previewOutline: (_, collected) => new Promise (resolve => {
            const main = collected.files.find (file => file.path === collected.main);
            assert.ok (main);
            events.emit ("outline", Buffer.from (main.data).toString (), resolve);
        })
    }, "tool.js", vscode.Uri.file ("icon.png"));
    t.after (() => {
        preview.dispose ();
        events.removeAllListeners ();
    });

    await preview.open ();
    const initial = once (events, "outline");
    events.emit ("receive", { type: "ready" });
    const [, finishInitial] = await initial;

    text = "component Saved {}";
    const saved = once (events, "outline");
    events.emit ("save", document);
    const [source, finishSave] = await saved;
    assert.equal (source, text);
    preview.fileChanged (document.uri.fsPath);
    finishSave ({ targets: [{ id: "component:Saved", component: "Saved" }] });
    await setImmediate ();
    finishInitial ({ targets: [] });
    await setImmediate ();

    assert.deepEqual (messages.map (message => message.type), ["state", "show"]);
    assert.equal (messages[0].target, "component:Saved");
    assert.ok (messages[1].files?.some (file => Buffer.from (file.data).toString () === text));

    const failed = once (events, "outline");
    const refresh = preview.open ();
    const [, finishFailed] = await failed;
    finishFailed (undefined);
    await refresh;
    assert.equal (messages.length, 2);

    text = "";
    const empty = once (events, "outline");
    const clear = preview.open ();
    const [, finishEmpty] = await empty;
    finishEmpty ({ targets: [], parseFailed: false });
    await clear;
    assert.deepEqual (messages.slice (2).map (message => message.type), ["state", "note"]);
});

test ("closing the YUI source invalidates model saves from its preview", async t => {
    const document = window.activeTextEditor.document;
    const models = path.resolve ("preview.models.json");
    setUnsavedTexts (file => file === models ? '{"type":"models"}' : undefined);
    const writes: unknown[] = [];
    const errors: string[] = [];
    events.on ("write", uri => writes.push (uri));
    events.on ("errorMessage", message => errors.push (message));
    const preview = new YuiPreview ({
        log: () => {},
        modelsPath: () => models,
        previewOutline: async () => ({ targets: [{ id: "root" }] })
    }, "tool.js", vscode.Uri.file ("icon.png"));
    t.after (() => {
        preview.dispose ();
        events.removeAllListeners ();
        setUnsavedTexts (() => undefined);
    });

    await preview.open ();
    const shown = once (events, "shown", { signal: AbortSignal.timeout (5000) });
    events.on ("post", message => {
        if (message.type === "show")
            events.emit ("shown", message);
    });
    events.emit ("receive", { type: "ready" });
    const [{ sequence }] = await shown;
    events.emit ("close", document);
    events.emit ("receive", { type: "saveModels", sequence, text: '{"type":"models"}' });
    await setImmediate ();
    assert.equal (writes.length, 0);
    assert.match (errors[0], /Cannot save models/);

    const reopened = once (events, "shown", { signal: AbortSignal.timeout (5000) });
    await preview.open ();
    const [current] = await reopened;
    events.emit ("receive", { type: "saveModels", sequence: current.sequence, text: '{"type":"models"}' });
    await setImmediate ();
    assert.equal (writes.length, 1);
    assert.equal (errors.length, 1);
});

test ("the script written in the page is one a page can compile", () => {
    for (const page of [previewPage (nonce, tool), previewPage (nonce, undefined)]) {
        const script = scriptOf (page);

        // Compiled and not run: it only runs in a page, where it finds the editor and the tool
        new vm.Script (script, { filename: "preview.page.js" });

        assert.match (script, /acquireVsCodeApi \(\)/);
        assert.match (script, /vscode[.]postMessage \(\{ type: "ready" \}\);\n\}\) \(\);\s*$/);
    }
});

test ("the script is given the values the page is set up with, before it runs", () => {
    // The largest size, how far 'fit' enlarges and the padding of the content, which the script takes on both sides
    const sizes = { maximumSize: 8192, maximumFit: 8, contentPadding: 12 };

    assert.deepEqual (settingsOf (previewPage (nonce, tool)), { module: { script: tool.script, folder: tool.folder }, nonce, ...sizes });

    // An extension packaged without the tool has none to tell
    assert.deepEqual (settingsOf (previewPage (nonce, undefined)), { module: null, nonce, ...sizes });
});

test ("the panel resets from the mounted file and saves only the tool's serialized tree", () => {
    class Element {
        style = {};
        dataset = {};
        classList = { toggle () {}, add () {} };
        listeners: Record<string, (event?: unknown) => void> = {};
        value = "";
        max = "";
        textContent = "";
        readOnly = false;
        addEventListener (name: string, listener: () => void) { this.listeners[name] = listener; }
        getContext () { return {}; }
        setAttribute () {}
        append () {}
        replaceChildren () {}
    }

    for (const format of ["json", "yaml"]) {
        const elements: Record<string, Element> = {};
        const inputs: Element[] = [];
        const messages: Array<{ type: string; text: string; sequence: number }> = [];
        const page = new Element ();
        let cutoff = 1;
        let serialized = "";
        const models = `0/main.models.${format}`;
        const document = {
            getElementById: (id: string) => elements[id] ??= new Element (),
            body: { appendChild: (script: Element) => script.listeners.load () },
            createElement (kind: string) {
                const node = new Element ();
                if (kind === "input" || kind === "textarea")
                    inputs.push (node);
                return node;
            }
        };
        const createYuiTool = async (options: { yuiPreviewReady (): void; yuiPreviewShown (report: unknown): void }) => {
            Object.assign (options, {
                _yuiPreviewSetCaret () {}, _yuiPreviewSetGuides () {}, _yuiPreviewSetStats () {}, _yuiPreviewSetView () {},
                ccall (name: string, _: unknown, types: string[], args: string[]) {
                    if (name === "yuiPreviewShow") {
                        assert.equal (args[5], models);
                        options.yuiPreviewShown ({ hasInterface: true, problems: [], models: { params: { cutoff, samples: [], clips: [] } }, modelLists: { params: ["clips"] } });
                    }
                    if (name === "yuiToolMissingFiles") return "[]";
                    if (name === "yuiPreviewModelsMetadata") return '{"$ranges":{"params":{"cutoff":[0,9]}}}';
                    if (name === "yuiPreviewSetModelValue") return cutoff = Number (args[2]);
                    if (name === "yuiPreviewResetModels") cutoff = 1;
                    if (name === "yuiPreviewModelsText") return serialized;
                }
            });
            options.yuiPreviewReady ();
        };

        new vm.Script (scriptOf (previewPage (nonce, tool))).runInNewContext ({
            document, window: page, createYuiTool, structuredClone, clearInterval,
            ResizeObserver: class { observe () {} },
            acquireVsCodeApi: () => ({ getState () {}, setState () {}, postMessage: (message: typeof messages[number]) => messages.push (message) })
        });
        page.listeners.message ({ data: { type: "show", sequence: 7, main: "0/main.yui", models, zoom: "fit", files: [] } });
        assert.equal (inputs[0].max, "9");
        assert.equal (inputs[2].readOnly, false);
        assert.equal (inputs[3].readOnly, true);
        inputs[0].value = "3";
        inputs[0].listeners.input ();
        assert.equal (cutoff, 3);
        elements.modelsReset.listeners.click ();
        assert.equal (inputs[1].value, "1");

        elements.modelsSave.listeners.click ();
        assert.equal (messages.some (message => message.type === "saveModels"), false);
        assert.match (elements.problems.textContent, /could not save models/);
        serialized = format === "json" ? '{"type":"models","children":[{"type":"params","children":[{"type":"clips"}]}]}\n'
                                       : "type: models\nchildren:\n  - type: params\n    children:\n      - type: clips\n";
        elements.modelsSave.listeners.click ();
        assert.equal (messages.at (-1)?.text, serialized);
        assert.equal (messages.at (-1)?.sequence, 7);
    }
});

for (const format of ["json", "yaml"]) {
    test (`the preview follows edits, external changes and discarded edits to a ${format} models file`, async t => {
        const folder = fs.mkdtempSync (path.join (os.tmpdir (), "yui-preview-"));
        const file = path.join (folder, "main.models." + format);
        const document = { ...window.activeTextEditor.document, uri: Uri.file (path.join (folder, "main.yui")), getText: () => "Component {}" };
        const models = { languageId: format, uri: Uri.file (file) };
        let dirty: string | undefined;
        setUnsavedTexts (name => name === file ? dirty : undefined);
        const preview = new YuiPreview ({
            log: () => {},
            modelsPath: () => undefined,
            previewOutline: async () => ({ targets: [{ id: "root" }] })
        }, "tool.js", vscode.Uri.file ("icon.png"));
        t.after (() => {
            preview.dispose ();
            events.removeAllListeners ();
            setUnsavedTexts (() => undefined);
            fs.rmSync (folder, { recursive: true, force: true });
        });

        const shown = async (trigger: () => void, expected: string) => {
            const next = once (events, "shown", { signal: AbortSignal.timeout (5000) });
            trigger ();
            const [message] = await next;
            const model = message.files.find ((entry: { path: string }) => entry.path === message.models);
            assert.equal (Buffer.from (model.data).toString (), expected);
        };
        events.on ("post", message => {
            if (message.type === "show")
                events.emit ("shown", message);
        });

        const original = format === "json" ? '{"type":"models"}' : "type: models";
        fs.writeFileSync (file, original);
        await preview.open ();
        events.emit ("editor", { document });
        await shown (() => events.emit ("receive", { type: "ready" }), original);
        fs.writeFileSync (file, original + "\n");
        await shown (() => preview.fileChanged (file), original + "\n");
        dirty = original + "\n\n";
        await shown (() => events.emit ("change", { document: models, contentChanges: [{}] }), dirty);
        dirty = undefined;
        await shown (() => events.emit ("close", models), original + "\n");
    });
}

// Tests of the page of the preview, run by `npm test` with Node: the script written in it is one a page can
// compile, and it is given the values the page is set up with.

import assert from "node:assert/strict";
import { once } from "node:events";
import * as path from "node:path";
import { test } from "node:test";
import { setImmediate } from "node:timers/promises";
import * as vm from "node:vm";
import * as vscode from "vscode";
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

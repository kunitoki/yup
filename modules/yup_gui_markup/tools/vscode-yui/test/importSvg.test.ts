/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

import assert from "node:assert/strict";
import * as path from "node:path";
import { test } from "node:test";
import { setUnsavedTexts } from "../src/documentFiles";
import { importSvg } from "../src/importSvg";
import { YuiToolFile } from "../src/tool";
import { EndOfLine, env, FileSystemError, Uri, window, workspace, WorkspaceEdit } from "./vscode";

const svg = "<svg><g><g/></g></svg>";
const image = { name: "image1.png", data: "AP+A" };
const groups = [
    { key: "2", label: "Power", name: "PanelPower" },
    { key: "2/0", label: "Power / Power", name: "PanelPower2" }
];

function setup (existing = "// unsaved\r\nComponent {}") {
    const state = {
        groups, names: ["Panel"], selections: [] as string[], commands: [] as string[][],
        images: [] as typeof image[], storage: 0, imagePrompts: 0, occupied: new Set<string> (),
        applied: [] as WorkspaceEdit[], lintFiles: [] as YuiToolFile[], cancelSave: false, folderTaken: false,
        clipboard: svg, reads: 0, insert: true, properties: false, cancel: false, stale: false,
        errors: [] as string[], log: [] as string[], details: false, warning: "",
        checked: [] as string[], edits: [] as string[], saved: [] as string[], invalid: false, failed: false
    };
    const editor = window.activeTextEditor;
    const document = Object.assign (editor.document, {
        uri: Uri.file (path.resolve ("main.yui")), getText: () => existing, version: 1, eol: EndOfLine.CRLF,
        positionAt: (offset: number) => offset
    });
    env.clipboard.readText = async () => {
        ++state.reads;
        return state.clipboard;
    };
    Object.assign (window, {
        showOpenDialog: () => [Uri.file (path.resolve ("panel.svg"))],
        showSaveDialog: () => state.cancelSave ? undefined : Uri.file (path.resolve ("out/new.yui")),
        showTextDocument: () => {},
        showInputBox: () => state.names.shift (),
        showQuickPick: (items: { label: string; description: string; insert?: boolean; properties?: boolean; extract?: boolean }[], options: { canPickMany?: boolean }) => {
            if ("extract" in items[0]) {
                ++state.imagePrompts;
                return items[state.storage];
            }
            if (! options.canPickMany)
                return items.find (item => item.insert === state.insert && item.properties === state.properties);

            state.selections = items.map (item => `${item.label}: ${item.description}`);
            return state.cancel ? undefined : items;
        },
        showErrorMessage: (message: string) => { state.errors.push (message); },
        showWarningMessage: (_message: string, action: string) => action
    });
    Object.assign (workspace, {
        fs: {
            readFile: () => Buffer.from (svg),
            stat: (uri: { fsPath: string }) => {
                if (! state.occupied.has (uri.fsPath))
                    throw new FileSystemError ("FileNotFound");
                return {};
            }
        },
        applyEdit: (edit: WorkspaceEdit) => {
            state.applied.push (edit);
            for (const { file, contents } of edit.created)
                if (file.endsWith (".yui"))
                    state.saved.push (Buffer.from (contents).toString ());
            for (const { offset, text } of edit.inserted)
                state.edits.push (existing.slice (0, offset) + text + existing.slice (offset));
            return true;
        },
        openTextDocument: () => document
    });
    const session = {
        hasTool: () => true,
        modelsPath: () => undefined,
        run: async (args: string[], files: YuiToolFile[]) => {
            state.commands.push (args);
            const result = { code: 0, stdout: "", stderr: "", missing: [] };
            if (args[0] === "lint") {
                state.lintFiles = files;
                const main = files.find (file => file.path === args.at (-1));
                assert.ok (main);
                state.checked.push (Buffer.from (main.data).toString ());
                if (state.stale)
                    ++document.version;
                if (state.folderTaken)
                    state.occupied.add (path.resolve ("Panel_assets"));
                const collision = files.some (file => Buffer.from (file.data).toString ().includes ("component PanelPower"))
                    && state.checked.at (-1)?.includes ("drawing Panel");
                const message = state.invalid ? "Syntax error" : collision ? "component PanelPower: the type is already declared" : "";
                const diagnostics = message ? [{ severity: "error", message }] : [];
                return { ...result, code: message ? 1 : 0, stdout: JSON.stringify ({ diagnostics }) };
            }
            assert.equal (files[0].path, args[1]);
            assert.equal (Buffer.from (files[0].data).toString (), svg);
            if (args.includes ("--inspect-svg"))
                return { ...result, stdout: JSON.stringify ({ groups: state.groups, images: state.images }) };
            if (state.failed)
                return { ...result, code: 1, stderr: "invalid selection" };
            const source = args.includes ("--image-folder") ? ` source: "${args.at (-1)}/image1.png";` : "";
            return { ...result, stdout: `drawing ${args[3]} {${source}\n}`, stderr: state.warning };
        }
    };
    const output = { appendLine: (line: string) => state.log.push (line), show: () => { state.details = true; } };
    return Object.assign (state, { run: (source: "file" | "clipboard") => importSvg (session, output, source) });
}

test ("file and paste use the same group keys, options and single edit on unsaved text", async () => {
    for (const source of ["file", "clipboard"] as const) {
        const state = setup ();
        state.properties = true;
        state.warning = "Font substituted";
        await state.run (source);
        assert.deepEqual (state.errors, []);
        assert.equal (state.imagePrompts, 0);
        assert.equal (state.reads, source === "file" ? 0 : 1);
        assert.deepEqual (state.selections, ["Power: PanelPower", "Power / Power: PanelPower2"]);
        assert.deepEqual (state.commands[1].slice (2), ["--name", "Panel", "--component-group", "2", "--component-group", "2/0", "--color-properties"]);
        assert.deepEqual (state.checked, ["// unsaved\r\nComponent {}\r\n\r\ndrawing Panel {\r\n}\r\n"]);
        assert.deepEqual (state.edits, state.checked);
        assert.deepEqual (state.log, [state.warning]);
        assert.ok (state.details);
    }
});

test ("flat SVG skips the picker and saves only the drawing by default", async () => {
    const state = setup ();
    state.groups = [];
    state.insert = false;
    state.cancel = true;
    await state.run ("file");
    assert.deepEqual (state.commands[1].slice (2), ["--name", "Panel"]);
    assert.deepEqual (state.saved, ["drawing Panel {\n}\n"]);
    assert.deepEqual (state.edits, []);
});

test ("extract defaults to a fresh folder beside the destination in the same edit", async () => {
    for (const insert of [false, true]) {
        const state = setup ();
        state.insert = insert;
        state.images = [image, { name: "image2.jpg", data: "/w==" }];
        const parent = path.resolve (insert ? "." : "out");
        state.occupied.add (path.join (parent, "Panel_assets"));
        await state.run (insert ? "clipboard" : "file");
        assert.deepEqual (state.errors, []);
        assert.equal (state.imagePrompts, 1);
        assert.deepEqual (state.commands[1].slice (-2), ["--image-folder", "Panel_assets2"]);
        assert.equal (state.applied.length, 1);
        const [edit] = state.applied;
        assert.ok (edit.created.every (entry => entry.overwrite === false));
        assert.deepEqual (edit.created.slice (0, 2).map (entry => [entry.file, [...entry.contents]]), [
            [path.join (parent, "Panel_assets2", "image1.png"), [0, 255, 128]],
            [path.join (parent, "Panel_assets2", "image2.jpg"), [255]]
        ]);
        if (insert) {
            assert.deepEqual (state.edits, state.checked);
            assert.equal (edit.inserted.length, 1);
            const pending = state.lintFiles.find (file => file.path.endsWith ("/Panel_assets2/image1.png"));
            assert.deepEqual (pending?.data, Buffer.from ([0, 255, 128]));
        }
        else
            assert.match (state.saved[0], /Panel_assets2\/image1\.png/);
    }
});

test ("embedding converts without an image folder or extra files", async () => {
    const state = setup ();
    state.images = [image];
    state.storage = 1;
    await state.run ("file");
    assert.equal (state.imagePrompts, 1);
    assert.ok (! state.commands[1].includes ("--image-folder"));
    assert.deepEqual (state.applied[0].created, []);
    assert.equal (state.edits.length, 1);
});

test ("bad image names, duplicates and invalid base64 stop before conversion", async () => {
    for (const images of [[{ ...image, name: "../image1.png" }], [image, image], [{ ...image, data: "bad!" }]]) {
        const state = setup ();
        state.images = images;
        await state.run ("file");
        assert.equal (state.errors.length, 1);
        assert.equal (state.commands.length, 1);
        assert.deepEqual (state.applied, []);
    }
});

test ("cancelled storage or save and existing targets leave images untouched", async () => {
    for (const change of [{ storage: -1 }, { cancelSave: true }, { occupied: new Set ([path.resolve ("out/new.yui")]) }]) {
        const state = setup ();
        Object.assign (state, change, { insert: false, images: [image] });
        await state.run ("clipboard");
        assert.deepEqual (state.applied, []);
        assert.equal (state.errors.length, "occupied" in change ? 1 : 0);
    }
});

test ("a name already declared through an unsaved import requires a new prefix and another check", async t => {
    setUnsavedTexts (file => file === path.resolve ("controls.yui") ? "component PanelPower : Component {}" : undefined);
    t.after (() => setUnsavedTexts (() => undefined));
    const state = setup ('import "controls.yui";');
    state.images = [image];
    state.names.push ("Other");
    await state.run ("clipboard");
    assert.equal (state.checked.length, 2);
    assert.match (state.checked[1], /drawing Other/);
    assert.deepEqual (state.applied.map (edit => edit.created[0].file), [path.resolve ("Other_assets/image1.png")]);
    assert.deepEqual (state.edits, [state.checked[1]]);
});

test ("empty clipboard, cancellation, failed conversion, validation or a concurrent change never write", async () => {
    for (const change of [{ clipboard: "" }, { cancel: true }, { failed: true }, { invalid: true }, { stale: true }, { folderTaken: true }]) {
        const state = setup ();
        Object.assign (state, change, { images: [image] });
        await state.run ("clipboard");
        assert.deepEqual (state.applied, []);
        assert.equal (state.errors.length, "cancel" in change ? 0 : 1);
    }
});

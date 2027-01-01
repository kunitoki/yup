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

import { EventEmitter } from "node:events";
import * as path from "node:path";

// The editor events and webview used by the preview in Node tests.
export const events = new EventEmitter ();
const file = (fsPath: string) => ({ fsPath, scheme: "file", toString: () => fsPath });
export const Uri = { file, joinPath: (base: { fsPath: string }, ...parts: string[]) => file (path.join (base.fsPath, ...parts)) };
export const env = { clipboard: { readText: async () => "" } };
export const EndOfLine = { LF: 1, CRLF: 2 };

export class FileSystemError extends Error {
    constructor (readonly code: string) { super (code); }
}

export class WorkspaceEdit {
    created: { file: string; contents: Uint8Array; overwrite?: boolean }[] = [];
    inserted: { file: string; offset: number; text: string }[] = [];

    createFile (uri: { fsPath: string }, options: { contents: Uint8Array; overwrite?: boolean }): void {
        this.created.push ({ file: uri.fsPath, ...options });
    }

    insert (uri: { fsPath: string }, offset: number, text: string): void {
        this.inserted.push ({ file: uri.fsPath, offset, text });
    }
}
export const ViewColumn = { Beside: 2 };
export const ColorThemeKind = { Light: 1, HighContrastLight: 4 };

function listen (name: string) {
    return (callback: (...args: unknown[]) => void) => {
        events.on (name, callback);
        return { dispose: () => events.off (name, callback) };
    };
}

export const workspace = {
    textDocuments: [],
    fs: { writeFile: async (uri: unknown, data: Uint8Array) => { events.emit ("write", uri, data); } },
    getConfiguration: () => ({ get: () => undefined }),
    onDidSaveTextDocument: listen ("save"),
    onDidChangeTextDocument: listen ("change"),
    onDidCloseTextDocument: listen ("close"),
    onDidChangeConfiguration: listen ("configuration")
};

export const window = {
    showErrorMessage: (message: string) => events.emit ("errorMessage", message),
    activeTextEditor: { document: { languageId: "yui", uri: Uri.file ("preview.yui"), getText: () => "" } },
    activeColorTheme: { kind: ColorThemeKind.Light },
    visibleTextEditors: [],
    onDidChangeActiveTextEditor: listen ("editor"),
    onDidChangeTextEditorSelection: listen ("selection"),
    onDidChangeActiveColorTheme: listen ("theme"),
    createWebviewPanel: () => ({
        onDidDispose: listen ("dispose"),
        reveal: () => {},
        dispose: () => events.emit ("dispose"),
        webview: {
            asWebviewUri: (uri: unknown) => uri,
            onDidReceiveMessage: listen ("receive"),
            postMessage: (message: unknown) => events.emit ("post", message)
        }
    })
};

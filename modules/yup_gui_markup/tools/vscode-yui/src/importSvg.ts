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

import * as path from "path";
import * as vscode from "vscode";
import { lintDocument, toolPathOf } from "./documentFiles";
import { errorMessage, YuiToolFile, YuiToolResult } from "./tool";

interface ImportSession {
    hasTool (): boolean;
    run (args: string[], files: YuiToolFile[]): Promise<YuiToolResult | undefined>;
    modelsPath (document: vscode.TextDocument): string | undefined;
}

function defaultDrawingName (file: string): string {
    const parts = path.basename (file, path.extname (file)).split (/[^A-Za-z0-9]+/);
    const name = parts.map (part => part.charAt (0).toUpperCase () + part.substring (1)).join ("");
    return /^[A-Za-z]/.test (name) ? name : `Drawing${name}`;
}

function drawingName (value: string, conflict?: string) {
    return vscode.window.showInputBox ({
        prompt: conflict === undefined ? "Drawing name and component prefix" : `${conflict} Choose another drawing name and prefix.`,
        value,
        validateInput: input => /^[A-Za-z][A-Za-z0-9_]*$/.test (input)
            ? undefined
            : "The name must start with a letter and contain only letters, digits and underscores."
    });
}

function inspectSvg (json: string) {
    const { groups, images } = JSON.parse (json) ?? {};
    if (! Array.isArray (groups) || ! groups.every (group => typeof group?.key === "string"
        && typeof group.label === "string" && typeof group.name === "string"))
        throw new Error ("Invalid SVG group list from the YUI tool.");

    if (! Array.isArray (images))
        throw new Error ("Invalid SVG image list from the YUI tool.");

    const names = new Set<string> ();
    const assets = images.map (image => {
        if (typeof image?.name !== "string" || ! /^image[1-9]\d*\.(png|jpg|gif|bmp|webp)$/.test (image.name)
            || names.has (image.name)
            || typeof image.data !== "string" || ! image.data)
            throw new Error ("Invalid SVG image from the YUI tool.");

        names.add (image.name);
        const data = Buffer.from (image.data, "base64");
        if (data.toString ("base64") !== image.data)
            throw new Error ("Invalid SVG image data from the YUI tool.");
        return { name: image.name as string, data };
    });
    return { groups, assets };
}

async function selectGroups (groups: { label: string; name: string; key: string }[]) {
    const items = groups.map (group => ({ label: group.label, description: group.name, key: group.key }));
    if (items.length === 0)
        return [];

    return vscode.window.showQuickPick (items, {
        canPickMany: true,
        matchOnDescription: true,
        placeHolder: "Also create components from these groups, or press Enter with none selected for the full drawing only"
    });
}

function saveLocation (folder: vscode.Uri | undefined, filename: string) {
    return vscode.window.showSaveDialog ({
        defaultUri: folder && vscode.Uri.joinPath (folder, filename + ".yui"),
        saveLabel: "Import",
        filters: { "YUI documents": ["yui"] }
    });
}

async function exists (uri: vscode.Uri): Promise<boolean> {
    try {
        await vscode.workspace.fs.stat (uri);
        return true;
    }
    catch (error) {
        if (error instanceof vscode.FileSystemError && error.code === "FileNotFound")
            return false;
        throw error;
    }
}

async function imageFolder (folder: vscode.Uri, name: string): Promise<string> {
    let candidate = `${name}_assets`;
    for (let suffix = 2; await exists (vscode.Uri.joinPath (folder, candidate)); ++suffix)
        candidate = `${name}_assets${suffix}`;
    return candidate;
}

/** Returns a name conflict for the user to resolve, or stages the exact text checked. */
async function appendDrawing (session: ImportSession, document: vscode.TextDocument, text: string,
                              edit: vscode.WorkspaceEdit, pendingFiles: ReadonlyMap<string, Uint8Array>,
                              warnings: Set<string>, output: Pick<vscode.OutputChannel, "appendLine">): Promise<string | undefined> {
    const existing = document.getText ();
    const eol = document.eol === vscode.EndOfLine.CRLF ? "\r\n" : "\n";
    const separator = ! existing ? "" : existing.endsWith ("\n") ? eol : eol + eol;
    const addition = separator + text.replace (/\r?\n/g, eol);
    const checked = await lintDocument ({ uri: document.uri, getText: () => existing + addition, pendingFiles },
        session.modelsPath (document), (args, files) => session.run (args, files));
    if (checked?.stderr.trim ())
        output.appendLine (checked.stderr.trim ());
    if (! checked || (checked.code !== 0 && checked.code !== 1))
        throw new Error ("Could not check the combined YUI document.");

    const problems = JSON.parse (checked.stdout)?.diagnostics;
    if (! Array.isArray (problems))
        throw new Error ("Invalid YUI diagnostics.");

    const errors: string[] = [];
    for (const problem of problems) {
        if (problem.severity === "warning")
            warnings.add (problem.message);
        else
            errors.push (problem.message);
    }
    for (const problem of checked.problems)
        warnings.add (problem);

    if (errors.length || checked.code !== 0) {
        output.appendLine (errors.join ("\n"));
        const conflict = errors.find (message => /^(The drawing '|component ).*already declared/.test (message));
        if (conflict)
            return conflict;
        throw new Error (errors[0] ?? "The combined YUI document is invalid.");
    }

    edit.insert (document.uri, document.positionAt (existing.length), addition);
}

/** Import a single snapshot. The group keys and generated names come from the same tool as the drawing. */
export async function importSvg (session: ImportSession, output: Pick<vscode.OutputChannel, "appendLine" | "show">, source: "file" | "clipboard"): Promise<void> {
    if (! session.hasTool ()) {
        void vscode.window.showInformationMessage ("SVG import requires the YUI tool, which is unavailable. See the YUI output channel.");
        return;
    }

    const document = vscode.window.activeTextEditor?.document;
    const version = document?.version;
    const help = "Copy as SVG in Figma or copy SVG text in Illustrator, then run YUI: Paste SVG as Drawing.";
    const details = "Show YUI Output";

    try {
        let file: vscode.Uri | undefined;
        let image: YuiToolFile;
        if (source === "file") {
            file = (await vscode.window.showOpenDialog ({
                canSelectMany: false, openLabel: "Import", filters: { "SVG images": ["svg"] }
            }))?.[0];
            if (file === undefined)
                return;

            image = { path: toolPathOf (file.fsPath), data: await vscode.workspace.fs.readFile (file) };
        }
        else {
            const text = await vscode.env.clipboard.readText ();
            if (! text.trim ())
                throw new Error (help);

            image = { path: "clipboard/drawing.svg", data: Buffer.from (text) };
        }

        let name = await drawingName (file ? defaultDrawingName (file.fsPath) : "Drawing");
        if (name === undefined)
            return;

        const convert = async (prefix: string, flags: string[]) => {
            const result = await session.run (["import-svg", image.path, "--name", prefix, ...flags], [image]);
            if (result?.code !== 0 || ! result.stdout.trim ()) {
                if (result?.stderr.trim ())
                    output.appendLine (result.stderr.trim ());
                throw new Error (source === "clipboard" && flags.includes ("--inspect-svg")
                    ? `SVG conversion failed. ${help}` : "SVG conversion failed.");
            }
            return result;
        };

        const list = await convert (name, ["--inspect-svg"]);
        const inspected = inspectSvg (list.stdout);
        const groups = await selectGroups (inspected.groups);
        if (groups === undefined)
            return;

        let assets = inspected.assets;
        if (assets.length) {
            const storage = await vscode.window.showQuickPick ([
                { label: "Extract Images", description: "Save in a new folder beside the YUI file", extract: true },
                { label: "Embed Images", description: "Keep image data in the YUI file", extract: false }
            ], { placeHolder: "How should embedded SVG images be stored?" });
            if (storage === undefined)
                return;
            if (! storage.extract)
                assets = [];
        }

        const destinations = [{ label: "Save as New YUI File", insert: false }];
        if (document?.languageId === "yui" && document.uri.scheme === "file")
            destinations.push ({ label: `Append to ${path.basename (document.uri.fsPath)}`, insert: true });

        const choice = await vscode.window.showQuickPick (destinations.flatMap (destination => [
            { ...destination, description: "Original colors", properties: false },
            { ...destination, description: "Expose colors as properties", properties: true }
        ]), { placeHolder: "Choose where to import and how to handle colors" });
        if (choice === undefined)
            return;

        const folder = document?.uri.scheme === "file" ? vscode.Uri.joinPath (document.uri, "..")
            : vscode.workspace.workspaceFolders?.[0]?.uri ?? (file && vscode.Uri.joinPath (file, ".."));
        const target = choice.insert ? document?.uri : await saveLocation (folder, file ? path.parse (file.fsPath).name : name);
        if (! target)
            return;
        const parent = vscode.Uri.joinPath (target, "..");
        const flags = groups.flatMap (group => ["--component-group", group.key]);
        if (choice.properties)
            flags.push ("--color-properties");

        while (name !== undefined) {
            const relative = assets.length ? await imageFolder (parent, name) : undefined;
            const result = await convert (name, relative ? [...flags, "--image-folder", relative] : flags);
            const text = result.stdout.endsWith ("\n") ? result.stdout : result.stdout + "\n";
            const warnings = new Set ([list.stderr, result.stderr].flatMap (value => value.trim ().split (/\r?\n/)).filter (Boolean));

            const edit = new vscode.WorkspaceEdit ();
            const pendingFiles = new Map<string, Uint8Array> ();
            if (relative) {
                for (const asset of assets) {
                    const uri = vscode.Uri.joinPath (parent, relative, asset.name);
                    pendingFiles.set (uri.fsPath, asset.data);
                    edit.createFile (uri, { contents: asset.data, overwrite: false });
                }
            }
            if (! choice.insert) {
                if (await exists (target))
                    throw new Error (`${target.fsPath} already exists. Choose a new file.`);
                edit.createFile (target, { contents: Buffer.from (text), overwrite: false });
            }
            else if (document) {
                const conflict = await appendDrawing (session, document, text, edit, pendingFiles, warnings, output);
                if (conflict) {
                    name = await drawingName (name, conflict);
                    continue;
                }
            }

            // Conversion and linting can take long enough for another import to claim the folder.
            if (relative && await exists (vscode.Uri.joinPath (parent, relative)))
                throw new Error (`${relative} was created during import. Please try again.`);
            if (choice.insert && (document?.isClosed || document?.version !== version))
                throw new Error ("The YUI document changed during import. Please try again.");
            if (! await vscode.workspace.applyEdit (edit))
                throw new Error (`Could not import into ${target.fsPath}. Please try again.`);
            if (! choice.insert)
                await vscode.window.showTextDocument (await vscode.workspace.openTextDocument (target));

            if (warnings.size > 0) {
                for (const warning of warnings)
                    output.appendLine (warning);
                const count = warnings.size === 1 ? "one warning" : `${warnings.size} warnings`;
                if (await vscode.window.showWarningMessage (`SVG imported with ${count}. Check the drawing for differences.`, details))
                    output.show (true);
            }
            return;
        }
    }
    catch (error) {
        const message = `SVG import: ${errorMessage (error)}`;
        output.appendLine (message);
        if (await vscode.window.showErrorMessage (message, details))
            output.show (true);
    }
}

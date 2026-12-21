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

import type { Position, Range } from "vscode";
import type { Project } from "./project";

type Declaration = Project["symbols"][number];
type Place = Declaration["references"][number];

function key ({ file, range }: Place): string {
    return `${file}:${range.start.line}:${range.start.character}`;
}

function declarationOf (symbol: Declaration): Place {
    return { file: symbol.file, range: symbol.selection };
}

/** A shared fragment can resolve to a different declaration in each importing root. */
export function symbolsAt (project: Project, file: string, position: Position): { symbol: Declaration, range: Range }[] {
    const here = (place: Place) => place.file === file && place.range.contains (position);

    return project.symbols.flatMap (symbol => {
        const declaration = declarationOf (symbol);
        const place = here (declaration) ? declaration : symbol.references.find (here);
        return place === undefined ? [] : [{ symbol, range: place.range }];
    });
}

/** Returns each source location once, even if several roots share it. */
export function referencesOf (symbols: Declaration[], includeDeclaration: boolean): Place[] {
    const places = new Map<string, Place> ();

    for (const symbol of symbols) {
        const declaration = declarationOf (symbol);
        if (includeDeclaration)
            places.set (key (declaration), declaration);

        for (const reference of symbol.references)
            places.set (key (reference), reference);
    }

    return [...places.values ()];
}

const reserved = new Set (("import repeat in changed from to if else children tokens function style component machine state transition send emit drawing shader palette pattern marker use part "
    + "property alias signal let id true false pi tau inf nan inff nanf self parent root theme event model number integer boolean string color point rectangle transform font any bool int float double").split (" "));

/** Checks both the requested position and every use before preparing or applying a rename. */
export function renameAt (project: Project, file: string, position: Position, newName?: string) {
    if (! project.current ())
        throw new Error ("The YUI files changed. Try renaming again.");
    if (! project.complete)
        throw new Error ("Cannot rename until all known YUI files and their imports are available.");

    const matches = symbolsAt (project, file, position);
    if (matches.length > 1)
        throw new Error ("This name resolves to multiple YUI declarations.");
    if (matches.length === 0)
        throw new Error ("Only resolved, editable YUI declarations can be renamed.");

    const { symbol, range } = matches[0];
    if (newName !== undefined) {
        if (! /^[A-Za-z_][A-Za-z0-9_]*$/.test (newName) || reserved.has (newName))
            throw new Error ("Enter a non-reserved YUI identifier using letters, digits and underscores, not starting with a digit.");

        if (symbol.kind === "component" && ! /^[A-Z]/.test (newName))
            throw new Error ("A YUI component type must start with an uppercase letter.");

        if (project.symbols.some (other => other !== symbol && other.name === newName))
            throw new Error (`'${newName}' is already declared in the known YUI files.`);
        if (newName !== symbol.name && project.reservedNames?.has (newName))
            throw new Error (`'${newName}' is already used in the known YUI files and could change a binding.`);
    }

    const edits = referencesOf ([symbol], true);
    const affected = new Set (edits.map (key));
    const conflicts = (place: Place) => affected.has (key (place));

    for (const other of project.symbols)
        if (other !== symbol && (conflicts (declarationOf (other)) || other.references.some (conflicts)))
            throw new Error ("A use of this name resolves to different declarations in different YUI files.");

    if (! symbol.renamable)
        throw new Error ("This declaration is not editable or does not resolve consistently across all YUI imports.");

    return { range, edits, identity: `${key (declarationOf (symbol))}:${symbol.name}` };
}

/** Returns the UTF-16 columns of the segment being completed, leaving a path, receiver or numeric literal intact. */
export function completionColumns (line: string, cursor: number, importPrefix?: string): [number, number] {
    const after = line.slice (cursor);
    if (importPrefix !== undefined)
        return [cursor - importPrefix.length + importPrefix.lastIndexOf ("/") + 1, cursor + /^[^'"/]*/.exec (after)![0].length];

    const part = /:[A-Za-z-]*$/.test (line.slice (0, cursor)) ? /[A-Za-z_0-9-]/ : /[A-Za-z_0-9]/;
    let start = cursor;
    let end = cursor;
    while (start > 0 && part.test (line[start - 1]))
        --start;
    while (start < cursor && /\d/.test (line[start]))
        ++start;
    while (end < line.length && part.test (line[end]))
        ++end;
    return [start, end];
}

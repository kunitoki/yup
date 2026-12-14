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

import type * as vscode from "vscode";
import { DocumentFiles, realPathOf } from "./documentFiles";
import { characterOf } from "./positions";

interface Use {
    file: string;
    range: vscode.Range;
}

interface Declaration extends Use {
    name: string;
    kind: string;
    selection: vscode.Range;
    references: Use[];
    renamable: boolean;
}

export interface Project {
    symbols: Declaration[];
    reservedNames?: ReadonlySet<string>;
    complete: boolean;
    current (): boolean;
}

export interface RootIndex {
    main: string;
    unavailable?: boolean;
    files: Set<string>;
    symbols: Declaration[];
    reservedNames: string[];
    complete: boolean;
}

/** Keep only outermost open roots. In a cycle, keep one representative. */
export function rootsOf (indices: RootIndex[]): RootIndex[] {
    return indices.filter ((index, i) => ! indices.some ((other, j) =>
        i !== j && other.files.has (index.main) && (! index.files.has (other.main) || j < i)));
}

/** Include other importers of shared declarations, but not independent interfaces. */
export function connectedRoots (roots: RootIndex[], file: string): RootIndex[] {
    const files = new Set ([file]);
    const connected = new Set<RootIndex> ();
    let previous: number;
    do {
        previous = connected.size;
        for (const root of roots) {
            if (connected.has (root) || (! root.unavailable && ! [...root.files].some (path => files.has (path))))
                continue;

            connected.add (root);
            for (const path of root.files)
                files.add (path);
        }
    } while (connected.size > previous);

    return [...connected];
}

/** Convert against the exact texts sent to WASM, even for files not open in VS Code. */
export function readIndex (main: string, collected: DocumentFiles, answer: Record<string, unknown>,
                           makeRange: (first: number, start: number, last: number, end: number) => vscode.Range): RootIndex {
    const index: RootIndex = { main, files: new Set (), symbols: [], reservedNames: [], complete: answer.complete === true };
    const contents = new Map (collected.files.filter (entry => ! entry.removed).map (entry => [realPathOf (entry.path), entry.data]));
    const lines = new Map<string, string[]> ();

    if (! Array.isArray (answer.files) || ! Array.isArray (answer.symbols) || ! Array.isArray (answer.reservedNames))
        throw new Error ("Missing YUI symbol index");

    index.reservedNames = answer.reservedNames.filter ((name): name is string => typeof name === "string");
    for (const path of answer.files) {
        const file = typeof path === "string" ? realPathOf (path) : undefined;
        if (file !== undefined && contents.has (file))
            index.files.add (file);
        else
            index.complete = false;
    }

    function location (source: unknown, span: unknown, name?: string): Use {
        const file = typeof source === "string" ? realPathOf (source) : undefined;
        const data = contents.get (file);
        if (file === undefined || data === undefined || ! index.files.has (file) || ! Array.isArray (span)
            || span.length !== 4 || ! span.every (n => Number.isInteger (n) && n > 0))
            throw new Error ("Invalid YUI symbol location");

        let text = lines.get (file);
        if (text === undefined) {
            text = Buffer.from (data).toString ("utf8").replace (/^\uFEFF/, "").split (/\r\n?|\n/);
            lines.set (file, text);
        }

        const [first, start, last, end] = span;
        if (first > text.length || last > text.length || last < first || (first === last && end < start))
            throw new Error ("Invalid YUI symbol range");

        const from = characterOf (text[first - 1], start);
        const to = characterOf (text[last - 1], end);
        if (from > text[first - 1].length || to > text[last - 1].length)
            throw new Error ("YUI symbol outside source text");
        if (name !== undefined && (first !== last || text[first - 1].slice (from, to) !== name))
            index.complete = false;

        return { file, range: makeRange (first - 1, from, last - 1, to) };
    }

    for (const symbol of answer.symbols) {
        if (typeof symbol?.name !== "string" || typeof symbol.kind !== "string" || ! Array.isArray (symbol.references))
            throw new Error ("Invalid YUI declaration");

        index.symbols.push ({
            ...location (symbol.file, symbol.range),
            selection: location (symbol.file, symbol.selection, symbol.name).range,
            name: symbol.name, kind: symbol.kind, renamable: symbol.renamable === true,
            references: symbol.references.map ((ref: Record<string, unknown>) => location (ref.file, ref.range, symbol.name))
        });
    }

    return index;
}

/** Merge uses of the same declaration, never different declarations with the same spelling. */
export function mergeRoots (roots: RootIndex[], current: () => boolean): Project {
    const declarations = new Map<string, Declaration> ();
    const uses = new Map<string, Map<string, { place: Use; count: number }>> ();
    const contexts = new Map<string, number> ();
    const key = (file: string, range: vscode.Range) => `${file}:${range.start.line}:${range.start.character}`;

    for (const root of roots) {
        for (const file of root.files)
            contexts.set (file, (contexts.get (file) ?? 0) + 1);

        for (const symbol of root.symbols) {
            const id = key (symbol.file, symbol.selection);
            const existing = declarations.get (id);
            if (existing === undefined) {
                declarations.set (id, { ...symbol, references: [] });
                uses.set (id, new Map ());
            }
            else {
                existing.renamable &&= symbol.renamable && existing.name === symbol.name && existing.kind === symbol.kind;
            }

            const references = uses.get (id)!;
            for (const place of symbol.references) {
                const ref = key (place.file, place.range);
                references.set (ref, { place, count: (references.get (ref)?.count ?? 0) + 1 });
            }
        }
    }

    for (const [id, symbol] of declarations) {
        // A reference may be unresolved (or a built-in) in another importing context.
        for (const { place, count } of uses.get (id)!.values ()) {
            symbol.references.push (place);
            symbol.renamable &&= count === contexts.get (place.file);
        }
    }

    const reservedNames = new Set (roots.flatMap (root => root.reservedNames));
    return { symbols: [...declarations.values ()], reservedNames, complete: roots.every (root => root.complete), current };
}

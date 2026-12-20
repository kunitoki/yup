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
import type { Position, Range } from "vscode";
import { completionColumns, referencesOf, renameAt, symbolsAt } from "../src/navigation";
import { toolPathOf } from "../src/documentFiles";
import { connectedRoots, mergeRoots, Project, readIndex, RootIndex, rootsOf } from "../src/project";

function at (character: number): Position {
    return { line: 0, character } as Position;
}

function span (first: number, last: number): Range {
    return {
        start: at (first), end: at (last),
        contains: (point: Position) => point.line === 0 && first <= point.character && point.character <= last
    } as Range;
}

function fixture (): Project {
    const id = {
        name: "cutoff", kind: "id", file: "main.yui", range: span (0, 25), selection: span (10, 16),
        references: [{ file: "part.yui", range: span (0, 6) }], renamable: true
    };
    const alias = {
        name: "value", kind: "alias", file: "knob.yui", range: span (0, 28), selection: span (15, 20),
        references: [{ file: "part.yui", range: span (7, 12) }], renamable: true
    };
    return { symbols: [id, alias, { ...id, file: "other.yui", references: [] }], complete: true, current: () => true };
}

test ("closed imports use the source snapshot for UTF-16 selections and stale text prevents edits", () => {
    const main = path.resolve ("main.yui");
    const fragment = path.resolve ("parts.yui");
    const file = toolPathOf (fragment);
    const collected = { main: toolPathOf (main), models: "", problems: [], sought: new Set<string> (),
        files: [{ path: file, data: Buffer.from ('"\u{1f600}" cutoff') }, { path: toolPathOf (main), data: Buffer.from ('import "parts.yui";') }] };
    const symbol = { name: "cutoff", kind: "id", file, range: [1, 1, 1, 11], selection: [1, 5, 1, 11], references: [], renamable: true };
    const answer = { complete: true, reservedNames: [], files: [collected.main, file], symbols: [symbol] };
    const read = () => readIndex (main, collected, answer, (_line, start, _endLine, end) => span (start, end));
    const index = read ();
    assert.equal (index.complete, true);
    assert.equal (index.symbols[0].selection.start.character, 5);
    assert.equal (index.symbols[0].selection.end.character, 11);
    symbol.name = "amount";
    assert.equal (read ().complete, false);
});

test ("only outermost open roots supply contexts, with one representative per import cycle", () => {
    const root = (main: string, ...files: string[]): RootIndex =>
        ({ main, files: new Set ([main, ...files]), symbols: [], complete: true, reservedNames: [] });
    const first = root ("first", "fragment", "nested");
    const second = root ("second", "fragment", "nested");
    const fragment = root ("fragment", "nested");
    const nested = root ("nested", "fragment");
    const unrelated = root ("other");
    assert.deepEqual (rootsOf ([fragment, first, nested, second, unrelated]), [first, second, unrelated]);
    assert.deepEqual (rootsOf ([fragment, nested]), [fragment]);
    assert.deepEqual (rootsOf ([nested]), [nested]);
    assert.deepEqual (connectedRoots ([second, unrelated, first], "first"), [first, second]);
});

test ("shared declarations merge by location and uses must resolve in every importing context to allow rename", () => {
    const [id] = fixture ().symbols;
    const first = { main: "a", files: new Set (["a", id.file, "part.yui"]), symbols: [id], complete: true, reservedNames: [] };
    const second = { ...first, main: "b", files: new Set (["b", id.file, "part.yui"]) };
    const merged = mergeRoots ([first, second], () => true);
    assert.equal (merged.symbols.length, 1);
    assert.equal (merged.symbols[0].references.length, 1);
    assert.equal (merged.symbols[0].renamable, true);
    const unresolved = mergeRoots ([first, { ...second, symbols: [] }], () => true);
    assert.equal (unresolved.symbols[0].renamable, false);
    assert.equal (id.renamable, true);
});

test ("cutoff.value resolves each segment by identity, not by the enclosing span or another file's spelling", () => {
    const project = fixture ();
    const [id, alias] = project.symbols;
    assert.deepEqual (symbolsAt (project, "main.yui", at (2)), []);
    assert.equal (symbolsAt (project, "part.yui", at (2))[0].symbol, id);
    assert.equal (symbolsAt (project, "part.yui", at (9))[0].symbol, alias);
    assert.deepEqual (referencesOf ([id], false), id.references);
    const rename = renameAt (project, "part.yui", at (2), "frequency");
    assert.equal (rename.range, id.references[0].range);
    assert.deepEqual (rename.edits, [{ file: id.file, range: id.selection }, ...id.references]);
    assert.equal (rename.identity, renameAt (project, "main.yui", at (12)).identity);
    assert.notEqual (rename.identity, renameAt (project, "other.yui", at (12)).identity);
});

test ("shared uses appear once but block renames from either root or the fragment", () => {
    const project = fixture ();
    const [first, , second] = project.symbols;
    second.references.push ({ file: "part.yui", range: span (0, 6) });
    const matches = symbolsAt (project, "part.yui", at (3)).map (match => match.symbol);
    assert.deepEqual (matches, [first, second]);
    assert.equal (referencesOf (matches, true).length, 3);
    assert.equal (referencesOf (matches, false).length, 1);
    assert.throws (() => renameAt (project, "part.yui", at (3)), /multiple/);
    for (const root of matches)
        assert.throws (() => renameAt (project, root.file, at (11), "frequency"), /different declarations/);
});

test ("rename refuses invalid identifiers, capture, missing declarations and unsafe snapshots", () => {
    const project = fixture ();
    const rename = (name: string) => renameAt (project, "main.yui", at (11), name);
    for (const name of ["", "2gain", "a.b", "root", "signal", "inf", "nan", "inff", "nanf"])
        assert.throws (() => rename (name), /identifier/);
    assert.throws (() => rename ("value"), /already declared/);
    project.symbols[0].kind = "component";
    assert.throws (() => rename ("dial"), /uppercase/);
    project.symbols[0].kind = "id";
    project.reservedNames = new Set (["external"]);
    assert.throws (() => rename ("external"), /binding/);
    assert.throws (() => renameAt (project, "main.yui", at (1)), /editable/);
    project.symbols[0].renamable = false;
    assert.throws (() => rename ("gain"), /editable/);
    project.complete = false;
    assert.throws (() => rename ("gain"), /imports/);
    project.current = () => false;
    assert.throws (() => rename ("gain"), /changed/);
});

test ("completion replaces only the current segment, including text after the cursor", () => {
    assert.deepEqual (completionColumns ('import "sub/parts.yui";', 14, "sub/pa"), [12, 21]);
    assert.deepEqual (completionColumns ("import 'sub/'", 12, "sub/"), [12, 12]);
    assert.deepEqual (completionColumns ("😀 cutoff.value", 12), [10, 15]);
    assert.deepEqual (completionColumns ("20deg", 3), [2, 5]);
    assert.deepEqual (completionColumns ("20", 2), [2, 2]);
    assert.deepEqual (completionColumns ("Button:mouse-over", 14), [7, 17]);
});

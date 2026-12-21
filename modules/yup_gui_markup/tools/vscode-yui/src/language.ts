import * as vscode from "vscode";
import { realPathOf } from "./documentFiles";
import { completionColumns, referencesOf, renameAt, symbolsAt } from "./navigation";
import { characterOf, toolColumnOf } from "./positions";
import type { Project } from "./project";

/** Who asks the tool what the editor features show of a document, as it is in its editor. */
export interface LanguageHost {
    log (message: string): void;

    /**
        Asks a command of the tool answering in JSON about a document, with its arguments after the document. What
        is asked with the token of the editor is not run once the editor stopped waiting, or asked for it again.
    */
    ask (document: vscode.TextDocument, command: string, args?: string[], cancellation?: vscode.CancellationToken): Promise<Record<string, unknown> | undefined>;

    /** What a document is made of: its symbols, its imports and its colors. */
    outline (document: vscode.TextDocument): Promise<Record<string, unknown> | undefined>;

    /** Open YUI roots and their imports, optionally limited to those connected to a file. Refresh before applying edits. */
    project (token: vscode.CancellationToken, refresh?: boolean, file?: string): Promise<Project>;

    /** Permitted file and folder names in the directory of a partial relative import. */
    importPaths (document: vscode.TextDocument, prefix: string): Promise<string[]>;
}

// What the tool calls the kind of what can be written, and of a symbol, as the editor shows them
const completionKinds: Record<string, vscode.CompletionItemKind> = {
    type: vscode.CompletionItemKind.Class,
    property: vscode.CompletionItemKind.Property,
    signal: vscode.CompletionItemKind.Event,
    keyword: vscode.CompletionItemKind.Keyword,
    element: vscode.CompletionItemKind.Struct,
    value: vscode.CompletionItemKind.EnumMember,
    color: vscode.CompletionItemKind.Color,
    constant: vscode.CompletionItemKind.Constant,
    field: vscode.CompletionItemKind.Field,
    function: vscode.CompletionItemKind.Function,
    id: vscode.CompletionItemKind.Reference,
    variable: vscode.CompletionItemKind.Variable,
    unit: vscode.CompletionItemKind.Unit,
    drawing: vscode.CompletionItemKind.Function,
    shader: vscode.CompletionItemKind.Interface,
    palette: vscode.CompletionItemKind.Enum
};

const symbolKinds: Record<string, vscode.SymbolKind> = {
    drawing: vscode.SymbolKind.Function,
    shader: vscode.SymbolKind.Interface,
    palette: vscode.SymbolKind.Enum,
    component: vscode.SymbolKind.Class,
    tokens: vscode.SymbolKind.Constant,
    style: vscode.SymbolKind.Namespace,
    rule: vscode.SymbolKind.Struct,
    element: vscode.SymbolKind.Object,
    id: vscode.SymbolKind.Object,
    alias: vscode.SymbolKind.Property,
    signal: vscode.SymbolKind.Event,
    function: vscode.SymbolKind.Function,
    parameter: vscode.SymbolKind.Variable,
    local: vscode.SymbolKind.Variable,
    token: vscode.SymbolKind.Constant,
    color: vscode.SymbolKind.Constant,
    keyframes: vscode.SymbolKind.Array,
    machine: vscode.SymbolKind.Enum,
    state: vscode.SymbolKind.EnumMember,
    transition: vscode.SymbolKind.Event,
    pattern: vscode.SymbolKind.Struct,
    marker: vscode.SymbolKind.Struct,
    property: vscode.SymbolKind.Property
};

function records (value: unknown): Record<string, unknown>[] {
    return Array.isArray (value) ? value.filter ((item): item is Record<string, unknown> => typeof item === "object" && item !== null) : [];
}

function text (value: unknown): string {
    return typeof value === "string" ? value : "";
}

/**
    Returns where an editor has a column of the tool on a line of a document, both counted from 1 as the tool
    tells them. The tool counts characters and an editor the units they are written with (see characterOf).

    @param document The document as an editor holds it. Without it the column is taken as it is.
*/
export function characterIn (document: vscode.TextDocument | undefined, line: number, column: number): number {
    return characterOf (document !== undefined && line >= 1 && line <= document.lineCount ? document.lineAt (line - 1).text : "", column);
}

// The tool tells a range of a document by the lines and the columns it starts and ends at
function rangeOf (document: vscode.TextDocument, value: unknown): vscode.Range | undefined {
    const places = Array.isArray (value) && value.length === 4 && value.every (place => typeof place === "number") ? value as number[] : undefined;

    return places === undefined ? undefined : new vscode.Range (places[0] - 1, characterIn (document, places[0], places[1]),
                                                                places[2] - 1, characterIn (document, places[2], places[3]));
}

function placeOf (document: vscode.TextDocument, position: vscode.Position): string[] {
    return ["--at", `${position.line + 1}:${toolColumnOf (document.lineAt (position.line).text, position.character)}`];
}

function symbolOf (document: vscode.TextDocument, symbol: Record<string, unknown>): vscode.DocumentSymbol | undefined {
    const range = rangeOf (document, symbol["range"]);
    const name = text (symbol["name"]);

    if (range === undefined || name.length === 0)
        return undefined;

    const described = new vscode.DocumentSymbol (name, text (symbol["detail"]), symbolKinds[text (symbol["kind"])] ?? vscode.SymbolKind.Object,
                                                 range, rangeOf (document, symbol["selection"]) ?? range);

    described.children = symbolsOf (document, symbol["children"]);
    return described;
}

function symbolsOf (document: vscode.TextDocument, symbols: unknown): vscode.DocumentSymbol[] {
    return records (symbols).map (symbol => symbolOf (document, symbol)).filter ((symbol): symbol is vscode.DocumentSymbol => symbol !== undefined);
}

/** Registers YUI navigation, assisted editing and color providers backed by the tool. */
export function registerLanguageFeatures (host: LanguageHost): vscode.Disposable[] {
    const selector: vscode.DocumentSelector = { language: "yui", scheme: "file" };

    const completions: vscode.CompletionItemProvider = {
        async provideCompletionItems (document, position, token) {
            const found = await host.ask (document, "complete", placeOf (document, position), token);
            if (found === undefined || token.isCancellationRequested)
                return undefined;

            const prefix = found["importPrefix"];
            const [start, end] = completionColumns (document.lineAt (position.line).text, position.character, typeof prefix === "string" ? prefix : undefined);
            const range = new vscode.Range (position.line, start, position.line, end);

            if (typeof prefix === "string") {
                const entries = await host.importPaths (document, prefix);
                if (token.isCancellationRequested)
                    return undefined;

                return entries.map (name => {
                    const folder = name.endsWith ("/");
                    const completion = new vscode.CompletionItem (name, folder ? vscode.CompletionItemKind.Folder : vscode.CompletionItemKind.File);
                    completion.range = range;
                    if (folder)
                        completion.command = { command: "editor.action.triggerSuggest", title: "Suggest imports" };
                    return completion;
                });
            }

            return records (found["items"]).map (item => {
                const completion = new vscode.CompletionItem (text (item["label"]), completionKinds[text (item["kind"])] ?? vscode.CompletionItemKind.Text);

                completion.range = range;
                completion.detail = text (item["detail"]) || undefined;
                completion.documentation = text (item["documentation"]) || undefined;
                return completion;
            });
        }
    };

    const symbols: vscode.DocumentSymbolProvider = {
        async provideDocumentSymbols (document) {
            const outline = await host.outline (document);

            const imports = records (outline?.["imports"]).map (imported => {
                const range = rangeOf (document, imported["range"]);
                return range === undefined ? undefined : new vscode.DocumentSymbol (text (imported["path"]) || "import", "import", vscode.SymbolKind.File, range, range);
            });

            return imports.filter ((symbol): symbol is vscode.DocumentSymbol => symbol !== undefined).concat (symbolsOf (document, outline?.["symbols"]));
        }
    };

    const definitions: vscode.DefinitionProvider = {
        async provideDefinition (document, position, token) {
            const project = await host.project (token);
            if (token.isCancellationRequested || ! project.current ())
                return undefined;

            const matches = symbolsAt (project, document.uri.fsPath, position);
            if (matches.length > 0)
                return matches.map (({ symbol, range }) => ({
                    originSelectionRange: range,
                    targetUri: vscode.Uri.file (symbol.file),
                    targetRange: symbol.range,
                    targetSelectionRange: symbol.selection
                }));

            // Imports point at the start of a file rather than a named declaration.
            const found = await host.ask (document, "definition", placeOf (document, position), token);
            const file = realPathOf (text (found?.["file"]));
            if (file === undefined || found?.["line"] !== 1 || found["column"] !== 1 || token.isCancellationRequested || ! project.current ())
                return undefined;

            return [{ targetUri: vscode.Uri.file (file), targetRange: new vscode.Range (0, 0, 0, 0) }];
        }
    };

    const references: vscode.ReferenceProvider = {
        async provideReferences (document, position, context, token) {
            const project = await host.project (token);
            if (token.isCancellationRequested || ! project.current ())
                return undefined;

            const matches = symbolsAt (project, document.uri.fsPath, position);
            return referencesOf (matches.map (match => match.symbol), context.includeDeclaration)
                .map (place => new vscode.Location (vscode.Uri.file (place.file), place.range));
        }
    };

    const workspaceSymbols: vscode.WorkspaceSymbolProvider = {
        async provideWorkspaceSymbols (query, token) {
            const project = await host.project (token);
            if (token.isCancellationRequested || ! project.current ())
                return undefined;

            const sought = query.toLowerCase ();
            return project.symbols.filter (symbol => symbol.name.toLowerCase ().includes (sought))
                .map (symbol => new vscode.SymbolInformation (symbol.name, symbolKinds[symbol.kind] ?? vscode.SymbolKind.Object, "",
                                                              new vscode.Location (vscode.Uri.file (symbol.file), symbol.selection)));
        }
    };

    let prepared: { file: string; position: vscode.Position; identity: string } | undefined;
    const rename: vscode.RenameProvider = {
        async prepareRename (document, position, token) {
            prepared = undefined;
            const project = await host.project (token, false, document.uri.fsPath);
            if (token.isCancellationRequested)
                throw new vscode.CancellationError ();

            const { range, identity } = renameAt (project, document.uri.fsPath, position);
            prepared = { file: document.uri.fsPath, position, identity };
            return range;
        },

        async provideRenameEdits (document, position, newName, token) {
            const expected = prepared;
            prepared = undefined;
            const project = await host.project (token, true, document.uri.fsPath);
            if (token.isCancellationRequested)
                throw new vscode.CancellationError ();

            const { edits, identity } = renameAt (project, document.uri.fsPath, position, newName);
            if (expected?.file === document.uri.fsPath && expected.position.isEqual (position) && expected.identity !== identity)
                throw new Error ("The YUI declaration changed while preparing the rename. Try again.");

            const metadata = edits.some (place => place.file !== document.uri.fsPath)
                ? { needsConfirmation: true, label: "Rename in open YUI files and their imports only", description: "Open all importing roots before renaming." }
                : undefined;
            const changes = new vscode.WorkspaceEdit ();
            for (const place of edits)
                changes.replace (vscode.Uri.file (place.file), place.range, newName, metadata);

            return changes;
        }
    };

    const signatures: vscode.SignatureHelpProvider = {
        async provideSignatureHelp (document, position, token, context) {
            const found = await host.ask (document, "signature", placeOf (document, position), token);
            const items = records (found?.["signatures"]);
            if (items.length === 0 || token.isCancellationRequested)
                return undefined;

            const help = new vscode.SignatureHelp ();
            help.signatures = items.map (item => {
                const signature = new vscode.SignatureInformation (text (item["label"]), text (item["documentation"]));
                const parameters = item["parameters"];
                if (Array.isArray (parameters))
                    signature.parameters = parameters.map (parameter => new vscode.ParameterInformation (text (parameter)));
                return signature;
            });
            help.activeParameter = typeof found?.["activeParameter"] === "number" ? found["activeParameter"] : 0;
            const previous = context.activeSignatureHelp;
            const selected = previous?.signatures[previous.activeSignature]?.label;
            const accepts = (signature: vscode.SignatureInformation) => signature.parameters.length > help.activeParameter;
            const same = help.signatures.findIndex (signature => signature.label === selected && accepts (signature));
            help.activeSignature = same >= 0 ? same : Math.max (0, help.signatures.findIndex (accepts));
            return help;
        }
    };

    const hovers: vscode.HoverProvider = {
        async provideHover (document, position, token) {
            const found = await host.ask (document, "hover", placeOf (document, position), token);
            const code = text (found?.["code"]);

            if (found === undefined || code.length === 0)
                return undefined;

            const told = new vscode.MarkdownString ();
            const listed: unknown = found["values"];
            const values = Array.isArray (listed) ? listed.map (value => `\`${String (value)}\``) : [];

            told.appendCodeblock (code, "yui");
            told.appendText (text (found["text"]));

            if (values.length > 0)
                told.appendMarkdown (`\n\n${values.join (", ")}`);

            return new vscode.Hover (told, rangeOf (document, found["range"]));
        }
    };

    const colors: vscode.DocumentColorProvider = {
        async provideDocumentColors (document) {
            const outline = await host.outline (document);

            return records (outline?.["colors"]).flatMap (color => {
                const range = rangeOf (document, color["range"]);
                const written: unknown = color["color"];
                const parts = Array.isArray (written) ? written.map (Number) : [];

                return range === undefined || parts.length !== 4 ? [] : [new vscode.ColorInformation (range, new vscode.Color (parts[0], parts[1], parts[2], parts[3]))];
            });
        },

        // A color is written back as `#rrggbb`, or as `#rrggbbaa` when it is not opaque
        provideColorPresentations (color) {
            const digits = (value: number) => Math.round (Math.min (1, Math.max (0, value)) * 255).toString (16).padStart (2, "0");

            return [new vscode.ColorPresentation ("#" + digits (color.red) + digits (color.green) + digits (color.blue) + (color.alpha < 1 ? digits (color.alpha) : ""))];
        }
    };

    return [
        vscode.languages.registerCompletionItemProvider (selector, completions, ".", ":", "\"", "'", "/", "(", ",", "="),
        vscode.languages.registerDocumentSymbolProvider (selector, symbols),
        vscode.languages.registerDefinitionProvider (selector, definitions),
        vscode.languages.registerReferenceProvider (selector, references),
        vscode.languages.registerWorkspaceSymbolProvider (workspaceSymbols),
        vscode.languages.registerRenameProvider (selector, rename),
        vscode.languages.registerSignatureHelpProvider (selector, signatures, { triggerCharacters: ["(", ","], retriggerCharacters: [")"] }),
        vscode.languages.registerHoverProvider (selector, hovers),
        vscode.languages.registerColorProvider (selector, colors)
    ];
}

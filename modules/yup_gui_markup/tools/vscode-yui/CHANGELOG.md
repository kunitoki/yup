# Changelog

All notable changes to the YUI extension for Visual Studio Code are documented here.
Dates for past versions follow the version changes in the repository.

## [3.0.2] - Unreleased

### Added

- **YUI: Initialize Models** creates a JSON or YAML models file from the active document and its imports.
- **YUI: Paste SVG as Drawing** imports copied SVG text. Both SVG commands can
  also turn selected groups into reusable components, expose color properties,
  extract embedded images to a new folder (default) or keep them inline,
  and append the result to the active YUI file in one undoable edit.

### Changed

- **Breaking:** Models files now use native `DataTree` format instead of compact JSON. See [Models](README.md#models) for migration.

### Fixed

- Closing a models file after discarding edits refreshes the preview from disk.
- Saving a valid document no longer intermittently clears the preview and its target picker.
- The preview keeps the last working interface instead of flashing "Nothing to preview" while typing an incomplete declaration.
- Closing the YUI document cancels pending preview updates and invalidates model saves from the old preview.

## [3.0.0] - 2026-12-15

### Added

- **Find All References**, **Go to Symbol in Workspace** and **Rename Symbol**
  across open `.yui` documents and their imports. Open all relevant entry
  points before renaming: the extension does not scan for other importers.
- Signature help for nested calls and path suggestions inside `import` strings.

### Changed

- **Go to Definition** and **Peek Definition** distinguish the parts of a
  binding such as `cutoff.value`. A shared file can show multiple definitions
  when its open importers supply different declarations.
- Outline and hover show more detail for custom members, functions and local
  names. Completions use the expected value type and the names in scope.

## [2.6.0] - 2026-12-09

### Added

- Diagnostics and completions for more `Scene3D` renderer settings and
  `Camera3D` properties, including `depthOfField`, `fStop` and `focusDistance`.
  The preview still uses the raster renderer.

## [2.5.0] - 2026-12-05

### Added

- Preview application-defined components with a `placeholder` drawing when
  the component uses `custom`.
- Support for `opacity` on 3D elements and for fine and unbounded dragging
  on draggable scene nodes.

## [2.4.0] - 2026-12-02

### Added

- `Material3D.blendOrder` controls the order in which transparent surfaces
  are drawn. Lower values draw first.

## [2.3.0] - 2026-12-02

Version bump only. No changes to the extension or bundled tool since 2.2.0.

## [2.2.0] - 2026-12-02

### Added

- **Guides** can pick and outline meshes, models and nodes in a `Scene3D`.
  Click a component displayed on a mesh again to select the mesh itself.
- Completions for event fields in handlers, such as `e.right` and `e.shift`.
  The preview supports conditional handlers and pointer, gesture, keyboard
  and drop events.

## [2.1.0] - 2026-11-28

### Added

- Shader and 3D scene snippets, highlighting, diagnostics and completions.
  Shader declarations appear in Outline and support Go to Definition.
- Live preview of `Scene3D` with glTF models, textures and shaders. GLSL
  compiler errors appear at the `shader` block. Unsaved source edits and
  changes to workspace assets update diagnostics and preview.
- Workspace Trust support and the `yui.files.readOutsideWorkspace` setting.
  By default, documents can read only their own folder and workspace folders.
  Restricted Mode disables outside access and agent tools.

### Changed

- Shared imports show diagnostics from all open documents that import them.
- **YUI: Import SVG as Drawing** lets you choose where to save the `.yui` file.
- Agent tools require a token. Setup keeps `.mcp.json` out of Git and offers
  the configuration for copying instead of modifying a tracked file.
- The extension restarts the bundled tool if it stops or fails to respond.
  VS Code 1.90 or later is required.

## [2.0.1] - 2026-11-20

### Added

- Syntax highlighting, snippets, comment toggling, bracket matching and
  indentation for `.yui` files.
- Diagnostics while typing, including imported files and application models
  configured with `yui.lint.models`. Set `yui.lint.enabled` to disable linting.
- Component, property, signal and enum completions, Outline, Go to Definition,
  hover information, color swatches and a color picker.
- **YUI: Open Preview** runs the interface beside the editor. Choose a drawing,
  palette or component, adjust the size, theme and zoom, edit model values,
  inspect layout guides and view rendering statistics.
- **YUI: Import SVG as Drawing** converts SVG files into YUI drawings.
- **YUI: Set Up Agent Tools** gives coding agents access to diagnostics,
  layout, rendering, component schemas and preview captures over MCP.
- A bundled WebAssembly tool provides language features and preview without
  a separate native installation.

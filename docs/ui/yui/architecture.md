# How YUI fits together

YUI builds a user interface from `.yui` text: components and their properties,
stylesheets that dress them, drawings that paint them and bindings that keep
their values up to date. This page maps the classes involved and how data flows
between them, one layer at a time. The other guides explain how to use each
layer.

## The big picture

```mermaid
flowchart LR
    files[".yui text<br/>and imports"]:::ext
    app["Application<br/>actions and models"]:::ext

    subgraph document [YuiDocument]
        parser[YuiParser] -- YuiTreeDiff --> tree[(DataTree)]
        tree --> sheet[StyleSheet]
        tree --> builder[YuiBuilder]
        builder --> bindings[BindingGraph]
    end

    files --> parser
    loader[YuiLoader] -. "reads, watches" .-> files
    app -- "setAction<br/>setModel" --> builder
    builder -- creates --> root["Component tree"]:::self
    view[YuiView] -- "hosts, sizes" --> root
    bindings -- "writes values" --> root
    sheet -- setStyleSheet --> context[StyleContext]
    context -- styles --> root
    root -- paint --> graphics[Graphics]:::ext

    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

- `YuiParser` turns the text, and the files it imports, into one `DataTree`.
  On a reload, `YuiTreeDiff` patches the live tree with it, so the builder keeps
  the components of the elements still there.
- `StyleSheet` collects the `style`, `palette`, `drawing` and `shader` blocks of
  that tree.
- `YuiBuilder` creates the components, applies their properties and routes every
  expression through a `BindingGraph`.
- `Component::setStyleSheet` attaches the sheet to the root, which creates the
  `StyleContext` that styles the whole subtree.
- `YuiDocument` runs these steps in order and owns the results.
- `YuiLoader` feeds a document the text of files or embedded resources, with
  in-memory overrides for unsaved edits, and reloads it when the files change.
  It serves the shaders, the models and the textures the document reads the
  same way.
  `YuiView` owns a document and its loader, and hosts the root as a child
  filling its bounds.

Only the `Yui*` classes are specific to `.yui`, and they are the
`yup_gui_markup` module. Everything else on this page is part of `yup_gui`: a
hand-written C++ tree can take a stylesheet, drawings and a `BindingGraph` too.

The two modules meet at the tree of a document: `yup_gui` reads its styles,
its drawings, its shaders and the types of the properties it declares, while
`yup_gui_markup` turns the text into that tree and the tree into components.
The grammar of `yup_gui_markup`, which `YuiDocument::createSchema()`
describes, says what each element may hold.

## Properties, the shared language

Every layer talks to components through named, typed properties. A component's
`ComponentTypeInfo` describes them with `ComponentProperty` descriptors, together
with its `ComponentSignal`s and a factory.

```mermaid
classDiagram
    direction LR
    class Component {
        getTypeInfo()
        setTypeInfo()
        setProperty()
        findProperty()
    }
    class ComponentTypeInfo {
        typeName
        findProperty()
        isSubtypeOf()
        createInstance()
    }
    class ComponentProperty {
        name
        type
        defaultValue
        getter and setter
        isInherited
        affectsParentLayout
    }
    class ComponentSignal {
        name
        arguments
        connect()
    }
    class ComponentTypeRegistry {
        registerType()
        findType()
        createInstance()
    }
    Component --> ComponentTypeInfo : getTypeInfo
    ComponentTypeInfo --> ComponentTypeInfo : base
    ComponentTypeInfo *-- ComponentProperty
    ComponentTypeInfo *-- ComponentSignal
    ComponentTypeRegistry o-- ComponentTypeInfo : by .yui name
```

- Type infos chain to their base, so a `Row` has every property of `FlexBox`,
  `Layout` and `Component`. Type selectors and the builder walk the same chain.
- `ComponentTypeRegistry` maps the `.yui` type names to type infos and creates
  instances from them. It points at the type infos, which live as long as the
  process or are taken out with `unregisterType` before they go.
- A component returns its class type info, unless `setTypeInfo` gave it one of
  its own. Composite components and the document root (for tokens) use this to
  add properties at runtime.
- A descriptor with a getter is *state-backed*: the value lives in the widget
  (a `Slider` value, a `Label` text). Every other property is *store-backed*: the
  value lives in the component's property store.

### Layout containers

Layout containers are components too. Their own properties (`gap`, `padding`,
`direction`, `columns`) and their children's item properties (`flexGrow`,
`margin`, `gridArea`) feed a layout algorithm.

```mermaid
classDiagram
    direction LR
    Component <|-- LayoutComponent
    LayoutComponent <|-- FlexBoxComponent
    FlexBoxComponent <|-- RowComponent
    FlexBoxComponent <|-- ColumnComponent
    LayoutComponent <|-- GridComponent
    LayoutComponent <|-- StackComponent
    FlexBoxComponent ..> FlexBox : runs
    GridComponent ..> Grid : runs
    StackComponent ..> StackLayout : runs
```

Item properties are not inherited and are flagged `affectsParentLayout`. When
one changes on a child, its container gets `childLayoutChanged` and lays out
again.

## Where a property value comes from

`Component::findProperty` is the single read path. Painting, drawings, bindings
and layouts all read through it.

```mermaid
flowchart TD
    ask(["findProperty (name)"]) --> backed{"State-backed?"}
    backed -- yes --> getter(["The widget's getter"])
    backed -- no --> explicit{"Explicit value<br/>on this component?"}
    explicit -- yes --> found([Value])
    explicit -- no --> animated{"Animated value<br/>on this component?"}
    animated -- yes --> found
    animated -- no --> computed{"Stylesheet value<br/>on this component?"}
    computed -- yes --> found
    computed -- no --> inherited{"Inherited property<br/>with a parent?"}
    inherited -- "yes, ask the parent" --> explicit
    inherited -- no --> theme{"Palette color or<br/>theme property?"}
    theme -- yes --> found
    theme -- no --> fallback(["Descriptor default"])
```

Each layer has one writer:

| Layer | Written by |
| --- | --- |
| Explicit | `setProperty` from C++, `.yui` values and bindings |
| Animated | `StyleContext`, from the transitions and animations its `StyleAnimator` runs |
| Stylesheet | `StyleContext`, into the component's `StyleState` |
| Theme | `ApplicationTheme` and the palette in effect for the component |
| State-backed | The widget itself. A stylesheet sets it through the setter, animated values included, and restores the original value when the rule stops matching. |

## Styling

```mermaid
classDiagram
    direction LR
    class StyleSheet {
        fromTree()
        getRules()
        findPalette()
        findDrawing()
        findShader()
        findKeyframes()
    }
    class Rule {
        selector
        declarations
    }
    class StyleSelector {
        parse()
        matches()
    }
    class StyleContext {
        refresh()
        propertyChanged()
        findShader()
    }
    class StyleAnimator {
        parseTransitions()
        parseAnimations()
        advance()
    }
    class StyleState {
        computed values
        animated values
        style palette
        shadows
    }
    class ComponentEffectRegistry {
        registerEffect()
        createEffect()
    }
    StyleSheet *-- Rule
    Rule *-- StyleSelector
    StyleSheet *-- ThemePalette : palettes
    Component *-- StyleContext : setStyleSheet
    StyleContext --> StyleSheet
    StyleContext *-- StyleAnimator
    Component *-- StyleState
    StyleContext ..> StyleState : writes
    StyleContext ..> DrawingStyle : installs
    StyleContext ..> ComponentEffectRegistry : effect
    StyleContext ..> ShaderEffect : effect
    ComponentStyle <|-- DrawingStyle
    Component o-- ComponentStyle : setStyle
```

- A `StyleSheet` is immutable and shared. It holds rules (a `StyleSelector` and
  its declarations), `@keyframes`, palettes, drawings and shaders.
- A sheet is built from a tree with `StyleSheet::fromTree`. `yup_gui` reads no
  text: `YuiParser` turns it into that tree, and an application without
  `yup_gui_markup` writes the tree in code.
- The component the sheet is attached to owns the `StyleContext`. The context
  marks components dirty when their classes, interaction state, children or a
  property a selector watches change.
- Restyling a component writes its `StyleState`: the computed values and the
  palette chosen with `palette:`. A `drawing:` declaration installs a
  `DrawingStyle` with `setStyle`.
- Declaration values that are expressions are compiled with
  `PropertyExpression`, like bindings.
- Stylesheet declarations that read expressions over tokens, ancestors, siblings or `BindingModel`s track their dependencies through `DependencyObserver` and mark affected components dirty when any source changes.
- `transition:` and `animation:` declarations are run by the context's
  `StyleAnimator`. While something runs, every frame writes the values to show
  into the animated layer of the `StyleState`.
- `shadow:` layers are kept in the `StyleState` and painted by the component
  before its content. `effect:` runs a `shader` of the sheet through a
  `ShaderEffect`, or creates a `ComponentEffect` through the
  `ComponentEffectRegistry`, and `cursor:` sets the mouse cursor.
- The context loads the shaders of its sheet once, when they are first used,
  and gives the same `GpuImageShader` to the effects, the drawings and the
  filters naming it. It loads one again when its file changes.

### One frame

Styling is batched once per frame, before painting.

```mermaid
sequenceDiagram
    participant Window as Native window
    participant Context as StyleContext
    participant Knob as Styled component
    participant Drawing as DrawingStyle
    Window->>Context: refresh, through its FrameAttachment
    Note right of Context: Palette switched?<br/>Mark palette-dependent components dirty
    Context->>Knob: restyle the dirty components, top-down
    Note right of Knob: StyleState values, drawing,<br/>transitions to start,<br/>state-backed setters, repaint
    Context->>Knob: advance transitions and animations
    Note right of Knob: Animated values,<br/>repaint while running
    Window->>Knob: paint
    Knob->>Drawing: paint, through findComponentStyle
    Drawing->>Knob: findProperty for each input
    Note left of Drawing: Evaluate the shared program<br/>in this component's slots, render
```

## Drawings

A `DrawingStyle` is a `ComponentStyle` that compiles and paints a drawing tree.
Components painted by the same drawing share one immutable compilation and keep
their own evaluation state, so ten knobs compile the drawing once.

The elements of a drawing are compiled into one program, evaluated in one
state per component: a `let` is computed once for every element reading it,
the component is read once per paint, and a paint with nothing changed
evaluates nothing. What is evaluated at another time, or more than once, is a
program of its own: the shapes a `repeat` runs as its rows, what a `repeat`
draws turn after turn, a pattern, a marker, and what each of them and a
filtered layer hold. Such a group also tells, without evaluating it, whether
the tile or the layer kept of it has to be drawn again.

A filtered layer keeps the raster of its content and the one its filter wrote.
When the content is static and every value of the filter is a constant of the
program, with no shader, the style tells the `PaintSource` to let go of the
first (`setKeepsContent (false)`): nothing of such a layer can animate, so
nothing is drawn again for it. Every other layer keeps both.

A style keeps a raster for each thing a pattern or a filtered layer is drawn
with in a paint, found by what it was drawn with: the tile or the region, the
font, the paint around it, and what its elements read from around them, which
the compiler lists (the turns of the repeats, the bounds of the groups and the
tiles of the patterns around it). Outside a `repeat` that is one raster. Inside
one, the turns drawing the same share a raster, the others have one each, and
the ones a paint did not use are let go of when it ends. A raster a paint
used is never drawn again in that paint, since what is painted with it is
only drawn when the frame ends. What the elements read of the component is
asked once per paint, for all the rasters: their groups are given the
component, not evaluated, and a group that was told to have changed and was
not evaluated since, as one that is not visible, has nothing new to tell.
`DrawingStyle::getNumKeptRasters` and `getNumRastersDrawn` tell what a paint
kept and what it drew.

A shape keeps what it last drew, and draws it again while the outputs it is
made of have the version they had: nothing is compared, and nothing is kept of
the outputs themselves but for the rows of a `repeat`.

The rows of a `repeat` are evaluated once for all its shapes, each taking its
own from every block of rows before being drawn in its turn, and not at all
while the repeat reads what it read when they last were. Their state keeps a
value per row only for what depends on the index of the row.

```mermaid
flowchart LR
    source[("drawing knob")]:::ext

    subgraph knobA [Knob A]
        styleA["DrawingStyle<br/>own slots and properties"]
    end

    subgraph knobB [Knob B]
        styleB["DrawingStyle<br/>own slots and properties"]
    end

    source --> styleA
    source --> styleB
    styleA --> compiled["Compiled<br/>immutable, shared"]:::self
    styleB --> compiled
    cache[CompiledCache] -. "weak, keyed by content<br/>and symbol types" .-> compiled

    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

A `DrawingScope` resolves the names an expression reads. Drawings and property
expressions share the same rules:

| Name | Read from |
| --- | --- |
| `palette.primary` | The palette in effect for the component |
| `self.value`, `parent.width` | The component or its parent |
| `gain.value` | The element with id `gain`, found by the builder |
| `value` | The component's own property, else the closest ancestor declaring it as inherited (a token) |
| `bezelSize` | A `property` declared by the drawing, read with `findProperty` at each paint |

## Bindings

```mermaid
classDiagram
    direction LR
    class BindingGraph {
        bind()
        link()
        unbind()
    }
    class DependencyObserver {
        observe()
        unobserve()
    }
    class PropertyExpression {
        compile()
        evaluate()
        getDependencies()
    }
    class BindingModel {
        refreshProperties()
        trackGestures()
    }
    BindingGraph *-- DependencyObserver
    BindingGraph *-- PropertyExpression
    DependencyObserver ..> Component : listens to
    PropertyExpression *-- DrawingScope
    BindingGraph --> Component : writes
    Component <|-- BindingModel
    BindingModel --> BindingProvider
```

Each live binding in `BindingGraph` keeps one property up to date from a
`PropertyExpression` and remembers the properties it read. The expressions of
one text share the program compiled from it, as the ones a `repeat` makes do:
each keeps only the values it reads and the one it gives. `BindingGraph`,
`DrawingStyle` and `StyleContext` share `DependencyObserver` to listen to every
component involved and re-evaluate only what depends on the changed property:

```mermaid
sequenceDiagram
    actor User
    participant Gain as gain (Slider)
    participant Graph as BindingGraph
    participant Binding as label.text binding
    participant Label as label (Label)
    User->>Gain: drag
    Gain->>Graph: componentPropertyChanged (value)
    Graph->>Binding: mark dirty and flush
    Binding->>Gain: findProperty (value)
    Binding->>Label: setProperty (text)
    Label->>Graph: componentPropertyChanged (text)
    Note over Graph,Label: Written by its own binding, so it stays.<br/>A write from anywhere else drops the binding.
```

The same change notification reaches the `StyleContext`, which restyles when a
selector watches that property. A two-way link made with `link` copies changes
in both directions and survives writes.

## Documents

The builder turns the declarations of a document into the pieces above.

```mermaid
flowchart LR
    subgraph appSide [Application]
        provider["BindingProvider<br/>DataTreeBindingProvider<br/>AudioParameterBindingProvider"]:::ext
        callback["Action callback"]:::ext
    end

    subgraph builderSide [YuiBuilder]
        tokens["Root type info<br/>tokens as inherited properties"]
        composite["Type info per<br/>component block"]
        model["BindingModel<br/>provider as Component"]
        handler["Signal handler<br/>action (...), set (...), edit (...) or root.sig (...)"]
    end

    subgraph treeSide [Component tree]
        root["Document root"]:::self
        instance["Composite instance<br/>for example a ColumnComponent"]:::self
        linked["Linked component"]:::self
    end

    provider -- setModel --> model
    callback -- setAction --> handler
    tokens -- setTypeInfo --> root
    composite -- setTypeInfo --> instance
    model <-->|two-way link| linked
    linked -- "ComponentSignal<br/>onValueChanged" --> handler
    handler -- "set" --> model

    classDef self fill:#005aff,color:#fff,stroke:#003db3;
    classDef ext fill:#f3f4f6,color:#374151,stroke:#9ca3af,stroke-dasharray:4 3;
```

- A `component Name : Base` block becomes a type info derived from the base. An
  instance is a plain component of the base class carrying that type info, so
  selectors, drawings and bindings see its extra properties like built-in ones.
- Tokens become inherited properties of the document root, so any expression
  below it can read them by name.
- A `BindingModel` wraps a `BindingProvider` as a component whose state-backed
  properties forward to the provider. `model.cutoff` then reads like any other
  property in bindings, drawings and stylesheets, and `<=>` reuses the graph's
  links. Drags on linked components open and close the provider's gestures, and
  any other change is a gesture of its own.
- A property named after a signal connects a handler. When the signal fires, the
  handler runs document actions, sets properties of components and models or
  emits signals declared by composites, reading the signal's arguments through
  the names it gives them. `changed property:` handlers run the same way when a
  property changes: the builder keeps a `ComponentListener` for each.
- An element written with `custom` is created by a factory of the application
  set on the builder, by its name or its ID, in place of the factory of its
  type info, and is then any other component of that type. With no factory a
  component of the type stands in for it, which a tool paints with the
  `placeholder` drawing.
- The signals of the pointer, the gestures, the keys and the drops are declared
  by the type info of `Component`, so every type has them. A component keeps
  their handlers in a `ComponentInputSignals`, made for the first one
  connected, and tells it each event before handling it itself: a handler
  taking the event has the component skip what it does. See
  [Input and behavior](input.md).
- An `edit (...)` call opens the one `YuiValueEditor` of the builder over a
  component, inside the document root: the `InPlaceTextEditor` of
  `yup_gui_widgets` when that module is linked, or the one the application
  gives with `setValueEditor`. The text it opens with and the value of
  what is typed come from the expressions of the call, else from the provider
  of the model the property is linked to, which `BindingGraph::findLinkedModel`
  finds through the aliases between the two.
- The elements of a [3D scene](scenes.md) are component types too, declared by
  `yup_renderer` and registered by `registerYuiComponentTypes()` when the
  application links it. The builder creates them as it creates widgets, and
  each one stands for an entity of the `Scene` its `Scene3D` shows, so
  bindings, stylesheets and reloads reach 3D objects with no machinery of their
  own.
- Components reach the document they were built by through
  `ComponentDocument`, the interface of `yup_gui` that `YuiDocument`
  implements: `ComponentDocument::findFor (component)` finds it, to read the
  files next to it, to listen to its reloads and to report problems where they
  are written. A load forgets the problems reported before it and changes
  `getLoadGeneration()`, which a component compares to report again what is
  still wrong. This is how the 3D elements and `ImageComponent` work with
  documents without depending on `yup_gui_markup`.

## See also

- [Complete UIs in `.yui`](documents.md) - the document API, tokens,
  composites, handlers and models.
- [Reactive bindings](reactivity.md) - bindings and links in practice.
- [The `.yui` language](language.md) - the syntax of every block.
- [Stylesheets](styles.md) - selectors, the cascade and palettes in practice.
- [Data-driven drawing](drawing.md) - the drawing language and its scopes.
- [Component styling](../component-styling.md) - the property model, palettes and
  `ComponentStyle`.
- [Component Layout](../component-layout.md) - the layout algorithms behind the
  containers.

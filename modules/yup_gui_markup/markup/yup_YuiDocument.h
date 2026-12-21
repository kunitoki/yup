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

#pragma once

namespace yup
{

class YuiLoader;

//==============================================================================
/**
    A user interface loaded from `.yui` text.

    The document parses the text with its imports (see YuiParser), builds the stylesheet
    of its `style` and `palette` blocks (see StyleSheet), creates the components (see
    YuiBuilder) and attaches the stylesheet to the root, which is then ready to be added to
    a parent or a window.

    Loading again updates the interface in place: the loaded tree is patched with YuiTreeDiff
    and rebuilt, so the components whose elements are still there are kept, with their
    pointers and their state (see YuiBuilder::build). When the text has an error, its
    stylesheet is invalid or its components can't be created, the interface already loaded
    is kept unchanged, so that a live editor keeps showing the last good version. Values
    which can't be applied don't make loading fail: they are reported by @ref getDiagnostics,
    with the line and column they were written at, and so are the style problems met later,
    such as a `:hover` rule with an invalid value (see Listener::documentDiagnosed). With an
    UndoManager set, each successful load is an undoable transaction, except the load of the
    document that is loaded already, which only reads again what it reads from other files.

    The other files the interface refers to, such as the source of a shader or a model, are read
    through the document with @ref readAsset, so that they come from where its text does: a folder,
    embedded resources or the unsaved texts of an editor (see YuiLoader).

    @code
    YuiDocument document;
    document.setModel ("params", paramsProvider);
    document.setAction ("reset", [this] (const Array<var>&) { reset(); });

    if (document.loadFromString (text).wasOk())
        addAndMakeVisible (*document.getRoot());

    if (auto* cutoff = document.findById<Slider> ("cutoff"))
        cutoff->setSkewFactor (0.5);
    @endcode

    @see YuiBuilder, YuiParser, StyleSheet, ComponentDocument
*/
class YUP_API YuiDocument : public ComponentDocument
{
public:
    //==============================================================================
    /** Creates an empty document. */
    YuiDocument();

    /** Destroys the document and every component it created. */
    ~YuiDocument() override;

    //==============================================================================
    /** Creates a DataTreeSchema describing the `.yui` document grammar and all registered component types. */
    static DataTreeSchema::Ptr createSchema();

    //==============================================================================
    /** Parses `.yui` text and loads the interface it describes.

        @param text           The `.yui` text.
        @param resolveImport  Returns the text of each imported path, or null when the text
                              imports nothing.

        @returns A failure when the text, its stylesheet or its components are invalid.
    */
    Result loadFromString (const String& text, YuiParser::ImportResolver resolveImport = nullptr);

    /** Loads the outcome of a parse, as @ref loadFromString loads the one it makes.

        This is for the code parsing the text itself, as YuiLoader does to tell the parser the
        path of the main file.

        @param parsed  The outcome of YuiParser::parse. When it has errors, they become the
                       diagnostics of the document and the load fails, which keeps the
                       interface loaded before.

        @returns A failure when the text has errors, or when its stylesheet or its components
                 are invalid.
    */
    Result load (const YuiParser::ParseResult& parsed);

    /** Loads the interface of an already parsed document.

        @param document   A `yui` document, as returned by YuiParser.
        @param sourceMap  Where the elements of the document were written, as returned by
                          YuiParser, which gives the diagnostics their line and column.

        @returns A failure when the stylesheet or the components are invalid.
    */
    Result load (const DataTree& document, const DataTreeSourceMap& sourceMap = {});

    /** Destroys the interface. Actions, models, initializers and factories are kept. */
    void clear();

    /** Sets the base directory used to resolve relative asset paths in components and drawings. */
    void setBaseDirectory (const File& directory) { builder.setBaseDirectory (directory); }

    /** Returns the base directory used to resolve relative asset paths in components and drawings. */
    const File& getBaseDirectory() const noexcept override { return builder.getBaseDirectory(); }

    /** Records each successful load as a transaction of an undo manager, or stops when null.

        Undoing a load loads the previous document again, in place. Loading the document that
        is loaded already, the same elements written at the same places, records nothing and
        keeps what can be redone: it is how the files the document reads are read again. The
        undo manager must outlive the document or be removed first; the transactions of a
        destroyed document do nothing.
    */
    void setUndoManager (UndoManager* undoManagerToUse) noexcept { undoManager = undoManagerToUse; }

    //==============================================================================
    /** Returns the bytes of a file the document refers to, or nothing when it can't be read. */
    using AssetReader = std::function<std::optional<MemoryBlock> (const String& path)>;

    /** Sets the function reading the files the document refers to, or removes it when null.

        These are the files read with @ref readAsset, such as the source of a shader or a model. A
        reader serves them from somewhere else than a folder: a YuiLoader sets its own on the document
        it fills, to read embedded resources and the unsaved texts of an editor, and removes it when
        it is destroyed unless another reader has replaced it. Runtime PageSlot documents and
        their imports must be within the base directory or supplied by the reader.
        A reader accepting an external path should check
        it against the application's allowed sources before returning its bytes.

        @param newReader  Receives the path given to @ref readAsset, and returns nothing for a path
                          it doesn't have, which is then read from its file.
    */
    void setAssetReader (AssetReader newReader)
    {
        assetReader = std::move (newReader);
        assetLoader = nullptr;
    }

    /** Returns the bytes of a file the document refers to, or nothing when it can't be read.

        The asset reader is asked first, when there is one (see @ref setAssetReader). With no reader,
        and for a path the reader returns nothing for, the file is read: an absolute path as it is, a
        relative one from the base directory (see @ref setBaseDirectory), or from the working directory
        when the base directory doesn't have the file or isn't set.

        @param path  The path of the file, as written in the document. An empty path gives nothing.

        @see readAssetFor, getAssetFile
    */
    std::optional<MemoryBlock> readAsset (const String& path) const override;

    /** Returns the file on disk an asset path stands for, without reading it.

        This is for what has to follow the references a file makes to the ones next to it, such as a
        `.gltf` naming its buffers. The path is resolved as @ref readAsset does when it reads a file.

        @param path  The path of the file, as written in the document.

        @returns The file, which may not exist, or a default File for an empty path and when assets
                 aren't the files of a folder: a relative path with an asset reader set and no base
                 directory, as in a document loaded from embedded resources.
    */
    File getAssetFile (const String& path) const override;

    /** Tells the listeners that a file the document refers to changed (see Listener::documentAssetChanged).

        This call loads nothing: what read the file reads it again when told. A YuiLoader calls
        it for the files read through it that changed, each time it reloads and while it watches
        its files, where it then loads the document again so that its diagnostics are current.
        Call it after changing what an asset reader of your own returns for a path.

        @param path  The path of the file, as it was given to @ref readAsset.
    */
    void notifyAssetChanged (const String& path);

    //==============================================================================
    /** Returns the parsed document of the interface loaded last.

        The interface follows the changes made to this tree in place: it is built again once they
        are over, from the message loop, keeping the components still described (see
        @ref applyPendingChanges). As for a load, the stylesheet is kept when what it reads of the
        document is unchanged, so what it runs goes on. A change that adds, removes or moves an
        element leaves the problems listed afterwards without a line and a column, until a text
        is loaded again, and has the stylesheet made again with each change until then.
    */
    const DataTree& getTree() const noexcept { return tree; }

    /** Returns the root component, or nullptr if nothing is loaded. */
    Component* getRoot() const noexcept override { return builder.getRoot(); }

    /** Returns the component with the given ID, or nullptr (see YuiBuilder::findById). */
    Component* findById (const String& id) const { return builder.findById (id); }

    /** Returns the component with the given ID and type, or nullptr. */
    template <class T>
    T* findById (const String& id) const
    {
        return builder.findById<T> (id);
    }

    /** Returns the type info of a type declared by the document or registered, or nullptr. */
    const ComponentTypeInfo* findTypeInfo (const Identifier& typeName) { return builder.findTypeInfo (typeName); }

    //==============================================================================
    /** Registers the function run by `action ("name", ...)` handlers (see YuiBuilder::setAction). */
    void setAction (const String& name, YuiBuilder::Action action);

    /** Sets the function run by the handlers calling an action no function is registered for (see YuiBuilder::setFallbackAction). */
    void setFallbackAction (YuiBuilder::FallbackAction action);

    /** Reads a native DataTree from a parsed JSON or YAML models file.

        The root must have type `models`. Each immediate child is a model whose type
        is its unique binding name. Root properties are reserved for editor metadata.
        Pass a child to a DataTreeBindingProvider and keep the provider alive while
        the document uses it. Returns a failure for malformed or ambiguous trees.

        @see setModel, DataTree::fromJson
    */
    static ResultValue<DataTree> parseModels (const var& data);

    /** Makes the values of a provider available as `name.property` (see YuiBuilder::setModel).

        Set models before loading: they are seen by the interfaces loaded afterwards.
    */
    void setModel (const String& name, BindingProvider& provider);

    /** Removes a model, dropping the bindings and links made to it. */
    void removeModel (const String& name);

    /** Sets the function setting up every component of a type the document creates, or removes it when null.

        This is how a component is given what a document can't write, such as the state it shows,
        each time a load creates it (see YuiBuilder::setInitializer). It can be set before or after loading.

        @code
        document.setInitializer<MidiKeyboardComponent> ([this] (MidiKeyboardComponent& keyboard)
        {
            keyboard.setState (&processor.getKeyboardState());
        });
        @endcode
    */
    template <class ComponentType>
    void setInitializer (YuiBuilder::Initializer<ComponentType> initializer)
    {
        builder.setInitializer<ComponentType> (std::move (initializer));
    }

    /** Sets the function setting up the components of a type that have a given ID, or removes it when null.

        It runs after the initializers of the type that name no ID (see YuiBuilder::setInitializer).
    */
    template <class ComponentType>
    void setInitializer (const String& id, YuiBuilder::Initializer<ComponentType> initializer)
    {
        builder.setInitializer<ComponentType> (id, std::move (initializer));
    }

    /** Sets the function creating the components written with `custom: name;`, or removes it when null.

        This is how a document holds a component only the application can create, written as the
        type it derives from (see YuiBuilder::setFactory). Set it before loading: one set later is
        used by the next load.

        @code
        document.setFactory ("Scope", [this] { return std::make_unique<ScopeComponent> (processor); });
        @endcode
    */
    void setFactory (const String& customName, YuiBuilder::Factory factory) { builder.setFactory (customName, std::move (factory)); }

    /** Sets the function creating the custom component written with a given ID, or removes it when null.

        It wins over the function of the name the element is written with (see YuiBuilder::setFactoryForId).
    */
    void setFactoryForId (const String& id, YuiBuilder::Factory factory) { builder.setFactoryForId (id, std::move (factory)); }

    /** Sets what the `edit (...)` calls of the document type a value in (see YuiBuilder::setValueEditor).

        Set it before loading: the next load is the one telling whether `edit` can be called.
    */
    void setValueEditor (std::unique_ptr<YuiValueEditor> editor) { builder.setValueEditor (std::move (editor)); }

    /** Shows the custom components no factory creates as placeholders, from the next load on, as a
        tool previewing a document of an application it does not have (see YuiBuilder::setShowingPlaceholders).
    */
    void setShowingPlaceholders (bool shouldShow) noexcept { builder.setShowingPlaceholders (shouldShow); }

    /** Returns true when the custom components no factory creates are shown as placeholders. */
    bool isShowingPlaceholders() const noexcept { return builder.isShowingPlaceholders(); }

    /** Applies, now, the changes waiting for the message loop (see YuiBuilder::applyPendingChanges).

        These are the changes made in place to the tree of the document (see @ref getTree) and the
        ranges of the `repeat` blocks that changed: the interface is built again for them once
        they are over, and the listeners are told as for a load. The message loop does it by
        itself, a tool or a test with none calls this. This also processes queued machine
        transitions and page navigation after the triggering handler has returned.
    */
    void applyPendingChanges();

    //==============================================================================
    /** Returns the problems met by the last load and by the styling or bindings of its interface since.

        A failed parse leaves its error as the only entry. Each problem is listed once, with
        the line and column it was written at when known.
    */
    const std::vector<DataTreeDiagnostic>& getDiagnostics() const noexcept { return diagnostics; }

    /** Returns the builder that created the components, to read what it built: the element a
        component came from (see YuiBuilder::findElementFor), the component of an element and
        the bindings.

        What changes the builder goes through the document: @ref setAction, @ref setModel,
        @ref setInitializer, @ref setFactory, @ref reportDiagnostic and @ref getBindings.
    */
    const YuiBuilder& getBuilder() const noexcept { return builder; }

    /** Returns the bindings keeping the properties of the interface up to date, where they can
        be inspected, removed or added (see BindingGraph).

        Each load makes them again, and so does each time the interface is built again: a
        binding added here lasts until then.
    */
    BindingGraph& getBindings() noexcept { return builder.getBindings(); }

    /** Returns the source map of the document loaded last, or nullptr.

        The map turns an element or a property of the tree into the line and column it was
        written at, which is how a development tool jumps from a component to its markup.

        Each load gives another map. So does each time the interface is built again for a
        change of the tree that keeps the stylesheet (see @ref getTree). What tells a component
        that the problems listed so far are forgotten is @ref getLoadGeneration.
    */
    std::shared_ptr<const DataTreeSourceMap> getSourceMap() const noexcept override { return sourceMap; }

    /** Returns the resolver finding the components and the models of the document (see YuiBuilder::getComponentResolver).

        It finds those of the interface loaded at the time it is called, and must not be called
        once the document is destroyed.
    */
    DrawingScope::ComponentResolver getComponentResolver() const override { return builder.getComponentResolver(); }

    /** Adds a problem to the diagnostics, as the ones the bindings meet after a load are.

        This is how a component tells what is wrong with one of its values. Nothing is added while
        the document loads, nor after a load that failed.

        What is added is forgotten by the next load, and the next time the interface is built
        again for a change of the tree (see @ref getTree). Once one of them succeeds,
        @ref getLoadGeneration is another number, for the component to tell again what is still
        wrong.

        @param diagnostic  The problem, located with the source map of the document.
        @param subject     The component the problem is about, or nullptr. A diagnostic with no
                           element is given the one the component was built from.
    */
    void reportDiagnostic (DataTreeDiagnostic diagnostic, const Component* subject = nullptr) override;

    /** Returns the stylesheet built from the document, or nullptr when it declares no style.

        The sheet gives the rules styling the interface, which a development tool walks to show
        why a component looks the way it does.
    */
    StyleSheet::Ptr getStyleSheet() const noexcept { return styleSheet; }

    //==============================================================================
    /** Returns the document that built @p component, or the closest ancestor of it, or nullptr.

        Development tools pick a component on screen and need to know whether it came from markup
        before deciding where an edit should be written. The search walks up the parents, so a
        child added in code to a component built from a document reports that document.

        @param component The component to look up.
    */
    static YuiDocument* findDocumentFor (const Component* component);

    //==============================================================================
    /** Receives the loads of a document. */
    class YUP_API Listener
    {
    public:
        virtual ~Listener() = default;

        /** Called after each load, successful or not, including the loads of undo and redo.

            A failed load keeps the interface loaded before, so the root may be unchanged, or
            null when nothing was loaded yet.

            It is also called each time the interface was built again without a load, for a
            change made to the tree of the document or to the range of a `repeat` (see
            YuiDocument::applyPendingChanges), with the result of that build. The builds made
            after a load that failed tell the failure of the load again, as its problems are
            still the ones listed.
        */
        virtual void documentLoaded (YuiDocument& document, const Result& result) = 0;

        /** Called when a problem is met after a load, and added to the diagnostics.

            This happens when a rule starts matching later, such as a `:hover` rule with an
            invalid value. The problems met while loading, or while the interface is built
            again, are reported by documentLoaded.
        */
        virtual void documentDiagnosed (YuiDocument& document, const DataTreeDiagnostic& diagnostic) {}

        /** Called when a file the document refers to changed, for what read it to read it again.

            Telling it does not load the document again (see YuiDocument::notifyAssetChanged): a
            YuiLoader watching the file does that next.

            @param path  The path of the file, as it was given to YuiDocument::readAsset.
        */
        virtual void documentAssetChanged (YuiDocument& document, const String& path) {}
    };

    /** Adds a listener, which must be removed before it is destroyed. */
    void addListener (Listener* listener) { listeners.add (listener); }

    /** Removes a listener. */
    void removeListener (Listener* listener) { listeners.remove (listener); }

    using ComponentDocument::addListener;
    using ComponentDocument::removeListener;

private:
    //==============================================================================
    friend class YuiPageSlot;
    friend class YuiLoader;
    class LoadAction;

    // A stylesheet with the copy of the document it reads
    struct Style
    {
        StyleSheet::Ptr sheet;
        DataTree source;
    };

    Result loadTree (const DataTree& document, const std::shared_ptr<const DataTreeSourceMap>& map);
    Result buildTree (const DataTree& document, const std::shared_ptr<const DataTreeSourceMap>& map);
    Result handleLiveTreeMutation();
    Result handleRangeChange();
    const DataTreeSchema* getGrammarSchema();
    std::optional<Style> readStyle (const DataTree& document, const std::shared_ptr<const DataTreeSourceMap>& map, bool canKeep);
    void attachStyleContext (Component& root);
    Result fail (const String& message);
    void resetState();
    Result notifyLoaded (Result result);
    void report (const std::shared_ptr<const DataTreeSourceMap>& map, const DataTreeDiagnostic& diagnostic);

    YuiBuilder builder;
    DataTree tree;
    std::shared_ptr<const DataTreeSourceMap> sourceMap;
    StyleSheet::Ptr styleSheet;
    DataTree styleSource;
    DataTreeSchema::Ptr grammarSchema;
    std::vector<DataTreeDiagnostic> diagnostics;
    AssetReader assetReader;
    WeakReference<YuiDocument> parentDocument;
    String pagePath;
    std::map<String, String> pageAssets;
    YuiLoader* assetLoader = nullptr;
    UndoManager* undoManager = nullptr;
    bool isLoading = false;
    bool lastLoadSucceeded = false;
    ListenerList<Listener> listeners;

    YUP_DECLARE_WEAK_REFERENCEABLE (YuiDocument)
    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (YuiDocument)
};

} // namespace yup

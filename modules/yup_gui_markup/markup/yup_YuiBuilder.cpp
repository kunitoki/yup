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

namespace yup
{

#if YUP_MODULE_AVAILABLE_yup_gui_code
// Defined by yup_gui_code: declared here rather than including that module for one function
YUP_API void registerGuiCodeComponentTypes();
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_dialogs
// Defined by yup_gui_dialogs: declared here rather than including that module for one function
YUP_API void registerGuiDialogsComponentTypes();
#endif

#if YUP_MODULE_AVAILABLE_yup_renderer
// Defined by yup_renderer: declared here rather than including that module for one function
YUP_API void registerSceneComponentTypes();
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_gui
// Defined by yup_audio_gui: declared here rather than including that module for one function
YUP_API void registerAudioGuiComponentTypes();
#endif

void registerYuiComponentTypes()
{
    registerBuiltInComponentTypes();

    static std::once_flag pagesOnce;
    std::call_once (pagesOnce, [] { ComponentTypeRegistry::getInstance().registerDefaultType (YuiPageSlot::getClassTypeInfo()); });

#if YUP_MODULE_AVAILABLE_yup_gui_widgets
    static std::once_flag widgetsOnce;
    std::call_once (widgetsOnce, registerGuiWidgetsComponentTypes);
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_code
    static std::once_flag codeOnce;
    std::call_once (codeOnce, registerGuiCodeComponentTypes);
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_dialogs
    static std::once_flag dialogsOnce;
    std::call_once (dialogsOnce, registerGuiDialogsComponentTypes);
#endif

#if YUP_MODULE_AVAILABLE_yup_renderer
    static std::once_flag once;
    std::call_once (once, registerSceneComponentTypes);
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_gui
    static std::once_flag audioOnce;
    std::call_once (audioOnce, registerAudioGuiComponentTypes);
#endif
}

namespace
{

const Identifier idProperty ("id");
const Identifier classProperty ("class");
const Identifier paletteProperty ("palette");
const Identifier drawingProperty ("drawing");
const Identifier customProperty ("custom");
const Identifier placeholderProperty ("placeholder");
const Identifier repeatType ("repeat");
const Identifier conditionType ("if");
const Identifier childrenType ("children");

// What makes the components it holds a number of times: a repeat, and a condition, which makes them once or not at all
bool isRepeatedBlock (const DataTree& element)
{
    return element.getType() == repeatType || element.getType() == conditionType;
}

// What paints the stand-in of a custom component that names no placeholder: a box showing the name it stands for
constexpr const char* defaultPlaceholderName = "CustomPlaceholder";
constexpr const char* defaultPlaceholderText = R"yui(
drawing CustomPlaceholder {
    property custom: string = "";

    rect { bounds: bounds.reduced (1); cornerRadius: 4; fill: palette.surface; stroke: palette.outline; strokeWidth: 1; dash: dash (4, 3); }
    text { bounds: bounds.reduced (4); text: custom; fill: palette.textMuted; }
}
)yui";

constexpr int maxRepeatedComponents = 1024;
constexpr int maximumRangePasses = 8;

// A value as the text it is edited with: a number has the zeros it ends with dropped
String toEditedText (const var& value)
{
    if (! value.isDouble())
        return value.toString();

    const auto text = String (static_cast<double> (value), 6).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");

    return text == "-0" ? String ("0") : text;
}

// The number a text starts with, as "440 Hz" does, or nothing when it starts with none
std::optional<double> readLeadingNumber (const String& text)
{
    const auto trimmed = text.trimStart();

    if (! trimmed.initialSectionContainingOnly ("+-.0123456789").containsAnyOf ("0123456789"))
        return std::nullopt;

    return trimmed.getDoubleValue();
}

// The provider of the model a property is linked to, with the name it knows the property by
std::pair<BindingProvider*, Identifier> findLinkedProvider (const BindingGraph& bindings, const Component& component, const Identifier& property)
{
    if (const auto linked = bindings.findLinkedModel (component, property))
        return { linked->model->getProvider(), linked->property };

    return {};
}

// The text a property is edited with: the one its model shows the value with, else the value
String readEditedText (const BindingGraph& bindings, const Component& component, const Identifier& property)
{
    if (const auto [provider, name] = findLinkedProvider (bindings, component, property); provider != nullptr)
        if (const auto text = provider->getTextForValue (name, provider->getValue (name)))
            return *text;

    return toEditedText (component.getProperty (property));
}

// The value a text typed for a property stands for: the one its model reads from it, else the number it starts
// with, or the text itself for a string. Nothing for a text with no number to read
var readEditedValue (const BindingGraph& bindings, const Component& component, const Identifier& property, ComponentProperty::Type type, const String& text)
{
    if (const auto [provider, name] = findLinkedProvider (bindings, component, property); provider != nullptr)
        if (const auto value = provider->getValueForText (name, text))
            return *value;

    if (type == ComponentProperty::Type::string)
        return text;

    const auto number = readLeadingNumber (text);

    if (! number.has_value())
        return {};

    return type == ComponentProperty::Type::integer ? var (roundToInt (*number)) : var (*number);
}

#if YUP_MODULE_AVAILABLE_yup_gui_widgets
// The value editor a builder comes with: the InPlaceTextEditor of yup_gui_widgets
class InPlaceValueEditor final : public YuiValueEditor
{
public:
    void open (Component& anchor, const String& text, Component* parent, Commit onCommit) override
    {
        editor.onCommit = std::move (onCommit);
        editor.open (anchor, text, parent);
    }

    void close() override { editor.close(); }

private:
    InPlaceTextEditor editor;
};
#endif

// Where an element is in its document, as the indices leading to it from the root
String makeElementKey (const DataTree& element)
{
    String key;

    for (auto node = element; node.getParent().isValid(); node = node.getParent())
        key = String (node.getParent().indexOf (node)) + (key.isEmpty() ? String() : "_" + key);

    return key;
}

Identifier makeOptionalIdentifier (const var& value)
{
    const auto text = value.toString();
    return text.isNotEmpty() ? Identifier (text) : Identifier();
}

// The names an `id` or a `class` is written with: a bare name, or the ones in a string, separated by spaces or commas.
// Nothing when the value is not that, as an expression isn't
std::optional<StringArray> readNames (const String& value)
{
    const auto text = value.trim();

    auto names = StringArray::fromTokens (text.unquoted(), " ,", "");
    names.removeEmptyStrings();

    if (! text.isQuotedString() && names.size() > 1)
        return std::nullopt;

    for (const auto& name : names)
        if (! Identifier::isValidIdentifier (name))
            return std::nullopt;

    return names;
}

DataTree findElementById (const DataTree& element, const String& id)
{
    if (detail::getYuiElementId (element) == id)
        return element;

    for (const auto& child : element)
    {
        if (! detail::isYuiComponentElement (child))
            continue;

        if (auto found = findElementById (child, id); found.isValid())
            return found;
    }

    return {};
}

// What a component kept from the pass before is found by: the element it was made from, its parent and its turn
std::size_t hashRecord (const DataTree& element, const Component* parent, const String& turn)
{
    auto hash = std::hash<DataTree>() (element);
    hash = hash * 31 + std::hash<const Component*>() (parent);
    return hash * 31 + turn.hash();
}

// The names of the properties a type declares, in the order it declares them, bases first
std::vector<Identifier> findDeclarationOrder (const ComponentTypeInfo& type)
{
    std::vector<const ComponentTypeInfo*> chain;

    for (const auto* info = &type; info != nullptr; info = info->getBaseTypeInfo())
        chain.push_back (info);

    std::vector<Identifier> names;

    for (auto info = chain.rbegin(); info != chain.rend(); ++info)
        for (const auto& property : (*info)->getOwnProperties())
            names.push_back (property.name);

    return names;
}

std::size_t declarationRankOf (const std::vector<Identifier>& order, const Identifier& name)
{
    if (const auto declared = std::find (order.begin(), order.end(), name); declared != order.end())
        return static_cast<std::size_t> (declared - order.begin());

    if (name == paletteProperty)
        return std::numeric_limits<std::size_t>::max() - 2;

    if (name == drawingProperty)
        return std::numeric_limits<std::size_t>::max() - 1;

    return std::numeric_limits<std::size_t>::max();
}

ComponentProperty makeDeclaredProperty (const DataTree& declaration, bool isInherited)
{
    const auto typeName = declaration.getProperty ("type").toString();
    const auto type = ComponentProperty::getTypeFromName (typeName);

    var defaultValue;

    if (type == ComponentProperty::Type::array)
        defaultValue = var (Array<var>());
    else if (type == ComponentProperty::Type::drawing)
        defaultValue = var (String());
    else
        DrawingScope::withExpressionType (type, [&] (auto tag)
        {
            defaultValue = VariantConverter<typename decltype (tag)::type>::toVar ({});
        });

    return ComponentProperty {
        .name = makeOptionalIdentifier (declaration.getProperty ("name")),
        .type = type,
        .elementType = ComponentProperty::getElementTypeFromName (typeName),
        .defaultValue = defaultValue,
        .isInherited = isInherited
    };
}

} // namespace

//==============================================================================

struct YuiBuilder::TreeWatcher final : DataTreeListener
{
    explicit TreeWatcher (YuiBuilder& ownerToUse)
        : owner (ownerToUse)
    {
    }

    ~TreeWatcher() override
    {
        detachAll();
    }

    void resetRoot (const DataTree& root)
    {
        detachAll();

        if (! root.isValid())
            return;

        watchedRoot = root;
        attachSubtree (watchedRoot);
    }

    void detachAll()
    {
        for (auto& node : watchedNodes)
            if (node.isValid())
                node.removeListener (this);

        watchedNodes.clear();
        watchedRoot = {};
        hasStructureChanged = false;
    }

    void propertyChanged (DataTree&, const Identifier&) override { handleMutation (false); }
    void childAdded (DataTree&, DataTree&) override { handleMutation (true); }
    void childRemoved (DataTree&, DataTree&, int) override { handleMutation (true); }
    void childMoved (DataTree&, DataTree&, int, int) override { handleMutation (true); }

    void attachSubtree (DataTree node)
    {
        if (! node.isValid())
            return;

        node.addListener (this);
        watchedNodes.push_back (node);

        for (int i = 0; i < node.getNumChildren(); ++i)
            attachSubtree (node.getChild (i));
    }

    void handleMutation (bool isStructural)
    {
        if (owner.ignoreTreeChanges || ! watchedRoot.isValid())
            return;

        hasStructureChanged |= isStructural;
        owner.treeMutated();
    }

    YuiBuilder& owner;
    DataTree watchedRoot;
    std::vector<DataTree> watchedNodes;
    bool hasStructureChanged = false;
};

//==============================================================================
/* Has the changes of the tree and of the ranges of the repeats applied once they are over. */
struct YuiBuilder::ChangeUpdater final : AsyncUpdater
{
    explicit ChangeUpdater (YuiBuilder& ownerToUse)
        : owner (ownerToUse)
    {
    }

    ~ChangeUpdater() override
    {
        cancelPendingUpdate();
    }

    void handleAsyncUpdate() override
    {
        owner.applyPendingChanges();
    }

    YuiBuilder& owner;
};

//==============================================================================
/* Has the components of a repeat made again when records are added to its list, removed from it or moved in it. */
struct YuiBuilder::ListWatcher final : BindingProvider::Listener
{
    explicit ListWatcher (YuiBuilder& ownerToUse)
        : owner (ownerToUse)
    {
    }

    ~ListWatcher() override
    {
        clear();
    }

    void watch (BindingProvider& provider)
    {
        const auto isWatched = std::any_of (watched.begin(), watched.end(), [&provider] (const auto& known)
        {
            return known.get() == std::addressof (provider);
        });

        if (isWatched)
            return;

        provider.addListener (this);
        watched.emplace_back (std::addressof (provider));
    }

    void clear()
    {
        for (const auto& provider : watched)
            if (provider != nullptr)
                provider->removeListener (this);

        watched.clear();
    }

    void bindingValueChanged (BindingProvider&, const Identifier&) override {}

    void bindingListChanged (BindingProvider&, const Identifier&) override
    {
        // A list changing while its turns are made is not what the build read: it goes over them once more
        if (owner.isBuilding)
            owner.hasListChangedWhileBuilding = true;
        else
            owner.rangeChanged();
    }

    YuiBuilder& owner;
    std::vector<WeakReference<BindingProvider>> watched;
};

//==============================================================================

YuiBuilder::YuiBuilder()
    : treeWatcher (std::make_unique<TreeWatcher> (*this))
    , changeUpdater (std::make_unique<ChangeUpdater> (*this))
    , listWatcher (std::make_unique<ListWatcher> (*this))
{
    registerYuiComponentTypes();

#if YUP_MODULE_AVAILABLE_yup_gui_widgets
    valueEditor = std::make_unique<InPlaceValueEditor>();
#endif

    bindings.onDiagnostic = [this] (Component* target, const Identifier& property, const String& message)
    {
        DataTree element;
        Identifier sourceProperty;
        String prefix;

        if (target != nullptr)
        {
            prefix = target->getTypeInfo().getTypeName().toString() + "." + property.toString() + ": ";

            if (const auto compIt = applied.find (target); compIt != applied.end())
            {
                if (const auto valIt = compIt->second.find (property); valIt != compIt->second.end())
                {
                    element = valIt->second.element;
                    sourceProperty = valIt->second.property;
                }
            }
        }

        const DataTreeDiagnostic diagnostic {
            .message = prefix + message,
            .element = element,
            .property = sourceProperty
        };

        diagnostics.push_back (diagnostic);

        if (onDiagnostic != nullptr)
            onDiagnostic (diagnostic);
    };
}

YuiBuilder::~YuiBuilder()
{
    clear();
}

//==============================================================================

Result YuiBuilder::build (const DataTree& document)
{
    const ScopedValueSetter<bool> guard (ignoreTreeChanges, true);
    const auto previousWatchedRoot = treeWatcher != nullptr ? treeWatcher->watchedRoot : DataTree();

    if (treeWatcher != nullptr)
        treeWatcher->detachAll();

    // The previous declarations stay alive until the reused components have their new types
    auto previousComposites = std::exchange (composites, {});
    auto previousPalettes = std::exchange (palettes, {});
    auto previousDrawings = std::exchange (drawings, {});
    auto previousShaders = std::exchange (shaders, {});
    auto previousDeclaredProperties = std::exchange (declaredProperties, {});
    auto previousTokens = std::exchange (tokens, {});
    auto previousTokensInfo = std::move (tokensInfo);
    auto previousFunctions = std::exchange (functions, nullptr);
    diagnostics.clear();

    auto root = document;

    if (document.getType().toString() == "yui")
    {
        collectDeclarations (document);

        root = {};

        for (const auto& element : document)
        {
            if (detail::isYuiComponentElement (element))
            {
                root = element;
                break;
            }
        }
    }

    auto checked = root.isValid() && detail::isYuiComponentElement (root)
                     ? checkTypes (root)
                     : report ("The document has no root component", document);

    std::shared_ptr<Machines> nextMachines;
    if (checked.wasOk() && document.getType() == Identifier ("yui"))
    {
        for (const auto& block : document)
        {
            if (block.getType() != Identifier ("machine"))
                continue;

            if (nextMachines == nullptr)
                nextMachines = std::make_shared<Machines> (*this);

            checked = nextMachines->add (block, *resolveType (root.getType()).getValue());
            if (checked.failed())
                break;
        }
    }

    if (checked.failed())
    {
        composites = std::move (previousComposites);
        palettes = std::move (previousPalettes);
        drawings = std::move (previousDrawings);
        shaders = std::move (previousShaders);
        declaredProperties = std::move (previousDeclaredProperties);
        tokens = std::move (previousTokens);
        tokensInfo = std::move (previousTokensInfo);
        functions = std::move (previousFunctions);

        if (treeWatcher != nullptr)
            treeWatcher->resetRoot (previousWatchedRoot);

        return checked;
    }

    const ScopedValueSetter<bool> building (isBuilding, true);
    if (machines != nullptr)
        machines->observer.clear();
    machines = std::move (nextMachines);
    if (machines != nullptr)
        for (const auto& block : document)
            if (block.getType() == Identifier ("style"))
                for (const auto& child : block)
                    if (child.getType() == Identifier ("keyframes"))
                        machines->keyframes.add (child.getProperty ("name").toString());

    const auto numDeclarationDiagnostics = static_cast<std::ptrdiff_t> (diagnostics.size());

    // What was waiting to be applied is: the tree and the ranges are read as they are now
    hasPendingTreeChange = false;
    hasPendingRangeChange = false;
    changeUpdater->cancelPendingUpdate();

    // The range of a repeat is only known once the values it reads are applied. When it is not the one its
    // components were made for, they are made again, which keeps those still described
    for (int pass = 0;; ++pass)
    {
        diagnostics.erase (diagnostics.begin() + numDeclarationDiagnostics, diagnostics.end());
        resetBindings (true);

        // The records no turn was made for the last time are no longer read by anything
        std::erase_if (recordModels, [this] (const auto& model)
        {
            return ! usedRecords.contains (model.first);
        });

        usedRecords.clear();
        listWatcher->clear();
        arrangedChildren.clear();

        for (auto& [name, model] : models)
            model->refreshProperties();

        scopes.clear();
        ranges.clear();
        lastPlaced.clear();
        standIns.clear();

        // Left behind by a build that a provider threw out of, as a Python one raising
        childrenSlots.clear();
        declarationOrders.clear();
        previousComponents = std::exchange (components, {});

        // A component kept is found by what it was made from, among the ones sharing its hash, not among them all
        previousByHash.clear();
        previousByHash.reserve (previousComponents.size());

        for (std::size_t index = 0; index < previousComponents.size(); ++index)
        {
            const auto& record = previousComponents[index];
            previousByHash.emplace_back (hashRecord (record.element, record.parent, record.turn), index);
        }

        std::sort (previousByHash.begin(), previousByHash.end());

        {
            // A container is laid out once its children are made and have their values, not at each of them
            const LayoutComponent::ScopedLayoutBatch layouts;

            auto& scope = *scopes.emplace_back (std::make_shared<Scope>());
            scope.root = &createComponent (root, nullptr, scope, {});
            applyTokens (*scope.root, scope);

            // What the code sets up comes before the values of the document, on the components that are new and on
            // the ones kept under another id, which are then given all their values again
            for (const auto& record : components)
            {
                auto& component = *record.component;

                if (record.previousId == component.getComponentID() || ! initialize (component, false))
                    continue;

                if (const auto values = applied.find (&component); values != applied.end())
                {
                    for (auto& [name, value] : values->second)
                        value.isConstant = false;
                }
            }

            // The tree exists before any value is applied, so expressions can reference any element
            applyValues (std::exchange (applied, {}));
            if (machines != nullptr)
                machines->connect (scope);

            // Children go first, so that no parent is destroyed while still holding them
            while (! previousComponents.empty())
                previousComponents.pop_back();

            previousByHash.clear();
            arrangeChildren();
        }

        if (! bindRanges())
            break;

        if (pass == maximumRangePasses)
        {
            report ("The ranges of the repeats keep changing while their components are made", root);
            break;
        }
    }

    endSuspendedPresses();
    removeUnusedRangeProperties();

    if (treeWatcher != nullptr)
        treeWatcher->resetRoot (document);

    return Result::ok();
}

void YuiBuilder::scheduleUpdate()
{
    if (! isBuilding)
        changeUpdater->triggerAsyncUpdate();
}

void YuiBuilder::applyPendingChanges()
{
    if (isBuilding || (machines != nullptr && machines->flushing))
        return;

    if (auto active = machines)
    {
        active->flush();
        if (active->lifetime.expired())
            return;
    }

    // A change of the tree is the one applied: the build it leads to makes the components of the repeats again too
    const auto hasTreeChange = std::exchange (hasPendingTreeChange, false);

    if (! hasTreeChange && ! std::exchange (hasPendingRangeChange, false))
    {
        if (pageSlots.empty())
            return;

        const auto scope = scopes.front()->weak_from_this();
        applyPages();
        if (! scope.expired())
            if (auto active = machines)
                active->flush();
        return;
    }

    changeUpdater->cancelPendingUpdate();

    // Nothing of the builder is read once a hook returns, as what it tells may destroy the builder
    if (const auto& hook = hasTreeChange ? onTreeMutated : onRangeChanged; hook != nullptr)
    {
        hook();
        return;
    }

    if (treeWatcher != nullptr && treeWatcher->watchedRoot.isValid())
    {
        const auto rootCopy = treeWatcher->watchedRoot;
        build (rootCopy);
    }
}

void YuiBuilder::treeMutated()
{
    hasPendingTreeChange = true;
    changeUpdater->triggerAsyncUpdate();
}

bool YuiBuilder::hasTreeStructureChanged() const noexcept
{
    return treeWatcher != nullptr && treeWatcher->hasStructureChanged;
}

void YuiBuilder::rangeChanged()
{
    // A range changing while its components are made is seen by the build itself
    if (isBuilding)
        return;

    hasPendingRangeChange = true;
    changeUpdater->triggerAsyncUpdate();
}

bool YuiBuilder::bindRanges()
{
    bool hasChanged = false;

    for (auto& range : ranges)
    {
        const auto bindEnd = [&] (const Identifier& name, const char* end, const var& used, ComponentProperty::Type type = ComponentProperty::Type::integer)
        {
            const auto bound = bindings.bind (*range.parent, name, range.element.getProperty (end).toString(), type, resolverFor (*range.scope), nullptr, range.scope->locals.get());

            if (bound.failed())
            {
                report (range.element.getType().toString() + "." + end + ": " + bound.getErrorMessage(), range.element, Identifier (end));
                range.parent->setProperty (name, type == ComponentProperty::Type::boolean ? var (false) : var (0));
            }

            // An end is an integer, so it only changes when the repeat has other turns to run
            watchers.push_back (std::make_unique<YuiPropertyWatcher> (*range.parent, name, [this] (const Array<var>&)
            {
                rangeChanged();
            }));

            // One that was not known is now, whatever it is: nothing, which is no value, compares equal to zero and to false
            return used.isVoid() || range.parent->getProperty (name) != used;
        };

        // A condition is a range of one turn or none, whose end is whether it holds
        if (range.element.getType() == conditionType)
        {
            hasChanged |= bindEnd (range.toName, "condition", range.usedTo, ComponentProperty::Type::boolean);
            continue;
        }

        hasChanged |= bindEnd (range.fromName, "from", range.usedFrom);
        hasChanged |= bindEnd (range.toName, "to", range.usedTo);
    }

    return std::exchange (hasListChangedWhileBuilding, false) || hasChanged;
}

void YuiBuilder::clear()
{
    if (machines != nullptr)
        machines->observer.clear();
    machines.reset();
    if (treeWatcher != nullptr)
        treeWatcher->detachAll();

    resetBindings();

    {
        // The containers go away with their children: none is laid out again for each child it loses
        const LayoutComponent::ScopedLayoutBatch layouts;

        while (! components.empty())
            components.pop_back();
    }

    applied.clear();
    scopes.clear();
    ranges.clear();
    rangeProperties.clear();
    lastPlaced.clear();
    standIns.clear();
    declarationOrders.clear();
    hasPendingTreeChange = false;
    hasPendingRangeChange = false;
    changeUpdater->cancelPendingUpdate();
    composites.clear();
    palettes.clear();
    drawings.clear();
    shaders.clear();
    declaredProperties.clear();
    tokens.clear();
    tokensInfo.reset();
    functions = nullptr;
    listWatcher->clear();
    recordModels.clear();
    usedRecords.clear();
    arrangedChildren.clear();
    arrangedParents.clear();
    diagnostics.clear();
}

/* Lets go of what the values of the document were bound with. A build keeps the presses under way: a drag is given
   its formula again by the handler that started it, and the gesture of a model stays open for the component that is
   tracked again, both ended by endSuspendedPresses() when the build made nothing for them. */
void YuiBuilder::resetBindings (bool keepsPresses)
{
    pageSlots.clear();
    if (machines != nullptr)
        machines->observer.clear();
    bindings.clear();
    bindings.clearDiagnostics();
    pending.clear();
    connections.clear();
    watchers.clear();

    if (valueEditor != nullptr)
        valueEditor->close();

    if (! keepsPresses)
        valueDrags.clear();

    for (auto& drag : valueDrags)
        drag->suspend();

    const auto stopTracking = [keepsPresses] (BindingModel& model)
    {
        if (keepsPresses)
            model.suspendGestureTracking();
        else
            model.stopTrackingGestures();
    };

    for (auto& [name, model] : models)
        stopTracking (*model);

    for (auto& [record, model] : recordModels)
        stopTracking (*model);
}

void YuiBuilder::endSuspendedPresses()
{
    std::erase_if (valueDrags, [] (const auto& drag)
    {
        return drag->isFinished() || drag->isSuspended();
    });

    for (auto& [name, model] : models)
        model->endSuspendedGestures();

    for (auto& [record, model] : recordModels)
        model->endSuspendedGestures();
}

/* The ends of a range are kept on its parent under a name telling the turn it is in, as the record of a list: the
   ones this build did not read are of turns that are gone. */
void YuiBuilder::removeUnusedRangeProperties()
{
    std::set<std::pair<const Component*, const void*>> used;
    std::vector<std::pair<WeakReference<Component>, Identifier>> kept;

    for (const auto& range : ranges)
    {
        for (const auto& name : { range.fromName, range.toName })
            if (name.isValid() && used.emplace (range.parent, name.getCharPointer().getAddress()).second)
                kept.emplace_back (range.parent, name);
    }

    for (const auto& [parent, name] : std::exchange (rangeProperties, std::move (kept)))
        if (auto* component = parent.get(); component != nullptr && ! used.contains ({ component, name.getCharPointer().getAddress() }))
            component->removeProperty (name);
}

//==============================================================================

Component* YuiBuilder::getRoot() const noexcept
{
    return components.empty() ? nullptr : components.front().component.get();
}

Component* YuiBuilder::findById (const String& id) const
{
    if (scopes.empty())
        return nullptr;

    const auto& ids = scopes.front()->ids;
    const auto found = ids.find (id);
    return found != ids.end() ? found->second : nullptr;
}

const ComponentTypeInfo* YuiBuilder::findTypeInfo (const Identifier& typeName)
{
    const auto resolved = resolveType (typeName);
    return resolved.wasOk() ? resolved.getValue() : nullptr;
}

DataTree YuiBuilder::findElementFor (const Component* component) const
{
    if (component == nullptr)
        return {};

    for (const auto& record : components)
    {
        if (record.component.get() == component)
            return record.element;
    }

    return {};
}

Component* YuiBuilder::findComponentFor (const DataTree& element) const
{
    if (! element.isValid())
        return nullptr;

    for (const auto& record : components)
    {
        if (record.element == element)
            return record.component.get();
    }

    return nullptr;
}

//==============================================================================

void YuiBuilder::setAction (const String& name, Action action)
{
    if (action != nullptr)
        actions[name] = std::move (action);
    else
        actions.erase (name);
}

void YuiBuilder::setFallbackAction (FallbackAction action)
{
    fallbackAction = std::move (action);
}

void YuiBuilder::invokeAction (const String& name, const Array<var>& arguments)
{
    if (const auto found = actions.find (name); found != actions.end())
    {
        const auto action = found->second;
        action (arguments);
    }
    else if (fallbackAction != nullptr)
    {
        const auto action = fallbackAction;
        action (name, arguments);
    }
}

void YuiBuilder::setModel (const String& name, BindingProvider& provider)
{
    models[name] = std::make_unique<BindingModel> (provider);
    for (const auto& component : pageSlots)
        if (auto* slot = component.get())
            static_cast<YuiPageSlot*> (slot)->updateModel (name, &provider);
}

void YuiBuilder::removeModel (const String& name)
{
    models.erase (name);
    for (const auto& component : pageSlots)
        if (auto* slot = component.get())
            static_cast<YuiPageSlot*> (slot)->updateModel (name, nullptr);
}

void YuiBuilder::setComponentInitializer (ComponentInitializer initializer)
{
    std::erase_if (initializers, [&] (const ComponentInitializer& other)
    {
        return other.type == initializer.type && other.id == initializer.id;
    });

    if (initializer.function == nullptr)
        return;

    const auto& added = initializers.emplace_back (std::move (initializer));

    // The components built already are set up as the ones made later will be: after an initializer of the type,
    // the ones of their id run again to keep the last word
    for (const auto& record : components)
    {
        auto& component = *record.component;

        if (added.id.isNotEmpty() && added.id != component.getComponentID())
            continue;

        if (added.function (component) && added.id.isEmpty())
            initialize (component, true);
    }
}

void YuiBuilder::setFactory (const String& customName, Factory factory)
{
    if (factory != nullptr)
        factories[customName] = std::make_shared<const Factory> (std::move (factory));
    else
        factories.erase (customName);
}

void YuiBuilder::setFactoryForId (const String& id, Factory factory)
{
    if (factory != nullptr)
        idFactories[id] = std::make_shared<const Factory> (std::move (factory));
    else
        idFactories.erase (id);
}

void YuiBuilder::setValueEditor (std::unique_ptr<YuiValueEditor> editor)
{
    if (valueEditor != nullptr)
        valueEditor->close();

    valueEditor = std::move (editor);
}

// The name an element leaves its component to the application with, empty when it does not
String YuiBuilder::readCustomName (const DataTree& element)
{
    if (! element.hasProperty (customProperty))
        return {};

    const auto names = readNames (element.getProperty (customProperty).toString());

    if (names.has_value() && names->size() == 1)
        return (*names)[0];

    report (element.getType().toString() + ".custom: expected a name, such as Scope", element, customProperty);
    return {};
}

// The factory of the id of a custom element, else the one of its name
YuiBuilder::FactoryPtr YuiBuilder::findFactory (const DataTree& element, const String& customName) const
{
    if (const auto found = idFactories.find (detail::getYuiElementId (element)); found != idFactories.end())
        return found->second;

    const auto found = factories.find (customName);
    return found != factories.end() ? found->second : nullptr;
}

// The drawing painting the stand-in of a custom element: the one it names, else the one of the builder
String YuiBuilder::findPlaceholder (const DataTree& element)
{
    if (element.hasProperty (placeholderProperty))
        return element.getProperty (placeholderProperty).toString();

    if (! placeholderDocument.isValid())
        placeholderDocument = YuiParser::parse (defaultPlaceholderText).document;

    jassert (placeholderDocument.isValid());

    // A drawing the document declares under the name is the one used
    drawings.try_emplace (defaultPlaceholderName, placeholderDocument.getChildWithName ("drawing"));
    return defaultPlaceholderName;
}

bool YuiBuilder::initialize (Component& component, bool onlyWithId) const
{
    bool hasRun = false;

    // The initializers of an id run after the others, whatever the order they were set in
    for (const auto withId : { false, true })
    {
        if (onlyWithId && ! withId)
            continue;

        for (const auto& initializer : initializers)
        {
            if (initializer.id.isNotEmpty() == withId && (! withId || initializer.id == component.getComponentID()))
                hasRun = initializer.function (component) || hasRun;
        }
    }

    return hasRun;
}

//==============================================================================

void YuiBuilder::collectStyleDeclarations (const DataTree& parent)
{
    const auto collectProps = [this] (const DataTree& container)
    {
        for (const auto& child : container)
        {
            const auto property = StyleSheet::readDeclaredProperty (child);

            if (! property.has_value())
                continue;

            const auto [declared, isNew] = declaredProperties.try_emplace (property->name, *property);

            // The first declaration of a name is the one read, whatever declares it again
            if (! isNew && (declared->second.type != property->type || declared->second.elementType != property->elementType))
                report ("The property '" + property->name.toString() + "' is already declared with another type", child);
        }
    };

    for (const auto& element : parent)
    {
        const auto kind = element.getType().toString();

        if (kind == "style")
        {
            collectProps (element);
            collectStyleDeclarations (element);
        }
        else if (kind == "rule")
        {
            collectProps (element);
        }
        else if (kind == "shader")
        {
            const auto name = element.getProperty ("name").toString().trim();

            if (name.isNotEmpty() && ! shaders.insert_or_assign (name, element).second)
                report ("The shader '" + name + "' is already declared", element);

            collectProps (element);
        }
        else if (kind == "palette")
        {
            if (auto problem = StyleSheet::readPaletteElement (element, palettes))
                diagnostics.push_back (*problem);
        }
        else if (kind == "drawing")
        {
            const auto name = element.getProperty ("name").toString().trim();

            if (name.isNotEmpty() && ! drawings.insert_or_assign (name, element).second)
                report ("The drawing '" + name + "' is already declared", element);

            collectProps (element);
        }
    }
}

void YuiBuilder::collectDeclarations (const DataTree& document)
{
    collectStyleDeclarations (document);

    for (const auto& element : document)
    {
        const auto kind = element.getType().toString();

        if (kind == "import")
        {
            // Left by a parse that reads no file: what the file declares is missing
            report ("Unresolved import '" + element.getProperty ("path").toString() + "'", element);
            continue;
        }

        if (kind == "tokens")
        {
            for (const auto& token : element)
                tokens.push_back (token);

            continue;
        }

        if (kind == "function")
        {
            if (functions == nullptr)
                functions = new PropertyFunctions();

            auto parameters = StringArray::fromTokens (element.getProperty ("parameters").toString(), ",", "");
            parameters.trim();
            parameters.removeEmptyStrings();

            const auto added = functions->add (element.getProperty ("name").toString(), parameters, element.getProperty ("value").toString());

            if (added.failed())
                report (added.getErrorMessage(), element);

            continue;
        }

        if (kind != "component")
            continue;

        const auto name = makeOptionalIdentifier (element.getProperty ("name"));
        if (! name.isValid())
            continue;

        if (composites.count (name) > 0 || ComponentTypeRegistry::getInstance().findType (name) != nullptr)
        {
            report ("component " + name.toString() + ": the type is already declared", element);
            continue;
        }

        Composite composite;
        composite.declaration = element;

        for (const auto& child : element)
            if (detail::isYuiComponentElement (child))
                composite.body = child;

        std::function<bool (const DataTree&)> holdsChildrenPlace = [&holdsChildrenPlace] (const DataTree& node)
        {
            return node.getType() == childrenType || std::any_of (node.begin(), node.end(), holdsChildrenPlace);
        };

        composite.hasChildrenPlace = holdsChildrenPlace (composite.body);
        composites.emplace (name, std::move (composite));
    }
}

ResultValue<const ComponentTypeInfo*> YuiBuilder::resolveType (const Identifier& typeName)
{
    if (const auto found = composites.find (typeName); found != composites.end())
    {
        if (auto result = resolveComposite (typeName, found->second); result.failed())
            return makeResultValueFail (result.getErrorMessage());

        return makeResultValueOk (static_cast<const ComponentTypeInfo*> (found->second.info.get()));
    }

    if (const auto* info = ComponentTypeRegistry::getInstance().findType (typeName))
        return makeResultValueOk (info);

    return makeResultValueFail ("Unknown component type '" + typeName.toString() + "'");
}

Result YuiBuilder::resolveComposite (const Identifier& typeName, Composite& composite)
{
    if (composite.info != nullptr)
        return Result::ok();

    if (composite.error.isNotEmpty())
        return Result::fail (composite.error);

    if (composite.isResolving)
        return Result::fail ("The component '" + typeName.toString() + "' is based on itself");

    const ScopedValueSetter<bool> resolving (composite.isResolving, true);

    const auto base = resolveType (composite.body.getType());

    if (base.failed())
    {
        composite.error = base.getErrorMessage();
        return Result::fail (composite.error);
    }

    const auto where = "component " + typeName.toString();
    std::vector<ComponentProperty> properties;
    std::vector<ComponentSignal> signals;

    for (const auto& declaration : composite.declaration)
    {
        if (detail::isYuiComponentElement (declaration))
            continue;

        const auto kind = declaration.getType().toString();
        const auto name = makeOptionalIdentifier (declaration.getProperty ("name"));
        if (! name.isValid())
            continue;

        if (kind == "property")
        {
            properties.push_back (makeDeclaredProperty (declaration, false));

            if (declaration.hasProperty ("value"))
                composite.defaults.push_back ({ name, declaration.getProperty ("value").toString(), declaration });
        }
        else if (kind == "signal")
        {
            std::vector<ComponentSignal::Argument> arguments;

            for (const auto& argument : declaration)
            {
                const auto argumentName = makeOptionalIdentifier (argument.getProperty ("name"));
                if (! argumentName.isValid())
                    continue;

                const auto argumentType = argument.getProperty ("type").toString();

                arguments.push_back ({ argumentName,
                                       ComponentProperty::getTypeFromName (argumentType),
                                       ComponentProperty::getElementTypeFromName (argumentType) });
            }

            signals.push_back ({ .name = name,
                                 .connect = [this, name] (Component& component, ComponentSignal::Handler handler)
                                 {
                                     // A signal has one handler, as the one of a widget: the last connected, or none
                                     std::erase_if (connections, [&] (const Connection& connection)
                                     {
                                         return connection.component == &component && connection.signal == name;
                                     });

                                     if (handler != nullptr)
                                         connections.push_back ({ &component, name, std::move (handler) });
                                 },
                                 .arguments = std::move (arguments) });
        }
        else if (kind == "alias")
        {
            const auto target = declaration.getProperty ("target").toString();
            const auto split = detail::splitYuiPath (target);
            const auto element = split.has_value() ? findElementById (composite.body, split->first) : DataTree();

            if (! element.isValid())
            {
                report (where + "." + name.toString() + ": unknown element in '" + target + "'", declaration);
                continue;
            }

            const auto elementType = resolveType (element.getType());

            if (elementType.failed())
                continue;

            const auto* aliased = elementType.getValue()->findProperty (split->second);

            if (aliased == nullptr)
            {
                report (where + "." + name.toString() + ": " + element.getType().toString() + " has no property '" + split->second.toString() + "'", declaration);
                continue;
            }

            auto alias = *aliased;
            alias.name = name;
            alias.storageId = {};
            alias.getter = nullptr;
            alias.arrayGetter = nullptr;
            alias.setter = nullptr;
            alias.isState = false;
            alias.isInherited = false;
            alias.layoutEffect = ComponentProperty::LayoutEffect::none;
            properties.push_back (std::move (alias));
            composite.aliases.push_back ({ name, target, declaration });
        }
    }

    composite.info = std::make_unique<ComponentTypeInfo> (typeName, base.getValue(), std::move (properties), std::move (signals));
    return Result::ok();
}

//==============================================================================

Result YuiBuilder::checkTypes (const DataTree& element)
{
    const auto typeName = element.getType();

    if (const auto found = composites.find (typeName); found != composites.end())
    {
        auto& composite = found->second;

        // A composite that can't be resolved is reported where its base type is written
        if (auto result = resolveComposite (typeName, composite); result.failed())
            return report (result.getErrorMessage(), composite.body);

        if (composite.isInstantiating)
            return report ("The component '" + typeName.toString() + "' contains itself", element);

        const ScopedValueSetter<bool> instantiating (composite.isInstantiating, true);

        if (auto result = checkTypes (composite.body); result.failed())
            return result;
    }
    else if (const auto* typeInfo = ComponentTypeRegistry::getInstance().findType (typeName); typeInfo == nullptr)
    {
        return report ("Unknown component type '" + typeName.toString() + "'", element);
    }
    else if (! typeInfo->hasFactory())
    {
        return report ("The component type '" + typeName.toString() + "' can't be created from .yui", element);
    }

    return checkChildTypes (element);
}

Result YuiBuilder::checkChildTypes (const DataTree& parent)
{
    for (const auto& child : parent)
    {
        // What a repeat or a condition holds are children of the element it is in
        const auto isRepeat = isRepeatedBlock (child);

        if (! isRepeat && ! detail::isYuiComponentElement (child))
            continue;

        if (auto result = isRepeat ? checkChildTypes (child) : checkTypes (child); result.failed())
            return result;
    }

    return Result::ok();
}

Component& YuiBuilder::createComponent (const DataTree& element, Component* parent, Scope& scope, const DataTree& recordElement, const String& turn)
{
    const auto typeName = element.getType();
    const auto& key = recordElement.isValid() ? recordElement : element;
    Component* component = nullptr;
    bool areChildrenPlaced = false;
    bool isCustom = false;
    bool isStandIn = false;
    String customName;

    if (const auto found = composites.find (typeName); found != composites.end())
    {
        auto& composite = found->second;

        // The body is created in a scope of its own, where `root` is the instance
        auto& bodyScope = *scopes.emplace_back (std::make_shared<Scope>());
        const auto declarationsIndex = static_cast<std::ptrdiff_t> (pending.size());

        // The body tells where the children written here go, when it has a place for them
        childrenSlots.push_back ({ element, &scope, {}, numRepeatsAround });
        component = &createComponent (composite.body, parent, bodyScope, key, turn);
        areChildrenPlaced = composite.hasChildrenPlace;
        childrenSlots.pop_back();

        bodyScope.root = component;
        component->setTypeInfo (composite.info.get());

        // The declared defaults and aliases come before the values of the body and of the use site
        pending.insert (pending.begin() + declarationsIndex, Pending { component, &bodyScope, composite.defaults, composite.aliases });
        applyIdentity (*component, element, scope, true);
    }
    else
    {
        // checkTypes made sure the type exists and can be created
        const auto& type = *ComponentTypeRegistry::getInstance().findType (typeName);

        // A custom element is made by the factory of the application, which a kept component was made by too
        isCustom = element.hasProperty (customProperty);
        customName = readCustomName (element);
        auto factory = customName.isNotEmpty() ? findFactory (element, customName) : nullptr;

        auto created = reuseComponent (key, parent, type, turn, factory);
        const auto isReused = created != nullptr;
        const auto previousId = isReused ? std::optional<String> (created->getComponentID()) : std::nullopt;

        if (! isReused && factory != nullptr)
        {
            created = (*factory)();

            if (created == nullptr || ! created->getTypeInfo().isSubtypeOf (type))
            {
                report ("The factory of the custom component '" + customName + "' created no " + typeName.toString(), element, customProperty);
                created.reset();
                factory.reset();
            }
        }
        else if (customName.isNotEmpty() && factory == nullptr && ! showsPlaceholders)
        {
            report ("No factory provides the custom component '" + customName + "'", element, customProperty);
        }

        // What no factory made is a component of the type the element is written as, standing in for it
        if (created == nullptr)
            created = type.createInstance();

        component = created.get();

        isStandIn = customName.isNotEmpty() && factory == nullptr;

        if (isStandIn)
            standIns.insert (component);

        // The identity comes first, so a container placing its children itself knows them
        applyIdentity (*component, element, scope, false);

        if (parent != nullptr)
            placeChild (*parent, *component, isReused);

        components.push_back ({ key, parent, &type, std::move (created), turn, previousId, std::move (factory) });
        if (auto* slot = dynamic_cast<YuiPageSlot*> (component))
            pageSlots.emplace_back (slot);

        // The components made under the root can look for what builds them from here on
        if (parent == nullptr && onRootCreated != nullptr)
            onRootCreated (*component);
    }

    static const Identifier bindType ("bind");
    static const Identifier changedType ("changed");

    Pending values { component, &scope };

    for (int i = 0; i < element.getNumProperties(); ++i)
    {
        const auto name = element.getPropertyName (i);

        if (name != idProperty && name != classProperty && ! (isCustom && (name == customProperty || name == placeholderProperty)))
            values.values.push_back ({ name, element.getProperty (name).toString(), element, name });
    }

    // The stand-in a tool shows is painted by a placeholder, unless it is given a drawing, and holds the name it stands for
    if (showsPlaceholders && isStandIn)
    {
        if (! element.hasProperty (drawingProperty))
            values.values.push_back ({ drawingProperty, findPlaceholder (element), element, placeholderProperty });

        values.values.push_back ({ customProperty, customName.quoted(), element, customProperty });
    }

    for (const auto& child : element)
    {
        if (child.getType() == bindType)
        {
            if (const auto prop = makeOptionalIdentifier (child.getProperty ("property")); prop.isValid())
                values.links.push_back ({ prop, child.getProperty ("target").toString(), child });
        }
        else if (child.getType() == changedType)
        {
            if (const auto prop = makeOptionalIdentifier (child.getProperty ("property")); prop.isValid())
                values.changes.push_back ({ prop, child.getProperty ("handler").toString(), child, Identifier ("handler") });
        }
    }

    pending.push_back (std::move (values));

    // The root is given the functions of the document before what it holds is made
    if (parent == nullptr)
        applyFunctions (*component);

    for (const auto& child : element)
    {
        if (child.getType() == bindType || child.getType() == changedType)
            continue;

        // The body of the component made them where it has their place
        if (areChildrenPlaced && (isRepeatedBlock (child) || child.getType() == childrenType || detail::isYuiComponentElement (child)))
            continue;

        if (child.getType() == childrenType)
        {
            placeChildren (child, *component, {});
            continue;
        }

        if (isRepeatedBlock (child))
        {
            createRepeated (child, *component, scope, {});
            continue;
        }

        if (! detail::isYuiComponentElement (child))
        {
            report ("'" + child.getType().toString() + "' is not a component type", child);
            continue;
        }

        createComponent (child, component, scope, {});
    }

    return *component;
}

void YuiBuilder::placeChildren (const DataTree& marker, Component& parent, const String& turn)
{
    if (childrenSlots.empty())
    {
        report ("'children' is written in the body of a 'component' block", marker);
        return;
    }

    // What is made here is of the use, not of the body: a `children` among it is of the component the use is in
    auto slot = std::move (childrenSlots.back());
    childrenSlots.pop_back();

    if (slot.marker.isValid() && slot.marker != marker)
    {
        report ("The children of a component go to one place: 'children' is written once in its body", marker);
    }
    else
    {
        slot.marker = marker;

        // Made once a turn by a repeat of the body, they have the ids of their turn, as what a repeat makes
        auto* scope = slot.scope;

        if (numRepeatsAround > slot.numRepeatsAround)
        {
            scope = scopes.emplace_back (std::make_shared<Scope>()).get();
            scope->outer = slot.scope;
            scope->indexNames = slot.scope->indexNames;
            scope->indexValues = slot.scope->indexValues;
            scope->locals = slot.scope->locals;
        }

        for (const auto& child : slot.use)
        {
            if (child.getType() == childrenType)
                placeChildren (child, parent, turn);
            else if (isRepeatedBlock (child))
                createRepeated (child, parent, *scope, turn);
            else if (detail::isYuiComponentElement (child))
                createComponent (child, &parent, *scope, {}, turn);
        }
    }

    childrenSlots.push_back (std::move (slot));
}

void YuiBuilder::createRepeated (const DataTree& repeat, Component& parent, Scope& scope, const String& turn)
{
    const auto isCondition = repeat.getType() == conditionType;
    const auto name = repeat.getProperty ("name").toString();
    const auto turnKey = turn.isNotEmpty() ? "_" + turn.replaceCharacter ('/', '_') : String();
    const auto key = "__repeat_" + makeElementKey (repeat) + turnKey;
    const Identifier fromName (key + "_from");
    const Identifier toName (key + "_to");

    // An end of the range is what it was when it was last known, else the number it is written as
    const auto readEnd = [&] (const Identifier& property, const char* end)
    {
        if (const auto known = parent.getProperty (property); ! known.isVoid())
            return known;

        const auto text = repeat.getProperty (end).toString().trim();
        return text.isNotEmpty() && text.containsOnly ("0123456789") ? var (text.getIntValue()) : var();
    };

    const auto makeConditionName = [&turnKey] (const DataTree& block)
    {
        return Identifier ("__if_" + makeElementKey (block) + turnKey);
    };

    // Whether the condition of a block holds: as it was when it was last known, else as it is written when that is
    // `true` or `false`. A block with none, the last of its chain, always does
    const auto readCondition = [&] (const DataTree& block) -> var
    {
        if (! block.hasProperty ("condition"))
            return true;

        if (const auto known = parent.getProperty (makeConditionName (block)); ! known.isVoid())
            return static_cast<bool> (known);

        const auto text = block.getProperty ("condition").toString().trim();
        return text == "true" ? var (true) : (text == "false" ? var (false) : var());
    };

    int first = 0;
    int64 count = 0;
    const bool isList = repeat.hasProperty ("list");
    std::vector<BindingProvider*> records;

    // Repeats inside one another run their turns together, so they share what one of them may run
    const auto limit = maxRepeatedComponents / numRepeatTurns;

    if (isList)
    {
        int numTold = 0;
        records = findRecords (repeat, scope, limit, numTold);
        count = numTold > limit ? static_cast<int64> (numTold) : static_cast<int64> (records.size());
    }
    else if (isCondition)
    {
        auto holds = readCondition (repeat);

        if (repeat.hasProperty ("condition"))
            ranges.push_back ({ &parent, &scope, repeat, {}, makeConditionName (repeat), {}, holds });

        // A block after an `else` is made when none of the conditions before it holds: not before each of them is known
        const auto siblings = repeat.getParent();
        auto block = repeat;

        for (auto index = siblings.indexOf (repeat); block.hasProperty ("else") && index > 0 && (holds.isVoid() || static_cast<bool> (holds));)
        {
            block = siblings.getChild (--index);

            if (block.getType() != conditionType)
                break;

            if (const auto before = readCondition (block); before.isVoid())
                holds = var();
            else if (static_cast<bool> (before))
                holds = false;
        }

        if (holds.isVoid())
            return;

        count = static_cast<bool> (holds) ? 1 : 0;
    }
    else
    {
        const auto from = readEnd (fromName, "from");
        const auto to = readEnd (toName, "to");

        ranges.push_back ({ &parent, &scope, repeat, fromName, toName, from, to });

        if (from.isVoid() || to.isVoid())
            return;

        first = static_cast<int> (from);
        count = static_cast<int64> (static_cast<int> (to)) - first;
    }

    if (count > limit)
    {
        report ("A repeat runs at most " + String (limit) + " times" + (numRepeatTurns > 1 ? " inside the " + String (numRepeatTurns) + " turns around it" : String()) + ", not " + String (count), repeat, Identifier ("to"));
        count = limit;
    }

    if (isList)
        count = jmin (count, static_cast<int64> (records.size()));

    const ScopedValueSetter<int> turns (numRepeatTurns, numRepeatTurns * jmax (1, static_cast<int> (count)));
    const ScopedValueSetter<int> repeats (numRepeatsAround, numRepeatsAround + (isCondition ? 0 : 1));

    for (int offset = 0; offset < count; ++offset)
    {
        const auto index = first + offset;

        // A turn is told by its integer or by the record it is made for, so what was made for a record is kept
        // with it wherever the record goes in its list
        const auto turnName = isList ? "r" + String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_int> (records[static_cast<size_t> (offset)]))) : String (index);
        const auto ownTurn = turn.isEmpty() ? turnName : turn + "/" + turnName;

        auto& turnScope = *scopes.emplace_back (std::make_shared<Scope>());
        turnScope.outer = &scope;
        turnScope.indexNames = scope.indexNames;
        turnScope.indexValues = scope.indexValues;

        // A condition has no index: what it holds reads the ones around it. A list has one when the repeat names
        // it, and its record is read as a model is, by the name the repeat gives it
        const auto indexName = isList ? repeat.getProperty ("index").toString() : name;

        if (isList)
            turnScope.ids[name] = std::addressof (getRecordModel (*records[static_cast<size_t> (offset)]));

        if (isCondition || indexName.isEmpty())
        {
            turnScope.locals = scope.locals;
        }
        else
        {
            // An index hides one of the same name around it
            if (const auto hidden = turnScope.indexNames.indexOf (indexName); hidden >= 0)
            {
                turnScope.indexNames.remove (hidden);
                turnScope.indexValues.remove (hidden);
            }

            turnScope.indexNames.add (indexName);
            turnScope.indexValues.add (index);

            std::vector<ComponentSignal::Argument> indices;

            for (const auto& indexName : turnScope.indexNames)
                indices.push_back ({ Identifier (indexName), ComponentProperty::Type::integer });

            turnScope.locals = std::make_shared<YuiHandlerArguments> (turnScope.indexNames, indices);
            turnScope.locals->setValues (turnScope.indexValues);
        }

        for (const auto& child : repeat)
        {
            if (child.getType() == childrenType)
            {
                placeChildren (child, parent, ownTurn);
            }
            else if (isRepeatedBlock (child))
            {
                createRepeated (child, parent, turnScope, ownTurn);
            }
            else if (detail::isYuiComponentElement (child))
            {
                createComponent (child, &parent, turnScope, {}, ownTurn);
            }
            else if (offset == 0)
            {
                report ("'" + child.getType().toString() + "' is not a component type", child);
            }
        }
    }
}

/* Finds the records a repeat runs over: those of the list of a model, or of a record of a repeat around it. */
std::vector<BindingProvider*> YuiBuilder::findRecords (const DataTree& repeat, const Scope& scope, int limit, int& numTold)
{
    const auto source = repeat.getProperty ("list").toString().trim();
    const auto owner = source.upToLastOccurrenceOf (".", false, false);
    const auto list = source.fromLastOccurrenceOf (".", false, false);

    const bool isNamed = owner.isNotEmpty() && list.isNotEmpty() && owner != source
                      && source.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.");

    auto* model = isNamed ? dynamic_cast<BindingModel*> (resolve (scope, owner)) : nullptr;
    auto* provider = model != nullptr ? model->getProvider() : nullptr;
    const auto numRecords = provider != nullptr ? provider->getNumItems (Identifier (list)) : std::nullopt;

    if (! numRecords.has_value())
    {
        report ("'" + source + "' is not a list of a model: a repeat runs over a range, written 'from .. to', or over 'model.list'", repeat, "list");
        return {};
    }

    listWatcher->watch (*provider);

    // No more records are asked for than turns are run
    numTold = *numRecords;

    std::vector<BindingProvider*> records;

    for (int index = 0; index < jmin (*numRecords, limit); ++index)
        if (auto* record = provider->getItem (Identifier (list), index))
            records.push_back (record);

    return records;
}

BindingModel& YuiBuilder::getRecordModel (BindingProvider& record)
{
    usedRecords.insert (std::addressof (record));

    auto& model = recordModels[std::addressof (record)];

    // A model left by a record that is gone is not the one of another found where it was
    if (model == nullptr || model->getProvider() != std::addressof (record))
        model = std::make_unique<BindingModel> (record);

    return *model;
}

/* Tells the containers that take their children in an order the ones this build made for them, and the ones the
   build before gave some that they have none now. */
void YuiBuilder::arrangeChildren()
{
    for (const auto& parent : arrangedParents)
    {
        const auto isGiven = std::any_of (arrangedChildren.begin(), arrangedChildren.end(), [&parent] (const auto& entry)
        {
            return entry.first == parent.get();
        });

        if (parent != nullptr && ! isGiven)
            parent->getTypeInfo().arrangeChildren (*parent, {});
    }

    arrangedParents.clear();

    for (const auto& [parent, children] : arrangedChildren)
    {
        parent->getTypeInfo().arrangeChildren (*parent, children);
        arrangedParents.emplace_back (parent);
    }

    arrangedChildren.clear();
}

std::unique_ptr<Component> YuiBuilder::reuseComponent (const DataTree& element, Component* parent, const ComponentTypeInfo& type, const String& turn, const FactoryPtr& factory)
{
    const auto hash = hashRecord (element, parent, turn);
    auto candidate = std::lower_bound (previousByHash.begin(), previousByHash.end(), std::make_pair (hash, std::size_t (0)));

    // In the order they were made in: the first one made is the one kept
    for (; candidate != previousByHash.end() && candidate->first == hash; ++candidate)
    {
        auto& record = previousComponents[candidate->second];

        if (record.component == nullptr || record.element != element || record.parent != parent || record.type != &type || record.turn != turn || record.factory != factory)
            continue;

        // A composite type info of the previous build is about to go away
        record.component->setTypeInfo (nullptr);
        return std::move (record.component);
    }

    return nullptr;
}

void YuiBuilder::placeChild (Component& parent, Component& child, bool isReused)
{
    const auto& parentType = parent.getTypeInfo();
    const auto previous = std::exchange (lastPlaced[&parent], Placed { &child });

    // A container told its children in their order is, once they are all made
    if (parentType.hasChildArranger())
    {
        auto known = std::find_if (arrangedChildren.begin(), arrangedChildren.end(), [&parent] (const auto& entry)
        {
            return entry.first == &parent;
        });

        if (known == arrangedChildren.end())
            known = arrangedChildren.insert (known, { &parent, {} });

        known->second.push_back (&child);
    }

    if (! isReused)
    {
        parentType.attachChild (parent, child);
        return;
    }

    // A container that places its children itself keeps them where it put them
    if (parentType.hasChildAttacher())
        return;

    // The first child placed in a parent has no sibling to come after
    if (previous.child == nullptr)
        return;

    // A kept child only moves when it isn't after its previous sibling, so its subtree isn't notified for nothing. The
    // sibling is where it was left and the child most often right after it: each is only looked for when it is not
    const auto numChildren = parent.getNumChildComponents();
    auto previousIndex = previous.index;

    if (! isPositiveAndBelow (previousIndex, numChildren) || parent.getChildComponent (previousIndex) != previous.child)
        previousIndex = parent.getIndexOfChildComponent (previous.child);

    auto index = previousIndex + 1;

    if (! isPositiveAndBelow (index, numChildren) || parent.getChildComponent (index) != &child)
        index = parent.getIndexOfChildComponent (&child);

    if (index < previousIndex)
    {
        parent.addChildComponent (child);
        index = parent.getNumChildComponents() - 1;
    }

    lastPlaced[&parent].index = index;
}

void YuiBuilder::applyIdentity (Component& component, const DataTree& element, Scope& scope, bool isUseSite)
{
    String id;

    if (element.hasProperty (idProperty))
    {
        const auto names = readNames (element.getProperty (idProperty).toString());

        if (names.has_value() && names->size() == 1)
            id = (*names)[0];
        else
            report (element.getType().toString() + ".id: expected a name, such as knob", element, idProperty);
    }

    // A kept component loses the identity it had, unless it's a composite instance keeping the one of its body
    if (id.isNotEmpty())
    {
        component.setComponentID (id);

        if (! scope.ids.emplace (id, &component).second)
            report ("The id '" + id + "' is used more than once", element, idProperty);
    }
    else if (! isUseSite)
    {
        component.setComponentID ({});
    }

    Array<Identifier> classes;

    if (const auto names = readNames (element.getProperty (classProperty).toString()))
    {
        for (const auto& styleClass : *names)
            classes.add (Identifier (styleClass));
    }
    else
    {
        report (element.getType().toString() + ".class: expected a name or names in a string, such as \"knob large\"", element, classProperty);
    }

    if (! isUseSite)
        component.setStyleClasses (classes);
    else
        for (const auto& styleClass : classes)
            component.addStyleClass (styleClass);
}

/* Gives the root the functions of the document, before anything inside it compiles an expression calling them. */
void YuiBuilder::applyFunctions (Component& root)
{
    if (functions != nullptr)
        functions->attachTo (root);
    else
        PropertyFunctions::detachFrom (root);
}

void YuiBuilder::applyTokens (Component& root, Scope& scope)
{
    if (tokens.empty() && machines == nullptr)
        return;

    std::vector<ComponentProperty> properties;
    Pending values { &root, &scope };

    for (const auto& token : tokens)
    {
        auto property = makeDeclaredProperty (token, true);
        if (! property.name.isValid())
            continue;

        const auto isDeclared = std::any_of (properties.begin(), properties.end(), [&] (const auto& declared)
        {
            return declared.name == property.name;
        });

        if (isDeclared)
        {
            report ("tokens: '" + property.name.toString() + "' is declared more than once", token);
            continue;
        }

        if (token.hasProperty ("value"))
            values.values.push_back ({ property.name, token.getProperty ("value").toString(), token });

        properties.push_back (std::move (property));
    }

    if (machines != nullptr)
        machines->prepare (scope, properties);

    // Tokens and document states extend the type of the root
    tokensInfo = std::make_unique<ComponentTypeInfo> (root.getTypeInfo().getTypeName(), &root.getTypeInfo(), std::move (properties));
    root.setTypeInfo (tokensInfo.get());

    pending.insert (pending.begin(), std::move (values));
}

//==============================================================================

void YuiBuilder::refreshThemePalettes()
{
    for (const auto& record : components)
    {
        auto* component = record.component.get();
        const auto values = applied.find (component);

        if (values == applied.end())
            continue;

        const auto value = values->second.find (paletteProperty);

        if (value == values->second.end())
            continue;

        const auto found = palettes.find (value->second.text.unquoted().trim());

        if (found != palettes.end() && found->second.followsTheme())
            component->setPalette (*found->second.findForTheme());
    }
}

void YuiBuilder::applyValues (const AppliedValues& previous)
{
    // Later values of a property override earlier ones, so the last text is the one applied
    for (const auto& entry : pending)
    {
        auto& values = applied[entry.component];

        for (const auto& value : entry.values)
            values[value.name] = { value.text, value.element, value.property, false };

        for (const auto& link : entry.links)
            values[link.name] = { link.text, link.element, link.property, true };
    }

    PristineInstances pristine;

    for (const auto& record : components)
    {
        auto* component = record.component.get();
        const auto found = previous.find (component);

        if (found == previous.end())
            continue;

        auto& values = applied[component];
        std::vector<Identifier> removed;

        for (const auto& [name, before] : found->second)
        {
            if (const auto now = values.find (name); now == values.end())
            {
                removed.push_back (name);
            }
            else if (before.isConstant && ! before.isLink && ! now->second.isLink && before.text == now->second.text)
            {
                now->second.isKept = true;
                now->second.isConstant = true;
            }
        }

        if (removed.size() > 1)
        {
            const auto& order = declarationOrderOf (*record.type);

            std::sort (removed.begin(), removed.end(), [&order] (const Identifier& a, const Identifier& b)
            {
                return declarationRankOf (order, a) < declarationRankOf (order, b);
            });
        }

        for (const auto& name : removed)
            resetValue (*component, *record.type, name, pristine);
    }

    pristine.clear();

    for (const auto& entry : pending)
        applyPending (entry);

    pending.clear();
}

void YuiBuilder::resetValue (Component& component, const ComponentTypeInfo& type, const Identifier& name, PristineInstances& pristine)
{
    const auto& typeInfo = component.getTypeInfo();

    if (const auto* signal = typeInfo.findSignal (name))
    {
        signal->connect (component, nullptr);
        return;
    }

    const auto* descriptor = typeInfo.findProperty (name);

    if (descriptor == nullptr && name == paletteProperty)
    {
        component.setPalette (std::nullopt);
        return;
    }

    if (descriptor == nullptr && name == drawingProperty)
    {
        component.setStyle (nullptr);
        return;
    }

    if (descriptor == nullptr || ! descriptor->isStateBacked())
    {
        component.removeProperty (name);
        return;
    }

    // A state-backed value goes back to the one a new component has, read from one made for all the values the components
    // of its type lose. It is shown when placed, a new instance is still hidden
    static const Identifier visible ("visible");

    const auto readFromNewInstance = [&]
    {
        // What only the class of a custom component declares is not on a new instance of the type it is written as
        if (! type.hasProperty (name))
            return descriptor->defaultValue;

        auto& instance = pristine[&type];

        if (instance == nullptr)
            instance = type.createInstance();

        return instance->getProperty (name);
    };

    if (! descriptor->isReadOnly())
        component.setProperty (name, name == visible ? var (true) : readFromNewInstance());

    // Nor has a new instance the bounds a layout container gives its items: the container gives them again
    // shortcut: a TabComponent shows and places its pages itself and is not asked, upgrade if documents set those
    if (auto* parent = component.getParentComponent())
        parent->childLayoutChanged (component);
}

const std::vector<Identifier>& YuiBuilder::declarationOrderOf (const ComponentTypeInfo& type)
{
    const auto [found, isNew] = declarationOrders.try_emplace (&type);

    if (isNew)
        found->second = findDeclarationOrder (type);

    return found->second;
}

// Like C++ members, values apply in the order the type declares them (bases first), so a property constraining
// another one, a Slider range, applies before it wherever the document writes it; undeclared names come last
std::vector<const YuiBuilder::Value*> YuiBuilder::inDeclarationOrder (const ComponentTypeInfo& type, const std::vector<Value>& values)
{
    std::vector<const Value*> result;
    result.reserve (values.size());

    // A value alone comes before no other: the order of its type is only looked for when there are several
    if (values.size() < 2)
    {
        for (const auto& value : values)
            result.push_back (&value);

        return result;
    }

    const auto& order = declarationOrderOf (type);
    std::vector<std::pair<std::size_t, const Value*>> ranked;
    ranked.reserve (values.size());

    for (const auto& value : values)
        ranked.emplace_back (declarationRankOf (order, value.name), &value);

    std::stable_sort (ranked.begin(), ranked.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

    for (const auto& [rank, value] : ranked)
        result.push_back (value);

    return result;
}

void YuiBuilder::applyPending (const Pending& entry)
{
    auto& values = applied[entry.component];

    for (const auto* entryValue : inDeclarationOrder (entry.component->getTypeInfo(), entry.values))
    {
        auto& value = values[entryValue->name];

        if (value.isKept)
            continue;

        value.element = entryValue->element;
        value.property = entryValue->property;

        const auto outcome = applyProperty (*entry.component, *entryValue, *entry.scope);
        value.isConstant = ! value.isLink && outcome == ApplyOutcome::constant;
    }

    for (const auto& link : entry.links)
    {
        auto& value = values[link.name];
        value.element = link.element;
        value.property = link.property;
        value.isLink = true;
        value.isConstant = false;
        applyLink (*entry.component, link, *entry.scope);
    }

    for (const auto& change : entry.changes)
        applyChanged (*entry.component, change, *entry.scope);
}

YuiBuilder::ApplyOutcome YuiBuilder::applyProperty (Component& component, const Value& value, Scope& scope)
{
    const auto& typeInfo = component.getTypeInfo();
    const auto& name = value.name;

    if (const auto* signal = typeInfo.findSignal (name))
    {
        connectHandler (component, *signal, value, scope);
        return ApplyOutcome::live;
    }

    const auto* descriptor = typeInfo.findProperty (name);

    if (descriptor == nullptr)
    {
        if (const auto* drawingStyle = dynamic_cast<const DrawingStyle*> (component.getStyle().get()))
        {
            for (const auto& property : drawingStyle->getProperties())
            {
                if (property.name == name)
                {
                    descriptor = &property;
                    break;
                }
            }
        }
    }

    if (descriptor == nullptr)
    {
        for (const auto* ancestor = component.getParentComponent(); ancestor != nullptr; ancestor = ancestor->getParentComponent())
        {
            const auto* candidate = ancestor->getTypeInfo().findProperty (name);
            if (candidate != nullptr && candidate->isStoreBacked() && candidate->isInherited)
            {
                descriptor = candidate;
                break;
            }
        }
    }

    if (descriptor == nullptr)
    {
        if (const auto found = declaredProperties.find (name); found != declaredProperties.end())
            descriptor = &found->second;
    }

    if (descriptor != nullptr && descriptor->isReadOnly())
    {
        report (component, name, "the property is read-only", value);
        return ApplyOutcome::failed;
    }

    if (descriptor == nullptr && name == paletteProperty)
    {
        const auto paletteName = value.text.unquoted().trim();

        if (paletteName.isEmpty() || paletteName == "none")
        {
            component.setPalette (std::nullopt);
            return ApplyOutcome::constant;
        }

        if (const auto found = palettes.find (paletteName); found != palettes.end())
        {
            component.setPalette (*found->second.findForTheme());
            return ApplyOutcome::constant;
        }

        report (component, name, "unknown palette '" + paletteName + "'", value);
        return ApplyOutcome::failed;
    }

    if (descriptor == nullptr && name == drawingProperty)
    {
        // The property it is written as, which is `placeholder` for the drawing of a stand-in
        const auto& written = value.property.isValid() ? value.property : name;
        const auto drawingName = value.text.unquoted().trim();

        if (drawingName.isEmpty() || drawingName == "none")
        {
            component.setStyle (nullptr);
            return ApplyOutcome::constant;
        }

        const auto installNamedDrawing = [&] (const String& targetName) -> ApplyOutcome
        {
            if (targetName.isEmpty() || targetName == "none")
            {
                component.setStyle (nullptr);
                return ApplyOutcome::constant;
            }

            const auto found = drawings.find (targetName);
            if (found == drawings.end())
            {
                report (component, written, "unknown drawing '" + targetName + "'", value);
                return ApplyOutcome::failed;
            }

            const auto findDrawing = [this] (const String& usedName)
            {
                const auto used = drawings.find (usedName);
                return used != drawings.end() ? used->second : DataTree();
            };

            // A shader is known by its block here. The stylesheet styling the component loads it, and makes the drawing
            // again with it when it restyles the component: until then the drawing runs nothing where it uses it
            const auto findShader = [this] (const String& usedName)
            {
                const auto used = shaders.find (usedName);
                return DrawingStyle::Shader { used != shaders.end() ? used->second : DataTree(), nullptr };
            };

            DataTreeDiagnostic failure;
            auto created = DrawingStyle::create (component, found->second, resolverFor (scope), &failure, findDrawing, findShader);

            if (created.failed())
            {
                diagnostics.push_back ({
                    .message = component.getTypeInfo().getTypeName().toString() + "." + written.toString() + ": " + created.getErrorMessage(),
                    .element = failure.element.isValid() ? failure.element : value.element,
                    .property = failure.element.isValid() ? failure.property : value.property
                });
                return ApplyOutcome::failed;
            }

            component.setStyle (created.getReference());

            if (! created.getReference()->getShaders().empty())
                if (auto* context = component.findStyleContext())
                    context->markDirty (component);

            // Made again by each build: it finds components in the scopes of the build that made it
            return ApplyOutcome::live;
        };

        auto outcome = ApplyOutcome::failed;

        if (drawings.find (drawingName) != drawings.end())
            outcome = installNamedDrawing (drawingName);
        else if (auto compiled = PropertyExpression::compile (component, value.text, ComponentProperty::Type::string, resolverFor (scope), scope.locals.get()); compiled.wasOk())
            outcome = installNamedDrawing (compiled.getReference()->evaluate().toString());
        else
            report (component, written, "unknown drawing '" + drawingName + "'", value);

        // A drawing that can't be installed leaves none. The one a component kept of the build before is the drawing as
        // it was, reading the components of that build
        if (outcome == ApplyOutcome::failed)
            component.setStyle (nullptr);

        return outcome;
    }

    if (descriptor != nullptr && descriptor->type == ComponentProperty::Type::drawing)
    {
        const auto drawingName = value.text.unquoted().trim();

        if (drawingName.isEmpty() || drawingName == "none")
        {
            component.setProperty (name, String());
            return ApplyOutcome::constant;
        }

        // The name of a drawing or of a shader the document declares is written bare
        if (drawings.find (drawingName) != drawings.end() || shaders.find (drawingName) != shaders.end())
        {
            component.setProperty (name, drawingName);
            return ApplyOutcome::constant;
        }

        bool isLive = false;
        if (bindings.bind (component, name, value.text, ComponentProperty::Type::string, resolverFor (scope), &isLive, scope.locals.get()).wasOk())
            return isLive ? ApplyOutcome::live : ApplyOutcome::constant;

        report (component, name, "unknown drawing or shader '" + drawingName + "'", value);
        return ApplyOutcome::failed;
    }

    if (descriptor != nullptr && descriptor->type == ComponentProperty::Type::enumeration)
    {
        const auto enumValue = descriptor->parseEnumValue (value.text.trim());

        if (enumValue.isEmpty())
        {
            report (component, name, "expected one of " + descriptor->getQualifiedEnumValues().joinIntoString (", "), value);
            return ApplyOutcome::failed;
        }

        component.setProperty (name, enumValue);
        return ApplyOutcome::constant;
    }

    std::optional<ComponentProperty::Type> type;

    if (descriptor != nullptr)
    {
        if (ComponentProperty::isExpressionType (descriptor->type) || descriptor->type == ComponentProperty::Type::array)
        {
            type = descriptor->type;
        }
        else if (descriptor->type != ComponentProperty::Type::any)
        {
            report (component, name, "properties of this type can't be set from .yui yet", value);
            return ApplyOutcome::failed;
        }
    }

    // Diagnose constant priorities before the component setter rejects them. Live values are guarded by the setter.
    if (name == StringRef ("focusOrder"))
    {
        auto order = PropertyExpression::compile (component, value.text, type, resolverFor (scope), scope.locals.get(), baseDirectory);
        if (order.wasOk() && ! order.getReference()->hasInputs())
        {
            const auto priority = order.getReference()->evaluate();
            if (static_cast<int> (priority) < 0)
            {
                report (component, name, "focusOrder must be non-negative", value);
                return ApplyOutcome::failed;
            }
            if (! priority.isVoid())
            {
                component.setProperty (name, priority);
                return ApplyOutcome::constant;
            }
        }
    }

    // What a stand-in does not declare is of the custom component it stands for: nothing tells what that one declares
    const auto isOfCustom = descriptor == nullptr && standIns.contains (&component);
    bool isLive = false;

    if (auto result = bindings.bind (component, name, value.text, type, resolverFor (scope), &isLive, scope.locals.get()); result.failed())
    {
        if (! isOfCustom)
            report (component, name, result.getErrorMessage(), value);

        return ApplyOutcome::failed;
    }

    static const Identifier cornerRadiusName ("cornerRadius");
    if (descriptor == nullptr && name != cornerRadiusName && ! isOfCustom)
    {
        const DataTreeDiagnostic warning {
            .message = typeInfo.getTypeName().toString() + "." + name.toString() + ": undeclared property '" + name.toString() + "'",
            .element = value.element,
            .property = value.property,
            .severity = DataTreeDiagnostic::Severity::warning
        };

        diagnostics.push_back (warning);

        if (onDiagnostic != nullptr)
            onDiagnostic (warning);
    }

    return isLive ? ApplyOutcome::live : ApplyOutcome::constant;
}

void YuiBuilder::applyLink (Component& component, const Value& link, Scope& scope)
{
    const auto& name = link.name;
    auto path = link.text;
    int index = -1;

    // An element of a list: its index is read once, when the link is made
    if (const auto open = path.indexOfChar ('['); open >= 0)
    {
        const auto indexText = path.substring (open + 1).upToLastOccurrenceOf ("]", false, false);
        path = path.substring (0, open).trim();

        auto compiled = PropertyExpression::compile (component, indexText, ComponentProperty::Type::integer, resolverFor (scope), scope.locals.get(), baseDirectory);

        if (compiled.failed())
        {
            report (component, name, compiled.getErrorMessage(), link);
            return;
        }

        index = static_cast<int> (compiled.getReference()->evaluate());

        if (index < 0)
        {
            report (component, name, "the index of an element is 0 or more", link);
            return;
        }
    }

    const auto split = detail::splitYuiPath (path);

    if (! split.has_value())
    {
        report (component, name, "expected element.property after '<=>'", link);
        return;
    }

    auto* source = resolve (scope, split->first, &component);

    if (source == nullptr)
    {
        report (component, name, "unknown element '" + split->first + "'", link);
        return;
    }

    const auto& sourceProperty = split->second;

    auto* model = dynamic_cast<BindingModel*> (source);
    if (model != nullptr)
        model->ensureProperty (sourceProperty);

    const auto* sourceDescriptor = source->getTypeInfo().findProperty (sourceProperty);
    if (sourceDescriptor == nullptr)
    {
        report (component, name, source->getTypeInfo().getTypeName().toString() + " has no property '" + sourceProperty.toString() + "'", link);
        return;
    }

    if (sourceDescriptor->isReadOnly())
    {
        report (component, name, "'" + path + "' is read-only", link);
        return;
    }

    if (const auto* descriptor = component.getTypeInfo().findProperty (name); descriptor != nullptr && descriptor->isReadOnly())
    {
        report (component, name, "the property is read-only", link);
        return;
    }

    if (index >= 0 && source->getTypeInfo().findProperty (sourceProperty)->type != ComponentProperty::Type::array)
    {
        report (component, name, "'" + path + "' is not a list", link);
        return;
    }

    bindings.link (component, name, *source, sourceProperty, index);

    if (model != nullptr)
        model->trackGestures (component, sourceProperty);
}

//==============================================================================

void YuiBuilder::applyChanged (Component& component, const Value& change, Scope& scope)
{
    const auto* descriptor = component.getTypeInfo().findProperty (change.name);
    const Identifier changedName ("changed " + change.name.toString());

    if (descriptor == nullptr)
    {
        if (! standIns.contains (&component))
            report (component, changedName, "unknown property '" + change.name.toString() + "'", Value { changedName, {}, change.element });

        return;
    }

    // A changed handler is the handler of a signal emitted with the new value
    const ComponentSignal signal {
        .name = changedName,
        .connect = [this, property = change.name] (Component& target, ComponentSignal::Handler handler)
        {
            watchers.push_back (std::make_unique<YuiPropertyWatcher> (target, property, std::move (handler)));
        },
        .arguments = { { change.name, descriptor->type, descriptor->elementType } }
    };

    connectHandler (component, signal, change, scope);
}

void YuiBuilder::connectHandler (Component& component, const ComponentSignal& signal, const Value& value, Scope& scope)
{
    using Type = ComponentProperty::Type;

    static const Identifier takenProperty ("taken");

    const auto fail = [&] (const String& message)
    {
        report (component, signal.name, message, value);
        return false;
    };

    const auto parsed = YuiHandler::parse (value.text);

    if (parsed.failed())
        return (void) fail (parsed.getErrorMessage());

    const auto& handler = parsed.getReference();

    if (handler.argumentNames.size() > static_cast<int> (signal.arguments.size()))
        return (void) fail ("expected at most " + String (static_cast<int> (signal.arguments.size())) + " argument names");

    // The names the handler gives the arguments of the signal, then the indices of the repeats it is in, which an
    // argument of the same name hides
    auto localNames = handler.argumentNames;
    std::vector<ComponentSignal::Argument> localTypes (signal.arguments.begin(), signal.arguments.begin() + handler.argumentNames.size());
    const auto numArguments = handler.argumentNames.size();
    Array<var> indices;

    for (int i = 0; i < scope.indexNames.size(); ++i)
    {
        const auto& indexName = scope.indexNames[i];

        if (handler.argumentNames.contains (indexName))
            continue;

        localNames.add (indexName);
        localTypes.push_back ({ Identifier (indexName), Type::integer });
        indices.add (scope.indexValues[i]);
    }

    auto locals = std::make_shared<YuiHandlerArguments> (localNames, localTypes);

    // An argument that is an object, as the event of a press, is read through the name the handler gives it, as
    // an element is through its id: `e.x`
    struct EventArgument
    {
        String name;
        int index = 0;
        std::vector<Identifier> fieldNames;
        std::shared_ptr<YuiHandlerArguments> fields;
    };

    auto events = std::make_shared<std::vector<EventArgument>>();

    for (int i = 0; i < handler.argumentNames.size(); ++i)
    {
        const auto& fields = signal.arguments[static_cast<std::size_t> (i)].fields;

        if (fields.empty())
            continue;

        EventArgument event { handler.argumentNames[i], i };
        StringArray names;

        for (const auto& field : fields)
        {
            event.fieldNames.push_back (field.name);
            names.add (field.name.toString());
        }

        event.fields = std::make_shared<YuiHandlerArguments> (names, fields);
        events->push_back (std::move (event));
    }

    const DrawingScope::ComponentResolver resolver = [events, inner = resolverFor (scope)] (const String& name) -> Component*
    {
        for (const auto& event : *events)
            if (event.name == name)
                return event.fields.get();

        return inner (name);
    };

    struct Step
    {
        enum class Kind
        {
            action,
            send,
            emitToHost,
            navigate,
            focus,
            write,
            emitSignal,
            edit,
            take,
            pass,
            valueDrag,
            startDrag,
            condition
        };

        Kind kind = Kind::action;
        String actionName;
        WeakReference<Component> target;
        std::optional<FocusMove> focusMove;

        // The signal emitted, or the property written, edited or dragged
        Identifier name;
        std::vector<std::shared_ptr<PropertyExpression>> values;

        // An edit: what its editor opens over, the text it opens with, and the value of the text typed. That
        // value, and the formula of a drag, the first of its values, are read with the names of `typed`
        WeakReference<Component> anchor;
        Type editedType = Type::any;
        std::shared_ptr<PropertyExpression> shown;
        std::shared_ptr<PropertyExpression> parsed;
        std::shared_ptr<YuiHandlerArguments> typed;
        YuiValueDrag::Origin origin;

        // A condition, and the steps of each of its sides
        std::shared_ptr<PropertyExpression> condition;
        std::vector<Step> then;
        std::vector<Step> otherwise;
    };

    const auto compile = [&] (const String& text, std::optional<Type> type, Component* localsToUse)
    {
        return PropertyExpression::compile (component, text, type, resolver, localsToUse, baseDirectory);
    };

    const auto namesProperty = [] (const Expression& argument)
    {
        return argument.getKind() == Expression::Kind::symbol && detail::splitYuiPath (argument.getName()).has_value();
    };

    // The property a call writes, found as the one a link names: of an element or of a model
    const auto findWritten = [&] (const Expression& named, Step& step) -> const ComponentProperty*
    {
        const auto path = detail::splitYuiPath (named.getName());
        auto* target = resolve (scope, path->first, &component);

        if (auto* model = dynamic_cast<BindingModel*> (target))
            model->ensureProperty (path->second);

        const auto* property = target != nullptr ? target->getTypeInfo().findProperty (path->second) : nullptr;

        // Told as an expression reading the name tells it
        if (property == nullptr)
        {
            fail ("Unknown symbol '" + named.getName() + "'");
            return nullptr;
        }

        if (property->isReadOnly())
        {
            fail ("'" + named.getName() + "' is read-only");
            return nullptr;
        }

        step.target = target;
        step.name = path->second;
        return property;
    };

    // The names a value is read with beside those of the handler, as the text typed in an edit
    const auto makeLocalsWith = [&] (std::initializer_list<ComponentSignal::Argument> more)
    {
        auto names = localNames;
        auto types = localTypes;

        for (const auto& argument : more)
        {
            names.add (argument.name.toString());
            types.push_back (argument);
        }

        return std::make_shared<YuiHandlerArguments> (names, types);
    };

    // The signals of every component a call is for: a drag follows a press, and a drag and drop starts during one
    const auto isSignalOfEveryComponent = [&] (std::initializer_list<const char*> names)
    {
        return std::any_of (names.begin(), names.end(), [&] (const char* name)
        {
            return &signal == Component::getClassTypeInfo().findSignal (Identifier (name));
        });
    };

    int numDragCalls = 0;

    const auto compileCall = [&] (const YuiHandler::Call& call, Step& step) -> bool
    {
        std::size_t firstArgument = 0;
        const ComponentSignal* emitted = nullptr;
        std::optional<Type> writtenType;
        String enumLiteral;
        const auto isBare = call.target.isEmpty();

        // An edit opens over the component its handler is on, or over the one it is called on, unless that one
        // declares a signal of the name
        Component* editAnchor = nullptr;

        if (call.name == "edit")
            editAnchor = isBare ? &component : resolveComponent (scope, call.target, &component);

        if (editAnchor != nullptr && ! isBare && findDeclaredSignal (*editAnchor, Identifier (call.name)) != nullptr)
            editAnchor = nullptr;

        if (isBare && call.name == "action")
        {
            if (call.arguments.empty()
                || call.arguments[0].getKind() != Expression::Kind::constant
                || ! call.arguments[0].getConstantValue().isString())
                return fail ("action expects the name of the action as a string");

            step.actionName = call.arguments[0].getConstantValue().toString();
            firstArgument = 1;
        }
        else if (isBare && call.name == "send")
        {
            if (call.arguments.size() != 2 || call.arguments[0].getKind() != Expression::Kind::constant
                || ! call.arguments[0].getConstantValue().isString())
                return fail ("send expects a machine name as a string and an event name");

            step.actionName = call.arguments[0].getConstantValue().toString();
            if (machines == nullptr || machines->find (step.actionName) == nullptr)
                return fail ("Unknown machine '" + step.actionName + "'");

            step.kind = Step::Kind::send;
            writtenType = Type::string;
            firstArgument = 1;
        }
        else if (isBare && call.name == "emit")
        {
            if (call.arguments.empty() || call.arguments.size() > 2)
                return fail ("emit expects an event name and an optional value");

            step.kind = Step::Kind::emitToHost;
            writtenType = Type::string;
        }
        else if (isBare && call.name == "set")
        {
            if (call.arguments.size() != 2 || ! namesProperty (call.arguments[0]))
                return fail ("set expects the property to write, as element.property, then its value");

            const auto* property = findWritten (call.arguments[0], step);

            if (property == nullptr)
                return false;

            if (property->type == Type::enumeration)
            {
                enumLiteral = property->parseEnumValue (call.arguments[1].toString());
                if (enumLiteral.isEmpty())
                    return fail ("set expects one of " + property->getQualifiedEnumValues().joinIntoString (", "));

                writtenType = Type::string;
            }
            else if (ComponentProperty::isExpressionType (property->type))
                writtenType = property->type;

            step.kind = Step::Kind::write;
            firstArgument = 1;
        }
        else if (isBare && (call.name == "take" || call.name == "pass"))
        {
            if (! call.arguments.empty())
                return fail (call.name + " expects no argument");

            if (! signal.canBeTaken)
                return fail ("nothing is taken from the component in a handler of '" + signal.name.toString() + "', so " + call.name + " does nothing");

            step.kind = call.name == "take" ? Step::Kind::take : Step::Kind::pass;
        }
        else if (isBare && call.name == "drag")
        {
            if (! isSignalOfEveryComponent ({ "onPress" }))
                return fail ("drag follows a press: it is called in a handler of onPress");

            if ((call.arguments.size() != 1 && call.arguments.size() != 2) || ! namesProperty (call.arguments[0]))
                return fail ("drag expects the property to drag, as element.property, then its value while the pointer moves, or the property alone");

            const auto* property = findWritten (call.arguments[0], step);

            if (property == nullptr)
                return false;

            if (property->type != Type::number && property->type != Type::integer)
                return fail ("'" + call.arguments[0].getName() + "' is not dragged: drag takes a number or an integer");

            // The value is read with where the drag started, how far the pointer went and the keys held
            step.kind = Step::Kind::valueDrag;
            step.typed = makeLocalsWith ({ { Identifier ("start"), property->type },
                                           { Identifier ("dx"), Type::number },
                                           { Identifier ("dy"), Type::number },
                                           { Identifier ("shift"), Type::boolean },
                                           { Identifier ("ctrl"), Type::boolean },
                                           { Identifier ("alt"), Type::boolean },
                                           { Identifier ("command"), Type::boolean } });

            const auto formula = call.arguments.size() == 2 ? call.arguments[1].toString()
                                                            : String ("clamp (start + (dx - dy) * (shift ? 0.0005 : 0.005), 0, 1)");

            auto compiled = compile (formula, property->type, step.typed.get());

            if (compiled.failed())
                return fail (compiled.getErrorMessage());

            step.values.push_back (std::move (compiled.getReference()));
            step.origin = { value.element, value.property, numDragCalls++ };
            firstArgument = call.arguments.size();

            // A drag this call started before the document was built again goes on with what it is compiled to now
            for (const auto& drag : valueDrags)
                if (auto* written = step.target.get(); written != nullptr && drag->isFrom (component, step.origin))
                    drag->resume (*written, step.values.front(), step.typed);
        }
        else if (isBare && call.name == "startDrag")
        {
            if (! isSignalOfEveryComponent ({ "onPress", "onDrag", "onLongPress" }))
                return fail ("startDrag starts during a press: it is called in a handler of onPress, onDrag or onLongPress");

            if (call.arguments.size() != 2)
                return fail ("startDrag expects the type of what is dragged, which the dropTypes of a component name, then its value");

            step.kind = Step::Kind::startDrag;
            writtenType = Type::string;
        }
        else if (editAnchor != nullptr)
        {
            if (valueEditor == nullptr)
                return fail ("edit has no value editor to open: link yup_gui_widgets, or set one with setValueEditor");

            if ((call.arguments.size() != 1 && call.arguments.size() != 3) || ! namesProperty (call.arguments[0]))
                return fail ("edit expects the property to edit, as element.property, then the text shown and the value of the text typed, or neither");

            const auto* property = findWritten (call.arguments[0], step);

            if (property == nullptr)
                return false;

            if (property->type != Type::number && property->type != Type::integer && property->type != Type::string)
                return fail ("'" + call.arguments[0].getName() + "' is not edited as a text: edit takes a number, an integer or a string");

            step.kind = Step::Kind::edit;
            step.anchor = editAnchor;
            step.editedType = property->type;

            if (call.arguments.size() == 3)
            {
                auto shown = compile (call.arguments[1].toString(), std::nullopt, locals.get());

                if (shown.failed())
                    return fail (shown.getErrorMessage());

                step.shown = std::move (shown.getReference());

                // What was typed is read as `text`, and the number it starts with as `input`
                step.typed = makeLocalsWith ({ { Identifier ("text"), Type::string }, { Identifier ("input"), Type::number } });

                auto typedValue = compile (call.arguments[2].toString(), property->type, step.typed.get());

                if (typedValue.failed())
                    return fail (typedValue.getErrorMessage());

                step.parsed = std::move (typedValue.getReference());
            }

            firstArgument = call.arguments.size();
        }
        else
        {
            const auto callee = isBare ? call.name : call.target + "." + call.name;
            auto* target = ! isBare ? resolve (scope, call.target, &component) : nullptr;

            if (target == nullptr)
                return fail ("unknown function '" + callee + "'");

            step.name = Identifier (call.name);
            emitted = findDeclaredSignal (*target, step.name);

            if (emitted == nullptr && (call.name == "focus" || call.name == "moveFocus"))
            {
                if (dynamic_cast<BindingModel*> (target) != nullptr)
                    return fail (callee + " requires a component");

                step.target = target;
                step.kind = Step::Kind::focus;
                if (call.name == "focus")
                    return call.arguments.empty() || fail (callee + " expects no arguments");

                const auto direction = call.arguments.size() == 1 && call.arguments[0].getKind() == Expression::Kind::symbol
                                         ? call.arguments[0].getName()
                                         : String();
                if (direction == "FocusMove.first")
                    step.focusMove = FocusMove::first;
                else if (direction == "FocusMove.last")
                    step.focusMove = FocusMove::last;
                else if (direction == "FocusMove.next")
                    step.focusMove = FocusMove::next;
                else if (direction == "FocusMove.previous")
                    step.focusMove = FocusMove::previous;
                else if (direction == "FocusMove.left")
                    step.focusMove = FocusMove::left;
                else if (direction == "FocusMove.right")
                    step.focusMove = FocusMove::right;
                else if (direction == "FocusMove.up")
                    step.focusMove = FocusMove::up;
                else if (direction == "FocusMove.down")
                    step.focusMove = FocusMove::down;
                else
                    return fail (callee + " expects FocusMove.first, FocusMove.last, FocusMove.next, FocusMove.previous, FocusMove.left, FocusMove.right, FocusMove.up or FocusMove.down");

                return true;
            }

            if (emitted == nullptr && dynamic_cast<YuiPageSlot*> (target) != nullptr
                && (call.name == "push" || call.name == "replace" || call.name == "pop" || call.name == "close" || call.name == "retry"))
            {
                const auto needsPath = call.name == "push" || call.name == "replace";
                if (call.arguments.size() != (needsPath ? 1u : 0u))
                    return fail (callee + (needsPath ? " expects a page path" : " expects no arguments"));
                writtenType = Type::string;
                step.kind = Step::Kind::navigate;
            }
            else if (emitted == nullptr)
                return fail ("'" + callee + "' is not a signal declared by a component");
            else
                step.kind = Step::Kind::emitSignal;

            step.target = target;
        }

        // The arguments are evaluated each time the signal is emitted, typed as the emitted signal declares them, or as
        // the property written. Of what is dragged and dropped the type is a text, and the value whatever it is
        for (std::size_t i = firstArgument; i < call.arguments.size(); ++i)
        {
            const auto argIndex = i - firstArgument;
            auto type = (step.kind == Step::Kind::startDrag || step.kind == Step::Kind::emitToHost) && argIndex > 0 ? std::nullopt : writtenType;

            if (emitted != nullptr && argIndex < emitted->arguments.size())
                if (const auto declared = emitted->arguments[argIndex].type; ComponentProperty::isExpressionType (declared))
                    type = declared;

            auto compiled = compile (enumLiteral.isEmpty() ? call.arguments[i].toString() : enumLiteral.quoted(), type, locals.get());

            if (compiled.failed())
                return fail (compiled.getErrorMessage());

            if (step.kind == Step::Kind::write && step.name == StringRef ("focusOrder") && dynamic_cast<BindingModel*> (step.target.get()) == nullptr
                && ! compiled.getReference()->hasInputs() && static_cast<int> (compiled.getReference()->evaluate()) < 0)
                return fail ("focusOrder must be non-negative");

            if (step.kind == Step::Kind::emitToHost && argIndex == 1)
            {
                const auto payload = compiled.getReference()->getType();
                if (payload != Type::string && payload != Type::integer && payload != Type::number && payload != Type::boolean)
                    return fail ("emit takes a string, number or boolean payload");
            }

            step.values.push_back (std::move (compiled.getReference()));
        }

        return true;
    };

    // An event is read by the fields its signal declares: told here, with the name the handler gives it, where the
    // expression reading it would only tell an unknown symbol
    const std::function<bool (const Expression&)> readsEventFields = [&] (const Expression& expression)
    {
        if (expression.getKind() == Expression::Kind::symbol)
        {
            const auto& name = expression.getName();
            const auto eventName = name.upToFirstOccurrenceOf (".", false, false);
            const auto fieldName = name.fromFirstOccurrenceOf (".", false, false).upToFirstOccurrenceOf (".", false, false);

            for (const auto& event : *events)
            {
                if (event.name != eventName)
                    continue;

                if (fieldName.isEmpty())
                    return fail ("'" + eventName + "' is read by its fields, as " + eventName + "." + event.fieldNames.front().toString());

                const auto isField = std::any_of (event.fieldNames.begin(), event.fieldNames.end(), [&] (const Identifier& field)
                {
                    return field.toString() == fieldName;
                });

                if (! isField)
                    return fail ("'" + eventName + "." + fieldName + "' is not a field of the event of '" + signal.name.toString() + "'");
            }

            return true;
        }

        for (int i = 0; i < expression.getNumInputs(); ++i)
            if (! readsEventFields (expression.getInput (i)))
                return false;

        return true;
    };

    const std::function<bool (const std::vector<YuiHandler::Statement>&, std::vector<Step>&)> compileStatements =
        [&] (const std::vector<YuiHandler::Statement>& statements, std::vector<Step>& compiledSteps)
    {
        for (const auto& statement : statements)
        {
            Step step;

            if (statement.condition.has_value())
            {
                if (! readsEventFields (*statement.condition))
                    return false;

                auto condition = compile (statement.condition->toString(), Type::boolean, locals.get());

                if (condition.failed())
                    return fail (condition.getErrorMessage());

                step.kind = Step::Kind::condition;
                step.condition = std::move (condition.getReference());

                if (! compileStatements (statement.then, step.then) || ! compileStatements (statement.otherwise, step.otherwise))
                    return false;
            }
            else if (! std::all_of (statement.call.arguments.begin(), statement.call.arguments.end(), readsEventFields)
                     || ! compileCall (statement.call, step))
            {
                return false;
            }

            compiledSteps.push_back (std::move (step));
        }

        return true;
    };

    auto steps = std::make_shared<std::vector<Step>>();

    if (! compileStatements (handler.statements, *steps))
        return;

    signal.connect (component, [this, locals, events, numArguments, indices, source = WeakReference<Component> (&component), madeFor = scope.weak_from_this(), steps = std::shared_ptr<const std::vector<Step>> (std::move (steps))] (const Array<var>& signalArguments)
    {
        if (madeFor.expired() || (isBuilding && (machines != nullptr || emitToHost != nullptr)))
            return;

        // A call may have the document built again, which destroys this function while it runs: what it reads is held here
        auto& owner = *this;
        const auto heldLocals = locals;
        const auto heldEvents = events;
        const auto heldSteps = steps;
        const auto heldScope = madeFor;
        const auto heldSource = source;

        auto localValues = signalArguments;
        localValues.resize (numArguments);
        localValues.addArray (indices);

        auto* event = ! signalArguments.isEmpty() ? signalArguments.getReference (0).getDynamicObject() : nullptr;

        // Set for each call, as a call emitting a signal can run this handler again
        const auto setLocals = [&]
        {
            heldLocals->setValues (localValues);

            for (const auto& argument : *heldEvents)
            {
                Array<var> fieldValues;

                if (const auto* object = signalArguments[argument.index].getDynamicObject())
                    for (const auto& name : argument.fieldNames)
                        fieldValues.add (object->getProperty (name));

                argument.fields->setValues (fieldValues);
            }
        };

        // Returns false once the scope is gone with the build the handler was made by: the calls left are of an
        // interface that is no more
        const std::function<bool (const std::vector<Step>&)> run = [&] (const std::vector<Step>& stepsToRun)
        {
            for (const auto& step : stepsToRun)
            {
                if (heldScope.expired())
                    return false;

                setLocals();

                if (step.kind == Step::Kind::condition)
                {
                    if (! run (step.condition->evaluate() ? step.then : step.otherwise))
                        return false;

                    continue;
                }

                if (step.kind == Step::Kind::take || step.kind == Step::Kind::pass)
                {
                    if (event != nullptr)
                        event->setProperty (takenProperty, step.kind == Step::Kind::take);

                    continue;
                }

                if (step.kind == Step::Kind::valueDrag)
                {
                    auto* pressed = heldSource.get();
                    auto* target = step.target.get();

                    std::erase_if (owner.valueDrags, [] (const auto& drag)
                    {
                        return drag->isFinished();
                    });

                    if (pressed != nullptr && target != nullptr && target->isEnabled())
                        owner.valueDrags.push_back (std::make_unique<YuiValueDrag> (*pressed, *target, step.name, step.values.front(), step.typed, localValues, step.origin));

                    continue;
                }

                auto callArguments = signalArguments;

                if (! step.values.empty())
                {
                    callArguments.clearQuick();

                    for (const auto& argument : step.values)
                        callArguments.add (argument->evaluate());
                }

                if (step.kind == Step::Kind::startDrag)
                {
                    struct DragSource final : DragAndDropSource
                    {
                    };

                    auto* dragged = heldSource.get();

                    if (dragged == nullptr || DragAndDropManager::getInstance()->isDragging())
                        continue;

                    DynamicObject::Ptr payload (new DynamicObject());
                    payload->setProperty ("type", callArguments[0].toString());
                    payload->setProperty ("value", callArguments[1]);

                    DragAndDropSource::DragOptions options;
                    options.withData (DragAndDropData().withNativeObject (var (payload.get())));

                    const auto position = event != nullptr ? VariantConverter<Point<float>>::fromVar (event->getProperty ("position"))
                                                           : dragged->getLocalBounds().getCenter();

                    // The component stays where it is: a picture of it follows the pointer, held where it was pressed, in
                    // the window that painted it
                    if (auto* native = dragged->getNativeComponent())
                        if (auto* graphicsContext = native->getGraphicsContext())
                            if (const auto picture = dragged->snapshotToImage (*graphicsContext); picture.isValid())
                                options.withDragImage (picture, position).withImageInTopLevelComponent (true);

                    // A finger keeps the drag it started, where it is on the screen
                    if (const auto touchIndex = event != nullptr ? static_cast<int> (event->getProperty ("touchIndex")) : -1; touchIndex >= 0)
                        options.withTouchPointer (touchIndex, dragged->localToScreen (position));

                    DragSource dragSource;
                    DragAndDropManager::getInstance()->startDragging (dragSource, *dragged, std::move (options));
                }
                else if (step.kind == Step::Kind::edit)
                {
                    auto* target = step.target.get();
                    auto* anchor = step.anchor.get();

                    // Nothing is edited of a component that is disabled, as a control that is locked
                    if (owner.valueEditor == nullptr || target == nullptr || anchor == nullptr || ! target->isEnabled())
                        continue;

                    const auto text = step.shown != nullptr ? toEditedText (step.shown->evaluate())
                                                            : readEditedText (owner.bindings, *target, step.name);

                    auto onCommit = [&owner, heldScope, heldSteps, &step, localValues] (const String& typed)
                    {
                        auto* edited = step.target.get();

                        if (heldScope.expired() || edited == nullptr || ! edited->isEnabled())
                            return;

                        var value;

                        if (step.parsed != nullptr)
                        {
                            auto typedValues = localValues;
                            typedValues.add (typed);
                            typedValues.add (readLeadingNumber (typed).value_or (0.0));

                            step.typed->setValues (typedValues);
                            value = step.parsed->evaluate();
                        }
                        else
                        {
                            value = readEditedValue (owner.bindings, *edited, step.name, step.editedType, typed);
                        }

                        // The write goes through the property, which keeps the value in what it takes, as a slider its range
                        if (! value.isVoid())
                            edited->setProperty (step.name, value);
                    };

                    // Where the popups of the anchor go, or in the root when that is outside the document, whose styles
                    // would not reach the editor
                    auto* parent = anchor->getPopupParentComponent();
                    auto* root = owner.getRoot();
                    auto* ancestor = parent;

                    while (ancestor != nullptr && ancestor != root)
                        ancestor = ancestor->getParentComponent();

                    owner.valueEditor->open (*anchor, text, ancestor != nullptr ? parent : root, std::move (onCommit));
                }
                else if (step.kind == Step::Kind::write)
                {
                    if (auto* target = step.target.get())
                        target->setProperty (step.name, callArguments[0]);
                }
                else if (step.kind == Step::Kind::emitSignal)
                {
                    if (auto* target = step.target.get())
                        owner.emit (*target, step.name, callArguments);
                }
                else if (step.kind == Step::Kind::send)
                {
                    if (! owner.isBuilding && owner.machines != nullptr)
                        owner.machines->send (step.actionName, callArguments[0].toString());
                }
                else if (step.kind == Step::Kind::emitToHost)
                {
                    if (! owner.isBuilding && owner.emitToHost != nullptr)
                    {
                        const auto forward = owner.emitToHost;
                        forward (callArguments);
                    }
                }
                else if (step.kind == Step::Kind::focus)
                {
                    if (auto* target = step.target.get(); target != nullptr && ! owner.isBuilding)
                    {
                        if (step.focusMove)
                            target->moveKeyboardFocus (*step.focusMove);
                        else
                            target->takeKeyboardFocus();
                    }
                }
                else if (step.kind == Step::Kind::navigate)
                {
                    if (auto* slot = dynamic_cast<YuiPageSlot*> (step.target.get()); slot != nullptr && ! owner.isBuilding)
                        slot->request (step.name.toString(), step.values.empty() ? String() : callArguments[0].toString());
                }
                else
                {
                    owner.invokeAction (step.actionName, callArguments);
                }
            }

            return true;
        };

        run (*heldSteps);
    });
}

void YuiBuilder::emit (Component& component, const Identifier& signal, const Array<var>& arguments)
{
    std::vector<ComponentSignal::Handler> handlers;

    for (const auto& connection : connections)
        if (connection.component == &component && connection.signal == signal)
            handlers.push_back (connection.handler);

    for (const auto& handler : handlers)
        handler (arguments);
}

const ComponentSignal* YuiBuilder::findDeclaredSignal (const Component& component, const Identifier& signal) const
{
    for (const auto* info = &component.getTypeInfo(); info != nullptr; info = info->getBaseTypeInfo())
    {
        const auto isDeclared = std::any_of (composites.begin(), composites.end(), [info] (const auto& entry)
        {
            return entry.second.info.get() == info;
        });

        if (! isDeclared)
            continue;

        for (const auto& declared : info->getOwnSignals())
            if (declared.name == signal)
                return &declared;
    }

    return nullptr;
}

Result YuiBuilder::report (const String& message, const DataTree& element, const Identifier& property)
{
    diagnostics.push_back ({ .message = message, .element = element, .property = property });
    return Result::fail (message);
}

void YuiBuilder::report (const Component& component, const Identifier& name, const String& message, const Value& value)
{
    report (component.getTypeInfo().getTypeName().toString() + "." + name.toString() + ": " + message, value.element, value.property);
}

//==============================================================================

Component* YuiBuilder::resolveComponent (const Scope& scope, const String& name, Component* self) const
{
    if (self != nullptr && name == "self")
        return self;

    if (self != nullptr && name == "parent")
        return self->getParentComponent();

    // A turn of a repeat reads what the scope around it holds
    if (scope.outer != nullptr)
    {
        if (const auto found = scope.ids.find (name); found != scope.ids.end())
            return found->second;

        return resolveComponent (*scope.outer, name);
    }

    if (name == "root")
        return scope.root;

    if (const auto found = scope.ids.find (name); found != scope.ids.end())
        return found->second;

    return nullptr;
}

Component* YuiBuilder::resolve (const Scope& scope, const String& name, Component* self) const
{
    if (auto* component = resolveComponent (scope, name, self))
        return component;

    if (const auto found = models.find (name); found != models.end())
        return found->second.get();

    return nullptr;
}

DrawingScope::ComponentResolver YuiBuilder::resolverFor (const Scope& scope) const
{
    // What is given the resolver may outlive the build its scope is of, as a drawing something still holds does: it
    // then finds nothing
    return [this, scopeToUse = scope.weak_from_this()] (const String& name) -> Component*
    {
        const auto alive = scopeToUse.lock();
        return alive != nullptr ? resolve (*alive, name) : nullptr;
    };
}

DrawingScope::ComponentResolver YuiBuilder::getComponentResolver() const
{
    return [this] (const String& name) -> Component*
    {
        if (! scopes.empty())
            if (auto* component = resolveComponent (*scopes.front(), name))
                return component;

        if (const auto found = models.find (name); found != models.end())
            return found->second.get();

        return nullptr;
    };
}

} // namespace yup

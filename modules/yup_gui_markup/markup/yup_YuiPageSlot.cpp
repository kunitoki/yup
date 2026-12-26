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

class YuiPageSlot final : public Component
                        , private ComponentDocument::Listener
                        , private YuiDocument::Listener
{
public:
    YuiPageSlot()
    {
        setOpaque (false);
        setWantsMouseEvents (false, true);
    }

    ~YuiPageSlot() override
    {
        if (page != nullptr)
            page->getDocument().removeListener (static_cast<YuiDocument::Listener*> (this));
    }

    static const ComponentTypeInfo& getClassTypeInfo()
    {
        using Type = ComponentProperty::Type;
        static const auto info = ComponentTypeBuilder<YuiPageSlot> ("PageSlot")
                                     .description ("An inline .yui document with path-based Back history.")
                                     .property ("source", &YuiPageSlot::getSource, &YuiPageSlot::setSource, String(), "The requested .yui path, empty to close.")
                                     .readOnly ("currentSource", &YuiPageSlot::getCurrentSource, String(), "The path of the page being shown.")
                                     .readOnly ("canGoBack", &YuiPageSlot::canGoBack, false, "Whether pop can restore a page.")
                                     .readOnly ("canRetry", &YuiPageSlot::canRetry, false, "Whether retry can repeat a failed request.")
                                     .signal ({
                                         .name = "onEvent",
                                         .connect = [] (Component& component, ComponentSignal::Handler handler)
                                         {
                                             static_cast<YuiPageSlot&> (component).onEvent = std::move (handler);
                                         },
                                         .description = "An event emitted by the current page.",
                                         .arguments = { { "event", Type::any, Type::any, { { "name", Type::string }, { "kind", Type::string }, { "text", Type::string }, { "number", Type::number }, { "boolean", Type::boolean } } } }
                                     })
                                     .build();
        return info;
    }

    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

    void resized() override
    {
        if (page != nullptr)
            page->setBounds (getLocalBounds());
    }

    void request (const String& operation, const String& path = {})
    {
        auto* document = YuiDocument::findDocumentFor (this);
        if (document == nullptr)
            return;

        if (operation == "select" && ! pending.empty() && pending.back().operation == "select")
            pending.pop_back();

        pending.push_back ({ operation, path, document->getLoadGeneration() });
        document->builder.scheduleUpdate();
    }

    void apply()
    {
        auto* document = YuiDocument::findDocumentFor (this);
        if (document == nullptr || applying || delivering)
            return;

        const WeakReference<Component> self (this);
        const auto generation = document->getLoadGeneration();
        const auto couldRetry = canRetry();
        applying = true;
        auto requests = std::exchange (pending, {});
        WeakReference<Component> refreshing (std::exchange (refresh, false) ? page.get() : nullptr);

        for (auto& next : requests)
        {
            if (next.operation != "select" && next.operation != "retry" && next.generation != generation)
                continue;

            if (next.operation == "retry")
            {
                if (! canRetry())
                    continue;
                next = *failed;
            }

            if (next.operation == "pop")
            {
                if (history.empty())
                    continue;
                next.path = history.back();
            }
            if (next.operation == "select" && next.path != requested)
                continue;

            if (next.operation == "reload")
                refreshing = nullptr;
            navigate (*document, next);
            if (self == nullptr)
                return;
            if (document->getLoadGeneration() != generation)
                break;
        }

        if (refreshing != nullptr && refreshing.get() == page.get() && document->getLoadGeneration() == generation)
        {
            navigate (*document, { "reload", current, generation });
            if (self == nullptr)
                return;
        }

        if (page != nullptr)
        {
            auto& child = page->getDocument();
            if (document->isLoading || outermost (*document).isLoading)
            {
                if (requests.empty() && refreshing == nullptr)
                    child.builder.applyPages();
                if (self != nullptr)
                    forwardProblems (*document, child, current);
            }
            else
            {
                child.applyPendingChanges();
            }
        }

        if (self != nullptr && document->isLoading)
            for (const auto& problem : failureDiagnostics)
                document->report (nullptr, problem);
        if (self != nullptr)
        {
            applying = false;
            if (couldRetry != canRetry())
                notifyPropertyChanged ("canRetry");
        }
    }

    void updateModel (const String& name, BindingProvider* provider)
    {
        if (page == nullptr)
            return;
        auto& child = page->getDocument();
        if (provider != nullptr)
            child.setModel (name, *provider);
        else
            child.removeModel (name);
        refresh = true;
        requestRefresh();
    }

private:
    struct Request
    {
        String operation, path;
        uint32 generation;
    };

    String getSource() const { return requested; }
    String getCurrentSource() const { return current; }
    bool canGoBack() const { return ! history.empty(); }
    bool canRetry() const { return failed.has_value(); }

    void setSource (const String& path)
    {
        if (requested == path)
            return;

        requested = path;
        request ("select", path);
    }

    static YuiDocument& outermost (YuiDocument& document)
    {
        auto* root = &document;
        while (root->parentDocument != nullptr)
            root = root->parentDocument.get();
        return *root;
    }

    static std::filesystem::path asPath (const String& name)
    {
        return std::filesystem::path (reinterpret_cast<const char8_t*> (name.replaceCharacter ('\\', '/').toRawUTF8()));
    }

    static String relativeTo (const String& main, const String& file)
    {
        if (file.contains ("://") || file.startsWith ("//") || file.startsWith ("\\\\"))
            return file;

        if (! File::isAbsolutePath (main) && ! File::isAbsolutePath (file))
            return detail::resolveRelativeYuiPath (main, file);

        const auto path = (asPath (main).parent_path() / asPath (file)).lexically_normal().generic_u8string();
        return String::fromUTF8 (reinterpret_cast<const char*> (path.c_str()));
    }

    // The ordinary asset reader can fall back to the working directory. A runtime document
    // outside its source must instead be supplied explicitly by the application.
    static std::optional<String> readPage (YuiDocument& source, const String& path, YuiParser::ParseResult* compiled = nullptr)
    {
        if (! path.endsWithIgnoreCase (".yui") || path.contains ("://") || path.startsWith ("//") || path.startsWith ("\\\\"))
            return std::nullopt;

        const auto base = source.getBaseDirectory();
        const auto file = asPath (path);
        bool external = File::isAbsolutePath (path) || file.has_root_path() || path.startsWith ("../") || path.containsChar (':');
        if (base != File() && ! external)
        {
            std::error_code error;
            const auto folder = std::filesystem::weakly_canonical (asPath (base.getFullPathName()), error);
            if (error)
                return std::nullopt;
            const auto target = std::filesystem::weakly_canonical (folder / file, error);
            const auto relative = target.lexically_relative (folder);
            external = error || relative.empty() || *relative.begin() == "..";
        }

        const bool loader = source.assetLoader != nullptr;
        if (source.assetReader != nullptr && (! external || ! loader))
        {
            const auto read = source.assetReader;
            if (const auto bytes = read (path))
                return detail::readYuiResource (bytes->getData(), bytes->getSize(), compiled);
        }

        if (external || base == File() || loader)
            return std::nullopt;

        const auto target = base.getChildFile (path);
        if (target.existsAsFile())
            return target.loadFileAsString();
        return std::nullopt;
    }

    void receive (const Array<var>& args)
    {
        if (onEvent == nullptr || delivering)
            return;
        const WeakReference<Component> self (this);
        delivering = true;
        const auto value = args.size() > 1 ? args[1] : var();
        const auto kind = value.isVoid() ? "none" : value.isBool() ? "boolean" : value.isString() ? "string" : "number";
        const auto handler = onEvent;
        handler ({ var::object ({ { "name", args[0] }, { "kind", kind }, { "text", value.toString() },
                                 { "number", static_cast<double> (value) }, { "boolean", static_cast<bool> (value) } }) });
        if (self != nullptr)
            delivering = false;
    }

    void configure (YuiDocument& parent, YuiDocument& child, const String& path)
    {
        auto& source = outermost (parent);
        child.parentDocument = &parent;
        child.pagePath = path;
        child.setShowingPlaceholders (parent.isShowingPlaceholders());
        if (source.getBaseDirectory() != File())
            child.setBaseDirectory (source.getBaseDirectory().getChildFile (path).getParentDirectory());

        for (const auto& [name, model] : parent.builder.models)
            if (auto* provider = model->getProvider())
                child.setModel (name, *provider);

        child.setFallbackAction ([host = WeakReference<YuiDocument> (&parent)] (const String& name, const Array<var>& args)
        {
            if (host != nullptr)
                host->builder.invokeAction (name, args);
        });
        child.builder.emitToHost = [slot = WeakReference<Component> (this)] (const Array<var>& args)
        {
            if (slot != nullptr)
                static_cast<YuiPageSlot*> (slot.get())->receive (args);
        };
        child.setAssetReader ([origin = WeakReference<YuiDocument> (&source), &child] (const String& asset) -> std::optional<MemoryBlock>
        {
            if (origin == nullptr)
                return std::nullopt;
            const auto resolved = relativeTo (child.pagePath, asset);
            child.pageAssets[resolved] = asset;
            return origin->readAsset (resolved);
        });
    }

    void navigate (YuiDocument& parent, const Request& next)
    {
        auto& source = outermost (parent);
        const auto path = next.path.isEmpty() ? String() : relativeTo (parent.pagePath, next.path);
        const bool reload = next.operation == "reload";
        const bool publish = ! reload && next.operation != "select";
        const auto generation = parent.getLoadGeneration();
        const WeakReference<Component> self (this);
        const auto stale = [&] { return self == nullptr || parent.getLoadGeneration() != generation; };
        const auto selection = requested;
        std::set<String> reads;
        const auto recordFailure = [&]
        {
            clearProblems (parent);
            failed = next;
            attempted = std::move (reads);
        };
        const auto fail = [&] (const String& message)
        {
            recordFailure();
            DataTreeDiagnostic diagnostic { .message = "PageSlot: " + message, .element = parent.builder.findElementFor (this), .property = "source" };
            if (parent.sourceMap != nullptr)
                diagnostic = parent.sourceMap->locate (diagnostic);
            failureDiagnostics.push_back (diagnostic);
            parent.report (nullptr, diagnostic);
        };

        if (publish && parent.getBindings().hasBinding (*this, "source"))
            return fail ("Navigate a computed source through its inputs");
        if (next.operation == "push" && path.isEmpty())
            return fail ("push expects a non-empty .yui path");

        std::unique_ptr<YuiView> candidate;
        const bool replace = path.isNotEmpty() && (page == nullptr || path != page->getDocument().pagePath);

        if (replace || reload)
        {
            follow (&source);
            reads.insert (path);
            YuiParser::ParseResult parsed;
            const auto text = readPage (source, path, &parsed);
            if (stale() || requested != selection)
                return;

            if (! text.has_value() && ! parsed.document.isValid() && parsed.wasOk())
                return fail ("Cannot load '" + path + "'");

            int depth = 0;
            for (auto* ancestor = &parent; ancestor != nullptr; ancestor = ancestor->parentDocument.get())
            {
                if (++depth > 16)
                    return fail ("More than 16 nested pages");
                if (ancestor->pagePath == path)
                    return fail ("Recursive page '" + path + "'");
                if (source.getBaseDirectory() != File() && ancestor->pagePath.isNotEmpty())
                {
                    const auto file = source.getBaseDirectory().getChildFile (path);
                    const auto other = source.getBaseDirectory().getChildFile (ancestor->pagePath);
                    if (file.existsAsFile() && other.existsAsFile() && file.getFileIdentifier() != 0 && file.getFileIdentifier() == other.getFileIdentifier())
                        return fail ("Recursive page '" + path + "'");
                }
            }

            if (text.has_value())
            {
                parsed = YuiParser::parse (*text, [&] (const String& file)
                {
                    if (stale())
                        return std::optional<String>();
                    const auto dependency = relativeTo (path, file);
                    reads.insert (dependency);
                    return readPage (source, dependency);
                }, path.fromLastOccurrenceOf ("/", false, false));
            }

            if (stale() || requested != selection)
                return;

            // Validate a changed document with nested pages before patching the live tree.
            const auto stage = replace || (parsed.wasOk() && ! parsed.document.isEquivalentTo (page->getDocument().getTree())
                                           && parsed.document.findDescendant ([] (const DataTree& node) { return node.getType() == Identifier ("PageSlot"); }).isValid());
            if (stage)
            {
                candidate = std::make_unique<YuiView>();
                configure (parent, candidate->getDocument(), path);
            }

            auto& child = (stage ? candidate : page)->getDocument();
            const auto loaded = child.load (parsed);
            if (stale() || requested != selection)
                return;

            bool nestedFailure = false;
            for (const auto& slot : child.builder.pageSlots)
                if (auto* nested = static_cast<YuiPageSlot*> (slot.get()); nested != nullptr && nested->failed.has_value())
                {
                    reads.insert (nested->attempted.begin(), nested->attempted.end());
                    nestedFailure = true;
                }

            if (loaded.failed() || nestedFailure)
            {
                recordFailure();
                forwardProblems (parent, child, next.path, true);
                return;
            }

            if (stage && ! replace)
            {
                auto& active = page->getDocument();
                const auto result = active.load (parsed);
                if (stale() || requested != selection)
                    return;
                if (result.failed())
                {
                    recordFailure();
                    forwardProblems (parent, active, next.path, true);
                    return;
                }
            }
        }

        const auto before = canGoBack();
        if (publish && requested != next.path)
        {
            requested = next.path;
            notifyPropertyChanged ("source");
            if (stale() || requested != next.path)
                return;

            if (const auto link = parent.getBindings().findLinkedModel (*this, "source"))
            {
                const auto actual = link->model->getProperty (link->property).toString();
                if (actual != next.path)
                {
                    requested = actual;
                    notifyPropertyChanged ("source");
                    if (! stale() && requested == actual)
                    {
                        if (actual != current)
                            request ("select", actual);
                        fail ("Model did not accept '" + next.path + "'");
                    }
                    return;
                }
            }
        }

        if (! reload || ! failed.has_value() || failed->operation == "reload")
        {
            clearProblems (parent);
            failed.reset();
            attempted.clear();
        }
        if (path.isEmpty())
        {
            history.clear();
            follow (nullptr);
        }
        else if (next.operation == "pop")
            history.pop_back();
        else if (next.operation == "push" && replace && current.isNotEmpty())
            history.push_back (current);

        if (replace || path.isEmpty())
        {
            const auto hadFocus = hasFocusWithin();
            if (page != nullptr)
                page->getDocument().removeListener (static_cast<YuiDocument::Listener*> (this));
            page = std::move (candidate);
            if (stale())
                return;
            if (page != nullptr)
            {
                page->getDocument().addListener (static_cast<YuiDocument::Listener*> (this));
                addAndMakeVisible (*page);
                if (stale())
                    return;
                resized();
            }
            if (! stale() && hadFocus && ! moveKeyboardFocus (FocusMove::first) && ! stale() && getParentComponent() != nullptr)
                getParentComponent()->takeKeyboardFocus();
            if (stale())
                return;
            repaint();
        }
        if (replace || reload || path.isEmpty())
            dependencies = std::move (reads);
        if (current != next.path)
        {
            current = next.path;
            notifyPropertyChanged ("currentSource");
        }
        if (! stale() && before != canGoBack())
            notifyPropertyChanged ("canGoBack");
        if (! stale() && page != nullptr)
            forwardProblems (parent, page->getDocument(), current);
    }

    void clearProblems (YuiDocument& parent)
    {
        failureDiagnostics.clear();
        const auto element = parent.builder.findElementFor (this);
        std::erase_if (parent.diagnostics, [&] (const auto& diagnostic)
        {
            return diagnostic.element == element && diagnostic.message.startsWith ("PageSlot:");
        });
    }

    void forwardProblems (YuiDocument& parent, const YuiDocument& child, const String& path, bool remember = false)
    {
        const WeakReference<Component> self (this);
        const auto problems = child.getDiagnostics();
        for (auto problem : problems)
        {
            problem.source = problem.source.isEmpty() ? path : relativeTo (path, problem.source);
            problem.element = parent.builder.findElementFor (this);
            problem.message = "PageSlot: " + problem.message;
            if (remember)
                failureDiagnostics.push_back (problem);
            parent.report (nullptr, problem);
            if (self == nullptr)
                return;
        }
    }

    void requestRefresh()
    {
        if (auto* document = YuiDocument::findDocumentFor (this))
            document->builder.scheduleUpdate();
    }

    void documentAssetChanged (ComponentDocument&, const String& path) override
    {
        if (page != nullptr)
        {
            auto& child = page->getDocument();
            if (const auto asset = child.pageAssets.find (path); asset != child.pageAssets.end())
            {
                const WeakReference<Component> self (this);
                const auto name = asset->second;
                child.notifyAssetChanged (name);
                if (self == nullptr)
                    return;
            }
        }

        if (failed.has_value() && attempted.contains (path))
            request ("retry");
        else if (dependencies.contains (path))
        {
            refresh = true;
            requestRefresh();
        }
    }

    void documentLoaded (YuiDocument&, const Result&) override {}

    void documentDiagnosed (YuiDocument& child, const DataTreeDiagnostic&) override
    {
        if (auto* parent = YuiDocument::findDocumentFor (this))
            forwardProblems (*parent, child, current);
    }

    ComponentSignal::Handler onEvent;
    String requested, current;
    std::vector<String> history;
    std::deque<Request> pending;
    std::optional<Request> failed;
    std::set<String> dependencies, attempted;
    std::vector<DataTreeDiagnostic> failureDiagnostics;
    std::unique_ptr<YuiView> page;
    bool refresh = false;
    bool applying = false;
    bool delivering = false;
};

void YuiBuilder::applyPages()
{
    if (pageSlots.empty())
        return;

    const auto slots = pageSlots;
    for (const auto& slot : slots)
        if (auto* component = slot.get())
            static_cast<YuiPageSlot*> (component)->apply();
}

} // namespace yup

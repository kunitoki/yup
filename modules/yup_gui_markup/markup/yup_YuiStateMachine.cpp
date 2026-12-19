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

struct YuiBuilder::Machines
{
    using Handler = ComponentSignal::Handler;
    using Chain = std::shared_ptr<int>;

    struct Edge
    {
        DataTree node;
        String target, event;
        double after = -1.0;
        Identifier animation;
        WeakReference<Component> component;
        std::shared_ptr<PropertyExpression> guard;
        std::vector<DrawingScope::Dependency> inputs;
        Handler action;
        bool enabled = true;
    };

    struct State
    {
        DataTree node;
        String name;
        var value;
        Handler enter, exit;
        std::vector<Edge> edges;
    };

    struct Machine
    {
        DataTree node, definition;
        Identifier name, property;
        String modelName;
        WeakReference<Component> model;
        std::vector<State> states;
        std::shared_ptr<String> current = std::make_shared<String>();
        double elapsed = 0.0;
        bool dirty = false;
        Chain dirtyChain, reconcileChain;
        State* writing = nullptr;
        bool frameDue = false;
        std::vector<StyleAnimator::Completion> finished;

        BindingModel* liveModel() const
        {
            auto* source = static_cast<BindingModel*> (model.get());
            return source != nullptr && source->getProvider() != nullptr ? source : nullptr;
        }

        State* find (const String& state)
        {
            for (auto& entry : states)
                if (entry.name == state)
                    return &entry;

            return nullptr;
        }

        State* mapped (const var& value)
        {
            for (auto& state : states)
            {
                if (state.value.equalsWithSameType (value))
                    return &state;

                if (state.value.isInt64() && (value.isInt() || value.isDouble()))
                {
                    const auto number = static_cast<double> (value);
                    if (std::isfinite (number) && number >= -0x1p63 && number < 0x1p63
                        && std::trunc (number) == number && static_cast<int64> (number) == static_cast<int64> (state.value))
                        return &state;
                }
            }

            return nullptr;
        }
    };

    struct Input
    {
        Machine* machine;
        String event;
        var value;
        Chain chain;
    };

    explicit Machines (YuiBuilder& builder)
        : owner (builder)
    {
    }

    Machine* find (const String& name)
    {
        for (auto& machine : all)
            if (machine.name.toString() == name)
                return &machine;

        return nullptr;
    }

    static var readValue (const String& text)
    {
        if (text == "false" || text == "true")
            return text == "true";

        if (text.startsWithChar ('"') || text.startsWithChar ('\''))
        {
            int offset = 0;
            auto expression = Expression::parseExpression (text, offset);
            if (expression.wasOk() && offset == static_cast<int> (text.getNumBytesAsUTF8())
                && expression.getReference().getKind() == Expression::Kind::constant
                && expression.getReference().getConstantValue().isString())
                return expression.getReference().getConstantValue();
        }

        int64 number = 0;
        const auto* start = text.toRawUTF8();
        const auto* end = start + text.getNumBytesAsUTF8();
        const auto result = std::from_chars (start, end, number);
        if (result.ec == std::errc() && result.ptr == end)
            return number;

        return {};
    }

    Result add (const DataTree& node, const ComponentTypeInfo& type)
    {
        const auto name = node.getProperty ("name").toString();
        if (! Identifier::isValidIdentifier (name) || find (name) != nullptr || type.hasProperty (name)
            || std::any_of (owner.tokens.begin(), owner.tokens.end(), [&] (const auto& token) { return token.getProperty ("name").toString() == name; }))
            return owner.report ("Invalid or duplicate machine property '" + name + "'", node, "name");

        auto& machine = all.emplace_back();
        machine.node = node;
        machine.definition = node.clone();
        machine.name = Identifier (name);
        *machine.current = node.getProperty ("initial").toString();

        if (node.hasProperty ("value"))
        {
            const auto path = detail::splitYuiPath (node.getProperty ("value").toString());
            if (! path.has_value() || ! Identifier::isValidIdentifier (path->first) || ! Identifier::isValidIdentifier (path->second.toString()))
                return owner.report ("Expected model.property after '<=>'", node, "value");

            machine.modelName = path->first;
            machine.property = path->second;
        }

        for (const auto& child : node)
        {
            const auto stateName = child.getProperty ("name").toString();
            if (child.getType() != Identifier ("state") || ! Identifier::isValidIdentifier (stateName) || machine.find (stateName) != nullptr)
                return owner.report ("Invalid or duplicate state '" + stateName + "'", child);

            var value;
            if (machine.property.isValid() || child.hasProperty ("value") || (! machine.states.empty() && ! machine.states.front().value.isVoid()))
            {
                value = readValue (child.getProperty ("value").toString().trim());
                if (value.isVoid() || machine.mapped (value) != nullptr)
                    return owner.report ("Expected a unique boolean, integer or string state value", child, "value");

                if (! machine.states.empty())
                {
                    const auto& first = machine.states.front().value;
                    if (first.isBool() != value.isBool() || first.isString() != value.isString() || first.isInt64() != value.isInt64())
                        return owner.report ("State values must have the same type", child, "value");
                }
            }

            machine.states.push_back ({ child, stateName, value });
        }

        if (machine.find (*machine.current) == nullptr)
            return owner.report ("Unknown initial state '" + *machine.current + "'", node, "initial");

        for (auto& state : machine.states)
        {
            for (const auto& child : state.node)
            {
                const auto target = child.getProperty ("name").toString();
                if (child.getType() != Identifier ("transition") || machine.find (target) == nullptr)
                    return owner.report ("Unknown destination state '" + target + "'", child);

                const int triggers = child.hasProperty ("event") + child.hasProperty ("after") + child.hasProperty ("finished");
                if (triggers > 1 || (triggers == 0 && ! child.hasProperty ("when")))
                    return owner.report ("A transition needs a guard or one trigger", child);

                auto& edge = state.edges.emplace_back();
                edge.node = child;
                edge.target = target;
                edge.event = child.getProperty ("event").toString();
                if (child.hasProperty ("event") && ! Identifier::isValidIdentifier (edge.event))
                    return owner.report ("Expected an event name", child, "event");

                if (child.hasProperty ("after"))
                {
                    const auto time = StyleAnimator::parseTime (child.getProperty ("after").toString());
                    if (! time.has_value() || ! std::isfinite (*time) || *time < 0.0)
                        return owner.report ("Expected a duration in ms or s", child, "after");
                    edge.after = *time;
                }

                if (child.hasProperty ("finished"))
                {
                    const auto path = detail::splitYuiPath (child.getProperty ("finished").toString());
                    if (! path.has_value() || ! Identifier::isValidIdentifier (path->first) || ! Identifier::isValidIdentifier (path->second.toString()))
                        return owner.report ("Expected element.animation", child, "finished");
                    edge.animation = path->second;
                }
            }
        }

        if (owner.machines != nullptr)
        {
            if (const auto* previous = owner.machines->find (name); previous != nullptr && machine.find (*previous->current) != nullptr)
            {
                *machine.current = *previous->current;
                if (machine.definition.isEquivalentTo (previous->definition))
                    machine.elapsed = previous->elapsed;
            }
        }
        return Result::ok();
    }

    void report (const String& message, const DataTree& node, const Identifier& property = {})
    {
        if (owner.isBuilding)
            owner.report (message, node, property);
        else if (owner.onDiagnostic != nullptr)
            owner.onDiagnostic ({ .message = message, .element = node, .property = property });
    }

    void prepare (Scope& scope, std::vector<ComponentProperty>& properties)
    {
        lifetime = scope.weak_from_this();
        root = scope.root;
        for (auto& machine : all)
        {
            if (machine.property.isValid())
            {
                auto* model = dynamic_cast<BindingModel*> (owner.resolve (scope, machine.modelName));
                machine.model = nullptr;
                if (model == nullptr || model->getProvider() == nullptr || ! model->ensureProperty (machine.property))
                {
                    report ("Unknown model property '" + machine.node.getProperty ("value").toString() + "'", machine.node, "value");
                }
                else
                {
                    using Type = ComponentProperty::Type;
                    const auto type = model->getTypeInfo().findProperty (machine.property)->type;
                    const auto& value = machine.states.front().value;
                    if (type != Type::any && ! ((value.isBool() && type == Type::boolean)
                                               || (value.isString() && type == Type::string)
                                               || (value.isInt64() && (type == Type::integer || type == Type::number))))
                    {
                        report ("Incompatible model type for machine '" + machine.name.toString() + "'", machine.node, "value");
                    }
                    else
                    {
                        machine.model = model;
                        observer.observe (*model);
                        if (auto* state = machine.mapped (model->getProperty (machine.property)))
                        {
                            if (*machine.current != state->name)
                                machine.elapsed = 0.0;
                            *machine.current = state->name;
                        }
                        else
                            report ("Unmapped value for machine '" + machine.name.toString() + "'", machine.node, "value");
                    }
                }
            }

            properties.push_back ({
                .name = machine.name,
                .type = ComponentProperty::Type::string,
                .getter = [current = machine.current] (const Component&) { return var (*current); },
                .isStyleable = false,
                .isInherited = false
            });
        }
    }

    void connect (Scope& scope)
    {
        const auto handler = [&] (const DataTree& node, const Identifier& name)
        {
            Handler result;
            if (node.hasProperty (name))
            {
                ComponentSignal signal { .name = name, .connect = [&] (Component&, Handler callback) { result = std::move (callback); } };
                owner.connectHandler (*root, signal, { name, node.getProperty (name).toString(), node, name }, scope);
            }
            return result;
        };

        for (auto& machine : all)
        {
            machine.dirty = true;
            for (auto& state : machine.states)
            {
                state.enter = handler (state.node, "onEnter");
                state.exit = handler (state.node, "onExit");
                for (auto& edge : state.edges)
                {
                    edge.enabled = true;
                    edge.guard.reset();
                    edge.inputs.clear();
                    edge.action = handler (edge.node, "onTransition");
                    if (edge.animation.isValid())
                    {
                        const auto path = edge.node.getProperty ("finished").toString();
                        edge.component = owner.resolveComponent (scope, path.upToFirstOccurrenceOf (".", false, false));
                        if (edge.component == nullptr || ! keyframes.contains (edge.animation.toString()))
                        {
                            report ("Unknown animation target '" + path + "'", edge.node, "finished");
                            edge.enabled = false;
                        }
                    }
                    if (edge.node.hasProperty ("when"))
                    {
                        auto compiled = PropertyExpression::compile (*root, edge.node.getProperty ("when").toString(),
                                                                    ComponentProperty::Type::boolean, owner.resolverFor (scope), nullptr, owner.baseDirectory);
                        if (compiled.failed())
                        {
                            report (compiled.getErrorMessage(), edge.node, "when");
                            edge.enabled = false;
                            continue;
                        }
                        edge.guard = std::move (compiled.getReference());
                        edge.inputs = edge.guard->getDependencies();
                        observer.observe (edge.inputs);
                    }
                }
            }
        }

        observer.onChanged = [this] (Component& source, const Identifier& property)
        {
            for (auto& machine : all)
            {
                if (machine.model.get() == &source && machine.property == property && ! owner.isBuilding)
                {
                    const auto value = source.getProperty (property);
                    if (machine.writing == nullptr || machine.mapped (value) != machine.writing)
                    {
                        inputs.push_back ({ &machine, {}, value, activeChain });
                        owner.scheduleUpdate();
                    }
                }
                for (const auto& edge : machine.find (*machine.current)->edges)
                {
                    if (std::any_of (edge.inputs.begin(), edge.inputs.end(), [&] (const auto& input)
                        { return input.component == &source && input.property == property; }))
                    {
                        machine.dirty = true;
                        machine.dirtyChain = activeChain;
                        owner.scheduleUpdate();
                        break;
                    }
                }
            }
        };
        observer.onDeleted = [this] (Component& source)
        {
            for (auto& machine : all)
                for (auto& state : machine.states)
                    for (auto& edge : state.edges)
                        for (const auto& input : edge.inputs)
                            if (input.component == &source)
                                edge.enabled = false;
        };
        flush (true);
    }

    void send (const String& name, const String& event)
    {
        if (event.isEmpty())
            return;

        if (auto* machine = find (name))
        {
            inputs.push_back ({ machine, event, {}, activeChain });
            owner.scheduleUpdate();
        }
    }

    bool frame (double delta, const std::vector<StyleAnimator::Completion>& completed)
    {
        bool waiting = false;
        for (auto& machine : all)
        {
            const auto before = machine.elapsed;
            machine.elapsed += delta;
            for (const auto& edge : machine.find (*machine.current)->edges)
            {
                if (! edge.enabled)
                    continue;

                if (edge.after >= 0.0)
                {
                    waiting |= machine.elapsed < edge.after;
                    if ((before < edge.after || (before == 0.0 && edge.after == 0.0)) && machine.elapsed >= edge.after)
                        machine.frameDue = true;
                }
                if (edge.animation.isValid() && edge.component != nullptr)
                    for (const auto& end : completed)
                        if (end.component.get() == edge.component.get() && end.name == edge.animation)
                            machine.finished.push_back (end);
            }
            if (machine.frameDue || ! machine.finished.empty())
                owner.scheduleUpdate();
        }
        return waiting;
    }

    void paletteChanged()
    {
        for (auto& machine : all)
            for (const auto& edge : machine.find (*machine.current)->edges)
                if (edge.guard != nullptr && edge.guard->readsPalette())
                {
                    machine.dirty = true;
                    machine.dirtyChain = activeChain;
                    owner.scheduleUpdate();
                }
    }

    bool change (Machine& machine, State& target, const Edge* edge, bool silent)
    {
        auto& old = *machine.find (*machine.current);
        if (&old == &target)
            return true;

        if (! silent && edge != nullptr && machine.property.isValid())
        {
            auto* model = machine.liveModel();
            if (model == nullptr)
            {
                report ("Machine model is unavailable", machine.node, "value");
                return false;
            }

            machine.writing = &target;
            model->setProperty (machine.property, target.value);
            machine.writing = nullptr;
            if (lifetime.expired() || machine.liveModel() == nullptr)
                return false;

            const auto actual = model->getProperty (machine.property);
            if (machine.mapped (actual) != &target)
            {
                if (machine.mapped (actual) != nullptr && std::none_of (inputs.begin(), inputs.end(), [&] (const auto& input)
                    { return input.machine == &machine && input.event.isEmpty() && actual.equalsWithSameType (input.value); }))
                    inputs.push_back ({ &machine, {}, actual, activeChain });
                report ("Model did not accept state '" + target.name + "'", machine.node, "value");
                return false;
            }
        }

        if (! silent && old.exit)
            old.exit ({});
        if (! silent && ! lifetime.expired() && edge != nullptr && edge->action)
            edge->action ({});
        if (lifetime.expired())
            return false;

        *machine.current = target.name;
        machine.elapsed = 0.0;
        machine.frameDue = false;
        machine.finished.clear();
        machine.dirty = true;
        machine.dirtyChain = activeChain;
        root->notifyPropertyChanged (machine.name);
        if (lifetime.expired())
            return false;
        if (! silent)
        {
            if (auto* context = root->getStyleContext())
                context->themeChanged();
            if (target.enter)
                target.enter ({});
        }
        return true;
    }

    void flush (bool silent = false)
    {
        if (flushing || lifetime.expired())
            return;

        const ScopedValueSetter<bool> guard (flushing, true);
        while (! lifetime.expired())
        {
            Machine* machine = nullptr;
            State* target = nullptr;
            Chain chain;
            String event;
            if (! inputs.empty())
            {
                const auto input = std::move (inputs.front());
                inputs.pop_front();
                machine = input.machine;
                chain = input.chain;
                event = input.event;
                if (event.isEmpty())
                {
                    if (machine->liveModel() == nullptr)
                        continue;
                    if (chain == nullptr)
                        chain = std::make_shared<int> (0);
                    machine->reconcileChain = chain;
                    target = machine->mapped (input.value);
                    if (target == nullptr)
                    {
                        report ("Unmapped value for machine '" + machine->name.toString() + "'", machine->node, "value");
                        continue;
                    }
                }
            }
            else
            {
                // A preceding event may have written over a queued model snapshot.
                for (auto& next : all)
                {
                    if (next.reconcileChain == nullptr)
                        continue;

                    chain = std::move (next.reconcileChain);
                    if (auto* model = next.liveModel())
                        target = next.mapped (model->getProperty (next.property));
                    if (target != nullptr && target->name != *next.current)
                    {
                        machine = &next;
                        break;
                    }
                    target = nullptr;
                }
                if (machine == nullptr)
                {
                    for (auto& next : all)
                        if (next.dirty || next.frameDue || ! next.finished.empty())
                        {
                            machine = &next;
                            chain = std::move (next.dirtyChain);
                            break;
                        }
                    if (machine == nullptr)
                        break;
                }
            }

            const Edge* chosen = nullptr;
            if (target == nullptr)
            {
                for (const auto& edge : machine->find (*machine->current)->edges)
                {
                    if (! edge.enabled || edge.event != event || edge.target == *machine->current)
                        continue;
                    if (edge.animation.isValid() && std::none_of (machine->finished.begin(), machine->finished.end(), [&] (const auto& end)
                        { return end.component != nullptr && end.component.get() == edge.component.get() && end.name == edge.animation; }))
                        continue;
                    if (edge.after >= 0.0 && (silent || machine->elapsed < edge.after))
                        continue;
                    if (edge.guard != nullptr && ! static_cast<bool> (edge.guard->evaluate()))
                        continue;
                    chosen = &edge;
                    target = machine->find (edge.target);
                    break;
                }

                if (event.isEmpty())
                {
                    machine->dirty = false;
                    machine->frameDue = false;
                    machine->finished.clear();
                }
            }
            if (target == nullptr || target->name == *machine->current)
                continue;

            // Only work caused by this transition shares its budget, even across machines.
            if (chain == nullptr)
                chain = std::make_shared<int> (0);
            constexpr int maxChanges = 16;
            if ((*chain)++ >= maxChanges)
            {
                if (*chain == maxChanges + 1)
                    report ("Machine transition cycle (" + String (maxChanges) + " changes)", machine->node);
                continue;
            }
            const ScopedValueSetter<Chain> processing (activeChain, chain);
            change (*machine, *target, chosen, silent);
        }
    }

    YuiBuilder& owner;
    std::weak_ptr<Scope> lifetime;
    Component* root = nullptr;
    std::vector<Machine> all;
    StringArray keyframes;
    std::deque<Input> inputs;
    Chain activeChain;
    DependencyObserver observer;
    bool flushing = false;
};

} // namespace yup

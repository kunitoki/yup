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
namespace FocusTraversal
{

struct Stop
{
    Component* visual;
    Component* target;
};

static bool eligible (const Component& component)
{
    return component.getWantsKeyboardFocus() && component.isTabStop() && component.getWidth() > 0 && component.getHeight() > 0;
}

static bool rightToLeft (const Component& parent)
{
    for (auto* c = &parent; c != nullptr; c = c->getParentComponent())
        if (c->getFocusDirection() != FocusDirection::inherit)
            return c->getFocusDirection() == FocusDirection::rtl;

    return false;
}

struct Search
{
    bool backwards;
    const Component* anchor = nullptr;
    bool excludeSubtree = false;

    std::vector<Stop> collect (const Component& parent) const
    {
        struct Branch
        {
            int index;
            int order;
            Rectangle<float> bounds;
            Stop stop;
            std::vector<Stop> children;
        };

        std::vector<Branch> branches;
        for (int i = 0; i < parent.getNumChildComponents(); ++i)
        {
            auto* child = parent.getChildComponent (i);
            if (! child->isVisible() || ! child->isEnabled() || child->isFocusBoundary())
                continue;

            Component* target = nullptr;
            std::vector<Stop> children;
            if (child->isFocusGroup() && ! focusIsWithin (child, anchor))
            {
                target = child->findKeyboardFocusTarget (backwards ? FocusMove::last : FocusMove::first);
            }
            else
            {
                if (child == anchor || (! child->isFocusGroup() && eligible (*child)))
                    target = child;

                if ((child != anchor || ! excludeSubtree) && child->getNumChildComponents() > 0)
                    children = collect (*child);
            }

            if (target != nullptr || ! children.empty())
                branches.push_back ({ i, child->getFocusOrder(), child->getBounds(), { child, target }, std::move (children) });
        }

        const auto seedKey = [] (const Branch& b) { return std::tuple { b.order == 0, b.order, b.bounds.getY(), b.index }; };
        std::sort (branches.begin(), branches.end(), [&] (const auto& a, const auto& b) { return seedKey (a) < seedKey (b); });

        const auto rowKey = [rtl = rightToLeft (parent)] (const Branch& b)
        {
            return std::tuple { rtl ? -b.bounds.getRight() : b.bounds.getX(), b.bounds.getY(), b.index };
        };

        std::vector<Stop> stops;
        for (auto seed = branches.begin(); seed != branches.end();)
        {
            // Only the seed sets the row's extent. A tall intervening sibling may belong to a later row.
            const auto bottom = seed->bounds.getBottom();
            auto limit = seed + 1;
            while (limit != branches.end() && limit->order == seed->order && limit->bounds.getY() < bottom)
                ++limit;

            auto end = std::stable_partition (seed + 1, limit, [bottom] (const auto& b) { return b.bounds.getCenterY() < bottom; });
            std::sort (seed, end, [&] (const auto& a, const auto& b) { return rowKey (a) < rowKey (b); });

            for (; seed != end; ++seed)
            {
                if (seed->stop.target != nullptr)
                    stops.push_back (seed->stop);

                stops.insert (stops.end(), seed->children.begin(), seed->children.end());
            }
        }

        return stops;
    }

    Component* adjacent (const Component& scope, bool wrap, bool replacing = false) const
    {
        const auto stops = collect (scope);
        for (size_t i = 0; i < stops.size(); ++i)
        {
            if (stops[i].visual != anchor)
                continue;

            if (backwards ? i > 0 : i + 1 < stops.size())
                return stops[backwards ? i - 1 : i + 1].target;

            if (replacing && i > 0)
            {
                const auto& previous = stops[i - 1];
                return previous.visual->isFocusGroup() ? previous.visual->findKeyboardFocusTarget (FocusMove::last) : previous.target;
            }

            if (wrap && stops.size() > 1)
                return (backwards ? stops.back() : stops.front()).target;

            break;
        }

        return nullptr;
    }
};

static Component* spatialTarget (const Component& scope, const Component& anchor, FocusMove move)
{
    const bool horizontal = move == FocusMove::left || move == FocusMove::right;
    const bool backwards = move == FocusMove::left || move == FocusMove::up;
    const auto area = [&] (const Component& c)
    {
        auto r = scope.getLocalArea (&c, c.getLocalBounds());
        if (! horizontal)
            r = Rectangle<float> (r.getY(), r.getX(), r.getHeight(), r.getWidth());

        return r;
    };

    const auto from = area (anchor);
    Component* best = nullptr;
    std::tuple<bool, float, float> bestScore;
    for (auto stop : Search { backwards }.collect (scope))
    {
        const auto to = area (*stop.visual);
        const auto delta = to.getCenterX() - from.getCenterX();
        if (to.getWidth() <= 0 || to.getHeight() <= 0 || (backwards ? delta >= 0 : delta <= 0))
            continue;

        const bool overlaps = to.getY() < from.getBottom() && from.getY() < to.getBottom();
        const auto gap = backwards ? from.getX() - to.getRight() : to.getX() - from.getRight();
        const auto score = std::tuple { ! overlaps, std::max (0.0f, gap), std::abs (to.getCenterY() - from.getCenterY()) };
        if (best == nullptr || score < bestScore)
        {
            bestScore = score;
            best = stop.target;
        }
    }

    return best;
}

} // namespace FocusTraversal

Component* Component::findKeyboardFocusEntry (bool backwards) const
{
    if (! isShowing() || ! isEnabled())
        return nullptr;

    if (const auto* peer = getNativeComponent())
    {
        auto& boundary = peer->getFocusBoundary();
        if (! focusIsWithin (&boundary, this))
            return focusIsWithin (this, &boundary) ? boundary.findKeyboardFocusEntry (backwards) : nullptr;
    }

    if (isFocusGroup())
        if (auto* member = getRememberedFocus(); member != nullptr && member != this && ! member->isFocusGroup()
            && member->isShowing() && member->isEnabled() && FocusTraversal::eligible (*member))
            return member;

    const auto stops = FocusTraversal::Search { backwards }.collect (*this);
    return stops.empty() ? nullptr : (backwards ? stops.back() : stops.front()).target;
}

Component* Component::findKeyboardFocusTarget (FocusMove move, bool wrap) const
{
    if (move == FocusMove::first || move == FocusMove::last)
        return findKeyboardFocusEntry (move == FocusMove::last);

    if (! isShowing() || ! isEnabled())
        return nullptr;

    const bool sequential = move == FocusMove::next || move == FocusMove::previous;
    if (const auto* peer = getNativeComponent(); peer != nullptr && ! focusIsWithin (&peer->getFocusBoundary(), this))
        return sequential ? findKeyboardFocusEntry (move == FocusMove::previous) : nullptr;

    const auto* anchor = this;
    const auto* scope = this;
    while (! scope->isFocusBoundary() && scope->getParentComponent() != nullptr)
    {
        scope = scope->getParentComponent();
        if (! sequential && (scope->isFocusGroup() || scope->isSpatialNavigationEnabled()))
            if (auto* target = FocusTraversal::spatialTarget (*scope, *anchor, move))
                return target;

        if (scope->isFocusGroup())
            anchor = scope;
    }

    if (! sequential)
        return nullptr;

    const bool backwards = move == FocusMove::previous;
    if (scope == anchor)
        return scope == this ? findKeyboardFocusEntry (backwards) : nullptr;

    return FocusTraversal::Search { backwards, anchor, anchor->isFocusGroup() }.adjacent (*scope, wrap);
}

Component* Component::findFocusReplacement (bool excludeSubtree) const
{
    const auto* scope = this;
    while (! scope->isFocusBoundary() && scope->getParentComponent() != nullptr)
        scope = scope->getParentComponent();

    if (scope == this)
        return excludeSubtree ? nullptr : findKeyboardFocusEntry (false);

    return FocusTraversal::Search { false, this, excludeSubtree }.adjacent (*scope, false, true);
}

} // namespace yup

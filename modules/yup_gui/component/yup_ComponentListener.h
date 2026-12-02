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

//==============================================================================

class Component;

//==============================================================================

/** A base class for receiving what happens to a component: where it is, what it holds and is held by,
    whether it shows, the properties it changes and how long it takes to paint.

    What a component tells by name reaches componentPropertyChanged(): among others `enabled`, also when
    an ancestor is what was disabled, `focused`, `hovered`, `pressed`, `opacity` and `transform`. The
    pointer is followed with a MouseListener and gestures with a GestureListener.

    @see Component::addComponentListener
*/
class YUP_API ComponentListener
{
public:
    /** Destructor. */
    virtual ~ComponentListener() = default;

    /** Called when a component's position changes. */
    virtual void componentMoved (Component& component)
    {
        ignoreUnused (component);
    }

    /** Called when a component's size changes. */
    virtual void componentResized (Component& component)
    {
        ignoreUnused (component);
    }

    /** Called when a component starts or stops showing: it is made visible or hidden, or one of the
        components it is in is.

        @see Component::isShowing, Component::visibilityChanged
    */
    virtual void componentVisibilityChanged (Component& component)
    {
        ignoreUnused (component);
    }

    /** Called when a child is added to a component, removed from it or moved among its children.

        @see Component::childrenChanged
    */
    virtual void componentChildrenChanged (Component& component)
    {
        ignoreUnused (component);
    }

    /** Called when a component, or one of the components it is in, is added to a parent, removed from
        one or moved among the children of the one it has.

        @see Component::parentHierarchyChanged
    */
    virtual void componentParentHierarchyChanged (Component& component)
    {
        ignoreUnused (component);
    }

    /** Called when a component is about to be deleted. */
    virtual void componentBeingDeleted (Component& component)
    {
        ignoreUnused (component);
    }

    /** Called when a component property changes, by name.

        This fires for store-backed property writes (setProperty, setColor, removeProperty) and
        for state-backed changes a widget reports through Component::notifyPropertyChanged().
    */
    virtual void componentPropertyChanged (Component& component, const Identifier& name)
    {
        ignoreUnused (component, name);
    }

    /** Called after a component paint pass completes with measured paint data.

        Timing fields in measurement contain raw high-resolution tick counts. Listeners
        that need wall-clock units are responsible for converting them.
    */
    virtual void componentPaintCompleted (Component& component, const ComponentPaintMetrics& metrics)
    {
        ignoreUnused (component, metrics);
    }

private:
    YUP_DECLARE_WEAK_REFERENCEABLE (ComponentListener)
};

} // namespace yup

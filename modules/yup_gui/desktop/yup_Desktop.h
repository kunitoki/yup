/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

class ComponentNative;

//==============================================================================
/** Represents the desktop environment, providing access to screen information and management.

    This class encapsulates functionality related to the desktop environment, including
    access to multiple screens connected to the system. It allows querying and management
    of different screen properties through the `Screen` objects.
*/
class YUP_API Desktop : private DeletedAtShutdown
{
public:
    //==============================================================================
    /** Destructor for the Desktop class. */
    ~Desktop();

    //==============================================================================
    /** Returns the number of screens connected to the system.

        @return The number of available screens.
    */
    int getNumScreens() const;

    /** Retrieves a pointer to the `Screen` object at the specified index.

        @param screenIndex The zero-based index of the screen to retrieve.

        @return A pointer to the `Screen` object, or nullptr if the index is out of range.
    */
    Screen::Ptr getScreen (int screenIndex) const;

    /** Retrieves a span of pointers to all `Screen` objects.

        @return A span of pointers to all `Screen` objects.
    */
    Span<const Screen* const> getScreens() const;

    //==============================================================================
    /** Retrieves a pointer to the primary `Screen` object.

        The primary screen is typically the main screen of the system where applications are initially screened.

        @return A pointer to the primary `Screen` object.
    */
    Screen::Ptr getPrimaryScreen() const;

    /** Retries a pointer to the screen containing the mouse cursor.

        @return A pointer to the `Screen` object which contains the mouse cursor.
    */
    Screen::Ptr getScreenContainingMouseCursor() const;

    /** Retries a pointer to the screen containing an absolute location.

        @param location The point to check

        @return A pointer to the `Screen` object which contains the location.
    */
    Screen::Ptr getScreenContaining (const Point<float>& location) const;

    /** Retries a pointer to the screen containing a rectangle.

        @param location The rectangle to check

        @return A pointer to the `Screen` object which contains the rectangle
    */
    Screen::Ptr getScreenContaining (const Rectangle<float>& area) const;

    /** Retries a pointer to the screen containing a component.

        @param component The component to check

        @return A pointer to the `Screen` object which contains the component
    */
    Screen::Ptr getScreenContaining (Component* component) const;

    //==============================================================================
    /** Sets the mouse cursor to the specified cursor.

        Safe to call from any thread: off the message thread the change is posted to it, so it
        applies asynchronously and getMouseCursor() reports it only once it has run.

        @param cursorToSet The cursor to set.
    */
    void setMouseCursor (const MouseCursor& cursorToSet);

    /** Retrieves the current mouse cursor.

        @return The current mouse cursor.
    */
    MouseCursor getMouseCursor() const;

    /** Retrieves the current absolute mouse location.

        @return The current absolute mouse location.
    */
    Point<float> getCurrentMouseLocation() const;

    /** Retrieves the current absolute mouse location.

        @return The current absolute mouse location.
    */
    void setCurrentMouseLocation (const Point<float>& location);

    /** Returns whether any mouse button is currently held down, anywhere on the desktop.

        This also reports buttons pressed over windows not owned by this process, such as a
        plugin host window whose edges are being dragged.

        @return True if at least one mouse button is down.
    */
    bool isMouseButtonDown() const;

    //==============================================================================
    /** Adds a global mouse listener that will receive mouse events from anywhere on the desktop.

        @param listener The mouse listener to add
    */
    void addGlobalMouseListener (MouseListener* listener);

    /** Removes a global mouse listener.

        @param listener The mouse listener to remove
    */
    void removeGlobalMouseListener (MouseListener* listener);

    //==============================================================================
    /** Adds a filter consulted before any input event is dispatched to the components.

        Filters are called in the order they were added, and the first one consuming an event
        stops the others. A filter must be removed before it is destroyed.

        @param filter The filter to add.

        @see DesktopInputFilter
    */
    void addInputFilter (DesktopInputFilter* filter);

    /** Removes an input filter.

        @param filter The filter to remove.
    */
    void removeInputFilter (DesktopInputFilter* filter);

    /** Returns true when at least one input filter is installed.

        This is a cheap process-wide check for the windowing layer, which must not construct the
        Desktop singleton just to find out that nothing is filtering.
    */
    static bool hasInputFilters() noexcept;

    //==============================================================================
    /** Gets a native component by its userdata pointer.

        @param userdata The userdata pointer used to identify the component
        @return The native component, or nullptr if not found
    */
    ReferenceCountedObjectPtr<ComponentNative> getNativeComponent (void* userdata) const;

    //==============================================================================
    /** Finds the deepest Component at an absolute screen position, across every native window.

        Walks the registered native windows and asks each one's root Component for the component
        under the point, converted into that window's coordinates. A window whose root is
        @a componentToIgnore is skipped, which is how the drag image window excludes itself.

        @note SDL exposes no reliable cross-window stacking order, so when more than one window
              contains the point this prefers a window that currently holds keyboard focus and
              otherwise returns the first match, not a strictly topmost one.

        @param screenPosition    The position to hit-test, in absolute screen coordinates.
        @param componentToIgnore A Component whose native window is skipped, or nullptr.

        @return The deepest Component under the point, or nullptr when no window contains it.
    */
    Component* findComponentAt (const Point<float>& screenPosition, Component* componentToIgnore = nullptr) const;

    //==============================================================================
    /** Updates the list of screens. */
    void updateScreens();

    //==============================================================================
    /** @internal */
    void handleScreenConnected (int screenIndex);
    /** @internal */
    void handleScreenDisconnected (int screenIndex);
    /** @internal */
    void handleScreenMoved (int screenIndex);
    /** @internal */
    void handleScreenOrientationChanged (int screenIndex);
    /** @internal */
    void handleGlobalMouseDown (const MouseEvent& event);
    /** @internal */
    void handleGlobalMouseUp (const MouseEvent& event);
    /** @internal */
    void handleGlobalMouseMove (const MouseEvent& event);
    /** @internal */
    void handleGlobalMouseDrag (const MouseEvent& event);
    /** @internal */
    void handleGlobalMouseWheel (const MouseEvent& event, const MouseWheelData& wheelData);
    /** @internal */
    bool filterMouseEvent (DesktopInputFilter::InputEventType type, Component& rootComponent, const MouseEvent& event);
    /** @internal */
    bool filterMouseWheel (Component& rootComponent, const MouseEvent& event, const MouseWheelData& wheelData);
    /** @internal */
    bool filterKeyDown (Component& rootComponent, const KeyPress& keys, const Point<float>& position);
    /** @internal */
    bool filterKeyUp (Component& rootComponent, const KeyPress& keys, const Point<float>& position);

    //==============================================================================
    /** Returns the root components of every visible native window, in no particular order.

        A tool listing the interfaces of a process walks these: the main windows, the plugin
        editors and the popups currently open.
    */
    std::vector<Component*> getTopLevelComponents() const;

    //==============================================================================
    YUP_DECLARE_SINGLETON (Desktop, false)

private:
    friend class YUPApplication;
    friend class SDLComponentNative;

    Desktop();

    void registerNativeComponent (ComponentNative* nativeComponent);
    void unregisterNativeComponent (ComponentNative* nativeComponent);

    void addPendingMouseListeners();
    void setMouseCursorHidden (bool shouldBeHidden);

    Screen::Array screens;
    std::optional<MouseCursor> currentMouseCursor;
    bool mouseCursorHidden = false;
    std::unordered_map<MouseCursor::Type, void*> nativeCursors;

    std::unordered_map<void*, ComponentNative*> nativeComponents;

    ListenerList<MouseListener> globalMouseListeners;
    Array<MouseListener*> pendingMouseListeners;
    bool sendingMouseEvent = false;

    std::vector<DesktopInputFilter*> inputFilters;
    static std::atomic<int> installedInputFilterCount;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Desktop)
};

} // namespace yup

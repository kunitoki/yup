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

class Component;

//==============================================================================
/** Describes what caused the keyboard focus to move.

    @see Component::focusOfChildComponentChanged, ComponentNative::setFocusedComponent
*/
enum class FocusChangeType
{
    focusChangedByMouseClick, /**< The focus moved because the user clicked on a component. */
    focusChangedDirectly,       /**< The focus was moved programmatically. */
    focusChangedByTraversal,    /**< Sequential keyboard navigation. */
    focusChangedByDirection,    /**< Spatial keyboard navigation. */
    focusChangedByAccessibility, /**< An assistive technology requested keyboard focus. */
    focusRestored,              /**< A control disappeared or a popup closed. */
    nativeActivation            /**< The native window gained or lost keyboard focus. */
};

//==============================================================================

/**
    Provides platform-native window and rendering capabilities for Components.

    This class serves as an abstraction layer between the Component class and the platform-specific
    window management and rendering systems. It handles native window creation, event processing,
    and rendering pipeline setup across different platforms.

    ComponentNative objects are typically created internally by the Component class when a Component
    needs to be displayed on screen as a top-level window.

    @see Component
*/
class YUP_API ComponentNative : public ReferenceCountedObject
{
    struct decoratedWindowTag;
    struct resizableWindowTag;
    struct temporaryWindowTag;
    struct renderContinuousTag;
    struct allowHighDensityDisplayTag;
    struct captureMouseTag;
    struct vsyncTag;
    struct transparentWindowTag;
    struct nonFocusableWindowTag;
    struct alwaysOnTopWindowTag;

public:
    //==============================================================================
    /** The pointer defintion for this native component. */
    using Ptr = ReferenceCountedObjectPtr<ComponentNative>;

    //==============================================================================
    /** Type definition for window configuration flags. */
    using Flags = FlagSet<uint32,
                          decoratedWindowTag,
                          resizableWindowTag,
                          temporaryWindowTag,
                          renderContinuousTag,
                          allowHighDensityDisplayTag,
                          captureMouseTag,
                          vsyncTag,
                          transparentWindowTag,
                          nonFocusableWindowTag,
                          alwaysOnTopWindowTag>;

    /** No flags set. */
    static inline constexpr Flags noFlags = Flags();
    /** Flag to enable window decorations (title bar, borders, etc.). */
    static inline constexpr Flags decoratedWindow = Flags::declareValue<decoratedWindowTag>();
    /** Flag to enable window resizing by the user. */
    static inline constexpr Flags resizableWindow = Flags::declareValue<resizableWindowTag>();
    /** Flag to mark the native window as a temporary popup/menu-style window. */
    static inline constexpr Flags temporaryWindow = Flags::declareValue<temporaryWindowTag>();
    /** Flag to enable continuous rendering mode. */
    static inline constexpr Flags renderContinuous = Flags::declareValue<renderContinuousTag>();
    /** Flag to enable high-density display support. */
    static inline constexpr Flags allowHighDensityDisplay = Flags::declareValue<allowHighDensityDisplayTag>();
    /** Flag to capture mouse input outside the native window while the component is on the desktop. */
    static inline constexpr Flags captureMouse = Flags::declareValue<captureMouseTag>();
    /** Flag to synchronize presentation to the display refresh (vsync). */
    static inline constexpr Flags vsync = Flags::declareValue<vsyncTag>();
    /** Flag to give the window a transparent buffer, so per-pixel alpha is preserved. */
    static inline constexpr Flags transparentWindow = Flags::declareValue<transparentWindowTag>();
    /** Flag to keep the window out of the focus chain, so clicking it never steals focus. */
    static inline constexpr Flags nonFocusableWindow = Flags::declareValue<nonFocusableWindowTag>();
    /** Flag to keep the window above all others. */
    static inline constexpr Flags alwaysOnTopWindow = Flags::declareValue<alwaysOnTopWindowTag>();
    /** Default flags combining decoratedWindow, resizableWindow, and allowHighDensityDisplay. */
    static inline constexpr Flags defaultFlags = decoratedWindow | resizableWindow | allowHighDensityDisplay;

    //==============================================================================
    /** Determines how the accumulated dirty rectangles are turned into repaint work.

        When a single frame accumulates several, possibly far apart, dirty rectangles
        the way they are expanded into paint calls has a large impact on how much of
        the component hierarchy is repainted.

        @see Options::withRepaintMode
    */
    enum class RepaintMode
    {
        /** Repaint each dirty rectangle in isolation.

            The dirty rectangles are treated as one disjoint region: a parent shared by
            several dirty rectangles is painted once, clipped to the region, and only the
            parts of the hierarchy that overlap the region are repainted. Everything that
            lies between two distant dirty rectangles is left untouched. This is the default.
        */
        disjointRegions,

        /** Merge every dirty rectangle into a single bounding box and repaint it.

            Everything that falls inside the bounding box of all dirty rectangles is
            repainted, even if it lies between two distant dirty rectangles and did not
            actually change.
        */
        boundingBox
    };

    //==============================================================================
    /**
        Configuration options for creating a native component.

        This structure encapsulates all the configuration options that can be used
        when creating a new ComponentNative instance. It provides a fluent interface
        for setting options.
    */
    struct Options
    {
        /** Default constructor, initializes the options with default values. */
        constexpr Options() noexcept = default;

        /** Sets the flags for the native component.

            @param newFlags The flags to set.

            @return Reference to this Options object for method chaining.
        */
        Options& withFlags (Flags newFlags) noexcept;

        /** Sets whether the window should have decorations.

            @param shouldHaveDecoration True to enable window decorations, false to disable.

            @return Reference to this Options object for method chaining.
        */
        Options& withDecoration (bool shouldHaveDecoration) noexcept;

        /** Sets whether the window should be resizable.

            @param shouldAllowResizing True to enable window resizing, false to disable.

            @return Reference to this Options object for method chaining.
        */
        Options& withResizableWindow (bool shouldAllowResizing) noexcept;

        /** Sets whether the component should render continuously.

            @param shouldRenderContinuous True to enable continuous rendering, false to use on-demand rendering.

            @return Reference to this Options object for method chaining.
        */
        Options& withRenderContinuous (bool shouldRenderContinuous) noexcept;

        /** Sets whether high-density display should be allowed.

            @param shouldAllowHighDensity True to enable high-density display support, false to disable.

            @return Reference to this Options object for method chaining.
        */
        Options& withAllowedHighDensityDisplay (bool shouldAllowHighDensity) noexcept;

        /** Sets whether the native window should capture mouse input outside its bounds.

            @param shouldCaptureMouse True to capture mouse input, false to use normal window-local input.

            @return Reference to this Options object for method chaining.
        */
        Options& withMouseCapture (bool shouldCaptureMouse) noexcept;

        /** Sets whether presentation should be synchronized to the display refresh.

            The render loop still observes `framerateRedraw`, because some backends submit a
            synchronized presentation asynchronously rather than blocking until the display is
            ready. Without a `framerateRedraw`, it targets the refresh rate of the display the
            window is on, and follows the window to other displays. Off by default.

            @param shouldUseVSync True to synchronize presentation to the display, false to pace frames with the software timer.

            @return Reference to this Options object for method chaining.
        */
        Options& withVSync (bool shouldUseVSync) noexcept;

        /** Sets whether the window should preserve per-pixel alpha.

            @param shouldBeTransparent True to give the window a transparent buffer, false for an opaque one.

            @return Reference to this Options object for method chaining.
        */
        Options& withTransparent (bool shouldBeTransparent) noexcept;

        /** Sets whether the window can take keyboard focus.

            @param shouldBeFocusable False to keep the window out of the focus chain, true for a normal focusable window.

            @return Reference to this Options object for method chaining.
        */
        Options& withFocusable (bool shouldBeFocusable) noexcept;

        /** Sets whether the window should stay above all others.

            @param shouldBeAlwaysOnTop True to keep the window on top, false for normal stacking.

            @return Reference to this Options object for method chaining.
        */
        Options& withAlwaysOnTop (bool shouldBeAlwaysOnTop) noexcept;

        /** Sets whether the window should be treated as a temporary popup/menu window.

            @param shouldBeTemporary True for popup/menu-style windows, false for regular windows.

            @return Reference to this Options object for method chaining.
        */
        Options& withTemporaryWindow (bool shouldBeTemporary) noexcept;

        /** Sets the graphics API to be used for rendering.

            @param newGraphicsApi The graphics API to use, or std::nullopt to use the default.

            @return Reference to this Options object for method chaining.
        */
        Options& withGraphicsApi (std::optional<GpuPlatform> newGraphicsApi) noexcept;

        /** Sets the target framerate for continuous rendering.

            @param newFramerateRedraw The target framerate, or std::nullopt to use the default: the
                                      display refresh rate with vsync, 60 otherwise.

            @return Reference to this Options object for method chaining.
        */
        Options& withFramerateRedraw (std::optional<float> newFramerateRedraw) noexcept;

        /** Sets the framerate to fall back to while the window does not have keyboard focus.

            Use it to throttle a window that is in the background, or that is covered by a modal
            window, without stopping it altogether the way withUpdateOnlyFocused() does. The rate
            is never raised above the one set with withFramerateRedraw(), and if updates are
            already limited to the focused state then that takes precedence and nothing is drawn
            at all while unfocused.

            @param newUnfocusedFramerateRedraw The unfocused target framerate, or std::nullopt to keep rendering at the normal rate.

            @return Reference to this Options object for method chaining.

            @see withFramerateRedraw, withUpdateOnlyFocused
        */
        Options& withUnfocusedFramerateRedraw (std::optional<float> newUnfocusedFramerateRedraw) noexcept;

        /** Sets the clear color used when rendering.

            @param newClearColor The clear color, or std::nullopt to use the default.

            @return Reference to this Options object for method chaining.
        */
        Options& withClearColor (std::optional<Color> newClearColor) noexcept;

        /** Sets the double-click detection time.

            @param newDoubleClickTime The maximum time between clicks to be considered a double-click, or std::nullopt to use the default.

            @return Reference to this Options object for method chaining.
        */
        Options& withDoubleClickTime (std::optional<RelativeTime> newDoubleClickTime) noexcept;

        /** Sets whether updates should only happen when the window is focused.

            @param onlyWhenFocused True to only update when focused, false to update regardless of focus state.

            @return Reference to this Options object for method chaining.
        */
        Options& withUpdateOnlyFocused (bool onlyWhenFocused) noexcept;

        /** Sets how dirty rectangles are turned into repaint work.

            @param newRepaintMode The repaint mode to use.

            @return Reference to this Options object for method chaining.

            @see RepaintMode
        */
        Options& withRepaintMode (RepaintMode newRepaintMode) noexcept;

        /** The identifier of the canvas in the HTML document when running in an Emscripten environment.
        
            @param newCanvasId The identifier of the canvas element in the HTML document.

            @return Reference to this Options object for method chaining.

            @see emscriptenCanvasId
       */
       Options& withCanvasId (const String& newCanvasId) noexcept;

        /** The configuration flags for the component. */
        Flags flags = defaultFlags;
        /** The graphics API to use for rendering. */
        std::optional<GpuPlatform> graphicsApi;
        /** The target framerate for continuous rendering. */
        std::optional<float> framerateRedraw;
        /** The target framerate to use while the window does not have keyboard focus. */
        std::optional<float> unfocusedFramerateRedraw;
        /** The clear color to use when rendering. */
        std::optional<Color> clearColor;
        /** The maximum time between clicks to be considered a double-click. */
        std::optional<RelativeTime> doubleClickTime;
        /** Whether updates should only happen when the window is focused. */
        bool updateOnlyWhenFocused = false;
        /** How dirty rectangles are turned into repaint work. */
        RepaintMode repaintMode = RepaintMode::disjointRegions;
        /** Identifier of the canvas in the HTML document when running in an Emscripten environment. */
        String emscriptenCanvasId = "#canvas";
    };

    //==============================================================================
    /** Constructor.

        @param newComponent The Component associated with this native component.

        @param newFlags The flags used to configure the native component.
    */
    ComponentNative (Component& newComponent, const Flags& newFlags);

    /** Destructor. */
    virtual ~ComponentNative();

    //==============================================================================
    /** Sets the window title.

        @param title The new title to set.
    */
    virtual void setTitle (const String& title) = 0;

    /** Gets the current window title.

        @return The current window title.
    */
    virtual String getTitle() const = 0;

    //==============================================================================
    /** Sets the visibility of the window.

        @param shouldBeVisible True to make the window visible, false to hide it.
    */
    virtual void setVisible (bool shouldBeVisible) = 0;

    /** Checks whether the window is currently visible.

        @return True if the window is visible, false otherwise.
    */
    virtual bool isVisible() const = 0;

    //==============================================================================
    /** Checks whether the window is resizable.

        @return True if the window is resizable, false otherwise.
    */
    virtual bool isResizable() const = 0;

    /** Sets whether the window should be resizable.

        @param shouldBeResizable True to make the window resizable, false to make it fixed.
    */
    virtual void setResizable (bool shouldBeResizable) = 0;

    //==============================================================================
    /** Returns an identifier of this top-level window that other processes can use.

        This is the window number on macOS, the HWND on Windows and the X11 window on Linux, or 0
        when the platform has none (Wayland, mobile, embedded windows).

        @see setForeignOwner
    */
    virtual uint64 getSystemWindowId() const { return 0; }

    /** Makes this top-level window behave as a child of a window owned by another process.

        Native windows can't be parented across processes, so on macOS and Windows the window stays
        above other windows while the owner process or this one is in the foreground, and drops back
        when another application is activated. On X11 the window becomes transient for the owner.
        Elsewhere this does nothing.

        @param ownerWindowId   The owner window, from getSystemWindowId() in its process, or 0 to detach.
        @param ownerProcessId  The process owning that window, or 0 when it belongs to this process.

        @see setOwner
    */
    virtual void setForeignOwner (uint64 ownerWindowId, int ownerProcessId) { ignoreUnused (ownerWindowId, ownerProcessId); }

    /** Makes this top-level window behave as a child of another window of this process.

        The window stays in front of the owner while the application is active, and drops back when
        another application is activated, like setForeignOwner(). Pass nullptr to detach.

        @see setForeignOwner
    */
    void setOwner (const ComponentNative* ownerWindow)
    {
        setForeignOwner (ownerWindow != nullptr ? ownerWindow->getSystemWindowId() : 0, 0);
    }

    //==============================================================================
    /** Brings the window to the front.

        This will make the window the topmost window and give it focus.
    */
    virtual void toFront() = 0;

    //==============================================================================
    /** Sets the size of the window.

        @param newSize The new size to set.
    */
    virtual void setSize (const Size<int>& newSize) = 0;

    /** Gets the current size of the window.

        @return The current window size.
    */
    virtual Size<int> getSize() const = 0;

    /** Gets the size of the window's content area.

        @return The size of the window's content area.
    */
    virtual Size<int> getContentSize() const = 0;

    /** Returns the native borders around the client area in logical points.
        Embedded, borderless and fullscreen windows have zero margins.
    */
    EdgeSpacing<int> getFrameMargins() const noexcept { return frameMargins; }

    /** Gets the position of the window.

        @return The current window position.
    */
    virtual Point<int> getPosition() const = 0;

    /** Sets the position of the window.

        @param newPosition The new position to set.
    */
    virtual void setPosition (const Point<int>& newPosition) = 0;

    /** Gets the bounds of the window including its native frame.

        @return The current window bounds.
    */
    virtual Rectangle<int> getBounds() const = 0;

    /** Sets the bounds of the window including its native frame.

        @param newBounds The new bounds to set.
    */
    virtual void setBounds (const Rectangle<int>& newBounds) = 0;

    //==============================================================================
    /** Gets the area of the window that is safe for interactive content.

        On mobile devices this excludes areas covered by display cutouts (notch), the
        status bar or rounded corners. On desktop platforms this usually matches the
        full window bounds.

        @return The safe area bounds, in window coordinates.
    */
    virtual Rectangle<int> getSafeAreaBounds() const = 0;

    //==============================================================================
    /** Sets whether the window should be in fullscreen mode.

        @param shouldBeFullScreen True to make the window fullscreen, false to exit fullscreen.
    */
    virtual void setFullScreen (bool shouldBeFullScreen) = 0;

    /** Checks whether the window is currently in fullscreen mode.

        @return True if the window is fullscreen, false otherwise.
    */
    virtual bool isFullScreen() const = 0;

    //==============================================================================
    /** Checks whether the window has decorations.

        @return True if the window has decorations, false otherwise.
    */
    virtual bool isDecorated() const = 0;

    /** Keeps the window's width over height at a ratio while the user resizes it.

        @param aspectRatio The width over height to keep, or std::nullopt to resize freely.
    */
    virtual void setAspectRatio (std::optional<float> aspectRatio) = 0;

    /** Returns the width over height the window keeps, or std::nullopt when it resizes freely. */
    virtual std::optional<float> getAspectRatio() const = 0;

    //==============================================================================
    /** Sets the opacity of the window.

        @param opacity The opacity value, where 0.0 is fully transparent and 1.0 is fully opaque.
    */
    virtual void setOpacity (float opacity) = 0;

    /** Gets the current opacity of the window.

        @return The current opacity value.
    */
    virtual float getOpacity() const = 0;

    //==============================================================================
    /** Sets the focused component.

        @param comp  The component to focus, or nullptr to clear focus.
        @param cause What triggered the focus change, reported to the ancestors of the
                     components losing and gaining the focus.
    */
    virtual void setFocusedComponent (Component* comp, FocusChangeType cause = FocusChangeType::focusChangedDirectly) = 0;

    /** Gets the currently focused component.

        @return The currently focused component, or nullptr if no component has focus.
    */
    virtual Component* getFocusedComponent() const = 0;

    /** Returns true when sequential navigation should hand off to the embedding host. */
    virtual bool isEmbedded() const { return false; }

    /** Called on the message thread after the active keyboard target changes.
        The arguments are the previous and current targets (either can be null) and the cause.
        Accessibility exploration alone does not change keyboard focus.
    */
    std::function<void (WeakReference<Component>, WeakReference<Component>, FocusChangeType)> onKeyboardFocusChanged;

    /** Returns the innermost visible modal boundary, or the window root. */
    Component& getFocusBoundary() const;

    /** @internal Registers or removes a modal boundary for the lifetime of a popup. */
    void setFocusBoundary (Component& boundary, bool active);

    /** Gets the component the pointer's events go to: the one being pressed while a button
        or finger is down, otherwise the one under the pointer.

        @return The component, or nullptr when the pointer is over none of the window's components.
    */
    virtual Component* getPointerTarget() const = 0;

    //==============================================================================
    /** Checks whether continuous repainting is enabled.

        @return True if continuous repainting is enabled, false otherwise.
    */
    virtual bool isContinuousRepaintingEnabled() const = 0;

    /** Enables or disables continuous repainting.

        @param shouldBeEnabled True to enable continuous repainting, false to disable.
    */
    virtual void enableContinuousRepainting (bool shouldBeEnabled) = 0;

    /** Checks whether atomic mode is enabled.

        @return True if atomic mode is enabled, false otherwise.
    */
    virtual bool isAtomicModeEnabled() const = 0;

    /** Enables or disables atomic mode.

        @param shouldBeEnabled True to enable atomic mode, false to disable.
    */
    virtual void enableAtomicMode (bool shouldBeEnabled) = 0;

    /** Checks whether wireframe mode is enabled.

        @return True if wireframe mode is enabled, false otherwise.
    */
    virtual bool isWireframeEnabled() const = 0;

    /** Enables or disables wireframe mode.

        @param shouldBeEnabld True to enable wireframe mode, false to disable.
    */
    virtual void enableWireframe (bool shouldBeEnabld) = 0;

    /** Returns when this window's renderer triangulates filled paths on the CPU. */
    virtual GpuTriangulationThresholds getTriangulationThresholds() const = 0;

    /** Sets when this window's renderer triangulates filled paths on the CPU.

        Applied from the next frame. Lower budgets or higher thresholds save CPU time on
        busy frames; a budget of 0 turns triangulation off.

        @param thresholds The area, complexity and per-frame time limits to use.
    */
    virtual void setTriangulationThresholds (const GpuTriangulationThresholds& thresholds) = 0;

    //==============================================================================
    /** Requests a repaint of the entire component. */
    virtual void repaint() = 0;

    /** Requests a repaint of a specific area of the component.

        @param rect The area to repaint.
    */
    virtual void repaint (const Rectangle<float>& rect) = 0;

    /** Gets the list of areas that are currently scheduled for repainting.

        @return The list of areas scheduled for repainting.
    */
    virtual const RectangleList<float>& getRepaintAreas() const = 0;

    //==============================================================================
    /** Enables or disables mouse capture unconditionally, ignoring the ComponentNative::captureMouse flag.

        A drag session uses this to keep receiving mouse events while the pointer travels outside the
        window the drag started from, even when that window was not created with captureMouse.

        @param shouldBeActive True to capture mouse input outside the native window, false to release it.
    */
    virtual void setGlobalMouseCaptureActive (bool shouldBeActive) = 0;

    /** Ends the mouse gesture currently in flight, when the platform consumed the button release.

        A native drag session runs its own event loop and swallows the release that ends it, so the
        window would be left believing the button is still down. This delivers the missing mouse up
        to the component that was clicked and forgets the gesture.

        Does nothing when no button is down.
    */
    virtual void cancelCurrentMouseGesture() = 0;

    /** Lets the mouse press in flight move past the edges of the screen, with the cursor hidden.

        It ends with the press, when the window loses the focus and when it is destroyed. Windows
        that can't do it, and a press made by a finger, ignore the request.

        @param shouldBeEnabled  True to hide the cursor and let the press move freely, false to show it again.
        @param cursorPosition   Where the cursor shows again when disabling, in the coordinates of the
                                top level component. Not given, it is where it was hidden.

        @see Component::enableUnboundedMouseMovement
    */
    virtual void enableUnboundedMouseMovement (bool shouldBeEnabled, std::optional<Point<float>> cursorPosition = {}) { ignoreUnused (shouldBeEnabled, cursorPosition); }

    /** Returns true while the mouse press in flight moves past the edges of the screen. */
    virtual bool isUnboundedMouseMovementEnabled() const { return false; }

    //==============================================================================
    /** Starts text input for the specified component.

        @param component The component to start text input for.
    */
    virtual void startTextInput (Component& component) = 0;

    /** Stops text input for the specified component.

        @param component The component to stop text input for.
    */
    virtual void stopTextInput (Component& component) = 0;

    /** Updates the native text input rectangle for the specified component.

        @param component The component whose text input rectangle has changed.
    */
    virtual void updateTextInputRect (Component& component) = 0;

    //==============================================================================
    /** Gets the DPI scale factor.

        @return The current DPI scale factor.
    */
    virtual float getScaleDpi() const = 0;

    //==============================================================================
    /** Gets the current framerate.

        Counts the frames presented over roughly the last second, so it matches the display refresh
        while something repaints every frame and drops towards zero while nothing repaints.

        @return The current framerate in frames per second.
    */
    virtual float getCurrentFrameRate() const = 0;

    /** Gets the desired framerate.

        This is the rate that was asked for, which is not necessarily the rate frames are being
        produced at: the window throttles itself while unfocused if an unfocused framerate was
        configured, and a frame that takes longer than its budget delays the ones after it. Use
        getCurrentFrameRate() for the rate actually being achieved.

        Unless a rate was set with Options::withFramerateRedraw() or setDesiredFrameRate(), this is
        the display refresh rate while vsync is enabled, and 60 otherwise.

        @return The desired framerate in frames per second.

        @see setDesiredFrameRate, getCurrentFrameRate
    */
    virtual float getDesiredFrameRate() const = 0;

    /** Sets the desired framerate.

        Takes effect on the next frame, so it is safe to call while the window is rendering. Use
        it to throttle a window that has nothing to show, for example one that is obscured by
        another window, or to raise the rate again when it becomes interesting.

        Pass std::nullopt to drop the fixed rate and follow the display refresh while vsync is
        enabled (and 60 otherwise), matching Options::withFramerateRedraw(). A plain float
        converts implicitly, so setDesiredFrameRate (60.0f) still fixes the rate to 60.

        @param newFrameRate The desired framerate in frames per second, or std::nullopt to follow
                            the display refresh under vsync.

        @see getDesiredFrameRate, Options::withUnfocusedFramerateRedraw
    */
    virtual void setDesiredFrameRate (std::optional<float> newFrameRate) = 0;

    //==============================================================================
    /** Checks if Vsync is enabled.

        Starts from Options::withVSync() and follows any later setVsyncEnabled() call.

        @return True if Vsync is enabled, false otherwise.
    */
    virtual bool isVsyncEnabled() const = 0;

    /** Enables or disables Vsync.

        Overrides Options::withVSync() at runtime; the change takes effect before the next frame.
        With vsync the presentation waits for the display refresh (GL swap interval, Metal display
        sync, D3D present interval) and the window renders at the display rate, disabled it paces to
        getDesiredFrameRate().

        On the web the browser always presents on the display refresh, so this chooses the pacing
        instead: enabled renders on every refresh, disabled paces to getDesiredFrameRate() on the
        elapsed time (a rate that doesn't divide the refresh averages out over uneven intervals).

        Must be called on the message thread.

        @param shouldEnable True to enable Vsync, false to disable it.
    */
    virtual void setVsyncEnabled (bool shouldEnable) = 0;

    //==============================================================================
    /** Gets the native handle for the component.

        This is the NSWindow on macOS, the UIWindow on iOS, the HWND on Windows, the X11 window on Linux and the
        ANativeWindow on Android, or nullptr when the platform has none to hand out (Wayland, the web).

        @return The native handle as a void pointer.

        @see getNativeSurfaceHandle
    */
    virtual void* getNativeHandle() const = 0;

    /** Gets the native surface the component is drawn to.

        This is the wl_surface on Wayland, where getNativeHandle() returns nullptr, and the same as
        getNativeHandle() elsewhere.

        @return The native surface as a void pointer.

        @see getNativeHandle
    */
    virtual void* getNativeSurfaceHandle() const { return getNativeHandle(); }

    //==============================================================================
    /** Gets the Rive factory associated with this component.

        @return The Rive factory instance.
    */
    virtual rive::Factory* getFactory() = 0;

    /** Gets the graphics context associated with this component.

        @return Pointer to the GraphicsContext, or nullptr if unavailable.
    */
    virtual GraphicsContext* getGraphicsContext() = 0;

    //==============================================================================
    /** Runs @a fn with the native GPU context made current on this thread, when
        the backend requires it.

        OpenGL contexts are thread-affine, and the windowing layer binds the
        context to a dedicated render thread. Offscreen GPU work initiated from
        other threads (e.g. component snapshots taken from the message thread)
        must run through this hook so the context is bound, and its access is
        serialized with the render thread, for the duration of @a fn.

        The default implementation simply invokes @a fn.

        @param fn The GPU work to run with the context current.
    */
    virtual void runWithGraphicsContext (const std::function<void()>& fn) { fn(); }

    //==============================================================================
    /** Receives a callback for every frame of a native window.

        Most code should use a FrameAttachment instead, which registers a function for a Component
        and follows it from one window to another.

        @see addFrameListener, removeFrameListener, FrameAttachment
    */
    class FrameListener
    {
    public:
        /** Destructor. */
        virtual ~FrameListener() = default;

        /** Called once per frame, before the window paints.

            On platforms with a render thread this runs on that thread while it holds the message
            manager lock, so it never runs at the same time as the message thread and can use the
            components of the window freely. On the web it runs on the main thread.

            The graphics context is not current during this call: GPU work belongs in
            Component::paint() or goes through runWithGraphicsContext().

            The window is painted afterwards only when something asked for it, so call
            Component::repaint() when what is displayed changed.

            @param elapsedSeconds The time since the previous frame, in seconds.
        */
        virtual void frameStarted (double elapsedSeconds) = 0;
    };

    /** Adds a listener that is called for every frame of this window.

        Adding a listener that is already registered does nothing.

        Must be called on the message thread, or with the message manager locked.

        @param listener The listener to add, which must stay alive until it is removed.
    */
    void addFrameListener (FrameListener* listener);

    /** Removes a listener added with addFrameListener().

        Must be called on the message thread, or with the message manager locked, which includes
        FrameListener::frameStarted() itself.

        @param listener The listener to remove.
    */
    void removeFrameListener (FrameListener* listener);

    //==============================================================================
    /** Returns the areas that were dirty when the frame being painted started.

        A development tool reads this while the frame is painted, to show what the window really
        had to repaint.
    */
    const RectangleList<float>& getFrameRepaintAreas() const noexcept { return frameRepaintAreas; }

    //==============================================================================
    /** Returns the Component this native window displays.

        @return The root Component associated with this native component.
    */
    Component& getComponent();

    /** Returns the Component this native window displays.

        @return The root Component associated with this native component.
    */
    const Component& getComponent() const;

    //==============================================================================
    /** Creates a platform-specific ComponentNative instance.

        This factory method creates an appropriate ComponentNative implementation based on the
        current platform and the provided options.

        @param component The Component to associate with the native component.
        @param options The options to configure the native component.
        @param parent Optional pointer to a parent native window, or nullptr for a top-level window.

        @return A reference counted pointer to the created ComponentNative instance.
    */
    static ComponentNative::Ptr createFor (Component& component,
                                           const Options& options,
                                           void* parent);

    /** Returns the graphics API a window is given when it asks for none (see Options::withGraphicsApi):
        the first one this platform prefers that the build and the machine support.

        It needs no window and creates none, so it tells which API is to draw a component before the
        component is in a window. This is what a shader made from its source is compiled for until
        then (see StyleContext::findShader). A window created with another API draws with that one.

        Call it on the message thread, or with the message manager locked.

        @return The graphics API of a window created with no Options::graphicsApi.
    */
    static GpuPlatform getDefaultGraphicsApi();

protected:
    /** Returns true when at least one frame listener is registered.

        Safe to call from any thread, without the message manager locked.
    */
    bool hasFrameListeners() const noexcept;

    /** Returns true when a theme changed since the frame listeners were last called.

        A stylesheet that is up to date takes no frame, so the window is what tells it that the
        theme changed: a backend runs a frame when this is true, and callFrameListeners() then has
        the stylesheets of the components of the window look at the theme again.

        Safe to call from any thread, without the message manager locked.

        @see ApplicationTheme::getLastGeneration
    */
    bool hasThemeChanged() const noexcept;

    /** Calls the frame listeners.

        A backend calls this once per frame before painting, with the message manager locked.

        @param elapsedSeconds The time since the previous frame, in seconds.
    */
    void callFrameListeners (double elapsedSeconds);

    /** The Component associated with this native component. */
    Component& component;
    std::vector<WeakReference<Component>> focusBoundaries;
    /** The configuration flags for this native component. */
    Flags flags;
    EdgeSpacing<int> frameMargins;
    /** The areas that were dirty when the frame being painted started. */
    RectangleList<float> frameRepaintAreas;

private:
    ListenerList<FrameListener> frameListeners;
    std::atomic<int> numFrameListeners { 0 };
    std::atomic<uint32> lastThemeGeneration { 0 };

    YUP_DECLARE_WEAK_REFERENCEABLE (ComponentNative)
    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ComponentNative)
};

} // namespace yup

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

//==============================================================================
class SDLComponentNative final
    : public ComponentNative
    , public Timer
    , public Thread
{
    static constexpr size_t renderThreadStackSize = 8 * 1024 * 1024;

    struct TouchFinger
    {
        SDL_FingerID fingerId = 0;
        int index = 0;
        Point<float> position;
        float pressure = 0.0f;
        MouseEvent::Buttons buttons = MouseEvent::noButtons;
        std::optional<Point<float>> lastDownPosition;
        std::optional<yup::Time> lastDownTime;
        WeakReference<Component> clickedComponent;
        WeakReference<Component> componentUnderPointer;
        bool ownedByGesture = false;
    };

    struct TouchClickState
    {
        std::optional<yup::Time> lastUpTime;
        std::optional<Point<float>> lastPosition;
        WeakReference<Component> lastComponent;
    };

public:
    //==============================================================================
    using Ptr = ReferenceCountedObjectPtr<SDLComponentNative>;

    //==============================================================================
    SDLComponentNative (Component& component,
                        const Options& options,
                        void* parent);

    ~SDLComponentNative() override;

    //==============================================================================
    void setTitle (const String& title) override;
    String getTitle() const override;

    //==============================================================================
    void setVisible (bool shouldBeVisible) override;
    bool isVisible() const override;

    //==============================================================================
    bool isResizable() const override;
    void setResizable (bool shouldBeResizable) override;

    //==============================================================================
    uint64 getSystemWindowId() const override;
    void setForeignOwner (uint64 ownerWindowId, int ownerProcessId) override;

    //==============================================================================
    void toFront() override;

    //==============================================================================
    void setSize (const Size<int>& newSize) override;
    Size<int> getSize() const override;
    Size<int> getContentSize() const override;

    Point<int> getPosition() const override;
    void setPosition (const Point<int>& newPosition) override;

    Rectangle<int> getBounds() const override;
    void setBounds (const Rectangle<int>& newBounds) override;

    //==============================================================================
    Rectangle<int> getSafeAreaBounds() const override;

    //==============================================================================
    void setFullScreen (bool shouldBeFullScreen) override;
    bool isFullScreen() const override;

    //==============================================================================
    bool isDecorated() const override;
    void setAspectRatio (std::optional<float> newAspectRatio) override;
    std::optional<float> getAspectRatio() const override;

    //==============================================================================
    bool isContinuousRepaintingEnabled() const override;
    void enableContinuousRepainting (bool shouldBeEnabled) override;
    bool isAtomicModeEnabled() const override;
    void enableAtomicMode (bool shouldBeEnabled) override;
    bool isWireframeEnabled() const override;
    void enableWireframe (bool shouldBeEnabled) override;
    GpuTriangulationThresholds getTriangulationThresholds() const override;
    void setTriangulationThresholds (const GpuTriangulationThresholds& thresholds) override;

    //==============================================================================
    void repaint() override;
    void repaint (const Rectangle<float>& rect) override;
    const RectangleList<float>& getRepaintAreas() const override;

    /** Returns how the accumulated dirty rectangles are turned into repaint work. */
    RepaintMode getRepaintMode() const;

    //==============================================================================
    float getScaleDpi() const override;
    float getCurrentFrameRate() const override;
    float getDesiredFrameRate() const override;
    void setDesiredFrameRate (std::optional<float> newFrameRate) override;

    //==============================================================================
    bool isVsyncEnabled() const override;
    void setVsyncEnabled (bool shouldEnable) override;

    //==============================================================================
    void setOpacity (float opacity) override;
    float getOpacity() const override;

    //==============================================================================
    void setFocusedComponent (Component* comp, FocusChangeType cause) override;
    bool isEmbedded() const override { return parentWindow != nullptr; }
    Component* getFocusedComponent() const override;

    //==============================================================================
    rive::Factory* getFactory() override;

    GraphicsContext* getGraphicsContext() override;

    //==============================================================================
    void runWithGraphicsContext (const std::function<void()>& fn) override;

    //==============================================================================
    void* getNativeHandle() const override;
    void* getNativeSurfaceHandle() const override;

    //==============================================================================
    void setGlobalMouseCaptureActive (bool shouldBeActive) override;
    void cancelCurrentMouseGesture() override;
    void enableUnboundedMouseMovement (bool shouldBeEnabled, std::optional<Point<float>> cursorPosition) override;
    bool isUnboundedMouseMovementEnabled() const override;

    //==============================================================================
    void startTextInput (Component& component) override;
    void stopTextInput (Component& component) override;
    void updateTextInputRect (Component& component) override;

    //==============================================================================
    void run() override;
    void timerCallback() override;

    //==============================================================================
    Point<float> getCursorPosition() const;

    //==============================================================================
    /** Returns the first non-temporary (not popup/menu) window, or nullptr when none exists. */
    static SDLComponentNative* getPrimaryNativeComponent();

#if YUP_EMSCRIPTEN
    //==============================================================================
    /** Draws the window now instead of at its next animation frame.

        The browser clears a canvas that changes size and shows it empty until it is drawn again, so what
        changes the size of the window outside of an animation frame calls this once it is done.
    */
    void renderNow();
#endif

    //==============================================================================
    void handleMouseMoveOrDrag (const Point<float>& position, TouchFinger* touchFinger = nullptr);
    void revalidateStationaryPointer();
    void rememberPointerPosition (const Point<float>& position);
    Component* getPointerTarget() const override;
    void handleMouseDown (const Point<float>& position, MouseEvent::Buttons button, KeyModifiers modifiers, TouchFinger* touchFinger = nullptr);
    void handleMouseUp (const Point<float>& position, MouseEvent::Buttons button, KeyModifiers modifiers, TouchFinger* touchFinger = nullptr, bool wasCanceled = false);
    void handleTouchDown (SDL_FingerID fingerId, const Point<float>& position, float pressure);
    void handleTouchMove (SDL_FingerID fingerId, const Point<float>& position, float pressure);
    void handleTouchUp (SDL_FingerID fingerId, const Point<float>& position, float pressure, bool wasCanceled = false);
    void handleMouseWheel (const Point<float>& position, const MouseWheelData& wheelData);
    void handleGesture (const GestureEvent& event);
    void handleTrackpadPinch (SDL_EventType type, float scaleDelta);
    void cancelFingersForGesture (Component& target);
    void scheduleLongPressCheck();
    void handleMouseEnter (const Point<float>& position);
    void handleMouseLeave (const Point<float>& position);
    void handleKeyEvent (const KeyPress& keys, const Point<float>& position, bool isDown);
    void handleTextInput (const String& textInput);
    void updateKeyModifiers (KeyModifiers modifiers);
    Component* getKeyboardEventTarget();
    void handleItemsDropped (const Point<float>& position, const DragAndDropData& data);
    void handleItemsDragPosition (const Point<float>& position, const DragAndDropData& data);
    void handleMoved (int xpos, int ypos);
    void handleResized (int width, int height);
    void handleFocusChanged (bool gotFocus);
    void handleMinimized();
    void handleMaximized();
    void handleRestored();
    void handleExposed();
    void handleContentScaleChanged();
    void setWindowPixelSize (int width, int height);
    void refreshWindowPixelSize();
    void handleDisplayChanged();
    void handleSafeAreaChanged();
    void handleUserTriedToCloseWindow();

    //==============================================================================
    void handleWindowEvent (const SDL_WindowEvent& windowEvent);

    //==============================================================================
    void handleEvent (SDL_Event* event);
    static bool eventDispatcher (void* userdata, SDL_Event* event);

    //==============================================================================
    static std::atomic_flag isInitialised;

    static ScopedValueSetter<int> enterEventDispatch()
    {
        return { eventDispatchDepth, eventDispatchDepth + 1 };
    }

private:
    template <class F>
    void processEvent (F&& function)
    {
        auto eventHandler = [function = std::forward<F> (function), weakSelf = WeakReference<SDLComponentNative> (this)]
        {
            if (weakSelf.wasObjectDeleted())
                return;

            function();
        };

        if (! MessageManager::getInstance()->isThisTheMessageThread())
            MessageManager::callAsync (std::move (eventHandler));
        else
            eventHandler();
    }

    static bool requestMouseCapture();
    static void releaseMouseCapture();
    static void pollCapturedMouseState();
    bool cancelMouseGestureIfReleasedElsewhere();
    static void triggerPopupDismissalCheck();
    static void dismissPopupsIfNoNativeWindowHasFocus();
    static bool anyNativeWindowHasKeyboardFocus();
    static bool anyNativeWindowContains (Point<float> screenPosition);

    void updateMouseCapture (bool shouldBeActive);
    void setMouseCaptureReference (bool& isHeld, bool shouldBeHeld);
    void wrapUnboundedMouseCursor();
    void setUnboundedMouseCursorHidden (bool shouldBeHidden);
    void updateComponentUnderMouse (const MouseEvent& event);
    WeakReference<Component> updateComponentUnderMouse (const MouseEvent& event, const WeakReference<Component>& previousComponent);
    Point<float> getTouchPosition (const SDL_TouchFingerEvent& event) const;
    int findTouchFingerIndex (SDL_FingerID fingerId) const;
    int getFreeTouchIndex() const;
    TouchClickState& getTouchClickState (int touchIndex);
    static bool isNearLastClick (const std::optional<Point<float>>& downPosition, const std::optional<Point<float>>& lastClickPosition);

    bool hasNativeKeyboardFocus() const;

    bool isMouseEventFiltered (DesktopInputFilter::InputEventType type, const Point<float>& position, MouseEvent::Buttons buttons);

    void updateDesiredFrameRate();
    void updateEffectiveFrameRate (bool hasFocus);

    void updateFrameMargins();
    void clampSizeToUsableFrame (int& widthInWindowUnits, int& heightInWindowUnits) const;

#if YUP_EMSCRIPTEN
    struct AnimationFrameLoop;

    static EM_BOOL animationFrameCallback (double timestampMs, void* userData);

    void startAnimationFrameLoop();
    void stopAnimationFrameLoop();
    void renderAnimationFrame (double timestampMs);
#endif

    bool startRenderThread();
    void startRendering();
    void stopRendering();
    bool isRendering() const;
    void getRenderContext();
    void runWithComputeContext (const std::function<void()>& fn);
    bool isIdleFrame();
    bool renderFrame();

    static int mouseCaptureRequestCount;
    static uint32_t lastCapturedMouseButtonState;
    static bool popupDismissalCheckPending;
    static thread_local int eventDispatchDepth;

    friend class WeakReference<SDLComponentNative>;
    WeakReference<SDLComponentNative>::Master masterReference;

    SDL_Window* window = nullptr;
    void* nativeWindowHandle = nullptr;
    std::optional<float> aspectRatio;
    SDL_GLContext windowContext = nullptr;
    SDL_GLContext computeContext = nullptr;
    bool computeContextLost = false;

    void* parentWindow = nullptr;
    std::unique_ptr<NativeParentAttachment> parentAttachment;
    std::unique_ptr<ForeignOwnerTracker> foreignOwnerTracker;
    String windowTitle;
    uint32 windowFlags = 0;

    GpuPlatform currentGraphicsApi;

    std::unique_ptr<GraphicsContext> context;
    std::unique_ptr<rive::Renderer> renderer;

    WaitableTimer frameTimer;
    Color clearColor;
    Rectangle<int> screenBounds = { 0, 0, 1, 1 };
    std::optional<Size<int>> windowedSizeInWindowUnits;
    Point<float> lastMouseMovePosition = { -1.0f, -1.0f };
    Point<float> lastPointerLocalPosition;
    Point<float> unboundedMouseAnchor; // where the cursor was hidden, in the coordinates of the component
    Point<float> unboundedMouseOffset; // what the cursor moved by before it was last put back there, in the same coordinates
    bool unboundedMouseEnabled = false;
    std::atomic_bool framePaintedSincePointerCheck { false };
    std::optional<Point<float>> lastMouseDownPosition;
    std::optional<yup::Time> lastMouseDownTime;
    std::optional<yup::Time> lastMouseUpTime;
    std::optional<Point<float>> lastClickPosition;
    WeakReference<Component> lastClickComponent;

    WeakReference<Component> lastComponentClicked;
    WeakReference<Component> lastComponentFocused;
    WeakReference<Component> reportedFocus;
    uint64 focusRevision = 0;
    void reportFocus (Component* target, FocusChangeType cause);
    bool acceptsFocus (Component* target) const;
    WeakReference<Component> lastComponentUnderMouse;
    WeakReference<Component> currentTextInputComponent;

    HashMap<int, char> keyState;
    MouseEvent::Buttons currentMouseButtons = MouseEvent::noButtons;
    double buttonsReleasedElsewhereSinceMs = 0.0;
    KeyModifiers currentKeyModifiers;
    Array<TouchFinger> activeTouches;
    Array<TouchClickState> touchClickStates;
    GestureRecognizer gestureRecognizer { [this] (const GestureEvent& event)
    {
        handleGesture (event);
    } };
    std::array<WeakReference<Component>, 6> gestureTargets;
    float trackpadPinchScale = 1.0f;
    bool trackpadPinchActive = false;
    Array<File> pendingDroppedFiles;
    String pendingDroppedText;

    std::optional<Point<float>> lastExternalDropPosition;
    RelativeTime doubleClickTime;

    RectangleList<float> currentRepaintAreas;
    CriticalSection repaintLock;
    RepaintMode repaintMode = RepaintMode::disjointRegions;

    struct ContextActivatorGuard : public ReferenceCountedObject
    {
        using Ptr = ReferenceCountedObjectPtr<ContextActivatorGuard>;

        CriticalSection lock;
        SDLComponentNative* native = nullptr;
    };

    ContextActivatorGuard::Ptr contextGuard { new ContextActivatorGuard };
    CriticalSection& glContextLock { contextGuard->lock };

#if YUP_EMSCRIPTEN
    String canvasId;
    AnimationFrameLoop* activeAnimationFrameLoop = nullptr;
    double lastAnimationFrameMs = 0.0;
    double displayFrameMs = 1000.0 / 60.0;
    double nextAnimationFrameMs = 0.0;
#endif

    std::optional<float> requestedFrameRate;
    std::atomic<float> desiredFrameRate = 60.0f;
    std::optional<float> unfocusedFrameRate;
    std::atomic<float> effectiveFrameRate = 60.0f;
    std::atomic<float> currentFrameRate = 0.0f;
    double frameRateStartTimeSeconds = 0.0;
    uint64_t frameRateCounter = 0;

    int currentContentWidth = 0;
    int currentContentHeight = 0;
    std::atomic<uint64> windowPixelSize = 0; // width in the high 32 bits, height in the low 32 bits
    float windowUnitsPerPoint = 1.0f;
    Rectangle<int> lastSafeAreaInsets; // left, top, right and bottom insets stored as x, y, width and height
    bool internalBoundsChange = false;
    bool firstDisplay = true;

    WaitableEvent renderEvent { true };
    std::atomic<bool> vsyncEnabled = false;
    std::optional<bool> appliedVsyncEnabled;
    bool presentWaitsForVsync = false;
    bool isTemporaryWindow = false;
    std::atomic<bool> shouldRenderContinuous = false;
    double lastRenderTimeSeconds = 0.0;
    std::atomic<bool> renderAtomicMode = false;
    std::atomic<bool> renderWireframe = false;
    GpuTriangulationThresholds triangulationThresholds;
    mutable SpinLock triangulationThresholdsLock;
    bool updateOnlyWhenFocused = false;
    bool shouldCaptureMouse = false;
    bool mouseCaptureActive = false;
    bool globalMouseCaptureActive = false;
};

} // namespace yup

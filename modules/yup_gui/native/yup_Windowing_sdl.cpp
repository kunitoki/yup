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

std::atomic_flag SDLComponentNative::isInitialised = ATOMIC_FLAG_INIT;
int SDLComponentNative::mouseCaptureRequestCount = 0;
uint32_t SDLComponentNative::lastCapturedMouseButtonState = 0;
bool SDLComponentNative::popupDismissalCheckPending = false;
thread_local int SDLComponentNative::eventDispatchDepth = 0;

//==============================================================================

SDLComponentNative::SDLComponentNative (Component& component,
                                        const Options& options,
                                        void* parent)
    : ComponentNative (component, options.flags)
    , Thread ("YUP Render Thread", renderThreadStackSize)
    , parentWindow (parent)
    , currentGraphicsApi (resolveGraphicsApi (options.graphicsApi))
    , clearColor (options.clearColor.value_or (Colors::black))
    , screenBounds (component.getBounds().to<int>())
    , doubleClickTime (options.doubleClickTime.value_or (RelativeTime::milliseconds (200)))
    , repaintMode (options.repaintMode)
    , requestedFrameRate (options.framerateRedraw)
    , desiredFrameRate (options.framerateRedraw.value_or (60.0f))
    , unfocusedFrameRate (options.unfocusedFramerateRedraw)
    , effectiveFrameRate (options.framerateRedraw.value_or (60.0f))
    , vsyncEnabled (options.flags.test (vsync))
    , isTemporaryWindow (options.flags.test (temporaryWindow))
    , shouldRenderContinuous (options.flags.test (renderContinuous))
    , updateOnlyWhenFocused (options.updateOnlyWhenFocused)
    , shouldCaptureMouse (options.flags.test (captureMouse))
{
    incReferenceCount();

    contextGuard->native = this;

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: constructing native component: component=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (&component))) << ", parent=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (parent))) << ", bounds=" << component.getBounds().toString() << ", visible=" << String (component.isVisible() ? "true" : "false") << ", renderContinuous=" << String (shouldRenderContinuous ? "true" : "false") << ", updateOnlyWhenFocused=" << String (updateOnlyWhenFocused ? "true" : "false") << ", desiredFrameRate=" << String (desiredFrameRate));

    Desktop::getInstance()->registerNativeComponent (this);
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: registered native component");

    SDL_AddEventWatch (eventDispatcher, this);
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: registered window event watch");

    // Setup window hints and get flags
    windowFlags = setContextWindowHints (currentGraphicsApi);

    if (options.flags.test (resizableWindow) && parent == nullptr)
        windowFlags |= SDL_WINDOW_RESIZABLE;

    if (! component.isVisible())
        windowFlags |= SDL_WINDOW_HIDDEN;

    if (options.flags.test (allowHighDensityDisplay))
        windowFlags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;

    if (! options.flags.test (decoratedWindow))
        windowFlags |= SDL_WINDOW_BORDERLESS;

    if (options.flags.test (transparentWindow))
        windowFlags |= SDL_WINDOW_TRANSPARENT;

    if (options.flags.test (nonFocusableWindow))
        windowFlags |= SDL_WINDOW_NOT_FOCUSABLE;

    if (options.flags.test (alwaysOnTopWindow))
        windowFlags |= SDL_WINDOW_ALWAYS_ON_TOP;

    if (options.flags.test (temporaryWindow))
        windowFlags |= SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_UTILITY;

    SDL_SetHint (SDL_HINT_ORIENTATIONS, "Portrait PortraitUpsideDown LandscapeLeft LandscapeRight");
    SDL_SetHint (SDL_HINT_MOUSE_DOUBLE_CLICK_TIME, String (doubleClickTime.inMilliseconds()).toRawUTF8());
    SDL_SetHint (SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

    // Touch input is delivered by YUP itself through the SDL_EVENT_FINGER_* handlers
    // below, so don't let SDL also synthesize mouse events from the same touches.
    SDL_SetHint (SDL_HINT_TOUCH_MOUSE_EVENTS, "0");

    // Create the window, renderer and parent it
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: creating window: title=" << component.getTitle() << ", flags=" << String::toHexString (static_cast<int> (windowFlags)) << ", parent=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (parent))));

#if YUP_WINDOWS
    if (parent != nullptr)
    {
        static const wchar_t childWindowClass[] = L"YUPChildWindow";
        static bool childWindowClassRegistered = false;

        if (! childWindowClassRegistered)
        {
            WNDCLASSEXW wc = {};
            wc.cbSize = sizeof (WNDCLASSEXW);
            wc.lpfnWndProc = DefWindowProcW;
            wc.hInstance = GetModuleHandleW (nullptr);
            wc.hCursor = LoadCursorW (nullptr, IDC_ARROW);
            wc.lpszClassName = childWindowClass;
            childWindowClassRegistered = RegisterClassExW (&wc) != 0;
        }

        DWORD style = WS_CHILDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;

        if (options.flags.test (decoratedWindow))
            style |= WS_CAPTION;

        if (component.isVisible())
            style |= WS_VISIBLE;

        HWND childHwnd = CreateWindowExW (0,
                                          childWindowClass,
                                          component.getTitle().toWideCharPointer(),
                                          style,
                                          0,
                                          0,
                                          1,
                                          1,
                                          reinterpret_cast<HWND> (parent),
                                          nullptr,
                                          GetModuleHandleW (nullptr),
                                          nullptr);

        if (childHwnd == nullptr)
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unable to create child window");
            return;
        }

        SDL_PropertiesID windowProps = SDL_CreateProperties();
        SDL_SetPointerProperty (windowProps, SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER, reinterpret_cast<void*> (childHwnd));
        window = SDL_CreateWindowWithProperties (windowProps);
        SDL_DestroyProperties (windowProps);

        if (window == nullptr)
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unable to wrap child window with SDL: " << SDL_GetError());
            DestroyWindow (childHwnd);
            return;
        }
    }
    else
#endif
    {
        window = SDL_CreateWindow (component.getTitle().toRawUTF8(), 1, 1, windowFlags);
        if (window == nullptr)
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unable to create heavyweight window: " << SDL_GetError());
            return; // TODO - raise something ?
        }
    }

#if YUP_EMSCRIPTEN
    canvasId = options.emscriptenCanvasId;

    // clang-format off
    EM_ASM ({
        var canvas = document.querySelector (UTF8ToString ($0));
        if (! canvas || canvas.yupPointerCaptureInstalled)
            return;

        canvas.yupPointerCaptureInstalled = true;
        canvas.addEventListener ("pointerdown", function (event)
        {
            try { canvas.setPointerCapture (event.pointerId); } catch (e) {}
        });

        var heldButtons = 0;
        var heldX = 0;
        var heldY = 0;

        var trackHeldButtons = function (event)
        {
            if (event.pointerType !== "mouse")
                return;

            // Locking the pointer takes its capture away, which releases no button
            if (event.type === "lostpointercapture" && document.pointerLockElement === canvas)
                return;

            if (event.buttons === 0 && event.type !== "pointerup")
            {
                for (var bit = 0; bit < 5; ++bit)
                {
                    if ((heldButtons & (1 << bit)) === 0)
                        continue;

                    heldButtons &= ~(1 << bit);
                    canvas.dispatchEvent (new PointerEvent ("pointerup", {
                        pointerId: event.pointerId,
                        pointerType: "mouse",
                        bubbles: true,
                        button: bit === 1 ? 2 : bit === 2 ? 1 : bit,
                        buttons: heldButtons,
                        clientX: heldX,
                        clientY: heldY
                    }));
                }
            }

            heldButtons = event.buttons;

            if (heldButtons !== 0)
            {
                heldX = event.clientX;
                heldY = event.clientY;
            }
        };

        (["pointerdown", "pointermove", "pointerup", "pointerenter", "pointerleave", "pointercancel", "lostpointercapture"]).forEach (function (type)
        {
            canvas.addEventListener (type, trackHeldButtons, true);
        });
    }, SDL_GetStringProperty (SDL_GetWindowProperties (window), SDL_PROP_WINDOW_EMSCRIPTEN_CANVAS_ID_STRING, canvasId.toRawUTF8()));
    // clang-format on
#endif

    SDL_SetWindowFocusable (window, ! options.flags.test (nonFocusableWindow));

    if (eventDispatchDepth == 0)
        SDL_PumpEvents();

    nativeWindowHandle = getNativeWindowHandle (window);

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: created window: id=" << static_cast<int64> (SDL_GetWindowID (window)) << ", window=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (window))));

    windowUnitsPerPoint = getWindowUnitsPerPoint (window);

    if (parent != nullptr)
    {
        parentAttachment = std::make_unique<NativeParentAttachment> (parent, window);
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: attached to native parent");
    }

#if YUP_MAC
    if (! YUPApplicationBase::isStandaloneApp())
        installHostKeyEventForwarding (window);
#endif

    if (currentGraphicsApi == GpuPlatform::OpenGL || currentGraphicsApi == GpuPlatform::OpenGLES)
    {
        windowContext = SDL_GL_CreateContext (window);
        if (windowContext == nullptr)
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unable to create GL context: " << SDL_GetError());
            return; // TODO - raise something ?
        }

        SDL_GL_MakeCurrent (window, windowContext);

#if ! YUP_EMSCRIPTEN
        SDL_GL_SetAttribute (SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
        computeContext = SDL_GL_CreateContext (window);

        if (computeContext == nullptr)
            Logger::outputDebugString ("SDL: unable to create GL compute context, compute will fall back to the window context: " + String (SDL_GetError()));

        SDL_GL_MakeCurrent (window, windowContext);
#endif

        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: created GL context");
    }
    else if (currentGraphicsApi != GpuPlatform::Vulkan)
    {
        // Vulkan picks its present mode on the swapchain instead
        SDL_SetWindowSurfaceVSync (window, vsyncEnabled ? SDL_WINDOW_SURFACE_VSYNC_ADAPTIVE : SDL_WINDOW_SURFACE_VSYNC_DISABLED);
    }

    // Create the rendering context
    GraphicsContext::Options graphicsOptions;
    graphicsOptions.retinaDisplay = options.flags.test (allowHighDensityDisplay);
    graphicsOptions.vsync = vsyncEnabled;
    graphicsOptions.loaderFunction = [] (const char* name) -> void*
    {
        return reinterpret_cast<void*> (SDL_GL_GetProcAddress (name));
    };
    graphicsOptions.contextActivator = [guard = contextGuard] (const std::function<void()>& fn)
    {
        const ScopedLock sl (guard->lock);

        if (guard->native != nullptr)
            guard->native->runWithGraphicsContext (fn);
    };
    graphicsOptions.computeContextActivator = [guard = contextGuard] (const std::function<void()>& fn)
    {
        const ScopedLock sl (guard->lock);

        if (guard->native != nullptr)
            guard->native->runWithComputeContext (fn);
    };

#if YUP_RIVE_USE_VULKAN
    if (currentGraphicsApi == GpuPlatform::Vulkan)
    {
        graphicsOptions.vulkan = makeVulkanOptions (window);
        graphicsOptions.vulkan.transparent = options.flags.test (transparentWindow);
    }
#endif

    context = GraphicsContext::createContext (currentGraphicsApi, graphicsOptions);
    if (context == nullptr)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unable to create YUP GraphicsContext");
        return; // TODO - raise something ?
    }

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: created YUP GraphicsContext");

    // Resize after callbacks are in place
    updateFrameMargins();
    setBounds (
        { screenBounds.getX(),
          screenBounds.getY(),
          jmax (1, screenBounds.getWidth()),
          jmax (1, screenBounds.getHeight()) });

    // Attach the graphics surface to the native view on the message thread.
    {
        refreshWindowPixelSize();
        const auto contentSize = getContentSize();
        context->attachToWindow (getNativeHandle(), contentSize.getWidth(), contentSize.getHeight(), getScaleDpi());
    }

    // Check mouse capture
    if (shouldCaptureMouse && isVisible())
        updateMouseCapture (true);

    // Release the GL context on the message thread
#if ! YUP_EMSCRIPTEN
    if (currentGraphicsApi == GpuPlatform::OpenGL || currentGraphicsApi == GpuPlatform::OpenGLES)
        SDL_GL_MakeCurrent (window, nullptr);
#endif

    // Pick the frame rate before rendering starts, the realtime render thread is set up for it
    updateDesiredFrameRate();

    // Start the rendering
    startRendering();

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: native component constructed: window=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (window))) << ", context=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (context.get()))) << ", rendering=" << String (isRendering() ? "true" : "false"));
}

SDLComponentNative::~SDLComponentNative()
{
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: destroying native component: window=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (window))) << ", context=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (context.get()))) << ", rendering=" << String (isRendering() ? "true" : "false"));

    // Remove the event watch
    SDL_RemoveEventWatch (eventDispatcher, this);
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unregistered window event watch");

    updateMouseCapture (false);
    setGlobalMouseCaptureActive (false);
    enableUnboundedMouseMovement (false, {});

    // Stop the rendering first, before touching any SDL resources
    stopRendering();

    // Unregister this component from the desktop
    if (auto* desktop = Desktop::getInstanceWithoutCreating())
        desktop->unregisterNativeComponent (this);

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unregistered native component");

    // Destroy graphics resources before the SDL window
    if (window != nullptr && windowContext != nullptr)
        SDL_GL_MakeCurrent (window, windowContext);

    renderer.reset();
    context.reset();

    {
        const ScopedLock sl (contextGuard->lock);
        contextGuard->native = nullptr;
    }

    // Destroy the window
    if (window != nullptr)
    {
        SDL_GL_MakeCurrent (window, nullptr);

        if (computeContext != nullptr)
        {
            SDL_GL_DestroyContext (computeContext);
            computeContext = nullptr;
        }

        if (windowContext != nullptr)
        {
            SDL_GL_DestroyContext (windowContext);
            windowContext = nullptr;
        }

        parentAttachment.reset();
        foreignOwnerTracker.reset();

        if (eventDispatchDepth == 0)
        {
            SDL_DestroyWindow (window);
        }
        else
        {
            // Even hiding the window can pump events on X11.
            MessageManager::callAsync ([windowId = SDL_GetWindowID (window)]
            {
                if (auto* windowToDestroy = SDL_GetWindowFromID (windowId))
                    SDL_DestroyWindow (windowToDestroy);
            });
        }

        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: destroyed window");
        nativeWindowHandle = nullptr;
        window = nullptr;
    }

    masterReference.clear();

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: native component destroyed");
}

//==============================================================================

void SDLComponentNative::setTitle (const String& title)
{
    if (windowTitle == title)
        return;

    if (window != nullptr)
        SDL_SetWindowTitle (window, title.toRawUTF8());

    windowTitle = title;
}

String SDLComponentNative::getTitle() const
{
#if ! (YUP_EMSCRIPTEN && (RIVE_WEBGL || RIVE_WEBGPU))
    if (window == nullptr)
        return {};

    if (auto title = SDL_GetWindowTitle (window))
        return String::fromUTF8 (title);
#endif

    return windowTitle;
}

//==============================================================================

void SDLComponentNative::setVisible (bool shouldBeVisible)
{
    if (window == nullptr)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setVisible skipped: window is null, visible=" << String (shouldBeVisible ? "true" : "false"));
        return;
    }

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setVisible " << String (shouldBeVisible ? "true" : "false") << ", currentFlags=" << String::toHexString (static_cast<int> (SDL_GetWindowFlags (window))));

    if (shouldBeVisible)
    {
        const auto frame = getBounds();
        const auto previousMargins = frameMargins;
        SDL_ShowWindow (window);
        // Some window managers only report the borders once the window is shown.
        updateFrameMargins();
        if (previousMargins.isZero() && ! frameMargins.isZero())
            setBounds (frame);

        repaint();
        updateMouseCapture (true);

#if YUP_MAC
        // Bring the first top-level standalone window to the front and make it key on launch. The
        // app itself is activated earlier via -finishLaunching (see the mac AppDelegate); this just
        // promotes our main window, like a normal app does when showing it.
        const bool isFocusable = (SDL_GetWindowFlags (window) & SDL_WINDOW_NOT_FOCUSABLE) == 0;

        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setVisible(true) activation guard: parent=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (parentWindow)))
                                         << ", focusable=" << String (isFocusable ? "true" : "false")
                                         << ", standalone=" << String (YUPApplicationBase::isStandaloneApp() ? "true" : "false"));

        if (parentWindow == nullptr && isFocusable && YUPApplicationBase::isStandaloneApp())
            activateAppWindowOnLaunch (getNativeHandle());
#endif
    }
    else
    {
        updateMouseCapture (false);
        SDL_HideWindow (window);
    }
}

bool SDLComponentNative::isVisible() const
{
    return window != nullptr && (SDL_GetWindowFlags (window) & SDL_WINDOW_HIDDEN) == 0;
}

//==============================================================================

bool SDLComponentNative::isResizable() const
{
    return window != nullptr && (SDL_GetWindowFlags (window) & SDL_WINDOW_RESIZABLE) != 0;
}

void SDLComponentNative::setResizable (bool shouldBeResizable)
{
    if (window == nullptr || parentWindow != nullptr)
        return;

    SDL_SetWindowResizable (window, shouldBeResizable);
    updateFrameMargins();
}

//==============================================================================

uint64 SDLComponentNative::getSystemWindowId() const
{
    if (parentWindow != nullptr)
        return 0;

    return yup::getSystemWindowId (window);
}

void SDLComponentNative::setForeignOwner (uint64 ownerWindowId, int ownerProcessId)
{
    if (window == nullptr || parentWindow != nullptr)
        return;

    const auto wasTracking = foreignOwnerTracker != nullptr;
    foreignOwnerTracker.reset();

    if (wasTracking)
        SDL_SetWindowAlwaysOnTop (window, (windowFlags & SDL_WINDOW_ALWAYS_ON_TOP) != 0);

#if YUP_MAC || YUP_WINDOWS
    if (ownerWindowId != 0)
        foreignOwnerTracker = std::make_unique<ForeignOwnerTracker> (window, ownerProcessId);
#elif YUP_LINUX
    ignoreUnused (ownerProcessId);
    setTransientForForeignWindow (window, ownerWindowId);
#else
    ignoreUnused (ownerProcessId);
#endif
}

//==============================================================================

void SDLComponentNative::toFront()
{
    if (window != nullptr && isVisible())
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: raise window");
        SDL_RaiseWindow (window);
    }
}

//==============================================================================

Size<int> SDLComponentNative::getContentSize() const
{
    // Cached from SDL events, the render thread can't query the window (UIKit and AppKit are main thread only)
    const auto packedSize = windowPixelSize.load (std::memory_order_acquire);
    const auto width = static_cast<int> (packedSize >> 32);
    const auto height = static_cast<int> (packedSize & 0xffffffffu);

    if (width > 0 && height > 0)
        return { width, height };

    return { jmax (1, currentContentWidth), jmax (1, currentContentHeight) };
}

void SDLComponentNative::setWindowPixelSize (int width, int height)
{
    if (width <= 0 || height <= 0)
        return;

    windowPixelSize.store ((static_cast<uint64> (static_cast<uint32> (width)) << 32) | static_cast<uint32> (height),
                           std::memory_order_release);
}

void SDLComponentNative::refreshWindowPixelSize()
{
    if (window == nullptr)
        return;

    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels (window, &width, &height);
    setWindowPixelSize (width, height);
}

//==============================================================================

void SDLComponentNative::setSize (const Size<int>& newSize)
{
    if (window == nullptr)
        return;

    screenBounds = screenBounds.withSize (newSize);

    if (parentAttachment != nullptr)
        parentAttachment->setSize (newSize);

    if (auto currentSize = getSize(); currentSize != newSize)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setSize " << currentSize.toString() << " -> " << newSize.toString());

        const auto scale = windowUnitsPerPoint;
        int width = jmax (1, roundToInt (newSize.getWidth() * scale));
        int height = jmax (1, roundToInt (newSize.getHeight() * scale));

        clampSizeToUsableFrame (width, height);

        SDL_SetWindowSize (window, width, height);
    }
}

void SDLComponentNative::updateFrameMargins()
{
#if YUP_DESKTOP && ! YUP_EMSCRIPTEN
    if (parentAttachment != nullptr || isFullScreen() || ! isDecorated())
    {
        frameMargins = {};
        return;
    }

    const auto borders = getWindowBorders (window);
    const auto scale = windowUnitsPerPoint;
    frameMargins = { roundToInt (borders.getLeft() / scale), roundToInt (borders.getTop() / scale),
                     roundToInt (borders.getRight() / scale), roundToInt (borders.getBottom() / scale) };
#endif
}

void SDLComponentNative::clampSizeToUsableFrame (int& widthInWindowUnits, int& heightInWindowUnits) const
{
#if YUP_DESKTOP && ! YUP_EMSCRIPTEN
    if (window == nullptr || parentAttachment != nullptr || isFullScreen() || ! isDecorated())
        return;

    const auto displayID = SDL_GetDisplayForWindow (window);
    SDL_Rect usable {};
    if (displayID == 0 || ! SDL_GetDisplayUsableBounds (displayID, &usable))
        return;

    const auto borders = getWindowBorders (window);
    constexpr int margin = 2;
    const int maxWidth = jmax (1, usable.w - borders.getHorizontal() - margin);
    const int maxHeight = jmax (1, usable.h - borders.getVertical() - margin);

    if (widthInWindowUnits <= maxWidth && heightInWindowUnits <= maxHeight)
        return;

    if (aspectRatio.has_value() && *aspectRatio > 0.0f)
    {
        auto width = static_cast<float> (jmin (widthInWindowUnits, maxWidth));
        auto height = width / *aspectRatio;

        if (height > static_cast<float> (maxHeight))
        {
            height = static_cast<float> (maxHeight);
            width = height * *aspectRatio;
        }

        widthInWindowUnits = jmax (1, roundToInt (width));
        heightInWindowUnits = jmax (1, roundToInt (height));
    }
    else
    {
        widthInWindowUnits = jmin (widthInWindowUnits, maxWidth);
        heightInWindowUnits = jmin (heightInWindowUnits, maxHeight);
    }
#else
    ignoreUnused (widthInWindowUnits, heightInWindowUnits);
#endif
}

Size<int> SDLComponentNative::getSize() const
{
    int width = 0, height = 0;

    if (window != nullptr)
        SDL_GetWindowSize (window, &width, &height);

    const auto scale = windowUnitsPerPoint;
    return { roundToInt (width / scale), roundToInt (height / scale) };
}

void SDLComponentNative::setPosition (const Point<int>& newPosition)
{
    if (window == nullptr)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setPosition skipped: window is null, position=" << newPosition.toString());
        return;
    }

    // Embedded windows always sit over the area the host gives them
    if (parentAttachment != nullptr)
        return;

    screenBounds = screenBounds.withPosition (newPosition);

    if (auto currentPosition = getPosition(); currentPosition != newPosition)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setPosition " << currentPosition.toString() << " -> " << newPosition.toString());

        const auto scale = windowUnitsPerPoint;
        SDL_SetWindowPosition (window,
                               roundToInt (newPosition.getX() * scale),
                               roundToInt (newPosition.getY() * scale));
    }
}

Point<int> SDLComponentNative::getPosition() const
{
    int x = 0, y = 0;
    float scale = 1.0f;

#if ! (YUP_MOBILE || YUP_EMSCRIPTEN)
    if (window != nullptr)
        SDL_GetWindowPosition (window, &x, &y);

    scale = windowUnitsPerPoint;
#endif

    return { roundToInt (x / scale), roundToInt (y / scale) };
}

void SDLComponentNative::setBounds (const Rectangle<int>& newBounds)
{
#if YUP_ANDROID
    screenBounds = Rectangle<int> (0, 0, getSize());

#else
    if (window == nullptr)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setBounds skipped: window is null, bounds=" << newBounds.toString());
        return;
    }

    // Embedded windows always sit over the area the host gives them
    if (parentAttachment != nullptr)
    {
        setSize (newBounds.getSize());
        return;
    }

    auto adjustedBounds = newBounds;

#if YUP_EMSCRIPTEN && (RIVE_WEBGL || RIVE_WEBGPU)
    //const double devicePixelRatio = emscripten_get_device_pixel_ratio();
    //SDL_SetWindowSize (window,
    //                   jmax (0, (int) (newBounds.getWidth() * devicePixelRatio)),
    //                   jmax (0, (int) (newBounds.getHeight() * devicePixelRatio)));

    SDL_SetWindowSize (window,
                       jmax (0, newBounds.getWidth()),
                       jmax (0, newBounds.getHeight()));

    emscripten_set_element_css_size (canvasId.toRawUTF8(),
                                     jmax (0, newBounds.getWidth()),
                                     jmax (0, newBounds.getHeight()));

#else
    const auto scale = windowUnitsPerPoint;

    adjustedBounds.reduce (frameMargins);
    adjustedBounds.setSize ({ jmax (1, adjustedBounds.getWidth()), jmax (1, adjustedBounds.getHeight()) });

    if (auto currentSize = getSize(); currentSize != adjustedBounds.getSize())
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setBounds size " << currentSize.toString() << " -> " << adjustedBounds.getSize().toString() << ", requested=" << newBounds.toString());
        SDL_SetWindowSize (window,
                           roundToInt (adjustedBounds.getWidth() * scale),
                           roundToInt (adjustedBounds.getHeight() * scale));
    }

#endif

    if (auto currentPosition = getPosition(); currentPosition != adjustedBounds.getPosition())
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setBounds position " << currentPosition.toString() << " -> " << adjustedBounds.getPosition().toString() << ", requested=" << newBounds.toString());

        const auto positionScale = windowUnitsPerPoint;
        SDL_SetWindowPosition (window,
                               roundToInt (adjustedBounds.getX() * positionScale),
                               roundToInt (adjustedBounds.getY() * positionScale));
    }

    screenBounds = adjustedBounds;

#endif
}

Rectangle<int> SDLComponentNative::getBounds() const
{
    return screenBounds.enlarged (frameMargins);
}

//==============================================================================

Rectangle<int> SDLComponentNative::getSafeAreaBounds() const
{
    if (SDL_Rect safeArea; window != nullptr && SDL_GetWindowSafeArea (window, &safeArea))
    {
        const auto scale = windowUnitsPerPoint;
        return { roundToInt (safeArea.x / scale),
                 roundToInt (safeArea.y / scale),
                 roundToInt (safeArea.w / scale),
                 roundToInt (safeArea.h / scale) };
    }

    return { 0, 0, getSize() };
}

//==============================================================================

void SDLComponentNative::setAspectRatio (std::optional<float> newAspectRatio)
{
    aspectRatio = newAspectRatio;

    // On the web the page sizes the canvas: SDL would clamp its backbuffer to the ratio, and the page stretch it.
#if ! YUP_EMSCRIPTEN
    if (window == nullptr)
        return;

    // Zero for both bounds lets the window resize freely again.
    const auto ratio = aspectRatio.value_or (0.0f);
    SDL_SetWindowAspectRatio (window, ratio, ratio);

    if (! aspectRatio.has_value())
        resetNativeResizeIncrements (window);
#endif
}

std::optional<float> SDLComponentNative::getAspectRatio() const
{
    return aspectRatio;
}

//==============================================================================

void SDLComponentNative::setFullScreen (bool shouldBeFullScreen)
{
    if (window == nullptr)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setFullScreen skipped: window is null, fullScreen=" << String (shouldBeFullScreen ? "true" : "false"));
        return;
    }

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setFullScreen " << String (shouldBeFullScreen ? "true" : "false") << ", current=" << String (isFullScreen() ? "true" : "false"));

#if YUP_EMSCRIPTEN
    if (shouldBeFullScreen)
        emscripten_request_fullscreen (canvasId.toRawUTF8(), false);
    else
        emscripten_exit_fullscreen();
#else
    if (shouldBeFullScreen && ! isFullScreen())
    {
        windowedSizeInWindowUnits.reset();
        int width = 0, height = 0;
        if ((SDL_GetWindowFlags (window) & SDL_WINDOW_MAXIMIZED) == 0 && SDL_GetWindowSize (window, &width, &height))
            windowedSizeInWindowUnits.emplace (width, height);
    }

    if (! SDL_SetWindowFullscreen (window, shouldBeFullScreen))
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: setFullScreen failed: " << SDL_GetError());
        return;
    }

    // SDL can restore the 1x1 creation size instead of the last windowed client size.
    if (! shouldBeFullScreen && windowedSizeInWindowUnits.has_value())
    {
        const auto size = *windowedSizeInWindowUnits;
        windowedSizeInWindowUnits.reset();
        if (! SDL_SetWindowSize (window, size.getWidth(), size.getHeight()))
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: restoring window size failed: " << SDL_GetError());
        }
    }
#endif
}

bool SDLComponentNative::isFullScreen() const
{
    return window != nullptr && (SDL_GetWindowFlags (window) & SDL_WINDOW_FULLSCREEN) != 0;
}

//==============================================================================

bool SDLComponentNative::isDecorated() const
{
    return window != nullptr && (SDL_GetWindowFlags (window) & SDL_WINDOW_BORDERLESS) == 0;
}

//==============================================================================

void SDLComponentNative::setOpacity (float opacity)
{
    if (window != nullptr)
        SDL_SetWindowOpacity (window, jlimit (0.0f, 1.0f, opacity));
}

float SDLComponentNative::getOpacity() const
{
    if (window != nullptr)
        return SDL_GetWindowOpacity (window);

    return 1.0f;
}

//==============================================================================

bool SDLComponentNative::acceptsFocus (Component* target) const
{
    if (target == nullptr || target->getNativeComponent() != this || ! target->getWantsKeyboardFocus()
        || ! target->isShowing() || ! target->isEnabled())
        return false;

    auto& boundary = getFocusBoundary();
    for (auto* current = target; current != nullptr; current = current->getParentComponent())
    {
        if (current->flags.isBeingDeleted || current->flags.relinquishingSubtree
            || (current == target && current->flags.relinquishingFocus))
            return false;

        if (current == &boundary)
            return true;
    }

    return false;
}

void SDLComponentNative::reportFocus (Component* target, FocusChangeType cause)
{
    if (reportedFocus == target && ! reportedFocus.wasObjectDeleted())
        return;

    auto previous = reportedFocus;
    reportedFocus = target;
    if (auto callback = onKeyboardFocusChanged)
        callback (previous, reportedFocus, cause);
}

void SDLComponentNative::setFocusedComponent (Component* comp, FocusChangeType cause)
{
    YUP_ASSERT_MESSAGE_THREAD
    if (comp != nullptr && ! acceptsFocus (comp))
        return;

    const WeakReference<SDLComponentNative> self (this);
    const WeakReference<Component> root (&component), target (comp);
    const auto revision = ++focusRevision;
    const auto superseded = [&]
    {
        return self == nullptr || root == nullptr || root->getNativeComponent() != this || revision != focusRevision;
    };

    if (lastComponentFocused == target.get() && target != nullptr && target->isFocused() && hasNativeKeyboardFocus())
    {
        reportFocus (target.get(), cause);
        return;
    }

    // Clear the old owner before callbacks: a request from focusLost must not lose it twice.
    auto previous = lastComponentFocused;
    lastComponentFocused = nullptr;
    if (previous != nullptr && previous->isFocused() && ! previous->flags.isBeingDeleted)
    {
        previous->internalFocusChanged (false);
        if (superseded())
            return;

        if (previous != nullptr)
        {
            previous->repaint();
            previous->internalFocusOfComponentChanged (cause);
            if (superseded())
                return;
        }
    }

    if (previous != nullptr && currentTextInputComponent == previous.get())
        stopTextInput (*previous);

    if (! acceptsFocus (target.get()))
    {
        reportFocus (nullptr, cause);
        return;
    }

    lastComponentFocused = target;
    for (auto* parent = target->getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        if (parent->isFocusGroup())
            parent->rememberedFocus = target;

    if (! hasNativeKeyboardFocus())
    {
        // A synchronous activation must see the requested target, not the previous one.
        if (window == nullptr || ! isVisible() || cause == FocusChangeType::nativeActivation)
            return;

        SDL_RaiseWindow (window);
        if (superseded())
            return;
        focusNativeWindow (getNativeHandle());
        if (superseded() || ! hasNativeKeyboardFocus() || ! acceptsFocus (target.get()))
            return;
    }

    target->internalFocusChanged (true);
    if (superseded())
        return;

    if (target != nullptr)
    {
        target->repaint();
        target->internalFocusOfComponentChanged (cause);
        if (superseded())
            return;
    }

    reportFocus (target.get(), cause);
}

Component* SDLComponentNative::getFocusedComponent() const
{
    auto* target = lastComponentFocused.get();
    return target != nullptr && target->isFocused() && hasNativeKeyboardFocus() ? target : nullptr;
}

//==============================================================================

bool SDLComponentNative::isContinuousRepaintingEnabled() const
{
    return shouldRenderContinuous;
}

void SDLComponentNative::enableContinuousRepainting (bool shouldBeEnabled)
{
    shouldRenderContinuous = shouldBeEnabled;
}

bool SDLComponentNative::isAtomicModeEnabled() const
{
    return renderAtomicMode.load (std::memory_order_relaxed);
}

void SDLComponentNative::enableAtomicMode (bool shouldBeEnabled)
{
    renderAtomicMode.store (shouldBeEnabled, std::memory_order_relaxed);

    repaint();
}

bool SDLComponentNative::isWireframeEnabled() const
{
    return renderWireframe.load (std::memory_order_relaxed);
}

void SDLComponentNative::enableWireframe (bool shouldBeEnabled)
{
    renderWireframe.store (shouldBeEnabled, std::memory_order_relaxed);

    repaint();
}

GpuTriangulationThresholds SDLComponentNative::getTriangulationThresholds() const
{
    const SpinLock::ScopedLockType lock (triangulationThresholdsLock);
    return triangulationThresholds;
}

void SDLComponentNative::setTriangulationThresholds (const GpuTriangulationThresholds& thresholds)
{
    {
        const SpinLock::ScopedLockType lock (triangulationThresholdsLock);
        triangulationThresholds = thresholds;
    }

    repaint();
}

//==============================================================================

void SDLComponentNative::repaint()
{
    const auto fullArea = Rectangle<float>().withSize (screenBounds.getSize().to<float>());

    {
        const ScopedLock sl (repaintLock);
        currentRepaintAreas.clearQuick();
        currentRepaintAreas.add (fullArea);
    }

#if ! YUP_EMSCRIPTEN
    renderEvent.signal();
#endif
}

void SDLComponentNative::repaint (const Rectangle<float>& rect)
{
    {
        const ScopedLock sl (repaintLock);
        currentRepaintAreas.add (rect);
    }

#if ! YUP_EMSCRIPTEN
    renderEvent.signal();
#endif
}

const RectangleList<float>& SDLComponentNative::getRepaintAreas() const
{
    return currentRepaintAreas;
}

SDLComponentNative::RepaintMode SDLComponentNative::getRepaintMode() const
{
    return repaintMode;
}

//==============================================================================

float SDLComponentNative::getScaleDpi() const
{
    if (window == nullptr || (windowFlags & SDL_WINDOW_HIGH_PIXEL_DENSITY) == 0)
        return 1.0f;

    const auto scale = SDL_GetWindowDisplayScale (window);
    return scale > 0.0f ? scale : 1.0f;
}

float SDLComponentNative::getCurrentFrameRate() const
{
    return currentFrameRate.load (std::memory_order_relaxed);
}

float SDLComponentNative::getDesiredFrameRate() const
{
    return desiredFrameRate.load (std::memory_order_relaxed);
}

void SDLComponentNative::setDesiredFrameRate (std::optional<float> newFrameRate)
{
    YUP_ASSERT_MESSAGE_THREAD

    requestedFrameRate = newFrameRate;

    updateDesiredFrameRate();
}

void SDLComponentNative::updateDesiredFrameRate()
{
    auto frameRate = requestedFrameRate.value_or (60.0f);

    // Without a requested rate, vsync follows the display so repaints between frames wait for the next refresh
    if (! requestedFrameRate.has_value() && vsyncEnabled.load (std::memory_order_relaxed) && window != nullptr)
    {
        if (const auto* mode = SDL_GetCurrentDisplayMode (SDL_GetDisplayForWindow (window)); mode != nullptr && mode->refresh_rate > 0.0f)
            frameRate = mode->refresh_rate;
    }

    desiredFrameRate.store (jmax (1.0f, frameRate), std::memory_order_relaxed);

    updateEffectiveFrameRate (hasNativeKeyboardFocus());
}

void SDLComponentNative::updateEffectiveFrameRate (bool hasFocus)
{
    const auto desired = desiredFrameRate.load (std::memory_order_relaxed);

    const auto effective = (unfocusedFrameRate.has_value() && ! hasFocus)
                             ? jmin (desired, jmax (1.0f, *unfocusedFrameRate))
                             : desired;

    if (effectiveFrameRate.exchange (effective, std::memory_order_relaxed) == effective)
        return;

    if (isTimerRunning())
        startTimerHz (roundToInt (effective));

    renderEvent.signal();
}

//==============================================================================

bool SDLComponentNative::isVsyncEnabled() const
{
    return vsyncEnabled.load (std::memory_order_relaxed);
}

void SDLComponentNative::setVsyncEnabled (bool shouldEnable)
{
    YUP_ASSERT_MESSAGE_THREAD

    if (vsyncEnabled.exchange (shouldEnable, std::memory_order_relaxed) == shouldEnable)
        return;

#if ! YUP_EMSCRIPTEN
    if (currentGraphicsApi != GpuPlatform::OpenGL && currentGraphicsApi != GpuPlatform::OpenGLES && currentGraphicsApi != GpuPlatform::Vulkan && window != nullptr)
        SDL_SetWindowSurfaceVSync (window, shouldEnable ? SDL_WINDOW_SURFACE_VSYNC_ADAPTIVE : SDL_WINDOW_SURFACE_VSYNC_DISABLED);
#endif

    updateDesiredFrameRate();

    repaint();
}

//==============================================================================

Point<float> SDLComponentNative::getCursorPosition() const
{
    YUP_ASSERT_MESSAGE_THREAD

    float x = 0, y = 0;

#if YUP_MOBILE || YUP_EMSCRIPTEN
    SDL_GetMouseState (&x, &y);
#else
    // SDL only tracks the pointer for windows receiving mouse moved events, which embedded (non key) child windows never do
    SDL_GetGlobalMouseState (&x, &y);

    if (window != nullptr)
    {
        const auto windowPosition = getWindowContentPosition (window);
        x -= windowPosition.getX();
        y -= windowPosition.getY();
    }
#endif

    // An unbounded press goes on from where the cursor was last put back
    return Point<float> (x, y) / windowUnitsPerPoint + unboundedMouseOffset;
}

//==============================================================================

rive::Factory* SDLComponentNative::getFactory()
{
    return context ? context->getFactory() : nullptr;
}

//==============================================================================

GraphicsContext* SDLComponentNative::getGraphicsContext()
{
    return context.get();
}

//==============================================================================

void* SDLComponentNative::getNativeHandle() const
{
#if YUP_ANDROID
    return getNativeWindowHandle (window);
#else
    return nativeWindowHandle;
#endif
}

void* SDLComponentNative::getNativeSurfaceHandle() const
{
#if YUP_LINUX
    if (window != nullptr && ! isX11VideoDriver())
        return SDL_GetPointerProperty (SDL_GetWindowProperties (window), SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
#endif

    return getNativeHandle();
}

//==============================================================================

void SDLComponentNative::startTextInput (Component& component)
{
    YUP_ASSERT_MESSAGE_THREAD

    if (window == nullptr)
        return;

    auto* target = dynamic_cast<TextInputTarget*> (std::addressof (component));
    if (target == nullptr)
        return;

    if (currentTextInputComponent != nullptr && currentTextInputComponent != std::addressof (component))
        SDL_StopTextInput (window);

    currentTextInputComponent = std::addressof (component);

    SDL_StartTextInput (window);

    updateTextInputRect (component);
}

void SDLComponentNative::updateTextInputRect (Component& component)
{
    YUP_ASSERT_MESSAGE_THREAD

    if (window == nullptr || currentTextInputComponent != std::addressof (component))
        return;

    auto* target = dynamic_cast<TextInputTarget*> (std::addressof (component));
    if (target == nullptr)
        return;

    const auto scale = windowUnitsPerPoint;

    SDL_Rect sdlRect;
    auto textRect = target->getTextInputRect();
    sdlRect.x = roundToInt (textRect.getX() * scale);
    sdlRect.y = roundToInt (textRect.getY() * scale);
    sdlRect.w = roundToInt (textRect.getWidth() * scale);
    sdlRect.h = roundToInt (textRect.getHeight() * scale);
    SDL_SetTextInputArea (window, &sdlRect, 0);
}

void SDLComponentNative::stopTextInput (Component& component)
{
    YUP_ASSERT_MESSAGE_THREAD

    if (window == nullptr)
        return;

    if (currentTextInputComponent == std::addressof (component))
    {
        currentTextInputComponent = nullptr;

        SDL_StopTextInput (window);
    }
}

//==============================================================================

void SDLComponentNative::run()
{
    double activeFrameRate = 0.0;
    double maxFrameTimeMs = 0.0;
    double renderCostMs = 0.0;
    double nextFrameDeadlineMs = 0.0;
    bool pacedByPresent = false;

    while (! threadShouldExit())
    {
        if (const auto rate = jmax (1.0, static_cast<double> (effectiveFrameRate.load (std::memory_order_relaxed)));
            rate != activeFrameRate)
        {
            activeFrameRate = rate;
            maxFrameTimeMs = 1000.0 / rate;
            renderCostMs = maxFrameTimeMs * 0.5;
            nextFrameDeadlineMs = yup::Time::getMillisecondCounterHiRes();
        }

        const double renderBudgetMs = jlimit (1.0, maxFrameTimeMs, renderCostMs * 1.15);

        while (! pacedByPresent)
        {
            const auto wakeTimeMs = nextFrameDeadlineMs - renderBudgetMs;
            const auto waitMs = wakeTimeMs - yup::Time::getMillisecondCounterHiRes();
            if (waitMs <= 0.0)
                break;

            if (waitMs > 1.0)
            {
                renderEvent.wait (waitMs - 1.0);
                renderEvent.reset();

                if (threadShouldExit())
                    break;

                continue;
            }

            frameTimer.waitUntil (wakeTimeMs);
            break;
        }

        if (threadShouldExit())
            break;

        const double renderStartMs = yup::Time::getMillisecondCounterHiRes();
        bool didPaint = false;

        YUP_TRY
        {
            YUP_AUTORELEASEPOOL
            {
                didPaint = renderFrame();
            }
        }
        YUP_CATCH_EXCEPTION

        if (threadShouldExit())
            break;

        pacedByPresent = didPaint && presentWaitsForVsync;

        if (didPaint && ! pacedByPresent)
            renderCostMs = renderCostMs * 0.9 + (yup::Time::getMillisecondCounterHiRes() - renderStartMs) * 0.1;

        const auto nowMs = yup::Time::getMillisecondCounterHiRes();
        do
        {
            nextFrameDeadlineMs += maxFrameTimeMs;
        } while (nextFrameDeadlineMs <= nowMs);

        // Frames paced by the present skip the wait, and on a display faster than the frame rate they
        // advance the deadline quicker than the clock: keep it within a frame of now.
        nextFrameDeadlineMs = jmin (nextFrameDeadlineMs, nowMs + maxFrameTimeMs + renderBudgetMs);
    }
}

//==============================================================================

void SDLComponentNative::runWithComputeContext (const std::function<void()>& fn)
{
    if (computeContext == nullptr)
    {
        runWithGraphicsContext (fn);
        return;
    }

    const ScopedLock sl (glContextLock);

    if (computeContextLost)
        return;

    jassert (currentGraphicsApi == GpuPlatform::OpenGL || currentGraphicsApi == GpuPlatform::OpenGLES);

    auto* previousContext = SDL_GL_GetCurrentContext();

    if (! SDL_GL_MakeCurrent (window, computeContext) || SDL_GL_GetCurrentContext() != computeContext)
    {
        Logger::outputDebugString ("SDL: unable to make GL compute context current, GPU compute is disabled: " + String (SDL_GetError()));

        computeContextLost = true;

        SDL_GL_MakeCurrent (window, previousContext);
        return;
    }

    fn();

    SDL_GL_MakeCurrent (window, previousContext);
}

//==============================================================================

void SDLComponentNative::runWithGraphicsContext (const std::function<void()>& fn)
{
#if ! YUP_EMSCRIPTEN
    const ScopedLock sl (glContextLock);

    const bool isGL = currentGraphicsApi == GpuPlatform::OpenGL || currentGraphicsApi == GpuPlatform::OpenGLES;

    if (isGL)
    {
        const bool wasCurrent = SDL_GL_GetCurrentContext() == windowContext;

        if (! wasCurrent)
            SDL_GL_MakeCurrent (window, windowContext);

        fn();

        if (! wasCurrent)
            SDL_GL_MakeCurrent (window, nullptr);

        return;
    }
#endif

    fn();
}

//==============================================================================

void SDLComponentNative::timerCallback()
{
#if ! (YUP_MOBILE || YUP_EMSCRIPTEN)
    if (window != nullptr && ! cancelMouseGestureIfReleasedElsewhere()) // WIN ONLY: currentMouseButtons != MouseEvent::noButtons
    {
        // A gesture started somewhere else owns the pointer until the button goes up, so this
        // window neither hovers nor drags anything while it runs
        const auto gestureOwnedElsewhere = lastComponentClicked == nullptr
                                        && currentMouseButtons == MouseEvent::noButtons
                                        && activeTouches.isEmpty()
                                        && SDL_GetGlobalMouseState (nullptr, nullptr) != 0;

        const auto ownsPointer = lastComponentClicked != nullptr || parentAttachment != nullptr || SDL_GetMouseFocus() == window;

        if (! ownsPointer)
        {
            if (lastComponentUnderMouse != nullptr)
                handleMouseLeave (getCursorPosition());
        }
        else if (! gestureOwnedElsewhere)
        {
            const auto cursorPosition = getCursorPosition();

            wrapUnboundedMouseCursor();

            const bool framePainted = framePaintedSincePointerCheck.exchange (false);

            if (lastMouseMovePosition != cursorPosition)
                handleMouseMoveOrDrag (cursorPosition);
            else if (framePainted)
                revalidateStationaryPointer();
        }
    }

    pollCapturedMouseState();
#endif
}

bool SDLComponentNative::cancelMouseGestureIfReleasedElsewhere()
{
    const auto releasedElsewhere = lastComponentClicked != nullptr
                                && currentMouseButtons != MouseEvent::noButtons
                                && activeTouches.isEmpty()
                                && SDL_GetGlobalMouseState (nullptr, nullptr) == 0
                                && ! SDL_HasEvent (SDL_EVENT_MOUSE_BUTTON_UP);

    if (! releasedElsewhere)
    {
        buttonsReleasedElsewhereSinceMs = 0.0;
        return false;
    }

    const auto now = Time::getMillisecondCounterHiRes();

    if (buttonsReleasedElsewhereSinceMs == 0.0)
    {
        buttonsReleasedElsewhereSinceMs = now;
        return true;
    }

    if (now - buttonsReleasedElsewhereSinceMs <= 100.0)
        return true;

    buttonsReleasedElsewhereSinceMs = 0.0;
    cancelCurrentMouseGesture();
    return false;
}

//==============================================================================

bool SDLComponentNative::isIdleFrame()
{
    if (shouldRenderContinuous.load (std::memory_order_relaxed) || hasFrameListeners() || hasThemeChanged())
        return false;

    // A lost surface is recreated by the frame
    if (context != nullptr && ! context->isSurfaceAvailable())
        return false;

    const auto contentSize = getContentSize();
    if (contentSize.getWidth() != currentContentWidth || contentSize.getHeight() != currentContentHeight)
        return false;

    const ScopedLock sl (repaintLock);
    return currentRepaintAreas.isEmpty();
}

bool SDLComponentNative::renderFrame()
{
    YUP_PROFILE_NAMED_INTERNAL_TRACE (RenderFrame);

    const bool isGL = currentGraphicsApi == GpuPlatform::OpenGL || currentGraphicsApi == GpuPlatform::OpenGLES;
    bool glContextLocked = false;
    bool frameBegun = false;

    auto renderInternal = [&]() -> bool
    {
        if (context == nullptr)
            return false;

        const auto contentSize = getContentSize();
        const auto contentWidth = contentSize.getWidth();
        const auto contentHeight = contentSize.getHeight();

        if (contentWidth == 0 || contentHeight == 0 || ! isVisible())
            return false;

        if (currentContentWidth != contentWidth || currentContentHeight != contentHeight || ! context->isSurfaceAvailable())
        {
            YUP_PROFILE_NAMED_INTERNAL_TRACE (ResizeRenderer);

            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: resize render target " << currentContentWidth << "x" << currentContentHeight << " -> " << contentWidth << "x" << contentHeight << ", dpiScale=" << getScaleDpi());

            currentContentWidth = contentWidth;
            currentContentHeight = contentHeight;

#if ! YUP_EMSCRIPTEN
            glContextLock.enter();

            if (isGL)
                SDL_GL_MakeCurrent (window, windowContext);
#endif

            context->onSizeChanged (getNativeHandle(), contentWidth, contentHeight, getScaleDpi(), 0);
            renderer = context->makeRenderer (contentWidth, contentHeight);
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: renderer " << String (renderer != nullptr ? "created" : "creation failed"));

#if ! YUP_EMSCRIPTEN
            if (isGL)
                SDL_GL_MakeCurrent (window, nullptr);

            glContextLock.exit();
#endif

            repaint();
        }

        // The surface is unavailable: skip the frame, the next one tries again
        if (! context->isSurfaceAvailable())
            return false;

        const auto renderContinuous = shouldRenderContinuous.load (std::memory_order_relaxed);
        const auto currentTimeSeconds = yup::Time::getMillisecondCounterHiRes() / 1000.0;

        const auto loadAction = (renderContinuous || ! clearColor.isOpaque())
                                ? rive::gpu::LoadAction::clear
                                : rive::gpu::LoadAction::preserveRenderTarget;

        rive::gpu::RenderContext::FrameDescriptor frameDescriptor;
        frameDescriptor.renderTargetWidth = static_cast<uint32_t> (currentContentWidth);
        frameDescriptor.renderTargetHeight = static_cast<uint32_t> (currentContentHeight);
        frameDescriptor.loadAction = loadAction;
        frameDescriptor.clearColor = clearColor.getARGB();
        frameDescriptor.disableRasterOrdering = renderAtomicMode.load (std::memory_order_relaxed);
        frameDescriptor.wireframe = renderWireframe.load (std::memory_order_relaxed);

        {
            const auto thresholds = getTriangulationThresholds();
            frameDescriptor.triangulationThresholds.minArea = thresholds.minArea;
            frameDescriptor.triangulationThresholds.maxVerbs = thresholds.maxVerbs;
            frameDescriptor.triangulationThresholds.frameBudgetMs = thresholds.frameBudgetMs;
        }
        frameDescriptor.fillsDisabled = false;
        frameDescriptor.strokesDisabled = false;

        RectangleList<float> repaintAreas;

        {
            YUP_PROFILE_NAMED_INTERNAL_TRACE (FrameListeners);

            callFrameListeners (currentTimeSeconds - lastRenderTimeSeconds);
            lastRenderTimeSeconds = currentTimeSeconds;
        }

        if (renderContinuous)
            repaint();

        {
            const ScopedLock sl (repaintLock);
            repaintAreas = std::move (currentRepaintAreas);
            currentRepaintAreas.clearQuick();
        }

        if (! renderContinuous && repaintAreas.isEmpty())
            return false;

        if (! renderContinuous && loadAction == rive::gpu::LoadAction::clear)
        {
            repaintAreas.clearQuick();
            repaintAreas.add (Rectangle<float>().withSize (screenBounds.getSize().to<float>()));
        }

#if ! YUP_EMSCRIPTEN
        glContextLock.enter();
        glContextLocked = true;

        if (isGL)
            SDL_GL_MakeCurrent (window, windowContext);

        // Emscripten stays out of this: SDL maps the swap interval onto the main loop timing, which must stay on
        // requestAnimationFrame. Not every driver takes the adaptive interval, fall back to plain vsync then.
        if (const bool vsync = vsyncEnabled.load (std::memory_order_relaxed); appliedVsyncEnabled != vsync)
        {
            appliedVsyncEnabled = vsync;

            const bool applied = ! isGL
                                   ? context->setVsyncEnabled (vsync)
                                   : vsync ? (SDL_GL_SetSwapInterval (SDL_WINDOW_SURFACE_VSYNC_ADAPTIVE) || SDL_GL_SetSwapInterval (1))
                                           : SDL_GL_SetSwapInterval (SDL_WINDOW_SURFACE_VSYNC_DISABLED);

            presentWaitsForVsync = vsync && applied;
        }
#endif

        {
            YUP_PROFILE_NAMED_INTERNAL_TRACE (ContextBegin);

            context->begin (frameDescriptor);
            frameBegun = true;
        }

        // Repaint the component hierarchy (runs user paint() under the lock).
        const auto repaintComponents = [&]
        {
            if (renderer != nullptr)
            {
                YUP_PROFILE_NAMED_INTERNAL_TRACE (InternalPaint);

                const auto dpiScale = getScaleDpi();
                const auto localBounds = component.getLocalBounds();

                const auto repaintRegion = makeRepaintRegion (repaintAreas, localBounds, repaintMode);

                // Kept for the frame, so that a development tool can show what it had to repaint
                frameRepaintAreas = repaintAreas;

                Graphics g (*context, *renderer, dpiScale);
                component.internalPaint (g, repaintRegion, renderContinuous);
            }
        };

        if (PaintProfiler::hasRegisteredComponents() && PaintProfiler::getInstance().isEnabled())
        {
            PaintProfiler::getInstance().beginFrame();
            const auto endFrameGuard = ErasedScopeGuard ([&]
            {
                PaintProfiler::getInstance().endFrame();
            });

            repaintComponents();
        }
        else
        {
            repaintComponents();
        }

        // What moved on screen may have moved under a stationary pointer too
        framePaintedSincePointerCheck = true;

        return true;
    };

    const auto measureFramesPerSecond = ErasedScopeGuard ([&]
    {
        const auto nowSeconds = yup::Time::getMillisecondCounterHiRes() / 1000.0;

        if (frameBegun)
            ++frameRateCounter;

        if (const auto elapsedSeconds = nowSeconds - frameRateStartTimeSeconds; elapsedSeconds >= 1.0)
        {
            currentFrameRate.store (static_cast<float> (static_cast<double> (frameRateCounter) / elapsedSeconds), std::memory_order_relaxed);

            frameRateStartTimeSeconds = nowSeconds;
            frameRateCounter = 0;
        }
    });

    auto endFrameAtExit = ErasedScopeGuard ([&]
    {
        if (frameBegun)
        {
            {
                YUP_PROFILE_NAMED_INTERNAL_TRACE (ContextEnd);

                context->end (getNativeHandle());
                context->tick();
            }

            if (isGL && window != nullptr)
            {
                YUP_PROFILE_NAMED_INTERNAL_TRACE (SwapWindow);

                SDL_GL_SwapWindow (window);
            }
        }

#if ! YUP_EMSCRIPTEN
        if (glContextLocked)
        {
            if (isGL && window != nullptr)
                SDL_GL_MakeCurrent (window, nullptr);
            
            glContextLock.exit();
        }
#endif
    });

    // Nothing to call and nothing to paint: the frame ends here, without stalling the message thread
    if (isIdleFrame())
    {
        lastRenderTimeSeconds = yup::Time::getMillisecondCounterHiRes() / 1000.0;
        return false;
    }

    {
        YUP_PROFILE_NAMED_INTERNAL_TRACE (RenderInternal);

#if ! YUP_EMSCRIPTEN
        const MessageManagerLock mmLock (Thread::getCurrentThread());
        if (! mmLock.lockWasGained())
            return false;

        if (! renderInternal())
            return false;
#else
        if (! renderInternal())
            return false;
#endif
    }

    return true;
}

//==============================================================================

#if YUP_EMSCRIPTEN
/*  The browser only ever presents on a refresh boundary, and requestAnimationFrame is the callback
    that runs on one. Driving frames from a Timer instead means the frame clock is the timer thread
    (a worker, because emscripten builds always pass -pthread), which posts a message that the main
    thread only drains on its next animation frame. Rendering straight from the animation frame
    removes that handshake from the frame path.
*/
struct SDLComponentNative::AnimationFrameLoop
{
    WeakReference<SDLComponentNative> owner;
};

EM_BOOL SDLComponentNative::animationFrameCallback (double timestampMs, void* userData)
{
    std::unique_ptr<AnimationFrameLoop> loop (static_cast<AnimationFrameLoop*> (userData));

    if (auto* native = loop->owner.get(); native != nullptr && native->activeAnimationFrameLoop == loop.get())
    {
        native->renderAnimationFrame (timestampMs);

        loop.release();

        return EM_TRUE;
    }

    return EM_FALSE;
}

void SDLComponentNative::startAnimationFrameLoop()
{
    if (activeAnimationFrameLoop != nullptr)
        return;

    lastAnimationFrameMs = 0.0;
    nextAnimationFrameMs = 0.0;
    activeAnimationFrameLoop = new AnimationFrameLoop { WeakReference<SDLComponentNative> (this) };

    emscripten_request_animation_frame_loop (animationFrameCallback, activeAnimationFrameLoop);
}

void SDLComponentNative::stopAnimationFrameLoop()
{
    activeAnimationFrameLoop = nullptr;
}

void SDLComponentNative::renderAnimationFrame (double timestampMs)
{
    if (lastAnimationFrameMs > 0.0)
    {
        const auto delta = jlimit (1.0, 100.0, timestampMs - lastAnimationFrameMs);
        displayFrameMs = displayFrameMs * 0.9 + delta * 0.1;
    }

    lastAnimationFrameMs = timestampMs;

    if (! vsyncEnabled)
    {
        if (timestampMs < nextAnimationFrameMs - displayFrameMs * 0.5)
            return;

        const auto wantedFrameMs = 1000.0 / jmax (1.0f, effectiveFrameRate.load (std::memory_order_relaxed));

        nextAnimationFrameMs += wantedFrameMs;
        if (nextAnimationFrameMs < timestampMs)
            nextAnimationFrameMs = timestampMs + wantedFrameMs;
    }

    YUP_TRY
    {
        renderFrame();
    }
    YUP_CATCH_EXCEPTION

    if (framePaintedSincePointerCheck.exchange (false) && SDL_GetMouseFocus() == window)
        revalidateStationaryPointer();
}

void SDLComponentNative::renderNow()
{
    YUP_TRY
    {
        renderFrame();
    }
    YUP_CATCH_EXCEPTION
}

//==============================================================================
// Called by the page shell. Getters return -1 until the application has created its window.
extern "C"
{
    int EMSCRIPTEN_KEEPALIVE yupIsVsyncEnabled()
    {
        auto* native = SDLComponentNative::getPrimaryNativeComponent();
        return native != nullptr ? (native->isVsyncEnabled() ? 1 : 0) : -1;
    }

    void EMSCRIPTEN_KEEPALIVE yupSetVsyncEnabled (int shouldEnable)
    {
        if (auto* native = SDLComponentNative::getPrimaryNativeComponent())
            native->setVsyncEnabled (shouldEnable != 0);
    }

    float EMSCRIPTEN_KEEPALIVE yupGetDesiredFrameRate()
    {
        auto* native = SDLComponentNative::getPrimaryNativeComponent();
        return native != nullptr ? native->getDesiredFrameRate() : -1.0f;
    }

    void EMSCRIPTEN_KEEPALIVE yupSetDesiredFrameRate (float newFrameRate)
    {
        if (auto* native = SDLComponentNative::getPrimaryNativeComponent())
            native->setDesiredFrameRate (newFrameRate > 0.0f ? std::optional<float> (newFrameRate) : std::nullopt);
    }

    float EMSCRIPTEN_KEEPALIVE yupGetCurrentFrameRate()
    {
        auto* native = SDLComponentNative::getPrimaryNativeComponent();
        return native != nullptr ? native->getCurrentFrameRate() : -1.0f;
    }

    // Lets the page give the window the canvas size it lays out, instead of stretching its pixels
    void EMSCRIPTEN_KEEPALIVE yupSetPrimaryWindowSize (int width, int height)
    {
        if (auto* native = SDLComponentNative::getPrimaryNativeComponent(); native != nullptr && width > 0 && height > 0)
            native->getComponent().setSize (static_cast<float> (width), static_cast<float> (height));
    }

    // Draws the window now instead of at its next animation frame. The browser clears a canvas that changes
    // size: what just gave the window another one calls this, or the canvas shows empty until that frame
    void EMSCRIPTEN_KEEPALIVE yupRenderPrimaryWindow()
    {
        if (auto* native = SDLComponentNative::getPrimaryNativeComponent())
            native->renderNow();
    }
}
#endif

//==============================================================================

bool SDLComponentNative::startRenderThread()
{
#if YUP_APPLE
    const auto frameTimeMs = 1000.0 / jmax (1.0, static_cast<double> (desiredFrameRate.load (std::memory_order_relaxed)));

    return startRealtimeThread (RealtimeOptions {}
                                    .withPeriodMs (frameTimeMs)
                                    .withProcessingTimeMs (frameTimeMs * 0.5)
                                    .withMaximumProcessingTimeMs (frameTimeMs));
#else
    return false;
#endif
}

void SDLComponentNative::startRendering()
{
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: startRendering requested: alreadyRendering=" << String (isRendering() ? "true" : "false") << ", desiredFrameRate=" << String (desiredFrameRate));

    lastRenderTimeSeconds = yup::Time::getMillisecondCounterHiRes() / 1000.0;
    frameRateStartTimeSeconds = lastRenderTimeSeconds;
    frameRateCounter = 0;

    updateEffectiveFrameRate (hasNativeKeyboardFocus());

#if YUP_EMSCRIPTEN
    startAnimationFrameLoop();
#else
    if (! isTimerRunning())
        startTimerHz (roundToInt (effectiveFrameRate.load (std::memory_order_relaxed)));

    if (! isThreadRunning() && ! startRenderThread())
        startThread (Priority::high);
#endif // YUP_EMSCRIPTEN

    repaint();

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: startRendering completed: rendering=" << String (isRendering() ? "true" : "false"));
}

void SDLComponentNative::stopRendering()
{
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: stopRendering requested: rendering=" << String (isRendering() ? "true" : "false"));

#if YUP_EMSCRIPTEN
        stopAnimationFrameLoop();
#else
    if (isTimerRunning())
    {
        stopTimer();
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: stopped render/input timer");
    }

    if (isThreadRunning())
    {
        signalThreadShouldExit();
        renderEvent.signal();
        notify();
        stopThread (-1);
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: stopped render thread");
    }
#endif // YUP_EMSCRIPTEN

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: stopRendering completed: rendering=" << String (isRendering() ? "true" : "false"));
}

bool SDLComponentNative::isRendering() const
{
#if YUP_EMSCRIPTEN
    return activeAnimationFrameLoop != nullptr;
#else
    return isThreadRunning();
#endif // YUP_EMSCRIPTEN
}

//==============================================================================

void SDLComponentNative::handleMouseMoveOrDrag (const Point<float>& position, TouchFinger* touchFinger)
{
    const auto buttons = touchFinger != nullptr ? touchFinger->buttons : currentMouseButtons;

    if (isMouseEventFiltered (buttons != MouseEvent::noButtons ? DesktopInputFilter::InputEventType::mouseDrag
                                                               : DesktopInputFilter::InputEventType::mouseMove,
                              position,
                              buttons))
        return;

    if (touchFinger != nullptr)
    {
        const auto fingerId = touchFinger->fingerId;
        const auto touchIndex = touchFinger->index;
        touchFinger->position = position;

        auto event = MouseEvent()
                         .withButtons (touchFinger->buttons)
                         .withModifiers (currentKeyModifiers)
                         .withPosition (position)
                         .withTouchIndex (touchIndex)
                         .withPressure (touchFinger->pressure);

        if (touchFinger->lastDownPosition)
            event = event.withLastMouseDownPosition (*touchFinger->lastDownPosition);

        if (touchFinger->lastDownTime)
            event = event.withLastMouseDownTime (*touchFinger->lastDownTime);

        if (auto* clickedComponent = touchFinger->clickedComponent.get())
        {
            event = event.withSourceComponent (clickedComponent);
            clickedComponent->internalMouseDrag (event.withRelativePositionTo (clickedComponent));
        }
        else if (touchFinger->index == 0)
        {
            const auto previousComponent = touchFinger->componentUnderPointer;
            const auto currentComponent = updateComponentUnderMouse (event, previousComponent);

            const auto index = findTouchFingerIndex (fingerId);
            if (index >= 0)
            {
                auto& finger = activeTouches.getReference (index);
                finger.componentUnderPointer = currentComponent;

                if (auto* underPointer = currentComponent.get())
                {
                    event = event.withSourceComponent (underPointer);
                    underPointer->internalMouseMove (event.withRelativePositionTo (underPointer));
                }
            }
        }

        // Lets a drag and drop session started by this finger follow it outside its component.
        Desktop::getInstance()->handleGlobalMouseDrag (MouseEvent (MouseEvent::leftButton, currentKeyModifiers, component.localToScreen (position))
                                                           .withTouchIndex (touchIndex));

        return;
    }

    auto event = MouseEvent()
                     .withButtons (currentMouseButtons)
                     .withModifiers (currentKeyModifiers)
                     .withPosition (position);

    if (lastMouseDownPosition)
        event = event.withLastMouseDownPosition (*lastMouseDownPosition);

    if (lastMouseDownTime)
        event = event.withLastMouseDownTime (*lastMouseDownTime);

    if (lastComponentClicked != nullptr)
    {
        event = event.withSourceComponent (lastComponentClicked);

        lastComponentClicked->internalMouseDrag (event.withRelativePositionTo (lastComponentClicked));
    }
    else
    {
        updateComponentUnderMouse (event);

        if (lastComponentUnderMouse != nullptr)
            lastComponentUnderMouse->internalMouseMove (event.withRelativePositionTo (lastComponentUnderMouse));
    }

    rememberPointerPosition (position);
}

void SDLComponentNative::rememberPointerPosition (const Point<float>& position)
{
    lastMouseMovePosition = position;

    if (auto* target = getPointerTarget())
        lastPointerLocalPosition = target->getLocalPointFromTopLevel (position);
}

Component* SDLComponentNative::getPointerTarget() const
{
    return lastComponentClicked != nullptr ? lastComponentClicked.get() : lastComponentUnderMouse.get();
}

void SDLComponentNative::revalidateStationaryPointer()
{
    const auto position = lastMouseMovePosition;

    if (lastComponentClicked == nullptr && component.findComponentAtForMouseEvent (position) != lastComponentUnderMouse.get())
    {
        handleMouseMoveOrDrag (position);
        return;
    }

    if (auto* target = getPointerTarget(); target != nullptr && ! target->getLocalPointFromTopLevel (position).approximatelyEqualTo (lastPointerLocalPosition))
        handleMouseMoveOrDrag (position);
}

void SDLComponentNative::handleMouseDown (const Point<float>& position, MouseEvent::Buttons button, KeyModifiers modifiers, TouchFinger* touchFinger)
{
    updateKeyModifiers (modifiers);

    if (isMouseEventFiltered (DesktopInputFilter::InputEventType::mouseDown, position, button))
        return;

    if (touchFinger != nullptr)
    {
        const auto fingerId = touchFinger->fingerId;
        touchFinger->position = position;
        touchFinger->buttons = static_cast<MouseEvent::Buttons> (touchFinger->buttons | button);

        if (touchFinger->buttons == button)
            touchFinger->clickedComponent = component.findComponentAtForMouseEvent (position);

        auto event = MouseEvent()
                         .withButtons (touchFinger->buttons)
                         .withModifiers (currentKeyModifiers)
                         .withPosition (position)
                         .withTouchIndex (touchFinger->index)
                         .withPressure (touchFinger->pressure);

        // A finger has no hover, so it enters the component under it before pressing it
        if (touchFinger->index == 0)
        {
            const auto previousComponent = touchFinger->componentUnderPointer;
            const auto currentComponent = updateComponentUnderMouse (event, previousComponent);

            const auto index = findTouchFingerIndex (fingerId);
            if (index < 0)
                return;

            touchFinger = &activeTouches.getReference (index);
            touchFinger->componentUnderPointer = currentComponent;
        }

        // Global listeners see the press before the component, as with a mouse button: popups close on a tap outside them
        Desktop::getInstance()->handleGlobalMouseDown (MouseEvent (touchFinger->buttons, currentKeyModifiers, component.localToScreen (position))
                                                           .withTouchIndex (touchFinger->index));

        // The listeners above may have reentered the event loop and reallocated activeTouches
        if (const auto index = findTouchFingerIndex (fingerId); index >= 0)
            touchFinger = &activeTouches.getReference (index);
        else
            return;

        if (auto* clickedComponent = touchFinger->clickedComponent.get())
        {
            const auto currentMouseDownTime = yup::Time::getCurrentTime();
            event = event.withSourceComponent (clickedComponent);

            clickedComponent->internalMouseDown (event.withRelativePositionTo (clickedComponent));

            // The user callback above may have reentered the event loop and reallocated
            // activeTouches, so re-resolve the finger by id before touching its state.
            const auto index = findTouchFingerIndex (fingerId);
            if (index >= 0)
            {
                auto& finger = activeTouches.getReference (index);
                finger.lastDownPosition = position;
                finger.lastDownTime = currentMouseDownTime;
            }
        }

        return;
    }

    currentMouseButtons = static_cast<MouseEvent::Buttons> (toMouseButtons (SDL_GetMouseState (nullptr, nullptr)) | button);

    if (currentMouseButtons == button)
        lastComponentClicked = component.findComponentAtForMouseEvent (position);

    auto event = MouseEvent()
                     .withButtons (currentMouseButtons)
                     .withModifiers (currentKeyModifiers)
                     .withPosition (position);

    if (auto* clickedComponent = lastComponentClicked.get())
    {
        const auto currentMouseDownTime = yup::Time::getCurrentTime();

        event = event.withSourceComponent (clickedComponent);

        clickedComponent->internalMouseDown (event.withRelativePositionTo (clickedComponent));

        lastMouseDownPosition = position;
        lastMouseDownTime = currentMouseDownTime;

#if YUP_WINDOWS
        SetCapture (reinterpret_cast<HWND> (getNativeHandle()));
#endif
    }

    rememberPointerPosition (position);
}

void SDLComponentNative::handleMouseUp (const Point<float>& position, MouseEvent::Buttons button, KeyModifiers modifiers, TouchFinger* touchFinger, bool wasCanceled)
{
    updateKeyModifiers (modifiers);

    if (isMouseEventFiltered (DesktopInputFilter::InputEventType::mouseUp, position, button))
        return;

    if (touchFinger != nullptr)
    {
        const auto fingerId = touchFinger->fingerId;
        const auto touchIndex = touchFinger->index;
        touchFinger->position = position;
        touchFinger->buttons = static_cast<MouseEvent::Buttons> (touchFinger->buttons & ~button);

        auto event = MouseEvent()
                         .withButtons (touchFinger->buttons)
                         .withModifiers (currentKeyModifiers)
                         .withPosition (position)
                         .withTouchIndex (touchIndex)
                         .withPressure (touchFinger->pressure);

        if (touchFinger->lastDownPosition)
            event = event.withLastMouseDownPosition (*touchFinger->lastDownPosition);

        if (touchFinger->lastDownTime)
            event = event.withLastMouseDownTime (*touchFinger->lastDownTime);

        // A system cancel must end a drag this finger is carrying with no drop at all.
        if (wasCanceled)
        {
            if (auto* manager = DragAndDropManager::getInstanceWithoutCreating();
                manager != nullptr && manager->isDragging() && manager->getCurrentDragTouchIndex() == touchIndex)
            {
                manager->cancelDrag();
            }
        }

        if (auto* clickedComponent = touchFinger->clickedComponent.get())
        {
            const auto currentMouseDownTime = yup::Time::getCurrentTime();
            const auto downPosition = touchFinger->lastDownPosition;
            const WeakReference<Component> clickedComponentReference (clickedComponent);
            auto clickedComponentBailOut = Component::BailOutChecker (clickedComponent);

            event = event.withSourceComponent (clickedComponent);

            const auto clickState = getTouchClickState (touchIndex);
            if (! wasCanceled
                && clickState.lastUpTime
                && *clickState.lastUpTime > yup::Time()
                && clickState.lastComponent.get() == clickedComponent
                && isNearLastClick (downPosition, clickState.lastPosition)
                && currentMouseDownTime - *clickState.lastUpTime < doubleClickTime)
            {
                clickedComponent->internalMouseDoubleClick (event.withRelativePositionTo (clickedComponent));
            }

            if (! clickedComponentBailOut.shouldBailOut())
                clickedComponent->internalMouseUp (event.withRelativePositionTo (clickedComponent));

            // The user callbacks above may have reentered the event loop and reallocated
            // the click-state array, so reacquire the state before touching it.
            if (! wasCanceled)
            {
                auto& currentClickState = getTouchClickState (touchIndex);
                currentClickState.lastUpTime = currentMouseDownTime;
                currentClickState.lastPosition = downPosition;
                currentClickState.lastComponent = clickedComponentReference;
            }
        }

        // A lifted or canceled finger is over nothing, so it exits without entering anything else
        if (touchIndex == 0)
        {
            const auto index = findTouchFingerIndex (fingerId);
            if (index >= 0)
            {
                auto& finger = activeTouches.getReference (index);
                const auto previousComponent = finger.componentUnderPointer;
                finger.componentUnderPointer = nullptr;

                if (auto* underPointer = previousComponent.get())
                    underPointer->internalMouseExit (event.withRelativePositionTo (underPointer));
            }
        }

        // Ends a drag and drop session started by this finger, wherever it was released.
        Desktop::getInstance()->handleGlobalMouseUp (MouseEvent (MouseEvent::noButtons, currentKeyModifiers, component.localToScreen (position))
                                                         .withTouchIndex (touchIndex));

        return;
    }

    currentMouseButtons = wasCanceled
                          ? MouseEvent::noButtons
                          : static_cast<MouseEvent::Buttons> (toMouseButtons (SDL_GetMouseState (nullptr, nullptr)) & ~button);

    // The component pressed may end the unbounded movement of its press as it is released
    const auto wasUnbounded = unboundedMouseEnabled;
    auto pointerPosition = position;

    auto event = MouseEvent()
                     .withButtons (currentMouseButtons)
                     .withModifiers (currentKeyModifiers)
                     .withPosition (position);

    if (lastMouseDownPosition)
        event = event.withLastMouseDownPosition (*lastMouseDownPosition);

    if (lastMouseDownTime)
        event = event.withLastMouseDownTime (*lastMouseDownTime);

    auto nativeBailOut = Component::BailOutChecker (&component);

    if (auto* clickedComponent = lastComponentClicked.get())
    {
        const auto currentMouseDownTime = yup::Time::getCurrentTime();
        const auto downPosition = lastMouseDownPosition;
        const WeakReference<Component> clickedComponentReference (clickedComponent);
        auto clickedComponentBailOut = Component::BailOutChecker (clickedComponent);

        event = event.withSourceComponent (clickedComponent);

        if (! wasCanceled
            && lastMouseUpTime
            && *lastMouseUpTime > yup::Time()
            && lastClickComponent.get() == clickedComponent
            && isNearLastClick (downPosition, lastClickPosition)
            && currentMouseDownTime - *lastMouseUpTime < doubleClickTime)
        {
            clickedComponent->internalMouseDoubleClick (event.withRelativePositionTo (clickedComponent));
        }

        if (! clickedComponentBailOut.shouldBailOut())
            clickedComponent->internalMouseUp (event.withRelativePositionTo (clickedComponent));

        if (! wasCanceled)
        {
            lastMouseUpTime = currentMouseDownTime;
            lastClickPosition = downPosition;
            lastClickComponent = clickedComponentReference;
        }
    }

    if (nativeBailOut.shouldBailOut())
        return;

    if (currentMouseButtons == MouseEvent::noButtons)
    {
#if YUP_WINDOWS
        ReleaseCapture();
#endif

        // The cursor shows again where it was put back, which is where the pointer now is
        if (wasUnbounded)
        {
            enableUnboundedMouseMovement (false, {});

            pointerPosition = lastMouseMovePosition;
            event = event.withPosition (pointerPosition);
        }

        updateComponentUnderMouse (event);

        lastComponentClicked = nullptr;
    }

    rememberPointerPosition (pointerPosition);

    if (! wasCanceled && ! wasUnbounded && ! event.isTouch() && ! hasNativeKeyboardFocus() && isMouseOutsideWindow (window))
        handleFocusChanged (false);
}

void SDLComponentNative::cancelCurrentMouseGesture()
{
    if (lastComponentClicked == nullptr)
        return;

    handleMouseUp (lastMouseMovePosition, currentMouseButtons, currentKeyModifiers, nullptr, true);
}

void SDLComponentNative::enableUnboundedMouseMovement (bool shouldBeEnabled, std::optional<Point<float>> cursorPosition)
{
#if YUP_MOBILE
    ignoreUnused (shouldBeEnabled, cursorPosition);
#else
    // Only the press of a mouse moves freely: a finger is where it touches
    shouldBeEnabled = shouldBeEnabled && window != nullptr && lastComponentClicked != nullptr;

    if (unboundedMouseEnabled == shouldBeEnabled)
        return;

    unboundedMouseEnabled = shouldBeEnabled;

    if (shouldBeEnabled)
        unboundedMouseAnchor = getCursorPosition();

#if YUP_EMSCRIPTEN
    ignoreUnused (cursorPosition);

    // The browser hides the cursor of a locked pointer and has SDL report its movement with no limit, then shows
    // the cursor again where it was locked. The request has to be made while the press is handled.
    // clang-format off
    EM_ASM ({
        var canvas = document.querySelector (UTF8ToString ($0));
        if (! canvas)
            return;

        if ($1)
        {
            if (canvas.requestPointerLock)
            {
                var request = canvas.requestPointerLock();
                if (request && request.catch)
                    request.catch (function() {});
            }
        }
        else if (document.pointerLockElement === canvas)
        {
            document.exitPointerLock();
        }
    }, SDL_GetStringProperty (SDL_GetWindowProperties (window), SDL_PROP_WINDOW_EMSCRIPTEN_CANVAS_ID_STRING, canvasId.toRawUTF8()), shouldBeEnabled ? 1 : 0);
    // clang-format on

    if (! shouldBeEnabled)
        rememberPointerPosition (unboundedMouseAnchor);
#else
    if (shouldBeEnabled)
    {
        setUnboundedMouseCursorHidden (true);
        return;
    }

    const auto position = cursorPosition.has_value()
                            ? Point<float> (jlimit (0.0f, component.getWidth(), cursorPosition->getX()),
                                            jlimit (0.0f, component.getHeight(), cursorPosition->getY()))
                            : unboundedMouseAnchor;

    if (window != nullptr)
    {
        const auto globalPosition = getWindowContentPosition (window) + position * windowUnitsPerPoint;
        SDL_WarpMouseGlobal (globalPosition.getX(), globalPosition.getY());
    }

    unboundedMouseOffset = {};
    rememberPointerPosition (position);

    setUnboundedMouseCursorHidden (false);
#endif
#endif
}

void SDLComponentNative::setUnboundedMouseCursorHidden (bool shouldBeHidden)
{
    // Where the platform has no cursor to hide, the one of SDL is
    const auto hiddenByPlatform = setMouseCursorHidden (window, shouldBeHidden);

    if (auto* desktop = Desktop::getInstanceWithoutCreating())
        desktop->setMouseCursorHidden (shouldBeHidden && ! hiddenByPlatform);
}

bool SDLComponentNative::isUnboundedMouseMovementEnabled() const
{
    return unboundedMouseEnabled;
}

void SDLComponentNative::wrapUnboundedMouseCursor()
{
#if ! (YUP_MOBILE || YUP_EMSCRIPTEN)
    if (! unboundedMouseEnabled || window == nullptr)
        return;

    float x = 0.0f, y = 0.0f;
    SDL_GetGlobalMouseState (&x, &y);

    // The cursor goes back to where it was hidden as soon as it moves, so it stays in the window. Whole units are
    // where every platform puts it exactly: what it is found to have moved by is then what the mouse did
    const auto anchor = getWindowContentPosition (window) + unboundedMouseAnchor * windowUnitsPerPoint;
    const Point<float> home (std::round (anchor.getX()), std::round (anchor.getY()));
    const auto movement = Point<float> (x, y) - home;

    if (std::abs (movement.getX()) < 1.0f && std::abs (movement.getY()) < 1.0f)
        return;

    // A cursor that can't be put back is where it was found: its movement is not to be counted twice
    if (SDL_WarpMouseGlobal (home.getX(), home.getY()))
        unboundedMouseOffset += movement / windowUnitsPerPoint;
#endif
}

//==============================================================================

void SDLComponentNative::handleTouchDown (SDL_FingerID fingerId, const Point<float>& position, float pressure)
{
    if (findTouchFingerIndex (fingerId) >= 0)
        return;

    TouchFinger finger;
    finger.fingerId = fingerId;
    finger.index = getFreeTouchIndex();
    finger.position = position;
    finger.pressure = pressure;
    finger.buttons = MouseEvent::leftButton;

    activeTouches.add (finger);
    handleMouseDown (position, MouseEvent::leftButton, toKeyModifiers (SDL_GetModState()), &activeTouches.getReference (activeTouches.size() - 1));

    gestureRecognizer.touchDown (static_cast<int64> (fingerId), position, Time::getMillisecondCounterHiRes());
    scheduleLongPressCheck();
}

void SDLComponentNative::handleTouchMove (SDL_FingerID fingerId, const Point<float>& position, float pressure)
{
    const auto index = findTouchFingerIndex (fingerId);
    if (index < 0)
        return;

    auto& finger = activeTouches.getReference (index);
    finger.position = position;
    finger.pressure = pressure;

    gestureRecognizer.touchMove (static_cast<int64> (fingerId), position, Time::getMillisecondCounterHiRes());

    // A gesture recognized above may have taken this finger over, or a callback removed it
    const auto currentIndex = findTouchFingerIndex (fingerId);
    if (currentIndex < 0 || activeTouches.getReference (currentIndex).ownedByGesture)
        return;

    handleMouseMoveOrDrag (position, &activeTouches.getReference (currentIndex));
}

void SDLComponentNative::handleTouchUp (SDL_FingerID fingerId, const Point<float>& position, float pressure, bool wasCanceled)
{
    const auto index = findTouchFingerIndex (fingerId);
    if (index < 0)
        return;

    auto& finger = activeTouches.getReference (index);
    finger.position = position;
    finger.pressure = pressure;

    if (! finger.ownedByGesture)
        handleMouseUp (position, MouseEvent::leftButton, currentKeyModifiers, &finger, wasCanceled);

    if (wasCanceled)
        gestureRecognizer.touchCancel (static_cast<int64> (fingerId));
    else
        gestureRecognizer.touchUp (static_cast<int64> (fingerId), position, Time::getMillisecondCounterHiRes());

    // The user callbacks above may have reentered the event loop and reallocated
    // activeTouches, so re-resolve the finger by id before removing it.
    const auto finalIndex = findTouchFingerIndex (fingerId);
    if (finalIndex >= 0)
        activeTouches.remove (finalIndex);
}

//==============================================================================

void SDLComponentNative::handleGesture (const GestureEvent& event)
{
    const auto type = event.getType();
    const auto phase = event.getPhase();
    const auto slot = static_cast<std::size_t> (findHighestSetBit (static_cast<uint32> (type)));
    if (type == GestureType::none || slot >= gestureTargets.size())
        return;

    const auto isDiscrete = type == GestureType::tap || type == GestureType::swipe;
    if (phase == GestureEvent::Phase::began || isDiscrete)
        gestureTargets[slot] = component.findGestureTargetAt (event.getPosition(), type);

    const auto target = gestureTargets[slot];
    if (phase == GestureEvent::Phase::ended || phase == GestureEvent::Phase::canceled)
        gestureTargets[slot] = nullptr;

    if (target.get() == nullptr)
        return;

    const auto isMultiFinger = type == GestureType::pinch || type == GestureType::rotate || type == GestureType::pan;
    if (phase == GestureEvent::Phase::began && isMultiFinger && event.getTouchCount() >= 2)
        cancelFingersForGesture (*target.get());

    if (auto* targetComponent = target.get())
        targetComponent->internalGesture (event.withModifiers (currentKeyModifiers).withRelativePositionTo (targetComponent));
}

void SDLComponentNative::cancelFingersForGesture (Component& target)
{
    Array<SDL_FingerID> fingerIds;

    for (const auto& finger : activeTouches)
    {
        if (finger.ownedByGesture)
            continue;

        for (auto* clicked = finger.clickedComponent.get(); clicked != nullptr; clicked = clicked->getParentComponent())
        {
            if (clicked == &target)
            {
                fingerIds.add (finger.fingerId);
                break;
            }
        }
    }

    // Canceling calls back into user code, so every finger is re-resolved by id
    for (const auto fingerId : fingerIds)
    {
        const auto index = findTouchFingerIndex (fingerId);
        if (index < 0)
            continue;

        auto& finger = activeTouches.getReference (index);
        finger.ownedByGesture = true;
        handleMouseUp (finger.position, MouseEvent::leftButton, currentKeyModifiers, &finger, true);
    }
}

void SDLComponentNative::handleTrackpadPinch (SDL_EventType type, float scaleDelta)
{
    // Touch screens on iOS and Android report their pinches as SDL pinches too, which the
    // gesture recognizer already covers from the fingers
    if (type == SDL_EVENT_PINCH_BEGIN)
    {
        if (! activeTouches.isEmpty())
            return;

        trackpadPinchActive = true;
        trackpadPinchScale = 1.0f;
    }
    else if (! trackpadPinchActive)
    {
        return;
    }

    auto phase = GestureEvent::Phase::began;
    auto delta = 1.0f;

    if (type == SDL_EVENT_PINCH_UPDATE)
    {
        phase = GestureEvent::Phase::changed;
        delta = scaleDelta > 0.0f ? scaleDelta : 1.0f;
        trackpadPinchScale *= delta;
    }
    else if (type == SDL_EVENT_PINCH_END)
    {
        phase = GestureEvent::Phase::ended;
        trackpadPinchActive = false;
    }

    handleGesture (GestureEvent (GestureType::pinch, phase)
                       .withPosition (getCursorPosition())
                       .withTrackpad (true)
                       .withScale (trackpadPinchScale, delta));
}

void SDLComponentNative::scheduleLongPressCheck()
{
    if (gestureRecognizer.getNumTouches() != 1)
        return;

    const auto delayMs = roundToInt (gestureRecognizer.getOptions().longPressDelay) + 1;

    Timer::callAfterDelay (delayMs, [weakSelf = WeakReference<SDLComponentNative> (this)]
    {
        if (auto* self = weakSelf.get())
            self->gestureRecognizer.advanceTo (Time::getMillisecondCounterHiRes());
    });
}

//==============================================================================

Point<float> SDLComponentNative::getTouchPosition (const SDL_TouchFingerEvent& event) const
{
    const auto size = getSize().to<float>();

    return { event.x * size.getWidth(), event.y * size.getHeight() };
}

//==============================================================================

int SDLComponentNative::findTouchFingerIndex (SDL_FingerID fingerId) const
{
    for (int i = 0; i < activeTouches.size(); ++i)
    {
        if (activeTouches[i].fingerId == fingerId)
            return i;
    }

    return -1;
}

int SDLComponentNative::getFreeTouchIndex() const
{
    for (int index = 0; index <= activeTouches.size(); ++index)
    {
        bool used = false;

        for (int i = 0; i < activeTouches.size(); ++i)
        {
            if (activeTouches[i].index == index)
            {
                used = true;
                break;
            }
        }

        if (! used)
            return index;
    }

    jassertfalse;
    return 0;
}

SDLComponentNative::TouchClickState& SDLComponentNative::getTouchClickState (int touchIndex)
{
    while (touchClickStates.size() <= touchIndex)
        touchClickStates.add ({});

    return touchClickStates.getReference (touchIndex);
}

bool SDLComponentNative::isNearLastClick (const std::optional<Point<float>>& downPosition, const std::optional<Point<float>>& lastClickPosition)
{
    constexpr float maxDistance = 8.0f;

    if (! downPosition || ! lastClickPosition)
        return false;

    const auto delta = *downPosition - *lastClickPosition;
    return std::abs (delta.getX()) <= maxDistance && std::abs (delta.getY()) <= maxDistance;
}

//==============================================================================

void SDLComponentNative::handleMouseWheel (const Point<float>& position, const MouseWheelData& wheelData)
{
    auto event = MouseEvent()
                     .withButtons (currentMouseButtons)
                     .withModifiers (currentKeyModifiers)
                     .withPosition (position);

    if (Desktop::hasInputFilters() && Desktop::getInstance()->filterMouseWheel (component, event, wheelData))
        return;

    if (lastMouseDownPosition)
        event = event.withLastMouseDownPosition (*lastMouseDownPosition);

    if (lastMouseDownTime)
        event = event.withLastMouseDownTime (*lastMouseDownTime);

    updateComponentUnderMouse (event);

    if (auto* target = getPointerTarget())
        target->internalMouseWheel (event.withRelativePositionTo (target), wheelData);
}

//==============================================================================

void SDLComponentNative::handleMouseEnter (const Point<float>& position)
{
    if (currentMouseButtons != MouseEvent::noButtons)
        return;

    if (isMouseEventFiltered (DesktopInputFilter::InputEventType::mouseEnter, position, currentMouseButtons))
        return;

    auto event = MouseEvent()
                     .withButtons (currentMouseButtons)
                     .withModifiers (currentKeyModifiers)
                     .withPosition (position);

    updateComponentUnderMouse (event);
}

void SDLComponentNative::handleMouseLeave (const Point<float>& position)
{
    if (currentMouseButtons != MouseEvent::noButtons)
        return;

    if (isMouseEventFiltered (DesktopInputFilter::InputEventType::mouseExit, position, currentMouseButtons))
        return;

    auto event = MouseEvent()
                     .withButtons (currentMouseButtons)
                     .withModifiers (currentKeyModifiers)
                     .withPosition (position);

    // A covering window can take focus while the pointer is still inside our bounds.
    if (auto* previous = lastComponentUnderMouse.get())
    {
        lastComponentUnderMouse = nullptr;
        previous->internalMouseExit (event.withSourceComponent (previous).withRelativePositionTo (previous), false);
    }
}

//==============================================================================

void SDLComponentNative::handleKeyEvent (const KeyPress& keys, const Point<float>& position, bool isDown)
{
    const WeakReference<Component> root (&component);
    const auto attached = [&] { return root != nullptr && root->getNativeComponent() == this; };
    const auto revision = focusRevision;
    updateKeyModifiers (keys.getModifiers());

    if (! attached())
        return;

    if (Desktop::hasInputFilters())
    {
        auto* desktop = Desktop::getInstance();
        const bool filtered = isDown ? desktop->filterKeyDown (component, keys, position)
                                     : desktop->filterKeyUp (component, keys, position);
        if (filtered || ! attached())
            return;
    }

    // SDL repeats a held key without a state change.
    if ((keyState[keys.getKey()] != 0) != isDown)
    {
        keyState.set (keys.getKey(), isDown ? 1 : 0);
        getKeyboardEventTarget()->internalKeyStateChanged (keys, isDown);
        if (! attached())
            return;
    }

    if (! isDown)
    {
        getKeyboardEventTarget()->internalKeyUp (keys, position);
        return;
    }

    // A drag takes the gesture away from the focused component, so it also takes Escape: otherwise
    // the key would go to a component that has nothing to do with the drag.
    if (keys.getKey() == KeyPress::escapeKey)
    {
        if (auto* manager = DragAndDropManager::getInstanceWithoutCreating())
        {
            if (manager->isDragging())
            {
                manager->cancelDrag();
                return;
            }
        }
    }

    if (getKeyboardEventTarget()->internalKeyDown (keys, position) || ! attached() || revision != focusRevision)
        return;

    const auto modifiers = keys.getModifiers();
    if (modifiers.isControlDown() || modifiers.isCommandDown() || modifiers.isAltDown() || modifiers.isSuperDown())
        return;

    if (keys.getKey() == KeyPress::tabKey)
        component.moveKeyboardFocus (modifiers.isShiftDown() ? FocusMove::previous : FocusMove::next);
    else if (! modifiers.isShiftDown())
    {
        switch (keys.getKey())
        {
            case KeyPress::leftKey:  component.moveKeyboardFocus (FocusMove::left); break;
            case KeyPress::rightKey: component.moveKeyboardFocus (FocusMove::right); break;
            case KeyPress::upKey:    component.moveKeyboardFocus (FocusMove::up); break;
            case KeyPress::downKey:  component.moveKeyboardFocus (FocusMove::down); break;
        }
    }
}

Component* SDLComponentNative::getKeyboardEventTarget()
{
    if (auto* target = getFocusedComponent(); acceptsFocus (target))
        return target;

    return &getFocusBoundary();
}

void SDLComponentNative::updateKeyModifiers (KeyModifiers modifiers)
{
    if (currentKeyModifiers == modifiers)
        return;

    currentKeyModifiers = modifiers;

    getKeyboardEventTarget()->internalModifierKeysChanged (modifiers);
}

void SDLComponentNative::handleTextInput (const String& textInput)
{
    if (currentTextInputComponent == nullptr || currentTextInputComponent.get() != getFocusedComponent() || ! acceptsFocus (currentTextInputComponent.get()))
        return;

    currentTextInputComponent->internalTextInput (textInput);
}

void SDLComponentNative::handleItemsDropped (const Point<float>& position, const DragAndDropData& data)
{
    // Both in-app and OS-originated drags go through the manager, so there is one target-resolution
    // path: it finds the component under the cursor, offers the drop to it and to its ancestors, and
    // knows whether a session of ours is already in flight.
    DragAndDropManager::getInstance()->handleExternalDrop (component, position, data);
}

void SDLComponentNative::handleItemsDragPosition (const Point<float>& position, const DragAndDropData& data)
{
    DragAndDropManager::getInstance()->handleExternalDragPosition (component, position, data);
}

//==============================================================================

bool SDLComponentNative::hasNativeKeyboardFocus() const
{
    return window != nullptr && (SDL_GetWindowFlags (window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

bool SDLComponentNative::isMouseEventFiltered (DesktopInputFilter::InputEventType type, const Point<float>& position, MouseEvent::Buttons buttons)
{
    if (! Desktop::hasInputFilters())
        return false;

    const auto event = MouseEvent()
                           .withButtons (buttons)
                           .withModifiers (currentKeyModifiers)
                           .withPosition (position);

    return Desktop::getInstance()->filterMouseEvent (type, component, event);
}

//==============================================================================

void SDLComponentNative::handleMinimized()
{
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleMinimized");
    PopupMenu::dismissAllPopups();

    stopRendering();
}

void SDLComponentNative::handleMaximized()
{
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleMaximized");

    repaint();
}

void SDLComponentNative::handleRestored()
{
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleRestored");

    repaint();
}

void SDLComponentNative::handleExposed()
{
    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleExposed");

    repaint();
}

void SDLComponentNative::handleMoved (int xpos, int ypos)
{
    YUP_PROFILE_INTERNAL_TRACE();

    if (internalBoundsChange)
    {
        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleMoved ignored during internal bounds change: " << xpos << " " << ypos);
        return;
    }

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleMoved " << screenBounds.getX() << " " << screenBounds.getY() << " -> " << xpos << " " << ypos << ", parent=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (parentWindow))));

    if (context == nullptr)
        return;

    if (parentAttachment != nullptr)
    {
        parentAttachment->glue();

#if ! YUP_MAC
        xpos = 0;
        ypos = 0;
#endif
    }

    updateFrameMargins();
    screenBounds = screenBounds.withPosition (xpos, ypos);
    component.internalMoved (xpos, ypos);
}

void SDLComponentNative::handleResized (int width, int height)
{
    YUP_PROFILE_INTERNAL_TRACE();

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleResized " << screenBounds.getWidth() << "x" << screenBounds.getHeight() << " -> " << width << "x" << height << ", parent=" << String::toHexString (static_cast<int64> (reinterpret_cast<pointer_sized_uint> (parentWindow))));

    if (context == nullptr)
        return;

    updateFrameMargins();
    screenBounds = screenBounds.withSize (width, height);
    component.internalResized (width, height);

    if (parentAttachment != nullptr)
        parentAttachment->glue();

    if (dynamic_cast<PopupMenu*> (&component) == nullptr)
        PopupMenu::dismissAllPopups();

    repaint();
}

void SDLComponentNative::handleContentScaleChanged()
{
    if (internalBoundsChange)
        return;

    YUP_PROFILE_INTERNAL_TRACE();

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleContentScaleChanged dpiScale=" << getScaleDpi());

    if (parentWindow == nullptr)
    {
        // Refresh the cached units-per-point on this dpi/scale/screen-change event
        const auto scale = getWindowUnitsPerPoint (window);

        if (scale != windowUnitsPerPoint)
        {
            windowUnitsPerPoint = scale;

            MessageManager::callAsync ([self = Ptr (this)]
            {
                if (self->window == nullptr)
                    return;

                auto preventBoundsChange = ScopedValueSetter<bool> (self->internalBoundsChange, true);
                self->setSize (self->screenBounds.getSize());
            });
        }
    }

    component.internalContentScaleChanged (getScaleDpi());

    const auto currentSize = getSize();
    handleResized (currentSize.getWidth(), currentSize.getHeight());
}

void SDLComponentNative::handleDisplayChanged()
{
    YUP_PROFILE_INTERNAL_TRACE();

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleDisplayChanged");

    component.internalDisplayChanged();
}

void SDLComponentNative::handleSafeAreaChanged()
{
    YUP_PROFILE_INTERNAL_TRACE();

    const auto safeArea = getSafeAreaBounds();
    const auto size = getSize();
    const auto insets = Rectangle<int> (safeArea.getX(),
                                        safeArea.getY(),
                                        size.getWidth() - safeArea.getRight(),
                                        size.getHeight() - safeArea.getBottom());

    if (insets != lastSafeAreaInsets)
    {
        lastSafeAreaInsets = insets;

        YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleSafeAreaChanged " << safeArea.toString());

        component.internalSafeAreaChanged();
    }

    // This arrives after SDL refreshed the pixel size, the last chance to lay out and draw at the final size
    component.sendResized();

    repaint();
}

void SDLComponentNative::handleFocusChanged (bool gotFocus)
{
    YUP_PROFILE_INTERNAL_TRACE();

    const WeakReference<Component> root (&component);
    const auto revision = ++focusRevision;
    const auto attached = [&] { return root != nullptr && root->getNativeComponent() == this; };

    YUP_MODULE_DBG (GUI_WINDOWING, "SDL: handleFocusChanged " << String (gotFocus ? "true" : "false") << ", rendering=" << String (isRendering() ? "true" : "false"));

    if (! updateOnlyWhenFocused)
        updateEffectiveFrameRate (gotFocus);

    if (gotFocus)
    {
        if (! isRendering())
            startRendering();

        if (! component.isFocused())
            component.internalFocusChanged (true);

        if (! attached() || revision != focusRevision)
            return;

        if (! acceptsFocus (lastComponentFocused.get()))
            lastComponentFocused = nullptr;

        if (lastComponentFocused != nullptr && ! lastComponentFocused->isFocused())
            setFocusedComponent (lastComponentFocused.get(), FocusChangeType::nativeActivation);
        else
            reportFocus (lastComponentFocused.get(), FocusChangeType::nativeActivation);
    }
    else
    {
        if (lastComponentFocused != nullptr && lastComponentFocused.get() != std::addressof (component))
        {
            const auto previous = lastComponentFocused;
            if (previous->isFocused())
                previous->internalFocusChanged (false);

            if (! attached())
                return;

            if (previous != nullptr && revision == focusRevision)
            {
                previous->repaint();
                previous->internalFocusOfComponentChanged (FocusChangeType::nativeActivation);
            }
        }
        else if (currentTextInputComponent != nullptr)
        {
            currentTextInputComponent = nullptr;
            SDL_StopTextInput (window);
        }

        if (! attached())
            return;
        if (component.isFocused())
            component.internalFocusChanged (false);
        if (! attached())
            return;
        if (revision == focusRevision)
            reportFocus (nullptr, FocusChangeType::nativeActivation);
        if (! attached())
            return;

        enableUnboundedMouseMovement (false, {});

        lastComponentClicked = nullptr;
        lastMouseDownPosition.reset();
        lastMouseDownTime.reset();

        // A key released while another window has the focus never reaches us, so keeping the
        // old state would swallow the next press of that key.
        keyState.clear();

        if (updateOnlyWhenFocused)
        {
            if (isRendering())
                stopRendering();
        }

        triggerPopupDismissalCheck();
    }
}

void SDLComponentNative::handleUserTriedToCloseWindow()
{
    YUP_PROFILE_INTERNAL_TRACE();

    component.internalUserTriedToCloseWindow();
}

//==============================================================================

void SDLComponentNative::updateComponentUnderMouse (const MouseEvent& event)
{
    lastComponentUnderMouse = updateComponentUnderMouse (event, lastComponentUnderMouse);
}

WeakReference<Component> SDLComponentNative::updateComponentUnderMouse (const MouseEvent& event, const WeakReference<Component>& previousComponent)
{
    Component* child = component.findComponentAtForMouseEvent (event.getPosition());

    if (child != nullptr)
    {
        if (previousComponent == nullptr)
        {
            child->internalMouseEnter (event.withRelativePositionTo (child));
        }
        else if (previousComponent != child)
        {
            previousComponent->internalMouseExit (event.withRelativePositionTo (previousComponent));
            child->internalMouseEnter (event.withRelativePositionTo (child));
        }
    }
    else
    {
        if (previousComponent != nullptr)
            previousComponent->internalMouseExit (event.withRelativePositionTo (previousComponent));
    }

    return child;
}

//==============================================================================

void SDLComponentNative::handleWindowEvent (const SDL_WindowEvent& windowEvent)
{
    YUP_PROFILE_INTERNAL_TRACE();

    switch (windowEvent.type)
    {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_CLOSE_REQUESTED");
            processEvent ([this] { component.internalUserTriedToCloseWindow(); });
            break;

        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_DISPLAY_CHANGED");
            processEvent ([this]
            {
                handleContentScaleChanged();
                updateDesiredFrameRate();
            });
            break;

        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED");
            processEvent ([this] { handleContentScaleChanged(); });
            break;

        case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_SAFE_AREA_CHANGED");
            processEvent ([this] { handleSafeAreaChanged(); });
            break;

        case SDL_EVENT_WINDOW_RESIZED:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_RESIZED " << windowEvent.data1 << " " << windowEvent.data2);
            const auto width = roundToInt (windowEvent.data1 / windowUnitsPerPoint);
            const auto height = roundToInt (windowEvent.data2 / windowUnitsPerPoint);
            processEvent ([this, width, height] { handleResized (width, height); });
            break;
        }

        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED " << windowEvent.data1 << " " << windowEvent.data2);
            setWindowPixelSize (static_cast<int> (windowEvent.data1), static_cast<int> (windowEvent.data2));
            processEvent ([this] { handleContentScaleChanged(); });
            break;

        case SDL_EVENT_WINDOW_MOVED:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_MOVED " << windowEvent.data1 << " " << windowEvent.data2);
            windowUnitsPerPoint = getWindowUnitsPerPoint (window);
            const auto scale = windowUnitsPerPoint;
            const auto x = roundToInt (windowEvent.data1 / scale);
            const auto y = roundToInt (windowEvent.data2 / scale);
            processEvent ([this, x, y] { handleMoved (x, y); });
            break;
        }

        case SDL_EVENT_WINDOW_MOUSE_ENTER:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_MOUSE_ENTER");
            processEvent ([this] { handleMouseEnter (getCursorPosition()); });
            break;

        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_MOUSE_LEAVE");
            processEvent ([this] { handleMouseLeave (getCursorPosition()); });
            break;

        case SDL_EVENT_WINDOW_SHOWN:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_SHOWN");
            processEvent ([this]
            {
                if (firstDisplay)
                {
                    firstDisplay = false;

                    const auto size = getSize();
                    handleResized (size.getWidth(), size.getHeight());
                }
            });
            break;

        case SDL_EVENT_WINDOW_HIDDEN:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_HIDDEN");
            break;

        case SDL_EVENT_WINDOW_MINIMIZED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_MINIMIZED");
            processEvent ([this] { handleMinimized(); });
            break;

        case SDL_EVENT_WINDOW_MAXIMIZED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_MAXIMIZED");
            processEvent ([this] { handleMaximized(); });
            break;

        case SDL_EVENT_WINDOW_RESTORED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_RESTORED");
            processEvent ([this] { handleRestored(); });
            break;

        case SDL_EVENT_WINDOW_EXPOSED:
            // YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_EXPOSED");
            processEvent ([this] { repaint(); });
            break;

        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_FOCUS_GAINED");
            processEvent ([this] { handleFocusChanged (true); });
            break;

        case SDL_EVENT_WINDOW_FOCUS_LOST:
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WINDOW_FOCUS_LOST");
            processEvent ([this] { handleFocusChanged (false); });
            break;

        default:
            break;
    }
}

//==============================================================================

void SDLComponentNative::handleEvent (SDL_Event* event)
{
    YUP_PROFILE_INTERNAL_TRACE();

    if (event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST)
    {
        if (event->window.windowID == SDL_GetWindowID (window))
            handleWindowEvent (event->window);

        return;
    }

    switch (event->type)
    {
        case SDL_EVENT_RENDER_TARGETS_RESET:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_RENDER_TARGETS_RESET");
            break;
        }

        case SDL_EVENT_RENDER_DEVICE_RESET:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_RENDER_DEVICE_RESET");
            break;
        }

#if YUP_MOBILE || YUP_EMSCRIPTEN
        case SDL_EVENT_MOUSE_MOTION:
        {
            auto cursorPosition = Point<float> { static_cast<float> (event->motion.x), static_cast<float> (event->motion.y) }
                                / windowUnitsPerPoint;

            if (event->motion.windowID == SDL_GetWindowID (window))
                processEvent ([this, cursorPosition] { handleMouseMoveOrDrag (cursorPosition); });

            break;
        }
#endif

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_MOUSE_BUTTON_DOWN " << event->button.x << " " << event->button.y);

#if YUP_MOBILE || YUP_EMSCRIPTEN
            auto cursorPosition = Point<float> { static_cast<float> (event->button.x), static_cast<float> (event->button.y) }
                                / windowUnitsPerPoint;
#else
            auto cursorPosition = getCursorPosition();
#endif
            auto mouseButton = toMouseButton (event->button.button);
            auto keyModifiers = toKeyModifiers (SDL_GetModState());

            if (event->button.windowID == SDL_GetWindowID (window))
                processEvent ([this, cursorPosition, mouseButton, keyModifiers] { handleMouseDown (cursorPosition, mouseButton, keyModifiers); });

            break;
        }

        case SDL_EVENT_MOUSE_BUTTON_UP:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_MOUSE_BUTTON_UP " << event->button.x << " " << event->button.y);

#if YUP_MOBILE || YUP_EMSCRIPTEN
            auto cursorPosition = Point<float> { static_cast<float> (event->button.x), static_cast<float> (event->button.y) }
                                / windowUnitsPerPoint;
#else
            auto cursorPosition = getCursorPosition();
#endif
            auto mouseButton = toMouseButton (event->button.button);
            auto keyModifiers = toKeyModifiers (SDL_GetModState());

            processEvent ([this, windowID = event->button.windowID, cursorPosition, mouseButton, keyModifiers]
            {
                if (windowID == SDL_GetWindowID (window) || lastComponentClicked != nullptr)
                    handleMouseUp (cursorPosition, mouseButton, keyModifiers);
            });

            break;
        }

        case SDL_EVENT_MOUSE_WHEEL:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_MOUSE_WHEEL " << event->wheel.x << " " << event->wheel.y);

            auto wheelDelta = toMouseWheelData (event->wheel);

            if (event->wheel.windowID == SDL_GetWindowID (window))
                processEvent ([this, wheelDelta] { handleMouseWheel (getCursorPosition(), wheelDelta); });

            break;
        }

        case SDL_EVENT_PINCH_BEGIN:
        case SDL_EVENT_PINCH_UPDATE:
        case SDL_EVENT_PINCH_END:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_PINCH " << event->pinch.scale);

            processEvent ([this, pinch = event->pinch]
            {
                if (pinch.windowID == 0 || pinch.windowID == SDL_GetWindowID (window))
                    handleTrackpadPinch (pinch.type, pinch.scale);
            });

            break;
        }

        case SDL_EVENT_FINGER_DOWN:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_FINGER_DOWN " << static_cast<int64> (event->tfinger.fingerID));

            processEvent ([this, finger = event->tfinger]
            {
                if (finger.windowID == SDL_GetWindowID (window))
                    handleTouchDown (finger.fingerID, getTouchPosition (finger), finger.pressure);
            });

            break;
        }

        case SDL_EVENT_FINGER_MOTION:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_FINGER_MOTION " << static_cast<int64> (event->tfinger.fingerID));

            processEvent ([this, finger = event->tfinger]
            {
                if (finger.windowID == SDL_GetWindowID (window) || findTouchFingerIndex (finger.fingerID) >= 0)
                    handleTouchMove (finger.fingerID, getTouchPosition (finger), finger.pressure);
            });

            break;
        }

        case SDL_EVENT_FINGER_UP:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_FINGER_UP " << static_cast<int64> (event->tfinger.fingerID));

            processEvent ([this, finger = event->tfinger]
            {
                if (finger.windowID == SDL_GetWindowID (window) || findTouchFingerIndex (finger.fingerID) >= 0)
                    handleTouchUp (finger.fingerID, getTouchPosition (finger), finger.pressure);
            });

            break;
        }

        case SDL_EVENT_FINGER_CANCELED:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_FINGER_CANCELED " << static_cast<int64> (event->tfinger.fingerID));

            processEvent ([this, finger = event->tfinger]
            {
                // Deliver the finger up so components can clean up, but never as a
                // click: a cancel must not feed double-click detection.
                if (finger.windowID == SDL_GetWindowID (window) || findTouchFingerIndex (finger.fingerID) >= 0)
                    handleTouchUp (finger.fingerID, getTouchPosition (finger), finger.pressure, true);
            });

            break;
        }

        case SDL_EVENT_KEY_DOWN:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_KEY_DOWN " << (int) (event->key.key) << " " << event->key.scancode);

            auto modifiers = toKeyModifiers (event->key.mod);
            auto keyPress = toKeyPress (event->key.key, event->key.scancode, modifiers);

            if (event->key.windowID == SDL_GetWindowID (window))
                processEvent ([this, keyPress] { handleKeyEvent (keyPress, getCursorPosition(), true); });

            break;
        }

        case SDL_EVENT_KEY_UP:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_KEY_UP " << (int) (event->key.key) << " " << event->key.scancode);

            auto modifiers = toKeyModifiers (event->key.mod);
            auto keyPress = toKeyPress (event->key.key, event->key.scancode, modifiers);

            if (event->key.windowID == SDL_GetWindowID (window))
                processEvent ([this, keyPress] { handleKeyEvent (keyPress, getCursorPosition(), false); });

            break;
        }

        case SDL_EVENT_TEXT_INPUT:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_TEXT_INPUT " << String::fromUTF8 (event->text.text));

            // auto cursorPosition = getCursorPosition();
            // auto modifiers = toKeyModifiers (getKeyModifiers());

            if (event->text.windowID == SDL_GetWindowID (window))
                processEvent ([this, text = String::fromUTF8 (event->text.text)] { handleTextInput (text); });

            break;
        }

        case SDL_EVENT_TEXT_EDITING:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_TEXT_EDITING");

            // auto cursorPosition = getCursorPosition();
            // auto modifiers = toKeyModifiers (getKeyModifiers());

            //if (event->text.windowID == SDL_GetWindowID (window))
            //    processEvent ([this, text = String::fromUTF8 (event->text.text)] { handleTextInput (text); });

            break;
        }

        case SDL_EVENT_DROP_BEGIN:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_DROP_BEGIN");

            if (event->drop.windowID == SDL_GetWindowID (window))
            {
                SDL_RaiseWindow (window);
                
                processEvent ([this]
                {
                    // The manager owns the enter/move/exit bookkeeping for both drag paths.
                    DragAndDropManager::getInstance()->handleExternalDragExit();

                    pendingDroppedFiles.clear();
                    pendingDroppedText.clear();
                    lastExternalDropPosition.reset();
                });
            }

            break;
        }

        case SDL_EVENT_DROP_FILE:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_DROP_FILE " << String::fromUTF8 (event->drop.data));

            if (event->drop.windowID == SDL_GetWindowID (window))
            {
                processEvent ([this, file = File (String::fromUTF8 (event->drop.data))]
                {
                    pendingDroppedFiles.add (file);
                });
            }

            break;
        }

        case SDL_EVENT_DROP_TEXT:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_DROP_TEXT " << String::fromUTF8 (event->drop.data));

            if (event->drop.windowID == SDL_GetWindowID (window))
            {
                processEvent ([this, text = String::fromUTF8 (event->drop.data)]
                {
                    pendingDroppedText += text;
                });
            }

            break;
        }

        case SDL_EVENT_DROP_POSITION:
        {
            if (event->drop.windowID == SDL_GetWindowID (window))
            {
                auto dropPosition = Point<float> (event->drop.x, event->drop.y) / windowUnitsPerPoint;

                // Kept for the drop itself, which has no position to offer.
                lastExternalDropPosition = dropPosition;

                processEvent ([this, dropPosition]
                {
                    auto data = DragAndDropData()
                                    .withFiles (pendingDroppedFiles)
                                    .withText (pendingDroppedText);

                    handleItemsDragPosition (dropPosition, data);
                });
            }

            break;
        }

        case SDL_EVENT_DROP_COMPLETE:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_DROP_COMPLETE");

            if (event->drop.windowID == SDL_GetWindowID (window))
            {
                // Prefer where the drag itself last reported being, over the current mouse state,
                // which can still be pointing at wherever the pointer was before the drag began.
                auto dropPosition = lastExternalDropPosition.value_or (getCursorPosition());

                processEvent ([this, dropPosition]
                {
                    auto data = DragAndDropData()
                                    .withFiles (pendingDroppedFiles)
                                    .withText (pendingDroppedText);

                    if (! data.isEmpty())
                        handleItemsDropped (dropPosition, data);

                    // The manager owns the enter/move/exit bookkeeping for both drag paths.
                    DragAndDropManager::getInstance()->handleExternalDragExit();

                    pendingDroppedFiles.clear();
                    pendingDroppedText.clear();
                    lastExternalDropPosition.reset();
                });
            }

            break;
        }

        default:
            break;
    }
}

//==============================================================================

bool SDLComponentNative::eventDispatcher (void* userdata, SDL_Event* event)
{
    switch (event->type)
    {
        case SDL_EVENT_QUIT:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_QUIT");
            return true;
        }

#if YUP_MOBILE
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_WILL_ENTER_BACKGROUND");

            auto* nativeComponent = static_cast<SDLComponentNative*> (userdata);
            nativeComponent->stopRendering();

            // The native window is about to go away, surfaces created on it must go first
            if (nativeComponent->context != nullptr)
                nativeComponent->context->detachFromWindow();

            return true;
        }

        case SDL_EVENT_DID_ENTER_FOREGROUND:
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL_EVENT_DID_ENTER_FOREGROUND");

            MessageManager::callAsync ([userdata]
            {
                if (auto component = Desktop::getInstance()->getNativeComponent (userdata))
                {
                    if (auto nativeComponent = dynamic_cast<SDLComponentNative*> (component.get()))
                    {
                        if (nativeComponent->context != nullptr)
                        {
                            nativeComponent->refreshWindowPixelSize();
                            const auto contentSize = nativeComponent->getContentSize();
                            nativeComponent->context->attachToWindow (nativeComponent->getNativeHandle(),
                                                                      contentSize.getWidth(),
                                                                      contentSize.getHeight(),
                                                                      nativeComponent->getScaleDpi());
                        }

                        nativeComponent->startRendering();
                    }
                    else
                        YUP_MODULE_DBG (GUI_WINDOWING, "Received event for unknown native component");
                }
            });

            return true;
        }
#endif

        default:
            break;
    }

    // Outlives the native component held below, which a handler may leave as its last owner
    const auto dispatching = enterEventDispatch();

    if (auto component = Desktop::getInstance()->getNativeComponent (userdata))
    {
        YUP_TRY
        {
            if (auto nativeComponent = dynamic_cast<SDLComponentNative*> (component.get()))
                nativeComponent->handleEvent (event);
            else
                YUP_MODULE_DBG (GUI_WINDOWING, "Received event for unknown native component");
        }
        YUP_CATCH_EXCEPTION
    }

    return true;
}

//==============================================================================

void SDLComponentNative::triggerPopupDismissalCheck()
{
    if (popupDismissalCheckPending)
        return;

    popupDismissalCheckPending = true;

    if (! MessageManager::callAsync ([]
    {
        dismissPopupsIfNoNativeWindowHasFocus();
    }))
    {
        popupDismissalCheckPending = false;
    }
}

void SDLComponentNative::dismissPopupsIfNoNativeWindowHasFocus()
{
    popupDismissalCheckPending = false;

    if (anyNativeWindowHasKeyboardFocus())
        return;

    PopupMenu::dismissAllPopups();
}

bool SDLComponentNative::anyNativeWindowHasKeyboardFocus()
{
    auto* desktop = Desktop::getInstanceWithoutCreating();

    if (desktop == nullptr)
        return false;

    for (const auto& [userdata, nativeComponent] : desktop->nativeComponents)
    {
        ignoreUnused (userdata);

        if (auto* sdlNativeComponent = dynamic_cast<SDLComponentNative*> (nativeComponent))
        {
            if (sdlNativeComponent->hasNativeKeyboardFocus())
                return true;
        }
    }

    return false;
}

SDLComponentNative* SDLComponentNative::getPrimaryNativeComponent()
{
    auto* desktop = Desktop::getInstanceWithoutCreating();

    if (desktop == nullptr)
        return nullptr;

    for (const auto& [userdata, nativeComponent] : desktop->nativeComponents)
    {
        ignoreUnused (userdata);

        if (auto* sdlNativeComponent = dynamic_cast<SDLComponentNative*> (nativeComponent);
            sdlNativeComponent != nullptr && ! sdlNativeComponent->isTemporaryWindow)
            return sdlNativeComponent;
    }

    return nullptr;
}

bool SDLComponentNative::anyNativeWindowContains (Point<float> screenPosition)
{
    auto* desktop = Desktop::getInstanceWithoutCreating();

    if (desktop == nullptr)
        return false;

    for (const auto& [userdata, nativeComponent] : desktop->nativeComponents)
    {
        ignoreUnused (userdata);

        auto* sdlNativeComponent = dynamic_cast<SDLComponentNative*> (nativeComponent);
        if (sdlNativeComponent == nullptr || ! sdlNativeComponent->isVisible())
            continue;

        // Global mouse coordinates are in native window units, bounds are in points
        const auto scaledPosition = screenPosition / sdlNativeComponent->windowUnitsPerPoint;
        if (sdlNativeComponent->getBounds().to<float>().contains (scaledPosition))
            return true;
    }

    return false;
}

//==============================================================================

void SDLComponentNative::updateMouseCapture (bool shouldBeActive)
{
    setMouseCaptureReference (mouseCaptureActive, shouldCaptureMouse && shouldBeActive);
}

void SDLComponentNative::setGlobalMouseCaptureActive (bool shouldBeActive)
{
    setMouseCaptureReference (globalMouseCaptureActive, shouldBeActive);
}

/** Holds or drops one reference on the shared capture count.

    The window and a drag session capture for unrelated reasons and can want it at the same time, so
    each tracks its own reference: sharing one flag would let either of them release the capture the
    other is relying on.
*/
void SDLComponentNative::setMouseCaptureReference (bool& isHeld, bool shouldBeHeld)
{
    if (shouldBeHeld == isHeld)
        return;

    if (shouldBeHeld)
    {
        isHeld = requestMouseCapture();
        return;
    }

    releaseMouseCapture();
    isHeld = false;
}

void SDLComponentNative::pollCapturedMouseState()
{
    if (mouseCaptureRequestCount <= 0 || SDL_WasInit (SDL_INIT_VIDEO) == 0)
        return;

    float x = 0.0f;
    float y = 0.0f;
    const auto currentButtons = SDL_GetGlobalMouseState (&x, &y);
    const auto hadButtonsDown = lastCapturedMouseButtonState != 0;
    const auto hasButtonsDown = currentButtons != 0;

    lastCapturedMouseButtonState = currentButtons;

    if (hadButtonsDown || ! hasButtonsDown)
        return;

    if (anyNativeWindowContains ({ x, y }))
        return;

    MessageManager::callAsync ([]
    {
        PopupMenu::dismissAllPopups();
    });
}

bool SDLComponentNative::requestMouseCapture()
{
    if (SDL_WasInit (SDL_INIT_VIDEO) == 0)
        return false;

    const bool shouldEnableCapture = mouseCaptureRequestCount == 0;

    if (shouldEnableCapture && ! SDL_CaptureMouse (true))
        return false;

    ++mouseCaptureRequestCount;
    lastCapturedMouseButtonState = SDL_GetGlobalMouseState (nullptr, nullptr);

    if (shouldEnableCapture)
        YUP_MODULE_DBG (GUI_WINDOWING, "Enabled SDL Mouse Capture");

    return true;
}

void SDLComponentNative::releaseMouseCapture()
{
    if (mouseCaptureRequestCount <= 0)
        return;

    --mouseCaptureRequestCount;

    if (mouseCaptureRequestCount == 0 && SDL_WasInit (SDL_INIT_VIDEO) != 0)
    {
        SDL_CaptureMouse (false);
        lastCapturedMouseButtonState = 0;

        YUP_MODULE_DBG (GUI_WINDOWING, "Disabled SDL Mouse Capture");
    }
}

//==============================================================================

ComponentNative::Ptr ComponentNative::createFor (Component& component,
                                                 const Options& options,
                                                 void* parent)
{
    return ComponentNative::Ptr (ReferenceCountedObjectAdopt, new SDLComponentNative (component, options, parent));
}

} // namespace yup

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

#if YUP_MAC
extern "C"
{
    struct SDL_VideoDevice;
    SDL_VideoDevice* SDL_GetVideoDevice (void);
    void Cocoa_HandleKeyEvent (SDL_VideoDevice* _this, NSEvent* event);
}
#endif

namespace yup
{

//==============================================================================

MouseEvent::Buttons toMouseButton (Uint8 sdlButton) noexcept
{
    switch (sdlButton)
    {
        case SDL_BUTTON_LEFT:
            return MouseEvent::Buttons::leftButton;

        case SDL_BUTTON_RIGHT:
            return MouseEvent::Buttons::rightButton;

        case SDL_BUTTON_MIDDLE:
            return MouseEvent::Buttons::middleButton;

        default:
            return MouseEvent::Buttons::noButtons;
    }
}

MouseEvent::Buttons toMouseButtons (Uint32 sdlButtons) noexcept
{
    int buttons = MouseEvent::Buttons::noButtons;

    if ((sdlButtons & SDL_BUTTON_MASK (SDL_BUTTON_LEFT)) != 0)
        buttons |= MouseEvent::Buttons::leftButton;

    if ((sdlButtons & SDL_BUTTON_MASK (SDL_BUTTON_RIGHT)) != 0)
        buttons |= MouseEvent::Buttons::rightButton;

    if ((sdlButtons & SDL_BUTTON_MASK (SDL_BUTTON_MIDDLE)) != 0)
        buttons |= MouseEvent::Buttons::middleButton;

    return static_cast<MouseEvent::Buttons> (buttons);
}

MouseWheelData toMouseWheelData (const SDL_MouseWheelEvent& wheel) noexcept
{
    return { wheel.x, wheel.y, wheel.direction == SDL_MOUSEWHEEL_FLIPPED };
}

//==============================================================================

KeyModifiers toKeyModifiers (Uint16 sdlMod) noexcept
{
    int32_t modifiers = 0;

    constexpr Uint16 modCtrl = SDL_KMOD_CTRL;
    constexpr Uint16 modShift = SDL_KMOD_SHIFT;
    constexpr Uint16 modAlt = SDL_KMOD_ALT;
    constexpr Uint16 modGui = SDL_KMOD_GUI;

    if (sdlMod & modCtrl)
        modifiers |= KeyModifiers::controlMask;

    if (sdlMod & modShift)
        modifiers |= KeyModifiers::shiftMask;

    if (sdlMod & modAlt)
        modifiers |= KeyModifiers::altMask;

    if (sdlMod & modGui)
        modifiers |= KeyModifiers::commandMask;

    return modifiers;
}

//==============================================================================

// clang-format off
KeyPress toKeyPress (SDL_Keycode key, SDL_Scancode scancode, KeyModifiers modifiers) noexcept
{
    const char32_t sc = static_cast<char32_t> (scancode);

    switch (key)
    {
    case SDLK_SPACE:            return { KeyPress::spaceKey, modifiers, sc };
    //case SDLK_APOSTROPHE:       return { KeyPress::apostropheKey, modifiers, sc };
    case SDLK_COMMA:            return { KeyPress::commaKey, modifiers, sc };
    case SDLK_MINUS:            return { KeyPress::minusKey, modifiers, sc };
    case SDLK_PERIOD:           return { KeyPress::periodKey, modifiers, sc };
    case SDLK_SLASH:            return { KeyPress::slashKey, modifiers, sc };
    case SDLK_0:                return { KeyPress::number0Key, modifiers, sc };
    case SDLK_1:                return { KeyPress::number1Key, modifiers, sc };
    case SDLK_2:                return { KeyPress::number2Key, modifiers, sc };
    case SDLK_3:                return { KeyPress::number3Key, modifiers, sc };
    case SDLK_4:                return { KeyPress::number4Key, modifiers, sc };
    case SDLK_5:                return { KeyPress::number5Key, modifiers, sc };
    case SDLK_6:                return { KeyPress::number6Key, modifiers, sc };
    case SDLK_7:                return { KeyPress::number7Key, modifiers, sc };
    case SDLK_8:                return { KeyPress::number8Key, modifiers, sc };
    case SDLK_9:                return { KeyPress::number9Key, modifiers, sc };
    case SDLK_SEMICOLON:        return { KeyPress::semicolonKey, modifiers, sc };
    case SDLK_EQUALS:           return { KeyPress::equalKey, modifiers, sc };
    case SDLK_A:                return { KeyPress::textAKey, modifiers, sc };
    case SDLK_B:                return { KeyPress::textBKey, modifiers, sc };
    case SDLK_C:                return { KeyPress::textCKey, modifiers, sc };
    case SDLK_D:                return { KeyPress::textDKey, modifiers, sc };
    case SDLK_E:                return { KeyPress::textEKey, modifiers, sc };
    case SDLK_F:                return { KeyPress::textFKey, modifiers, sc };
    case SDLK_G:                return { KeyPress::textGKey, modifiers, sc };
    case SDLK_H:                return { KeyPress::textHKey, modifiers, sc };
    case SDLK_I:                return { KeyPress::textIKey, modifiers, sc };
    case SDLK_J:                return { KeyPress::textJKey, modifiers, sc };
    case SDLK_K:                return { KeyPress::textKKey, modifiers, sc };
    case SDLK_L:                return { KeyPress::textLKey, modifiers, sc };
    case SDLK_M:                return { KeyPress::textMKey, modifiers, sc };
    case SDLK_N:                return { KeyPress::textNKey, modifiers, sc };
    case SDLK_O:                return { KeyPress::textOKey, modifiers, sc };
    case SDLK_P:                return { KeyPress::textPKey, modifiers, sc };
    case SDLK_Q:                return { KeyPress::textQKey, modifiers, sc };
    case SDLK_R:                return { KeyPress::textRKey, modifiers, sc };
    case SDLK_S:                return { KeyPress::textSKey, modifiers, sc };
    case SDLK_T:                return { KeyPress::textTKey, modifiers, sc };
    case SDLK_U:                return { KeyPress::textUKey, modifiers, sc };
    case SDLK_V:                return { KeyPress::textVKey, modifiers, sc };
    case SDLK_W:                return { KeyPress::textWKey, modifiers, sc };
    case SDLK_X:                return { KeyPress::textXKey, modifiers, sc };
    case SDLK_Y:                return { KeyPress::textYKey, modifiers, sc };
    case SDLK_Z:                return { KeyPress::textZKey, modifiers, sc };
    case SDLK_LEFTBRACKET:      return { KeyPress::leftBracketKey, modifiers, sc };
    case SDLK_BACKSLASH:        return { KeyPress::backslashKey, modifiers, sc };
    case SDLK_RIGHTBRACKET:     return { KeyPress::rightBracketKey, modifiers, sc };
    //case SDLK_GRAVE_ACCENT:     return { KeyPress::graveAccentKey, modifiers, sc };
    //case SDLK_WORLD_1:          return { KeyPress::world1Key, modifiers, sc };
    //case SDLK_WORLD_2:          return { KeyPress::world2Key, modifiers, sc };
    case SDLK_ESCAPE:           return { KeyPress::escapeKey, modifiers, sc };
    case SDLK_RETURN:           return { KeyPress::enterKey, modifiers, sc };
    case SDLK_TAB:              return { KeyPress::tabKey, modifiers, sc };
    case SDLK_BACKSPACE:        return { KeyPress::backspaceKey, modifiers, sc };
    case SDLK_INSERT:           return { KeyPress::insertKey, modifiers, sc };
    case SDLK_DELETE:           return { KeyPress::deleteKey, modifiers, sc };
    case SDLK_RIGHT:            return { KeyPress::rightKey, modifiers, sc };
    case SDLK_LEFT:             return { KeyPress::leftKey, modifiers, sc };
    case SDLK_DOWN:             return { KeyPress::downKey, modifiers, sc };
    case SDLK_UP:               return { KeyPress::upKey, modifiers, sc };
    case SDLK_PAGEUP:           return { KeyPress::pageUpKey, modifiers, sc };
    case SDLK_PAGEDOWN:         return { KeyPress::pageDownKey, modifiers, sc };
    case SDLK_HOME:             return { KeyPress::homeKey, modifiers, sc };
    case SDLK_END:              return { KeyPress::endKey, modifiers, sc };
    case SDLK_CAPSLOCK:         return { KeyPress::capsLockKey, modifiers, sc };
    case SDLK_SCROLLLOCK:       return { KeyPress::scrollLockKey, modifiers, sc };
    case SDLK_NUMLOCKCLEAR:     return { KeyPress::numLockKey, modifiers, sc };
    case SDLK_PRINTSCREEN:      return { KeyPress::printScreenKey, modifiers, sc };
    case SDLK_PAUSE:            return { KeyPress::pauseKey, modifiers, sc };
    case SDLK_F1:               return { KeyPress::f1Key, modifiers, sc };
    case SDLK_F2:               return { KeyPress::f2Key, modifiers, sc };
    case SDLK_F3:               return { KeyPress::f3Key, modifiers, sc };
    case SDLK_F4:               return { KeyPress::f4Key, modifiers, sc };
    case SDLK_F5:               return { KeyPress::f5Key, modifiers, sc };
    case SDLK_F6:               return { KeyPress::f6Key, modifiers, sc };
    case SDLK_F7:               return { KeyPress::f7Key, modifiers, sc };
    case SDLK_F8:               return { KeyPress::f8Key, modifiers, sc };
    case SDLK_F9:               return { KeyPress::f9Key, modifiers, sc };
    case SDLK_F10:              return { KeyPress::f10Key, modifiers, sc };
    case SDLK_F11:              return { KeyPress::f11Key, modifiers, sc };
    case SDLK_F12:              return { KeyPress::f12Key, modifiers, sc };
    case SDLK_F13:              return { KeyPress::f13Key, modifiers, sc };
    case SDLK_F14:              return { KeyPress::f14Key, modifiers, sc };
    case SDLK_F15:              return { KeyPress::f15Key, modifiers, sc };
    case SDLK_F16:              return { KeyPress::f16Key, modifiers, sc };
    case SDLK_F17:              return { KeyPress::f17Key, modifiers, sc };
    case SDLK_F18:              return { KeyPress::f18Key, modifiers, sc };
    case SDLK_F19:              return { KeyPress::f19Key, modifiers, sc };
    case SDLK_F20:              return { KeyPress::f20Key, modifiers, sc };
    case SDLK_F21:              return { KeyPress::f21Key, modifiers, sc };
    case SDLK_F22:              return { KeyPress::f22Key, modifiers, sc };
    case SDLK_F23:              return { KeyPress::f23Key, modifiers, sc };
    case SDLK_F24:              return { KeyPress::f24Key, modifiers, sc };
    //case SDLK_F25:              return { KeyPress::f25Key, modifiers, sc };
    case SDLK_KP_0:             return { KeyPress::kp0Key, modifiers, sc };
    case SDLK_KP_1:             return { KeyPress::kp1Key, modifiers, sc };
    case SDLK_KP_2:             return { KeyPress::kp2Key, modifiers, sc };
    case SDLK_KP_3:             return { KeyPress::kp3Key, modifiers, sc };
    case SDLK_KP_4:             return { KeyPress::kp4Key, modifiers, sc };
    case SDLK_KP_5:             return { KeyPress::kp5Key, modifiers, sc };
    case SDLK_KP_6:             return { KeyPress::kp6Key, modifiers, sc };
    case SDLK_KP_7:             return { KeyPress::kp7Key, modifiers, sc };
    case SDLK_KP_8:             return { KeyPress::kp8Key, modifiers, sc };
    case SDLK_KP_9:             return { KeyPress::kp9Key, modifiers, sc };
    case SDLK_KP_DECIMAL:       return { KeyPress::kpDecimalKey, modifiers, sc };
    case SDLK_KP_DIVIDE:        return { KeyPress::kpDivideKey, modifiers, sc };
    case SDLK_KP_POWER:         return { KeyPress::kpMultiplyKey, modifiers, sc };
    case SDLK_KP_MINUS:         return { KeyPress::kpSubtractKey, modifiers, sc };
    case SDLK_KP_PLUS:          return { KeyPress::kpAddKey, modifiers, sc };
    case SDLK_KP_ENTER:         return { KeyPress::kpEnterKey, modifiers, sc };
    case SDLK_KP_EQUALS:        return { KeyPress::kpEqualKey, modifiers, sc };
    case SDLK_LSHIFT:           return { KeyPress::leftShiftKey, modifiers, sc };
    case SDLK_LCTRL:            return { KeyPress::leftControlKey, modifiers, sc };
    case SDLK_LALT:             return { KeyPress::leftAltKey, modifiers, sc };
    case SDLK_LGUI:             return { KeyPress::leftSuperKey, modifiers, sc };
    case SDLK_RSHIFT:           return { KeyPress::rightShiftKey, modifiers, sc };
    case SDLK_RCTRL:            return { KeyPress::rightControlKey, modifiers, sc };
    case SDLK_RALT:             return { KeyPress::rightAltKey, modifiers, sc };
    case SDLK_RGUI:             return { KeyPress::rightSuperKey, modifiers, sc };
    case SDLK_MENU:             return { KeyPress::menuKey, modifiers, sc };

    default:
        break;
    }

    return {};
}

// clang-format on

//==============================================================================
/*  SDL window coordinates are logical points on macOS, iOS, Android, Wayland and
    Emscripten (a pixel density > 1.0 covers the high dpi scaling there), but they are
    physical pixels on Windows and X11, where the display scale must be applied by the
    application itself. These helpers return how many native window units make up one
    YUP logical point: 1.0 whenever SDL already works in points, the display scale
    otherwise.

    The ratio is derived from the display content scale only: mixing the cached window
    display scale with the live pixel density reports transient mismatched values while
    a window is moving between screens of different scale, from inside native window
    notifications.
*/

float getDisplayUnitsPerPoint (SDL_DisplayID displayID) noexcept
{
    // Wayland exposes display geometry in logical points already, while its content
    // scale reports the compositor scale factor.
    if (const auto* driver = SDL_GetCurrentVideoDriver(); driver != nullptr && SDL_strcmp (driver, "wayland") == 0)
        return 1.0f;

    const auto contentScale = SDL_GetDisplayContentScale (displayID);
    return contentScale > 0.0f ? contentScale : 1.0f;
}

float getWindowUnitsPerPoint (SDL_Window* window) noexcept
{
    if (window == nullptr)
        return 1.0f;

    return getDisplayUnitsPerPoint (SDL_GetDisplayForWindow (window));
}

//==============================================================================

void* getNativeWindowHandle (SDL_Window* window)
{
    if (window == nullptr)
        return nullptr;

    [[maybe_unused]] SDL_PropertiesID props = SDL_GetWindowProperties (window);

#if YUP_MAC
    return (__bridge void*) ((__bridge NSWindow*) SDL_GetPointerProperty (props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr));
#elif YUP_IOS
    return (__bridge void*) ((__bridge UIWindow*) SDL_GetPointerProperty (props, SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr));
#elif YUP_WINDOWS
    return reinterpret_cast<void*> ((HWND) SDL_GetPointerProperty (props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
#elif YUP_LINUX
    const auto videoDriver = StringRef (SDL_GetCurrentVideoDriver());
    if (videoDriver == StringRef ("x11"))
    {
        //Display* xdisplay = (Display*) SDL_GetPointerProperty (props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
        Window xwindow = static_cast<Window> (SDL_GetNumberProperty (props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
        return reinterpret_cast<void*> (xwindow);
    }

    return nullptr;
#elif YUP_ANDROID
    return reinterpret_cast<void*> (SDL_GetPointerProperty (props, SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr));
#else
    return nullptr;
#endif
}

//==============================================================================

#if YUP_DESKTOP && ! YUP_EMSCRIPTEN
EdgeSpacing<int> getWindowBorders (SDL_Window* window)
{
#if YUP_MAC
    // SDL's Cocoa backend doesn't implement SDL_GetWindowBordersSize.
    if (NSWindow* nsWindow = (__bridge NSWindow*) getNativeWindowHandle (window))
    {
        const auto frame = [nsWindow frame];
        const auto content = [nsWindow contentRectForFrameRect:frame];
        return { roundToInt (NSMinX (content) - NSMinX (frame)),
                 roundToInt (NSMaxY (frame) - NSMaxY (content)),
                 roundToInt (NSMaxX (frame) - NSMaxX (content)),
                 roundToInt (NSMinY (content) - NSMinY (frame)) };
    }
#endif

    int top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowBordersSize (window, &top, &left, &bottom, &right);
    return { left, top, right, bottom };
}
#endif

/** Returns the top left of a window's content in global SDL coordinates.

    On macOS and Windows this is read from the window itself: SDL caches it from move events, which embedded windows
    miss when their host relocates them (an embedded child never receives a move when only its parent moves).
*/
Point<float> getWindowContentPosition (SDL_Window* window)
{
#if YUP_MAC
    if (NSWindow* nsWindow = (__bridge NSWindow*) getNativeWindowHandle (window))
    {
        const auto contentRect = [nsWindow contentRectForFrameRect:[nsWindow frame]];
        const auto mainScreenHeight = NSMaxY ([[NSScreen screens].firstObject frame]);

        return { static_cast<float> (NSMinX (contentRect)), static_cast<float> (mainScreenHeight - NSMaxY (contentRect)) };
    }
#elif YUP_WINDOWS
    if (auto hwnd = reinterpret_cast<HWND> (getNativeWindowHandle (window)))
    {
        POINT clientOrigin = { 0, 0 };
        if (ClientToScreen (hwnd, &clientOrigin))
            return { static_cast<float> (clientOrigin.x), static_cast<float> (clientOrigin.y) };
    }
#endif

    int x = 0, y = 0;
    SDL_GetWindowPosition (window, &x, &y);

    return { static_cast<float> (x), static_cast<float> (y) };
}

//==============================================================================

bool isMouseOutsideWindow (SDL_Window* window)
{
#if YUP_EMSCRIPTEN
    ignoreUnused (window);
    return false;
#else
    int windowW, windowH;
    SDL_GetWindowSize (window, &windowW, &windowH);

    const auto windowPosition = getWindowContentPosition (window);
    const auto windowX = windowPosition.getX();
    const auto windowY = windowPosition.getY();

    float mouseX, mouseY;
    [[maybe_unused]] auto mouseState = SDL_GetGlobalMouseState (&mouseX, &mouseY);

    return (mouseX < windowX || mouseX > windowX + (float) windowW || mouseY < windowY || mouseY > windowY + (float) windowH);
#endif
}

//==============================================================================

#if YUP_LINUX
void* getNativeDisplayHandle (SDL_Window* window)
{
    if (window == nullptr)
        return nullptr;

    [[maybe_unused]] SDL_PropertiesID props = SDL_GetWindowProperties (window);

    const auto videoDriver = StringRef (SDL_GetCurrentVideoDriver());
    if (videoDriver == StringRef ("x11"))
        return (Display*) SDL_GetPointerProperty (props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    else if (videoDriver == StringRef ("wayland"))
        return (struct wl_display*) SDL_GetPointerProperty (props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);

    return nullptr;
}
#endif

//==============================================================================

/** Hides the mouse cursor wherever it is on the desktop, or shows it again.

    This is the cursor of the platform, not the one of SDL: SDL hides its cursor with an invisible one, which only
    covers its own windows and shows late during a press. A call hiding it is to be followed by one showing it.

    @return False where the platform has no way to hide its cursor, as on Wayland and on X11 with no XFixes: the
            cursor of SDL is then the one to hide.
*/
bool setMouseCursorHidden (SDL_Window* window, bool shouldBeHidden)
{
#if YUP_MAC
    ignoreUnused (window);

    if (shouldBeHidden)
        [NSCursor hide];
    else
        [NSCursor unhide];

    return true;

#elif YUP_WINDOWS
    ignoreUnused (window);

    ::ShowCursor (shouldBeHidden ? FALSE : TRUE);

    return true;

#elif YUP_LINUX
    auto* x11 = X11Functions::getInstance();

    if (! x11->isX11Available() || x11->XFixesHideCursor == nullptr || x11->XFixesShowCursor == nullptr)
        return false;

    if (! isX11VideoDriver())
        return false;

    auto* display = reinterpret_cast<::Display*> (getNativeDisplayHandle (window));
    if (display == nullptr)
        return false;

    if (shouldBeHidden)
        x11->XFixesHideCursor (display, DefaultRootWindow (display));
    else
        x11->XFixesShowCursor (display, DefaultRootWindow (display));

    x11->XFlush (display);

    return true;

#else
    ignoreUnused (window, shouldBeHidden);

    return false;
#endif
}

//==============================================================================

#if ! YUP_WINDOWS && ! YUP_MAC && ! YUP_LINUX
void focusNativeWindow (void* nativeWindow)
{
    ignoreUnused (nativeWindow);
}
#endif

//==============================================================================

/** Embeds an SDL window into a host provided native parent (an HWND, NSView or X11 window) and keeps it there.

    On Windows and Linux the window becomes a real child of the parent, sitting at its origin.

    On macOS a host NSView cannot own another window, so the window becomes a child NSWindow glued over an empty
    placeholder view inserted in the host view. Hosts lay out and resize the placeholder like any embedded plugin view
    (some, like Reaper, require one), and the window follows its frame on screen.
*/
class NativeParentAttachment final : private Timer
{
public:
    NativeParentAttachment (void* parent, SDL_Window* window)
    {
#if YUP_MAC
        sdlWindow = window;

        NSView* hostView = (__bridge NSView*) parent;

        int width = 0, height = 0;
        SDL_GetWindowSize (window, &width, &height);

        width = jmax (1, width);
        height = jmax (1, height);

        const auto originY = [hostView isFlipped] ? 0.0 : NSHeight ([hostView bounds]) - height;
        placeholder = [[NSView alloc] initWithFrame:NSMakeRect (0, originY, width, height)];
        [placeholder setAutoresizingMask:NSViewMaxXMargin | ([hostView isFlipped] ? NSViewMaxYMargin : NSViewMinYMargin)];
        [hostView addSubview:placeholder];

        auto* center = [NSNotificationCenter defaultCenter];

        for (NSView* view = placeholder; view != nil; view = [view superview])
        {
            [view setPostsFrameChangedNotifications:YES];

            [observers addObject:[center addObserverForName:NSViewFrameDidChangeNotification
                                                     object:view
                                                      queue:nil
                                                 usingBlock:^(NSNotification*)
                                                 {
                                                     glue();
                                                 }]];
        }

        glue();

        // Hosts may embed, move or re-parent the host view without any notification reaching us
        startTimerHz (10);

#elif YUP_LINUX
        if (! isX11VideoDriver())
            return;

        if (! X11Functions::getInstance()->isX11Available())
            return;

        if (auto* display = reinterpret_cast<::Display*> (getNativeDisplayHandle (window)))
        {
            X11Functions::getInstance()->XReparentWindow (display,
                                                          reinterpret_cast<::Window> (getNativeWindowHandle (window)),
                                                          reinterpret_cast<::Window> (parent),
                                                          0,
                                                          0);
        }

#else
        // Windows creates the window directly as a child of the parent
        ignoreUnused (parent, window);
#endif
    }

    ~NativeParentAttachment() override
    {
#if YUP_MAC
        stopTimer();

        for (id observer in observers)
            [[NSNotificationCenter defaultCenter] removeObserver:observer];

        [observers removeAllObjects];

        // Hide before detaching, otherwise the window flashes as a standalone window on the desktop
        if (NSWindow* nsWindow = getNSWindow())
        {
            [nsWindow orderOut:nil];

            if (NSWindow* hostWindow = [nsWindow parentWindow])
                [hostWindow removeChildWindow:nsWindow];
        }

        [placeholder removeFromSuperview];
        placeholder = nil;
#endif
    }

    /** Resizes the area the window occupies in the host, keeping its top left corner anchored. */
    void setSize (Size<int> newSize)
    {
#if YUP_MAC
        NSView* hostView = [placeholder superview];
        if (hostView == nil)
            return;

        NSRect frame = [placeholder frame];
        const auto top = [hostView isFlipped] ? NSMinY (frame) : NSMaxY (frame);

        frame.size = NSMakeSize (jmax (1, newSize.getWidth()), jmax (1, newSize.getHeight()));
        frame.origin.y = [hostView isFlipped] ? top : top - frame.size.height;

        if (! NSEqualRects (frame, [placeholder frame]))
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: parent placeholder resized to " << newSize.toString());
            [placeholder setFrame:frame];
        }

        glue();
#else
        ignoreUnused (newSize);
#endif
    }

    /** Moves the window back over its area in the host, after anything might have displaced it. */
    void glue()
    {
#if YUP_MAC
        if (isGluing)
        {
            needsGlue = true;
            return;
        }

        const ScopedValueSetter<bool> scope (isGluing, true);

        for (int attempt = 0; attempt < 4; ++attempt)
        {
            needsGlue = false;
            glueOnce();

            if (! needsGlue)
                break;
        }
#endif
    }

private:
#if YUP_MAC
    void glueOnce()
    {
        NSWindow* nsWindow = getNSWindow();
        if (nsWindow == nil)
            return;

        NSWindow* hostWindow = [placeholder window];

        if ([nsWindow parentWindow] != hostWindow)
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: parent host window changed");

            if (NSWindow* oldHostWindow = [nsWindow parentWindow])
                [oldHostWindow removeChildWindow:nsWindow];

            if (hostWindow != nil)
                [hostWindow addChildWindow:nsWindow ordered:NSWindowAbove];
        }

        if (hostWindow == nil)
            return;

        const auto frame = [hostWindow convertRectToScreen:[placeholder convertRect:[placeholder bounds] toView:nil]];

        if (! NSEqualRects (frame, [nsWindow frame]))
        {
            YUP_MODULE_DBG (GUI_WINDOWING, "SDL: glued to parent placeholder: " << static_cast<int> (NSMinX (frame)) << " " << static_cast<int> (NSMinY (frame)) << " " << static_cast<int> (NSWidth (frame)) << "x" << static_cast<int> (NSHeight (frame)));
            [nsWindow setFrame:frame display:YES];
        }
    }
#endif

    void timerCallback() override
    {
        glue();
    }

#if YUP_MAC
    NSWindow* getNSWindow() const
    {
        return (__bridge NSWindow*) getNativeWindowHandle (sdlWindow);
    }

    SDL_Window* sdlWindow = nullptr;
    NSView* placeholder = nil;
    NSMutableArray* observers = [NSMutableArray array];
    bool isGluing = false;
    bool needsGlue = false;
#endif

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NativeParentAttachment)
};

/** SDL clears an aspect ratio with setContentAspectRatio:NSZeroSize, which also zeroes the window
    resize increments: AppKit then computes a NaN frame on live resize and traps. */
void resetNativeResizeIncrements (SDL_Window* window)
{
#if YUP_MAC
    if (NSWindow* nsWindow = (__bridge NSWindow*) getNativeWindowHandle (window))
        [nsWindow setResizeIncrements:NSMakeSize (1.0, 1.0)];
#else
    ignoreUnused (window);
#endif
}

//==============================================================================

#if YUP_MAC
/** SDL only reads Cocoa key events while pumping the event queue itself, which never happens when a
    host owns the run loop (plugins), so the window class sendEvent: is replaced to forward them.

    The class is patched instead of the instance because KVO already swapped the window class, and
    the SDL window class is private to the plugin image so other plugins in the host are unaffected.
*/
void installHostKeyEventForwarding (SDL_Window* window)
{
    NSWindow* nsWindow = (__bridge NSWindow*) getNativeWindowHandle (window);
    if (nsWindow == nil)
        return;

    using SendEventFn = void (*) (id, SEL, NSEvent*);

    static SendEventFn originalSendEvent = nullptr;
    if (originalSendEvent != nullptr)
        return;

    Class sdlWindowClass = [nsWindow class];
    originalSendEvent = reinterpret_cast<SendEventFn> (method_getImplementation (class_getInstanceMethod (sdlWindowClass, @selector (sendEvent:))));

    const SendEventFn sendEvent = [] (id self, SEL selector, NSEvent* event)
    {
        const auto type = [event type];
        const bool isKeyEvent = type == NSEventTypeKeyDown || type == NSEventTypeKeyUp;

        if (isKeyEvent || type == NSEventTypeFlagsChanged)
        {
            Cocoa_HandleKeyEvent (SDL_GetVideoDevice(), event);

            if (isKeyEvent)
                return;
        }

        originalSendEvent (self, selector, event);
    };

    class_replaceMethod (sdlWindowClass, @selector (sendEvent:), reinterpret_cast<IMP> (sendEvent), "v@:@");
}
#endif

//==============================================================================

/** The graphics APIs to try on this platform, best first. The first one supported wins. */
std::vector<GpuPlatform> getPreferredGraphicsApis()
{
#if YUP_APPLE
#if YUP_RIVE_USE_METAL
    return { GpuPlatform::Metal };
#else
    return { GpuPlatform::OpenGL };
#endif

#elif YUP_WINDOWS
#if YUP_RIVE_USE_D3D
    return { GpuPlatform::Direct3D };
#else
    return { GpuPlatform::OpenGL };
#endif

#elif YUP_LINUX
    return { GpuPlatform::OpenGL };

#elif YUP_ANDROID && YUP_RIVE_USE_VULKAN
    return { GpuPlatform::Vulkan, GpuPlatform::OpenGLES };

#elif YUP_EMSCRIPTEN && RIVE_WEBGPU
    return { GpuPlatform::WebGPU, GpuPlatform::OpenGLES };

#else
    return { GpuPlatform::OpenGLES };

#endif
}

//==============================================================================

#if YUP_RIVE_USE_VULKAN
/** The Vulkan windowing hooks, all resolved through SDL: the loader, the surface
    extensions, the presentation probe and, given a window, its surface. */
GpuDevice::VulkanOptions makeVulkanOptions (SDL_Window* window)
{
    GpuDevice::VulkanOptions result;
    result.getInstanceProcAddr = reinterpret_cast<void*> (SDL_Vulkan_GetVkGetInstanceProcAddr());

    Uint32 count = 0;
    if (auto* const* names = SDL_Vulkan_GetInstanceExtensions (&count))
    {
        for (Uint32 i = 0; i < count; ++i)
            result.instanceExtensions.add (names[i]);
    }

    result.presentationSupport = [] (void* instance, void* physicalDevice, uint32 queueFamilyIndex)
    {
        return SDL_Vulkan_GetPresentationSupport (static_cast<VkInstance> (instance),
                                                  static_cast<VkPhysicalDevice> (physicalDevice),
                                                  queueFamilyIndex);
    };

    if (window != nullptr)
    {
        result.createSurface = [window] (void* instance) -> uint64
        {
            VkSurfaceKHR surface {};
            if (! SDL_Vulkan_CreateSurface (window, static_cast<VkInstance> (instance), nullptr, &surface))
            {
                YUP_MODULE_DBG (GUI_WINDOWING, "SDL: unable to create the Vulkan surface: " << SDL_GetError());
                return 0;
            }

            return reinterpret_cast<uint64> (surface);
        };

        result.destroySurface = [] (void* instance, uint64 surface)
        {
            SDL_Vulkan_DestroySurface (static_cast<VkInstance> (instance), reinterpret_cast<VkSurfaceKHR> (surface), nullptr);
        };
    }

    return result;
}
#endif

/** Returns true if windows can render with the given API. Vulkan needs a loader and a
    device meeting the renderer's requirements, WebGPU a browser providing a device, and
    this must be known before the window exists: an Android window accepts a single
    producer and a canvas a single kind of context, so neither can try one API and then
    switch to another. */
bool isGraphicsApiSupported (GpuPlatform api)
{
#if YUP_RIVE_USE_VULKAN
    if (api == GpuPlatform::Vulkan)
    {
        // Loaded once for the process and kept, every Vulkan window shares it
        static bool loaderLoaded = false;

        if (! loaderLoaded)
        {
            if (! SDL_Vulkan_LoadLibrary (nullptr))
            {
                YUP_MODULE_DBG (GUI_WINDOWING, "SDL: no Vulkan loader: " << SDL_GetError());
                return false;
            }

            loaderLoaded = true;
        }

        GpuDevice::Options options;
        options.vulkan = makeVulkanOptions (nullptr);

        if (GpuDevice::isPlatformSupported (api, options))
            return true;

        SDL_Vulkan_UnloadLibrary();
        loaderLoaded = false;
        return false;
    }
#endif

    return GpuDevice::isPlatformSupported (api, {});
}

/** Picks the graphics API for a new window.

    An explicitly requested API is tried first, then the platform's preference list,
    so a request this device cannot honor falls back to what the platform would have
    used anyway.
*/
GpuPlatform resolveGraphicsApi (const std::optional<GpuPlatform>& requestedApi)
{
    auto candidates = getPreferredGraphicsApis();

    if (requestedApi.has_value())
    {
        candidates.erase (std::remove (candidates.begin(), candidates.end(), *requestedApi), candidates.end());
        candidates.insert (candidates.begin(), *requestedApi);
    }

    for (const auto api : candidates)
    {
        if (! isGraphicsApiSupported (api))
            continue;

        if (requestedApi.has_value() && api != *requestedApi)
            Logger::outputDebugString ("SDL: the requested graphics API is unavailable, falling back to the platform default");

        return api;
    }

    return candidates.back();
}

GpuPlatform ComponentNative::getDefaultGraphicsApi()
{
    return resolveGraphicsApi (std::nullopt);
}

//==============================================================================

Uint32 setContextWindowHints (GpuPlatform desiredApi)
{
    if (desiredApi == GpuPlatform::Vulkan)
        return SDL_WINDOW_VULKAN;

    if (desiredApi == GpuPlatform::Metal)
    {
        SDL_SetHint (SDL_HINT_RENDER_DRIVER, "metal");

        return SDL_WINDOW_METAL;
    }

    if (desiredApi == GpuPlatform::Direct3D)
    {
        SDL_SetHint (SDL_HINT_RENDER_DRIVER, "direct3d11");

        return 0;
    }

    if (desiredApi == GpuPlatform::OpenGLES)
    {
        SDL_SetHint (SDL_HINT_RENDER_DRIVER, "opengles2");

        SDL_GL_SetAttribute (SDL_GL_CONTEXT_MAJOR_VERSION, YUP_RIVE_OPENGLES_MAJOR);
        SDL_GL_SetAttribute (SDL_GL_CONTEXT_MINOR_VERSION, YUP_RIVE_OPENGLES_MINOR);
        SDL_GL_SetAttribute (SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute (SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_BLUE_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_ALPHA_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute (SDL_GL_STENCIL_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_DOUBLEBUFFER, 1);

        return SDL_WINDOW_OPENGL;
    }

    if (desiredApi == GpuPlatform::OpenGL)
    {
        SDL_SetHint (SDL_HINT_RENDER_DRIVER, "opengl");

        SDL_GL_SetAttribute (SDL_GL_CONTEXT_MAJOR_VERSION, YUP_RIVE_OPENGL_MAJOR);
        SDL_GL_SetAttribute (SDL_GL_CONTEXT_MINOR_VERSION, YUP_RIVE_OPENGL_MINOR);
        SDL_GL_SetAttribute (SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute (SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_BLUE_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_ALPHA_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute (SDL_GL_STENCIL_SIZE, 8);
        SDL_GL_SetAttribute (SDL_GL_DOUBLEBUFFER, 1);

        return SDL_WINDOW_OPENGL;
    }

    return 0;
}

//==============================================================================

/** Turns the accumulated dirty rectangles into the region that is handed to the paint pass.

    Rive applies rectangular clips as anti-aliased coverage, not as a pixel-exact scissor, so
    fragments touching a clip edge can bleed a tiny amount into the neighbouring pixel row.
    With a preserved render target that row is never redrawn and the bleed accumulates over
    frames into a visible line, so every dirty area is grown by half a pixel and snapped to the
    enclosing whole-pixel rectangle to let the parent repaint that border.

    With @a mode == RepaintMode::boundingBox the whole dirty list is collapsed into a single
    (enlarged) rectangle. With @a mode == RepaintMode::disjointRegions each dirty rectangle is
    clamped to @a contentBounds, enlarged, and merged into a disjoint list, so only the parts of
    the hierarchy that actually overlap a dirty rectangle are repainted.
*/
static RectangleList<float> makeRepaintRegion (const RectangleList<float>& dirtyAreas,
                                               const Rectangle<float>& contentBounds,
                                               ComponentNative::RepaintMode mode)
{
    RectangleList<float> region;

    if (dirtyAreas.isEmpty())
        return region;

    if (mode == ComponentNative::RepaintMode::disjointRegions)
    {
        for (const auto& rect : dirtyAreas.getRectangles())
        {
            const auto clipped = rect.intersection (contentBounds).enlarged (0.5f).smallestIntContainer();

            if (! clipped.isEmpty())
                region.add (clipped);
        }

        if (! region.isEmpty())
            return region;
    }

    region.clearQuick();
    region.addWithoutMerge (dirtyAreas.getBoundingBox().enlarged (0.5f).smallestIntContainer());
    return region;
}

//==============================================================================

uint64 getSystemWindowId (SDL_Window* window)
{
    if (window == nullptr)
        return 0;

#if YUP_MAC
    if (NSWindow* nsWindow = (__bridge NSWindow*) getNativeWindowHandle (window))
        return static_cast<uint64> ([nsWindow windowNumber]);

    return 0;
#elif YUP_WINDOWS
    return static_cast<uint64> (reinterpret_cast<pointer_sized_uint> (getNativeWindowHandle (window)));
#elif YUP_LINUX
    if (! isX11VideoDriver())
        return 0;

    return static_cast<uint64> (SDL_GetNumberProperty (SDL_GetWindowProperties (window), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
#else
    return 0;
#endif
}

#if YUP_LINUX
void setTransientForForeignWindow (SDL_Window* window, uint64 ownerWindowId)
{
    auto* x11 = X11Functions::getInstance();
    const auto windowId = getSystemWindowId (window);

    if (! x11->isX11Available() || windowId == 0)
        return;

    if (auto* display = reinterpret_cast<::Display*> (getNativeDisplayHandle (window)))
    {
        if (ownerWindowId != 0)
            x11->XSetTransientForHint (display, static_cast<::Window> (windowId), static_cast<::Window> (ownerWindowId));
        else
            x11->XDeleteProperty (display, static_cast<::Window> (windowId), XA_WM_TRANSIENT_FOR);

        x11->XFlush (display);
    }
}
#endif

//==============================================================================

/** Keeps a window above other windows while the owner process (0 for the current one), or the current one, is in the foreground. */
class ForeignOwnerTracker final : private Timer
{
public:
    ForeignOwnerTracker (SDL_Window* windowToTrack, int ownerProcessIdToTrack)
        : window (windowToTrack)
        , ownerProcessId (ownerProcessIdToTrack)
    {
        timerCallback();
        startTimer (250);
    }

    ~ForeignOwnerTracker() override
    {
        stopTimer();
    }

private:
    void timerCallback() override
    {
        const auto shouldBeOnTop = isOwnerInForeground() || Process::isForegroundProcess();
        if (shouldBeOnTop == keptOnTop)
            return;

        keptOnTop = shouldBeOnTop;
        SDL_SetWindowAlwaysOnTop (window, shouldBeOnTop);
    }

    bool isOwnerInForeground() const
    {
        if (ownerProcessId <= 0)
            return false;

#if YUP_MAC
        return [[[NSWorkspace sharedWorkspace] frontmostApplication] processIdentifier] == ownerProcessId;
#elif YUP_WINDOWS
        DWORD foregroundProcessId = 0;
        GetWindowThreadProcessId (GetForegroundWindow(), &foregroundProcessId);
        return static_cast<int> (foregroundProcessId) == ownerProcessId;
#else
        return false;
#endif
    }

    SDL_Window* window = nullptr;
    int ownerProcessId = 0;
    bool keptOnTop = false;
};

} // namespace yup

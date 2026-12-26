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

Component& ComponentNative::getFocusBoundary() const
{
    for (auto it = focusBoundaries.rbegin(); it != focusBoundaries.rend(); ++it)
        if (auto* target = it->get(); target != nullptr && target->getNativeComponent() == this && target->isShowing())
            return *target;

    return component;
}

void ComponentNative::setFocusBoundary (Component& boundary, bool active)
{
    std::erase_if (focusBoundaries, [&] (const auto& target)
    {
        return target == nullptr || target.get() == &boundary;
    });

    if (active && boundary.getNativeComponent() == this)
        focusBoundaries.emplace_back (&boundary);
}

//==============================================================================

ComponentNative::Options& ComponentNative::Options::withFlags (Flags newFlags) noexcept
{
    flags = newFlags;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withDecoration (bool shouldHaveDecoration) noexcept
{
    if (shouldHaveDecoration)
        flags |= decoratedWindow;
    else
        flags &= ~decoratedWindow;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withResizableWindow (bool shouldAllowResizing) noexcept
{
    if (shouldAllowResizing)
        flags |= resizableWindow;
    else
        flags &= ~resizableWindow;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withRenderContinuous (bool shouldRenderContinuous) noexcept
{
    if (shouldRenderContinuous)
        flags |= renderContinuous;
    else
        flags &= ~renderContinuous;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withAllowedHighDensityDisplay (bool shouldAllowHighDensity) noexcept
{
    if (shouldAllowHighDensity)
        flags |= allowHighDensityDisplay;
    else
        flags &= ~allowHighDensityDisplay;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withMouseCapture (bool shouldCaptureMouse) noexcept
{
    if (shouldCaptureMouse)
        flags |= captureMouse;
    else
        flags &= ~captureMouse;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withVSync (bool shouldUseVSync) noexcept
{
    if (shouldUseVSync)
        flags |= vsync;
    else
        flags &= ~vsync;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withTemporaryWindow (bool shouldBeTemporary) noexcept
{
    if (shouldBeTemporary)
        flags |= temporaryWindow;
    else
        flags &= ~temporaryWindow;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withTransparent (bool shouldBeTransparent) noexcept
{
    if (shouldBeTransparent)
        flags |= transparentWindow;
    else
        flags &= ~transparentWindow;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withFocusable (bool shouldBeFocusable) noexcept
{
    if (shouldBeFocusable)
        flags &= ~nonFocusableWindow;
    else
        flags |= nonFocusableWindow;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withAlwaysOnTop (bool shouldBeAlwaysOnTop) noexcept
{
    if (shouldBeAlwaysOnTop)
        flags |= alwaysOnTopWindow;
    else
        flags &= ~alwaysOnTopWindow;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withGraphicsApi (std::optional<GpuPlatform> newGraphicsApi) noexcept
{
    graphicsApi = newGraphicsApi;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withFramerateRedraw (std::optional<float> newFramerateRedraw) noexcept
{
    framerateRedraw = newFramerateRedraw;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withUnfocusedFramerateRedraw (std::optional<float> newUnfocusedFramerateRedraw) noexcept
{
    unfocusedFramerateRedraw = newUnfocusedFramerateRedraw;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withClearColor (std::optional<Color> newClearColor) noexcept
{
    clearColor = newClearColor;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withDoubleClickTime (std::optional<RelativeTime> newDoubleClickTime) noexcept
{
    doubleClickTime = newDoubleClickTime;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withUpdateOnlyFocused (bool onlyWhenFocused) noexcept
{
    updateOnlyWhenFocused = onlyWhenFocused;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withRepaintMode (RepaintMode newRepaintMode) noexcept
{
    repaintMode = newRepaintMode;
    return *this;
}

ComponentNative::Options& ComponentNative::Options::withCanvasId (const String& newCanvasId) noexcept
{
    emscriptenCanvasId = newCanvasId;
    return *this;
}

//==============================================================================

ComponentNative::ComponentNative (Component& newComponent, const Flags& newFlags)
    : component (newComponent)
    , flags (newFlags)
    , lastThemeGeneration (ApplicationTheme::getLastGeneration())
{
}

ComponentNative::~ComponentNative()
{
}

//==============================================================================

void ComponentNative::addFrameListener (FrameListener* listener)
{
    YUP_ASSERT_MESSAGE_MANAGER_IS_LOCKED

    frameListeners.add (listener);
    numFrameListeners.store (frameListeners.size(), std::memory_order_release);
}

void ComponentNative::removeFrameListener (FrameListener* listener)
{
    YUP_ASSERT_MESSAGE_MANAGER_IS_LOCKED

    frameListeners.remove (listener);
    numFrameListeners.store (frameListeners.size(), std::memory_order_release);
}

bool ComponentNative::hasFrameListeners() const noexcept
{
    return numFrameListeners.load (std::memory_order_acquire) > 0;
}

bool ComponentNative::hasThemeChanged() const noexcept
{
    return lastThemeGeneration.load (std::memory_order_acquire) != ApplicationTheme::getLastGeneration();
}

void ComponentNative::callFrameListeners (double elapsedSeconds)
{
    // The stylesheets that are up to date take no frame: they are told that a theme changed, to follow it in this one
    if (const auto generation = ApplicationTheme::getLastGeneration(); lastThemeGeneration.exchange (generation, std::memory_order_acq_rel) != generation)
        component.internalThemeChanged();

    frameListeners.call (&FrameListener::frameStarted, elapsedSeconds);
}

//==============================================================================

Component& ComponentNative::getComponent()
{
    return component;
}

const Component& ComponentNative::getComponent() const
{
    return component;
}

} // namespace yup

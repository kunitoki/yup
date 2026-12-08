/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

class X11Functions
{
public:
    ~X11Functions()
    {
        if (xfixesHandle != nullptr)
        {
            dlclose (xfixesHandle);
            xfixesHandle = nullptr;
        }

        if (libraryHandle != nullptr)
        {
            dlclose (libraryHandle);
            libraryHandle = nullptr;
        }
    }

    bool isX11Available() const
    {
        return libraryHandle != nullptr;
    }

    void (*XReparentWindow) (Display*, Window, Window, int, int) = nullptr;
    int (*XSetTransientForHint) (Display*, Window, Window) = nullptr;
    int (*XDeleteProperty) (Display*, Window, Atom) = nullptr;
    int (*XFlush) (Display*) = nullptr;

    // From the XFixes extension, which a system may not have: nullptr then
    void (*XFixesHideCursor) (Display*, Window) = nullptr;
    void (*XFixesShowCursor) (Display*, Window) = nullptr;

    YUP_DECLARE_SINGLETON (X11Functions, false)

private:
    template <typename F>
    bool lookupFunction (const char* functionName, F& function)
    {
        if (libraryHandle == nullptr)
            return false;

        function = reinterpret_cast<std::remove_reference_t<F>> (dlsym (libraryHandle, functionName));
        if (function == nullptr)
        {
            YUP_DBG ("Failed to load " << functionName);

            dlclose (libraryHandle);
            libraryHandle = nullptr;

            clearFunctions();

            return false;
        }

        return true;
    }

    void clearFunctions()
    {
        this->XReparentWindow = nullptr;
        this->XSetTransientForHint = nullptr;
        this->XDeleteProperty = nullptr;
        this->XFlush = nullptr;
    }

    X11Functions()
    {
        libraryHandle = dlopen ("libX11.so.6", RTLD_LOCAL | RTLD_LAZY);
        if (libraryHandle == nullptr)
            libraryHandle = dlopen ("libX11.so", RTLD_LOCAL | RTLD_LAZY);

        if (libraryHandle == nullptr)
        {
            YUP_DBG ("Failed to load libX11");
            return;
        }

        if (! lookupFunction ("XReparentWindow", this->XReparentWindow)
            || ! lookupFunction ("XSetTransientForHint", this->XSetTransientForHint)
            || ! lookupFunction ("XDeleteProperty", this->XDeleteProperty)
            || ! lookupFunction ("XFlush", this->XFlush))
            return;

        xfixesHandle = dlopen ("libXfixes.so.3", RTLD_LOCAL | RTLD_LAZY);
        if (xfixesHandle == nullptr)
            return;

        this->XFixesHideCursor = reinterpret_cast<decltype (this->XFixesHideCursor)> (dlsym (xfixesHandle, "XFixesHideCursor"));
        this->XFixesShowCursor = reinterpret_cast<decltype (this->XFixesShowCursor)> (dlsym (xfixesHandle, "XFixesShowCursor"));
    }

    void* libraryHandle = nullptr;
    void* xfixesHandle = nullptr;
};

YUP_IMPLEMENT_SINGLETON (X11Functions)

//==============================================================================

bool isX11VideoDriver()
{
    const auto* driver = SDL_GetCurrentVideoDriver();
    return driver != nullptr && SDL_strcmp (driver, "x11") == 0;
}

//==============================================================================

void focusNativeWindow (void* nativeWindow)
{
    ignoreUnused (nativeWindow);
}

} // namespace yup

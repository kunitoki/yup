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
/** Represents modifier keys (like Shift, Ctrl, etc.) pressed during a keyboard event.

    This class encapsulates the state of modifier keys during keyboard interactions, providing methods to check if specific
    modifiers are active and manipulate the modifier state.
*/
class YUP_API KeyModifiers
{
public:
    //==============================================================================
    /** Default constructor, initializes with no modifiers active. */
    constexpr KeyModifiers() noexcept = default;

    /** Constructs KeyModifiers with a specific set of modifiers.

        @param newModifiers An integer bitmask representing the initial state of the modifiers.
    */
    constexpr KeyModifiers (int newModifiers) noexcept
        : modifiers (newModifiers)
    {
    }

    //==============================================================================
    /** Copy constructor and assignment operators. */
    constexpr KeyModifiers (const KeyModifiers& other) noexcept = default;
    constexpr KeyModifiers (KeyModifiers&& other) noexcept = default;
    constexpr KeyModifiers& operator= (const KeyModifiers& other) noexcept = default;
    constexpr KeyModifiers& operator= (KeyModifiers&& other) noexcept = default;

    //==============================================================================
    /** Checks if the Shift key is down.

        @return True if Shift is active, false otherwise.
    */
    [[nodiscard]] constexpr bool isShiftDown() const noexcept
    {
        return modifiers & shiftMask;
    }

    /** Checks if the Control key is down.

        @return True if Control is active, false otherwise.
    */
    [[nodiscard]] constexpr bool isControlDown() const noexcept
    {
        return modifiers & controlMask;
    }

    /** Checks if the Command key is down.

        @return True if Command is active, false otherwise.
    */
    [[nodiscard]] constexpr bool isCommandDown() const noexcept
    {
        return modifiers & commandMask;
    }

    /** Checks if the Alt key is down.

        @return True if Alt is active, false otherwise.
    */
    [[nodiscard]] constexpr bool isAltDown() const noexcept
    {
        return modifiers & altMask;
    }

    /** Checks if the Super (Windows or Command) key is down.

        @return True if Super is active, false otherwise.
    */
    [[nodiscard]] constexpr bool isSuperDown() const noexcept
    {
        return modifiers & superMask;
    }

    /** Checks if the Caps Lock is active.

        @return True if Caps Lock is active, false otherwise.
    */
    [[nodiscard]] constexpr bool isCapsLockDown() const noexcept
    {
        return modifiers & capsLockMask;
    }

    /** Checks if the Num Lock is active.

        @return True if Num Lock is active, false otherwise.
    */
    [[nodiscard]] constexpr bool isNumLockDown() const noexcept
    {
        return modifiers & numLockMask;
    }

    //==============================================================================
    /** Gets the current flags representing the active modifiers.

        @return The bitmask of active modifiers.
    */
    [[nodiscard]] constexpr int getFlags() const noexcept
    {
        return modifiers;
    }

    //==============================================================================
    /** Returns a new KeyModifiers object with additional flags set.

        @param modifiersToAdd The modifier flags to add.

        @return A new KeyModifiers object with the added flags.
    */
    [[nodiscard]] constexpr KeyModifiers withFlags (int modifiersToAdd) const noexcept
    {
        return { modifiers | modifiersToAdd };
    }

    /** Returns a new KeyModifiers object with specific flags removed.

        @param modifiersToRemove The modifier flags to remove.

        @return A new KeyModifiers object with the removed flags.
    */
    [[nodiscard]] constexpr KeyModifiers withoutFlags (int modifiersToRemove) const noexcept
    {
        return { modifiers & ~modifiersToRemove };
    }

    //==============================================================================
    /** Tests if specific modifier flags are active.

        @param modifiersToTest The modifier flags to test.

        @return True if all specified flags are active, false otherwise.
    */
    [[nodiscard]] constexpr bool testFlags (int modifiersToTest) const noexcept
    {
        return modifiers & modifiersToTest;
    }

    /** Tests if every one of the given modifier flags is active.

        @param modifiersToTest The modifier flags that are all to be active.

        @return True if they are all active, false if one is not or if none is given.
    */
    [[nodiscard]] constexpr bool testAllFlags (int modifiersToTest) const noexcept
    {
        return modifiersToTest != 0 && (modifiers & modifiersToTest) == modifiersToTest;
    }

    //==============================================================================
    /** Compares this KeyModifiers object to another for equality.

        @param other The other KeyModifiers object to compare against.

        @return True if the modifiers are the same, false otherwise.
    */
    [[nodiscard]] constexpr bool operator== (const KeyModifiers& other) const noexcept
    {
        return modifiers == other.modifiers;
    }

    /** Compares this KeyModifiers object to another for inequality.

        @param other The other KeyModifiers object to compare against.

        @return True if the modifiers are not the same, false otherwise.
    */
    [[nodiscard]] constexpr bool operator!= (const KeyModifiers& other) const noexcept
    {
        return ! (*this == other);
    }

    //==============================================================================
    static constexpr int shiftMask = 0x0001;
    static constexpr int controlMask = 0x0002;
    static constexpr int commandMask = 0x0004;
    static constexpr int altMask = 0x0008;
    static constexpr int superMask = 0x0010;
    static constexpr int capsLockMask = 0x0020;
    static constexpr int numLockMask = 0x0040;

private:
    int32_t modifiers = 0;
};

} // namespace yup

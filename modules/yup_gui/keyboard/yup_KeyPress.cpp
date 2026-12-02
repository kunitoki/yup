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

String KeyPress::getKeyName() const
{
    struct NamedKey
    {
        int key;
        const char* name;
    };

    static constexpr NamedKey namedKeys[] = {
        { spaceKey, "space" },
        { escapeKey, "escape" },
        { enterKey, "return" },
        { tabKey, "tab" },
        { backspaceKey, "backspace" },
        { insertKey, "insert" },
        { deleteKey, "delete" },
        { rightKey, "right" },
        { leftKey, "left" },
        { downKey, "down" },
        { upKey, "up" },
        { pageUpKey, "pageUp" },
        { pageDownKey, "pageDown" },
        { homeKey, "home" },
        { endKey, "end" },
        { capsLockKey, "capsLock" },
        { scrollLockKey, "scrollLock" },
        { numLockKey, "numLock" },
        { printScreenKey, "printScreen" },
        { pauseKey, "pause" },
        { kpDecimalKey, "kpDecimal" },
        { kpDivideKey, "kpDivide" },
        { kpMultiplyKey, "kpMultiply" },
        { kpSubtractKey, "kpSubtract" },
        { kpAddKey, "kpAdd" },
        { kpEnterKey, "kpEnter" },
        { kpEqualKey, "kpEqual" },
        { leftShiftKey, "leftShift" },
        { leftControlKey, "leftControl" },
        { leftAltKey, "leftAlt" },
        { leftSuperKey, "leftSuper" },
        { rightShiftKey, "rightShift" },
        { rightControlKey, "rightControl" },
        { rightAltKey, "rightAlt" },
        { rightSuperKey, "rightSuper" },
        { menuKey, "menu" }
    };

    for (const auto& named : namedKeys)
        if (named.key == key)
            return named.name;

    if (key >= textAKey && key <= textZKey)
        return String::charToString (static_cast<yup_wchar> (key - textAKey + 'a'));

    if (key > spaceKey && key <= graveAccentKey)
        return String::charToString (static_cast<yup_wchar> (key));

    if (key >= f1Key && key <= f25Key)
        return "f" + String (key - f1Key + 1);

    if (key >= kp0Key && key <= kp9Key)
        return "kp" + String (key - kp0Key);

    return {};
}

} // namespace yup

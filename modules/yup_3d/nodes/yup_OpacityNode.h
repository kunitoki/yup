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
/** A part that fades every mesh in the subtree of its entity.

    The fade applies to the entity's own meshes and to all of its descendants, on top of the
    material each one is drawn with: its alpha is multiplied by the opacity, so a mesh keeps
    its colors and its textures. The opacities of the parts up the tree multiply.

    @see MaterialNode, Entity
*/
class YUP_API OpacityNode : public Node
{
public:
    /** Creates a part that fades nothing. */
    OpacityNode() = default;

    /** Creates a part fading with an opacity. */
    explicit OpacityNode (float opacityToUse)
        : opacity (opacityToUse)
    {
    }

    float opacity = 1.0f; ///< From 0, drawing nothing, to 1, the default, fading nothing. Values outside are limited to that range.
};

} // namespace yup

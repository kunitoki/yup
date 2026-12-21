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

/*
  ==============================================================================

  BEGIN_YUP_MODULE_DECLARATION

    ID:                 yup_graphics
    vendor:             yup
    version:            3.0.0
    name:               YUP Graphics Classes
    description:        The essential set of basic YUP graphics classes.
    website:            https://github.com/kunitoki/yup
    license:            ISC

    dependencies:       yup_core yup_expression yup_simd yup_image_formats yup_rhi yup_shading rive harfbuzz libclipper2
    appleFrameworks:    Metal
    searchpaths:        native
    shaderDirectory:    graphics
    shaderBundles:      FilterGraph

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_GRAPHICS_H_INCLUDED

#include <yup_core/yup_core.h>
#include <yup_expression/yup_expression.h>
#include <yup_simd/yup_simd.h>
#include <yup_image_formats/yup_image_formats.h>
#include <yup_rhi/yup_rhi.h>
#include <yup_shading/yup_shading.h>

//==============================================================================

YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wdeprecated-declarations")
#include <rive/rive.h>
#include <rive/factory.hpp>
#include <rive/text/font_hb.hpp>
#include <rive/text/raw_text.hpp>
#include <rive/text/utf.hpp>
#include <rive/renderer/rive_renderer.hpp>
#include <rive/renderer/ore/ore_context.hpp>
#include <rive/renderer/ore/ore_binding_map.hpp>
YUP_END_IGNORE_WARNINGS_GCC_LIKE

//==============================================================================

namespace rive::ore
{
class Context;
} // namespace rive::ore

//==============================================================================

#include <compare>
#include <tuple>

//==============================================================================

#include "graphics/yup_BlendMode.h"
#include "graphics/yup_Color.h"
#include "layout/yup_Justification.h"
#include "layout/yup_Fitting.h"
#include "primitives/yup_AffineTransform.h"
#include "primitives/yup_Vector3.h"
#include "primitives/yup_Matrix4.h"
#include "primitives/yup_Quaternion.h"
#include "primitives/yup_BoundingBox.h"
#include "primitives/yup_Size.h"
#include "primitives/yup_Point.h"
#include "primitives/yup_Line.h"
#include "primitives/yup_Rectangle.h"
#include "primitives/yup_EdgeSpacing.h"
#include "primitives/yup_RectangleList.h"
#include "primitives/yup_Ray.h"
#include "graphics/yup_StrokeJoin.h"
#include "graphics/yup_StrokeCap.h"
#include "graphics/yup_StrokePosition.h"
#include "graphics/yup_ImageSampling.h"
#include "graphics/yup_LayerMaskMode.h"
#include "primitives/yup_Path.h"
#include "primitives/yup_PathMarkers.h"
#include "primitives/yup_PolylineReduction.h"
#include "primitives/yup_CubicBezier.h"
#include "primitives/yup_Easing.h"
#include "meshes/yup_MeshSurfaceMapper.h"
#include "fonts/yup_Font.h"
#include "imaging/yup_Image.h"
#include "fonts/yup_StyledText.h"
#include "fonts/yup_AnchoredText.h"
#include "graphics/yup_ColorGradient.h"
#include "graphics/yup_Colors.h"
#include "graphics/yup_StrokeType.h"
#include "graphics/yup_FillType.h"
#include "context/yup_GraphicsContext.h"
#include "graphics/yup_ImageMesh.h"
#include "graphics/yup_Graphics.h"
#include "rhi/yup_GpuCanvas.h"
#include "graphics/yup_FilterGraph.h"
#include "graphics/yup_PaintSource.h"
#include "expression/yup_GraphicsExpressionTypes.h"
#include "expression/yup_ExpressionDrawing.h"
#include "svg/yup_SVGFilter.h"
#include "svg/yup_SVGElement.h"
#include "svg/yup_SVGGradient.h"
#include "svg/yup_SVGClipPath.h"
#include "svg/yup_SVGMask.h"
#include "svg/yup_SVGMarker.h"
#include "svg/yup_SVGPattern.h"
#include "svg/yup_SVGCssRule.h"
#include "svg/yup_SVGDocument.h"
#include "svg/yup_SVGCssParser.h"
#include "svg/yup_SVGParser.h"
#include "drawables/yup_Drawable.h"

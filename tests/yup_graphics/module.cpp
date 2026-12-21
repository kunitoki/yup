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

#include "../mocks/rive_gpu.h"
#include "../mocks/rive_ore.h"
#include "../mocks/yup_graphics.h"

#if YUP_LINUX
#include "native/yup_GraphicsGpuPixelTestHost_linux.cpp"
#elif YUP_MAC
#include "native/yup_GraphicsGpuPixelTestHost_mac.cpp"
#else
#include "native/yup_GraphicsGpuPixelTestHost_generic.cpp"
#endif

#include "yup_AffineTransform.cpp"
#include "yup_AnchoredText.cpp"
#include "yup_Easing.cpp"
#include "yup_BoundingBox.cpp"
#include "yup_Color.cpp"
#include "yup_ColorGradient.cpp"
#include "yup_CubicBezier.cpp"
#include "yup_Drawable.cpp"
#include "yup_EdgeSpacing.cpp"
#include "yup_ExpressionDrawing.cpp"
#include "yup_FilterGraph.cpp"
#include "yup_Font.cpp"
#include "yup_Graphics.cpp"
#include "yup_GraphicsContext.cpp"
#include "yup_GraphicsExpressionTypes.cpp"
#include "yup_GraphicsOffscreen.cpp"
#include "yup_GpuCanvas.cpp"
#include "yup_Image.cpp"
#include "yup_ImageLoading.cpp"
#include "yup_ImageMesh.cpp"
#include "yup_Line.cpp"
#include "yup_Matrix4.cpp"
#include "yup_MeshSurfaceMapper.cpp"
#include "yup_PaintSource.cpp"
#include "yup_Path.cpp"
#include "yup_PathMarkers.cpp"
#include "yup_Point.cpp"
#include "yup_PolylineReduction.cpp"
#include "yup_Quaternion.cpp"
#include "yup_Rectangle.cpp"
#include "yup_Ray.cpp"
#include "yup_RectangleList.cpp"
#include "yup_Size.cpp"
#include "yup_StrokeType.cpp"
#include "yup_StyledText.cpp"
#include "yup_SVGDocument.cpp"
#include "yup_SVGParser.cpp"
#include "yup_Vector3.cpp"

#if YUP_MAC
#include "native/yup_GpuCanvas_mac.cpp"
#include "native/yup_GraphicsContext_mac.cpp"
#endif

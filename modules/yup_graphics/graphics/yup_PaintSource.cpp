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

PaintSource::PaintSource() = default;

PaintSource::~PaintSource() = default;

//==============================================================================
void PaintSource::markDirty() noexcept
{
    dirty = true;
}

void PaintSource::releaseResources()
{
    canvas = nullptr;
    filtered = nullptr;
    filterState.releaseResources();
    context = nullptr;
    rasterWidth = 0;
    rasterHeight = 0;
    shrinkStreak = 0;
    unchangedStreak = 0;
    isFilterRendered = false;
    dirty = true;
}

//==============================================================================
void PaintSource::setFilter (FilterGraph newFilter)
{
    if (filter == newFilter)
        return;

    filter = std::move (newFilter);
    filtered = nullptr;
}

void PaintSource::setKeepsContent (bool shouldKeepContent) noexcept
{
    keepsContentRaster = shouldKeepContent;
}

//==============================================================================
GpuTexture::Ptr PaintSource::rasterize (GraphicsContext& targetContext, const AffineTransform& contentToDevice)
{
    if (rasterizing)
        return nullptr;

    const auto contentSize = getContentSize();
    const auto contentWidth = contentSize.getWidth();
    const auto contentHeight = contentSize.getHeight();
    if (! (contentWidth > 0.0f) || ! (contentHeight > 0.0f) || ! std::isfinite (contentWidth) || ! std::isfinite (contentHeight))
        return nullptr;

    if (context != std::addressof (targetContext))
        releaseResources();

    context = std::addressof (targetContext);

    const auto device = targetContext.getGpuDevice();
    if (device == nullptr)
        return nullptr;

    const auto maxDim = jmin (rive::offscreen::kMaxDim, device->getMaximumTextureSize (GpuTextureType::texture2D));
    if (maxDim == 0)
        return nullptr;

    // Device pixels per content unit along an axis, quantized up to sixteenths so
    // tiny transform changes keep the same raster, then the texels the extent needs
    const auto texelsFor = [] (float unitLength, float extent)
    {
        if (! (unitLength > 0.0f) || ! std::isfinite (unitLength))
            return 1.0f;

        const auto perUnit = std::ceil (unitLength * 16.0f) / 16.0f;
        return jmax (1.0f, std::ceil (extent * perUnit));
    };

    auto wantWidth = texelsFor (std::hypot (contentToDevice.getScaleX(), contentToDevice.getShearY()), contentWidth);
    auto wantHeight = texelsFor (std::hypot (contentToDevice.getShearX(), contentToDevice.getScaleY()), contentHeight);

    // Capped proportionally, so a capped raster keeps the content's aspect
    const auto largest = jmax (wantWidth, wantHeight);
    if (largest > static_cast<float> (maxDim))
    {
        const auto shrink = static_cast<float> (maxDim) / largest;
        wantWidth = jmin (wantWidth * shrink, static_cast<float> (maxDim));
        wantHeight = jmin (wantHeight * shrink, static_cast<float> (maxDim));
    }

    // The size of the raster last made, which outlives its canvas when only what the filter made of it is kept
    const auto resize = rive::offscreen::decideRasterResize (jmax (1u, static_cast<uint32> (wantWidth)),
                                                             jmax (1u, static_cast<uint32> (wantHeight)),
                                                             static_cast<uint32> (rasterWidth),
                                                             static_cast<uint32> (rasterHeight),
                                                             &shrinkStreak);

    const bool hasRaster = rasterWidth > 0 && rasterHeight > 0;
    const bool needsContent = dirty || resize.reallocate || ! hasRaster || filter.isEmpty() || filtered == nullptr;

    // What changes once it was painted may go on changing: its content is kept for the paints to come
    if (hasRaster && needsContent)
        unchangedStreak = 0;

    if (needsContent && (canvas == nullptr || resize.reallocate || ! hasRaster))
    {
        const bool isNewSize = resize.reallocate || ! hasRaster;

        // A new canvas, so draws already recorded keep sampling the previous texture
        canvas = GpuCanvas::create (targetContext,
                                    isNewSize ? static_cast<int> (jmin (resize.widthPx, maxDim)) : rasterWidth,
                                    isNewSize ? static_cast<int> (jmin (resize.heightPx, maxDim)) : rasterHeight);
        dirty = true;

        if (canvas == nullptr)
        {
            rasterWidth = 0;
            rasterHeight = 0;
            return nullptr;
        }

        rasterWidth = canvas->getWidth();
        rasterHeight = canvas->getHeight();
    }

    if (dirty)
    {
        const ScopedValueSetter<bool> guard (rasterizing, true);
        dirty = false;

        // Stretched over the whole canvas, so tiling has no slack at the far edges
        auto& g = canvas->beginDraw();
        g.setTransform (AffineTransform::scaling (static_cast<float> (canvas->getWidth()) / contentWidth,
                                                  static_cast<float> (canvas->getHeight()) / contentHeight));
        paintContent (g);

        if (! canvas->commit())
        {
            canvas = nullptr;
            rasterWidth = 0;
            rasterHeight = 0;
            dirty = true;
            return nullptr;
        }

        filtered = nullptr;
    }

    if (filter.isEmpty())
        return canvas->asTexture();

    if (filtered == nullptr)
    {
        const Size<float> texelsPerUnit (static_cast<float> (rasterWidth) / contentWidth, static_cast<float> (rasterHeight) / contentHeight);
        const auto content = canvas->asTexture();

        // A filter that could not run gives the content back
        filtered = filter.render (targetContext, content, texelsPerUnit, filterState);
        isFilterRendered = filtered != content;
    }

    // What the filter made is all that is painted with: the content it was made of is let go of once it was
    // painted with as it was for a few paints, or at once when it was never drawn again
    if (canvas != nullptr && ! keepsContentRaster && isFilterRendered)
    {
        static constexpr uint8 paintsBeforeRelease = 3;

        if (! hasRaster || unchangedStreak >= paintsBeforeRelease)
            canvas = nullptr;
        else if (! needsContent)
            ++unchangedStreak;
    }

    return filtered;
}

} // namespace yup

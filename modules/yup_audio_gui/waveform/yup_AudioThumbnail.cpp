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
AudioThumbnail::AudioThumbnail (std::shared_ptr<AudioPeakProfileCache> cacheToUse)
    : cache (cacheToUse ? cacheToUse : std::make_shared<AudioPeakProfileCache>())
{
    cache->addListener (this);
}

AudioThumbnail::~AudioThumbnail()
{
    cache->removeListener (this);
    retireSource();
    listeners.clear();
    masterReference.clear();
}

//==============================================================================
void AudioThumbnail::addListener (Listener* listener)
{
    listeners.add (listener);
}

void AudioThumbnail::removeListener (Listener* listener)
{
    listeners.remove (listener);
}

//==============================================================================
void AudioThumbnail::setSource (const AudioBuffer<float>* buffer, double newSampleRate)
{
    if (buffer != nullptr)
        setSource (*buffer, newSampleRate);
    else
        clear();
}

void AudioThumbnail::setSource (const AudioBuffer<float>& buffer, double newSampleRate)
{
    auto snapshot = std::make_shared<AudioBuffer<float>>();
    snapshot->makeCopyOf (buffer);
    requestPeakProfile (std::move (snapshot), nullptr, newSampleRate);
}

void AudioThumbnail::setSource (AudioBuffer<float>&& buffer, double newSampleRate)
{
    if (! buffer.ownsSampleData())
        return setSource (buffer, newSampleRate);

    requestPeakProfile (std::make_shared<AudioBuffer<float>> (std::move (buffer)), nullptr, newSampleRate);
}

void AudioThumbnail::setSource (std::unique_ptr<AudioFormatReader> reader, double newSampleRate)
{
    if (! reader || reader->numChannels <= 0 || reader->lengthInSamples <= 0 || reader->lengthInSamples > std::numeric_limits<int>::max())
        return clear();

    requestPeakProfile (nullptr, std::move (reader), newSampleRate);
}

void AudioThumbnail::retireSource()
{
    if (privateRequest)
        cache->cancelPendingRequests (currentCacheKey);

    privateRequest = false;
    currentProfile.reset();
    currentCacheKey.clear();
}

void AudioThumbnail::clear()
{
    retireSource();
    sampleRate = 0.0;
    totalSamples = 0;
    numChannels = 0;

    const WeakReference<AudioThumbnail> self (this);
    setProgressValue (0.0);
    setProgressVisible (false);
    if (self != nullptr)
        notifyThumbnailChanged();
}

//==============================================================================
std::shared_ptr<AudioPeakProfile> AudioThumbnail::getPeakProfile() const
{
    return currentProfile;
}

Range<double> AudioThumbnail::getClampedViewRange (Range<double> range) const
{
    return range.getIntersectionWith (Range<double> (0.0, static_cast<double> (totalSamples)));
}

//==============================================================================
void AudioThumbnail::paintChannel (Graphics& g,
                                   const Rectangle<float>& lane,
                                   int channelIndex,
                                   Range<double> sampleRange,
                                   float pixelWidth)
{
    if (! currentProfile || ! currentProfile->isValid())
        return;

    if (channelIndex < 0 || channelIndex >= numChannels)
        return;

    // Calculate how many pixels we'll actually draw
    const int pixelColumns = jmin (static_cast<int> (pixelWidth), static_cast<int> (lane.getWidth()));
    const int pixelRows = jmin (static_cast<int> (pixelWidth), static_cast<int> (lane.getHeight()));
    if (pixelColumns <= 0 || pixelRows <= 0)
        return;

    // Calculate zoom level and select best aggregation level
    const int numSamplesInRange = static_cast<int> (sampleRange.getLength());
    const float samplesPerPixel = static_cast<float> (numSamplesInRange) / static_cast<float> (pixelColumns);
    const int baseResolution = currentProfile->getBaseResolution();

    int bestLevel = 0;
    for (int i = 0; i < currentProfile->getNumAggregationLevels(); ++i)
    {
        const int factor = currentProfile->getAggregationFactor (i);
        const float samplesPerPeakAtLevel = static_cast<float> (baseResolution * factor);
        if (samplesPerPixel >= samplesPerPeakAtLevel * 2.0f)
            bestLevel = i;
        else
            break;
    }

    // Get peaks for selected level
    const auto& peaks = currentProfile->getChannelPeaks (channelIndex, bestLevel);
    const int64 peakBaseResolution = static_cast<int64> (currentProfile->getBaseResolution()) * currentProfile->getAggregationFactor (bestLevel);
    if (peakBaseResolution <= 0)
        return;

    // Calculate peak range
    const int64 availablePeaks = static_cast<int64> (jmin (peaks.minValues.size(), peaks.maxValues.size()));
    const int64 rangeStart = jmax (static_cast<int64> (0), static_cast<int64> (sampleRange.getStart()));
    const int64 rangeEnd = jmax (static_cast<int64> (0), static_cast<int64> (sampleRange.getEnd()));
    const int startPeak = static_cast<int> (jmin (availablePeaks, rangeStart / peakBaseResolution));
    const int endPeak = static_cast<int> (jmin (availablePeaks, (rangeEnd + peakBaseResolution - 1) / peakBaseResolution));

    if (endPeak <= startPeak)
        return;

    const int numPeaks = endPeak - startPeak;
    const float peaksPerPixelColumn = static_cast<float> (numPeaks) / static_cast<float> (pixelColumns);

    const float centerY = lane.getCenterY();
    const float amplitude = lane.getHeight() * 0.45f;
    const float minLineHeight = 1.0f;

    // Set fill color for drawing
    g.setFillColor (getChannelColor (channelIndex).withAlpha (0.9f));

    // Draw one vertical bar per pixel column, leaving out the ones outside what is being repainted
    const float x0 = lane.getX();
    const int firstColumn = static_cast<int> (x0);
    const auto repaintedArea = g.getClipPath().getBounds();

    int firstPixel = 0;
    int endPixel = pixelColumns;

    if (! repaintedArea.isEmpty())
    {
        firstPixel = jlimit (0, pixelColumns, static_cast<int> (std::floor (repaintedArea.getX())) - firstColumn);
        endPixel = jlimit (firstPixel, pixelColumns, static_cast<int> (std::ceil (repaintedArea.getRight())) - firstColumn);
    }

    for (int pixel = firstPixel; pixel < endPixel; ++pixel)
    {
        const int peakStart = startPeak + static_cast<int> (pixel * peaksPerPixelColumn);
        int peakEnd = startPeak + static_cast<int> ((pixel + 1) * peaksPerPixelColumn);

        // Ensure we always render at least one peak per pixel (fixes spiky appearance when zoomed in)
        if (peakEnd <= peakStart)
            peakEnd = peakStart + 1;

        // Aggregate all peaks for this pixel column
        float minValue = 0.0f;
        float maxValue = 0.0f;

        for (int p = peakStart; p < peakEnd && p < endPeak; ++p)
        {
            const size_t idx = static_cast<size_t> (p);
            minValue = jmin (minValue, peaks.minValues[idx]);
            maxValue = jmax (maxValue, peaks.maxValues[idx]);
        }

        // Convert to screen coordinates
        float top = centerY - maxValue * amplitude;
        float bottom = centerY - minValue * amplitude;

        // Clamp to lane bounds
        top = jlimit (lane.getY(), lane.getBottom(), top);
        bottom = jlimit (lane.getY(), lane.getBottom(), bottom);

        // Ensure correct order
        if (bottom < top)
            std::swap (top, bottom);

        // Ensure minimum line height
        const float height = jmax (minLineHeight, bottom - top);

        // Use integer coordinates to avoid antialiasing gaps
        const int x = firstColumn + pixel;
        const int y = static_cast<int> (top);
        const int h = static_cast<int> (height) + 1;

        // Draw filled rectangle (1 pixel wide vertical bar)
        g.fillRect (Rectangle<float> (static_cast<float> (x), static_cast<float> (y), 1.0f, static_cast<float> (h)));
    }
}

Color AudioThumbnail::getChannelColor (int channelIndex) const
{
    constexpr uint32 colors[] = {
        0xFF4A9EFF, // Blue
        0xFFFF6B6B, // Red
        0xFF4ECDC4, // Teal
        0xFFFFA07A, // Orange
        0xFF9B59B6, // Purple
        0xFF2ECC71, // Green
    };

    return Color (colors[std::abs (channelIndex % 6)]);
}

//==============================================================================
void AudioThumbnail::profileReady (const String& cacheKey, std::shared_ptr<AudioPeakProfile> profile)
{
    if (cacheKey == currentCacheKey)
    {
        const WeakReference<AudioThumbnail> self (this);
        currentProfile = std::move (profile);
        setProgressValue (currentProfile ? 1.0 : 0.0);
        setProgressVisible (false);
        if (self != nullptr)
            notifyThumbnailChanged();
    }
}

void AudioThumbnail::profileFailed (const String& cacheKey)
{
    profileReady (cacheKey, nullptr);
}

void AudioThumbnail::profileProgress (const String& cacheKey, double progress)
{
    if (cacheKey == currentCacheKey)
    {
        setProgressValue (progress);
        notifyThumbnailProgress();
    }
}

//==============================================================================
void AudioThumbnail::requestPeakProfile (std::shared_ptr<AudioBuffer<float>> buffer, std::shared_ptr<AudioFormatReader> reader, double newSampleRate)
{
    if (buffer && (buffer->getNumSamples() <= 0 || buffer->getNumChannels() <= 0))
        return clear();

    retireSource();
    sampleRate = reader && newSampleRate <= 0.0 ? reader->sampleRate : newSampleRate;
    totalSamples = reader ? static_cast<int> (reader->lengthInSamples) : buffer->getNumSamples();
    numChannels = reader ? reader->numChannels : buffer->getNumChannels();
    privateRequest = reader != nullptr;
    currentCacheKey = reader ? Uuid().toString() : AudioPeakProfileCache::generateCacheKey (*buffer, sampleRate);

    const auto baseRes = AudioPeakProfile::calculateOptimalBaseResolution (totalSamples);
    const auto build = [buffer, reader, baseRes] (const std::function<bool (double)>& progress)
    {
        auto profile = std::make_shared<AudioPeakProfile>();
        const auto factors = AudioPeakProfile::getDefaultAggregationFactors();
        const auto result = reader ? profile->buildFromReader (*reader, baseRes, factors, progress)
                                   : profile->buildFromBuffer (*buffer, baseRes, factors, progress);
        return result.wasOk() ? profile : nullptr;
    };

    const WeakReference<AudioThumbnail> self (this);
    const auto key = currentCacheKey;
    setProgressValue (0.0);
    setProgressVisible (true);
    if (self == nullptr || currentCacheKey != key)
        return;

    cache->request (key, build, true, ! privateRequest);
    if (self != nullptr && currentCacheKey == key)
        notifyThumbnailChanged();
}

void AudioThumbnail::setProgressVisible (bool shouldShow)
{
    if (progressVisible.load() != shouldShow)
    {
        progressVisible.store (shouldShow);
        notifyThumbnailProgress();
    }
}

void AudioThumbnail::setProgressValue (double newProgress)
{
    progressValue.store (jlimit (0.0, 1.0, newProgress));
}

void AudioThumbnail::notifyThumbnailChanged()
{
    listeners.call ([this] (Listener& l)
    {
        l.thumbnailChanged (*this);
    });
}

void AudioThumbnail::notifyThumbnailProgress()
{
    const double progress = progressValue.load();
    const bool visible = progressVisible.load();
    listeners.call ([this, progress, visible] (Listener& l)
    {
        l.thumbnailProgressChanged (*this, progress, visible);
    });
}

} // namespace yup

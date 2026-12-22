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
// AnimationPlayer

AnimationPlayer::AnimationPlayer (Animation animationToPlay)
    : animation (std::move (animationToPlay))
{
    framePosition = rangeStart();
}

void AnimationPlayer::setAnimation (Animation newAnimation)
{
    animation = std::move (newAnimation);
    stop();
}

const Animation& AnimationPlayer::getAnimation() const noexcept
{
    return animation;
}

//==============================================================================

void AnimationPlayer::play()
{
    playing = true;
}

void AnimationPlayer::pause()
{
    ++playbackRevision;
    playing = false;
}

void AnimationPlayer::stop()
{
    pause();
    framePosition = rangeStart();
    pingPongForward = true;
}

bool AnimationPlayer::isPlaying() const noexcept
{
    return playing;
}

//==============================================================================

void AnimationPlayer::seekToFrame (float frameNo)
{
    ++playbackRevision;
    framePosition = jlimit (rangeStart(), rangeEnd(), frameNo);
}

void AnimationPlayer::seekToProgress (float progress)
{
    const float start = rangeStart();
    const float end = rangeEnd();
    seekToFrame (start + jlimit (0.0f, 1.0f, progress) * (end - start));
}

//==============================================================================

float AnimationPlayer::currentFrame() const noexcept
{
    return framePosition;
}

float AnimationPlayer::currentProgress() const noexcept
{
    const float start = rangeStart();
    const float end = rangeEnd();
    if (end <= start)
        return 0.0f;
    return jlimit (0.0f, 1.0f, (framePosition - start) / (end - start));
}

//==============================================================================

void AnimationPlayer::setSpeed (float newSpeed)
{
    speed = jmax (0.0001f, newSpeed);
}

float AnimationPlayer::getSpeed() const noexcept
{
    return speed;
}

void AnimationPlayer::setLooping (bool shouldLoop)
{
    looping = shouldLoop;
}

bool AnimationPlayer::isLooping() const noexcept
{
    return looping;
}

void AnimationPlayer::setDirection (Direction newDirection)
{
    if (newDirection != direction)
    {
        ++playbackRevision;
        pingPongForward = true;
        if (newDirection == Direction::PingPong)
            clampFrame();
    }
    direction = newDirection;
}

AnimationPlayer::Direction AnimationPlayer::getDirection() const noexcept
{
    return direction;
}

void AnimationPlayer::setFrameRange (float startFrame, float endFrame)
{
    ++playbackRevision;
    firstFrame = jmin (startFrame, endFrame);
    lastFrame = jmax (startFrame, endFrame);
    clampFrame();
}

//==============================================================================

bool AnimationPlayer::advanceTime (float deltaSeconds)
{
    if (! playing || ! animation.isValid())
        return false;

    const double delta = deltaSeconds * animation.frameRate() * speed;
    if (! std::isfinite (delta) || delta <= 0.0)
        return false;

    const double start = rangeStart();
    const double end = rangeEnd();
    const double span = end - start;
    const float prevFrame = framePosition;
    double crossings = 0.0;
    bool ended = false;

    if (direction == Direction::PingPong && span > 0.0)
    {
        // Unfold the return leg onto the second half of a round trip.
        const double phase = pingPongForward ? framePosition - start : span + end - framePosition;
        const double next = phase + delta;
        ended = ! looping && next >= 2.0 * span;
        const double position = ended ? 0.0 : std::fmod (next, 2.0 * span);
        if (looping)
            crossings = std::floor (next / span) - (pingPongForward ? 0.0 : 1.0);
        pingPongForward = position < span;
        framePosition = static_cast<float> (pingPongForward ? start + position : end - (position - span));
    }
    else
    {
        const double duration = span + 1.0;
        const double offset = framePosition - start + (direction == Direction::Reverse ? -delta : delta);
        if (looping)
        {
            crossings = std::abs (std::floor (offset / duration));
            const double wrapped = std::fmod (offset, duration);
            framePosition = static_cast<float> (start + (wrapped < 0.0 ? wrapped + duration : wrapped));
        }
        else
        {
            ended = offset < 0.0 || offset >= duration;
            framePosition = static_cast<float> (ended ? (offset < 0.0 ? start : end) : start + offset);
        }
    }

    if (ended)
        playing = false;

    if ((ended && onPlaybackEnded) || (crossings > 0.0 && onLoopCompleted))
    {
        const WeakReference<AnimationPlayer> self (this);
        const auto revision = playbackRevision;
        auto& callback = ended ? onPlaybackEnded : onLoopCompleted;
        const double count = ended ? 1.0 : crossings;
        if (count >= static_cast<double> (std::numeric_limits<uint64>::max()))
        {
            jassertfalse;
            return false;
        }

        for (auto remaining = static_cast<uint64> (count); remaining > 0 && callback; --remaining)
        {
            callback();
            if (self == nullptr)
                return false;
            if (revision != playbackRevision || ! looping)
                break;
        }
    }

    const bool frameChanged = (framePosition != prevFrame);
    if (frameChanged && onFrameChanged)
        onFrameChanged (framePosition);

    return frameChanged;
}

void AnimationPlayer::render (Graphics& g, Rectangle<float> bounds, Fitting fitting, Justification justification) const
{
    animation.renderFrame (g, framePosition, bounds, fitting, justification, &renderResources);
}

//==============================================================================

void AnimationPlayer::clampFrame()
{
    framePosition = jlimit (rangeStart(), rangeEnd(), framePosition);
}

float AnimationPlayer::rangeStart() const noexcept
{
    if (! animation.isValid())
        return 0.0f;

    if (firstFrame != 0.0f || lastFrame != 0.0f)
        return firstFrame;

    if (const auto* comp = animation.getComposition())
        return comp->startFrame;

    return 0.0f;
}

float AnimationPlayer::rangeEnd() const noexcept
{
    if (! animation.isValid())
        return 0.0f;

    if (firstFrame != 0.0f || lastFrame != 0.0f)
        return lastFrame;

    if (const auto* comp = animation.getComposition())
        return jmax (comp->startFrame, comp->endFrame - 1.0f);

    return animation.totalFrames();
}

} // namespace yup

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

class GpuDevice;

//==============================================================================
/** RAII scope for a single GPU frame.

    GpuFrame wraps the ore begin/submit/wait frame lifecycle. Begin a frame with
    GpuFrame::begin(), encode one or more render passes into it (via
    GpuCanvas::beginRenderPass()), then submit() the recorded work. The frame
    owns the transient GPU resources (uniform buffers, texture views, samplers)
    created while encoding its passes, keeping them alive until submission
    completes or the frame is destroyed.

    The type is move-only stack RAII: the destructor submits the frame if it has
    not already been submitted, and hands its transient resources to the device
    to be freed once the GPU has moved on - so ending a frame never stalls the
    calling thread. Call waitForGPU() explicitly only when the CPU has to read
    the results back.

    @code
        auto frame = GpuFrame::begin (ctx);
        auto pass  = canvas->beginRenderPass (frame, { true, bg });
        pass.setPipeline (*pipeline);
        pass.draw (3);
        pass.finish();
        frame.submit();
    @endcode

    @see GpuCanvas, GpuRenderPass, GpuPipeline
*/
class YUP_API GpuFrame
{
public:
    //==============================================================================
    /** Begins a GPU frame on the given context.

        Returns an invalid frame (isValid() == false) if the context has no
        GPU context available on this backend, or the backend could not create
        the frame's command buffer.

        @param ctx  A GpuDevice with GPU context available.

        @returns A valid GpuFrame on success, or an invalid frame on failure.

        @warning Requires ctx.isGpuAvailable() (GPU context available on this backend).
    */
    static GpuFrame begin (GpuDevice::Ptr ctx);

    //==============================================================================
    /** Transfers the frame, including any passes still recording into it. */
    GpuFrame (GpuFrame&&) noexcept;

    /** Submits and retires the old frame, then transfers the source and its live passes. */
    GpuFrame& operator= (GpuFrame&&) noexcept;

    /** Destructor. Submits the frame if not already submitted, and retires its
        transient resources without blocking on the GPU. */
    ~GpuFrame();

    //==============================================================================
    /** Returns true if this frame holds a valid ore GPU context. */
    bool isValid() const noexcept;

    /** Submits all render passes recorded since begin().

        Idempotent: a second call is a no-op and returns false. Does not block
        the CPU, and neither does letting the frame go out of scope afterwards.

        @return true on success; false if invalid or already submitted.
    */
    bool submit();

    /** Submits the frame if it was not yet, blocks the calling thread until its
        GPU work has completed, then releases the transient resources held for it.

        Idempotent: a second call does not wait again and returns the same result,
        so the stall is only ever paid once.

        **Call this only when the CPU genuinely needs the results** - before a
        pixel or buffer readback, or before tearing down resources the frame
        referenced. It is a full pipeline stall, and letting the frame simply go
        out of scope is both cheaper and sufficient: the destructor submits and
        then hands the frame's texture views, uniform buffers and samplers to the
        device, which frees them once enough later frames have begun that the GPU
        cannot still be reading them.

        @returns Result::ok() once the frame's work completed, or why it failed:
                 it could not be submitted, or the GPU failed to execute it (only
                 Metal reports that). The failure is not reported again by
                 GpuDevice::takeGpuFailure(). Fails for an invalid frame.
    */
    Result waitForGPU();

    /** Returns the GPU outcome of this frame, to check later without blocking.

        Taking it makes this frame's failure reported through the returned status
        (and waitForGPU()) only, never through GpuDevice::takeGpuFailure(): a
        renderer that owns its frames checks them itself and is not confused by
        the failures of anybody else's.

        @returns The status, or an invalid one for an invalid frame.
    */
    GpuFrameStatus getStatus();

    /** Measures the GPU time of this frame, reported by GpuFrameStatus::getTimings()
        once the frame completed.

        Off by default, so frames that do not measure pay nothing. Only devices where
        GpuDevice::isFrameTimingAvailable() is true measure; on the others the timings
        stay unavailable. Call it before submit(): a frame already submitted keeps the
        setting it was submitted with.

        To measure scopes too, call it before the first pass of the frame: a scope is
        measured only when timing was on before its first pass began. A scope whose
        passes began earlier reports 0 milliseconds, unavailable.

        @param shouldMeasure  True to measure this frame.

        @see beginScope
    */
    void setTimingEnabled (bool shouldMeasure);

    /** Opens a named scope: the GPU time of the passes begun until it ends is reported
        as one GpuScopeTiming of the frame's timings.

        Scopes do not nest: opening one ends the scope already open. The same name may be
        opened several times, and is then reported once for each. Passes begun outside
        any scope are not attributed to one. A pass is attributed to the scope open when
        it began, so begin each scope's passes after opening it.

        Only measured on devices where GpuDevice::isScopeTimingAvailable() is true, in a
        frame that turned timing on before the scope's first pass (see setTimingEnabled()).
        A frame that does not measure only records the name.

        @code
            frame.setTimingEnabled (true);

            frame.beginScope ("shadows");
            renderShadows (frame);

            frame.beginScope ("lighting");
            renderLighting (frame);
            frame.endScope();
        @endcode

        @param name  The name the scope is reported with.

        @see GpuFrameTimings::scopes
    */
    void beginScope (StringRef name);

    /** Ends the open scope, if any: later passes are not attributed to a scope. */
    void endScope();

private:
    friend class GpuCanvas;
    friend class GpuTarget;
    friend class GpuRenderPass;
    friend class GpuComputePass;
    friend struct GpuFrameStatus::Block;

    GpuFrame() = default;

    struct Impl;
    Impl* getImpl() noexcept;
    const Impl* getImpl() const noexcept;

    static constexpr size_t ImplSizeBytes = 384;
    TypeErasedObject<ImplSizeBytes> impl;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GpuFrame)
};

} // namespace yup

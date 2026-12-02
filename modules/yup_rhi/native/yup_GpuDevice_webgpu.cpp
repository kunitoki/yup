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

#if YUP_EMSCRIPTEN && RIVE_WEBGPU
#include "rive/renderer/webgpu/render_context_webgpu_impl.hpp"
#include "rive/renderer/ore/ore_context.hpp"

#include <emscripten/emscripten.h>
#include <webgpu/webgpu.h>
#include <webgpu/webgpu_cpp.h>

#include <cstdio>
#include <memory>
#include <vector>

namespace yup
{

/** The command encoder a GpuFrame records into: its render passes through ore, its compute passes
    directly, so the GPU runs them in recording order and the frame is submitted once. */
struct FrameCommandsWebGPU
{
    /** Handed to ore, whose beginFrame() moves it out. Must stay the first member. */
    wgpu::CommandEncoder oreEncoder;

    wgpu::CommandEncoder encoder;
};

static_assert (std::is_standard_layout_v<FrameCommandsWebGPU>);

class GpuDeviceWebGPU : public GpuDevice
{
public:
    GpuDeviceWebGPU (Options options)
        : options (options)
    {
        device = wgpu::Device::Acquire (emscripten_webgpu_get_device());
        if (device == nullptr)
        {
            fprintf (stderr, "WebGPU: no device. Ensure Module.preinitializedWebGPUDevice is set before main().\n");
            return;
        }

        queue = device.GetQueue();

        // Set by the page shell when it had to fall back to a compatibility mode adapter
        contextOptions.compatibilityMode = EM_ASM_INT ({ return Module.webGPUCompatibilityMode ? 1 : 0; }) != 0;

        // emdawn's GetLimits() leaves the compatibility mode limits unfilled, so read the browser's device
        // limits directly. Browsers predating the limit fall back to the per-stage one, or none in compatibility mode
        maxFragmentStorageBuffers = EM_ASM_INT ({
            const limits = Module.preinitializedWebGPUDevice.limits;
            if (limits.maxStorageBuffersInFragmentStage !== undefined)
                return limits.maxStorageBuffersInFragmentStage;
            return $0 ? 0 : limits.maxStorageBuffersPerShaderStage;
        }, contextOptions.compatibilityMode ? 1 : 0);

        renderContext = rive::gpu::RenderContextWebGPUImpl::MakeContext (
            {}, device, queue, contextOptions);

        if (renderContext == nullptr)
        {
            fprintf (stderr, "WebGPU: failed to create a render context.\n");
            return;
        }

        oreContext = renderContext->static_impl_cast<rive::gpu::RenderContextWebGPUImpl>()->makeOreContext();
    }

    ~GpuDeviceWebGPU() override { releasePooledResources(); }

    GpuPlatform getPlatform() const noexcept override { return GpuPlatform::WebGPU; }

    bool isCompatibilityMode() const noexcept override { return contextOptions.compatibilityMode; }

    rive::gpu::RenderContext* getRenderContext() const override { return renderContext.get(); }

    rive::ore::Context* getGpuContext() const noexcept override { return oreContext.get(); }

    bool isComputeAvailable() const noexcept override { return true; }

    bool isFragmentStorageBufferAvailable() const noexcept override { return maxFragmentStorageBuffers > 0; }

    bool isDynamicUniformOffsetAvailable() const noexcept override { return true; }

    bool isStorageTextureAvailable() const noexcept override { return true; }

    /** Returns the native wgpu::Device for compute operations. */
    wgpu::Device getWgpuDevice() const noexcept { return device; }

    /** Returns the native wgpu::Queue for compute operations. */
    wgpu::Queue getWgpuQueue() const noexcept { return queue; }

    //==============================================================================

    ReferenceCountedObjectPtr<GpuBuffer> createBuffer (GpuBufferType type, const void* data, size_t byteSize) override
    {
        if (type == GpuBufferType::storage)
        {
            jassert (data != nullptr && byteSize > 0);
            if (data == nullptr || byteSize == 0)
                return nullptr;

            // WebGPU writes and binds storage buffers in multiples of 4 bytes
            jassert (byteSize % 4 == 0);
            if (byteSize % 4 != 0)
                return nullptr;

            wgpu::BufferDescriptor bufDesc {};
            bufDesc.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::CopySrc;
            bufDesc.size = byteSize;
            bufDesc.label = "GpuBuffer storage";

            wgpu::Buffer wgpuBuffer = device.CreateBuffer (&bufDesc);
            if (wgpuBuffer == nullptr)
                return nullptr;

            queue.WriteBuffer (wgpuBuffer, 0, data, byteSize);

            return GpuBuffer::createWithImpl (GpuBuffer::Impl { .type = type, .byteSize = byteSize, .webgpuStorageBuffer = std::move (wgpuBuffer) });
        }

        return GpuDevice::createBuffer (type, data, byteSize);
    }

    //==============================================================================

    bool updateBuffer (GpuBuffer::Ptr buffer, const void* data, size_t byteSize) override
    {
        if (buffer == nullptr || data == nullptr || byteSize == 0)
            return false;

        auto* impl = buffer->getImpl();
        if (impl == nullptr)
            return false;

        // For ore-backed buffers (vertex, index, uniform), delegate to base class.
        if (impl->webgpuStorageBuffer == nullptr)
            return GpuDevice::updateBuffer (buffer, data, byteSize);

        if (byteSize > buffer->getSizeInBytes())
            return false;

        queue.WriteBuffer (impl->webgpuStorageBuffer, 0, data, byteSize);
        return true;
    }

    //==============================================================================

    /** Pipelined readback: WebGPU buffer mapping resolves through the JavaScript
        event loop, so blocking here would need ASYNCIFY (which costs code size and
        runtime speed across the whole module). Each call instead consumes the
        oldest snapshot that has finished mapping and schedules a fresh one, so the
        result trails the GPU by a frame or two but never stalls. */
    bool readBuffer (GpuBuffer::Ptr buffer, void* dst, size_t dstSize) override
    {
        if (buffer == nullptr || dst == nullptr || dstSize == 0)
            return false;

        auto* impl = buffer->getImpl();
        if (impl == nullptr || impl->webgpuStorageBuffer == nullptr)
            return false;

        const auto byteSize = buffer->getSizeInBytes();
        if (dstSize < byteSize)
            return false;

        using ReadbackSlot = GpuBuffer::Impl::ReadbackSlot;

        if (impl->readbackUnavailable)
            return false;

        if (impl->readbackSlots.empty() && ! createReadbackSlots (*impl, byteSize))
        {
            // Retrying the same allocation on every frame would only spin.
            impl->readbackUnavailable = true;
            return false;
        }

        // Consume the oldest snapshot whose mapping has completed. Copies are
        // submitted to one queue and their promises resolve in order, so going
        // oldest-first hands the caller successive states rather than jumping
        // back and forth in time.
        ReadbackSlot* oldestMapped = nullptr;
        for (auto& slot : impl->readbackSlots)
        {
            if (slot->mapped && (oldestMapped == nullptr || slot->serial < oldestMapped->serial))
                oldestMapped = slot.get();
        }

        bool wroteSnapshot = false;

        if (oldestMapped != nullptr)
        {
            if (const void* mapped = oldestMapped->staging.GetConstMappedRange (0, byteSize))
            {
                memcpy (dst, mapped, byteSize);
                wroteSnapshot = true;
            }

            // Unmapping before the slot is reused is mandatory: a mapped buffer
            // cannot be a CopyBufferToBuffer destination.
            oldestMapped->staging.Unmap();
            oldestMapped->mapped = false;
        }

        scheduleReadback (*impl, byteSize);

        return wroteSnapshot;
    }

    //==============================================================================

    struct OffscreenContextSlot
    {
        std::unique_ptr<rive::gpu::RenderContext> renderContext;
        bool frameActive = false;
        bool leased = false;
    };

    struct OffscreenTargetWebGPU : public RenderableTarget
    {
        ~OffscreenTargetWebGPU() override
        {
            if (contextSlot != nullptr)
                contextSlot->leased = false;
        }

        int width = 0;
        int height = 0;
        rive::rcp<rive::gpu::RenderCanvas> renderCanvas;
        bool isRenderable = false;
        OffscreenContextSlot* contextSlot = nullptr;

        int getWidth() const noexcept override { return width; }

        int getHeight() const noexcept override { return height; }

        rive::gpu::RenderTarget* getRenderTarget() noexcept override
        {
            return renderCanvas != nullptr ? renderCanvas->renderTarget() : nullptr;
        }

        rive::gpu::RenderContext* getRenderContext() noexcept override
        {
            return contextSlot != nullptr ? contextSlot->renderContext.get() : nullptr;
        }

        rive::rcp<rive::gpu::RenderCanvas> getRenderCanvas() noexcept override
        {
            return renderCanvas;
        }

        rive::rcp<rive::gpu::Texture> adoptAsTexture() override
        {
            if (renderCanvas == nullptr)
                return nullptr;
            return renderCanvas->renderImage()->refTexture();
        }
    };

    std::unique_ptr<OffscreenTarget> createOffscreenTarget (int width, int height) override
    {
        return makeOffscreenTarget (width, height, false);
    }

    std::unique_ptr<RenderableTarget> createRenderableTarget (int width, int height) override
    {
        return makeOffscreenTarget (width, height, true);
    }

    void beginOffscreen (OffscreenTarget& baseTarget, const GpuFrameDescriptor& frameDesc) override
    {
        auto& target = static_cast<OffscreenTargetWebGPU&> (baseTarget);

        if (target.isRenderable && target.contextSlot == nullptr)
            target.contextSlot = acquireOffscreenContext();

        if (target.contextSlot == nullptr || target.contextSlot->frameActive)
            return;

        target.contextSlot->renderContext->beginFrame (toRiveFrameDescriptor (frameDesc));
        target.contextSlot->frameActive = true;
    }

    void endOffscreen (OffscreenTarget& baseTarget) override
    {
        auto& target = static_cast<OffscreenTargetWebGPU&> (baseTarget);
        auto* slot = std::exchange (target.contextSlot, nullptr);

        if (slot == nullptr || ! slot->frameActive)
            return;

        wgpu::CommandEncoder encoder = device.CreateCommandEncoder();

        slot->renderContext->flush ({ .renderTarget = target.getRenderTarget(),
                                      .externalCommandBuffer = encoder.Get() });

        wgpu::CommandBuffer commands = encoder.Finish();
        queue.Submit (1, &commands);

        slot->frameActive = false;
        slot->leased = false;
    }

    bool clearOffscreen (OffscreenTarget& baseTarget, GpuColor color) override
    {
        auto& target = static_cast<OffscreenTargetWebGPU&> (baseTarget);

        auto* renderTarget = static_cast<rive::gpu::RenderTargetWebGPU*> (target.getRenderTarget());
        if (renderTarget == nullptr)
            return false;

        wgpu::RenderPassColorAttachment attachment {};
        attachment.view = renderTarget->targetTextureView();
        attachment.loadOp = wgpu::LoadOp::Clear;
        attachment.storeOp = wgpu::StoreOp::Store;
        attachment.clearValue = { color.red, color.green, color.blue, color.alpha };

        wgpu::RenderPassDescriptor descriptor {};
        descriptor.colorAttachmentCount = 1;
        descriptor.colorAttachments = std::addressof (attachment);

        // A pass with no draws still performs the attachment's load operation.
        auto encoder = device.CreateCommandEncoder();
        auto pass = encoder.BeginRenderPass (std::addressof (descriptor));
        pass.End();

        auto commands = encoder.Finish();
        queue.Submit (1, std::addressof (commands));

        return true;
    }

    bool readOffscreenPixels (OffscreenTarget&, void*, size_t) override
    {
        return false; // GPU-to-CPU buffer mapping is async-only on the web.
    }

    //==============================================================================

    void* beginFrameCommands (uint64_t) override
    {
        wgpu::CommandEncoderDescriptor encoderDesc {};
        encoderDesc.label = "GpuFrame";

        auto frameCommands = std::make_unique<FrameCommandsWebGPU>();
        frameCommands->encoder = device.CreateCommandEncoder (&encoderDesc);
        if (frameCommands->encoder == nullptr)
            return nullptr;

        frameCommands->oreEncoder = frameCommands->encoder;
        return frameCommands.release();
    }

    Result submitFrameCommands (void* commandBuffer) override
    {
        auto* frameCommands = static_cast<FrameCommandsWebGPU*> (commandBuffer);
        if (frameCommands == nullptr || frameCommands->encoder == nullptr)
            return Result::ok();

        auto commands = std::exchange (frameCommands->encoder, nullptr).Finish();
        if (commands == nullptr)
            return Result::fail ("WebGPU: the frame commands could not be finished");

        queue.Submit (1, std::addressof (commands));
        return Result::ok();
    }

    void releaseFrameCommands (void* commandBuffer) override
    {
        delete static_cast<FrameCommandsWebGPU*> (commandBuffer);
    }

private:
    /** Allocates the ring of staging buffers used by readBuffer(). */
    bool createReadbackSlots (GpuBuffer::Impl& impl, size_t byteSize)
    {
        wgpu::BufferDescriptor stagingDesc {};
        stagingDesc.usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst;
        stagingDesc.size = byteSize;
        stagingDesc.label = "GpuBuffer readback staging";

        for (size_t i = 0; i < GpuBuffer::Impl::numReadbackSlots; ++i)
        {
            auto slot = std::make_shared<GpuBuffer::Impl::ReadbackSlot>();
            slot->staging = device.CreateBuffer (&stagingDesc);

            if (slot->staging == nullptr)
            {
                impl.readbackSlots.clear();
                return false;
            }

            impl.readbackSlots.push_back (std::move (slot));
        }

        return true;
    }

    /** Copies the storage buffer into the first free staging slot and starts mapping it. */
    void scheduleReadback (GpuBuffer::Impl& impl, size_t byteSize)
    {
        std::shared_ptr<GpuBuffer::Impl::ReadbackSlot> freeSlot;

        for (const auto& slot : impl.readbackSlots)
        {
            if (! slot->mapPending && ! slot->mapped)
            {
                freeSlot = slot;
                break;
            }
        }

        if (freeSlot == nullptr)
            return;

        wgpu::CommandEncoderDescriptor encDesc {};
        encDesc.label = "GpuBuffer readback copy";
        wgpu::CommandEncoder encoder = device.CreateCommandEncoder (&encDesc);
        if (encoder == nullptr)
            return;

        encoder.CopyBufferToBuffer (impl.webgpuStorageBuffer, 0, freeSlot->staging, 0, byteSize);

        wgpu::CommandBuffer commands = encoder.Finish();
        if (commands == nullptr)
            return;

        queue.Submit (1, &commands);

        freeSlot->serial = impl.nextReadbackSerial++;
        freeSlot->mapPending = true;

        // AllowSpontaneous is what makes this work without a pump: the callback
        // is invoked straight from the JavaScript promise resolution, between
        // main-loop ticks. AllowProcessEvents would instead sit in a queue until
        // someone called wgpuInstanceProcessEvents(), and never complete here.
        //
        // The callback owns a strong reference to its slot, so the slot and its
        // staging buffer stay alive even if the GpuBuffer is released while the
        // mapping is still in flight.
        WGPUBufferMapCallbackInfo callbackInfo = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        callbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
        callbackInfo.callback = [] (WGPUMapAsyncStatus status, WGPUStringView, void* userdata1, void*)
        {
            std::unique_ptr<std::shared_ptr<GpuBuffer::Impl::ReadbackSlot>> owned {
                static_cast<std::shared_ptr<GpuBuffer::Impl::ReadbackSlot>*> (userdata1)
            };

            (*owned)->mapPending = false;

            // A failed or aborted mapping leaves the slot free to retry.
            (*owned)->mapped = status == WGPUMapAsyncStatus_Success;
        };
        callbackInfo.userdata1 = new std::shared_ptr<GpuBuffer::Impl::ReadbackSlot> (freeSlot);

        wgpuBufferMapAsync (freeSlot->staging.Get(), WGPUMapMode_Read, 0, byteSize, callbackInfo);
    }

    std::unique_ptr<OffscreenTargetWebGPU> makeOffscreenTarget (int width, int height, bool isRenderable)
    {
        if (width <= 0 || height <= 0 || renderContext == nullptr)
            return nullptr;

        auto target = std::make_unique<OffscreenTargetWebGPU>();
        target->width = width;
        target->height = height;
        target->isRenderable = isRenderable;
        target->renderCanvas = renderContext->makeRenderCanvas (static_cast<uint32_t> (width),
                                                                static_cast<uint32_t> (height));
        if (target->renderCanvas == nullptr)
            return nullptr;

        return target;
    }

    void releaseUnusedOffscreenContexts (GpuUnusedResources resources) override
    {
        releaseIdleOffscreenContexts (offscreenContextPool, resources, [] (const auto& slot)
        {
            return ! slot->leased;
        });
    }

    OffscreenContextSlot* acquireOffscreenContext()
    {
        for (const auto& slot : offscreenContextPool)
        {
            if (! slot->leased)
            {
                slot->leased = true;
                return slot.get();
            }
        }

        auto slot = std::make_unique<OffscreenContextSlot>();
        slot->renderContext = rive::gpu::RenderContextWebGPUImpl::MakeContext (
            {}, device, queue, contextOptions);
        if (slot->renderContext == nullptr)
            return nullptr;

        slot->leased = true;

        auto* result = slot.get();
        offscreenContextPool.push_back (std::move (slot));
        return result;
    }

    Options options;
    wgpu::Device device;
    wgpu::Queue queue;
    rive::gpu::RenderContextWebGPUImpl::ContextOptions contextOptions;
    int maxFragmentStorageBuffers = 0;
    std::unique_ptr<rive::gpu::RenderContext> renderContext;
    std::vector<std::unique_ptr<OffscreenContextSlot>> offscreenContextPool;
    std::unique_ptr<rive::ore::Context> oreContext;
};

//==============================================================================

std::unique_ptr<GpuDevice> yup_constructWebGPUGpuDevice (GpuDevice::Options options)
{
    return std::make_unique<GpuDeviceWebGPU> (options);
}

bool yup_isWebGPUGpuDeviceSupported()
{
    // The page requests the device before main() runs and leaves none when the browser has no WebGPU
    static const bool hasDevice = MAIN_THREAD_EM_ASM_INT ({ return Module.preinitializedWebGPUDevice ? 1 : 0; }) != 0;
    return hasDevice;
}

} // namespace yup
#endif

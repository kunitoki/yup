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

#if YUP_RIVE_USE_VULKAN

namespace yup
{

namespace
{

//==============================================================================

/** Returns vkGetInstanceProcAddr from the system Vulkan loader, opened once for the
    process and never closed, or nullptr when there is no loader. */
PFN_vkGetInstanceProcAddr getSystemInstanceProcAddr()
{
    static const auto getInstanceProcAddr = []() -> PFN_vkGetInstanceProcAddr
    {
        const char* const names[] = {
#if YUP_WINDOWS
            "vulkan-1.dll",
#elif YUP_APPLE
            "libvulkan.1.dylib",
            "libvulkan.dylib",
            "libMoltenVK.dylib",
#else
            "libvulkan.so.1",
            "libvulkan.so",
#endif
        };

        for (const auto* name : names)
        {
            DynamicLibrary vulkanLibrary;

            if (! vulkanLibrary.open (name))
                continue;

            if (auto* function = vulkanLibrary.getFunction ("vkGetInstanceProcAddr"))
            {
                vulkanLibrary.release();
                return reinterpret_cast<PFN_vkGetInstanceProcAddr> (function);
            }
        }

        return nullptr;
    }();

    return getInstanceProcAddr;
}

VulkanDevice::Options toVulkanDeviceOptions (const GpuDevice::Options& options)
{
    VulkanDevice::Options result;
    result.getInstanceProcAddr = options.vulkan.getInstanceProcAddr != nullptr
                                   ? reinterpret_cast<PFN_vkGetInstanceProcAddr> (options.vulkan.getInstanceProcAddr)
                                   : getSystemInstanceProcAddr();
    result.instanceExtensions = options.vulkan.instanceExtensions;

    if (options.vulkan.presentationSupport)
    {
        result.presentationSupport = [support = options.vulkan.presentationSupport] (VkInstance instance, VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex)
        {
            return support (instance, physicalDevice, queueFamilyIndex);
        };
    }

#if YUP_DEBUG
    result.enableValidation = true;
#endif

    return result;
}

} // namespace

//==============================================================================
/** The Vulkan GpuDevice.

    Owns the VulkanDevice, the Rive render contexts and the ore context. Every
    submission goes through the VulkanDevice command ring, taking its generation
    from the GpuDevice frame counter, so Rive and ore share one monotonic frame
    number and a fence-derived safe frame number.

    Entry points that may run off the render thread go through
    Options::contextActivator and the device lock, so they serialize with a frame
    in progress. GpuFrames, like the ore context, are used from one thread at a time.
*/
class GpuDeviceVulkan : public GpuDevice
{
public:
    GpuDeviceVulkan (Options optionsToUse, std::unique_ptr<VulkanDevice> device)
        : options (std::move (optionsToUse))
        , vulkanDevice (std::move (device))
    {
        vulkanDevice->setFrameClock ([this]
                                     {
            return beginFrameGeneration();
        });

        // Every render context has its own resource manager, and a resource drawn by one may be
        // released by another, so they all count frames on the device clock: each release is
        // then tagged with a generation no earlier than the last work that used it
        vulkanDevice->setFrameObserver ([this] (uint64_t generation, uint64_t safeGeneration)
                                        {
            advanceResourceManagers (generation, safeGeneration);
        });

        // Frames complete as their fences are polled, which a waiter on their status does itself
        setFrameWaiter ([device = vulkanDevice.get()] (uint64_t generation)
                        {
            device->waitForGeneration (generation);
        });

        const ScopedLock sl (vulkanDevice->getLock());

        renderContext = makeRenderContext();
        if (renderContext == nullptr)
            return;

        // The ore context shares the main render context's resource manager, which is what
        // lets Rive and ore advance one frame number
        vulkanContext = rive::ref_rcp (renderContext->static_impl_cast<rive::gpu::RenderContextVulkanImpl>()->vulkanContext());
        oreContext = rive::ore::ContextVulkan::Make (vulkanContext);

        if (vulkanDevice->getTimestampPeriod() > 0.0)
            timestampPools = std::make_shared<TimestampQueryPools> (*vulkanDevice);
    }

    ~GpuDeviceVulkan() override
    {
        setFrameWaiter (nullptr);

        const ScopedLock sl (vulkanDevice->getLock());

        vulkanDevice->waitIdle();

        // Every submitted frame completed, so its queries went back to the pools
        recordingFrames.clear();
        timestampPools.reset();

        releasePooledResources();

        oreContext.reset();
        offscreenContextPool.clear();
        vulkanContext = nullptr;
        renderContext.reset();

        vulkanDevice->setFrameClock (nullptr);
        vulkanDevice->setFrameObserver (nullptr);
    }

    bool isValid() const noexcept { return renderContext != nullptr && oreContext != nullptr; }

    /** The instance, device, queue and command ring. */
    VulkanDevice& getVulkanDevice() const noexcept { return *vulkanDevice; }

    /** The Rive Vulkan context of the main render context, which the ore context shares. */
    rive::gpu::VulkanContext& getVulkanContext() const noexcept { return *vulkanContext; }

    //==============================================================================

    GpuPlatform getPlatform() const noexcept override { return GpuPlatform::Vulkan; }

    rive::gpu::RenderContext* getRenderContext() const override { return renderContext.get(); }

    rive::ore::Context* getGpuContext() const noexcept override { return oreContext.get(); }

    void* getNativeDevice() const noexcept override { return vulkanDevice.get(); }

    void* getNativeCommandQueue() const noexcept override { return vulkanDevice->getQueue(); }

    bool isComputeAvailable() const noexcept override { return true; }

    bool isFragmentStorageBufferAvailable() const noexcept override { return true; }

    bool isDynamicUniformOffsetAvailable() const noexcept override { return true; }

    bool isStorageTextureAvailable() const noexcept override { return true; }

    bool isDeviceLost() const noexcept override { return vulkanDevice->isDeviceLost(); }

    bool isFrameTimingAvailable() const noexcept override { return timestampPools != nullptr; }

    bool isScopeTimingAvailable() const noexcept override { return timestampPools != nullptr; }

    void setScopeSampleCapacityForTesting (int samples) override { scopeSampleCapacity = samples; }

    void runOnGraphicsContext (const std::function<void()>& fn) const override
    {
        withDevice ([&]
                    {
            fn();
        });
    }

    //==============================================================================

    ReferenceCountedObjectPtr<GpuBuffer> createBuffer (GpuBufferType type, const void* data, size_t byteSize) override
    {
        if (type != GpuBufferType::storage)
        {
            return withDevice ([&]
                               {
                return GpuDevice::createBuffer (type, data, byteSize);
            });
        }

        jassert (data != nullptr && byteSize > 0);
        if (data == nullptr || byteSize == 0)
            return nullptr;

        return withDevice ([&]() -> ReferenceCountedObjectPtr<GpuBuffer>
                           {
            VkBufferCreateInfo bufferInfo {};
            bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            bufferInfo.size = static_cast<VkDeviceSize> (byteSize);
            bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;

            // Host visible, so reads and updates map it directly instead of staging through a copy
            auto buffer = vulkanContext->makeBuffer (bufferInfo, rive::gpu::vkutil::Mappability::readWrite);
            if (buffer == nullptr || ! buffer->hasContents())
                return nullptr;

            std::memcpy (buffer->contents(), data, byteSize);
            buffer->flushContents();

            return GpuBuffer::createWithImpl (GpuBuffer::Impl { .type = type, .byteSize = byteSize, .vkStorageBuffer = { std::move (buffer), this } });
        });
    }

    bool readBuffer (GpuBuffer::Ptr buffer, void* dst, size_t dstSize) override
    {
        if (buffer == nullptr || dst == nullptr)
            return false;

        auto* impl = buffer->getImpl();
        if (impl == nullptr || impl->vkStorageBuffer.buffer == nullptr)
            return false;

        const auto byteSize = buffer->getSizeInBytes();
        if (dstSize < byteSize)
            return false;

        return withDevice ([&]
                           {
            const auto& storageBuffer = impl->vkStorageBuffer;

            // The pass or frame that last used the buffer must be submitted before reading it
            const auto stillRecording = vulkanDevice->isRecording (storageBuffer.lastUseCommands, storageBuffer.lastUseGeneration);
            jassert (! stillRecording);
            if (stillRecording)
                return false;

            // Compute passes end with a barrier making shader writes visible to the host,
            // waiting for the last one that used the buffer makes them available
            vulkanDevice->waitForCommands (storageBuffer.lastUseCommands, storageBuffer.lastUseGeneration);

            auto& storage = *impl->vkStorageBuffer.buffer;
            storage.invalidateContents();
            std::memcpy (dst, storage.contents(), byteSize);
            return true;
        });
    }

    bool updateBuffer (GpuBuffer::Ptr buffer, const void* data, size_t byteSize) override
    {
        if (buffer == nullptr || data == nullptr || byteSize == 0)
            return false;

        auto* impl = buffer->getImpl();
        if (impl == nullptr)
            return false;

        if (impl->vkStorageBuffer.buffer == nullptr)
        {
            return withDevice ([&]
                               {
                return GpuDevice::updateBuffer (buffer, data, byteSize);
            });
        }

        if (byteSize > buffer->getSizeInBytes())
            return false;

        return withDevice ([&]
                           {
            // A dispatch still executing may read the previous contents
            vulkanDevice->waitForCommands (impl->vkStorageBuffer.lastUseCommands, impl->vkStorageBuffer.lastUseGeneration);

            auto& storage = *impl->vkStorageBuffer.buffer;
            std::memcpy (storage.contents(), data, byteSize);
            storage.flushContents (static_cast<VkDeviceSize> (byteSize));
            return true;
        });
    }

    //==============================================================================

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
        withDevice ([&]
                    {
            auto& target = static_cast<OffscreenTargetVulkan&> (baseTarget);

            if (target.isRenderable && target.contextSlot == nullptr)
                target.contextSlot = acquireOffscreenContext();

            if (target.contextSlot == nullptr || target.contextSlot->frameActive)
                return;

            target.contextSlot->renderContext->beginFrame (toRiveFrameDescriptor (frameDesc));
            target.contextSlot->frameActive = true;
        });
    }

    void endOffscreen (OffscreenTarget& baseTarget) override
    {
        withDevice ([&]
                    {
            auto& target = static_cast<OffscreenTargetVulkan&> (baseTarget);
            auto* slot = std::exchange (target.contextSlot, nullptr);

            if (slot == nullptr || ! slot->frameActive)
                return;

            slot->frameActive = false;
            slot->leased = false;

            // The generation is taken now, at flush time, so frames nested in the paint
            // that opened this one keep the frame numbers increasing
            const auto commands = vulkanDevice->beginCommands();
            jassert (commands.isValid());
            if (! commands.isValid())
                return;

            slot->renderContext->flush ({ .renderTarget = target.getRenderTarget(),
                                          .externalCommandBuffer = commands.commandBuffer,
                                          .currentFrameNumber = commands.frameNumber,
                                          .safeFrameNumber = commands.safeFrameNumber });

            vulkanDevice->submitCommands (commands.commandBuffer);
        });
    }

    bool clearOffscreen (OffscreenTarget& baseTarget, GpuColor color) override
    {
        return withDevice ([&]
                           {
            auto& target = static_cast<OffscreenTargetVulkan&> (baseTarget);

            auto* renderTarget = static_cast<rive::gpu::RenderTargetVulkan*> (target.getRenderTarget());
            if (renderTarget == nullptr)
                return false;

            const auto commands = vulkanDevice->beginCommands();
            if (! commands.isValid())
                return false;

            const VkImage image = renderTarget->accessTargetImage (commands.commandBuffer,
                                                                   { VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL },
                                                                   rive::gpu::vkutil::ImageAccessAction::invalidateContents);

            VkClearColorValue clearValue {};
            clearValue.float32[0] = color.red;
            clearValue.float32[1] = color.green;
            clearValue.float32[2] = color.blue;
            clearValue.float32[3] = color.alpha;

            VkImageSubresourceRange range {};
            range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            range.levelCount = 1;
            range.layerCount = 1;

            vulkanDevice->getFunctions().CmdClearColorImage (commands.commandBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clearValue, 1, &range);

            return vulkanDevice->submitCommands (commands.commandBuffer);
        });
    }

    bool readOffscreenPixels (OffscreenTarget& baseTarget, void* dst, size_t dstSize) override
    {
        auto& target = static_cast<OffscreenTargetVulkan&> (baseTarget);

        auto* renderTarget = static_cast<rive::gpu::RenderTargetVulkan*> (target.getRenderTarget());
        if (renderTarget == nullptr || dst == nullptr)
            return false;

        const auto width = static_cast<uint32_t> (target.width);
        const auto height = static_cast<uint32_t> (target.height);
        const size_t byteSize = static_cast<size_t> (width) * height * 4u;
        if (dstSize < byteSize)
            return false;

        return withDevice ([&]
                           {
            if (target.readbackBuffer == nullptr || target.readbackBuffer->info().size < byteSize)
            {
                VkBufferCreateInfo bufferInfo {};
                bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                bufferInfo.size = static_cast<VkDeviceSize> (byteSize);
                bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;

                target.readbackBuffer = vulkanContext->makeBuffer (bufferInfo, rive::gpu::vkutil::Mappability::readWrite);
            }

            if (target.readbackBuffer == nullptr || ! target.readbackBuffer->hasContents())
                return false;

            const auto commands = vulkanDevice->beginCommands();
            if (! commands.isValid())
                return false;

            const VkImage image = renderTarget->accessTargetImage (commands.commandBuffer,
                                                                   { VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL });

            VkBufferImageCopy region {};
            region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.layerCount = 1;
            region.imageExtent = { width, height, 1 };

            vulkanDevice->getFunctions().CmdCopyImageToBuffer (commands.commandBuffer,
                                                               image,
                                                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                                               *target.readbackBuffer,
                                                               1,
                                                               &region);

            VkBufferMemoryBarrier toHost {};
            toHost.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
            toHost.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toHost.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            toHost.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toHost.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toHost.buffer = *target.readbackBuffer;
            toHost.size = VK_WHOLE_SIZE;

            vulkanContext->bufferMemoryBarrier (commands.commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, toHost);

            if (! vulkanDevice->submitCommands (commands.commandBuffer))
                return false;

            vulkanDevice->waitForCommands (commands.commandBuffer);

            // Canvases are RGBA8 and Vulkan's origin is the top left, rows are already in order
            target.readbackBuffer->invalidateContents();
            std::memcpy (dst, target.readbackBuffer->contents(), byteSize);
            return true;
        });
    }

protected:
    //==============================================================================

    uint64_t getSafeFrameGeneration() const noexcept override
    {
        return vulkanDevice->getSafeFrameNumber (getCurrentFrameGeneration());
    }

    uint64_t getReleasableFrameGeneration() const noexcept override
    {
        return vulkanDevice->isIdle() ? getCurrentFrameGeneration() : getSafeFrameGeneration();
    }

    void* beginFrameCommands (uint64_t generation) override
    {
        const ScopedLock sl (vulkanDevice->getLock());

        auto commandBuffer = vulkanDevice->beginCommands (generation);
        if (commandBuffer == VK_NULL_HANDLE)
            return nullptr;

        // A frame that never submitted left its command buffer recording: its queries are dropped
        recordingFrames.erase (commandBuffer);

        // Every frame stamps its start, as whether it measures is only known once it is recorded
        if (timestampPools != nullptr)
        {
            if (const auto queryPool = timestampPools->acquire(); queryPool != VK_NULL_HANDLE)
            {
                auto queries = std::make_shared<FrameQueriesVulkan> (*vulkanDevice, timestampPools, queryPool, commandBuffer);
                queries->begin();
                recordingFrames.emplace (commandBuffer, std::move (queries));
            }
        }

        return commandBuffer;
    }

    Result submitFrameCommands (void* commandBuffer) override
    {
        if (commandBuffer != nullptr && ! vulkanDevice->submitCommands (static_cast<VkCommandBuffer> (commandBuffer)))
            return Result::fail (vulkanDevice->isDeviceLost() ? "The Vulkan device was lost" : "The frame could not be submitted");

        return Result::ok();
    }

    bool reportsFrameCompletion() const noexcept override { return true; }

    Result submitFrame (void* commandBuffer, uint64_t generation, std::shared_ptr<ScopeSampler>, bool measuresScopes) override
    {
        const auto completeFrame = getFrameCompletion();

        if (commandBuffer == nullptr)
        {
            completeFrame (generation, Result::ok());
            return Result::ok();
        }

        const auto frameCommands = static_cast<VkCommandBuffer> (commandBuffer);
        const auto timeline = getScopeTimeline();
        const auto sequence = timeline->commit();

        // Held across the submission and the handler, so the ring cannot reuse the command
        // buffer for another frame in between
        const ScopedLock sl (vulkanDevice->getLock());

        std::shared_ptr<FrameQueriesVulkan> queries;
        if (const auto found = recordingFrames.find (frameCommands); found != recordingFrames.end())
        {
            queries = std::move (found->second);
            recordingFrames.erase (found);
            queries->finish();
        }

        if (auto submitted = submitFrameCommands (commandBuffer); submitted.failed())
            return submitted;

        // Runs once the fence signalled, or at once for a lost device whose fences never will
        vulkanDevice->runWhenComplete (frameCommands, [completeFrame, generation, queries, measuresScopes, timeline, sequence, device = vulkanDevice.get()]
        {
            if (device->isDeviceLost())
            {
                completeFrame (generation, Result::fail ("The Vulkan device was lost"));
                return;
            }

            completeFrame (generation, Result::ok(), queries != nullptr ? queries->resolve (*timeline, sequence, measuresScopes) : GpuFrameTimings {});
        });

        return Result::ok();
    }

    std::shared_ptr<ScopeSampler> createScopeSampler (rive::ore::Context&, void* commandBuffer) override
    {
        const ScopedLock sl (vulkanDevice->getLock());

        const auto found = recordingFrames.find (static_cast<VkCommandBuffer> (commandBuffer));
        if (found == recordingFrames.end())
            return nullptr;

        found->second->startSampling (scopeSampleCapacity);
        getScopeTimeline()->activate();
        return found->second;
    }

    Result waitFrameCommands (void* commandBuffer) override
    {
        if (commandBuffer != nullptr)
            vulkanDevice->waitForCommands (static_cast<VkCommandBuffer> (commandBuffer));

        if (vulkanDevice->isDeviceLost())
            return Result::fail ("The Vulkan device was lost");

        return Result::ok();
    }

private:
    //==============================================================================
    /** Recycles the timestamp query pools of the frames in flight, creating at most maxPools. */
    class TimestampQueryPools
    {
    public:
        /** Two queries for the frame, then two for each pass. */
        static constexpr uint32_t queriesPerPool = 512;
        static constexpr size_t maxPools = 16;

        explicit TimestampQueryPools (VulkanDevice& deviceToUse)
            : vulkanDevice (deviceToUse)
        {
        }

        ~TimestampQueryPools()
        {
            jassert (spare.size() == created);

            for (const auto queryPool : spare)
                vulkanDevice.getFunctions().DestroyQueryPool (vulkanDevice.getDevice(), queryPool, nullptr);
        }

        /** Returns a pool of queriesPerPool timestamp queries, or VK_NULL_HANDLE when maxPools are in flight. */
        VkQueryPool acquire()
        {
            const ScopedLock sl (lock);

            if (! spare.empty())
            {
                const auto queryPool = spare.back();
                spare.pop_back();
                return queryPool;
            }

            if (created >= maxPools)
                return VK_NULL_HANDLE;

            VkQueryPoolCreateInfo info {};
            info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
            info.queryType = VK_QUERY_TYPE_TIMESTAMP;
            info.queryCount = queriesPerPool;

            VkQueryPool queryPool = VK_NULL_HANDLE;
            if (vulkanDevice.getFunctions().CreateQueryPool (vulkanDevice.getDevice(), &info, nullptr, &queryPool) != VK_SUCCESS)
                return VK_NULL_HANDLE;

            ++created;
            return queryPool;
        }

        /** Hands back a pool whose frame completed. */
        void release (VkQueryPool queryPool)
        {
            const ScopedLock sl (lock);
            spare.push_back (queryPool);
        }

    private:
        VulkanDevice& vulkanDevice;
        CriticalSection lock;
        std::vector<VkQueryPool> spare;
        size_t created = 0;
    };

    //==============================================================================
    /** Stamps the GPU timestamps of one frame into its command buffer, and attributes them to its
        scopes once it completed.

        The frame takes a stamp when it begins and when it is submitted. Once it measures its
        scopes, every pass takes one right before it opens and one at the next pass boundary,
        or at submission. Each stamp waits for every command before it (bottom of pipe), so a
        pass spans the GPU time from the end of the work before it to the end of its own.
    */
    class FrameQueriesVulkan final : public ScopeSampler
    {
    public:
        FrameQueriesVulkan (VulkanDevice& deviceToUse, std::shared_ptr<TimestampQueryPools> poolsToUse, VkQueryPool queryPoolToUse, VkCommandBuffer commandBufferToUse)
            : vulkanDevice (deviceToUse)
            , pools (std::move (poolsToUse))
            , queryPool (queryPoolToUse)
            , commandBuffer (commandBufferToUse)
        {
        }

        ~FrameQueriesVulkan() override
        {
            pools->release (queryPool);
        }

        /** Resets the queries and stamps the start of the frame. */
        void begin()
        {
            vulkanDevice.getFunctions().CmdResetQueryPool (commandBuffer, queryPool, 0, TimestampQueryPools::queriesPerPool);
            stamp (frameStartQuery);
        }

        /** Starts sampling the passes, at most @p maxQueries queries of them, or as many as fit when 0. */
        void startSampling (int maxQueries)
        {
            if (sampling)
                return;

            sampling = true;
            passCapacity = maxQueries > 0 ? jmin (static_cast<uint32_t> (maxQueries), maxPassQueries) : maxPassQueries;
            passes.reserve (64);
        }

        /** Stamps the end of the last pass and of the frame, right before it is submitted. */
        void finish()
        {
            closeOpenPass();
            stamp (frameEndQuery);
        }

        void beginRenderPass (int scopeIndex) override { beginPass (scopeIndex); }

        void endRenderPass() override {}

        void* beginComputePass (int scopeIndex) override
        {
            beginPass (scopeIndex);
            return nullptr;
        }

        void endComputePass (bool sampled) override
        {
            if (! sampled && ! passes.empty())
                passes.back().sampled = false;
        }

        std::vector<GpuScopeTiming> resolveScopes (ScopeTimeline& timeline, uint64 sequence) const override
        {
            return resolve (timeline, sequence, true).scopes;
        }

        /** Reads the stamps of the completed frame without waiting: its fence signalled, so they are
            all written. Lists the scopes only when @p measuresScopes, and moves @p timeline to where
            the frame's work ended. */
        GpuFrameTimings resolve (ScopeTimeline& timeline, uint64 sequence, bool measuresScopes) const
        {
            GpuFrameTimings timings;

            const auto queryCount = firstPassQuery + usedPassQueries;
            std::vector<uint64_t> stamps (queryCount);

            if (vulkanDevice.getFunctions().GetQueryPoolResults (vulkanDevice.getDevice(),
                                                                 queryPool,
                                                                 0,
                                                                 queryCount,
                                                                 stamps.size() * sizeof (uint64_t),
                                                                 stamps.data(),
                                                                 sizeof (uint64_t),
                                                                 VK_QUERY_RESULT_64_BIT)
                != VK_SUCCESS)
            {
                return timings;
            }

            // Counted from the frame's start, so a counter of fewer than 64 bits that wrapped stays in order
            const auto mask = vulkanDevice.getTimestampMask();
            const auto origin = stamps[frameStartQuery];
            for (auto& value : stamps)
                value = origin + ((value - origin) & mask);

            const auto nanosecondsPerTick = vulkanDevice.getTimestampPeriod();
            const auto end = stamps[frameEndQuery];

            timings.available = true;
            timings.frameMilliseconds = static_cast<double> (end - origin) * nanosecondsPerTick * 1.0e-6;

            const auto scoped = std::any_of (passes.begin(), passes.end(), [] (const auto& pass)
            {
                return pass.scopeIndex >= 0;
            });

            if (! measuresScopes || ! scoped)
            {
                if (timeline.isActive())
                    timeline.advance (sequence, end);

                return timings;
            }

            std::vector<ScopeTimeline::Pass> spans;
            spans.reserve (passes.size());

            for (const auto& pass : passes)
            {
                auto& span = spans.emplace_back();
                span.scopeIndex = pass.scopeIndex;
                span.sampled = pass.sampled;

                if (pass.sampled)
                {
                    span.start = stamps[pass.firstQuery];
                    span.end = stamps[pass.firstQuery + 1];
                }
            }

            timings.scopes = timeline.attribute (sequence, spans, end, nanosecondsPerTick);
            return timings;
        }

    private:
        static constexpr uint32_t frameStartQuery = 0;
        static constexpr uint32_t frameEndQuery = 1;
        static constexpr uint32_t firstPassQuery = 2;
        static constexpr uint32_t maxPassQueries = TimestampQueryPools::queriesPerPool - firstPassQuery;

        struct SampledPass
        {
            int scopeIndex = -1;
            uint32_t firstQuery = 0;
            bool sampled = false;
        };

        void stamp (uint32_t query)
        {
            vulkanDevice.getFunctions().CmdWriteTimestamp (commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queryPool, query);
        }

        void closeOpenPass()
        {
            if (! passOpen)
                return;

            passOpen = false;
            stamp (passes.back().firstQuery + 1);
        }

        /** Records a pass of the scope of @p scopeIndex and stamps its start. Once a pass could not
            be sampled no later one is, as it could not tell how long they waited behind it. */
        void beginPass (int scopeIndex)
        {
            closeOpenPass();

            if (outOfQueries || usedPassQueries + 2 > passCapacity)
            {
                outOfQueries = true;

                static std::atomic<bool> logged = false;
                if (! logged.exchange (true))
                    YUP_DBG ("GpuDevice: a frame ran out of GPU timestamp queries, its later scopes are unavailable");

                passes.push_back ({ scopeIndex, 0, false });
                return;
            }

            const auto first = firstPassQuery + usedPassQueries;
            usedPassQueries += 2;

            passes.push_back ({ scopeIndex, first, true });
            passOpen = true;
            stamp (first);
        }

        VulkanDevice& vulkanDevice;
        std::shared_ptr<TimestampQueryPools> pools;
        const VkQueryPool queryPool;
        const VkCommandBuffer commandBuffer;
        std::vector<SampledPass> passes;
        uint32_t passCapacity = 0;
        uint32_t usedPassQueries = 0;
        bool sampling = false;
        bool passOpen = false;
        bool outOfQueries = false;
    };

    //==============================================================================

    struct OffscreenContextSlot
    {
        std::unique_ptr<rive::gpu::RenderContext> renderContext;
        bool frameActive = false;
        std::atomic<bool> leased = false;
    };

    struct OffscreenTargetVulkan : public RenderableTarget
    {
        ~OffscreenTargetVulkan() override
        {
            if (contextSlot != nullptr)
                contextSlot->leased = false;
        }

        int width = 0;
        int height = 0;
        rive::rcp<rive::gpu::RenderCanvas> renderCanvas;
        rive::rcp<rive::gpu::vkutil::Buffer> readbackBuffer;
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

    //==============================================================================

    template <class Fn>
    std::invoke_result_t<Fn> withDevice (Fn&& fn) const
    {
        using Result = std::invoke_result_t<Fn>;

        const auto run = [&]() -> Result
        {
            const ScopedLock sl (vulkanDevice->getLock());
            return std::invoke (std::forward<Fn> (fn));
        };

        if (! options.contextActivator)
            return run();

        if constexpr (std::is_void_v<Result>)
        {
            options.contextActivator ([&]
                                      {
                run();
            });
        }
        else
        {
            std::optional<Result> result;
            options.contextActivator ([&]
                                      {
                result.emplace (run());
            });

            if (! result.has_value())
                return Result {};

            return std::move (*result);
        }
    }

    void advanceResourceManagers (uint64_t generation, uint64_t safeGeneration)
    {
        auto advance = [&] (rive::gpu::RenderContext* context)
        {
            if (context != nullptr)
                context->static_impl_cast<rive::gpu::RenderContextVulkanImpl>()->vulkanContext()->advanceFrameNumber (generation, safeGeneration);
        };

        advance (renderContext.get());

        for (const auto& slot : offscreenContextPool)
            advance (slot->renderContext.get());
    }

    MemoryBlock getPipelineCacheData() const override
    {
        const ScopedLock sl (vulkanDevice->getLock());

        std::vector<uint8_t> data;
        auto merge = [&data] (rive::gpu::RenderContext* context)
        {
            if (context == nullptr)
                return;

            auto merged = context->static_impl_cast<rive::gpu::RenderContextVulkanImpl>()->vulkanContext()->pipelineCacheData (data);
            if (! merged.empty())
                data = std::move (merged);
        };

        merge (renderContext.get());

        for (const auto& slot : offscreenContextPool)
            merge (slot->renderContext.get());

        return { data.data(), data.size() };
    }

    std::unique_ptr<rive::gpu::RenderContext> makeRenderContext() const
    {
        rive::gpu::RenderContextVulkanImpl::ContextOptions contextOptions;
        if (options.synchronousShaderCompilations)
            contextOptions.shaderCompilationMode = rive::gpu::ShaderCompilationMode::alwaysSynchronous;

        contextOptions.pipelineCacheData = { static_cast<const uint8_t*> (options.pipelineCacheData.getData()), options.pipelineCacheData.getSize() };

        auto context = rive::gpu::RenderContextVulkanImpl::MakeContext (vulkanDevice->getInstance(),
                                                                        vulkanDevice->getPhysicalDevice(),
                                                                        vulkanDevice->getDevice(),
                                                                        vulkanDevice->getFeatures(),
                                                                        vulkanDevice->getInstanceProcAddr(),
                                                                        contextOptions);

        // Scripted canvases flush their pre-pass through a one-shot command buffer on this queue
        if (context != nullptr)
            context->static_impl_cast<rive::gpu::RenderContextVulkanImpl>()->setCanvasQueue (vulkanDevice->getQueue(), vulkanDevice->getQueueFamilyIndex());

        return context;
    }

    std::unique_ptr<OffscreenTargetVulkan> makeOffscreenTarget (int width, int height, bool isRenderable)
    {
        if (width <= 0 || height <= 0 || renderContext == nullptr)
            return nullptr;

        return withDevice ([&]() -> std::unique_ptr<OffscreenTargetVulkan>
                           {
            auto target = std::make_unique<OffscreenTargetVulkan>();
            target->width = width;
            target->height = height;
            target->isRenderable = isRenderable;
            target->renderCanvas = renderContext->makeRenderCanvas (static_cast<uint32_t> (width), static_cast<uint32_t> (height));
            if (target->renderCanvas == nullptr || target->renderCanvas->renderTarget() == nullptr)
                return nullptr;

            return target;
        });
    }

    void releaseUnusedOffscreenContexts (GpuUnusedResources resources) override
    {
        if (! vulkanDevice->isIdle())
            resources = withBitValueCleared (resources, GpuUnusedResources::offscreenContexts);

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
        slot->renderContext = makeRenderContext();
        if (slot->renderContext == nullptr)
            return nullptr;

        slot->leased = true;

        auto* result = slot.get();
        offscreenContextPool.push_back (std::move (slot));
        return result;
    }

    //==============================================================================

    const Options options;
    std::unique_ptr<VulkanDevice> vulkanDevice;
    std::shared_ptr<TimestampQueryPools> timestampPools;
    std::unordered_map<VkCommandBuffer, std::shared_ptr<FrameQueriesVulkan>> recordingFrames;
    int scopeSampleCapacity = 0;
    std::unique_ptr<rive::gpu::RenderContext> renderContext;
    rive::rcp<rive::gpu::VulkanContext> vulkanContext;
    std::vector<std::unique_ptr<OffscreenContextSlot>> offscreenContextPool;
    std::unique_ptr<rive::ore::ContextVulkan> oreContext;
};

//==============================================================================

std::unique_ptr<GpuDevice> yup_constructVulkanGpuDevice (GpuDevice::Options options)
{
    auto device = VulkanDevice::create (toVulkanDeviceOptions (options));
    if (device == nullptr)
        return nullptr;

    auto result = std::make_unique<GpuDeviceVulkan> (std::move (options), std::move (device));
    if (! result->isValid())
        return nullptr;

    return result;
}

bool yup_isVulkanGpuDeviceSupported (const GpuDevice::Options& options)
{
    return VulkanDevice::isSupported (toVulkanDeviceOptions (options));
}

} // namespace yup

#endif // YUP_RIVE_USE_VULKAN

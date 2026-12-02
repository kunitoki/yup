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

#include <gtest/gtest.h>

#include <yup_rhi/yup_rhi.h>

#if YUP_EMSCRIPTEN && RIVE_WEBGPU
#include <emscripten/emscripten.h>
#endif

#include <thread>

using namespace yup;
using ::testing::_;
using ::testing::Invoke;
using ::testing::NiceMock;

namespace
{

/** The headless backend has no ore context, so it cannot allocate buffers at all.
    Tests that need a real GpuBuffer to exercise readBuffer / updateBuffer inject a
    mocked one instead, which is also what keeps them off a real GPU. */
void bindBufferAllocation (NiceMock<MockOreContext>& oreCtx)
{
    ON_CALL (oreCtx, makeBuffer (_))
        .WillByDefault (Invoke ([] (const rive::ore::BufferDesc& desc)
    {
        return rive::rcp<rive::ore::Buffer> (rive::make_rcp<NiceMock<MockOreBuffer>> (desc.size, desc.usage));
    }));
}

} // namespace

//==============================================================================
// GpuDevice — error path tests
//==============================================================================

class GpuDeviceErrorTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        mockOreCtx = std::make_unique<NiceMock<MockOreContext>>();
        bindBufferAllocation (*mockOreCtx);

        // Still a headless device - only the ore context is injected, so the
        // platform and the compute capability it reports are unchanged.
        device = new OreInjectedGpuDevice (mockOreCtx.get());
        ASSERT_NE (device, nullptr);
    }

    std::unique_ptr<NiceMock<MockOreContext>> mockOreCtx;
    GpuDevice::Ptr device;
};

// ---------------------------------------------------------------------------
// create — invalid API
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, CreateWithInvalidApiReturnsNull)
{
    const auto invalidApi = static_cast<GpuPlatform> (9999);
    auto ctx = GpuDevice::create (invalidApi, {});
    EXPECT_EQ (ctx, nullptr);
}

TEST_F (GpuDeviceErrorTests, HeadlessDeviceIsNeverLost)
{
    auto ctx = GpuDevice::create (GpuPlatform::Headless, {});
    ASSERT_NE (ctx, nullptr);
    EXPECT_FALSE (ctx->isDeviceLost());
}

TEST_F (GpuDeviceErrorTests, HeadlessReportsNoAdvancedCapabilities)
{
    // The fixture device carries a mocked ore context, a plain headless device has none
    auto headless = GpuDevice::create (GpuPlatform::Headless, {});
    ASSERT_NE (headless, nullptr);

    EXPECT_EQ (headless->getMaximumColorAttachments(), 0u);
    EXPECT_EQ (headless->getMaximumSampleCount (GpuTextureFormat::rgba8unorm), 0u);
    EXPECT_FALSE (headless->isFragmentStorageBufferAvailable());
    EXPECT_FALSE (headless->isStorageTextureAvailable());
    EXPECT_FALSE (headless->isDynamicUniformOffsetAvailable());
    EXPECT_FALSE (headless->isMultisampledTextureReadAvailable());
    EXPECT_TRUE (headless->getPipelineCacheData().isEmpty());
}

#if YUP_ANDROID || YUP_LINUX
TEST_F (GpuDeviceErrorTests, CreateOpenGLWithoutAWindowHasNoCompute)
{
    // A fresh thread has no GL context current, and no window provides a loader function
    std::thread ([]
    {
        GpuDevice::Options options;
        options.allowHeadlessRendering = true;

        auto ctx = GpuDevice::create (GpuPlatform::OpenGL, options);
        EXPECT_TRUE (ctx == nullptr || ! ctx->isComputeAvailable());
    }).join();
}
#endif

// ---------------------------------------------------------------------------
// readBuffer — default returns false
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, ReadBufferReturnsFalse)
{
    // readBuffer is a no-op in the base class; always returns false.
    uint8 buf[64] = {};
    EXPECT_FALSE (device->readBuffer (nullptr, buf, sizeof (buf)));
}

TEST_F (GpuDeviceErrorTests, ReadBufferWithNonNullBufferReturnsFalse)
{
    const float data[] = { 1.0f, 2.0f, 3.0f };
    auto buffer = GpuBuffer::create (device, GpuBufferType::vertex, data, sizeof (data));
    ASSERT_NE (buffer, nullptr);

    uint8 readback[sizeof (data)] = {};
    EXPECT_FALSE (device->readBuffer (buffer, readback, sizeof (readback)));
}

TEST_F (GpuDeviceErrorTests, ReadBufferWithNullDestinationReturnsFalse)
{
    const float data[] = { 1.0f, 2.0f, 3.0f };
    auto buffer = GpuBuffer::create (device, GpuBufferType::vertex, data, sizeof (data));
    ASSERT_NE (buffer, nullptr);

    EXPECT_FALSE (device->readBuffer (buffer, nullptr, sizeof (data)));
}

TEST_F (GpuDeviceErrorTests, ReadBufferLeavesDestinationUntouchedOnFailure)
{
    // A false return means "no new data yet", not "the destination is now junk":
    // callers own it across calls and must be able to keep using the last snapshot.
    const float data[] = { 1.0f, 2.0f, 3.0f };
    auto buffer = GpuBuffer::create (device, GpuBufferType::vertex, data, sizeof (data));
    ASSERT_NE (buffer, nullptr);

    float readback[] = { 7.0f, 8.0f, 9.0f };
    ASSERT_FALSE (device->readBuffer (buffer, readback, sizeof (readback)));

    EXPECT_FLOAT_EQ (readback[0], 7.0f);
    EXPECT_FLOAT_EQ (readback[1], 8.0f);
    EXPECT_FLOAT_EQ (readback[2], 9.0f);
}

// ---------------------------------------------------------------------------
// updateBuffer — error paths
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, UpdateBufferWithNullBufferReturnsFalse)
{
    const float data[] = { 1.0f, 2.0f };
    EXPECT_FALSE (device->updateBuffer (nullptr, data, sizeof (data)));
}

TEST_F (GpuDeviceErrorTests, UpdateBufferWithNullDataReturnsFalse)
{
    const float data[] = { 1.0f, 2.0f, 3.0f };
    auto buffer = GpuBuffer::create (device, GpuBufferType::vertex, data, sizeof (data));
    ASSERT_NE (buffer, nullptr);

    EXPECT_FALSE (device->updateBuffer (buffer, nullptr, sizeof (data)));
}

TEST_F (GpuDeviceErrorTests, UpdateBufferWithZeroSizeReturnsFalse)
{
    const float data[] = { 1.0f };
    auto buffer = GpuBuffer::create (device, GpuBufferType::vertex, data, sizeof (data));
    ASSERT_NE (buffer, nullptr);

    EXPECT_FALSE (device->updateBuffer (buffer, data, 0));
}

TEST_F (GpuDeviceErrorTests, UpdateBufferSucceedsForValidOreBuffer)
{
    const float initial[] = { 1.0f, 2.0f, 3.0f };
    auto buffer = GpuBuffer::create (device, GpuBufferType::vertex, initial, sizeof (initial));
    ASSERT_NE (buffer, nullptr);

    const float updated[] = { 4.0f, 5.0f };
    // Update fewer bytes than the buffer size — should succeed.
    EXPECT_TRUE (device->updateBuffer (buffer, updated, sizeof (updated)));
}

TEST_F (GpuDeviceErrorTests, UpdateBufferFailsForStorageBuffer)
{
    // Storage buffers are not supported by the base GpuDevice::createBuffer.
    const float data[] = { 1.0f, 2.0f };
    auto buffer = GpuBuffer::create (device, GpuBufferType::storage, data, sizeof (data));
    // Storage buffer creation returns null from the base implementation.
    EXPECT_EQ (buffer, nullptr);
}

// ---------------------------------------------------------------------------
// createBuffer — error paths
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, CreateBufferWithNullDataReturnsNull)
{
    EXPECT_EQ (device->createBuffer (GpuBufferType::vertex, nullptr, 16), nullptr);
}

TEST_F (GpuDeviceErrorTests, CreateBufferWithZeroSizeReturnsNull)
{
    const float data[] = { 1.0f };
    EXPECT_EQ (device->createBuffer (GpuBufferType::vertex, data, 0), nullptr);
}

TEST_F (GpuDeviceErrorTests, CreateBufferWithStorageTypeReturnsNull)
{
    const float data[] = { 1.0f };
    // Storage buffers not supported by base implementation.
    EXPECT_EQ (device->createBuffer (GpuBufferType::storage, data, sizeof (data)), nullptr);
}

// ---------------------------------------------------------------------------
// isComputeAvailable
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, IsComputeAvailableOnHeadlessReturnsFalse)
{
    EXPECT_FALSE (device->isComputeAvailable());
}

// ---------------------------------------------------------------------------
// getPlatform
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, GetPlatformOnHeadlessReturnsHeadless)
{
    EXPECT_EQ (device->getPlatform(), GpuPlatform::Headless);
}

// ---------------------------------------------------------------------------
// loadShaderBundle
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, LoadedShaderBundleIsParsedOncePerAddress)
{
    ShaderBundle source;
    ShaderInfo info;
    info.stage = ShaderStage::vertex;
    info.language = ShaderLanguage::msl;
    info.entryPoint = "main0";
    info.source = "vertex source";
    source.addShader (std::move (info));

    MemoryBlock bytes;
    ASSERT_TRUE (source.saveToMemoryBlock (bytes).wasOk());

    const auto first = device->loadShaderBundle (bytes.getData(), bytes.getSize());
    ASSERT_TRUE (first.wasOk()) << first.getErrorMessage();
    ASSERT_NE (first.getValue()->findShader (ShaderStage::vertex, ShaderLanguage::msl), nullptr);
    EXPECT_EQ (first.getValue()->findShader (ShaderStage::vertex, ShaderLanguage::msl)->source, "vertex source");

    const auto second = device->loadShaderBundle (bytes.getData(), bytes.getSize());
    ASSERT_TRUE (second.wasOk());
    EXPECT_EQ (second.getValue(), first.getValue());

    const MemoryBlock copy (bytes);
    const auto other = device->loadShaderBundle (copy.getData(), copy.getSize());
    ASSERT_TRUE (other.wasOk());
    EXPECT_NE (other.getValue(), first.getValue());
}

TEST_F (GpuDeviceErrorTests, ShaderBundleChangedAtTheSameAddressIsLoadedAgain)
{
    const auto save = [] (const char* source)
    {
        ShaderBundle bundle;
        ShaderInfo info;
        info.language = ShaderLanguage::msl;
        info.source = source;
        bundle.addShader (std::move (info));

        MemoryBlock bytes;
        EXPECT_TRUE (bundle.saveToMemoryBlock (bytes, ShaderBundle::Compression::none).wasOk());
        return bytes;
    };

    auto bytes = save ("first");
    const auto second = save ("other");
    ASSERT_EQ (bytes.getSize(), second.getSize());

    const auto sourceOf = [this, &bytes]
    {
        const auto bundle = device->loadShaderBundle (bytes.getData(), bytes.getSize());
        EXPECT_TRUE (bundle.wasOk());
        const auto* info = bundle.wasOk() ? bundle.getValue()->findShader (ShaderStage::vertex, ShaderLanguage::msl) : nullptr;
        return info != nullptr ? info->source : String();
    };

    EXPECT_EQ (sourceOf(), "first");

    bytes.copyFrom (second.getData(), 0, second.getSize());
    EXPECT_EQ (sourceOf(), "other");
}

TEST_F (GpuDeviceErrorTests, ClearedShaderBundleCacheKeepsHeldBundlesAndLoadsAgain)
{
    ShaderBundle source;
    ShaderInfo info;
    info.language = ShaderLanguage::msl;
    info.source = "kept";
    source.addShader (std::move (info));

    MemoryBlock bytes;
    ASSERT_TRUE (source.saveToMemoryBlock (bytes).wasOk());

    const auto held = device->loadShaderBundle (bytes.getData(), bytes.getSize());
    ASSERT_TRUE (held.wasOk());

    device->clearShaderBundleCache();

    const auto reloaded = device->loadShaderBundle (bytes.getData(), bytes.getSize());
    ASSERT_TRUE (reloaded.wasOk());
    EXPECT_NE (reloaded.getValue(), held.getValue());

    const auto* kept = held.getValue()->findShader (ShaderStage::vertex, ShaderLanguage::msl);
    ASSERT_NE (kept, nullptr);
    EXPECT_EQ (kept->source, "kept");
}

TEST_F (GpuDeviceErrorTests, ReleasingUnusedResourcesDropsShaderBundlesOnlyWithShaderCaches)
{
    ShaderBundle source;
    ShaderInfo info;
    info.language = ShaderLanguage::msl;
    info.source = "kept";
    source.addShader (std::move (info));

    MemoryBlock bytes;
    ASSERT_TRUE (source.saveToMemoryBlock (bytes).wasOk());

    const auto load = [this, &bytes]
    {
        const auto bundle = device->loadShaderBundle (bytes.getData(), bytes.getSize());
        EXPECT_TRUE (bundle.wasOk());
        return bundle.wasOk() ? bundle.getValue() : nullptr;
    };

    const auto held = load();
    ASSERT_NE (held, nullptr);

    device->releaseUnusedResources (withBitValueCleared (GpuUnusedResources::all, GpuUnusedResources::shaderCaches));
    EXPECT_EQ (load(), held);

    device->releaseUnusedResources();
    EXPECT_NE (load(), held);

    const auto* kept = held->findShader (ShaderStage::vertex, ShaderLanguage::msl);
    ASSERT_NE (kept, nullptr);
    EXPECT_EQ (kept->source, "kept");
}

TEST_F (GpuDeviceErrorTests, LoadingAnInvalidShaderBundleFails)
{
    const char garbage[] = "not a shader bundle";

    EXPECT_TRUE (device->loadShaderBundle (garbage, sizeof (garbage)).failed());
    EXPECT_TRUE (device->loadShaderBundle (garbage, sizeof (garbage)).failed());
}

// ---------------------------------------------------------------------------
// GpuBuffer — additional coverage
// ---------------------------------------------------------------------------

class GpuBufferErrorTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        mockOreCtx = std::make_unique<NiceMock<MockOreContext>>();
        bindBufferAllocation (*mockOreCtx);

        device = new OreInjectedGpuDevice (mockOreCtx.get());
        ASSERT_NE (device, nullptr);
    }

    std::unique_ptr<NiceMock<MockOreContext>> mockOreCtx;
    GpuDevice::Ptr device;
};

TEST_F (GpuBufferErrorTests, CreateWithUniformTypeSucceeds)
{
    const float data[] = { 1.0f, 2.0f };
    auto buf = GpuBuffer::create (device, GpuBufferType::uniform, data, sizeof (data));
    ASSERT_NE (buf, nullptr);
    EXPECT_EQ (buf->getType(), GpuBufferType::uniform);
    EXPECT_EQ (buf->getSizeInBytes(), sizeof (data));
    EXPECT_TRUE (buf->isValid());
}

TEST_F (GpuBufferErrorTests, CreateWithIndexTypeSucceeds)
{
    const uint16_t data[] = { 0, 1, 2, 3, 4, 5 };
    auto buf = GpuBuffer::create (device, GpuBufferType::index, data, sizeof (data));
    ASSERT_NE (buf, nullptr);
    EXPECT_EQ (buf->getType(), GpuBufferType::index);
    EXPECT_EQ (buf->getSizeInBytes(), sizeof (data));
}

TEST_F (GpuBufferErrorTests, DefaultConstructedBufferIsInvalid)
{
    GpuBuffer::Ptr nullBuf;
    EXPECT_EQ (nullBuf, nullptr);
}

TEST_F (GpuBufferErrorTests, CreateWithNullDeviceReturnsNull)
{
    const float data[] = { 1.0f, 2.0f, 3.0f };
    EXPECT_EQ (GpuBuffer::create (nullptr, GpuBufferType::vertex, data, sizeof (data)), nullptr);
}

// ---------------------------------------------------------------------------
// GpuComputePipeline — headless (compute-unavailable) error paths
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, ComputePipelineCompileOnHeadlessFails)
{
    GpuShaderSource src;
    src.language = GpuShaderLanguage::glsl;
    src.code = gpuShaderSourceBytes ("void main() {}");

    auto result = GpuComputePipeline::compile (device, src, GpuWorkgroupSize { 8, 1, 1 });
    EXPECT_TRUE (result.failed());
}

TEST_F (GpuDeviceErrorTests, ComputePipelineCompileFromBundleOnHeadlessFails)
{
    ShaderBundle bundle;
    auto result = GpuComputePipeline::compileFromBundle (device, bundle, GpuWorkgroupSize { 8, 1, 1 });
    EXPECT_TRUE (result.failed());
}

#if YUP_ENABLE_SHADER_TRANSPILER
TEST_F (GpuDeviceErrorTests, ComputePipelineCompileFromGlslOnHeadlessFails)
{
    auto result = GpuComputePipeline::compileFromGlsl (device, "void main() {}");
    EXPECT_TRUE (result.failed());
}
#endif // YUP_ENABLE_SHADER_TRANSPILER

// ---------------------------------------------------------------------------
// GpuComputePass — invalid (headless) pass setter no-ops
// ---------------------------------------------------------------------------

TEST_F (GpuDeviceErrorTests, ComputePassSettersOnInvalidPassAreNoOps)
{
    auto pass = GpuComputePass::begin (device);
    EXPECT_FALSE (pass.isValid());

    EXPECT_NO_THROW (pass.setPipeline (nullptr));
    EXPECT_NO_THROW (pass.setStorageBuffer (0, 0, nullptr));
    EXPECT_NO_THROW (pass.setUniformBuffer (0, 0, nullptr, 0));
    EXPECT_NO_THROW (pass.setTexture (0, 0, nullptr));
}

//==============================================================================
// GpuDevice::isPlatformSupported
//==============================================================================

TEST (GpuDevicePlatformTests, HeadlessIsAlwaysSupported)
{
    EXPECT_TRUE (GpuDevice::isPlatformSupported (GpuPlatform::Headless, {}));
}

TEST (GpuDevicePlatformTests, InvalidPlatformIsUnsupported)
{
    EXPECT_FALSE (GpuDevice::isPlatformSupported (static_cast<GpuPlatform> (9999), {}));
}

#if ! YUP_EMSCRIPTEN
TEST (GpuDevicePlatformTests, WebGpuIsUnsupportedOutsideTheBrowser)
{
    EXPECT_FALSE (GpuDevice::isPlatformSupported (GpuPlatform::WebGPU, {}));
}
#elif RIVE_WEBGPU
TEST (GpuDevicePlatformTests, WebGpuNeedsTheDeviceOfThePageAndWebGl2IsItsFallback)
{
    const bool hasDevice = EM_ASM_INT ({ return Module.preinitializedWebGPUDevice ? 1 : 0; }) != 0;

    EXPECT_EQ (GpuDevice::isPlatformSupported (GpuPlatform::WebGPU, {}), hasDevice);
    EXPECT_TRUE (GpuDevice::isPlatformSupported (GpuPlatform::OpenGLES, {}));
}
#endif

TEST (GpuDevicePlatformTests, VulkanWithoutLoaderIsUnsupported)
{
    // No vkGetInstanceProcAddr: there is nothing to probe, whether or not Vulkan is compiled in
    EXPECT_FALSE (GpuDevice::isPlatformSupported (GpuPlatform::Vulkan, {}));
}

TEST (GpuDevicePlatformTests, CreateVulkanWithoutLoaderReturnsNull)
{
    EXPECT_EQ (GpuDevice::create (GpuPlatform::Vulkan, {}), nullptr);
}


//==============================================================================
// gpuShaderSourceBytes
//==============================================================================

TEST (GpuShaderSourceBytesTests, RoundTripsTextFromCString)
{
    auto bytes = gpuShaderSourceBytes ("void main() {}");
    ASSERT_EQ (bytes.size(), std::strlen ("void main() {}"));
    EXPECT_EQ (std::memcmp (bytes.data(), "void main() {}", bytes.size()), 0);
}

TEST (GpuShaderSourceBytesTests, TreatsNullptrAsEmpty)
{
    auto bytes = gpuShaderSourceBytes (static_cast<const char*> (nullptr));
    EXPECT_TRUE (bytes.empty());
}

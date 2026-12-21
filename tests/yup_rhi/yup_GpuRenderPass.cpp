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

using namespace yup;

//==============================================================================
// Real devices - uniform buffers bound at dynamic offsets, read back draw by draw
//==============================================================================

#if YUP_ENABLE_SHADER_TRANSPILER && (YUP_APPLE || (YUP_WINDOWS && YUP_RIVE_USE_D3D) || YUP_RIVE_USE_VULKAN || (YUP_EMSCRIPTEN && RIVE_WEBGPU))

class GpuRenderPassDynamicUniformTests
    : public GpuComputePassDeviceFixture
    , public ::testing::WithParamInterface<GpuPlatform>
{
protected:
    void SetUp() override
    {
        openDevice (GetParam());

        // The tests pass on either path: record which one this device ran
        if (device != nullptr)
            RecordProperty ("dynamicUniformOffsets", device->isDynamicUniformOffsetAvailable() ? "yes" : "no");
    }

    /** Writes the red and green of DrawBlock, the blue of MaterialBlock and the alpha of the static ViewBlock. */
    static constexpr const char* drawAndMaterialFragment = R"(#version 450
layout(set = 0, binding = 0) uniform ViewBlock { vec4 value; } view;
layout(set = 2, binding = 0) uniform DrawBlock { vec4 value; } draw;
layout(set = 2, binding = 1) uniform MaterialBlock { vec4 value; } material;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() { color = vec4 (draw.value.r, draw.value.g, material.value.b, view.value.a); })";

    /** Compiles @p fragment behind a fullscreen triangle for one rgba8 target without blending,
        declaring @p dynamic dynamic. */
    GpuPipeline::Ptr compileWithDynamicSlots (const char* vertex, const char* fragment, std::vector<GpuUniformSlot> dynamic)
    {
        GpuPipelineOptions options;
        auto& colorTarget = options.colorTargets.emplace_back();
        colorTarget.format = GpuTextureFormat::rgba8unorm;
        colorTarget.blendEnabled = false;
        options.dynamicUniformBuffers = std::move (dynamic);

        auto compiled = GpuPipeline::compileFromGlsl (device, vertex, fragment, options);
        EXPECT_TRUE (compiled.wasOk()) << compiled.getErrorMessage();
        return compiled.wasOk() ? compiled.getValue() : nullptr;
    }

    /** A vec4 block of four bytes in unorm form. */
    struct Block
    {
        float value[4] = {};

        static Block of (int red, int green, int blue, int alpha = 255)
        {
            return { { (float) red / 255.0f, (float) green / 255.0f, (float) blue / 255.0f, (float) alpha / 255.0f } };
        }
    };

    /** The color draw @p index of frame @p frameIndex writes: a draw block every draw, a material
        block every third draw, so some draws reuse the material block they find in the ring. */
    static std::array<int, 3> colorOf (int frameIndex, int index)
    {
        return { (index * 7 + frameIndex * 31) & 255, (index * 37 + frameIndex * 13) & 255, ((index / 3) * 53 + frameIndex * 71) & 255 };
    }

    /** Sets the blocks of draw @p index and draws it into column @p index of a single-row target. */
    static void drawColumn (GpuRenderPass& pass, int frameIndex, int index)
    {
        const auto color = colorOf (frameIndex, index);
        const auto draw = Block::of (color[0], color[1], 0);
        const auto material = Block::of (0, 0, color[2]);

        pass.setUniformBuffer (2, 0, draw.value, sizeof (draw.value));
        pass.setUniformBuffer (2, 1, material.value, sizeof (material.value));
        pass.setViewport ((float) index, 0.0f, 1.0f, 1.0f);
        EXPECT_TRUE (pass.draw (3));
    }

    /** Begins a pass clearing @p target, with the static view block every draw reads its alpha from. */
    static GpuRenderPass beginColumns (GpuTarget& target, GpuFrame& frame, GpuPipeline::Ptr pipeline)
    {
        const auto view = Block::of (0, 0, 0, 255);

        auto pass = target.beginRenderPass (frame, { true, GpuColor::transparentBlack() });
        pass.setPipeline (std::move (pipeline));
        pass.setUniformBuffer (0, 0, view.value, sizeof (view.value));
        return pass;
    }

    /** Reads back the single row of @p target, or nothing when the readback did not complete. */
    std::vector<uint8_t> readRow (GpuTarget& target, int width)
    {
        std::vector<uint8_t> pixels ((size_t) width * 4);
        if (! readbackCompleted (target.readPixels (pixels.data(), pixels.size())))
            return {};

        return pixels;
    }

    static void expectColumn (const std::vector<uint8_t>& pixels, int column, std::array<int, 3> color, const char* what)
    {
        const auto* pixel = pixels.data() + column * 4;
        EXPECT_NEAR (pixel[0], color[0], 1) << what << " column " << column << " red";
        EXPECT_NEAR (pixel[1], color[1], 1) << what << " column " << column << " green";
        EXPECT_NEAR (pixel[2], color[2], 1) << what << " column " << column << " blue";
        EXPECT_EQ (pixel[3], 255) << what << " column " << column << " alpha";
    }
};

TEST_P (GpuRenderPassDynamicUniformTests, ClearOnlyPassPreservesPrimaryAndClearsSecondaryColor)
{
    if (device->getMaximumColorAttachments() < 2)
        GTEST_SKIP() << "Multiple color attachments unavailable";

    auto first = GpuTarget::create (device, 1, 1);
    auto second = GpuTarget::create (device, 1, 1);
    ASSERT_NE (first, nullptr);
    ASSERT_NE (second, nullptr);

    auto frame = GpuFrame::begin (device);
    ASSERT_TRUE (first->beginRenderPass (frame, { true, GpuColor (1, 0, 0) }).finish());
    ASSERT_TRUE (second->beginRenderPass (frame, { true, GpuColor (0, 0, 1) }).finish());
    auto pass = first->beginRenderPass (frame, { false, GpuColor::black() });
    pass.setColorAttachment (1, second->asTexture(), { true, GpuColor (0, 1, 0) });
    ASSERT_TRUE (pass.finish());
    ASSERT_TRUE (frame.waitForGPU().wasOk());

    const auto primary = readRow (*first, 1);
    const auto secondary = readRow (*second, 1);
    if (! primary.empty() && ! secondary.empty())
    {
        expectColumn (primary, 0, { 255, 0, 0 }, "loaded");
        expectColumn (secondary, 0, { 0, 255, 0 }, "cleared");
    }
}

TEST_P (GpuRenderPassDynamicUniformTests, ClearOnlyPassPreservesDepthAndReplacesStencil)
{
    constexpr auto format = GpuTextureFormat::depth24plusStencil8;
    if (! device->isFormatRenderable (format))
        GTEST_SKIP() << "Combined depth and stencil unavailable";

    auto target = GpuTarget::create (device, 2, 1);
    auto depth = GpuTexture::create (device, { 2, 1, format, true });
    ASSERT_NE (target, nullptr);
    ASSERT_NE (depth, nullptr);

    GpuPipelineOptions pipelineOptions;
    pipelineOptions.colorTargets.emplace_back().blendEnabled = false;
    pipelineOptions.depthStencil.enabled = true;
    pipelineOptions.depthStencil.format = format;
    pipelineOptions.depthStencil.depthWriteEnabled = false;
    pipelineOptions.stencilFront.compare = pipelineOptions.stencilBack.compare = GpuCompareFunction::equal;
    auto pipeline = GpuPipeline::compileFromGlsl (device, fullscreenVertex, R"(#version 450
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() { color = vec4 (0.0, 1.0, 0.0, 1.0); })", pipelineOptions);
    ASSERT_TRUE (pipeline.wasOk()) << pipeline.getErrorMessage();

    auto frame = GpuFrame::begin (device);
    GpuDepthStencilOptions options;
    options.stencilStoreOp = GpuStoreOp::store;
    options.stencilClearValue = 3;
    auto seed = target->beginRenderPass (frame, { true, GpuColor (1, 0, 0) });
    seed.setDepthStencilAttachment (depth, options);
    ASSERT_TRUE (seed.finish());

    options.depthLoadOp = GpuLoadOp::load;
    options.depthClearValue = 0.0f;
    options.stencilClearValue = 7;
    auto clear = target->beginRenderPass (frame, { false, GpuColor::black() });
    clear.setDepthStencilAttachment (depth, options);
    ASSERT_TRUE (clear.finish());

    options.stencilLoadOp = GpuLoadOp::load;
    auto draw = target->beginRenderPass (frame, { false, GpuColor::black() });
    draw.setDepthStencilAttachment (depth, options);
    draw.setPipeline (pipeline.getValue());
    for (int column = 0; column < 2; ++column)
    {
        draw.setViewport (static_cast<float> (column), 0, 1, 1);
        draw.setStencilReference (column == 0 ? 3 : 7);
        ASSERT_TRUE (draw.draw (3));
    }

    ASSERT_TRUE (draw.finish());
    ASSERT_TRUE (frame.waitForGPU().wasOk());
    const auto pixels = readRow (*target, 2);
    if (! pixels.empty())
    {
        expectColumn (pixels, 0, { 255, 0, 0 }, "old stencil rejected");
        expectColumn (pixels, 1, { 0, 255, 0 }, "new stencil passed");
    }
}

TEST_P (GpuRenderPassDynamicUniformTests, ManyDrawsReadBackTheirOwnDynamicUniforms)
{
    // A 256 byte slot per draw block, and one every third draw for the material: over 64 KB
    constexpr int draws = 300;

    auto target = GpuTarget::create (device, draws, 1);
    ASSERT_NE (target, nullptr);

    auto pipeline = compileWithDynamicSlots (fullscreenVertex, drawAndMaterialFragment, { { 2, 0 }, { 2, 1 } });
    ASSERT_NE (pipeline, nullptr);

    auto frame = GpuFrame::begin (device);
    auto pass = beginColumns (*target, frame, pipeline);
    for (int index = 0; index < draws; ++index)
        drawColumn (pass, 0, index);

    pass.finish();
    EXPECT_TRUE (frame.submit());
    EXPECT_TRUE (frame.waitForGPU().wasOk());

    const auto pixels = readRow (*target, draws);
    if (pixels.empty())
        return;

    for (int index = 0; index < draws; ++index)
        expectColumn (pixels, index, colorOf (0, index), "draw");
}

TEST_P (GpuRenderPassDynamicUniformTests, ReusedChunksAcrossFramesStayCorrect)
{
    // Every frame fills more than one chunk, and frames retire into the pool while the GPU may still run them
    constexpr int frames = 10;
    constexpr int draws = 200;

    auto pipeline = compileWithDynamicSlots (fullscreenVertex, drawAndMaterialFragment, { { 2, 0 }, { 2, 1 } });
    ASSERT_NE (pipeline, nullptr);

    std::vector<GpuTarget::Ptr> targets;
    std::optional<GpuFrame> lastFrame;

    for (int frameIndex = 0; frameIndex < frames; ++frameIndex)
    {
        auto target = GpuTarget::create (device, draws, 1);
        ASSERT_NE (target, nullptr);

        auto frame = GpuFrame::begin (device);
        auto pass = beginColumns (*target, frame, pipeline);
        for (int index = 0; index < draws; ++index)
            drawColumn (pass, frameIndex, index);

        pass.finish();
        EXPECT_TRUE (frame.submit());

        targets.push_back (std::move (target));
        lastFrame.emplace (std::move (frame));
    }

    ASSERT_TRUE (lastFrame.has_value());
    EXPECT_TRUE (lastFrame->waitForGPU().wasOk());

    for (int frameIndex = 0; frameIndex < frames; ++frameIndex)
    {
        const auto pixels = readRow (*targets[(size_t) frameIndex], draws);
        if (pixels.empty())
            return;

        for (int index = 0; index < draws; ++index)
            expectColumn (pixels, index, colorOf (frameIndex, index), "frame");
    }
}

TEST_P (GpuRenderPassDynamicUniformTests, PipelinesWithStaticAndDynamicLayoutsInterleave)
{
    constexpr int draws = 64;

    auto target = GpuTarget::create (device, draws, 1);
    ASSERT_NE (target, nullptr);

    auto dynamicPipeline = compileWithDynamicSlots (fullscreenVertex, drawAndMaterialFragment, { { 2, 0 }, { 2, 1 } });
    auto staticPipeline = compileWithDynamicSlots (fullscreenVertex, drawAndMaterialFragment, {});
    auto drawOnlyPipeline = compileWithDynamicSlots (fullscreenVertex, drawAndMaterialFragment, { { 2, 0 } });
    ASSERT_NE (dynamicPipeline, nullptr);
    ASSERT_NE (staticPipeline, nullptr);
    ASSERT_NE (drawOnlyPipeline, nullptr);

    const GpuPipeline::Ptr pipelines[] = { dynamicPipeline, staticPipeline, drawOnlyPipeline };

    auto frame = GpuFrame::begin (device);
    auto pass = beginColumns (*target, frame, dynamicPipeline);

    // Every draw switches the layout of set 2, and some keep blocks the previous layout uploaded
    for (int index = 0; index < draws; ++index)
    {
        pass.setPipeline (pipelines[index % 3]);
        drawColumn (pass, 0, index);
    }

    pass.finish();
    EXPECT_TRUE (frame.submit());
    EXPECT_TRUE (frame.waitForGPU().wasOk());

    const auto pixels = readRow (*target, draws);
    if (pixels.empty())
        return;

    for (int index = 0; index < draws; ++index)
        expectColumn (pixels, index, colorOf (0, index), "draw");
}

TEST_P (GpuRenderPassDynamicUniformTests, ThreeDynamicBlocksInOneSetKeepTheirOrder)
{
    // The vertex stage reads only the highest binding, so native slots and bindings may be counted apart
    constexpr const char* vertex = R"(#version 450
layout(set = 2, binding = 12) uniform LightBlock { vec4 value; } light;
layout(location = 0) out vec2 uv;
layout(location = 1) flat out float lightValue;
void main()
{
    uv = vec2 ((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    lightValue = light.value.x;
    gl_Position = vec4 (uv * 2.0 - 1.0, 0.0, 1.0);
})";

    constexpr const char* fragment = R"(#version 450
layout(set = 2, binding = 0) uniform DrawBlock { vec4 value; } draw;
layout(set = 2, binding = 1) uniform MaterialBlock { vec4 value; } material;
layout(set = 2, binding = 12) uniform LightBlock { vec4 value; } light;
layout(location = 0) in vec2 uv;
layout(location = 1) flat in float lightValue;
layout(location = 0) out vec4 color;
void main() { color = vec4 (draw.value.x, material.value.x, lightValue, light.value.w); })";

    constexpr int draws = 16;

    auto target = GpuTarget::create (device, draws, 1);
    ASSERT_NE (target, nullptr);

    auto pipeline = compileWithDynamicSlots (vertex, fragment, { { 2, 12 }, { 2, 1 }, { 2, 0 } });
    ASSERT_NE (pipeline, nullptr);

    const auto colorAt = [] (int index) -> std::array<int, 3>
    {
        // Each block changes on its own cadence, so a swapped offset shows up as a wrong channel
        return { 10 + index * 15, 200 - (index / 2) * 20, 30 + (index / 4) * 50 };
    };

    auto frame = GpuFrame::begin (device);
    auto pass = target->beginRenderPass (frame, { true, GpuColor::transparentBlack() });
    pass.setPipeline (pipeline);

    for (int index = 0; index < draws; ++index)
    {
        const auto color = colorAt (index);
        const auto draw = Block::of (color[0], 0, 0);
        const auto material = Block::of (color[1], 0, 0);
        const auto light = Block::of (color[2], 0, 0, 255);

        pass.setUniformBuffer (2, 0, draw.value, sizeof (draw.value));
        pass.setUniformBuffer (2, 1, material.value, sizeof (material.value));
        pass.setUniformBuffer (2, 12, light.value, sizeof (light.value));
        pass.setViewport ((float) index, 0.0f, 1.0f, 1.0f);
        EXPECT_TRUE (pass.draw (3));
    }

    pass.finish();
    EXPECT_TRUE (frame.submit());
    EXPECT_TRUE (frame.waitForGPU().wasOk());

    const auto pixels = readRow (*target, draws);
    if (pixels.empty())
        return;

    for (int index = 0; index < draws; ++index)
        expectColumn (pixels, index, colorAt (index), "draw");
}

INSTANTIATE_TEST_SUITE_P (GpuRenderPass,
                          GpuRenderPassDynamicUniformTests,
                          ::testing::ValuesIn (GpuComputePassBackendTests::getCompiledPlatforms()),
                          GpuComputePassBackendTests::getTestNameSuffix);

//==============================================================================
// Real devices - pipelines compiled from the same shaders share their shader modules
//==============================================================================

class GpuPipelineSharedModuleTests
    : public GpuComputePassDeviceFixture
    , public ::testing::WithParamInterface<GpuPlatform>
{
protected:
    void SetUp() override { openDevice (GetParam()); }

    static constexpr const char* solidFragment = R"(#version 450
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() { color = vec4 (0.25, 0.5, 0.75, 1.0); })";

    static constexpr const char* otherFragment = R"(#version 450
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() { color = vec4 (1.0, 0.0, 0.0, 1.0); })";

    GpuPipeline::Ptr compile (const char* fragment, bool blend)
    {
        GpuPipelineOptions options;
        auto& colorTarget = options.colorTargets.emplace_back();
        colorTarget.format = GpuTextureFormat::rgba8unorm;
        colorTarget.blendEnabled = blend;

        auto compiled = GpuPipeline::compileFromGlsl (device, fullscreenVertex, fragment, options);
        EXPECT_TRUE (compiled.wasOk()) << compiled.getErrorMessage();
        return compiled.wasOk() ? compiled.getValue() : nullptr;
    }
};

TEST_P (GpuPipelineSharedModuleTests, PipelinesOfTheSameShadersShareTheirModules)
{
    const auto before = device->getShaderModuleCountForTesting();

    auto opaque = compile (solidFragment, false);
    auto blended = compile (solidFragment, true);
    ASSERT_NE (opaque, nullptr);
    ASSERT_NE (blended, nullptr);

    // One vertex and one fragment module, whatever the pipeline state
    EXPECT_EQ (device->getShaderModuleCountForTesting() - before, 2);

    // Another fragment shader adds its own module and reuses the vertex one
    auto other = compile (otherFragment, false);
    ASSERT_NE (other, nullptr);
    EXPECT_EQ (device->getShaderModuleCountForTesting() - before, 3);
}

TEST_P (GpuPipelineSharedModuleTests, PipelinesSharingModulesRenderTheirOwnState)
{
    auto opaque = compile (solidFragment, false);
    auto blended = compile (solidFragment, true);
    ASSERT_NE (opaque, nullptr);
    ASSERT_NE (blended, nullptr);

    auto target = GpuTarget::create (device, 2, 1);
    ASSERT_NE (target, nullptr);

    auto frame = GpuFrame::begin (device);
    auto pass = target->beginRenderPass (frame, { true, GpuColor::transparentBlack() });

    pass.setPipeline (opaque);
    pass.setViewport (0.0f, 0.0f, 1.0f, 1.0f);
    EXPECT_TRUE (pass.draw (3));

    pass.setPipeline (blended);
    pass.setViewport (1.0f, 0.0f, 1.0f, 1.0f);
    EXPECT_TRUE (pass.draw (3));

    pass.finish();
    EXPECT_TRUE (frame.submit());
    EXPECT_TRUE (frame.waitForGPU().wasOk());

    std::vector<uint8_t> pixels (2 * 4);
    if (! readbackCompleted (target->readPixels (pixels.data(), pixels.size())))
        return;

    for (int column = 0; column < 2; ++column)
    {
        const auto* pixel = pixels.data() + column * 4;
        EXPECT_NEAR (pixel[0], 64, 1) << "column " << column;
        EXPECT_NEAR (pixel[1], 128, 1) << "column " << column;
        EXPECT_NEAR (pixel[2], 191, 1) << "column " << column;
        EXPECT_EQ (pixel[3], 255) << "column " << column;
    }
}

TEST_P (GpuPipelineSharedModuleTests, StagesSharingATextureDeclarationCompileWhenOnlyOneSamplesIt)
{
    // Shaders built on a common prelude declare every resource in both stages, and the vertex
    // stage, which never samples the texture, must not have the pipeline take it for unfilterable
    constexpr const char* vertex = R"(#version 450
layout(set = 0, binding = 0) uniform texture2D source;
layout(set = 0, binding = 1) uniform sampler sourceSampler;
layout(location = 0) out vec2 uv;
void main()
{
    uv = vec2 ((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4 (uv * 2.0 - 1.0, 0.0, 1.0);
})";

    constexpr const char* fragment = R"(#version 450
layout(set = 0, binding = 0) uniform texture2D source;
layout(set = 0, binding = 1) uniform sampler sourceSampler;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() { color = texture (sampler2D (source, sourceSampler), uv); })";

    GpuPipelineOptions options;
    auto& colorTarget = options.colorTargets.emplace_back();
    colorTarget.format = GpuTextureFormat::rgba8unorm;
    colorTarget.blendEnabled = false;

    auto compiled = GpuPipeline::compileFromGlsl (device, vertex, fragment, options);
    ASSERT_TRUE (compiled.wasOk()) << compiled.getErrorMessage();

    const uint8 green[4] = { 0, 255, 0, 255 };
    auto texture = GpuTexture::create (device, GpuTextureDesc (1, 1, GpuTextureFormat::rgba8unorm));
    ASSERT_NE (texture, nullptr);

    GpuTextureDataDesc data;
    data.data = green;
    ASSERT_TRUE (texture->upload (data));

    auto target = GpuTarget::create (device, 1, 1);
    ASSERT_NE (target, nullptr);

    auto frame = GpuFrame::begin (device);
    auto pass = target->beginRenderPass (frame, { true, GpuColor::transparentBlack() });
    pass.setPipeline (compiled.getValue());
    pass.setTexture (0, 0, texture);
    EXPECT_TRUE (pass.draw (3));
    pass.finish();
    EXPECT_TRUE (frame.submit());
    EXPECT_TRUE (frame.waitForGPU().wasOk());

    std::vector<uint8> pixels (4);
    if (! readbackCompleted (target->readPixels (pixels.data(), pixels.size())))
        return;

    EXPECT_LE (pixels[0], 5);
    EXPECT_GE (pixels[1], 250);
}

TEST_P (GpuPipelineSharedModuleTests, ReleasedShaderCachesKeepCompiledPipelinesDrawing)
{
    auto pipeline = compile (solidFragment, false);
    ASSERT_NE (pipeline, nullptr);
    ASSERT_GT (device->getShaderModuleCountForTesting(), 0);

    device->releaseUnusedResources (withBitValueCleared (GpuUnusedResources::all, GpuUnusedResources::shaderCaches));
    EXPECT_GT (device->getShaderModuleCountForTesting(), 0);

    device->releaseUnusedResources (GpuUnusedResources::shaderCaches);
    EXPECT_EQ (device->getShaderModuleCountForTesting(), 0);

    auto target = GpuTarget::create (device, 1, 1);
    ASSERT_NE (target, nullptr);

    auto frame = GpuFrame::begin (device);
    auto pass = target->beginRenderPass (frame, { true, GpuColor::transparentBlack() });
    pass.setPipeline (pipeline);
    EXPECT_TRUE (pass.draw (3));
    pass.finish();
    EXPECT_TRUE (frame.submit());
    EXPECT_TRUE (frame.waitForGPU().wasOk());

    std::vector<uint8_t> pixels (4);
    if (! readbackCompleted (target->readPixels (pixels.data(), pixels.size())))
        return;

    EXPECT_NEAR (pixels[0], 64, 1);
    EXPECT_NEAR (pixels[1], 128, 1);
    EXPECT_NEAR (pixels[2], 191, 1);
}

TEST_P (GpuPipelineSharedModuleTests, ReleasedFrameResourcesLetGoOfWhatFinishedFramesHeld)
{
    auto pipeline = compile (solidFragment, false);
    ASSERT_NE (pipeline, nullptr);

    auto target = GpuTarget::create (device, 1, 1);
    ASSERT_NE (target, nullptr);

    const auto held = pipeline->getReferenceCount();

    {
        auto frame = GpuFrame::begin (device);
        auto pass = target->beginRenderPass (frame, { true, GpuColor::transparentBlack() });
        pass.setPipeline (pipeline);
        EXPECT_TRUE (pass.draw (3));
        pass.finish();
        EXPECT_TRUE (frame.submit());
    }

    // A frame that was not waited for keeps what it drew with for the frames that follow
    EXPECT_GT (pipeline->getReferenceCount(), held);

    device->releaseUnusedResources (GpuUnusedResources::shaderCaches);
    EXPECT_GT (pipeline->getReferenceCount(), held);

    // Reading back waits for the GPU: a backend keeps what the GPU may still be using
    std::vector<uint8_t> pixels (4);
    if (! readbackCompleted (target->readPixels (pixels.data(), pixels.size())))
        return;

    device->releaseUnusedResources (GpuUnusedResources::frameResources);
    EXPECT_EQ (pipeline->getReferenceCount(), held);
}

INSTANTIATE_TEST_SUITE_P (GpuPipeline,
                          GpuPipelineSharedModuleTests,
                          ::testing::ValuesIn (GpuComputePassBackendTests::getCompiledPlatforms()),
                          GpuComputePassBackendTests::getTestNameSuffix);

#endif

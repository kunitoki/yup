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

#include <map>
#include <regex>
#include <set>

#include <yup_shading/yup_shading.h>

using namespace yup;

//==============================================================================
// Shared test helpers (used by both ShaderBundleTests and compiler tests)
//==============================================================================

namespace
{

constexpr const char* kShaderBundleMinimalVertexGLSL = R"glsl(
#version 450
void main()
{
    gl_Position = vec4(0.0);
}
)glsl";

constexpr const char* kShaderBundleMinimalFragmentGLSL = R"glsl(
#version 450
layout(location = 0) out vec4 outColor;
void main()
{
    outColor = vec4(1.0);
}
)glsl";

ShaderInfo makeSyntheticShaderInfo (ShaderStage stage, ShaderLanguage language)
{
    ShaderInfo info;
    info.stage = stage;
    info.language = language;
    info.entryPoint = "main";
    info.source = "void main() {}";

    info.reflection.positionInvariant = true;
    info.reflection.capabilities = { "Shader" };
    info.reflection.extensions = { "SPV_KHR_16bit_storage" };

    ShaderReflection::EntryPoint ep;
    ep.name = "main";
    ep.stage = stage;
    info.reflection.entryPoints = { ep };

    ShaderReflection::WorkgroupSize wgs;
    wgs.x = 32;
    wgs.y = 1;
    wgs.z = 1;
    wgs.usesSpecializationConstants = false;
    info.reflection.workgroupSize = wgs;

    ShaderReflection::ResourceBinding ub;
    ub.name = "GlobalUniforms";
    ub.type = ShaderReflection::ResourceType::uniformBuffer;
    ub.set = 0;
    ub.binding = 0;
    ub.baseType = ShaderReflection::BaseType::structType;
    ub.blockSize = 64;

    ShaderReflection::ResourceMember member;
    member.name = "transform";
    member.offset = 0;
    member.size = 64;
    member.baseType = ShaderReflection::BaseType::float32;
    member.vecSize = 4;
    member.columns = 4;
    member.bitWidth = 32;
    ub.members = { member };
    info.reflection.uniformBuffers = { ub };

    return info;
}

void verifyShaderInfoEqual (const ShaderInfo& a, const ShaderInfo& b)
{
    EXPECT_EQ (a.stage, b.stage);
    EXPECT_EQ (a.language, b.language);
    EXPECT_EQ (a.entryPoint, b.entryPoint);
    EXPECT_EQ (a.source, b.source);

    EXPECT_EQ (a.reflection.positionInvariant, b.reflection.positionInvariant);
    EXPECT_EQ (a.reflection.capabilities, b.reflection.capabilities);
    EXPECT_EQ (a.reflection.extensions, b.reflection.extensions);

    ASSERT_EQ (a.reflection.entryPoints.size(), b.reflection.entryPoints.size());
    if (! a.reflection.entryPoints.empty())
    {
        EXPECT_EQ (a.reflection.entryPoints[0].name, b.reflection.entryPoints[0].name);
        EXPECT_EQ (a.reflection.entryPoints[0].stage, b.reflection.entryPoints[0].stage);
    }

    EXPECT_EQ (a.reflection.workgroupSize.x, b.reflection.workgroupSize.x);
    EXPECT_EQ (a.reflection.workgroupSize.y, b.reflection.workgroupSize.y);
    EXPECT_EQ (a.reflection.workgroupSize.z, b.reflection.workgroupSize.z);

    ASSERT_EQ (a.reflection.uniformBuffers.size(), b.reflection.uniformBuffers.size());
    if (! a.reflection.uniformBuffers.empty())
    {
        const auto& ubA = a.reflection.uniformBuffers[0];
        const auto& ubB = b.reflection.uniformBuffers[0];
        EXPECT_EQ (ubA.name, ubB.name);
        EXPECT_EQ (ubA.type, ubB.type);
        EXPECT_EQ (ubA.set, ubB.set);
        EXPECT_EQ (ubA.binding, ubB.binding);
        EXPECT_EQ (ubA.blockSize, ubB.blockSize);

        ASSERT_EQ (ubA.members.size(), ubB.members.size());
        if (! ubA.members.empty())
        {
            EXPECT_EQ (ubA.members[0].name, ubB.members[0].name);
            EXPECT_EQ (ubA.members[0].offset, ubB.members[0].offset);
            EXPECT_EQ (ubA.members[0].size, ubB.members[0].size);
            EXPECT_EQ (ubA.members[0].baseType, ubB.members[0].baseType);
        }
    }
}

} // namespace

//==============================================================================
// ShaderBundle tests — always compiled (no transpiler dependency)
//==============================================================================

class ShaderBundleTests : public ::testing::Test
{
protected:
    void SetUp() override {}

    void TearDown() override {}

    /** The bytes of an uncompressed bundle holding every kind of chunk the loader reads. */
    static MemoryBlock makeBundleWithEveryChunk()
    {
        auto info = makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::spirv);
        info.inputSource = "void main() {}";
        info.binary = MemoryBlock ("module", 6);

        ShaderReflection::ResourceBinding storage;
        storage.name = "Particles";
        storage.type = ShaderReflection::ResourceType::storageBuffer;
        storage.readOnly = true;
        info.reflection.storageBuffers = { storage };

        ShaderBundle bundle;
        bundle.addShader (info);
        bundle.setSPIRV (ShaderStage::fragment, ShaderLanguage::glsl, MemoryBlock ("spirv", 5));

        MemoryBlock bytes;
        EXPECT_TRUE (bundle.saveToMemoryBlock (bytes, ShaderBundle::Compression::none).wasOk());
        return bytes;
    }

    /** Returns where the first chunk tagged @p fourcc starts in @p bundle, or 0 without one. */
    static size_t findChunk (const MemoryBlock& bundle, const char* fourcc)
    {
        const auto* bytes = static_cast<const char*> (bundle.getData());

        for (size_t offset = 12; offset + 8 <= bundle.getSize(); ++offset)
        {
            if (std::memcmp (bytes + offset, fourcc, 4) == 0)
                return offset;
        }

        return 0;
    }

    static uint32 getUInt32 (const MemoryBlock& bundle, size_t offset)
    {
        return ByteOrder::littleEndianInt (static_cast<const char*> (bundle.getData()) + offset);
    }

    static void setUInt32 (MemoryBlock& bundle, size_t offset, uint32 value)
    {
        for (size_t i = 0; i < 4; ++i)
            bundle[offset + i] = static_cast<char> (value >> (8 * i));
    }
};

TEST_F (ShaderBundleTests, RoundtripEmptyBundle)
{
    ShaderBundle original;

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    EXPECT_TRUE (loaded.getReference().getShaders().empty());
}

TEST_F (ShaderBundleTests, RoundtripInputSourcePreserved)
{
    const String source = "void main() { gl_Position = vec4(1.0); }";

    auto info = makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl);
    info.inputSource = source;

    ShaderBundle bundle;
    bundle.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (bundle.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loadedInfo = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (loadedInfo, nullptr);
    EXPECT_EQ (loadedInfo->inputSource, source);
}

TEST_F (ShaderBundleTests, RoundtripWithShaders)
{
    ShaderBundle original;

    const auto info = makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl);
    original.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto& shaders = loaded.getReference().getShaders();
    ASSERT_EQ (shaders.size(), 1u);
    verifyShaderInfoEqual (shaders[0], info);
}

TEST_F (ShaderBundleTests, RoundtripMultipleShaders)
{
    ShaderBundle original;

    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::hlsl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::glsl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    EXPECT_EQ (loaded.getReference().getShaders().size(), 3u);
}

TEST_F (ShaderBundleTests, FindShaderReturnsCorrectVariant)
{
    ShaderBundle bundle;
    bundle.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));
    bundle.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::hlsl));
    bundle.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::glsl));

    EXPECT_NE (bundle.findShader (ShaderStage::vertex, ShaderLanguage::msl), nullptr);
    EXPECT_NE (bundle.findShader (ShaderStage::vertex, ShaderLanguage::hlsl), nullptr);
    EXPECT_NE (bundle.findShader (ShaderStage::fragment, ShaderLanguage::glsl), nullptr);
    EXPECT_EQ (bundle.findShader (ShaderStage::vertex, ShaderLanguage::glsl), nullptr);
    EXPECT_EQ (bundle.findShader (ShaderStage::fragment, ShaderLanguage::msl), nullptr);
}

TEST_F (ShaderBundleTests, FindShaderAfterRoundtrip)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::hlsl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    EXPECT_NE (loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::msl), nullptr);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::hlsl), nullptr);
    EXPECT_EQ (loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::hlsl), nullptr);
}

TEST_F (ShaderBundleTests, LoadFromInvalidDataFails)
{
    const uint8_t garbage[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03, 0x04 };
    auto result = ShaderBundle::loadFromData (garbage, sizeof (garbage));
    EXPECT_FALSE (result.wasOk());
}

TEST_F (ShaderBundleTests, LoadFromEmptyDataFails)
{
    auto result = ShaderBundle::loadFromData (nullptr, 0);
    EXPECT_FALSE (result.wasOk());
}

TEST_F (ShaderBundleTests, WrongMagicRejected)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    // Corrupt the RIFF magic (first 4 bytes)
    if (mem.getSize() >= 4)
    {
        mem[0] = 'X';
        mem[1] = 'X';
        mem[2] = 'X';
        mem[3] = 'X';
    }

    auto result = ShaderBundle::loadFromMemoryBlock (mem);
    EXPECT_FALSE (result.wasOk());
}

TEST_F (ShaderBundleTests, WrongFormTypeRejected)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    // Corrupt the form type at bytes 8-11 (after "RIFF" + size)
    if (mem.getSize() >= 12)
    {
        mem[8] = 'X';
        mem[9] = 'X';
        mem[10] = 'X';
        mem[11] = 'X';
    }

    auto result = ShaderBundle::loadFromMemoryBlock (mem);
    EXPECT_FALSE (result.wasOk());
}

TEST_F (ShaderBundleTests, SaveToFileAndLoadBack)
{
    const auto tmpFile = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_shader_bundle_test.ysl");

    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::msl));

    ASSERT_TRUE (original.saveToFile (tmpFile).wasOk());
    ASSERT_TRUE (tmpFile.existsAsFile());

    auto loaded = ShaderBundle::loadFromFile (tmpFile);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    EXPECT_EQ (loaded.getReference().getShaders().size(), 1u);

    tmpFile.deleteFile();
}

TEST_F (ShaderBundleTests, SPIRVStoredAndRecovered)
{
    ShaderBundle original;

    MemoryBlock spirv (16, false);
    for (size_t i = 0; i < 16; ++i)
        static_cast<uint8_t*> (spirv.getData())[i] = static_cast<uint8_t> (i);

    original.setSPIRV (ShaderStage::vertex, ShaderLanguage::glsl, spirv);
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();
    EXPECT_EQ (loaded.getReference().getShaders().size(), 1u);
}

TEST_F (ShaderBundleTests, GetSPIRVReturnsStageModuleAfterRoundtrip)
{
    ShaderBundle original;

    MemoryBlock spirv (16, false);
    for (size_t i = 0; i < 16; ++i)
        static_cast<uint8_t*> (spirv.getData())[i] = static_cast<uint8_t> (i);

    original.setSPIRV (ShaderStage::vertex, ShaderLanguage::glsl, spirv);
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* recovered = loaded.getReference().getSPIRV (ShaderStage::vertex);
    ASSERT_NE (recovered, nullptr);
    EXPECT_EQ (*recovered, spirv);
}

TEST_F (ShaderBundleTests, GetSPIRVReturnsNullForMissingStage)
{
    ShaderBundle bundle;
    bundle.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));

    EXPECT_EQ (bundle.getSPIRV (ShaderStage::vertex), nullptr);
    EXPECT_EQ (bundle.getSPIRV (ShaderStage::fragment), nullptr);
}

TEST_F (ShaderBundleTests, RoundtripBinaryPayloadPreserved)
{
    auto info = makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::spirv);
    info.source = {};

    // Odd length, so the chunk padding is exercised too
    MemoryBlock binary (13, false);
    for (size_t i = 0; i < binary.getSize(); ++i)
        static_cast<uint8_t*> (binary.getData())[i] = static_cast<uint8_t> (0xa0 + i);

    info.binary = binary;

    ShaderBundle original;
    original.addShader (info);
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::msl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* spirvInfo = loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::spirv);
    ASSERT_NE (spirvInfo, nullptr);
    EXPECT_EQ (spirvInfo->binary, binary);
    EXPECT_TRUE (spirvInfo->source.isEmpty());

    const auto* mslInfo = loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::msl);
    ASSERT_NE (mslInfo, nullptr);
    EXPECT_TRUE (mslInfo->binary.isEmpty());
}

TEST_F (ShaderBundleTests, RoundtripAllThreeLanguages)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::hlsl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    ASSERT_EQ (loaded.getReference().getShaders().size(), 3u);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl), nullptr);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::hlsl), nullptr);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::msl), nullptr);
}

TEST_F (ShaderBundleTests, RoundtripVertexAndFragmentStages)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::glsl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::msl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    ASSERT_EQ (loaded.getReference().getShaders().size(), 4u);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl), nullptr);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::msl), nullptr);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::glsl), nullptr);
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::msl), nullptr);
}

TEST_F (ShaderBundleTests, RoundtripExactShaderContent)
{
    const auto vert = makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl);
    const auto frag = makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::hlsl);

    ShaderBundle original;
    original.addShader (vert);
    original.addShader (frag);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loadedVert = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (loadedVert, nullptr);
    verifyShaderInfoEqual (*loadedVert, vert);

    const auto* loadedFrag = loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::hlsl);
    ASSERT_NE (loadedFrag, nullptr);
    verifyShaderInfoEqual (*loadedFrag, frag);
}

TEST_F (ShaderBundleTests, RoundtripShaderOrderPreserved)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::msl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::glsl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto& shaders = loaded.getReference().getShaders();
    ASSERT_EQ (shaders.size(), 3u);
    EXPECT_EQ (shaders[0].stage, ShaderStage::vertex);
    EXPECT_EQ (shaders[0].language, ShaderLanguage::glsl);
    EXPECT_EQ (shaders[1].stage, ShaderStage::vertex);
    EXPECT_EQ (shaders[1].language, ShaderLanguage::msl);
    EXPECT_EQ (shaders[2].stage, ShaderStage::fragment);
    EXPECT_EQ (shaders[2].language, ShaderLanguage::glsl);
}

TEST_F (ShaderBundleTests, RoundtripStorageBuffersInReflection)
{
    ShaderInfo info;
    info.stage = ShaderStage::vertex;
    info.language = ShaderLanguage::glsl;
    info.entryPoint = "main";
    info.source = "void main() {}";

    ShaderReflection::ResourceBinding sb;
    sb.name = "StorageData";
    sb.type = ShaderReflection::ResourceType::storageBuffer;
    sb.set = 0;
    sb.binding = 1;
    sb.blockSize = 256;
    info.reflection.storageBuffers = { sb };

    ShaderBundle original;
    original.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loadedInfo = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (loadedInfo, nullptr);
    ASSERT_EQ (loadedInfo->reflection.storageBuffers.size(), 1u);
    EXPECT_EQ (loadedInfo->reflection.storageBuffers[0].name, String ("StorageData"));
    EXPECT_EQ (loadedInfo->reflection.storageBuffers[0].binding, 1u);
    EXPECT_EQ (loadedInfo->reflection.storageBuffers[0].blockSize, 256u);
}

TEST_F (ShaderBundleTests, RoundtripReadOnlyStorageBuffersInReflection)
{
    ShaderInfo info;
    info.stage = ShaderStage::fragment;
    info.language = ShaderLanguage::msl;
    info.entryPoint = "main";
    info.source = "void main() {}";

    ShaderReflection::ResourceBinding readOnly;
    readOnly.name = "Lights";
    readOnly.type = ShaderReflection::ResourceType::storageBuffer;
    readOnly.binding = 0;
    readOnly.readOnly = true;

    ShaderReflection::ResourceBinding writable;
    writable.name = "Counters";
    writable.type = ShaderReflection::ResourceType::storageBuffer;
    writable.binding = 1;

    info.reflection.storageBuffers = { readOnly, writable };

    ShaderReflection::ResourceBinding ub;
    ub.name = "Params";
    ub.binding = 2;
    ub.blockSize = 16;
    info.reflection.uniformBuffers = { ub };

    ShaderBundle original;
    original.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loadedInfo = loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::msl);
    ASSERT_NE (loadedInfo, nullptr);
    ASSERT_EQ (loadedInfo->reflection.storageBuffers.size(), 2u);
    EXPECT_EQ (loadedInfo->reflection.storageBuffers[0].name, String ("Lights"));
    EXPECT_TRUE (loadedInfo->reflection.storageBuffers[0].readOnly);
    EXPECT_EQ (loadedInfo->reflection.storageBuffers[1].name, String ("Counters"));
    EXPECT_FALSE (loadedInfo->reflection.storageBuffers[1].readOnly);

    ASSERT_EQ (loadedInfo->reflection.uniformBuffers.size(), 1u);
    EXPECT_EQ (loadedInfo->reflection.uniformBuffers[0].name, String ("Params"));
    EXPECT_EQ (loadedInfo->reflection.uniformBuffers[0].blockSize, 16u);
}

TEST_F (ShaderBundleTests, RoundtripSpecializationConstantsInReflection)
{
    ShaderInfo info;
    info.stage = ShaderStage::vertex;
    info.language = ShaderLanguage::glsl;
    info.entryPoint = "main";
    info.source = "void main() {}";

    ShaderReflection::SpecializationConstant sc;
    sc.name = "LOCAL_SIZE";
    sc.constantId = 3;
    sc.baseType = ShaderReflection::BaseType::uint32;
    sc.bitWidth = 32;
    info.reflection.specConstants = { sc };

    ShaderBundle original;
    original.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loadedInfo = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (loadedInfo, nullptr);
    ASSERT_EQ (loadedInfo->reflection.specConstants.size(), 1u);
    EXPECT_EQ (loadedInfo->reflection.specConstants[0].name, String ("LOCAL_SIZE"));
    EXPECT_EQ (loadedInfo->reflection.specConstants[0].constantId, 3u);
    EXPECT_EQ (loadedInfo->reflection.specConstants[0].bitWidth, 32u);
}

TEST_F (ShaderBundleTests, RoundtripStageInputsAndOutputsInReflection)
{
    ShaderInfo info;
    info.stage = ShaderStage::vertex;
    info.language = ShaderLanguage::glsl;
    info.entryPoint = "main";
    info.source = "void main() {}";

    ShaderReflection::ResourceBinding input;
    input.name = "inPosition";
    input.type = ShaderReflection::ResourceType::stageInput;
    input.location = 0;
    input.baseType = ShaderReflection::BaseType::float32;
    input.vecSize = 4;
    info.reflection.stageInputs = { input };

    ShaderReflection::ResourceBinding output;
    output.name = "outColor";
    output.type = ShaderReflection::ResourceType::stageOutput;
    output.location = 0;
    output.baseType = ShaderReflection::BaseType::float32;
    output.vecSize = 4;
    info.reflection.stageOutputs = { output };

    ShaderBundle original;
    original.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loadedInfo = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (loadedInfo, nullptr);
    ASSERT_EQ (loadedInfo->reflection.stageInputs.size(), 1u);
    EXPECT_EQ (loadedInfo->reflection.stageInputs[0].name, String ("inPosition"));
    ASSERT_EQ (loadedInfo->reflection.stageOutputs.size(), 1u);
    EXPECT_EQ (loadedInfo->reflection.stageOutputs[0].name, String ("outColor"));
}

TEST_F (ShaderBundleTests, RoundtripUnicodeInputSource)
{
    const String unicodeSource = String (L"// 日本語 éàü shader\nvoid main() {}");

    auto info = makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl);
    info.inputSource = unicodeSource;

    ShaderBundle original;
    original.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loadedInfo = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (loadedInfo, nullptr);
    EXPECT_EQ (loadedInfo->inputSource, unicodeSource);
}

TEST_F (ShaderBundleTests, RoundtripOddLengthSource)
{
    for (const char* src : { "a", "abc", "abcde" })
    {
        auto info = makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl);
        info.inputSource = src;

        ShaderBundle original;
        original.addShader (info);

        MemoryBlock mem;
        ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk()) << "source: " << src;

        auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
        ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage() << " source: " << src;

        const auto* loadedInfo = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
        ASSERT_NE (loadedInfo, nullptr) << "source: " << src;
        EXPECT_EQ (loadedInfo->inputSource, String (src));
    }
}

TEST_F (ShaderBundleTests, RoundtripEmptyShaderSourceAndEntryPoint)
{
    ShaderInfo info;
    info.stage = ShaderStage::vertex;
    info.language = ShaderLanguage::glsl;
    info.entryPoint = "";
    info.source = "";

    ShaderBundle original;
    original.addShader (info);

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* loaded_info = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (loaded_info, nullptr);
    EXPECT_EQ (loaded_info->entryPoint, String());
    EXPECT_EQ (loaded_info->source, String());
}

TEST_F (ShaderBundleTests, VersionTooHighRejected)
{
    ShaderBundle original;

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem, ShaderBundle::Compression::none).wasOk());
    ASSERT_GE (mem.getSize(), 24u);

    // Version field is at bytes 20-23 (big-endian uint32 written by writeInt).
    // kCurrentVersion == 1, stored as [0x00, 0x00, 0x00, 0x01].
    // Setting the most-significant byte to 0xFF makes version >> 1.
    auto* bytes = static_cast<uint8_t*> (mem.getData());
    bytes[20] = 0xFF;

    auto result = ShaderBundle::loadFromMemoryBlock (mem);
    EXPECT_FALSE (result.wasOk());
}

TEST_F (ShaderBundleTests, TruncatedStreamFails)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));

    MemoryBlock full;
    ASSERT_TRUE (original.saveToMemoryBlock (full).wasOk());

    // Try loading a buffer truncated to every power-of-two size up to half the real size.
    for (size_t truncLen = 4; truncLen < full.getSize() / 2; truncLen *= 2)
    {
        auto result = ShaderBundle::loadFromData (full.getData(), truncLen);
        EXPECT_FALSE (result.wasOk()) << "Expected failure for truncLen=" << truncLen;
    }
}

TEST_F (ShaderBundleTests, OverwriteExistingFileSucceeds)
{
    const auto tmpFile = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_shader_bundle_overwrite_test.ysl");

    // First save
    ShaderBundle first;
    ASSERT_TRUE (first.saveToFile (tmpFile).wasOk());

    // Second save to same path
    ShaderBundle second;
    second.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));
    ASSERT_TRUE (second.saveToFile (tmpFile).wasOk());

    auto loaded = ShaderBundle::loadFromFile (tmpFile);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();
    EXPECT_EQ (loaded.getReference().getShaders().size(), 1u);

    tmpFile.deleteFile();
}

TEST_F (ShaderBundleTests, FailedSavePreservesExistingBundle)
{
    TemporaryFile target (".ysl");
    ShaderBundle bundle;
    ASSERT_TRUE (bundle.saveToFile (target.getFile()).wasOk());

    for (int i = 0; i < 257; ++i)
        bundle.addShader (ShaderInfo {});

    EXPECT_TRUE (bundle.saveToFile (target.getFile()).failed());
    const auto loaded = ShaderBundle::loadFromFile (target.getFile());
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();
    EXPECT_TRUE (loaded.getReference().getShaders().empty());
}

TEST_F (ShaderBundleTests, MultipleRoundtripsProduceSameResult)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::msl));

    MemoryBlock mem1;
    ASSERT_TRUE (original.saveToMemoryBlock (mem1).wasOk());

    auto loaded1 = ShaderBundle::loadFromMemoryBlock (mem1);
    ASSERT_TRUE (loaded1.wasOk()) << loaded1.getErrorMessage();

    MemoryBlock mem2;
    ASSERT_TRUE (loaded1.getReference().saveToMemoryBlock (mem2).wasOk());

    // Both serialised forms must be byte-identical.
    ASSERT_EQ (mem1.getSize(), mem2.getSize());
    EXPECT_EQ (memcmp (mem1.getData(), mem2.getData(), mem1.getSize()), 0);
}

TEST_F (ShaderBundleTests, SaveAndLoadViaStreamDirectly)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::hlsl));

    MemoryBlock mem;
    {
        MemoryOutputStream mos (mem, false);
        ASSERT_TRUE (original.saveToStream (mos).wasOk());
    }

    {
        MemoryInputStream mis (mem, false);
        auto loaded = ShaderBundle::loadFromStream (mis);
        ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

        ASSERT_EQ (loaded.getReference().getShaders().size(), 1u);
        EXPECT_EQ (loaded.getReference().getShaders()[0].stage, ShaderStage::vertex);
        EXPECT_EQ (loaded.getReference().getShaders()[0].language, ShaderLanguage::hlsl);
    }
}

TEST_F (ShaderBundleTests, LoadsBundleAcrossShortReads)
{
    struct ChunkedStream : MemoryInputStream
    {
        using MemoryInputStream::MemoryInputStream;

        int read (void* dest, int bytes) override
        {
            return MemoryInputStream::read (dest, jmin (bytes, 3));
        }
    };

    const auto bytes = makeBundleWithEveryChunk();
    ChunkedStream stream (bytes, false);
    const auto loaded = ShaderBundle::loadFromStream (stream);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();
    EXPECT_NE (loaded.getReference().findShader (ShaderStage::fragment, ShaderLanguage::spirv), nullptr);
}

TEST_F (ShaderBundleTests, RoundtripEveryCompressionLevel)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));
    original.addShader (makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::msl));

    for (const auto compression : { ShaderBundle::Compression::none, ShaderBundle::Compression::fast, ShaderBundle::Compression::high })
    {
        MemoryBlock mem;
        ASSERT_TRUE (original.saveToMemoryBlock (mem, compression).wasOk());

        auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
        ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

        const auto& shaders = loaded.getReference().getShaders();
        ASSERT_EQ (shaders.size(), 2u);
        EXPECT_EQ (shaders[0].source, original.getShaders()[0].source);
        EXPECT_EQ (shaders[1].source, original.getShaders()[1].source);
    }
}

TEST_F (ShaderBundleTests, DefaultSaveIsCompressed)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());
    ASSERT_GE (mem.getSize(), 16u);

    const auto* bytes = static_cast<const char*> (mem.getData());
    EXPECT_EQ (memcmp (bytes, "RIFF", 4), 0);
    EXPECT_EQ (memcmp (bytes + 8, "YSLZ", 4), 0);
}

TEST_F (ShaderBundleTests, UncompressedSaveIsPlainBundle)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem, ShaderBundle::Compression::none).wasOk());
    ASSERT_GE (mem.getSize(), 16u);

    EXPECT_EQ (memcmp (static_cast<const char*> (mem.getData()) + 8, "YSLB", 4), 0);
}

TEST_F (ShaderBundleTests, CompressedBundleIsSmaller)
{
    ShaderInfo info = makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::glsl);
    for (int i = 0; i < 200; ++i)
        info.source << "float value" << i << " = texture (tex, uv).r * 0.5;\n";

    ShaderBundle original;
    original.addShader (info);

    MemoryBlock raw, fast, high;
    ASSERT_TRUE (original.saveToMemoryBlock (raw, ShaderBundle::Compression::none).wasOk());
    ASSERT_TRUE (original.saveToMemoryBlock (fast, ShaderBundle::Compression::fast).wasOk());
    ASSERT_TRUE (original.saveToMemoryBlock (high, ShaderBundle::Compression::high).wasOk());

    EXPECT_LT (fast.getSize(), raw.getSize() / 2);
    EXPECT_LE (high.getSize(), fast.getSize());
}

TEST_F (ShaderBundleTests, CorruptedCompressedPayloadFails)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());
    ASSERT_GT (mem.getSize(), 16u);

    // Everything after the YSLZ raw size
    for (size_t i = 16; i < mem.getSize(); ++i)
        mem[i] = static_cast<char> (0xff);

    EXPECT_FALSE (ShaderBundle::loadFromMemoryBlock (mem).wasOk());
}

TEST_F (ShaderBundleTests, CompressedRawSizeMismatchFails)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));

    MemoryBlock mem;
    ASSERT_TRUE (original.saveToMemoryBlock (mem).wasOk());
    ASSERT_GT (mem.getSize(), 16u);

    // The YSLZ raw size at bytes 12-15 no longer matches the payload
    mem[12] = static_cast<char> (mem[12] + 1);

    EXPECT_FALSE (ShaderBundle::loadFromMemoryBlock (mem).wasOk());
}

TEST_F (ShaderBundleTests, TruncatedCompressedBundleFails)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));

    MemoryBlock full;
    ASSERT_TRUE (original.saveToMemoryBlock (full).wasOk());

    for (size_t truncLen = 4; truncLen < full.getSize(); truncLen += 7)
        EXPECT_FALSE (ShaderBundle::loadFromData (full.getData(), truncLen).wasOk()) << "truncLen=" << truncLen;
}

TEST_F (ShaderBundleTests, RiffSizeBelowTheFormTypeFails)
{
    // The size counts the 4 bytes of the form type: without them there is no data to size
    for (uint8 riffSize = 0; riffSize < 4; ++riffSize)
    {
        const uint8 header[] = { 'R', 'I', 'F', 'F', riffSize, 0, 0, 0, 'Y', 'S', 'L', 'B' };

        const auto result = ShaderBundle::loadFromData (header, sizeof (header));
        ASSERT_TRUE (result.failed()) << "RIFF size " << static_cast<int> (riffSize);
        EXPECT_TRUE (result.getErrorMessage().contains ("RIFF size")) << result.getErrorMessage();
    }
}

TEST_F (ShaderBundleTests, RiffSizeAboveTheBytesPresentFails)
{
    auto bundle = makeBundleWithEveryChunk();
    ASSERT_TRUE (ShaderBundle::loadFromMemoryBlock (bundle).wasOk());

    for (const auto riffSize : { static_cast<uint32> (bundle.getSize()), 0x7fffffffu, 0x80000000u, 0xffffffffu })
    {
        setUInt32 (bundle, 4, riffSize);

        const auto result = ShaderBundle::loadFromMemoryBlock (bundle);
        ASSERT_TRUE (result.failed()) << "RIFF size " << riffSize;
        EXPECT_TRUE (result.getErrorMessage().contains ("truncated RIFF")) << result.getErrorMessage();
    }
}

TEST_F (ShaderBundleTests, ChunkLongerThanItsContainerFails)
{
    const auto valid = makeBundleWithEveryChunk();
    ASSERT_TRUE (ShaderBundle::loadFromMemoryBlock (valid).wasOk());

    for (const auto* fourcc : { "VERS", "LIST", "SHDR", "SPVB", "VART", "ISRC", "BINY", "REFL", "SBRO" })
    {
        const auto chunk = findChunk (valid, fourcc);
        ASSERT_NE (chunk, 0u) << fourcc;

        for (const auto size : { static_cast<uint32> (valid.getSize()), 0x7fffffffu, 0x80000000u, 0xffffffffu })
        {
            auto bundle = valid;
            setUInt32 (bundle, chunk + 4, size);

            const auto result = ShaderBundle::loadFromMemoryBlock (bundle);
            ASSERT_TRUE (result.failed()) << fourcc << " declaring " << size << " bytes";
            EXPECT_TRUE (result.getErrorMessage().contains ("truncated chunk")) << result.getErrorMessage();
        }
    }
}

TEST_F (ShaderBundleTests, StringLongerThanItsChunkFails)
{
    const auto valid = makeBundleWithEveryChunk();

    const auto variant = findChunk (valid, "VART");
    ASSERT_NE (variant, 0u);

    // A variant holds its language, then the entry point and the source, each after its length
    const auto entryPointLength = variant + 12;
    const auto sourceLength = entryPointLength + 4 + getUInt32 (valid, entryPointLength);

    for (const auto lengthOffset : { entryPointLength, sourceLength })
    {
        for (const auto length : { static_cast<uint32> (valid.getSize()), 0x7fffffffu, 0x80000000u, 0xffffffffu })
        {
            auto bundle = valid;
            setUInt32 (bundle, lengthOffset, length);

            const auto result = ShaderBundle::loadFromMemoryBlock (bundle);
            ASSERT_TRUE (result.failed()) << "length " << length << " at " << lengthOffset;
            EXPECT_TRUE (result.getErrorMessage().contains ("truncated string")) << result.getErrorMessage();
        }
    }
}

TEST_F (ShaderBundleTests, CompressedRawSizeAboveWhatItsBytesExpandToFails)
{
    ShaderBundle original;
    original.addShader (makeSyntheticShaderInfo (ShaderStage::vertex, ShaderLanguage::glsl));

    MemoryBlock valid;
    ASSERT_TRUE (original.saveToMemoryBlock (valid).wasOk());
    ASSERT_GT (valid.getSize(), 16u);

    // The raw size follows the YSLZ form type: one the payload cannot expand to is refused before it is allocated
    for (const auto rawSize : { 0x00100000u, 0x40000000u, 0x7fffffffu, 0x80000000u, 0xffffffffu })
    {
        auto bundle = valid;
        setUInt32 (bundle, 12, rawSize);

        const auto result = ShaderBundle::loadFromMemoryBlock (bundle);
        ASSERT_TRUE (result.failed()) << "raw size " << rawSize;
        EXPECT_TRUE (result.getErrorMessage().contains ("invalid compressed data size")) << result.getErrorMessage();
    }
}

TEST_F (ShaderBundleTests, MoreVariantsThanABundleHoldsFail)
{
    const auto valid = makeBundleWithEveryChunk();
    const auto version = getUInt32 (valid, findChunk (valid, "VERS") + 8);

    // An empty variant takes 8 bytes of a bundle and far more once loaded, so their number is bounded
    const auto makeBundle = [version] (int numVariants)
    {
        const auto writeChunk = [] (MemoryOutputStream& out, const char* fourcc, const MemoryOutputStream& content)
        {
            out.write (fourcc, 4);
            out.writeInt (static_cast<int> (content.getDataSize()));
            out.write (content.getData(), content.getDataSize());
        };

        MemoryOutputStream variants;
        variants.write ("VARS", 4);

        for (int i = 0; i < numVariants; ++i)
        {
            variants.write ("VART", 4);
            variants.writeInt (0);
        }

        MemoryOutputStream shader;
        shader.writeInt (static_cast<int> (ShaderStage::fragment));
        shader.writeInt (static_cast<int> (ShaderLanguage::glsl));
        writeChunk (shader, "LIST", variants);

        MemoryOutputStream shaders;
        shaders.write ("SHAD", 4);
        writeChunk (shaders, "SHDR", shader);

        MemoryOutputStream versionChunk;
        versionChunk.writeInt (static_cast<int> (version));

        MemoryOutputStream form;
        form.write ("YSLB", 4);
        writeChunk (form, "VERS", versionChunk);
        writeChunk (form, "LIST", shaders);

        MemoryOutputStream bundle;
        writeChunk (bundle, "RIFF", form);
        return bundle.getMemoryBlock();
    };

    const auto most = ShaderBundle::loadFromMemoryBlock (makeBundle (256));
    ASSERT_TRUE (most.wasOk()) << most.getErrorMessage();
    EXPECT_EQ (most.getReference().getShaders().size(), 256u);

    const auto tooMany = ShaderBundle::loadFromMemoryBlock (makeBundle (257));
    ASSERT_TRUE (tooMany.failed());
    EXPECT_TRUE (tooMany.getErrorMessage().contains ("too many shader variants")) << tooMany.getErrorMessage();
}

TEST_F (ShaderBundleTests, StageOrLanguageThereIsNoneOfFails)
{
    const auto valid = makeBundleWithEveryChunk();
    ASSERT_TRUE (ShaderBundle::loadFromMemoryBlock (valid).wasOk());

    const auto shader = findChunk (valid, "SHDR");
    const auto variant = findChunk (valid, "VART");
    ASSERT_NE (shader, 0u);
    ASSERT_NE (variant, 0u);

    // A shader holds its stage then the language of its source, and a variant its language, each after the chunk header
    for (const auto& [offset, expected] : { std::pair { shader + 8, "unknown shader stage" },
                                            std::pair { shader + 12, "unknown shader language" },
                                            std::pair { variant + 8, "unknown shader language" } })
    {
        for (const auto value : { 6u, 0x7fffffffu, 0xffffffffu })
        {
            auto bundle = valid;
            setUInt32 (bundle, offset, value);

            const auto result = ShaderBundle::loadFromMemoryBlock (bundle);
            ASSERT_TRUE (result.failed()) << expected << " for " << value << " at " << offset;
            EXPECT_TRUE (result.getErrorMessage().contains (expected)) << result.getErrorMessage();
        }
    }
}

TEST_F (ShaderBundleTests, BundlePackingTighterThanALoadExpandsIsSavedUncompressed)
{
    // A megabyte of one character packs to a few bytes, far below the 256th of its size a load expands
    auto info = makeSyntheticShaderInfo (ShaderStage::fragment, ShaderLanguage::glsl);
    info.source = String::repeatedString (" ", 1 << 20);

    ShaderBundle original;
    original.addShader (info);

    for (const auto compression : { ShaderBundle::Compression::fast, ShaderBundle::Compression::high })
    {
        MemoryBlock mem;
        ASSERT_TRUE (original.saveToMemoryBlock (mem, compression).wasOk());
        ASSERT_GE (mem.getSize(), 16u);
        EXPECT_EQ (memcmp (static_cast<const char*> (mem.getData()) + 8, "YSLB", 4), 0);

        const auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
        ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();
        ASSERT_EQ (loaded.getReference().getShaders().size(), 1u);
        EXPECT_EQ (loaded.getReference().getShaders().front().source.length(), 1 << 20);
    }
}

TEST_F (ShaderBundleTests, BundleCutAnywhereFails)
{
    const auto valid = makeBundleWithEveryChunk();
    ASSERT_TRUE (ShaderBundle::loadFromMemoryBlock (valid).wasOk());

    // An uncompressed bundle ends with its last chunk, so every shorter length lost bytes it declares
    for (size_t length = 0; length < valid.getSize(); ++length)
    {
        const auto result = ShaderBundle::loadFromData (valid.getData(), length);
        ASSERT_TRUE (result.failed()) << "length " << length;
        EXPECT_TRUE (result.getErrorMessage().isNotEmpty());
    }
}

//==============================================================================
// ShaderBundleCompiler tests — only when transpiler is available
//==============================================================================

#if YUP_ENABLE_SHADER_TRANSPILER

class ShaderBundleCompilerTests : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        transpiler = new ShaderTranspiler();
        ASSERT_NE (transpiler, nullptr);
    }

    static void TearDownTestSuite()
    {
        transpiler = nullptr;
    }

    static ShaderTranspiler::Ptr transpiler;
};

ShaderTranspiler::Ptr ShaderBundleCompilerTests::transpiler {};

TEST_F (ShaderBundleCompilerTests, CompileEmptyRequestProducesEmptyBundle)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = "";
    req.sourceLanguage = ShaderLanguage::glsl;

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();
    EXPECT_TRUE (result.getReference().getShaders().empty());
}

TEST_F (ShaderBundleCompilerTests, CompileVertexToGLSL)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::glsl };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (info, nullptr);
    EXPECT_FALSE (info->source.isEmpty());
    EXPECT_EQ (info->entryPoint, "main");
}

TEST_F (ShaderBundleCompilerTests, CompileToMultipleTargets)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::glsl, ShaderLanguage::msl };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    EXPECT_NE (result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl), nullptr);
    EXPECT_NE (result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::msl), nullptr);
    EXPECT_EQ (result.getReference().getShaders().size(), 2u);
}

TEST_F (ShaderBundleCompilerTests, CompileRoundtrip)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::glsl };
    req.entries.push_back (entry);

    auto compiled = compiler.compile (req);
    ASSERT_TRUE (compiled.wasOk()) << compiled.getErrorMessage();

    MemoryBlock mem;
    ASSERT_TRUE (compiled.getReference().saveToMemoryBlock (mem).wasOk());

    auto reloaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (reloaded.wasOk()) << reloaded.getErrorMessage();

    EXPECT_EQ (reloaded.getReference().getShaders().size(), 1u);

    const auto* info = reloaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (info, nullptr);
    EXPECT_EQ (info->inputSource, String (kShaderBundleMinimalVertexGLSL));
    EXPECT_FALSE (info->source.isEmpty());
    EXPECT_FALSE (info->reflection.entryPoints.empty());
}

TEST_F (ShaderBundleCompilerTests, CompileInvalidSourceFails)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = "this is not valid GLSL @@@";
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::glsl };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    EXPECT_FALSE (result.wasOk());
}

TEST_F (ShaderBundleCompilerTests, DefaultConstructorCreatesOwnTranspiler)
{
    ShaderBundleCompiler compiler;

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::glsl };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();
    EXPECT_EQ (result.getReference().getShaders().size(), 1u);
}

TEST_F (ShaderBundleCompilerTests, CompiledSourceDiffersFromInputSource)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::glsl, ShaderLanguage::essl, ShaderLanguage::hlsl, ShaderLanguage::msl };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto& shaders = result.getReference().getShaders();
    ASSERT_EQ (shaders.size(), 4u);

    for (const auto& info : shaders)
    {
        EXPECT_EQ (info.inputSource, String (kShaderBundleMinimalVertexGLSL));
        EXPECT_FALSE (info.source.isEmpty());
        EXPECT_NE (info.source, info.inputSource);
    }
}

TEST_F (ShaderBundleCompilerTests, CompileVertexToESSL)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::essl };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::essl);
    ASSERT_NE (info, nullptr);
    EXPECT_FALSE (info->source.isEmpty());
    EXPECT_EQ (info->entryPoint, "main");
    EXPECT_EQ (info->inputSource, String (kShaderBundleMinimalVertexGLSL));
    EXPECT_NE (info->source, info->inputSource);
}

TEST_F (ShaderBundleCompilerTests, CompileWithSpirvOptimizationSucceeds)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalFragmentGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::fragment;
    entry.targetLanguages = { ShaderLanguage::glsl };
    entry.options.spirvOptimization = SpvOptimizationMode::performance;
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::glsl);
    ASSERT_NE (info, nullptr);
    EXPECT_FALSE (info->source.isEmpty());
}

TEST_F (ShaderBundleCompilerTests, CompileWithSpirvDebugInfoSucceeds)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalFragmentGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::fragment;
    entry.targetLanguages = { ShaderLanguage::glsl };
    entry.options.spirvDebugInfo = true;
    entry.options.spirvValidate = true;
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::glsl);
    ASSERT_NE (info, nullptr);
    EXPECT_FALSE (info->source.isEmpty());
}

TEST_F (ShaderBundleCompilerTests, CompileVertexToSpirvEmitsVulkanModule)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::spirv };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::spirv);
    ASSERT_NE (info, nullptr);

    // A SPIR-V module, not the GLSL it was compiled from
    EXPECT_TRUE (info->source.isEmpty());
    ASSERT_GE (info->binary.getSize(), 5 * sizeof (uint32_t));
    EXPECT_EQ (info->binary.getSize() % sizeof (uint32_t), 0u);

    uint32_t magic = 0;
    std::memcpy (&magic, info->binary.getData(), sizeof (magic));
    EXPECT_EQ (magic, 0x07230203u);

    EXPECT_EQ (info->entryPoint, "main");
    ASSERT_FALSE (info->reflection.entryPoints.empty());
    EXPECT_EQ (info->reflection.entryPoints.front().name, "main");
    EXPECT_EQ (info->reflection.entryPoints.front().stage, ShaderStage::vertex);
}

TEST_F (ShaderBundleCompilerTests, CompileVertexToSpirvBakesInTheVulkanYFlip)
{
    ShaderBundleCompiler compiler (transpiler);

    // A constant position could fold the negation away, so read it from an attribute
    const char* source = R"glsl(
#version 450
layout(location = 0) in vec4 position;
void main()
{
    gl_Position = position;
}
)glsl";

    ShaderBundleCompileRequest req;
    req.source = source;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::spirv };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::spirv);
    const auto* intermediate = result.getReference().getSPIRV (ShaderStage::vertex);
    ASSERT_NE (info, nullptr);
    ASSERT_NE (intermediate, nullptr);

    // The Vulkan module negates gl_Position.y, the module the text targets came from does not
    EXPECT_NE (info->binary, *intermediate);

    TranspileOptions flipped;
    flipped.spirvInvertY = true;

    auto expected = transpiler->compileToSPIRV (source, ShaderStage::vertex, ShaderLanguage::glsl, flipped);
    ASSERT_TRUE (expected.wasOk()) << expected.getErrorMessage();
    EXPECT_EQ (info->binary, expected.getReference());
}

TEST_F (ShaderBundleCompilerTests, CompileFragmentToSpirvKeepsTheIntermediateModule)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalFragmentGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::fragment;
    entry.targetLanguages = { ShaderLanguage::spirv };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::spirv);
    const auto* intermediate = result.getReference().getSPIRV (ShaderStage::fragment);
    ASSERT_NE (info, nullptr);
    ASSERT_NE (intermediate, nullptr);

    // The Y flip only touches vertex outputs
    EXPECT_EQ (info->binary, *intermediate);
}

TEST_F (ShaderBundleCompilerTests, CompileSpirvReflectsBindingsAsVulkanSlots)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = R"glsl(
#version 450
layout(set = 0, binding = 2) uniform Params { vec4 tint; };
layout(set = 0, binding = 5) uniform texture2D u_texture;
layout(set = 0, binding = 7) uniform sampler s_texture;
layout(location = 0) out vec4 outColor;
void main()
{
    outColor = tint * texture(sampler2D(u_texture, s_texture), vec2(0.5));
}
)glsl";
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::fragment;
    entry.targetLanguages = { ShaderLanguage::spirv };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::spirv);
    ASSERT_NE (info, nullptr);

    const auto& reflection = info->reflection;
    ASSERT_EQ (reflection.uniformBuffers.size(), 1u);
    ASSERT_EQ (reflection.separateImages.size(), 1u);
    ASSERT_EQ (reflection.separateSamplers.size(), 1u);

    EXPECT_EQ (reflection.uniformBuffers[0].backendSlot, 2u);
    EXPECT_EQ (reflection.separateImages[0].backendSlot, 5u);
    EXPECT_EQ (reflection.separateSamplers[0].backendSlot, 7u);
}

TEST_F (ShaderBundleCompilerTests, CompiledSpirvSurvivesRoundtrip)
{
    ShaderBundleCompiler compiler (transpiler);

    ShaderBundleCompileRequest req;
    req.source = kShaderBundleMinimalVertexGLSL;
    req.sourceLanguage = ShaderLanguage::glsl;

    ShaderBundleEntry entry;
    entry.stage = ShaderStage::vertex;
    entry.targetLanguages = { ShaderLanguage::spirv, ShaderLanguage::msl };
    req.entries.push_back (entry);

    auto result = compiler.compile (req);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    MemoryBlock mem;
    ASSERT_TRUE (result.getReference().saveToMemoryBlock (mem).wasOk());

    auto loaded = ShaderBundle::loadFromMemoryBlock (mem);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    const auto* original = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::spirv);
    const auto* recovered = loaded.getReference().findShader (ShaderStage::vertex, ShaderLanguage::spirv);
    ASSERT_NE (original, nullptr);
    ASSERT_NE (recovered, nullptr);
    EXPECT_EQ (recovered->binary, original->binary);
    EXPECT_EQ (recovered->entryPoint, original->entryPoint);
}

//==============================================================================
// Graphics pipelines whose bind groups reuse binding numbers
//==============================================================================

class ShaderBundleCompilerMultiSetTests : public ShaderBundleCompilerTests
{
protected:
    /** ViewBlock (0, 0) and DrawBlock (2, 0). */
    static constexpr const char* vertexSource = R"glsl(
#version 450
layout(set = 0, binding = 0) uniform ViewBlock { mat4 viewProjection; } view;
layout(set = 2, binding = 0) uniform DrawBlock { mat4 model; } draw;
layout(location = 0) in vec3 position;
void main() { gl_Position = view.viewProjection * draw.model * vec4 (position, 1.0); }
)glsl";

    /** Blocks at binding 0 of sets 0 to 2, textures at binding 3 of sets 1 and 2, samplers at (0, 3) and (2, 7). */
    static constexpr const char* fragmentSource = R"glsl(
#version 450
layout(set = 0, binding = 0) uniform ViewBlock { mat4 viewProjection; } view;
layout(set = 0, binding = 3) uniform sampler pointClamp;
layout(set = 1, binding = 0) uniform LightingBlock { vec4 ambient; } lighting;
layout(set = 1, binding = 3) uniform texture2D u_shadow;
layout(set = 2, binding = 0) uniform DrawBlock { mat4 model; } draw;
layout(set = 2, binding = 3) uniform texture2D u_metallicRoughness;
layout(set = 2, binding = 7) uniform sampler s_metallicRoughness;
layout(location = 0) out vec4 color;
void main()
{
    color = view.viewProjection[0] + lighting.ambient + draw.model[0]
          + texture (sampler2D (u_shadow, pointClamp), vec2 (0.5))
          + texture (sampler2D (u_metallicRoughness, s_metallicRoughness), vec2 (0.5));
}
)glsl";

    /** Compute passes bind at their declared bindings, here 2 and 1. */
    static constexpr const char* computeSource = R"glsl(
#version 450
layout(local_size_x = 1) in;
layout(set = 0, binding = 2) uniform Params { vec4 scale; } params;
layout(std430, set = 0, binding = 1) buffer Data { vec4 values[]; } data;
void main() { data.values[gl_GlobalInvocationID.x] *= params.scale; }
)glsl";

    static ShaderBundleEntry makeEntry (ShaderStage stage, const char* source, ShaderLanguage targetLang)
    {
        ShaderBundleEntry entry;
        entry.stage = stage;
        entry.source = source;
        entry.targetLanguages = { targetLang };
        return entry;
    }

    static ResultValue<ShaderBundle> compilePipeline (ShaderLanguage targetLang)
    {
        ShaderBundleCompileRequest request;
        request.entries.push_back (makeEntry (ShaderStage::vertex, vertexSource, targetLang));
        request.entries.push_back (makeEntry (ShaderStage::fragment, fragmentSource, targetLang));

        ShaderBundleCompiler compiler (transpiler);
        return compiler.compile (request);
    }

    /** Maps "kind:name" to every index the source declares with @p pattern, whose groups are name, kind and index. */
    static std::map<std::string, std::vector<int>> emittedSlots (const String& source, const char* pattern)
    {
        std::map<std::string, std::vector<int>> slots;

        const auto text = source.toStdString();
        const std::regex expression (pattern);

        for (auto it = std::sregex_iterator (text.begin(), text.end(), expression); it != std::sregex_iterator(); ++it)
            slots[(*it)[2].str() + ":" + (*it)[1].str()].push_back (std::stoi ((*it)[3].str()));

        return slots;
    }

    /** Every name declares one index, and no two names of a kind share one. */
    static void expectDistinctPerKind (const std::map<std::string, std::vector<int>>& slots, const char* stage)
    {
        std::map<std::string, std::set<int>> usedPerKind;

        for (const auto& [name, indices] : slots)
        {
            ASSERT_EQ (indices.size(), 1u) << stage << " " << name;

            const auto kind = name.substr (0, name.find (':'));
            EXPECT_TRUE (usedPerKind[kind].insert (indices[0]).second) << stage << " " << name << " shares index " << indices[0];
        }
    }

    static int emittedSlot (const std::map<std::string, std::vector<int>>& slots, const std::string& key)
    {
        const auto it = slots.find (key);
        return it != slots.end() && ! it->second.empty() ? it->second[0] : -1;
    }

    static const ShaderReflection::ResourceBinding* findResource (const std::vector<ShaderReflection::ResourceBinding>& resources, const char* name)
    {
        for (const auto& r : resources)
        {
            if (r.name == name)
                return &r;
        }

        return nullptr;
    }

    static int reflectedSlot (const std::vector<ShaderReflection::ResourceBinding>& resources, const char* name)
    {
        const auto* r = findResource (resources, name);
        return r != nullptr ? (int) r->backendSlot : -1;
    }
};

TEST_F (ShaderBundleCompilerMultiSetTests, MslGivesEveryResourceItsOwnIndex)
{
    auto result = compilePipeline (ShaderLanguage::msl);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* vs = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::msl);
    const auto* fs = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::msl);
    ASSERT_NE (vs, nullptr);
    ASSERT_NE (fs, nullptr);

    constexpr const char* pattern = R"((\w+) \[\[(buffer|texture|sampler)\((\d+)\)\]\])";
    const auto vsSlots = emittedSlots (vs->source, pattern);
    const auto fsSlots = emittedSlots (fs->source, pattern);

    EXPECT_EQ (vsSlots.size(), 2u);
    EXPECT_EQ (fsSlots.size(), 7u);
    expectDistinctPerKind (vsSlots, "vertex");
    expectDistinctPerKind (fsSlots, "fragment");

    EXPECT_EQ (emittedSlot (vsSlots, "buffer:view"), emittedSlot (fsSlots, "buffer:view"));
    EXPECT_EQ (emittedSlot (vsSlots, "buffer:draw"), emittedSlot (fsSlots, "buffer:draw"));

    EXPECT_EQ (reflectedSlot (vs->reflection.uniformBuffers, "ViewBlock"), emittedSlot (vsSlots, "buffer:view"));
    EXPECT_EQ (reflectedSlot (vs->reflection.uniformBuffers, "DrawBlock"), emittedSlot (vsSlots, "buffer:draw"));
    EXPECT_EQ (reflectedSlot (fs->reflection.uniformBuffers, "ViewBlock"), emittedSlot (fsSlots, "buffer:view"));
    EXPECT_EQ (reflectedSlot (fs->reflection.uniformBuffers, "LightingBlock"), emittedSlot (fsSlots, "buffer:lighting"));
    EXPECT_EQ (reflectedSlot (fs->reflection.uniformBuffers, "DrawBlock"), emittedSlot (fsSlots, "buffer:draw"));
    EXPECT_EQ (reflectedSlot (fs->reflection.separateImages, "u_shadow"), emittedSlot (fsSlots, "texture:u_shadow"));
    EXPECT_EQ (reflectedSlot (fs->reflection.separateImages, "u_metallicRoughness"), emittedSlot (fsSlots, "texture:u_metallicRoughness"));
    EXPECT_EQ (reflectedSlot (fs->reflection.separateSamplers, "pointClamp"), emittedSlot (fsSlots, "sampler:pointClamp"));
    EXPECT_EQ (reflectedSlot (fs->reflection.separateSamplers, "s_metallicRoughness"), emittedSlot (fsSlots, "sampler:s_metallicRoughness"));
}

TEST_F (ShaderBundleCompilerMultiSetTests, HlslGivesEveryResourceItsOwnRegister)
{
    auto result = compilePipeline (ShaderLanguage::hlsl);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* vs = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::hlsl);
    const auto* fs = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::hlsl);
    ASSERT_NE (vs, nullptr);
    ASSERT_NE (fs, nullptr);

    constexpr const char* pattern = R"((\w+) : register\(([btsu])(\d+)\))";
    const auto vsSlots = emittedSlots (vs->source, pattern);
    const auto fsSlots = emittedSlots (fs->source, pattern);

    EXPECT_EQ (vsSlots.size(), 2u);
    EXPECT_EQ (fsSlots.size(), 7u);
    expectDistinctPerKind (vsSlots, "vertex");
    expectDistinctPerKind (fsSlots, "fragment");

    EXPECT_EQ (emittedSlot (vsSlots, "b:ViewBlock"), emittedSlot (fsSlots, "b:ViewBlock"));
    EXPECT_EQ (emittedSlot (vsSlots, "b:DrawBlock"), emittedSlot (fsSlots, "b:DrawBlock"));

    EXPECT_EQ (reflectedSlot (fs->reflection.uniformBuffers, "LightingBlock"), emittedSlot (fsSlots, "b:LightingBlock"));
    EXPECT_EQ (reflectedSlot (fs->reflection.separateImages, "u_shadow"), emittedSlot (fsSlots, "t:u_shadow"));
    EXPECT_EQ (reflectedSlot (fs->reflection.separateImages, "u_metallicRoughness"), emittedSlot (fsSlots, "t:u_metallicRoughness"));
    EXPECT_EQ (reflectedSlot (fs->reflection.separateSamplers, "s_metallicRoughness"), emittedSlot (fsSlots, "s:s_metallicRoughness"));
}

TEST_F (ShaderBundleCompilerMultiSetTests, EsslSharesDistinctSlotsAcrossStages)
{
    auto result = compilePipeline (ShaderLanguage::essl);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* vs = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::essl);
    const auto* fs = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::essl);
    ASSERT_NE (vs, nullptr);
    ASSERT_NE (fs, nullptr);

    const auto& vsBlocks = vs->reflection.uniformBuffers;
    const auto& fsBlocks = fs->reflection.uniformBuffers;

    std::set<int> blockSlots;
    for (const auto* name : { "ViewBlock", "LightingBlock", "DrawBlock" })
        EXPECT_TRUE (blockSlots.insert (reflectedSlot (fsBlocks, name)).second) << name;

    EXPECT_EQ (reflectedSlot (vsBlocks, "ViewBlock"), reflectedSlot (fsBlocks, "ViewBlock"));
    EXPECT_EQ (reflectedSlot (vsBlocks, "DrawBlock"), reflectedSlot (fsBlocks, "DrawBlock"));

    const auto& combined = fs->reflection.glCombinedSamplers;
    ASSERT_EQ (combined.size(), 2u);
    EXPECT_NE (combined[0].textureSlot, combined[1].textureSlot);

    for (const auto& cs : combined)
    {
        const auto* image = cs.name.contains ("u_shadow") ? "u_shadow" : "u_metallicRoughness";
        const auto* sampler = cs.name.contains ("u_shadow") ? "pointClamp" : "s_metallicRoughness";

        EXPECT_EQ ((int) cs.textureSlot, reflectedSlot (fs->reflection.separateImages, image)) << cs.name;
        EXPECT_EQ ((int) cs.textureSlot, reflectedSlot (fs->reflection.separateSamplers, sampler)) << cs.name;
    }
}

TEST_F (ShaderBundleCompilerMultiSetTests, GlslStorageBlocksOfDifferentSetsGetDistinctBindings)
{
    constexpr const char* storageFragment = R"glsl(
#version 450
layout(set = 0, binding = 1) readonly buffer Lights { vec4 lights[]; };
layout(set = 1, binding = 1) readonly buffer Clusters { uint clusters[]; };
layout(location = 0) out vec4 color;
void main() { color = lights[0] * float (clusters[0]); }
)glsl";

    ShaderBundleCompileRequest request;
    request.entries.push_back (makeEntry (ShaderStage::vertex, vertexSource, ShaderLanguage::glsl));
    request.entries.push_back (makeEntry (ShaderStage::fragment, storageFragment, ShaderLanguage::glsl));

    ShaderBundleCompiler compiler (transpiler);
    auto result = compiler.compile (request);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* fs = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::glsl);
    ASSERT_NE (fs, nullptr);

    std::map<std::string, int> bindings;

    const auto text = fs->source.toStdString();
    const std::regex expression (R"(layout\([^)]*binding = (\d+)[^)]*\)\s*readonly buffer (\w+))");

    for (auto it = std::sregex_iterator (text.begin(), text.end(), expression); it != std::sregex_iterator(); ++it)
        bindings[(*it)[2].str()] = std::stoi ((*it)[1].str());

    ASSERT_EQ (bindings.size(), 2u) << fs->source;
    EXPECT_NE (bindings["Lights"], bindings["Clusters"]);

    // The reflected slots, which the binding map hands to the GL backend, match the emitted bindings
    EXPECT_EQ (reflectedSlot (fs->reflection.storageBuffers, "Lights"), bindings["Lights"]);
    EXPECT_EQ (reflectedSlot (fs->reflection.storageBuffers, "Clusters"), bindings["Clusters"]);
}

TEST_F (ShaderBundleCompilerMultiSetTests, StagesOutsideAPipelineKeepTheirBindings)
{
    ShaderBundleCompileRequest fragmentOnly;
    fragmentOnly.entries.push_back (makeEntry (ShaderStage::fragment, fragmentSource, ShaderLanguage::msl));

    fragmentOnly.entries.push_back (makeEntry (ShaderStage::compute, computeSource, ShaderLanguage::msl));

    ShaderBundleCompiler compiler (transpiler);
    auto result = compiler.compile (fragmentOnly);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* fs = result.getReference().findShader (ShaderStage::fragment, ShaderLanguage::msl);
    const auto* cs = result.getReference().findShader (ShaderStage::compute, ShaderLanguage::msl);
    ASSERT_NE (fs, nullptr);
    ASSERT_NE (cs, nullptr);

    EXPECT_EQ (reflectedSlot (fs->reflection.separateImages, "u_metallicRoughness"), 3);
    EXPECT_EQ (reflectedSlot (fs->reflection.separateSamplers, "s_metallicRoughness"), 7);
    EXPECT_EQ (reflectedSlot (cs->reflection.uniformBuffers, "Params"), 2);
    EXPECT_EQ (reflectedSlot (cs->reflection.storageBuffers, "Data"), 1);
}

TEST_F (ShaderBundleCompilerMultiSetTests, ComputeBesideAPipelineKeepsItsBindings)
{
    ShaderBundleCompileRequest request;
    request.entries.push_back (makeEntry (ShaderStage::vertex, vertexSource, ShaderLanguage::msl));
    request.entries.push_back (makeEntry (ShaderStage::fragment, fragmentSource, ShaderLanguage::msl));
    request.entries.push_back (makeEntry (ShaderStage::compute, computeSource, ShaderLanguage::msl));

    ShaderBundleCompiler compiler (transpiler);
    auto result = compiler.compile (request);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* cs = result.getReference().findShader (ShaderStage::compute, ShaderLanguage::msl);
    ASSERT_NE (cs, nullptr);
    EXPECT_EQ (reflectedSlot (cs->reflection.uniformBuffers, "Params"), 2);
    EXPECT_EQ (reflectedSlot (cs->reflection.storageBuffers, "Data"), 1);
}

TEST_F (ShaderBundleCompilerMultiSetTests, EntrySourceOverridesTheRequestSource)
{
    ShaderBundleCompileRequest request;
    request.source = "this is not a shader";
    request.entries.push_back (makeEntry (ShaderStage::vertex, kShaderBundleMinimalVertexGLSL, ShaderLanguage::glsl));

    ShaderBundleCompiler compiler (transpiler);
    auto result = compiler.compile (request);
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    const auto* info = result.getReference().findShader (ShaderStage::vertex, ShaderLanguage::glsl);
    ASSERT_NE (info, nullptr);
    EXPECT_EQ (info->inputSource, String (kShaderBundleMinimalVertexGLSL));
}

TEST_F (ShaderBundleCompilerMultiSetTests, RejectsTwoEntriesOfOnePipelineStage)
{
    for (const auto& entry : { makeEntry (ShaderStage::vertex, vertexSource, ShaderLanguage::msl),
                               makeEntry (ShaderStage::fragment, fragmentSource, ShaderLanguage::msl),
                               makeEntry (ShaderStage::compute, computeSource, ShaderLanguage::msl) })
    {
        ShaderBundleCompileRequest request;
        request.entries = { entry, entry };

        ShaderBundleCompiler compiler (transpiler);
        auto result = compiler.compile (request);
        ASSERT_TRUE (result.failed()) << toString (entry.stage);
        EXPECT_TRUE (result.getErrorMessage().contains (toString (entry.stage))) << result.getErrorMessage();
    }
}

TEST_F (ShaderBundleCompilerMultiSetTests, RejectsMslBuffersThatReachTheVertexBufferSlots)
{
    // 17 blocks, one per binding of sets 0 and 1: the last needs Metal buffer slot 16
    String fragment = "#version 450\nlayout(location = 0) out vec4 color;\n";
    String sum = "vec4 (0.0)";

    for (int i = 0; i < 17; ++i)
    {
        fragment << "layout(set = " << (i / 9) << ", binding = " << (i % 9) << ") uniform Block" << i << " { vec4 value; } block" << i << ";\n";
        sum << " + block" << i << ".value";
    }

    fragment << "void main() { color = " << sum << "; }\n";

    ShaderBundleCompileRequest request;
    request.entries.push_back (makeEntry (ShaderStage::vertex, kShaderBundleMinimalVertexGLSL, ShaderLanguage::msl));
    request.entries.push_back (makeEntry (ShaderStage::fragment, fragment.toRawUTF8(), ShaderLanguage::msl));

    ShaderBundleCompiler compiler (transpiler);
    auto result = compiler.compile (request);
    ASSERT_TRUE (result.failed());
    EXPECT_TRUE (result.getErrorMessage().contains ("Block16")) << result.getErrorMessage();

    // Without MSL in the request nothing is limited
    for (auto& entry : request.entries)
        entry.targetLanguages = { ShaderLanguage::hlsl };

    EXPECT_TRUE (compiler.compile (request).wasOk());
}

#endif // YUP_ENABLE_SHADER_TRANSPILER

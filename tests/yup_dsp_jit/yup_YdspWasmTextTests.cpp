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

#include <yup_dsp_jit/yup_dsp_jit.h>

#include <utility>
#include <vector>

using namespace yup;

class YdspWasmTextTests : public ::testing::Test
{
protected:
    using Bytes = std::vector<uint8>;

    static void append (Bytes& target, const Bytes& source)
    {
        target.insert (target.end(), source.begin(), source.end());
    }

    static Bytes leb (size_t value)
    {
        Bytes result;

        do
        {
            auto byte = static_cast<uint8> (value & 0x7f);
            value >>= 7;

            if (value != 0)
                byte |= 0x80;

            result.push_back (byte);
        } while (value != 0);

        return result;
    }

    static Bytes makeSection (uint8 id, const Bytes& payload)
    {
        Bytes result { id };
        append (result, leb (payload.size()));
        append (result, payload);
        return result;
    }

    static Bytes makeHeader()
    {
        return { 0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00 };
    }

    /** The code section of a single function, closing its instructions with the final end. */
    static Bytes makeCodeSection (const Bytes& instructions, const Bytes& localGroups)
    {
        Bytes body = localGroups;
        append (body, instructions);
        body.push_back (0x0b);

        Bytes code { 0x01 };
        append (code, leb (body.size()));
        append (code, body);

        return makeSection (10, code);
    }

    /** A module with a single function, taking and returning nothing. */
    static Bytes makeModule (const Bytes& instructions, const Bytes& localGroups = { 0x00 })
    {
        auto module = makeHeader();
        append (module, makeSection (1, { 0x01, 0x60, 0x00, 0x00 }));
        append (module, makeSection (3, { 0x01, 0x00 }));
        append (module, makeCodeSection (instructions, localGroups));
        return module;
    }

    /** Returns the lines of the listing of a module, without their indentation. */
    static StringArray renderLines (const Bytes& module)
    {
        auto lines = StringArray::fromLines (YdspWasmCodegen::toText (module));
        lines.trim();
        lines.removeEmptyStrings();
        return lines;
    }

    /** Returns the lines listing the body of the single function of makeModule(). */
    static StringArray renderBody (const Bytes& instructions, const Bytes& localGroups = { 0x00 })
    {
        auto lines = renderLines (makeModule (instructions, localGroups));

        if (lines.size() < 5 || lines[2] != "(func $0 (type $t0)")
        {
            ADD_FAILURE() << "unexpected listing: " << lines.joinIntoString (" | ");
            return {};
        }

        lines.removeRange (lines.size() - 2, 2);
        lines.removeRange (0, 3);
        return lines;
    }
};

TEST_F (YdspWasmTextTests, RejectsBytesThatAreNotAModule)
{
    EXPECT_TRUE (YdspWasmCodegen::toText ({}).isEmpty());
    EXPECT_TRUE (YdspWasmCodegen::toText ({ 0x00, 0x61, 0x73 }).isEmpty());
    EXPECT_TRUE (YdspWasmCodegen::toText ({ 0x7f, 0x45, 0x4c, 0x46, 0x01, 0x00, 0x00, 0x00 }).isEmpty());
}

TEST_F (YdspWasmTextTests, ListsAnEmptyFunction)
{
    const auto lines = renderLines (makeModule ({}));

    ASSERT_EQ (5, lines.size());
    EXPECT_EQ ("(module", lines[0]);
    EXPECT_EQ ("(type $t0 (func))", lines[1]);
    EXPECT_EQ ("(func $0 (type $t0)", lines[2]);
    EXPECT_EQ (")", lines[3]);
    EXPECT_EQ (")", lines[4]);
}

TEST_F (YdspWasmTextTests, StopsAtASectionLongerThanTheModule)
{
    auto module = makeHeader();
    append (module, { 0x01, 0x7f, 0x01, 0x60 });

    const auto lines = renderLines (module);

    ASSERT_EQ (2, lines.size());
    EXPECT_EQ ("(module", lines[0]);
    EXPECT_EQ (")", lines[1]);
}

TEST_F (YdspWasmTextTests, NamesEveryOpcodeWithoutImmediatesAsTheSpecDoes)
{
    const std::pair<uint8, const char*> opcodes[] {
        { 0x00, "unreachable" }, { 0x01, "nop" }, { 0x0f, "return" }, { 0x1a, "drop" }, { 0x1b, "select" },
        { 0x45, "i32.eqz" }, { 0x46, "i32.eq" }, { 0x47, "i32.ne" }, { 0x48, "i32.lt_s" }, { 0x49, "i32.lt_u" },
        { 0x4a, "i32.gt_s" }, { 0x4b, "i32.gt_u" }, { 0x4c, "i32.le_s" }, { 0x4e, "i32.ge_s" },
        { 0x50, "i64.eqz" }, { 0x51, "i64.eq" }, { 0x52, "i64.ne" }, { 0x53, "i64.lt_s" }, { 0x54, "i64.lt_u" },
        { 0x55, "i64.gt_s" }, { 0x56, "i64.gt_u" }, { 0x57, "i64.le_s" }, { 0x59, "i64.ge_s" },
        { 0x5b, "f32.eq" }, { 0x5c, "f32.ne" }, { 0x5d, "f32.lt" }, { 0x5e, "f32.gt" }, { 0x5f, "f32.le" }, { 0x60, "f32.ge" },
        { 0x61, "f64.eq" }, { 0x62, "f64.ne" }, { 0x63, "f64.lt" }, { 0x64, "f64.gt" }, { 0x65, "f64.le" }, { 0x66, "f64.ge" },
        { 0x6a, "i32.add" }, { 0x6b, "i32.sub" }, { 0x6c, "i32.mul" }, { 0x6d, "i32.div_s" }, { 0x6e, "i32.div_u" }, { 0x6f, "i32.rem_s" },
        { 0x71, "i32.and" }, { 0x72, "i32.or" }, { 0x73, "i32.xor" }, { 0x74, "i32.shl" }, { 0x75, "i32.shr_s" },
        { 0x7c, "i64.add" }, { 0x7d, "i64.sub" }, { 0x7e, "i64.mul" }, { 0x7f, "i64.div_s" }, { 0x80, "i64.div_u" }, { 0x81, "i64.rem_s" },
        { 0x83, "i64.and" }, { 0x84, "i64.or" }, { 0x85, "i64.xor" }, { 0x86, "i64.shl" }, { 0x87, "i64.shr_s" }, { 0x88, "i64.shr_u" },
        { 0x8b, "f32.abs" }, { 0x8c, "f32.neg" }, { 0x8d, "f32.ceil" }, { 0x8e, "f32.floor" }, { 0x8f, "f32.trunc" }, { 0x90, "f32.nearest" }, { 0x91, "f32.sqrt" },
        { 0x92, "f32.add" }, { 0x93, "f32.sub" }, { 0x94, "f32.mul" }, { 0x95, "f32.div" }, { 0x96, "f32.min" }, { 0x97, "f32.max" }, { 0x98, "f32.copysign" },
        { 0x99, "f64.abs" }, { 0x9a, "f64.neg" }, { 0x9b, "f64.ceil" }, { 0x9c, "f64.floor" }, { 0x9d, "f64.trunc" }, { 0x9e, "f64.nearest" }, { 0x9f, "f64.sqrt" },
        { 0xa0, "f64.add" }, { 0xa1, "f64.sub" }, { 0xa2, "f64.mul" }, { 0xa3, "f64.div" }, { 0xa4, "f64.min" }, { 0xa5, "f64.max" }, { 0xa6, "f64.copysign" },
        { 0xa7, "i32.wrap_i64" }, { 0xa8, "i32.trunc_f32_s" }, { 0xaa, "i32.trunc_f64_s" },
        { 0xac, "i64.extend_i32_s" }, { 0xad, "i64.extend_i32_u" }, { 0xae, "i64.trunc_f32_s" }, { 0xb0, "i64.trunc_f64_s" },
        { 0xb2, "f32.convert_i32_s" }, { 0xb4, "f32.convert_i64_s" }, { 0xb6, "f32.demote_f64" },
        { 0xb7, "f64.convert_i32_s" }, { 0xb9, "f64.convert_i64_s" }, { 0xbb, "f64.promote_f32" },
        { 0xbc, "i32.reinterpret_f32" }, { 0xbe, "f32.reinterpret_i32" }
    };

    Bytes instructions;
    for (const auto& [opcode, name] : opcodes)
        instructions.push_back (opcode);

    const auto lines = renderBody (instructions);
    ASSERT_EQ (static_cast<int> (std::size (opcodes)), lines.size());

    for (int i = 0; i < lines.size(); ++i)
        EXPECT_EQ (opcodes[i].second, lines[i]) << "opcode " << static_cast<int> (opcodes[i].first);
}

TEST_F (YdspWasmTextTests, ListsAnUnknownOpcodeAsItsByte)
{
    const auto lines = renderBody ({ 0xbf, 0x01 });

    ASSERT_EQ (2, lines.size());
    EXPECT_EQ ("0xbf", lines[0]);
    EXPECT_EQ ("nop", lines[1]);
}

TEST_F (YdspWasmTextTests, ListsBlocksWithTheirResultType)
{
    const auto lines = renderBody ({ 0x02, 0x40, 0x03, 0x7f, 0x0b, 0x0b, 0x04, 0x7d, 0x05, 0x0b });

    ASSERT_EQ (7, lines.size());
    EXPECT_EQ ("block", lines[0]);
    EXPECT_EQ ("loop (result i32)", lines[1]);
    EXPECT_EQ ("end", lines[2]);
    EXPECT_EQ ("end", lines[3]);
    EXPECT_EQ ("if (result f32)", lines[4]);
    EXPECT_EQ ("else", lines[5]);
    EXPECT_EQ ("end", lines[6]);
}

TEST_F (YdspWasmTextTests, ListsTheIndexOfBranchesCallsAndLocals)
{
    const auto lines = renderBody ({ 0x0c, 0x01, 0x0d, 0x00, 0x10, 0x02, 0x20, 0x03, 0x21, 0x04, 0x22, 0xac, 0x02 });

    ASSERT_EQ (6, lines.size());
    EXPECT_EQ ("br 1", lines[0]);
    EXPECT_EQ ("br_if 0", lines[1]);
    EXPECT_EQ ("call 2", lines[2]);
    EXPECT_EQ ("local.get 3", lines[3]);
    EXPECT_EQ ("local.set 4", lines[4]);
    EXPECT_EQ ("local.tee 300", lines[5]);
}

TEST_F (YdspWasmTextTests, ListsConstantsAsSignedIntegersAndRawFloatBits)
{
    const auto lines = renderBody ({ 0x41, 0x7b, 0x41, 0xe8, 0x07, 0x42, 0x7f, 0x43, 0x00, 0x00, 0x80, 0x3f, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x3f });

    ASSERT_EQ (5, lines.size());
    EXPECT_EQ ("i32.const -5", lines[0]);
    EXPECT_EQ ("i32.const 1000", lines[1]);
    EXPECT_EQ ("i64.const -1", lines[2]);
    EXPECT_EQ ("f32.const 0x3f800000", lines[3]);
    EXPECT_EQ ("f64.const 0x3ff0000000000000", lines[4]);
}

TEST_F (YdspWasmTextTests, ListsSaturatingTruncationsByTheirSubOpcode)
{
    const auto lines = renderBody ({ 0xfc, 0x00, 0xfc, 0x07, 0xfc, 0x08 });

    ASSERT_EQ (3, lines.size());
    EXPECT_EQ ("i32.trunc_sat_f32_s", lines[0]);
    EXPECT_EQ ("i64.trunc_sat_f64_u", lines[1]);
    EXPECT_EQ ("unknown 0xFC", lines[2]);
}

TEST_F (YdspWasmTextTests, ListsMemoryAccessesWithOffsetAndAlignment)
{
    const std::pair<uint8, const char*> accesses[] {
        { 0x28, "i32.load" }, { 0x29, "i64.load" }, { 0x2a, "f32.load" }, { 0x2b, "f64.load" },
        { 0x36, "i32.store" }, { 0x37, "i64.store" }, { 0x38, "f32.store" }, { 0x39, "f64.store" }
    };

    Bytes instructions;
    for (const auto& [opcode, name] : accesses)
        append (instructions, { opcode, 0x02, 0x10 });

    const auto lines = renderBody (instructions);
    ASSERT_EQ (static_cast<int> (std::size (accesses)), lines.size());

    for (int i = 0; i < lines.size(); ++i)
        EXPECT_EQ (String (accesses[i].second) + " offset=16 align=2", lines[i]);
}

TEST_F (YdspWasmTextTests, ListsTheLocalsOfEachGroupWithRunningIndices)
{
    const auto lines = renderBody ({ 0x01 }, { 0x02, 0x02, 0x7f, 0x01, 0x7c });

    ASSERT_EQ (4, lines.size());
    EXPECT_EQ ("(local $0 i32)", lines[0]);
    EXPECT_EQ ("(local $1 i32)", lines[1]);
    EXPECT_EQ ("(local $2 f64)", lines[2]);
    EXPECT_EQ ("nop", lines[3]);
}

TEST_F (YdspWasmTextTests, ListsTypesImportsAndExportsAroundTheFunctions)
{
    const Bytes types { 0x02, 0x60, 0x02, 0x7f, 0x7d, 0x01, 0x7e, 0x60, 0x00, 0x00 };

    const Bytes imports { 0x03,
                          0x03, 'e', 'n', 'v', 0x06, 'm', 'e', 'm', 'o', 'r', 'y', 0x02, 0x01, 0x01, 0x04,
                          0x03, 'e', 'n', 'v', 0x04, 's', 'i', 'n', 'f', 0x00, 0x00,
                          0x03, 'e', 'n', 'v', 0x04, 'h', 'e', 'a', 'p', 0x02, 0x00, 0x02 };

    const Bytes exports { 0x02,
                          0x07, 'p', 'r', 'o', 'c', 'e', 's', 's', 0x00, 0x01,
                          0x06, 'm', 'e', 'm', 'o', 'r', 'y', 0x02, 0x00 };

    auto module = makeHeader();
    append (module, makeSection (1, types));
    append (module, makeSection (2, imports));
    append (module, makeSection (3, { 0x01, 0x01 }));
    append (module, makeSection (7, exports));
    append (module, makeCodeSection ({ 0x01 }, { 0x00 }));

    const auto lines = renderLines (module);

    ASSERT_EQ (12, lines.size());
    EXPECT_EQ ("(module", lines[0]);
    EXPECT_EQ ("(type $t0 (func (param i32 f32) (result i64)))", lines[1]);
    EXPECT_EQ ("(type $t1 (func))", lines[2]);
    EXPECT_EQ ("(import \"env\" \"memory\" (memory 1 4))", lines[3]);
    EXPECT_EQ ("(import \"env\" \"sinf\" (func $0 (type $t0)))", lines[4]);
    EXPECT_EQ ("(import \"env\" \"heap\" (memory 2))", lines[5]);

    // The functions the module defines are numbered after the ones it imports
    EXPECT_EQ ("(func $1 (type $t1)", lines[6]);
    EXPECT_EQ ("nop", lines[7]);
    EXPECT_EQ (")", lines[8]);
    EXPECT_EQ ("(export \"process\" (func $1))", lines[9]);
    EXPECT_EQ ("(export \"memory\" 0x00000000)", lines[10]);
    EXPECT_EQ (")", lines[11]);
}

/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

   This file is part of the JUCE library.
   Copyright (c) 2022 - Raw Material Software Limited

   JUCE is an open source library subject to commercial or open-source
   licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   To use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

#include <gtest/gtest.h>

#include <yup_core/yup_core.h>

#include <map>

using namespace yup;

class JSONTests : public ::testing::Test
{
protected:
    Random random;

    String createRandomWideCharString()
    {
        yup_wchar buffer[40] = { 0 };

        for (int i = 0; i < numElementsInArray (buffer) - 1; ++i)
        {
            if (random.nextBool())
            {
                do
                {
                    buffer[i] = static_cast<yup_wchar> (1 + random.nextInt (0x10ffff - 1));
                } while (! CharPointer_UTF16::canRepresent (buffer[i]));
            }
            else
            {
                buffer[i] = static_cast<yup_wchar> (1 + random.nextInt (0xff));
            }
        }

        return CharPointer_UTF32 (buffer);
    }

    String createRandomIdentifier()
    {
        char buffer[30] = { 0 };

        for (int i = 0; i < numElementsInArray (buffer) - 1; ++i)
        {
            static const char chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-:";
            buffer[i] = chars[random.nextInt (sizeof (chars) - 1)];
        }

        return CharPointer_ASCII (buffer);
    }

    var createRandomDouble()
    {
        return var ((random.nextDouble() * 1000.0) + 0.1);
    }

    var createRandomVar (int depth)
    {
        switch (random.nextInt (depth > 3 ? 6 : 8))
        {
            case 0:
                return {};
            case 1:
                return random.nextInt();
            case 2:
                return random.nextInt64();
            case 3:
                return random.nextBool();
            case 4:
                return createRandomDouble();
            case 5:
                return createRandomWideCharString();

            case 6:
            {
                var v (createRandomVar (depth + 1));

                for (int i = 1 + random.nextInt (5); --i >= 0;)
                    v.append (createRandomVar (depth + 1));

                return v;
            }

            case 7:
            {
                auto o = new DynamicObject();

                for (int i = random.nextInt (5); --i >= 0;)
                    o->setProperty (createRandomIdentifier(), createRandomVar (depth + 1));

                return o;
            }

            default:
                return {};
        }
    }
};

TEST_F (JSONTests, ParseAndGenerate)
{
    EXPECT_EQ (JSON::parse (String()), var());
    EXPECT_TRUE (JSON::parse ("{}").isObject());
    EXPECT_TRUE (JSON::parse ("[]").isArray());
    EXPECT_TRUE (JSON::parse ("[ 1234 ]")[0].isInt());
    EXPECT_TRUE (JSON::parse ("[ 12345678901234 ]")[0].isInt64());
    EXPECT_TRUE (JSON::parse ("[ 1.123e3 ]")[0].isDouble());
    EXPECT_TRUE (JSON::parse ("[ -1234]")[0].isInt());
    EXPECT_TRUE (JSON::parse ("[-12345678901234]")[0].isInt64());
    EXPECT_TRUE (JSON::parse ("[-1.123e3]")[0].isDouble());

    for (int i = 100; --i >= 0;)
    {
        var v = i > 0 ? createRandomVar (0) : var();
        bool oneLine = random.nextBool();

        String asString = JSON::toString (v, oneLine);
        var parsed = JSON::parse ("[" + asString + "]")[0];
        String parsedString = JSON::toString (parsed, oneLine);

        EXPECT_FALSE (asString.isEmpty());
        EXPECT_EQ (parsedString, asString);
    }
}

TEST_F (JSONTests, RejectsMinusWithoutDigit)
{
    EXPECT_TRUE (JSON::parse ("-").isVoid());
    EXPECT_TRUE (JSON::parse ("[-]").isVoid());
    EXPECT_TRUE (JSON::parse ("[-x]").isVoid());
    EXPECT_TRUE (JSON::parse ("[-").isVoid());
}

TEST_F (JSONTests, SurrogateEscapes)
{
    auto pair = JSON::parse ("[\"\\ud83d\\ude00\"]");
    EXPECT_EQ ((yup_wchar) 0x1f600, pair[0].toString().getCharPointer().getAndAdvance());

    const auto unpairedString = JSON::parse ("[\"\\ud800\\u0041\"]")[0].toString();
    auto unpaired = unpairedString.getCharPointer();
    EXPECT_EQ ((yup_wchar) 0xfffd, unpaired.getAndAdvance());
    EXPECT_EQ ((yup_wchar) 'A', unpaired.getAndAdvance());

    var result;
    EXPECT_TRUE (JSON::parse ("[\"\\ud800\\u", result).failed());
    EXPECT_TRUE (JSON::parse ("[\"\\ud800\\u12", result).failed());
}

TEST_F (JSONTests, FloatFormatting)
{
    std::map<double, String> tests {
        { 1, "1.0" },
        { 1.1, "1.1" },
        { 1.01, "1.01" },
        { 0.76378, "0.76378" },
        { -10, "-10.0" },
        { 10.01, "10.01" },
        { 0.0123, "0.0123" },
        { -3.7e-27, "-3.7e-27" },
        { 1e+40, "1.0e40" },
        { -12345678901234567.0, "-1.234567890123457e16" },
        { 192000, "192000.0" },
        { 1234567, "1.234567e6" },
        { 0.00006, "0.00006" },
        { 0.000006, "6.0e-6" }
    };

    for (const auto& [value, expected] : tests)
    {
        EXPECT_EQ (JSON::toString (value), expected);
    }
}

TEST_F (JSONTests, ParseNullKeyword)
{
    auto v = JSON::parse ("[null]")[0];
    EXPECT_TRUE (v.isVoid());
}

TEST_F (JSONTests, ParseBoolValues)
{
    auto trueVal = JSON::parse ("[true]")[0];
    auto falseVal = JSON::parse ("[false]")[0];

    EXPECT_TRUE (trueVal.isBool());
    EXPECT_TRUE (falseVal.isBool());
    EXPECT_TRUE (static_cast<bool> (trueVal));
    EXPECT_FALSE (static_cast<bool> (falseVal));
}

TEST_F (JSONTests, ParseSimpleStringValue)
{
    auto v = JSON::parse ("[\"hello world\"]")[0];
    EXPECT_TRUE (v.isString());
    EXPECT_EQ ("hello world", v.toString());
}

TEST_F (JSONTests, ParseNestedObject)
{
    auto v = JSON::parse (R"({"outer": {"inner": 42}})");
    EXPECT_TRUE (v.isObject());
    EXPECT_TRUE (v["outer"].isObject());
    EXPECT_EQ (42, (int) v["outer"]["inner"]);
}

TEST_F (JSONTests, ParseNumberVariants)
{
    EXPECT_EQ (-42, static_cast<int> (JSON::parse ("[-42]")[0]));
    EXPECT_EQ (3, static_cast<int> (JSON::parse ("[3]")[0]));
    EXPECT_DOUBLE_EQ (3.14, static_cast<double> (JSON::parse ("[3.14]")[0]));
    EXPECT_DOUBLE_EQ (1e5, static_cast<double> (JSON::parse ("[1e5]")[0]));
    EXPECT_DOUBLE_EQ (1.5e-3, static_cast<double> (JSON::parse ("[1.5e-3]")[0]));

    // Large int64
    auto large = JSON::parse ("[9223372036854775807]")[0];
    EXPECT_TRUE (large.isInt64());
    EXPECT_EQ (std::numeric_limits<int64>::max(), static_cast<int64> (large));
}

TEST_F (JSONTests, RequiresOneCompleteDocument)
{
    var result = 42;
    for (const auto* text : { "", "   ", "[] false", "{}{}", "[1,]", "{\"a\":1,}", "[true]junk", "[\v1]", "[]\f" })
    {
        EXPECT_TRUE (JSON::parse (text, result).failed()) << text;
        EXPECT_EQ ((int) result, 42);
    }

    EXPECT_TRUE (JSON::parse (" \t[]\r\n", result).wasOk());
    EXPECT_TRUE (JSON::fromString ("truefalse").isVoid());
    EXPECT_TRUE (JSON::fromString ("1.2 3").isVoid());
    EXPECT_TRUE (JSON::fromString ("5.0foo").isVoid());
    EXPECT_TRUE (JSON::parse ("[5.0f]", result).failed());
    EXPECT_EQ ((int) JSON::fromString (" 42\n"), 42);
}

TEST_F (JSONTests, NumbersRespectSignedLimitsAndDecimalSyntax)
{
    var result;
    for (const auto* text : { "[- 1]", "[01]", "[-00]", "[1.]", "[1.e3]", "[1e+]",
                               "[9223372036854775808]", "[-9223372036854775809]", "[18446744073709551616]",
                               "[1e99999999999999999999]" })
        EXPECT_TRUE (JSON::parse (text, result).failed()) << text;

    ASSERT_TRUE (JSON::parse ("[-9223372036854775808,9223372036854775807,100000000000000000000e-20]", result).wasOk());
    EXPECT_EQ ((int64) result[0], std::numeric_limits<int64>::min());
    EXPECT_EQ ((int64) result[1], std::numeric_limits<int64>::max());
    EXPECT_EQ ((double) result[2], 1.0);
}

TEST_F (JSONTests, StringEscapesAreValidJson)
{
    EXPECT_EQ (JSON::escapeString ("\a"), "\\u0007");
    EXPECT_EQ (JSON::fromString ("\"\\u0007\"").toString(), "\a");
    var result;
    EXPECT_TRUE (JSON::parse ("[\"bad\\q\"]", result).failed());
    EXPECT_TRUE (JSON::parse ("[\"\\a\"]", result).failed());
    EXPECT_TRUE (JSON::parse ("[\"raw\nnewline\"]", result).failed());

    const String script ("'it\\'s' + 1");
    auto cursor = script.getCharPointer();
    ASSERT_TRUE (JSON::parseQuotedString (cursor, result).wasOk());
    EXPECT_EQ (result.toString(), "it's");
    EXPECT_EQ (String (cursor), " + 1");
}

TEST_F (JSONTests, ParseEmptyContainers)
{
    auto emptyObj = JSON::parse ("{}");
    EXPECT_TRUE (emptyObj.isObject());
    EXPECT_EQ (0, emptyObj.getDynamicObject()->getProperties().size());

    auto emptyArr = JSON::parse ("[]");
    EXPECT_TRUE (emptyArr.isArray());
    EXPECT_EQ (0, emptyArr.size());
}

TEST_F (JSONTests, ParseObjectErrorPaths)
{
    var result;

    // Missing closing brace
    EXPECT_TRUE (JSON::parse ("{\"a\": 1", result).failed());

    // Missing colon
    EXPECT_TRUE (JSON::parse ("{\"a\" 1}", result).failed());

    // Missing property name quotes
    EXPECT_TRUE (JSON::parse ("{a: 1}", result).failed());

    // Invalid property name
    EXPECT_TRUE (JSON::parse ("{\"\": 1}", result).failed());

    // Missing comma or brace
    EXPECT_TRUE (JSON::parse ("{\"a\": 1 \"b\": 2}", result).failed());
}

TEST_F (JSONTests, ParseArrayErrorPaths)
{
    var result;

    // Missing closing bracket
    EXPECT_TRUE (JSON::parse ("[1, 2", result).failed());

    // Missing comma or bracket
    EXPECT_TRUE (JSON::parse ("[1 2]", result).failed());
}

TEST_F (JSONTests, ParseAnyUnexpectedChar)
{
    // fromString with unexpected character should return void
    EXPECT_TRUE (JSON::fromString ("invalid").isVoid());
    EXPECT_TRUE (JSON::fromString ("@invalid").isVoid());
}

TEST_F (JSONTests, WriteUndefined)
{
    // JSON write of undefined
    EXPECT_EQ ("undefined", JSON::toString (var::undefined()));
}

TEST_F (JSONTests, WriteNonFiniteDouble)
{
    // JSON writes null for non-finite doubles
    EXPECT_EQ ("null", JSON::toString (var (std::numeric_limits<double>::infinity())));
    EXPECT_EQ ("null", JSON::toString (var (-std::numeric_limits<double>::infinity())));
    EXPECT_EQ ("null", JSON::toString (var (std::numeric_limits<double>::quiet_NaN())));
}

TEST_F (JSONTests, ParseQuotedStringErrors)
{
    var result;

    // Not a quoted string
    String notQuoted = "hello";
    auto t = notQuoted.getCharPointer();
    EXPECT_TRUE (JSON::parseQuotedString (t, result).failed());

    // Unterminated string
    String unterminated = "\"hello";
    t = unterminated.getCharPointer();
    EXPECT_TRUE (JSON::parseQuotedString (t, result).failed());
}

TEST_F (JSONTests, ParseQuotedStringEscapes)
{
    var result;

    // Various escapes
    String newline = "\"hello\\nworld\"";
    auto t = newline.getCharPointer();
    EXPECT_TRUE (JSON::parseQuotedString (t, result).wasOk());
    EXPECT_EQ ("hello\nworld", result.toString());

    String tab = "\"hello\\tworld\"";
    t = tab.getCharPointer();
    EXPECT_TRUE (JSON::parseQuotedString (t, result).wasOk());
    EXPECT_EQ ("hello\tworld", result.toString());

    // Unicode escape
    String unicode = "\"caf\\u00e9\"";
    t = unicode.getCharPointer();
    EXPECT_TRUE (JSON::parseQuotedString (t, result).wasOk());
    EXPECT_EQ (String::fromUTF8 ("café"), result.toString());
}

TEST_F (JSONTests, EscapeString)
{
    EXPECT_EQ ("hello world", JSON::escapeString ("hello world"));
    EXPECT_EQ ("line\\nbreak", JSON::escapeString ("line\nbreak"));
    EXPECT_EQ ("tab\\there", JSON::escapeString ("tab\there"));
    EXPECT_EQ ("quote \\\" here", JSON::escapeString ("quote \" here"));
    EXPECT_EQ ("back\\\\slash", JSON::escapeString ("back\\slash"));
}

TEST_F (JSONTests, WriteToStream)
{
    MemoryOutputStream mo;
    var data = JSON::parse ("{\"a\": 1, \"b\": 2}");
    JSON::writeToStream (mo, data, false);
    auto text = mo.toUTF8();
    // Verify round-trip: the output should parse back to the same data
    auto reparsed = JSON::parse (text);
    EXPECT_EQ (1, static_cast<int> (reparsed["a"]));
    EXPECT_EQ (2, static_cast<int> (reparsed["b"]));
}

TEST_F (JSONTests, NegativeIndentBehavesLikeZero)
{
    const auto data = JSON::parse ("[{\"value\":1}]");
    const JSON::FormatOptions format;
    EXPECT_EQ (JSON::toString (data, format.withIndentLevel (-1)), JSON::toString (data, format));
}

TEST_F (JSONTests, ToStringFormatOptions)
{
    auto v = JSON::parse ("{\"a\": 1, \"b\": [1, 2]}");

    EXPECT_EQ ("{\"a\": 1, \"b\": [1, 2]}", JSON::toString (v, true));

    auto multi = JSON::toString (v, false);
    auto reparsed = JSON::parse (multi);
    EXPECT_EQ (1, static_cast<int> (reparsed["a"]));
    EXPECT_EQ (2, static_cast<int> (reparsed["b"].size()));
}

TEST_F (JSONTests, WriteNonDynamicObject)
{
    // Writing a non-DynamicObject object hits jassertfalse in debug;
    // in release it just does nothing. Ensure toString doesn't crash.
    var v (42); // an int, not an object
    EXPECT_TRUE (JSON::toString (v).isNotEmpty());
}

TEST_F (JSONTests, DeeplyNestedInputIsRejected)
{
    String json;

    for (int i = 0; i < 300; ++i)
        json << "[";

    for (int i = 0; i < 300; ++i)
        json << "]";

    var result;
    EXPECT_TRUE (JSON::parse (json, result).failed());
}

TEST_F (JSONTests, DeeplyNestedOutputIsTruncated)
{
    var nested (1);

    for (int i = 0; i < 300; ++i)
    {
        auto outer = var (Array<var>());
        outer.getArray()->add (nested);
        nested = outer;
    }

    EXPECT_TRUE (JSON::toString (nested, true).contains ("null"));
}

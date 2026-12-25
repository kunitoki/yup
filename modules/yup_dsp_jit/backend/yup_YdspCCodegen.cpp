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

namespace
{

//==============================================================================
class YdspCCodegenImpl
{
public:
    YdspCCodegenImpl (const YdspIrFunction& fnToCompile, const YdspCCodegen::Options& optionsToUse, YdspDiagnostics& diagnosticsToUse)
        : fn (fnToCompile)
        , options (optionsToUse)
        , diagnostics (diagnosticsToUse)
        , valueTypes (resolveValueTypes (fnToCompile))
        , paramOffsets (ydspEndpointByteOffsets (fnToCompile.paramTypes))
        , paramOutOffsets (ydspEndpointByteOffsets (fnToCompile.paramOutTypes))
        , outputLine (optionsToUse.firstLine)
    {
    }

    String compile()
    {
        if (fn.vectorized && fn.vectorWidth != 4 && fn.vectorWidth != 8)
        {
            fail ("unsupported vector width " + String (fn.vectorWidth));
            return {};
        }

        analyze();

        if (failed)
            return {};

        emitPrologue();

        for (size_t block = 0; block < fn.blocks.size(); ++block)
            emitBlock (static_cast<int> (block));

        emitEpilogue();

        return failed ? String() : text;
    }

private:
    //==============================================================================
    // Types and names

    static YdspValueType storageType (YdspValueType type) noexcept
    {
        return type == YdspValueType::boolType ? YdspValueType::int32Type : type;
    }

    static const char* scalarType (YdspValueType type) noexcept
    {
        switch (storageType (type))
        {
            case YdspValueType::float32Type: return "float";
            case YdspValueType::float64Type: return "double";
            case YdspValueType::int64Type:   return "int64_t";
            default:                         return "int32_t";
        }
    }

    static const char* suffix (YdspValueType type) noexcept
    {
        switch (storageType (type))
        {
            case YdspValueType::float32Type: return "f32";
            case YdspValueType::float64Type: return "f64";
            case YdspValueType::int64Type:   return "i64";
            default:                         return "i32";
        }
    }

    YdspValueType typeOf (int value) const noexcept
    {
        return value >= 0 && static_cast<size_t> (value) < valueTypes.size()
                 ? valueTypes[static_cast<size_t> (value)]
                 : YdspValueType::boolType;
    }

    bool isVector (int value) const noexcept { return fn.laneCountOf (value) > 1; }
    bool isFloat (int value) const noexcept { return isFloatValueType (typeOf (value)); }
    bool is64Bit (int value) const noexcept { return is64BitValueType (typeOf (value)); }

    String f32x (int value) const { return fn.laneCountOf (value) == 8 ? "ydsp_f32x8" : "ydsp_f32x4"; }
    String i32x (int value) const { return fn.laneCountOf (value) == 8 ? "ydsp_i32x8" : "ydsp_i32x4"; }
    String vectorType (int value) const { return isFloat (value) ? f32x (value) : i32x (value); }

    String vectorConversion (const YdspIrInst& inst, const char* operation) const
    {
        return vectorType (inst.result) + operation + suffix (typeOf (inst.a)) + "x" + String (fn.laneCountOf (inst.a));
    }

    static String v (int value) { return "v" + String (value); }

    // The value, converted when it is not of the type the operation takes.
    String as (int value, YdspValueType wanted) const
    {
        if (storageType (typeOf (value)) == storageType (wanted))
            return v (value);

        return "(" + String (scalarType (wanted)) + ") " + v (value);
    }

    String index (int value) const { return "(ptrdiff_t) " + v (value); }

    static String call (const String& name, const String& a) { return name + " (" + a + ")"; }
    static String call (const String& name, const String& a, const String& b) { return name + " (" + a + ", " + b + ")"; }
    static String call (const String& name, const String& a, const String& b, const String& c) { return name + " (" + a + ", " + b + ", " + c + ")"; }

    static String floatLiteral (double value, YdspValueType type)
    {
        const bool isSingle = type != YdspValueType::float64Type;
        const double shown = isSingle ? static_cast<double> (static_cast<float> (value)) : value;

        if (std::isnan (shown))
            return isSingle ? "NAN" : "(double) NAN";

        if (std::isinf (shown))
            return String (shown < 0.0 ? "-" : "") + (isSingle ? "INFINITY" : "(double) INFINITY");

        // Enough digits to read back the same value. The decimal point is the one of C whatever the locale.
        auto literal = String::formatted (isSingle ? "%.9g" : "%.17g", shown).replaceCharacter (',', '.');

        if (! literal.containsAnyOf (".e"))
            literal << ".0";

        return isSingle ? literal + "f" : literal;
    }

    static String intLiteral (int64_t value, YdspValueType type)
    {
        if (type == YdspValueType::int64Type)
            return value == std::numeric_limits<int64_t>::min() ? String ("INT64_MIN") : "INT64_C (" + String (value) + ")";

        const auto narrowed = static_cast<int32_t> (value);
        return narrowed == std::numeric_limits<int32_t>::min() ? String ("INT32_MIN") : String (narrowed);
    }

    // The field of YdspEventContext at a byte offset of the compiling host.
    static const char* eventFieldName (int hostOffset) noexcept
    {
        struct Field
        {
            size_t offset;
            const char* name;
        };

        static constexpr Field fields[] = {
            { offsetof (YdspEventContext, pitch), "pitch" },
            { offsetof (YdspEventContext, velocity), "velocity" },
            { offsetof (YdspEventContext, pressure), "pressure" },
            { offsetof (YdspEventContext, slide), "slide" },
            { offsetof (YdspEventContext, bend), "bend" },
            { offsetof (YdspEventContext, value), "value" },
            { offsetof (YdspEventContext, index), "index" },
            { offsetof (YdspEventContext, flags), "flags" },
            { offsetof (YdspEventContext, channel), "channel" },
            { offsetof (YdspEventContext, sampleOffset), "sampleOffset" }
        };

        for (const auto& field : fields)
            if (static_cast<int> (field.offset) == hostOffset)
                return field.name;

        return nullptr;
    }

    struct MathFunction
    {
        const char* name = nullptr;
        bool isBinary = false;
        bool hasLanes = false; // SLEEF has it for four lanes
        bool hasFastLanes = false; // and at its u35 accuracy
    };

    static MathFunction mathFunction (YdspIrOp op) noexcept
    {
        switch (op)
        {
            case YdspIrOp::sinF:      return { "sin", false, true, true };
            case YdspIrOp::cosF:      return { "cos", false, true, true };
            case YdspIrOp::tanF:      return { "tan", false, true, true };
            case YdspIrOp::asinF:     return { "asin", false, true, true };
            case YdspIrOp::acosF:     return { "acos", false, true, true };
            case YdspIrOp::atanF:     return { "atan", false, true, true };
            case YdspIrOp::sinhF:     return { "sinh", false, true, true };
            case YdspIrOp::coshF:     return { "cosh", false, true, true };
            case YdspIrOp::tanhF:     return { "tanh", false, true, true };
            case YdspIrOp::asinhF:    return { "asinh", false, true, false };
            case YdspIrOp::acoshF:    return { "acosh", false, true, false };
            case YdspIrOp::atanhF:    return { "atanh", false, true, false };
            case YdspIrOp::expF:      return { "exp", false, true, false };
            case YdspIrOp::logF:      return { "log", false, true, true };
            case YdspIrOp::log10F:    return { "log10", false, true, false };
            case YdspIrOp::roundF:    return { "round", false, false, false };
            case YdspIrOp::powF:      return { "pow", true, true, false };
            case YdspIrOp::atan2F:    return { "atan2", true, true, true };
            case YdspIrOp::fmodF:     return { "fmod", true, true, false };
            case YdspIrOp::copysignF: return { "copysign", true, false, false };
            default:                  return {};
        }
    }

    //==============================================================================
    // Output

    void write (const String& line)
    {
        text << line << "\n";
        ++outputLine;
    }

    void fail (const String& message)
    {
        if (! failed)
            diagnostics.addError (YdspSourceRange {}, "C codegen: " + message + " (kernel '" + fn.name + "')");

        failed = true;
    }

    void statement (const String& code) { write ("    " + code + ";"); }
    void assign (const YdspIrInst& inst, const String& expression) { statement (v (inst.result) + " = " + expression); }

    static String quotedPath (const String& path)
    {
        return "\"" + path.replaceCharacter ('\\', '/').replace ("\"", "\\\"") + "\"";
    }

    // Maps what follows to the statement of the patch an instruction comes from. One a pass made,
    // which has none, stays with the statement before it, and with the generated file at the start of a block.
    void setLocation (const YdspIrInst& inst, bool isFirstOfBlock)
    {
        if (! options.lineDirectives)
            return;

        const bool hasSource = inst.sourceLine > 0
                            && inst.sourceIndex >= 0
                            && static_cast<size_t> (inst.sourceIndex) < fn.sourceIds.size()
                            && fn.sourceIds[static_cast<size_t> (inst.sourceIndex)].isNotEmpty();

        if (! hasSource)
        {
            if (isFirstOfBlock)
                resetLocation();

            return;
        }

        if (inst.sourceIndex == currentSourceIndex && inst.sourceLine == currentSourceLine)
            return;

        write ("#line " + String (inst.sourceLine) + " " + quotedPath (fn.sourceIds[static_cast<size_t> (inst.sourceIndex)]));
        currentSourceIndex = inst.sourceIndex;
        currentSourceLine = inst.sourceLine;
    }

    void resetLocation()
    {
        if (currentSourceIndex < 0)
            return;

        write ("#line " + String (outputLine + 1) + " " + quotedPath (options.generatedFileName));
        currentSourceIndex = -1;
        currentSourceLine = 0;
    }

    //==============================================================================
    // Analysis: the values to declare, the memory to reach and the blocks to label

    YdspValueType streamType (bool isInput, int stream, YdspValueType fallback) const noexcept
    {
        const auto& declared = isInput ? fn.inputTypes : fn.outputTypes;

        return stream >= 0 && static_cast<size_t> (stream) < declared.size()
                 ? storageType (declared[static_cast<size_t> (stream)])
                 : storageType (fallback);
    }

    // A C compiler can turn several linear indices into pointers with a common offset.
    void findRingBank (const YdspValueUseCounts& counts)
    {
        using Op = YdspIrOp;
        if (! fn.isSampleMode || fn.isInit || fn.isEventHandler || fn.int32Scalars < 4 || valueTypes.size() != counts.definitions.size()
            || fn.loops.size() != 1 || fn.blocks.size() != 4)
            return;

        const auto& loop = fn.loops.front();
        const auto& entry = fn.blocks[0];
        const auto& head = fn.blocks[1];
        const auto& body = fn.blocks[2];
        const int frame = loop.induction;
        if (loop.unrolled || loop.headerBlock != 1 || loop.exitBlock != 3 || loop.bound.kind != YdspLoopBoundKind::blockSize
            || entry.term != YdspIrTerm::fallthrough || fn.blocks[3].term != YdspIrTerm::fallthrough
            || head.term != YdspIrTerm::branchIf || head.termTarget != 2 || head.termTarget2 != 3
            || head.insts.size() != 1 || head.insts.front().op != Op::ltI || head.insts.front().a != frame
            || head.termCond != head.insts.front().result || body.term != YdspIrTerm::branch || body.termTarget != 1)
            return;

        const auto fromEntry = [&] (int id, Op opcode, int literal = 0)
        {
            return counts.definedOnce (id) && std::any_of (entry.insts.begin(), entry.insts.end(), [=] (const auto& op)
            { return op.result == id && op.op == opcode && (opcode != Op::constI || op.ivalue == literal); });
        };
        const auto setsFrame = [frame] (const auto& op) { return op.result == frame; };
        const auto start = std::find_if (entry.insts.begin(), entry.insts.end(), setsFrame);
        const auto step = std::find_if (body.insts.begin(), body.insts.end(), setsFrame);
        if (typeOf (frame) != YdspValueType::int32Type || isVector (frame) || counts.definitions[frame] != 2 || ! fromEntry (head.insts.front().b, Op::loadBlockSize)
            || start == entry.insts.end() || start->op != Op::movI || ! fromEntry (start->a, Op::constI, 0)
            || step == body.insts.end() || step->op != Op::addI || step->a != frame || ! fromEntry (step->b, Op::constI, 1))
            return;

        // A direct array index is already proven in range, but may start past the wrap point.
        // A read after the step would see the unwrapped position on the last sample of a span.
        std::vector<bool> indexed (valueTypes.size());
        std::vector<const YdspIrInst*> lastUse (valueTypes.size());
        forEachValueUse (fn, [&] (int block, int index, int operand, int value)
        {
            if (block != 2 || static_cast<size_t> (value) >= valueTypes.size())
                return;

            const auto& op = body.insts[index];
            lastUse[value] = &op;
            if (operand == 0 && (op.op == Op::loadStateArrayF || op.op == Op::loadStateArrayI))
                indexed[value] = true;
        });

        for (const auto& load : entry.insts)
        {
            const int id = load.result;
            if (load.op != Op::loadStateI || typeOf (id) != YdspValueType::int32Type || isVector (id) || counts.definitions[id] != 2 || ! indexed[id])
                continue;

            const auto& advance = *lastUse[id];
            if (advance.op == Op::advanceWrapI && advance.result == id && advance.a == id
                && advance.ivalue >= 64 && advance.ivalue <= std::numeric_limits<int32>::max())
                ringLengths.emplace (id, static_cast<int> (advance.ivalue));
        }

        if (ringLengths.size() < 4)
            ringLengths.clear();
    }

    void analyze()
    {
        const YdspValueUseCounts counts (fn);
        findRingBank (counts);
        std::set<int> floatZeros, gainOperands;

        const auto useValue = [this] (int value)
        {
            if (value >= 0)
                usedValues.insert (value);
        };

        const auto useStream = [this] (bool isInput, int stream, YdspValueType accessType)
        {
            if (stream < 0)
            {
                fail ("a stream is addressed before the first one");
                return;
            }

            auto& streams = isInput ? inputStreams : outputStreams;
            streams.try_emplace (stream, streamType (isInput, stream, accessType));
        };

        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            const auto& block = fn.blocks[b];
            const auto next = static_cast<int> (b) + 1;

            for (const auto& inst : block.insts)
            {
                useValue (inst.result);

                if (! ydspFirstOperandIsSlot (inst.op))
                    useValue (inst.a);

                useValue (inst.b);
                useValue (inst.c);
                usage.add (inst.op);

                switch (inst.op)
                {
                    case YdspIrOp::constF:
                        if (inst.fvalue == 0.0 && counts.definedOnce (inst.result))
                            floatZeros.insert (inst.result);
                        break;

                    case YdspIrOp::mulF:
                    case YdspIrOp::fmaF:
                    case YdspIrOp::fmsubF:
                        if (isVector (inst.result) && counts.definedOnce (inst.b) && counts.useCount (inst.b) == 1)
                            gainOperands.insert (inst.b);
                        break;

                    case YdspIrOp::loadInput:
                        useStream (true, inst.memIndex, typeOf (inst.result));
                        break;

                    case YdspIrOp::loadInputAddress:
                        useStream (true, inst.memIndex, YdspValueType::float32Type);
                        break;

                    case YdspIrOp::loadOutput:
                        useStream (false, inst.memIndex, typeOf (inst.result));
                        break;

                    case YdspIrOp::storeOutput:
                        useStream (false, inst.memIndex, typeOf (inst.b));
                        break;

                    case YdspIrOp::loadOutputAddress:
                        useStream (false, inst.memIndex, YdspValueType::float32Type);
                        break;

                    default:
                        break;
                }
            }

            if (block.term == YdspIrTerm::branch && block.termTarget >= 0 && block.termTarget != next)
            {
                branchTargets.insert (block.termTarget);
            }
            else if (block.term == YdspIrTerm::branchIf && block.termTarget >= 0 && block.termTarget2 >= 0)
            {
                useValue (block.termCond);

                if (block.termTarget != next)
                    branchTargets.insert (block.termTarget);

                if (block.termTarget2 != next)
                    branchTargets.insert (block.termTarget2);
            }
        }

        if (! floatZeros.empty())
            for (const auto& block : fn.blocks)
                for (size_t i = 2; i < block.insts.size(); ++i)
                {
                    const auto& cast = block.insts[i];
                    if (cast.op != YdspIrOp::ftoi || ! cast.boundedFloatToInt || isVector (cast.result)
                        || typeOf (cast.result) != YdspValueType::int32Type)
                        continue;

                    const auto& cmp = block.insts[i - 2];
                    const auto& select = block.insts[i - 1];
                    if (cmp.op == YdspIrOp::geF && floatZeros.contains (cmp.b) && typeOf (cmp.a) == YdspValueType::float32Type
                        && select.op == YdspIrOp::selectB && select.a == cmp.result && select.b == cmp.a && select.c == cmp.b
                        && cast.a == select.result && counts.definedOnce (cmp.result) && counts.useCount (cmp.result) == 1
                        && counts.definedOnce (select.result) && counts.useCount (select.result) == 1)
                    {
                        guardedCasts.insert (cmp.result);
                        usedValues.erase (cmp.result);
                        usedValues.erase (select.result);
                    }
                }

        // Four adjacent broadcasts can share one register across the sample loop.
        if (gainOperands.size() >= 4)
            for (const auto& block : fn.blocks)
            {
                size_t run = 0;
                for (const auto& inst : block.insts)
                {
                    if (inst.op != YdspIrOp::vsplat || ! gainOperands.contains (inst.result)
                        || typeOf (inst.result) != YdspValueType::float32Type || fn.laneCountOf (inst.result) != 4)
                    {
                        run = 0;
                        continue;
                    }
                    if (++run == 4)
                    {
                        const auto* first = &inst - 3;
                        for (int lane = 0; lane < 4; ++lane)
                        {
                            gainLanes.emplace (first[lane].result, std::make_pair (first->result, lane));
                            if (lane != 0)
                                usedValues.erase (first[lane].result);
                        }
                        run = 0;
                    }
                }
            }

        for (const int value : usedValues)
        {
            if (isVector (value) && is64BitValueType (typeOf (value)))
                fail ("a 64-bit value has lanes");
            if (isVector (value) && fn.laneCountOf (value) != 4 && fn.laneCountOf (value) != 8)
                fail ("unsupported vector width " + String (fn.laneCountOf (value)));
        }

        if (fn.isEventHandler && (usage.paramOut || usage.blockSize || ! inputStreams.empty() || ! outputStreams.empty()))
            fail ("an event handler reaches a stream, a meter or the block size");
    }

    //==============================================================================
    // The function around the blocks

    void emitPrologue()
    {
        // The context is taken untyped, so that what declares the function needs no type of this file.
        const String signature = "void " + options.functionName + " (void* context)";
        const String contextType = fn.isEventHandler ? "YdspEventContext" : "YdspKernelContext";

        write (signature + ";");
        write ({});
        write (signature);
        write ("{");
        statement (contextType + "* const ctx = (" + contextType + "*) context");

        for (const int value : usedValues)
        {
            if (! isVector (value))
                statement (String (scalarType (typeOf (value))) + " " + v (value) + " = 0");
            else
                statement (vectorType (value) + " " + v (value) + " = " + vectorType (value) + (isFloat (value) ? "_zero()" : "_splat (0)"));
        }

        // The memory of the graph is no host buffer, and each of these is the only way in the function to its own.
        if (usage.state)
            statement ("uint8_t* YDSP_KERNEL_RESTRICT const state = (uint8_t*) ctx->state");

        if (usage.stateArrays)
            statement ("uint8_t* YDSP_KERNEL_RESTRICT const arrays = (uint8_t*) ctx->stateArrays");

        if (usage.params)
            statement ("uint8_t* const params = (uint8_t*) ctx->params");

        if (usage.paramOut)
            statement ("uint8_t* const paramOut = (uint8_t*) ctx->paramOut");

        if (usage.sampleRate)
            statement ("const float sampleRate = ctx->sampleRate");

        if (usage.blockSize)
            statement ("const int32_t numSamples = ctx->numSamples");

        if (! ringLengths.empty())
            statement ("int64_t ringSpan");

        if (usage.outputEvents)
            statement ("void* const outputEvents = ctx->outputEvents");

        if (usage.traceQueue)
            statement ("void* const traceQueue = ctx->traceQueue");

        for (const auto& [stream, type] : inputStreams)
            statement ("const " + String (scalarType (type)) + "* const in" + String (stream)
                       + " = (const " + scalarType (type) + "*) ctx->inputs[" + String (stream) + "]");

        for (const auto& [stream, type] : outputStreams)
            statement (String (scalarType (type)) + "* const out" + String (stream)
                       + " = (" + scalarType (type) + "*) ctx->outputs[" + String (stream) + "]");

        statement ("(void) ctx");
    }

    void emitEpilogue()
    {
        if (usesExitLabel)
            write ("Lexit: ;");

        if (options.lineDirectives)
            resetLocation();

        write ("}");
    }

    String label (int block)
    {
        if (static_cast<size_t> (block) < fn.blocks.size())
            return "L" + String (block);

        usesExitLabel = true;
        return "Lexit";
    }

    void emitBlock (int blockIndex)
    {
        const auto& block = fn.blocks[static_cast<size_t> (blockIndex)];
        const auto next = blockIndex + 1;

        if (branchTargets.count (blockIndex) != 0)
            write ("L" + String (blockIndex) + ": ;");

        const bool ringBank = blockIndex == 2 && ! ringLengths.empty();
        if (ringBank)
        {
            resetLocation();
            const auto& test = fn.blocks[1].insts.front();
            statement ("ringSpan = " + v (test.b) + " - " + v (test.a));
            for (const auto& [id, length] : ringLengths)
                statement ("ringSpan = ydsp_min_i64 (ringSpan, (int64_t) " + String (length) + " - " + v (id) + ")");
            write ("Lspan: ;");
        }

        bool isFirst = true;

        for (size_t i = 0; i < block.insts.size(); ++i)
        {
            const auto& inst = block.insts[i];
            if (isMoveOpcode (inst.op) && inst.result == inst.a)
                continue;

            setLocation (inst, isFirst);
            isFirst = false;

            if (inst.op == YdspIrOp::geF && guardedCasts.contains (inst.result))
            {
                i += 2;
                assign (block.insts[i], call ("ydsp_nonnegative_f32_to_i32", v (inst.a)));
            }
            else if (fn.isStrictSinCosPair (block, i))
            {
                const auto& second = block.insts[++i];
                const auto& sine = inst.op == YdspIrOp::sinF ? inst : second;
                const auto& cosine = inst.op == YdspIrOp::cosF ? inst : second;
                assign (sine, call ("ydsp_f32x4_sincos_u10", v (inst.a), "&" + v (cosine.result)));
            }
            else
                emitInstruction (inst);
        }

        if (ringBank)
        {
            // An initializer can start beyond the wrap point. Always run the first sample.
            resetLocation();
            statement ("if (--ringSpan > 0) goto Lspan");
            for (const auto& [id, length] : ringLengths)
                statement (v (id) + " = ydsp_wrap_i32 (" + v (id) + ", " + String (length) + ")");
        }

        switch (block.term)
        {
            case YdspIrTerm::fallthrough:
                break;

            case YdspIrTerm::branch:
                if (block.termTarget >= 0 && block.termTarget != next)
                    statement ("goto " + label (block.termTarget));

                break;

            case YdspIrTerm::branchIf:
                if (block.termTarget < 0 || block.termTarget2 < 0)
                    break;

                if (block.termTarget == next)
                {
                    if (block.termTarget2 != next)
                        statement ("if (! " + v (block.termCond) + ") goto " + label (block.termTarget2));

                    break;
                }

                statement ("if (" + v (block.termCond) + ") goto " + label (block.termTarget));

                if (block.termTarget2 != next)
                    statement ("goto " + label (block.termTarget2));

                break;
        }
    }

    //==============================================================================
    // Memory

    String streamPointer (bool isInput, int stream, YdspValueType accessType) const
    {
        const auto name = String (isInput ? "in" : "out") + String (stream);
        const auto& streams = isInput ? inputStreams : outputStreams;
        const auto declared = streams.find (stream);

        if (declared != streams.end() && declared->second == storageType (accessType))
            return name;

        return "((" + String (isInput ? "const " : "") + scalarType (accessType) + "*) " + name + ")";
    }

    // The element of a state array an instruction addresses, as a pointer.
    String arrayPointer (YdspValueType type, int base, int indexValue, bool isConst) const
    {
        return "((" + String (isConst ? "const " : "") + scalarType (type) + "*) (arrays + (" + String (fn.stateArrayByteOffset (type, base)) + ")) + " + index (indexValue) + ")";
    }

    String lanesLoad (int result, const String& pointer) const
    {
        return call (vectorType (result) + "_load", pointer);
    }

    String lanesStore (int value, const String& pointer) const
    {
        return call (vectorType (value) + "_store", pointer, v (value));
    }

    //==============================================================================
    // Instructions

    /** What most instructions are written from: the type of the result, whether it has lanes, and the operands. */
    struct Operands
    {
        YdspValueType resultType;
        bool lanes;
        String a, b, c;
    };

    void emitInstruction (const YdspIrInst& inst)
    {
        Operands operands { typeOf (inst.result), isVector (inst.result), v (inst.a), v (inst.b), v (inst.c) };
        if (const auto gain = gainLanes.find (inst.b); gain != gainLanes.end())
            operands.b = call ("ydsp_f32x4_splat_lane", v (gain->second.first), String (gain->second.second));

        const bool emitted = emitValue (inst, operands)
            || emitMemoryAccess (inst, operands)
            || emitFloatArithmetic (inst, operands)
            || emitIntArithmetic (inst, operands)
            || emitComparison (inst, operands)
            || emitConversion (inst, operands)
            || emitMathCall (inst, operands)
            || emitLaneMovement (inst, operands);

        if (! emitted)
            fail ("an instruction has no C form");
    }

    bool emitValue (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- constants ----
            case YdspIrOp::constF:
                assign (inst, floatLiteral (inst.fvalue, resultType));
                return true;

            case YdspIrOp::constI:
                assign (inst, intLiteral (inst.ivalue, resultType));
                return true;

            case YdspIrOp::constB:
                assign (inst, inst.bvalue ? "1" : "0");
                return true;

            // ---- runtime values ----
            case YdspIrOp::loadBlockSize:
                assign (inst, "numSamples");
                return true;

            case YdspIrOp::loadSampleRate:
                assign (inst, resultType == YdspValueType::float64Type ? "(double) sampleRate" : "sampleRate");
                return true;

            case YdspIrOp::loadSample:
                assign (inst, "ctx->samples[" + index (inst.b) + "].data[" + index (inst.a) + "]");
                return true;

            case YdspIrOp::loadSampleField:
                assign (inst, "ctx->samples[" + index (inst.a) + "]."
                                  + (inst.memIndex == offsetof (YdspKernelSample, frames) ? "frames"
                                     : inst.memIndex == offsetof (YdspKernelSample, channels) ? "channels" : "sourceRate"));
                return true;

            case YdspIrOp::loadContext:
                if (inst.memIndex == YdspContextField::voiceIndex)
                    assign (inst, "ctx->voiceIndex");
                else if (inst.memIndex == YdspContextField::sampleCount)
                    assign (inst, "ctx->sampleCount");
                else if (inst.memIndex < 0 || static_cast<size_t> (inst.memIndex) + elementSizeBytes (resultType) > sizeof (YdspKernelTransport))
                    fail ("unknown context field");
                else
                    assign (inst, call ("ydsp_load_" + String (suffix (resultType)), "(const uint8_t*) &ctx->transport + " + String (inst.memIndex)));
                return true;

            case YdspIrOp::loadEventFieldF:
            case YdspIrOp::loadEventFieldI:
            {
                const auto* field = eventFieldName (inst.memIndex);

                if (field == nullptr || ! fn.isEventHandler)
                {
                    fail ("an event field is read outside the payload of a handler");
                    return true;
                }

                assign (inst, call (inst.op == YdspIrOp::loadEventFieldF ? "ydsp_load_f32" : "ydsp_load_i32", "&ctx->" + String (field)));
                return true;
            }

            case YdspIrOp::storeEventFieldF:
            case YdspIrOp::storeEventFieldI:
            {
                const auto* field = eventFieldName (inst.memIndex);

                if (field == nullptr)
                {
                    fail ("an event field is written outside the payload of an event");
                    return true;
                }

                const auto isFloatField = inst.op == YdspIrOp::storeEventFieldF;

                statement (call (isFloatField ? "ydsp_store_f32" : "ydsp_store_i32",
                                 "&((YdspEventContext*) outputEvents)->" + String (field),
                                 as (inst.a, isFloatField ? YdspValueType::float32Type : YdspValueType::int32Type)));
                return true;
            }

            case YdspIrOp::fft:
            case YdspIrOp::ifft:
                statement ("ctx->transform (ctx->transforms, arrays, " + String (inst.memIndex) + ", " + (inst.op == YdspIrOp::ifft ? "1" : "0") + ")");
                return true;

            case YdspIrOp::traceInt:
                statement (call ("ydspTraceInt", "traceQueue", String (inst.memIndex), "(int64_t) " + a));
                return true;

            case YdspIrOp::traceFloat:
                statement (call ("ydspTraceFloat", "traceQueue", String (inst.memIndex), "(double) " + a));
                return true;

            case YdspIrOp::traceCommit:
                statement (call ("ydspTraceCommit", "traceQueue", String (inst.memIndex)));
                return true;

            case YdspIrOp::emitEvent:
                statement ("ydspCommitOutputEvent (outputEvents, " + intLiteral (inst.ivalue, YdspValueType::int64Type) + ", "
                           + as (inst.a, YdspValueType::int32Type) + ", " + String (inst.memIndex) + ")");
                return true;
            default:
                return false;
        }
    }

    bool emitMemoryAccess (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- params and meters ----
            case YdspIrOp::loadParam:
            case YdspIrOp::loadParamOut:
            case YdspIrOp::storeParam:
            case YdspIrOp::storeParamOut:
            {
                const bool isParam = inst.op == YdspIrOp::loadParam || inst.op == YdspIrOp::storeParam;
                const bool isLoad = inst.op == YdspIrOp::loadParam || inst.op == YdspIrOp::loadParamOut;
                const auto& offsets = isParam ? paramOffsets : paramOutOffsets;
                const auto slot = isLoad ? inst.a : inst.memIndex;

                if (slot < 0 || static_cast<size_t> (slot) >= offsets.size())
                {
                    fail (String (isParam ? "a parameter" : "a meter") + " is addressed outside those of the processor");
                    return true;
                }

                const auto address = String (isParam ? "params" : "paramOut") + " + " + String (offsets[static_cast<size_t> (slot)]);

                if (isLoad)
                    assign (inst, call ("ydsp_load_" + String (suffix (resultType)), address));
                else
                    statement (call ("ydsp_store_" + String (suffix (typeOf (inst.a))), address, a));

                return true;
            }

            // ---- state scalars ----
            case YdspIrOp::loadStateF:
            case YdspIrOp::loadStateI:
                assign (inst, call ("ydsp_load_" + String (suffix (resultType)), "state + (" + String (fn.stateScalarByteOffset (resultType, inst.a)) + ")"));
                return true;

            case YdspIrOp::storeStateF:
            case YdspIrOp::storeStateI:
                statement (call ("ydsp_store_" + String (suffix (typeOf (inst.a))), "state + (" + String (fn.stateScalarByteOffset (typeOf (inst.a), inst.memIndex)) + ")", a));
                return true;

            // ---- state arrays ----
            case YdspIrOp::loadStateArrayF:
            case YdspIrOp::loadStateArrayI:
            {
                const auto pointer = arrayPointer (resultType, inst.memIndex, inst.a, true);
                assign (inst, lanes ? lanesLoad (inst.result, pointer) : "*" + pointer);
                return true;
            }

            case YdspIrOp::storeStateArrayF:
            case YdspIrOp::storeStateArrayI:
            {
                const auto pointer = arrayPointer (typeOf (inst.b), inst.memIndex, inst.a, false);

                if (isVector (inst.b))
                    statement (lanesStore (inst.b, pointer));
                else
                    statement ("*" + pointer + " = " + b);

                return true;
            }

            // ---- streams ----
            case YdspIrOp::loadInputAddress:
            case YdspIrOp::loadOutputAddress:
                assign (inst, "(int64_t) (uintptr_t) " + String (inst.op == YdspIrOp::loadInputAddress ? "in" : "out") + String (inst.memIndex));
                return true;

            case YdspIrOp::loadInput:
            case YdspIrOp::loadOutput:
            {
                const auto pointer = "(" + streamPointer (inst.op == YdspIrOp::loadInput, inst.memIndex, resultType) + " + " + index (inst.a) + ")";
                assign (inst, lanes ? lanesLoad (inst.result, pointer) : "*" + pointer);
                return true;
            }

            case YdspIrOp::storeOutput:
            {
                const auto pointer = "(" + streamPointer (false, inst.memIndex, typeOf (inst.b)) + " + " + index (inst.a) + ")";

                if (isVector (inst.b))
                    statement (lanesStore (inst.b, pointer));
                else
                    statement ("*" + pointer + " = " + b);

                return true;
            }
            default:
                return false;
        }
    }

    bool emitFloatArithmetic (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- float arithmetic ----
            case YdspIrOp::addF:
            case YdspIrOp::subF:
            case YdspIrOp::mulF:
            case YdspIrOp::divF:
            {
                const char* const names[] = { "add", "sub", "mul", "div" };
                const char* const operators[] = { " + ", " - ", " * ", " / " };
                const auto which = inst.op == YdspIrOp::addF ? 0 : (inst.op == YdspIrOp::subF ? 1 : (inst.op == YdspIrOp::mulF ? 2 : 3));

                assign (inst, lanes ? call (f32x (inst.result) + "_" + names[which], a, b) : a + operators[which] + b);
                return true;
            }

            case YdspIrOp::minF:
            case YdspIrOp::maxF:
            {
                const String name = inst.op == YdspIrOp::minF ? "min" : "max";
                assign (inst, call (lanes ? f32x (inst.result) + "_" + name : "ydsp_" + name + "_" + suffix (resultType), a, b));
                return true;
            }

            case YdspIrOp::negF:
                assign (inst, lanes ? call (f32x (inst.result) + "_neg", a) : "-" + a);
                return true;

            case YdspIrOp::absF:
            case YdspIrOp::sqrtF:
            case YdspIrOp::floorF:
            case YdspIrOp::ceilF:
            case YdspIrOp::rintF:
            {
                const String name = inst.op == YdspIrOp::absF   ? "abs"
                                  : inst.op == YdspIrOp::sqrtF  ? "sqrt"
                                  : inst.op == YdspIrOp::floorF ? "floor"
                                  : inst.op == YdspIrOp::ceilF  ? "ceil"
                                                                : "rint";

                if (lanes)
                    assign (inst, call (f32x (inst.result) + "_" + name, a));
                else
                    assign (inst, call ((inst.op == YdspIrOp::absF ? "fabs" : name) + (is64Bit (inst.result) ? "" : "f"), a));

                return true;
            }

            // The clamped value goes second in both steps, as in the native backends: where a min or a max
            // returns its second operand for a NaN, the NaN is passed through.
            case YdspIrOp::clampF:
                if (lanes)
                    assign (inst, call (f32x (inst.result) + "_min", c, call (f32x (inst.result) + "_max", b, a)));
                else
                    assign (inst, call ("ydsp_min_" + String (suffix (resultType)), c, call ("ydsp_max_" + String (suffix (resultType)), b, a)));

                return true;

            case YdspIrOp::lerpF:
                if (lanes)
                {
                    const auto type = f32x (inst.result);
                    assign (inst, call (type + "_add", call (type + "_mul", call (type + "_sub", b, a), c), a));
                }
                else
                    assign (inst, "(" + b + " - " + a + ") * " + c + " + " + a);

                return true;

            case YdspIrOp::fmaF:
            case YdspIrOp::fmsubF:
            {
                const String name = String (inst.isContraction ? "contract_" : "") + (inst.op == YdspIrOp::fmaF ? "fma" : "fmsub");

                if (! lanes && resultType != YdspValueType::float32Type)
                {
                    fail ("a fused multiply-add is not float32");
                    return true;
                }

                assign (inst, call (lanes ? f32x (inst.result) + "_" + name : "ydsp_" + name + "_f32", a, b, c));
                return true;
            }
            default:
                return false;
        }
    }

    bool emitIntArithmetic (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- int arithmetic ----
            case YdspIrOp::addI:
            case YdspIrOp::subI:
            case YdspIrOp::mulI:
            {
                const String name = String (inst.op == YdspIrOp::addI ? "add" : (inst.op == YdspIrOp::subI ? "sub" : "mul"))
                                  + (inst.saturatingIntegerArithmetic ? "_sat" : "");

                assign (inst, call (lanes ? i32x (inst.result) + "_" + name : "ydsp_" + name + "_" + suffix (resultType), a, lanes ? b : as (inst.b, resultType)));
                return true;
            }

            case YdspIrOp::andI:
            case YdspIrOp::orI:
            case YdspIrOp::xorI:
            case YdspIrOp::andB:
            case YdspIrOp::orB:
            {
                const bool isAnd = inst.op == YdspIrOp::andI || inst.op == YdspIrOp::andB;
                const bool isOr = inst.op == YdspIrOp::orI || inst.op == YdspIrOp::orB;

                if (lanes)
                    assign (inst, call (i32x (inst.result) + (isAnd ? "_and" : (isOr ? "_or" : "_xor")), a, b));
                else
                    assign (inst, a + (isAnd ? " & " : (isOr ? " | " : " ^ ")) + b);

                return true;
            }

            case YdspIrOp::shlI:
            case YdspIrOp::shrI:
            {
                const String name = inst.op == YdspIrOp::shlI ? "shl" : "shr";

                if (! lanes)
                    assign (inst, call ("ydsp_" + name + "_" + suffix (resultType), a, as (inst.b, resultType)));
                else if (isVector (inst.b))
                    assign (inst, call (i32x (inst.result) + "_" + name + "_lanes", a, b));
                else
                    assign (inst, call (i32x (inst.result) + "_" + name, a, as (inst.b, YdspValueType::int32Type)));

                return true;
            }

            case YdspIrOp::negI:
            case YdspIrOp::absI:
            {
                const String name = inst.op == YdspIrOp::negI ? "neg" : "abs";
                assign (inst, call (lanes ? i32x (inst.result) + "_" + name : "ydsp_" + name + "_" + suffix (resultType), a));
                return true;
            }

            case YdspIrOp::divI:
            case YdspIrOp::modI:
                assign (inst, call (String (inst.op == YdspIrOp::divI ? "ydsp_div_" : "ydsp_mod_") + suffix (resultType), a, as (inst.b, resultType)));
                return true;

            case YdspIrOp::wrapI:
                assign (inst, call ("ydsp_wrap_" + String (suffix (resultType)), a, as (inst.b, resultType)));
                return true;

            case YdspIrOp::advanceWrapI:
                if (ringLengths.contains (inst.result))
                    statement ("++" + a);
                else
                    assign (inst, call ("ydsp_advance_wrap_" + String (suffix (resultType)), a, intLiteral (inst.ivalue, storageType (resultType))));
                return true;

            case YdspIrOp::minI:
            case YdspIrOp::maxI:
            {
                const String name = inst.op == YdspIrOp::minI ? "min" : "max";
                assign (inst, call (lanes ? i32x (inst.result) + "_" + name : "ydsp_" + name + "_" + suffix (resultType), a, lanes ? b : as (inst.b, resultType)));
                return true;
            }

            case YdspIrOp::clampI:
                if (lanes)
                    assign (inst, call (i32x (inst.result) + "_min", call (i32x (inst.result) + "_max", a, b), c));
                else
                    assign (inst, call ("ydsp_min_" + String (suffix (resultType)), call ("ydsp_max_" + String (suffix (resultType)), a, as (inst.b, resultType)), as (inst.c, resultType)));

                return true;

            case YdspIrOp::signI:
                assign (inst, call ("ydsp_sign_" + String (suffix (resultType)), a));
                return true;
            default:
                return false;
        }
    }

    bool emitComparison (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- comparisons ----
            case YdspIrOp::eqF:
            case YdspIrOp::neF:
            case YdspIrOp::ltF:
            case YdspIrOp::leF:
            case YdspIrOp::gtF:
            case YdspIrOp::geF:
            case YdspIrOp::eqI:
            case YdspIrOp::neI:
            case YdspIrOp::ltI:
            case YdspIrOp::leI:
            case YdspIrOp::gtI:
            case YdspIrOp::geI:
            {
                const bool isFloatCompare = inst.op == YdspIrOp::eqF || inst.op == YdspIrOp::neF || inst.op == YdspIrOp::ltF
                                         || inst.op == YdspIrOp::leF || inst.op == YdspIrOp::gtF || inst.op == YdspIrOp::geF;

                const bool isEqual = inst.op == YdspIrOp::eqF || inst.op == YdspIrOp::eqI;
                const bool isNotEqual = inst.op == YdspIrOp::neF || inst.op == YdspIrOp::neI;
                const bool isLess = inst.op == YdspIrOp::ltF || inst.op == YdspIrOp::ltI;
                const bool isLessEqual = inst.op == YdspIrOp::leF || inst.op == YdspIrOp::leI;
                const bool isGreater = inst.op == YdspIrOp::gtF || inst.op == YdspIrOp::gtI;

                if (lanes)
                {
                    const String name = isEqual ? "eq" : (isNotEqual ? "ne" : (isLess ? "lt" : (isLessEqual ? "le" : (isGreater ? "gt" : "ge"))));
                    assign (inst, call ((isFloatCompare ? f32x (inst.result) : i32x (inst.result)) + "_" + name, a, b));
                }
                else
                {
                    const String comparison = isEqual ? " == " : (isNotEqual ? " != " : (isLess ? " < " : (isLessEqual ? " <= " : (isGreater ? " > " : " >= "))));
                    assign (inst, "(int32_t) (" + a + comparison + as (inst.b, typeOf (inst.a)) + ")");
                }

                return true;
            }

            case YdspIrOp::ltUI:
                if (lanes)
                    assign (inst, call (i32x (inst.result) + "_ltu", a, b));
                else if (is64Bit (inst.a))
                    assign (inst, "(int32_t) ((uint64_t) " + a + " < (uint64_t) " + b + ")");
                else
                    assign (inst, "(int32_t) ((uint32_t) " + a + " < (uint32_t) " + b + ")");

                return true;

            // ---- logic ----
            case YdspIrOp::notB:
                assign (inst, lanes ? call (i32x (inst.result) + "_not", a) : a + " ^ 1");
                return true;
            default:
                return false;
        }
    }

    bool emitConversion (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- conversions ----
            case YdspIrOp::itof:
                assign (inst, lanes ? call (vectorConversion (inst, "_from_"), a) : "(" + String (scalarType (resultType)) + ") " + a);
                return true;

            case YdspIrOp::ftoi:
                if (lanes)
                    assign (inst, call (vectorConversion (inst, "_from_") + (inst.boundedFloatToInt ? "_bounded" : ""), a));
                else if (inst.boundedFloatToInt)
                    assign (inst, "(" + String (scalarType (resultType)) + ") " + a);
                else
                    assign (inst, call ("ydsp_" + String (suffix (typeOf (inst.a))) + "_to_" + suffix (resultType), a));

                return true;

            case YdspIrOp::extI:
                assign (inst, "(int64_t) " + a);
                return true;

            case YdspIrOp::truncI:
                assign (inst, "(int32_t) (uint32_t) (uint64_t) " + a);
                return true;

            case YdspIrOp::extF:
                assign (inst, "(double) " + a);
                return true;

            case YdspIrOp::truncF:
                assign (inst, "(float) " + a);
                return true;

            case YdspIrOp::bitcastFtoI:
                assign (inst, call (lanes ? vectorConversion (inst, "_cast_") : "ydsp_f32_bits", a));
                return true;

            case YdspIrOp::bitcastItoF:
                assign (inst, call (lanes ? vectorConversion (inst, "_cast_") : "ydsp_f32_from_bits", a));
                return true;

            // ---- moves ----
            case YdspIrOp::movF:
            case YdspIrOp::movI:
            case YdspIrOp::movB:
                assign (inst, lanes ? a : as (inst.a, resultType));
                return true;

            // ---- select ----
            case YdspIrOp::selectB:
                if (lanes)
                    assign (inst, call (vectorType (inst.result) + "_select", a, b, c));
                else
                    assign (inst, a + " ? " + as (inst.b, resultType) + " : " + as (inst.c, resultType));

                return true;

            case YdspIrOp::signF:
            {
                const auto sign = call ("ydsp_sign_" + String (suffix (typeOf (inst.a))), a);
                assign (inst, storageType (typeOf (inst.a)) == storageType (resultType) ? sign : "(" + String (scalarType (resultType)) + ") " + sign);
                return true;
            }
            default:
                return false;
        }
    }

    bool emitMathCall (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- C library and SLEEF ----
            case YdspIrOp::sinF:
            case YdspIrOp::cosF:
            case YdspIrOp::tanF:
            case YdspIrOp::asinF:
            case YdspIrOp::acosF:
            case YdspIrOp::atanF:
            case YdspIrOp::sinhF:
            case YdspIrOp::coshF:
            case YdspIrOp::tanhF:
            case YdspIrOp::asinhF:
            case YdspIrOp::acoshF:
            case YdspIrOp::atanhF:
            case YdspIrOp::expF:
            case YdspIrOp::logF:
            case YdspIrOp::log10F:
            case YdspIrOp::roundF:
            case YdspIrOp::powF:
            case YdspIrOp::atan2F:
            case YdspIrOp::fmodF:
            case YdspIrOp::copysignF:
            {
                const auto function = mathFunction (inst.op);
                String name;

                if (lanes)
                {
                    if (inst.op == YdspIrOp::powF && inst.vectorPowerBase != 0)
                    {
                        assign (inst, call (f32x (inst.result) + (inst.vectorPowerBase == 2 ? "_exp2_u10" : "_exp10_u10"), b));
                        return true;
                    }
                    if (! function.hasLanes)
                    {
                        fail (String (function.name) + "() has lanes");
                        return true;
                    }

                    name = f32x (inst.result) + "_" + function.name + (fn.fastMath && function.hasFastLanes ? "_u35" : "_u10");
                }
                else if (inst.op == YdspIrOp::fmodF && typeOf (inst.a) == YdspValueType::float32Type)
                {
                    assign (inst, call ("ydsp_fmod_f32", a, as (inst.b, typeOf (inst.a)), fn.fastMath ? "1" : "0"));
                    return true;
                }
                else if (inst.op == YdspIrOp::expF && fn.fastMath && typeOf (inst.a) == YdspValueType::float32Type)
                {
                    name = "ydsp_exp_fast_f32";
                }
                else if (! fn.fastMath && ! is64Bit (inst.a))
                {
                    // Strict math evaluates a float32 call in float64 and rounds it once, as the JIT does:
                    // the float32 functions of a C library are not all within half a unit in the last place
                    const auto wide = "(double) " + a;

                    assign (inst, "(float) " + (function.isBinary ? call (function.name, wide, "(double) " + as (inst.b, typeOf (inst.a)))
                                                                  : call (function.name, wide)));
                    return true;
                }
                else
                {
                    name = String (function.name) + (is64Bit (inst.a) ? "" : "f");
                }

                assign (inst, function.isBinary ? call (name, a, lanes ? b : as (inst.b, typeOf (inst.a))) : call (name, a));
                return true;
            }
            default:
                return false;
        }
    }

    bool emitLaneMovement (const YdspIrInst& inst, const Operands& operands)
    {
        const auto& [resultType, lanes, a, b, c] = operands;

        switch (inst.op)
        {
            // ---- lane movement ----
            case YdspIrOp::vsplat:
                if (const auto gain = gainLanes.find (inst.result); gain != gainLanes.end())
                {
                    const auto& [group, lane] = gain->second;
                    statement (v (group) + " = " + call ("ydsp_f32x4_insert", lane == 0 ? String ("ydsp_f32x4_zero()") : v (group),
                                                         String (lane), as (inst.a, YdspValueType::float32Type)));
                    return true;
                }
                assign (inst, call (vectorType (inst.result) + "_splat", as (inst.a, storageType (resultType))));
                return true;

            case YdspIrOp::vrampF:
                assign (inst, call (f32x (inst.result) + "_ramp", a));
                return true;

            case YdspIrOp::vreduceAddF:
                assign (inst, call (f32x (inst.a) + "_reduce_add", a));
                return true;

            case YdspIrOp::vinsertF:
            case YdspIrOp::vextractF:
                if (inst.memIndex < 0 || inst.memIndex >= fn.laneCountOf (inst.op == YdspIrOp::vextractF ? inst.a : inst.result))
                {
                    fail ("a lane is addressed outside the value");
                    return true;
                }

                if (inst.op == YdspIrOp::vextractF)
                    assign (inst, call (f32x (inst.a) + "_extract", a, String (inst.memIndex)));
                else
                    assign (inst, call (f32x (inst.result) + "_insert", inst.a >= 0 ? a : f32x (inst.result) + "_zero()", String (inst.memIndex), b));

                return true;

            case YdspIrOp::vslideF:
                assign (inst, call (f32x (inst.result) + "_slide", a, b));
                return true;
            default:
                return false;
        }
    }

    //==============================================================================

    const YdspIrFunction& fn;
    const YdspCCodegen::Options& options;
    YdspDiagnostics& diagnostics;

    const std::vector<YdspValueType> valueTypes;
    const std::vector<int> paramOffsets;
    const std::vector<int> paramOutOffsets;

    std::set<int> usedValues;
    std::set<int> guardedCasts;
    std::map<int, std::pair<int, int>> gainLanes;
    std::map<int, int> ringLengths;
    std::set<int> branchTargets;
    std::map<int, YdspValueType> inputStreams;
    std::map<int, YdspValueType> outputStreams;

    YdspContextUsage usage;
    bool usesExitLabel = false;

    String text;
    int outputLine = 1;
    int currentSourceIndex = -1;
    int currentSourceLine = 0;
    bool failed = false;
};

} // namespace

//==============================================================================

String YdspCCodegen::compile (const YdspIrFunction& fn, const Options& options, YdspDiagnostics& diagnostics)
{
    return YdspCCodegenImpl (fn, options, diagnostics).compile();
}

std::vector<std::pair<String, String>> YdspCCodegen::getSupportFiles()
{
    std::vector<std::pair<String, String>> files;

    for (const auto& file : bundled::yup_dsp_jit::files)
        if (std::string_view (file.path).starts_with ("backend/"))
            files.emplace_back (file.path, String::createStringFromData (file.data, static_cast<int> (file.size)).replace ("\r\n", "\n"));

    return files;
}

String YdspCCodegen::getSupportSource()
{
    String result;

    // The files follow one another under the license of the first
    bool isInLicense = false;

    for (const auto& file : getSupportFiles())
    {
        for (const auto& line : StringArray::fromLines (file.second))
        {
            const auto directive = line.trimStart();

            if (isInLicense)
                isInLicense = directive != "*/";
            else if (! directive.startsWith ("#pragma once"))
                result << line << "\n";
        }

        isInLicense = true;
    }

    return result;
}

} // namespace yup

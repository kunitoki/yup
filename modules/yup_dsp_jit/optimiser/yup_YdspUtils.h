/*
  ===============================================================================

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

#pragma once

namespace yup
{

//==============================================================================
inline bool isFloatComparison (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::eqF:
        case YdspIrOp::neF:
        case YdspIrOp::ltF:
        case YdspIrOp::leF:
        case YdspIrOp::gtF:
        case YdspIrOp::geF:
            return true;

        default:
            return false;
    }
}

inline bool isIntComparison (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::eqI:
        case YdspIrOp::neI:
        case YdspIrOp::ltI:
        case YdspIrOp::ltUI:
        case YdspIrOp::leI:
        case YdspIrOp::gtI:
        case YdspIrOp::geI:
            return true;

        default:
            return false;
    }
}

/** True for the transcendentals of the C library, which SLEEF has for four lanes as well. */
inline bool isTranscendental (YdspIrOp op) noexcept
{
    switch (op)
    {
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
        case YdspIrOp::powF:
        case YdspIrOp::atan2F:
        case YdspIrOp::fmodF:
            return true;

        default:
            return false;
    }
}

/** True for what a kernel calls the C library for. */
inline bool isLibraryCall (YdspIrOp op) noexcept
{
    return isTranscendental (op) || op == YdspIrOp::roundF || op == YdspIrOp::copysignF;
}

/** Integer and floating-point state arrays can share the same base offset. */
inline const YdspIrFunction::StateArray* findConstantStateArray (const YdspIrFunction& fn, int base, YdspValueType type) noexcept
{
    for (const auto& array : fn.stateArrays)
        if (array.compileTimeConstant && array.base == base && array.type == type)
            return &array;

    return nullptr;
}

/** Operations expected to fold after unrolling if all operands become constant. */
inline bool isFoldableAfterUnrolling (const YdspIrFunction& fn, const YdspIrInst& inst) noexcept
{
    if (inst.result < 0 || static_cast<size_t> (inst.result) >= fn.valueTypes.size())
        return false;

    switch (inst.op)
    {
        case YdspIrOp::loadStateArrayF:
        case YdspIrOp::loadStateArrayI:
            return findConstantStateArray (fn, inst.memIndex, fn.valueTypes[static_cast<size_t> (inst.result)]) != nullptr;

        case YdspIrOp::addF:
        case YdspIrOp::subF:
        case YdspIrOp::mulF:
        case YdspIrOp::divF:
        case YdspIrOp::negF:
        case YdspIrOp::absF:
        case YdspIrOp::minF:
        case YdspIrOp::maxF:
        case YdspIrOp::sqrtF:
        case YdspIrOp::floorF:
        case YdspIrOp::ceilF:
        case YdspIrOp::rintF:
        case YdspIrOp::itof:
        case YdspIrOp::extI:
        case YdspIrOp::addI:
        case YdspIrOp::subI:
        case YdspIrOp::mulI:
        case YdspIrOp::movF:
        case YdspIrOp::movI:
            return true;

        default:
            return isLibraryCall (inst.op);
    }
}

/** Transforms read and write entire state arrays rather than individual elements. */
inline bool isFourierTransform (YdspIrOp op) noexcept
{
    return op == YdspIrOp::fft || op == YdspIrOp::ifft;
}

/** True for instructions that can call outside the kernel. */
inline bool mayCallFunction (YdspIrOp op) noexcept
{
    return isLibraryCall (op) || op == YdspIrOp::emitEvent
        || isFourierTransform (op)
        || op == YdspIrOp::traceInt || op == YdspIrOp::traceFloat || op == YdspIrOp::traceCommit;
}

/** True for the transcendentals fast math lowers to IR, which then run inline at any width. */
inline bool isInlineFastMathTranscendental (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::sinF:
        case YdspIrOp::cosF:
        case YdspIrOp::tanF:
        case YdspIrOp::atanF:
        case YdspIrOp::tanhF:
        case YdspIrOp::expF:
        case YdspIrOp::logF:
        case YdspIrOp::log10F:
        case YdspIrOp::powF:
        case YdspIrOp::atan2F:
            return true;

        default:
            return false;
    }
}

//==============================================================================
/** Returns true when an operand of an instruction names a value, and not a slot. */
inline bool isValueIdOperand (YdspIrOp op, int operand)
{
    if (op == YdspIrOp::phi)
        return false;

    return ! ydspFirstOperandIsSlot (op) || operand != 0;
}

//==============================================================================
/** Calls visitor (blockIndex, instIndex, operand, value) for every use of a value: the
    operands of the instructions, the incoming values of the phis (the operand is their
    index) and the conditions of the branches (instIndex and operand are -1). */
template <typename F>
void forEachValueUse (const YdspIrFunction& fn, F&& visitor)
{
    const auto fieldOf = [] (const YdspIrInst& inst, int operand) noexcept -> int
    {
        return operand == 0 ? inst.a : (operand == 1 ? inst.b : inst.c);
    };

    for (int blockIndex = 0; blockIndex < static_cast<int> (fn.blocks.size()); ++blockIndex)
    {
        const auto& block = fn.blocks[static_cast<size_t> (blockIndex)];

        for (int instIndex = 0; instIndex < static_cast<int> (block.insts.size()); ++instIndex)
        {
            const auto& inst = block.insts[static_cast<size_t> (instIndex)];

            if (inst.op == YdspIrOp::phi)
            {
                for (int operand = 0; operand < static_cast<int> (inst.phiIncoming.size()); ++operand)
                {
                    const int value = inst.phiIncoming[static_cast<size_t> (operand)].second;

                    if (value >= 0)
                        visitor (blockIndex, instIndex, operand, value);
                }

                continue;
            }

            for (int operand = 0; operand < 3; ++operand)
            {
                if (! isValueIdOperand (inst.op, operand))
                    continue;

                const int value = fieldOf (inst, operand);

                if (value >= 0)
                    visitor (blockIndex, instIndex, operand, value);
            }
        }

        if (block.term == YdspIrTerm::branchIf && block.termCond >= 0)
            visitor (blockIndex, -1, -1, block.termCond);
    }
}

//==============================================================================
/** The parts of a kernel context the instructions of a kernel read or write: what a backend
    loads, or declares, ahead of the code of the kernel. */
struct YdspContextUsage
{
    bool inputs = false; // read through the channel array: a stream address is no use of it
    bool outputs = false;
    bool params = false;
    bool paramOut = false;
    bool state = false;
    bool stateArrays = false;
    bool blockSize = false;
    bool sampleRate = false;
    bool outputEvents = false;
    bool traceQueue = false;

    /** Adds what an instruction uses. */
    void add (YdspIrOp op) noexcept
    {
        switch (op)
        {
            case YdspIrOp::loadInput:
                inputs = true;
                break;

            case YdspIrOp::loadOutput:
            case YdspIrOp::storeOutput:
                outputs = true;
                break;

            case YdspIrOp::loadParam:
            case YdspIrOp::storeParam:
                params = true;
                break;

            case YdspIrOp::loadParamOut:
            case YdspIrOp::storeParamOut:
                paramOut = true;
                break;

            case YdspIrOp::loadStateF:
            case YdspIrOp::loadStateI:
            case YdspIrOp::storeStateF:
            case YdspIrOp::storeStateI:
                state = true;
                break;

            case YdspIrOp::loadStateArrayF:
            case YdspIrOp::loadStateArrayI:
            case YdspIrOp::storeStateArrayF:
            case YdspIrOp::storeStateArrayI:
            case YdspIrOp::fft:
            case YdspIrOp::ifft:
                stateArrays = true;
                break;

            case YdspIrOp::loadBlockSize:
                blockSize = true;
                break;

            case YdspIrOp::loadSampleRate:
                sampleRate = true;
                break;

            case YdspIrOp::storeEventFieldF:
            case YdspIrOp::storeEventFieldI:
            case YdspIrOp::emitEvent:
                outputEvents = true;
                break;

            case YdspIrOp::traceInt:
            case YdspIrOp::traceFloat:
            case YdspIrOp::traceCommit:
                traceQueue = true;
                break;

            default:
                break;
        }
    }
};

//==============================================================================
namespace detail
{

/** How many times each value of a function is defined and used. */
struct YdspValueUseCounts
{
    std::vector<int> definitions;
    std::vector<int> uses;

    explicit YdspValueUseCounts (const YdspIrFunction& fn)
        : definitions (fn.valueTypes.size(), 0)
        , uses (fn.valueTypes.size(), 0)
    {
        for (const auto& block : fn.blocks)
        {
            for (const auto& inst : block.insts)
            {
                if (inst.result >= 0 && static_cast<size_t> (inst.result) < definitions.size())
                    ++definitions[static_cast<size_t> (inst.result)];
            }
        }

        forEachValueUse (fn, [this] (int, int, int, int value)
        {
            if (value >= 0 && static_cast<size_t> (value) < uses.size())
                ++uses[static_cast<size_t> (value)];
        });
    }

    bool definedOnce (int value) const
    {
        return value >= 0
            && static_cast<size_t> (value) < definitions.size()
            && definitions[static_cast<size_t> (value)] == 1;
    }

    int useCount (int value) const
    {
        return value >= 0 && static_cast<size_t> (value) < uses.size()
                 ? uses[static_cast<size_t> (value)]
                 : 0;
    }
};

} // namespace detail

using YdspValueUseCounts = detail::YdspValueUseCounts;

} // namespace yup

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

#pragma once

namespace yup
{

//==============================================================================
/** Scalar fields in the shared, pointer-independent kernel and event context tail. */
namespace YdspContextField
{
constexpr int voiceIndex = sizeof (YdspKernelTransport);
constexpr int sampleCount = voiceIndex + sizeof (int32);
constexpr int samples = sampleCount + sizeof (int32);
}

/** The instruction set of the YDSP typed IR.

    The IR is a non-SSA, block-structured intermediate representation with
    mutable virtual registers (value ids). Instructions write their result to
    `result` (a value id) or have side effects (stores, terminators).
*/
enum class YdspIrOp
{
    // Constants
    constF,
    constI,
    constB,

    // Runtime values
    loadBlockSize,   // i32
    loadSampleRate,  // float
    loadContext,     // typed field at memIndex relative to the shared context tail
    // Payload fields of the dispatching event, addressed by their byte offset
    // in `memIndex` (valid only inside an event handler).
    loadEventFieldF, // float
    loadEventFieldI, // i32

    // Output events. The two stores stage one payload field of the pending emit
    // record, addressed by the same YdspEventContext-relative byte offset the
    // loads use (see ydspEventShapes); emitEvent then commits that record to the
    // output-event queue.
    storeEventFieldF, // float: stages a at byte offset memIndex
    storeEventFieldI, // i32: stages a at byte offset memIndex
    traceInt,        // stages int64 a at slot memIndex
    traceFloat,      // stages float64 a at slot memIndex
    traceCommit,     // commits trace site memIndex
    emitEvent,        // commits: shape = ivalue, sampleOffset = a, endpoint = memIndex

    // Parameters (input parameter endpoints) and meters (output parameter endpoints).
    // Loads carry the slot index in `a`, stores in `memIndex`.
    loadParam,     // float params[a]
    storeParam,    // float params[memIndex] = a          (block-mode automation)
    loadParamOut,  // float paramOut[a]
    storeParamOut, // float paramOut[memIndex] = a

    // State (history) memory
    loadStateF,       // float stateScalars[a]
    storeStateF,      // float stateScalars[memIndex] = a
    loadStateI,       // int stateInts[a]
    storeStateI,      // int stateInts[memIndex] = a
    loadStateArrayF,  // float stateFloatArrays[memIndex][a]
    storeStateArrayF, // float stateFloatArrays[memIndex][a] = b
    loadStateArrayI,  // int stateIntArrays[memIndex][a]
    storeStateArrayI, // int stateIntArrays[memIndex][a] = b

    // Audio streams
    loadInput,   // float inputs[memIndex][a]
    loadOutput,  // float outputs[memIndex][a]   (reading an output stream)
    storeOutput, // float outputs[memIndex][a] = b

    // The address of a stream's first element, as an int64. Only the
    // vectorizer emits these, to test at run time whether the host handed a
    // widened loop buffers that overlap.
    loadInputAddress,  // int64 (address of inputs[memIndex])
    loadOutputAddress, // int64 (address of outputs[memIndex])

    // Float arithmetic
    addF,
    subF,
    mulF,
    divF,
    negF,

    // Int arithmetic
    addI,
    subI,
    mulI,
    divI, // zero divisor -> 0; INT_MIN / -1 -> INT_MAX, at the result width
    modI, // zero divisor or INT_MIN % -1 -> 0
    negI, // INT_MIN -> INT_MAX

    // Ring-buffer wrap: `(a >= b) ? 0 : a`. For the `@` delay primitive, whose
    // write pointer is always within [0, b - 1] before the increment, this is
    // exactly `a % b` - but it lowers to a compare plus a conditional move
    // instead of an integer division (a helper *call* on x86-64).
    wrapI,
    advanceWrapI, // increment a and wrap to zero at immediate bound

    minI,
    maxI,
    absI, // INT_MIN -> INT_MAX
    clampI, // clamp(a, b, c) = min(max(a, b), c)
    signI,  // -1 / 0 / 1

    // Int bitwise
    andI, // a & b
    orI,  // a | b
    xorI, // a ^ b
    shlI, // a << b
    shrI, // a >> b (arithmetic)

    // Comparisons
    eqF,
    neF,
    ltF,
    leF,
    gtF,
    geF,
    eqI,
    neI,
    ltI,
    leI,
    gtI,
    geI,

    // Logic
    andB,
    orB,
    notB,

    // Conversions
    itof,   // int32/int64 -> float32/float64 (width from the value types)
    ftoi,   // float32/float64 -> int32/int64 (width from the value types)
    extI,   // int32 -> int64 (sign-extend)
    truncI, // int64 -> int32 (truncate low bits)
    extF,   // float32 -> float64
    truncF, // float64 -> float32

    // Float intrinsics (unary)
    absF,
    sqrtF,
    floorF,
    ceilF,
    rintF,
    sinF,
    cosF,
    tanF,
    asinF,
    acosF,
    atanF,
    sinhF,
    coshF,
    tanhF,
    expF,
    logF,
    log10F,
    signF,

    // Float intrinsics (binary / ternary)
    powF,
    minF,
    maxF,
    fmodF,
    atan2F,
    clampF,
    lerpF,
    selectB, // a = cond (bool), b, c

    // Float32 only, rounded once. Scalar ones expand into float64 arithmetic
    // on targets without FMA.
    //
    // @see YdspOptimizer::lowerFusedMultiplyAdd, YdspOptimizer::contractMultiplyAdd
    fmaF, // a * b + c
    fmsubF, // c - a * b

    // Additional float intrinsics
    asinhF,
    acoshF,
    atanhF,
    roundF,
    copysignF,

    // Moves (for mutable locals)
    movF,
    movI,
    movB,

    // SSA join node (populated during SSA optimization passes and lowered out
    // by destructSsa before vectorization / unrolling / backend codegen).
    phi,

    // Lane movement (the only opcodes whose operand and result lane counts
    // differ - every other opcode is reused as-is at `lanes > 1`, so `addF` on
    // a 4-lane value *is* a packed add).
    vsplat,      // every lane of the result = the scalar a
    vrampF,      // lane k of the result = the scalar a + k (a widened `float (i)`)
    vreduceAddF, // scalar result = sum of a's lanes (reassociates - see the vectorizer)
    vinsertF,    // vector result = vector a (or zero if < 0) with lane memIndex set to scalar b
    vextractF,   // scalar result = lane memIndex of vector a
    vslideF,     // vector result = the last lane of vector a, then all lanes of vector b but its last
    vdeinterleaveF, // lane k = lane 2*k + memIndex (0 or 1) of a concatenated with b
    vinterleaveF, // low (memIndex = 0) or high (1) half of a0,b0,a1,b1,...
    bitcastFtoI, // bitwise float32 -> int32 reinterpretation (scalar or packed)
    bitcastItoF, // bitwise int32 -> float32 reinterpretation (scalar or packed)
    ltUI,       // unsigned integer comparison; bounds checks reject negative indices
    loadSample,      // float32 at checked planar index a of sample b
    loadSampleField, // metadata of checked slot a, field offset memIndex
    fft,             // real forward transform, memIndex selects the prepared plan
    ifft,            // normalized real inverse transform
};

//==============================================================================
/** Infers the storage type of a value id from its producing opcode.

    Used as a defensive fallback when the optimizer did not persist explicit
    value types; the optimizer normally fills YdspIrFunction::valueTypes, which
    is authoritative. bool values are stored as i32.
*/
inline YdspValueType inferTypeFromOp (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::constF:
        case YdspIrOp::loadSampleRate:
        case YdspIrOp::loadSample:
        case YdspIrOp::loadEventFieldF:
        case YdspIrOp::loadParam:
        case YdspIrOp::loadParamOut:
        case YdspIrOp::loadStateF:
        case YdspIrOp::loadStateArrayF:
        case YdspIrOp::loadInput:
        case YdspIrOp::loadOutput:
        case YdspIrOp::addF:
        case YdspIrOp::subF:
        case YdspIrOp::mulF:
        case YdspIrOp::divF:
        case YdspIrOp::negF:
        case YdspIrOp::itof:
        case YdspIrOp::absF:
        case YdspIrOp::sqrtF:
        case YdspIrOp::floorF:
        case YdspIrOp::ceilF:
        case YdspIrOp::rintF:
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
        case YdspIrOp::roundF:
        case YdspIrOp::expF:
        case YdspIrOp::logF:
        case YdspIrOp::log10F:
        case YdspIrOp::signF:
        case YdspIrOp::powF:
        case YdspIrOp::minF:
        case YdspIrOp::maxF:
        case YdspIrOp::fmodF:
        case YdspIrOp::atan2F:
        case YdspIrOp::copysignF:
        case YdspIrOp::clampF:
        case YdspIrOp::lerpF:
        case YdspIrOp::fmaF:
        case YdspIrOp::fmsubF:
        case YdspIrOp::movF:
        case YdspIrOp::extF:
        case YdspIrOp::truncF:
        case YdspIrOp::vsplat:
        case YdspIrOp::vrampF:
        case YdspIrOp::vreduceAddF:
        case YdspIrOp::vinsertF:
        case YdspIrOp::vextractF:
        case YdspIrOp::vslideF:
        case YdspIrOp::vdeinterleaveF:
        case YdspIrOp::vinterleaveF:
        case YdspIrOp::bitcastItoF:
            return YdspValueType::float32Type;

        case YdspIrOp::constI:
        case YdspIrOp::loadBlockSize:
        case YdspIrOp::loadEventFieldI:
        case YdspIrOp::loadStateI:
        case YdspIrOp::loadStateArrayI:
        case YdspIrOp::addI:
        case YdspIrOp::subI:
        case YdspIrOp::mulI:
        case YdspIrOp::divI:
        case YdspIrOp::modI:
        case YdspIrOp::wrapI:
        case YdspIrOp::advanceWrapI:
        case YdspIrOp::negI:
        case YdspIrOp::minI:
        case YdspIrOp::maxI:
        case YdspIrOp::absI:
        case YdspIrOp::clampI:
        case YdspIrOp::signI:
        case YdspIrOp::andI:
        case YdspIrOp::orI:
        case YdspIrOp::xorI:
        case YdspIrOp::shlI:
        case YdspIrOp::shrI:
        case YdspIrOp::ftoi:
        case YdspIrOp::bitcastFtoI:
        case YdspIrOp::extI:
        case YdspIrOp::truncI:
        case YdspIrOp::movI:
            return YdspValueType::int32Type;

        default:
            return YdspValueType::boolType;
    }
}

//==============================================================================
/** Returns the move opcode that carries a value of the given type. */
inline YdspIrOp moveOpcodeFor (YdspValueType type) noexcept
{
    switch (type)
    {
        case YdspValueType::float32Type:
        case YdspValueType::float64Type:
            return YdspIrOp::movF;
        case YdspValueType::boolType:
            return YdspIrOp::movB;
        case YdspValueType::int32Type:
        case YdspValueType::int64Type:
            return YdspIrOp::movI;
    }

    return YdspIrOp::movF;
}

/** True when the opcode's first operand field (`a`) holds a slot index rather
    than a value id. Only the four parameter/state-scalar loads do. */
inline bool ydspFirstOperandIsSlot (YdspIrOp op) noexcept
{
    return op == YdspIrOp::loadParam || op == YdspIrOp::loadParamOut
        || op == YdspIrOp::loadStateF || op == YdspIrOp::loadStateI;
}

/** True when the opcode is one of the three register moves (movF/movI/movB). */
inline bool isMoveOpcode (YdspIrOp op) noexcept
{
    return op == YdspIrOp::movF || op == YdspIrOp::movI || op == YdspIrOp::movB;
}

//==============================================================================
/** A single IR instruction (compact node; field meaning depends on op). */
struct YdspIrInst
{
    YdspIrOp op = YdspIrOp::constF;

    int result = -1; // value id written, or -1

    int a = -1; // operand value ids
    int b = -1;
    int c = -1;

    int memIndex = -1; // param/state-slot/stream index, or array region base

    double fvalue = 0.0; // constF payload
    int64_t ivalue = 0;  // constI payload
    bool bvalue = false; // constB payload
    bool boundedFloatToInt = false; // ftoi operand is finite and representable
    bool saturatingIntegerArithmetic = false; // source add/sub/mul; internal address arithmetic wraps
    bool overflowFreeIntegerArithmetic = false; // source add/sub/mul proven to stay in range, so left to wrap
    bool keepsSeparateRounding = false; // add/sub never fused with its multiply: another copy of the code has to give the same bits
    bool isContraction = false; // compiler-formed FMA, not an explicit fma()
    bool keepsOrder = false; // never reassociated, not even under fast math: another copy of the code has to give the same bits
    uint8 vectorPowerBase = 0; // powF with a proven splat of 2 or 10
    int distributedStage = -1; // stage of a distributed sample loop, on the stage's own loop

    // Incoming (predecessor block, value id) pairs for YdspIrOp::phi.
    std::vector<std::pair<int, int>> phiIncoming;

    // The statement the instruction was lowered from: an index into
    // YdspIrFunction::sourceIds and a 1-based line, or none. No pass reads
    // them; a backend maps what it generates back to the patch with them.
    int sourceIndex = -1;
    int sourceLine = 0;
};

//==============================================================================
/** A basic block: straight-line instructions plus a terminator. */
enum class YdspIrTerm
{
    fallthrough, // continue to the next block
    branch,      // jump to target
    branchIf     // jump to target if cond, else target2
};

struct YdspIrBlock
{
    std::vector<YdspIrInst> insts;

    YdspIrTerm term = YdspIrTerm::fallthrough;
    int termCond = -1;
    int termTarget = -1;
    int termTarget2 = -1;
    bool preservesConditionalEvaluation = false;
};

//==============================================================================
/** A structured bounded loop. */
struct YdspIrLoop
{
    int id = -1;
    int headerBlock = -1; // induction compare + branchIf(body, exit)
    int exitBlock = -1;   // first block after the loop
    int induction = -1;   // value id of the induction variable (i32)
    YdspLoopBound bound;

    // Set when the loop has been fully unrolled into its preheader. The entry
    // stays so the report can still answer "how many iterations could this run",
    // but the header and body blocks are empty and fall through, so there is no
    // longer a region for a backend to recover around them.
    bool unrolled = false;
    int settledFallback = -1; // entry to the moving path of a fixed-control specialization
};

//==============================================================================
/** A compiled kernel function: typed IR plus resource layout. */
struct YdspIrFunction
{
    String name;

    bool isSampleMode = true;
    bool directFloatState = false;
    bool isInit = false; // one-shot init kernel (no sample/block loop)
    bool hasGuardedControlFlow = false; // preserve conditional evaluation and memory guards
    bool readsOverwrittenInputs = false; // a sample reads an input after writing the output of the same index

    // Event-handler functions (lowered `event <input> (<param>: <shape>) { ... }`).
    bool isEventHandler = false;
    YdspEventShape eventShape = YdspEventShape::noteOn; // the dispatching shape
    String eventInputName;                              // the `input event` channel the handler binds to
    String ownerProcessorName;                          // the processor whose kernel shares the state layout

    int numParams = 0;    // input parameter endpoints
    int numParamsOut = 0; // output parameter endpoints
    int numInputs = 0;    // input streams
    int numOutputs = 0;   // output streams

    int float32Scalars = 0;       // f32 state scalars + hidden prev/delay slots
    int float64Scalars = 0;       // f64 state scalars
    int int32Scalars = 0;         // i32 state scalars + hidden ring write pointers
    int int64Scalars = 0;         // i64 state scalars
    int float32ArrayElements = 0; // total f32 elements across arrays + hidden rings
    int float64ArrayElements = 0; // total f64 elements across arrays
    int int32ArrayElements = 0;   // total i32 elements across arrays
    int int64ArrayElements = 0;   // total i64 elements across arrays

    /** One declared `state T name[N]` array: its storage type, the index of
        its first element in that type's array region (the `memIndex` of every
        access to it) and its length.

        `readOnlyInProcess` is true when no instruction in the process kernel
        or any event handler of the processor writes to the array.

        `compileTimeConstant` is true when the array is written only by its
        declaration's literal `{ ... }` initializer list (with omitted trailing
        elements zeroed) and by nothing in `process`, functions, or event
        handlers. `constFloatValues` (for float32/float64 arrays) or
        `constIntValues` (for int32/int64 arrays) holds every element value so
        loads at constant indices fold directly to constants. */
    struct StateArray
    {
        YdspValueType type = YdspValueType::float32Type;
        int base = 0;
        int length = 0;
        std::vector<double> constFloatValues;
        std::vector<int64_t> constIntValues;
        bool readOnlyInProcess = false;
        bool compileTimeConstant = false;
        bool privateToProcess = false;
        bool startsCleared = false;
    };

    // The plain (non-struct) state arrays the processor declares.
    std::vector<StateArray> stateArrays;
    std::vector<YdspTransform> transforms;
    std::vector<YdspPersistentState> persistentState;

    // Byte offset within a voice's scalar segment of the processor's
    // `[[ role: voiceActivity ]]` flag, or -1 when it declares none. The
    // runtime reads it to skip a released voice whose flag is 0.
    int activityByteOffset = -1;

    // Per-endpoint element types (drive codegen addressing and the host runtime).
    std::vector<YdspValueType> inputTypes;    // input streams, in order
    std::vector<YdspValueType> outputTypes;   // output streams, in order
    std::vector<YdspValueType> paramTypes;    // input parameter endpoints, in order
    std::vector<YdspValueType> paramOutTypes; // output parameter endpoints, in order

    // The value type of every value id (indexed by value id). Populated by the
    // optimizer; the codegen dispatches on operand/result width.
    std::vector<YdspValueType> valueTypes;

    // The lane count of every value id, parallel to valueTypes. Left empty
    // unless the vectorizer ran, and 1 for every value it did not widen, so
    // laneCountOf() answers 1 for an untouched function.
    std::vector<int> valueLanes;

    // Set by the vectorizer when it widened at least one loop.
    bool vectorized = false;
    int vectorWidth = 1;

    // Populated by the vectorizer whenever it runs: one entry per original
    // loop (see YdspVectorizationResult), recording whether it was widened or
    // the exact reason it stayed scalar. Empty when the vectorizer did not run.
    std::vector<YdspVectorizationResult> vectorizationResults;

    // Set when a fast-math sum was split. Unlike the loop flags this is
    // per-function rather than per-loop: the chain it rewrites lives in a block,
    // and after unrolling that block no longer belongs to any loop.
    bool reductionSplit = false;

    // Compile-mode flags mirrored onto the function by the optimizer, so the
    // codegen picks a lowering without receiving the options object:
    //  - fastMath selects the SLEEF `u35` tier for widened transcendentals
    //    (native targets; scalar float32 values always stay on libm).
    //  - vectorMathEnabled admits the SLEEF-backed transcendental op set to the
    //    vectorizer, so a widened sin()/exp()/... can be lowered to 4-lane
    //    SLEEF calls instead of refusing the loop. Wasm leaves both false: its
    //    backend keeps strict libm-only numerics.
    bool fastMath = false;
    bool vectorMathEnabled = false;

    // Whether the target has a packed fused multiply-add, mirrored so the
    // vectorizer only widens a spelled fma()/fmsub() when the codegen can emit
    // it (x86 vector FMA has no safe scalar fallback on an SSE2 target).
    bool packedFmaAvailable = false;

    // Whether the target lowers `vrampF`, so the vectorizer may widen a loop
    // that converts its induction variable to float.
    bool vectorRampAvailable = false;

    std::vector<YdspIrBlock> blocks;
    std::vector<YdspIrLoop> loops;

    // The sources YdspIrInst::sourceIndex addresses: file paths, or the names
    // of sources that are not files.
    std::vector<String> sourceIds;

    /** True when consecutive strict four-lane calls can share their range reduction. */
    bool isStrictSinCosPair (const YdspIrBlock& block, size_t i) const noexcept
    {
        return i < block.insts.size() && i + 1 < block.insts.size() && canPairSinCos (block.insts[i], block.insts[i + 1]);
    }

    /** The caller must ensure the angle is unchanged between the two calls. */
    bool canPairSinCos (const YdspIrInst& a, const YdspIrInst& b) const noexcept
    {
        if (fastMath || ! vectorMathEnabled || vectorWidth != 4)
            return false;
        return ((a.op == YdspIrOp::sinF && b.op == YdspIrOp::cosF)
                || (a.op == YdspIrOp::cosF && b.op == YdspIrOp::sinF))
            && a.a == b.a && a.result != a.a && a.result != b.result && laneCountOf (a.a) == 4
            && laneCountOf (a.result) == 4 && laneCountOf (b.result) == 4
            && valueTypes[a.result] == YdspValueType::float32Type && valueTypes[b.result] == YdspValueType::float32Type;
    }

    /** Returns the lane count of a value id (1 unless the vectorizer widened it). */
    int laneCountOf (int value) const noexcept
    {
        if (value < 0 || static_cast<size_t> (value) >= valueLanes.size())
            return 1;

        return valueLanes[static_cast<size_t> (value)];
    }

    /** Returns the total number of instructions across all blocks. */
    int getInstructionCount() const noexcept;

    /** True when the function has an array segment at all. */
    bool hasStateArrays() const noexcept
    {
        return float32ArrayElements > 0 || float64ArrayElements > 0 || int32ArrayElements > 0 || int64ArrayElements > 0;
    }

    /** Returns the state memory size in bytes for the given function.

        Covers the scalar segment (every scalar slot) plus the array segment
        (every array element: delay lines, rings). This layout is shared by
        every codegen backend and by the host runtime, which allocates state
        from it. With an array segment the size is a multiple of
        ydspStateAlignmentBytes, so consecutive voices keep the alignment. */
    size_t stateSize() const noexcept
    {
        if (! hasStateArrays())
            return stateScalarSize();

        return stateScalarSize() + static_cast<size_t> (ydspAlignStateBytes (int64ArrayRegionOffset() + int64ArrayElements * 8));
    }

    /** Returns the scalar segment's size in bytes (stateArrays = state + this).

        Padded up to ydspStateAlignmentBytes when an array segment follows it. */
    size_t stateScalarSize() const noexcept
    {
        const auto bytes = static_cast<size_t> (float32Scalars * 4 + int32Scalars * 4
                                                + float64Scalars * 8 + int64Scalars * 8);

        return hasStateArrays() ? ydspAlignStateBytes (bytes) : bytes;
    }

    //==============================================================================
    // State-layout math. State is segmented as [scalars][arrays]: the scalar
    // segment (head of the state allocation) holds every scalar slot, the
    // array segment (after all scalars) holds every array, and the runtime
    // hands both base pointers through the ABI. Scalar offsets therefore stay
    // small regardless of total state size, so array state (delay lines,
    // reverb rings) can grow without pushing scalar slots out of the
    // immediate addressing range. Region order within each segment is
    // [f32][i32][f64][i64]; every codegen backend derives its addressing from
    // the helpers below, so the layout lives in one place. Each array region
    // starts on a ydspStateAlignmentBytes boundary.

    /** Byte offset where the int32 scalar region begins within the scalar segment. */
    int int32ScalarRegionOffset() const noexcept { return float32Scalars * 4; }

    /** Byte offset where the float64 scalar region begins within the scalar segment. */
    int float64ScalarRegionOffset() const noexcept { return int32ScalarRegionOffset() + int32Scalars * 4; }

    /** Byte offset where the int64 scalar region begins within the scalar segment. */
    int int64ScalarRegionOffset() const noexcept { return float64ScalarRegionOffset() + float64Scalars * 8; }

    /** Byte offset where the int32 array region begins within the array segment. */
    int int32ArrayRegionOffset() const noexcept { return ydspAlignStateBytes (float32ArrayElements * 4); }

    /** Byte offset where the float64 array region begins within the array segment. */
    int float64ArrayRegionOffset() const noexcept { return ydspAlignStateBytes (int32ArrayRegionOffset() + int32ArrayElements * 4); }

    /** Byte offset where the int64 array region begins within the array segment. */
    int int64ArrayRegionOffset() const noexcept { return ydspAlignStateBytes (float64ArrayRegionOffset() + float64ArrayElements * 8); }

    /** Returns the byte offset of the scalar state slot of the given type
        within the scalar segment. */
    int stateScalarByteOffset (YdspValueType type, int slot) const noexcept
    {
        switch (type)
        {
            case YdspValueType::float32Type: return slot * 4;
            case YdspValueType::float64Type: return float64ScalarRegionOffset() + slot * 8;
            case YdspValueType::int32Type:   return int32ScalarRegionOffset() + slot * 4;
            case YdspValueType::int64Type:   return int64ScalarRegionOffset() + slot * 8;
            default:                          return slot * 4;
        }
    }

    /** Returns the byte offset of the array element of the given type within
        the array segment. */
    int stateArrayByteOffset (YdspValueType type, int element) const noexcept
    {
        switch (type)
        {
            case YdspValueType::float32Type: return element * 4;
            case YdspValueType::float64Type: return float64ArrayRegionOffset() + element * 8;
            case YdspValueType::int32Type:   return int32ArrayRegionOffset() + element * 4;
            case YdspValueType::int64Type:   return int64ArrayRegionOffset() + element * 8;
            default:                          return element * 4;
        }
    }
};

//==============================================================================
/** Resolves the value type of every value id in the function, returned as a
    vector indexed by value id (size = the highest result id + 1).

    The optimizer persists the exact per-value types in
    YdspIrFunction::valueTypes; when that vector is incomplete (a hand-built
    function), the types are derived by walking the instructions and inferring
    each from its producing opcode, with a `selectB` taking its `b` operand's
    type. Backends call this once per compile instead of re-scanning.
*/
inline std::vector<YdspValueType> resolveValueTypes (const YdspIrFunction& fn)
{
    int maxResult = 0;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result > maxResult)
                maxResult = inst.result;

    std::vector<YdspValueType> types (static_cast<size_t> (maxResult) + 1, YdspValueType::boolType);

    if (fn.valueTypes.size() >= types.size())
        return fn.valueTypes;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result >= 0)
            {
                if (inst.op == YdspIrOp::selectB && inst.b >= 0 && static_cast<size_t> (inst.b) < types.size())
                {
                    types[static_cast<size_t> (inst.result)] = types[static_cast<size_t> (inst.b)];
                }
                else if (inst.op == YdspIrOp::phi)
                {
                    for (const auto& [predBlock, valueId] : inst.phiIncoming)
                    {
                        (void) predBlock;
                        if (valueId >= 0 && static_cast<size_t> (valueId) < types.size())
                        {
                            types[static_cast<size_t> (inst.result)] = types[static_cast<size_t> (valueId)];
                            break;
                        }
                    }
                }
                else
                {
                    types[static_cast<size_t> (inst.result)] = inferTypeFromOp (inst.op);
                }
            }

    return types;
}

//==============================================================================
/** Cumulative byte offsets of a heterogeneous value-endpoint block (params or
    meters) in declaration order, so a backend addresses endpoint `i` at
    blockBase + result[i].

    @see YdspIrFunction::paramTypes, YdspIrFunction::paramOutTypes
*/
inline std::vector<int> ydspEndpointByteOffsets (const std::vector<YdspValueType>& types)
{
    std::vector<int> offsets;
    offsets.reserve (types.size());

    int cursor = 0;

    for (const auto type : types)
    {
        offsets.push_back (cursor);
        cursor += elementSizeBytes (type);
    }

    return offsets;
}

} // namespace yup

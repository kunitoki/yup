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
/** x86-64 (SSE) lowering of the Ydsp IR.

    Implements every architecture hook of YdspAsmJitCodegenImpl with SSE2
    instructions; integer division/modulo lower to an inline IDIV behind a
    zero-divisor guard that yields 0 rather than trapping, which is the same
    contract the AArch64 lowering keeps.

    @internal
*/
class YdspAsmJitCodegenX64 : public YdspAsmJitCodegenImpl<YdspX64Traits>
{
protected:
    void configureTarget (const asmjit::Environment& environment, const YdspIrFunction& fn) override;
    bool emitZeroFloatConst (const YdspFp& dst, bool is64) override;
    bool usesVexVectors() const noexcept override { return hasAvx; }

    YdspFp newFp (const char* name) override;
    YdspFp newFp64 (const char* name) override;
    YdspFp newFp128 (const char* name) override;
    YdspFp newFpVector (const char* name) override;
    YdspFp newInt128 (const char* name) override;
    YdspFp newIntVector (const char* name) override;

    YdspMem memPtr (const YdspGp& base, int32_t offset) const override;
    YdspMem memPtrIndexed (const YdspGp& base, const YdspGp& index, uint32_t scaleLog2, int32_t offset) const override;

    YdspMem emitStateMem (YdspValueType type, int base, int indexValue) override;
    YdspMem emitVectorStateMem (int base, int indexValue) override;
    YdspMem emitVectorStreamMem (const YdspGp& base, int indexValue) override;

    void loadGpFromMem (const YdspGp& dst, const YdspMem& src) override;
    void storeGpToMem (const YdspMem& dst, const YdspGp& src) override;
    void loadFloatFromMem (const YdspFp& dst, const YdspMem& src) override;
    void storeFloatToMem (const YdspMem& dst, const YdspFp& src) override;
    void moveFloat (const YdspFp& dst, const YdspFp& src) override;

    void floatBinary (YdspIrOp op, const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB) override;
    void floatUnary (YdspIrOp op, const YdspFp& dst, const YdspFp& src, YdspValueType type) override;
    void emitFusedMultiplyAdd (const YdspFp& dst, const YdspFp& a, const YdspFp& b, const YdspFp& c) override;
    void emitFusedMultiplySubtract (const YdspFp& dst, const YdspFp& a, const YdspFp& b, const YdspFp& c) override;
    void emitVectorFusedMultiplyAdd (const YdspFp& dst, const YdspFp& a, const YdspFp& b, const YdspFp& c) override;
    void emitVectorFusedMultiplySubtract (const YdspFp& dst, const YdspFp& a, const YdspFp& b, const YdspFp& c) override;

    void loadVectorFromMem (const YdspFp& dst, const YdspMem& src) override;
    void storeVectorToMem (const YdspMem& dst, const YdspFp& src) override;
    void moveVector (const YdspFp& dst, const YdspFp& src) override;
    void vectorBinary (YdspIrOp op, const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB) override;
    void vectorUnary (YdspIrOp op, const YdspFp& dst, const YdspFp& src) override;
    void vectorFloatCompare (YdspIrOp op, const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB) override;
    void vectorSelectFloat (const YdspFp& mask, const YdspFp& dst, const YdspFp& whenTrue, const YdspFp& whenFalse) override;
    void vectorIntBinary (YdspIrOp op, const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB, bool saturating) override;
    void vectorIntShift (YdspIrOp op, const YdspFp& dst, const YdspFp& srcA, const YdspGp& shiftAmount) override;
    void vectorIntUnary (YdspIrOp op, const YdspFp& dst, const YdspFp& src) override;
    void vectorIntClamp (const YdspFp& dst, const YdspFp& src, const YdspFp& lo, const YdspFp& hi) override;
    void vectorIntCompare (YdspIrOp op, const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB) override;
    void vectorSelectInt (const YdspFp& mask, const YdspFp& dst, const YdspFp& whenTrue, const YdspFp& whenFalse) override;
    void vectorIntToFloat (const YdspFp& dst, const YdspFp& src) override;
    void vectorFloatToInt (const YdspFp& dst, const YdspFp& src, bool bounded) override;
    void emitSplatFloat (const YdspFp& dst, const YdspFp& src) override;
    void emitSplatInt (const YdspFp& dst, const YdspGp& src) override;
    void emitReduceAddFloat (const YdspFp& dst, const YdspFp& src) override;
    void emitInsertFloat (const YdspFp& dst, const YdspFp& srcVec, const YdspFp& srcScalar, int lane) override;
    bool gathersWholeVectors() const noexcept override { return activeVectorWidth == 8; }
    void emitGatherFloat (const YdspFp& dst, const std::vector<YdspFp>& scalars) override;
    void emitExtractFloat (const YdspFp& dst, const YdspFp& srcVec, int lane) override;
    void emitSlideFloat (const YdspFp& dst, const YdspFp& before, const YdspFp& src) override;
    void emitDeinterleaveFloat (const YdspFp& dst, const YdspFp& low, const YdspFp& high, bool odd) override;
    void emitInterleaveFloat (const YdspFp& dst, const YdspFp& even, const YdspFp& odd, bool high) override;
    void emitBitcastFloatToInt (const YdspGp& dst, const YdspFp& src) override;
    void emitBitcastIntToFloat (const YdspFp& dst, const YdspGp& src) override;
    void emitAddPointerImm (const YdspGp& dst, const YdspGp& src, int32_t imm) override;

    void roundFloat (const YdspFp& reg, int mode);
    void intBinary (YdspIrOp op, const YdspGp& dst, const YdspGp& srcA, const YdspGp& srcB) override;
    void emitSaturatingIntBinary (YdspIrOp op, const YdspGp& dst, const YdspGp& srcA, const YdspGp& srcB) override;
    void intUnaryNeg (const YdspGp& dst, const YdspGp& src) override;
    void emitIntDivision (YdspIrOp op, const YdspGp& dst, const YdspGp& a, const YdspGp& b, bool is64) override;
    void emitNotB (const YdspGp& dst, const YdspGp& src) override;

    void emitFloatCompare (YdspCond cond, const YdspFp& a, const YdspFp& b, const YdspGp& dst) override;
    void emitIntCompare (YdspCond cond, const YdspGp& a, const YdspGp& b, const YdspGp& dst) override;
    void emitFloatCompareToReg (YdspCond cond, const YdspFp& a, const YdspFp& b, const YdspGp& dst) override;

    void emitSelectFloat (const YdspGp& cond, const YdspFp& dst, const YdspFp& whenTrue, const YdspFp& whenFalse) override;
    void emitSelectInt (const YdspGp& cond, const YdspGp& dst, const YdspGp& whenTrue, const YdspGp& whenFalse) override;
    void emitFloatCompareToFlags (const YdspFp& a, const YdspFp& b) override;
    YdspCond emitFloatPredicate (YdspCond cond, const YdspFp& a, const YdspFp& b) override;
    void emitIntCompareToFlags (const YdspGp& a, const YdspGp& b) override;
    void emitSelectFloatOnFlags (YdspCond cond, const YdspFp& dst, const YdspFp& whenTrue, const YdspFp& whenFalse) override;
    bool emitSelectFloatOnFloatCompare (YdspIrOp compare, const YdspFp& a, const YdspFp& b, const YdspFp& dst, const YdspFp& whenTrue, const YdspFp& whenFalse) override;
    void emitSelectIntOnFlags (YdspCond cond, const YdspGp& dst, const YdspGp& whenTrue, const YdspGp& whenFalse) override;
    void emitWrapInt (const YdspGp& dst, const YdspGp& value, const YdspGp& bound) override;
    void emitAdvanceWrapInt (const YdspGp& dst, const YdspGp& value, int32_t bound) override;

    void emitIntToFloat (const YdspFp& dst, const YdspGp& src) override;
    void emitFloatToInt (const YdspGp& dst, const YdspFp& src, bool bounded) override;
    void emitExtendInt (const YdspGp& dst, const YdspGp& src) override;
    void emitTruncateInt (const YdspGp& dst, const YdspGp& src) override;
    void emitExtendFloat (const YdspFp& dst, const YdspFp& src) override;
    void emitTruncateFloat (const YdspFp& dst, const YdspFp& src) override;

    void jump (const asmjit::Label& target) override;
    void branchIfZero (const YdspGp& cond, const asmjit::Label& target) override;
    void branchIfNotZero (const YdspGp& cond, const asmjit::Label& target) override;
    void branchOnFlags (YdspCond cond, bool branchWhenTrue, const asmjit::Label& target) override;

private:
    bool hasAvx = false;
    bool hasSse4_1 = false;

    bool isDoubleFloat (const YdspFp& reg) const;
    asmjit::InstId scalarFloatInst (YdspIrOp op, bool is64) const noexcept;
    void emitFloatBits (const asmjit::Reg& dst, const asmjit::Reg& src);
    void emitBlendFloatOnBits (const YdspGp& bits, const YdspFp& dst, const YdspFp& whenTrue, const YdspFp& whenFalse);
    bool isIntVector (const YdspFp& reg) const;
    void emitSaturatingVectorIntAddSub (bool isAdd, const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB);
    void emitSaturatingVectorIntMul (const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB);
    void emitVectorIntMinMax (bool isMin, const YdspFp& dst, const YdspFp& srcA, const YdspFp& srcB);
};

} // namespace yup

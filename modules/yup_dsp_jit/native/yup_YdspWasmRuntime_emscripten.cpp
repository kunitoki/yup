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

//==============================================================================

extern "C" void EMSCRIPTEN_KEEPALIVE ydspTransformWasm (YdspKernelContext* ctx, int32_t planIndex, int32_t inverse)
{
    ctx->transform (ctx->transforms, ctx->stateArrays, planIndex, inverse);
}

namespace
{
    /** A function of the C library, and the name kernels import it by. */
    struct YdspWasmMathFunction
    {
        const char* name;
        void (*function)();
    };

#define YUP_YDSP_WASM_MATH(function, ...) \
    { #function, reinterpret_cast<void (*)()> (static_cast<double (*) (__VA_ARGS__)> (::function)) }, \
    { #function "f", reinterpret_cast<void (*)()> (::function##f) }

    const YdspWasmMathFunction ydspWasmMathFunctions[] = {
        YUP_YDSP_WASM_MATH (sin, double),
        YUP_YDSP_WASM_MATH (cos, double),
        YUP_YDSP_WASM_MATH (tan, double),
        YUP_YDSP_WASM_MATH (asin, double),
        YUP_YDSP_WASM_MATH (acos, double),
        YUP_YDSP_WASM_MATH (atan, double),
        YUP_YDSP_WASM_MATH (sinh, double),
        YUP_YDSP_WASM_MATH (cosh, double),
        YUP_YDSP_WASM_MATH (tanh, double),
        YUP_YDSP_WASM_MATH (asinh, double),
        YUP_YDSP_WASM_MATH (acosh, double),
        YUP_YDSP_WASM_MATH (atanh, double),
        YUP_YDSP_WASM_MATH (exp, double),
        YUP_YDSP_WASM_MATH (log, double),
        YUP_YDSP_WASM_MATH (log10, double),
        YUP_YDSP_WASM_MATH (round, double),
        YUP_YDSP_WASM_MATH (pow, double, double),
        YUP_YDSP_WASM_MATH (atan2, double, double),
        YUP_YDSP_WASM_MATH (fmod, double, double),
        { nullptr, nullptr }
    };

#undef YUP_YDSP_WASM_MATH
}

EM_JS_DEPS (yupDspWasm, "$UTF8ToString,$getWasmTableEntry,$stringToUTF8");

EM_JS (int, yupDspWasmRegisterKernelAt, (int targetHandle, const uint8_t* bytes, int numBytes, const void* mathFunctions, char* errorBuffer, int errorBufferSize), {
    function buildEnv ()
    {
        var memory = (typeof Module !== 'undefined' && Module.wasmMemory) ? Module.wasmMemory : (typeof wasmMemory !== 'undefined' ? wasmMemory : null);

        if (! memory)
            throw new Error ('Module.wasmMemory is unavailable; export it with -sEXPORTED_RUNTIME_METHODS=wasmMemory');

        var env = { memory: memory };

        env.ydspCommitOutputEvent = Module._ydspCommitOutputEventWasm;
        env.ydspTransform = Module._ydspTransformWasm;
        env.ydspTraceInt = Module._ydspTraceIntWasm;
        env.ydspTraceFloat = Module._ydspTraceFloat;
        env.ydspTraceCommit = Module._ydspTraceCommit;

        // Kernels call these without passing through JavaScript.
        for (var i = mathFunctions >>> 2; HEAPU32[i] !== 0; i += 2)
            env[UTF8ToString (HEAPU32[i])] = getWasmTableEntry (HEAPU32[i + 1]);

        return env;
    }

    var registry = Module.yupDspKernelRegistry || (Module.yupDspKernelRegistry = []);
    Module.yupDspKernelFailed = false;

    if (typeof registry[targetHandle] === 'function')
        return 0; // already compiled this module (e.g. a prewarmed one): skip

    try
    {
        var module = new WebAssembly.Module (HEAPU8.subarray (bytes, bytes + numBytes));
        var instance = new WebAssembly.Instance (module, { env: buildEnv() });
        var kernel = instance.exports.ydsp_kernel;

        if (typeof kernel !== 'function')
            throw new Error ('generated wasm module does not export ydsp_kernel');

        registry[targetHandle] = kernel;

        return 0;
    }
    catch (e)
    {
        if (errorBuffer && errorBufferSize > 0)
            stringToUTF8 (String (e && e.message ? e.message : e), errorBuffer, errorBufferSize);

        return -1;
    }
});

EM_JS (__attribute__ ((nothrow)) int, yupDspWasmBeginBlock, (const int* handles, size_t count), {
    var registry = Module.yupDspKernelRegistry;
    if (registry)
        Module.yupDspKernelFailed = false;
    for (var i = 0; i < count; ++i)
        if (! registry || typeof registry[HEAP32[(handles >>> 2) + i]] !== 'function')
            return 0;

    return 1;
});

EM_JS (__attribute__ ((nothrow)) void, yupDspWasmCallKernel, (int kernelId, void* ctxPtr), {
    if (Module.yupDspKernelFailed)
        return;

    var registry = Module.yupDspKernelRegistry;
    var kernel = registry && registry[kernelId];
    if (typeof kernel !== 'function')
    {
        Module.yupDspKernelFailed = true;
        return;
    }
    try
    {
        kernel (ctxPtr);
    }
    catch (e)
    {
        Module.yupDspKernelFailed = true;
    }
});

EM_JS (__attribute__ ((nothrow)) int, yupDspWasmBlockFailed, (), {
    return Module.yupDspKernelFailed ? 1 : 0;
});

EM_JS (void, yupDspWasmFreeKernel, (int kernelId), {
    if (Module.yupDspKernelRegistry)
        Module.yupDspKernelRegistry[kernelId] = null;
});

//==============================================================================

namespace
{
    /** Hands out kernel ids that are unique for the whole module, not just for
        the realm that asks for one.

        Every realm keeps its own `Module.yupDspKernelRegistry`, and a handle
        minted in one realm is looked up in whichever realm runs the graph. Two
        realms numbering independently would therefore hand out the same number
        for different kernels, and since `yupDspWasmRegisterKernelAt` treats an
        occupied slot as already registered, the second realm would keep the
        first realm's module and silently run it with its own context. Sitting
        in the module's static memory, which every pthread worker shares, this
        counter is the one place the numbers can be made to never repeat.

        @see YdspWasmRuntime::registerKernel
    */
    std::atomic<int> ydspNextWasmKernelId { 1 };

    /** The size of a module as the JS side takes it. Zero, which is no module, when it does not fit. */
    int ydspWasmModuleSize (size_t numBytes) noexcept
    {
        return numBytes <= static_cast<size_t> (std::numeric_limits<int>::max()) ? static_cast<int> (numBytes) : 0;
    }
}

//==============================================================================

YdspWasmKernelHandle YdspWasmRuntime::registerKernel (const uint8_t* bytes, size_t numBytes, String& errorMessage)
{
    char errorBuffer[512] = {};

    if (bytes == nullptr || ydspWasmModuleSize (numBytes) == 0)
    {
        errorMessage = "Wasm kernel module is empty or too large";
        return -1;
    }

    const auto handle = ydspNextWasmKernelId.fetch_add (1);

    if (handle <= 0)
    {
        errorMessage = "Too many wasm kernels were registered";
        return -1;
    }

    if (yupDspWasmRegisterKernelAt (handle, bytes, ydspWasmModuleSize (numBytes), ydspWasmMathFunctions, errorBuffer, static_cast<int> (sizeof (errorBuffer))) != 0)
    {
        errorMessage = errorBuffer;
        return -1;
    }

    return handle;
}

bool YdspWasmRuntime::beginBlock (const std::vector<YdspWasmKernelHandle>& kernelIds) noexcept
{
    return yupDspWasmBeginBlock (kernelIds.data(), kernelIds.size()) != 0;
}

void YdspWasmRuntime::callKernel (YdspWasmKernelHandle handle, void* ctx) noexcept
{
    yupDspWasmCallKernel (handle, ctx);
}

bool YdspWasmRuntime::blockFailed() noexcept
{
    return yupDspWasmBlockFailed() != 0;
}

void YdspWasmRuntime::freeKernel (YdspWasmKernelHandle handle)
{
    jassert (handle >= 0);

    if (handle >= 0)
        yupDspWasmFreeKernel (handle);
}

Result YdspWasmRuntime::prewarmInCurrentRealm (const std::vector<YdspWasmKernelHandle>& kernelIds, const std::vector<std::vector<uint8_t>>& modules)
{
    if (kernelIds.size() != modules.size())
        return Result::fail ("Wasm kernel handle and module counts differ");

    char errorBuffer[512] = {};
    for (size_t i = 0; i < modules.size(); ++i)
    {
        const auto size = ydspWasmModuleSize (modules[i].size());
        if (kernelIds[i] <= 0 || size == 0)
            return Result::fail ("Invalid wasm kernel handle or module at index " + String (static_cast<int> (i)));

        if (yupDspWasmRegisterKernelAt (kernelIds[i], modules[i].data(), size, ydspWasmMathFunctions, errorBuffer, static_cast<int> (sizeof (errorBuffer))) != 0)
            return Result::fail ("Cannot prepare wasm kernel " + String (kernelIds[i]) + ": " + String (errorBuffer));
    }

    return Result::ok();
}

} // namespace yup

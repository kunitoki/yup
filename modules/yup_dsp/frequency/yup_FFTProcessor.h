/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

#ifndef DOXYGEN
namespace detail
{

/** @internal Abstract interface implemented by every FFT backend. */
template <typename SampleType>
class FFTEngine;

} // namespace detail
#endif

//==============================================================================
/**
    Multi-backend FFT processor that provides a unified interface for different
    FFT implementations.

    Supports the following backends (in order of preference):
    - PFFFT (cross-platform, SIMD optimized)
    - Apple vDSP (macOS/iOS)
    - Intel IPP
    - FFTW3
    - Ooura FFT (fallback)

    The class automatically selects the best available backend at compile time
    based on preprocessor definitions and platform availability.

    The processing precision is selected with the @c SampleType template
    argument: use @c float for the fastest transforms or @c double for higher
    precision. Backends offering native support for both precisions switch their
    internal implementation accordingly.

    @tparam SampleType  The sample type used by all transform buffers (float or double).

    Example usage:
    @code
    FFTProcessor<float> fft (512);  // 512-point FFT

    std::vector<float> realInput (512);
    std::vector<float> complexOutput (1024);  // 512 complex pairs = 1024 floats

    // Fill realInput with your audio data...

    fft.performRealFFTForward (realInput.data(), complexOutput.data());
    @endcode

    @see SpectrumAnalyzerState, WindowFunctions
*/
template <typename SampleType = float>
class FFTProcessor
{
public:
    /** Smallest supported transform size, in samples. */
    static constexpr int minFftSize = 64;

    /** Largest supported transform size, in samples. */
    static constexpr int maxFftSize = 1 << 20;

    //==============================================================================
    /** FFT scaling options */
    enum class FFTScaling
    {
        none,      /**< No scaling applied */
        unitary,   /**< Unitary scaling (1/sqrt(N)) */
        asymmetric /**< Asymmetric scaling (1/N for forward only) */
    };

    //==============================================================================
    /** Constructor - initializes with default size of 512 */
    FFTProcessor();

    /** Constructor with specific FFT size
        @param fftSize  A power of two from minFftSize to maxFftSize.
                        Invalid sizes assert and fall back to 512.
    */
    explicit FFTProcessor (int fftSize);

    /** Destructor */
    ~FFTProcessor();

    // Non-copyable but movable
    FFTProcessor (FFTProcessor&& other) noexcept;
    FFTProcessor& operator= (FFTProcessor&& other) noexcept;

    //==============================================================================
    /** Sets the FFT size to a power of two from minFftSize to maxFftSize.
        Invalid sizes assert and leave the current transform unchanged.
    */
    void setSize (int newSize);

    /** Gets the current FFT size */
    int getSize() const noexcept { return fftSize; }

    /** Sets the FFT scaling mode */
    void setScaling (FFTScaling newScaling) noexcept;

    /** Gets the current scaling mode */
    FFTScaling getScaling() const noexcept { return scaling; }

    //==============================================================================
    /**
        Performs a forward real-to-complex FFT.

        @param realInput     Input buffer containing real samples (fftSize elements)
        @param complexOutput Output buffer for complex data (fftSize * 2 elements, interleaved real/imag)
    */
    void performRealFFTForward (const SampleType* realInput, SampleType* complexOutput);

    /**
        Performs an inverse complex-to-real FFT.

        @param complexInput  Input buffer containing complex data (fftSize * 2 elements, interleaved real/imag)
        @param realOutput    Output buffer for real data (fftSize elements)
    */
    void performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput);

    /**
        Performs a forward real-to-complex FFT into the packed layout.

        The packed spectrum holds fftSize values instead of the 2 * fftSize of the interleaved one:

        @code
        [ DC, Nyquist, re(1), im(1), re(2), im(2), ..., re(N/2 - 1), im(N/2 - 1) ]
        @endcode

        The DC and Nyquist bins are real, so their values share the first pair. This is the native
        layout of the Apple vDSP and PFFFT backends (and Intel IPP's Perm format), which run it without
        any conversion: prefer it when the transform is in a hot path. The values and the scaling are
        those of performRealFFTForward().

        @param realInput     Input buffer containing real samples (fftSize elements)
        @param packedOutput  Output buffer for the packed spectrum (fftSize elements), may be the input buffer
    */
    void performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput);

    /**
        Performs an inverse complex-to-real FFT from the packed layout.

        @param packedInput   Input buffer containing a packed spectrum (fftSize elements), see performRealFFTForwardPacked()
        @param realOutput    Output buffer for real data (fftSize elements), may be the input buffer

        @see performRealFFTForwardPacked
    */
    void performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput);

    /**
        Performs a forward complex-to-complex FFT.

        @param complexInput  Input buffer containing complex data (fftSize * 2 elements, interleaved real/imag)
        @param complexOutput Output buffer for complex data (fftSize * 2 elements, interleaved real/imag)
    */
    void performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput);

    /**
        Performs an inverse complex-to-complex FFT.

        @param complexInput  Input buffer containing complex data (fftSize * 2 elements, interleaved real/imag)
        @param complexOutput Output buffer for complex data (fftSize * 2 elements, interleaved real/imag)
    */
    void performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput);

    //==============================================================================
    /** Returns a string describing the active FFT backend */
    String getBackendName() const;

    //==============================================================================
#ifndef DOXYGEN
    /** @internal */
    using Engine = detail::FFTEngine<SampleType>;
#endif

private:
    //==============================================================================
    void updateScalingFactor();
    void applyScaling (SampleType* data, int numElements, bool isForward) const;

    //==============================================================================
    int fftSize = -1;
    FFTScaling scaling = FFTScaling::none;
    SampleType scalingFactor = SampleType (1);

    std::unique_ptr<Engine> engine;

    //==============================================================================
    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FFTProcessor)
};

} // namespace yup

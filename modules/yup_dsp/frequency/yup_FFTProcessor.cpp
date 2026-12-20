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

namespace yup
{
namespace detail
{

//==============================================================================
// Base implementation class
template <typename SampleType>
class FFTEngine
{
public:
    virtual ~FFTEngine() = default;

    virtual void initialize (int fftSize) = 0;
    virtual void cleanup() = 0;

    virtual void performRealFFTForward (const SampleType* realInput, SampleType* complexOutput) = 0;
    virtual void performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput) = 0;
    virtual void performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput) = 0;
    virtual void performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput) = 0;
    virtual void performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput) = 0;
    virtual void performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput) = 0;

    virtual String getBackendName() const = 0;

protected:
    int fftSize = 0;
};

} // namespace detail

//==============================================================================
// PFFFT implementation
#if YUP_FFT_USING_PFFFT

namespace detail
{

/** @internal Releases a buffer obtained from the PFFFT aligned allocator. */
template <typename SampleType>
struct PFFTAlignedDeleter
{
    void operator() (SampleType* ptr) const noexcept
    {
        if constexpr (std::is_same_v<SampleType, double>)
            pffftd_aligned_free (ptr);
        else
            pffft_aligned_free (ptr);
    }
};

/** @internal Buffer with the SIMD alignment that PFFFT requires for its operands. */
template <typename SampleType>
using PFFTAlignedBuffer = std::unique_ptr<SampleType[], PFFTAlignedDeleter<SampleType>>;

/** @internal Allocates a buffer that PFFFT can operate on directly. */
template <typename SampleType>
PFFTAlignedBuffer<SampleType> makePFFTAlignedBuffer (size_t numElements)
{
    const auto numBytes = numElements * sizeof (SampleType);

    if constexpr (std::is_same_v<SampleType, double>)
        return PFFTAlignedBuffer<SampleType> (static_cast<SampleType*> (pffftd_aligned_malloc (numBytes)));

    return PFFTAlignedBuffer<SampleType> (static_cast<SampleType*> (pffft_aligned_malloc (numBytes)));
}

/** @internal Returns true if PFFFT can operate on the buffer directly: all its backends accept one aligned to a SIMD vector of four values. */
template <typename SampleType>
bool isPFFTAligned (const SampleType* buffer) noexcept
{
    return (reinterpret_cast<pointer_sized_uint> (buffer) & (4 * sizeof (SampleType) - 1)) == 0;
}

} // namespace detail

template <typename SampleType>
class PFFTEngine : public detail::FFTEngine<SampleType>
{
public:
    ~PFFTEngine() override { this->cleanup(); }

    void initialize (int newFftSize) override
    {
        this->cleanup();

        this->fftSize = newFftSize;

        if constexpr (std::is_same_v<SampleType, double>)
        {
            realSetupD = pffftd_new_setup (this->fftSize, PFFFT_REAL);
            complexSetupD = pffftd_new_setup (this->fftSize, PFFFT_COMPLEX);
        }
        else
        {
            realSetup = pffft_new_setup (this->fftSize, PFFFT_REAL);
            complexSetup = pffft_new_setup (this->fftSize, PFFFT_COMPLEX);
        }

        // PFFFT only accepts SIMD aligned buffers, so the caller's ones that are not
        // are staged through buffers owned by this engine.
        const auto bufferSize = static_cast<size_t> (this->fftSize) * 2;

        inputBuffer = detail::makePFFTAlignedBuffer<SampleType> (bufferSize);
        outputBuffer = detail::makePFFTAlignedBuffer<SampleType> (bufferSize);
        workBuffer = detail::makePFFTAlignedBuffer<SampleType> (bufferSize);
    }

    void cleanup() override
    {
        if (realSetup != nullptr)
        {
            pffft_destroy_setup (realSetup);
            realSetup = nullptr;
        }

        if (complexSetup != nullptr)
        {
            pffft_destroy_setup (complexSetup);
            complexSetup = nullptr;
        }

        if (realSetupD != nullptr)
        {
            pffftd_destroy_setup (realSetupD);
            realSetupD = nullptr;
        }

        if (complexSetupD != nullptr)
        {
            pffftd_destroy_setup (complexSetupD);
            complexSetupD = nullptr;
        }

        inputBuffer.reset();
        outputBuffer.reset();
        workBuffer.reset();
    }

    void performRealFFTForward (const SampleType* realInput, SampleType* complexOutput) override
    {
        performTransform<TransformKind::real> (realInput, complexOutput, PFFFT_FORWARD);

        // PFFFT packed: [DC_real, Nyquist_real, bin1_real, bin1_imag, bin2_real, bin2_imag, ...]
        // Standard:     [DC_real, DC_imag, bin1_real, bin1_imag, ..., Nyquist_real, Nyquist_imag]
        complexOutput[this->fftSize] = complexOutput[1];   // Nyquist real (from packed[1])
        complexOutput[this->fftSize + 1] = SampleType (0); // Nyquist imaginary (always 0)
        complexOutput[1] = SampleType (0);                 // DC imaginary (always 0)
    }

    void performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput) override
    {
        // Standard:     [DC_real, DC_imag, bin1_real, bin1_imag, ..., Nyquist_real, Nyquist_imag]
        // PFFFT packed: [DC_real, Nyquist_real, bin1_real, bin1_imag, bin2_real, bin2_imag, ...]
        inputBuffer[0] = complexInput[0];             // DC real
        inputBuffer[1] = complexInput[this->fftSize]; // Nyquist real (to packed[1])
        std::memcpy (inputBuffer.get() + 2, complexInput + 2, static_cast<size_t> (this->fftSize - 2) * sizeof (SampleType));

        performTransform<TransformKind::real> (inputBuffer.get(), realOutput, PFFFT_BACKWARD);
    }

    void performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput) override
    {
        performTransform<TransformKind::real> (realInput, packedOutput, PFFFT_FORWARD);
    }

    void performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput) override
    {
        performTransform<TransformKind::real> (packedInput, realOutput, PFFFT_BACKWARD);
    }

    void performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput) override
    {
        performTransform<TransformKind::complex> (complexInput, complexOutput, PFFFT_FORWARD);
    }

    void performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput) override
    {
        performTransform<TransformKind::complex> (complexInput, complexOutput, PFFFT_BACKWARD);
    }

    String getBackendName() const override { return "PFFFT"; }

private:
    enum class TransformKind
    {
        real,
        complex
    };

    // Runs a transform directly on the buffers that are SIMD aligned, staging the others
    // through the aligned buffers owned by this engine
    template <TransformKind kind>
    void performTransform (const SampleType* input, SampleType* output, pffft_direction_t direction)
    {
        const auto numValues = kind == TransformKind::real ? this->fftSize : this->fftSize * 2;

        if (! detail::isPFFTAligned (input))
        {
            std::copy_n (input, numValues, inputBuffer.get());
            input = inputBuffer.get();
        }

        auto* const alignedOutput = detail::isPFFTAligned (output) ? output : outputBuffer.get();

        if constexpr (std::is_same_v<SampleType, double>)
            pffftd_transform_ordered (kind == TransformKind::real ? realSetupD : complexSetupD,
                                      input, alignedOutput, workBuffer.get(), direction);
        else
            pffft_transform_ordered (kind == TransformKind::real ? realSetup : complexSetup,
                                     input, alignedOutput, workBuffer.get(), direction);

        if (alignedOutput != output)
            std::copy_n (alignedOutput, numValues, output);
    }

    PFFFT_Setup* realSetup = nullptr;
    PFFFT_Setup* complexSetup = nullptr;
    PFFFTD_Setup* realSetupD = nullptr;
    PFFFTD_Setup* complexSetupD = nullptr;
    detail::PFFTAlignedBuffer<SampleType> inputBuffer;
    detail::PFFTAlignedBuffer<SampleType> outputBuffer;
    detail::PFFTAlignedBuffer<SampleType> workBuffer;
};

#endif

//==============================================================================
// Ooura FFT implementation
#if YUP_FFT_USING_OOURA

template <typename SampleType>
class OouraEngine : public detail::FFTEngine<SampleType>
{
public:
    ~OouraEngine() override { this->cleanup(); }

    void initialize (int newFftSize) override
    {
        this->cleanup();

        this->fftSize = newFftSize;

        // The complex transforms operate on 2 * fftSize values, which needs a larger
        // bit-reversal table than the real transform (Ooura requires 2 + sqrt (n / 2)).
        const int workSize = 2 + static_cast<int> (std::sqrt (static_cast<double> (this->fftSize)));
        workBuffer.resize (static_cast<size_t> (this->fftSize * 2)); // Need space for complex data
        tempBuffer.resize (static_cast<size_t> (this->fftSize));
        intBuffer.resize (static_cast<size_t> (workSize));
        intBuffer[0] = 0; // Initialization flag
    }

    void cleanup() override
    {
        workBuffer.clear();
        tempBuffer.clear();
        intBuffer.clear();
    }

    void performRealFFTForward (const SampleType* realInput, SampleType* complexOutput) override
    {
        // Copy real input to work buffer
        std::copy (realInput, realInput + this->fftSize, workBuffer.begin());

        // Real-to-complex forward transform
        rdft (this->fftSize, 1, workBuffer.data(), intBuffer.data(), tempBuffer.data());

        // Convert Ooura format to standard interleaved complex format
        // Ooura rdft output: a[0]=DC, a[1]=Nyquist, a[2k]=Re[k], a[2k+1]=Im[k] for k=1..n/2-1
        complexOutput[0] = workBuffer[0];  // DC real
        complexOutput[1] = SampleType (0); // DC imaginary

        // Nyquist frequency - Ooura stores it at position 1
        complexOutput[this->fftSize] = workBuffer[1];      // Nyquist real
        complexOutput[this->fftSize + 1] = SampleType (0); // Nyquist imaginary

        // Handle frequencies 1 to n/2-1
        // Ooura stores them as alternating real/imag starting at index 2
        for (int i = 1; i < this->fftSize / 2; ++i)
        {
            complexOutput[i * 2] = workBuffer[i * 2];          // real part
            complexOutput[i * 2 + 1] = -workBuffer[i * 2 + 1]; // imaginary part (negate)
        }
    }

    void performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput) override
    {
        // Convert standard interleaved format to Ooura format
        workBuffer[0] = complexInput[0];             // DC real
        workBuffer[1] = complexInput[this->fftSize]; // Nyquist real

        for (int i = 1; i < this->fftSize / 2; ++i)
        {
            workBuffer[i * 2] = complexInput[i * 2];          // real part
            workBuffer[i * 2 + 1] = -complexInput[i * 2 + 1]; // imaginary part (negate back)
        }

        // Complex-to-real inverse transform
        rdft (this->fftSize, -1, workBuffer.data(), intBuffer.data(), tempBuffer.data());

        // Apply Ooura-specific scaling for real inverse: needs 2x factor
        for (int i = 0; i < this->fftSize; ++i)
        {
            realOutput[i] = workBuffer[i] * SampleType (2);
        }
    }

    void performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput) override
    {
        std::copy (realInput, realInput + this->fftSize, workBuffer.begin());

        rdft (this->fftSize, 1, workBuffer.data(), intBuffer.data(), tempBuffer.data());

        packedOutput[0] = workBuffer[0];
        packedOutput[1] = workBuffer[1];

        for (int i = 1; i < this->fftSize / 2; ++i)
        {
            packedOutput[i * 2] = workBuffer[i * 2];
            packedOutput[i * 2 + 1] = -workBuffer[i * 2 + 1];
        }
    }

    void performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput) override
    {
        workBuffer[0] = packedInput[0];
        workBuffer[1] = packedInput[1];

        for (int i = 1; i < this->fftSize / 2; ++i)
        {
            workBuffer[i * 2] = packedInput[i * 2];
            workBuffer[i * 2 + 1] = -packedInput[i * 2 + 1];
        }

        rdft (this->fftSize, -1, workBuffer.data(), intBuffer.data(), tempBuffer.data());

        for (int i = 0; i < this->fftSize; ++i)
            realOutput[i] = workBuffer[i] * SampleType (2);
    }

    void performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput) override
    {
        // Copy interleaved complex input to work buffer
        std::copy (complexInput, complexInput + this->fftSize * 2, workBuffer.begin());

        // Complex forward transform
        cdft (this->fftSize * 2, 1, workBuffer.data(), intBuffer.data(), tempBuffer.data());

        // Copy result
        std::copy (workBuffer.begin(), workBuffer.begin() + this->fftSize * 2, complexOutput);
    }

    void performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput) override
    {
        // Copy interleaved complex input to work buffer
        std::copy (complexInput, complexInput + this->fftSize * 2, workBuffer.begin());

        // Complex inverse transform
        cdft (this->fftSize * 2, -1, workBuffer.data(), intBuffer.data(), tempBuffer.data());

        // Copy result - let framework handle scaling
        std::copy (workBuffer.begin(), workBuffer.begin() + this->fftSize * 2, complexOutput);
    }

    String getBackendName() const override { return "Ooura FFT"; }

private:
    std::vector<SampleType> workBuffer;
    std::vector<int> intBuffer;
    std::vector<SampleType> tempBuffer;
};

#endif

//==============================================================================
// Apple vDSP implementation
#if YUP_FFT_USING_VDSP

template <typename SampleType>
class VDSPEngine : public detail::FFTEngine<SampleType>
{
public:
    ~VDSPEngine() override { this->cleanup(); }

    void initialize (int newFftSize) override
    {
        this->cleanup();

        this->fftSize = newFftSize;
        order = static_cast<vDSP_Length> (std::log2 (this->fftSize));

        if constexpr (std::is_same_v<SampleType, double>)
            fftSetup = vDSP_create_fftsetupD (order, FFT_RADIX2);
        else
            fftSetup = vDSP_create_fftsetup (order, FFT_RADIX2);

        forwardNormalisation = SampleType (0.5);
        inverseNormalisation = SampleType (1) / static_cast<SampleType> (this->fftSize);

        tempBuffer.resize (static_cast<size_t> (this->fftSize * 2));
    }

    void cleanup() override
    {
        if (fftSetup != nullptr)
        {
            if constexpr (std::is_same_v<SampleType, double>)
                vDSP_destroy_fftsetupD (fftSetup);
            else
                vDSP_destroy_fftsetup (fftSetup);

            fftSetup = nullptr;
        }

        tempBuffer.clear();
    }

    void performRealFFTForward (const SampleType* realInput, SampleType* complexOutput) override
    {
        performRealFFTForwardPacked (realInput, complexOutput);

        // Move Nyquist out of the DC imaginary slot: both imaginary parts are 0
        complexOutput[this->fftSize] = complexOutput[1];
        complexOutput[this->fftSize + 1] = SampleType (0);
        complexOutput[1] = SampleType (0);
    }

    void performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput) override
    {
        // Pack Nyquist real into DC imaginary (read first: the buffers may overlap)
        const SampleType nyquist = complexInput[this->fftSize];
        std::memmove (realOutput, complexInput, static_cast<size_t> (this->fftSize) * sizeof (SampleType));
        realOutput[1] = nyquist;

        performRealFFTInversePacked (realOutput, realOutput);
    }

    void performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput) override
    {
        performRealFFTPacked (realInput, packedOutput, kFFTDirection_Forward);

        // vDSP outputs twice the transform: halve it to match the other engines
        if constexpr (std::is_same_v<SampleType, double>)
            vDSP_vsmulD (packedOutput, 1, &forwardNormalisation, packedOutput, 1, static_cast<vDSP_Length> (this->fftSize));
        else
            vDSP_vsmul (packedOutput, 1, &forwardNormalisation, packedOutput, 1, static_cast<vDSP_Length> (this->fftSize));
    }

    void performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput) override
    {
        performRealFFTPacked (packedInput, realOutput, kFFTDirection_Inverse);
    }

    void performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput) override
    {
        std::copy_n (complexInput, this->fftSize * 2, tempBuffer.data());

        SplitComplex splitInput = { tempBuffer.data(), tempBuffer.data() + 1 };
        SplitComplex splitOutput = { complexOutput, complexOutput + 1 };

        // Perform complex FFT
        if constexpr (std::is_same_v<SampleType, double>)
            vDSP_fft_zopD (fftSetup, &splitInput, 2, &splitOutput, 2, order, kFFTDirection_Forward);
        else
            vDSP_fft_zop (fftSetup, &splitInput, 2, &splitOutput, 2, order, kFFTDirection_Forward);

        // Normalization
        SampleType scale = forwardNormalisation * SampleType (2);

        if constexpr (std::is_same_v<SampleType, double>)
            vDSP_vsmulD (complexOutput, 1, &scale, complexOutput, 1, static_cast<vDSP_Length> (this->fftSize << 1));
        else
            vDSP_vsmul (complexOutput, 1, &scale, complexOutput, 1, static_cast<vDSP_Length> (this->fftSize << 1));
    }

    void performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput) override
    {
        std::memcpy (tempBuffer.data(), complexInput, static_cast<size_t> (this->fftSize * 2) * sizeof (SampleType));

        SplitComplex splitInput = { tempBuffer.data(), tempBuffer.data() + 1 };
        SplitComplex splitOutput = { complexOutput, complexOutput + 1 };

        // Perform complex FFT
        if constexpr (std::is_same_v<SampleType, double>)
            vDSP_fft_zopD (fftSetup, &splitInput, 2, &splitOutput, 2, order, kFFTDirection_Inverse);
        else
            vDSP_fft_zop (fftSetup, &splitInput, 2, &splitOutput, 2, order, kFFTDirection_Inverse);
    }

    String getBackendName() const override { return "Apple vDSP"; }

private:
    using SplitComplex = std::conditional_t<std::is_same_v<SampleType, double>, DSPDoubleSplitComplex, DSPSplitComplex>;
    using SetupType = std::conditional_t<std::is_same_v<SampleType, double>, FFTSetupD, FFTSetup>;

    // The transform runs on split data with a stride of 1 (in tempBuffer), which vDSP does about three
    // times faster than on the interleaved data with a stride of 2; the buffers may be the same.
    void performRealFFTPacked (const SampleType* input, SampleType* output, FFTDirection direction)
    {
        const auto halfSize = static_cast<vDSP_Length> (this->fftSize / 2);
        SampleType* temp = tempBuffer.data();
        SplitComplex split = { temp, temp + halfSize };
        SplitComplex scratch = { temp + 2 * halfSize, temp + 3 * halfSize };

        if constexpr (std::is_same_v<SampleType, double>)
        {
            vDSP_ctozD (reinterpret_cast<const DSPDoubleComplex*> (input), 2, &split, 1, halfSize);
            vDSP_fft_zriptD (fftSetup, &split, 1, &scratch, order, direction);
            vDSP_ztocD (&split, 1, reinterpret_cast<DSPDoubleComplex*> (output), 2, halfSize);
        }
        else
        {
            vDSP_ctoz (reinterpret_cast<const DSPComplex*> (input), 2, &split, 1, halfSize);
            vDSP_fft_zript (fftSetup, &split, 1, &scratch, order, direction);
            vDSP_ztoc (&split, 1, reinterpret_cast<DSPComplex*> (output), 2, halfSize);
        }
    }

    SetupType fftSetup = nullptr;
    vDSP_Length order = 0;
    SampleType forwardNormalisation = SampleType (0.5);
    SampleType inverseNormalisation = SampleType (1);
    std::vector<SampleType> tempBuffer;
};

#endif

//==============================================================================
// Intel IPP implementation
#if YUP_FFT_USING_IPP

template <typename SampleType>
class IPPEngine : public detail::FFTEngine<SampleType>
{
public:
    ~IPPEngine() override { this->cleanup(); }

    void initialize (int newFftSize) override
    {
        this->cleanup();
        this->fftSize = newFftSize;

        const int order = static_cast<int> (std::log2 (this->fftSize));
        int specSizeComplex, specSizeReal, workSizeComplex, workSizeReal;

        if constexpr (std::is_same_v<SampleType, double>)
        {
            // Get buffer sizes
            ippsFFTGetSize_C_64fc (order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast, &specSizeComplex, nullptr, &workSizeComplex);
            ippsFFTGetSize_R_64f (order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast, &specSizeReal, nullptr, &workSizeReal);

            // Allocate specification structures
            specComplex = reinterpret_cast<SpecComplex*> (ippsMalloc_8u (specSizeComplex));
            specReal = reinterpret_cast<SpecReal*> (ippsMalloc_8u (specSizeReal));

            // Initialize specifications
            ippsFFTInit_C_64fc (&specComplex, order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast);
            ippsFFTInit_R_64f (&specReal, order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast);
        }
        else
        {
            // Get buffer sizes
            ippsFFTGetSize_C_32fc (order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast, &specSizeComplex, nullptr, &workSizeComplex);
            ippsFFTGetSize_R_32f (order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast, &specSizeReal, nullptr, &workSizeReal);

            // Allocate specification structures
            specComplex = reinterpret_cast<SpecComplex*> (ippsMalloc_8u (specSizeComplex));
            specReal = reinterpret_cast<SpecReal*> (ippsMalloc_8u (specSizeReal));

            // Initialize specifications
            ippsFFTInit_C_32fc (&specComplex, order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast);
            ippsFFTInit_R_32f (&specReal, order, IPP_FFT_NODIV_BY_ANY, ippAlgHintFast);
        }

        // Allocate work buffer
        workBuffer = reinterpret_cast<Ipp8u*> (ippsMalloc_8u (jmax (workSizeComplex, workSizeReal)));
    }

    void cleanup() override
    {
        if (workBuffer != nullptr)
        {
            ippsFree (workBuffer);
            workBuffer = nullptr;
        }

        if (specComplex != nullptr)
        {
            if constexpr (std::is_same_v<SampleType, double>)
                ippsFFTFree_C_64fc (specComplex);
            else
                ippsFFTFree_C_32fc (specComplex);

            specComplex = nullptr;
        }

        if (specReal != nullptr)
        {
            if constexpr (std::is_same_v<SampleType, double>)
                ippsFFTFree_R_64f (specReal);
            else
                ippsFFTFree_R_32f (specReal);

            specReal = nullptr;
        }
    }

    void performRealFFTForward (const SampleType* realInput, SampleType* complexOutput) override
    {
        if constexpr (std::is_same_v<SampleType, double>)
            ippsFFTFwd_RToPack_64f (realInput, complexOutput, specReal, workBuffer);
        else
            ippsFFTFwd_RToPack_32f (realInput, complexOutput, specReal, workBuffer);
    }

    void performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput) override
    {
        if constexpr (std::is_same_v<SampleType, double>)
            ippsFFTInv_PackToR_64f (complexInput, realOutput, specReal, workBuffer);
        else
            ippsFFTInv_PackToR_32f (complexInput, realOutput, specReal, workBuffer);
    }

    void performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput) override
    {
        if constexpr (std::is_same_v<SampleType, double>)
        {
            if (packedOutput == realInput)
                ippsFFTFwd_RToPerm_64f_I (packedOutput, specReal, workBuffer);
            else
                ippsFFTFwd_RToPerm_64f (realInput, packedOutput, specReal, workBuffer);
        }
        else
        {
            if (packedOutput == realInput)
                ippsFFTFwd_RToPerm_32f_I (packedOutput, specReal, workBuffer);
            else
                ippsFFTFwd_RToPerm_32f (realInput, packedOutput, specReal, workBuffer);
        }
    }

    void performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput) override
    {
        if constexpr (std::is_same_v<SampleType, double>)
        {
            if (realOutput == packedInput)
                ippsFFTInv_PermToR_64f_I (realOutput, specReal, workBuffer);
            else
                ippsFFTInv_PermToR_64f (packedInput, realOutput, specReal, workBuffer);
        }
        else
        {
            if (realOutput == packedInput)
                ippsFFTInv_PermToR_32f_I (realOutput, specReal, workBuffer);
            else
                ippsFFTInv_PermToR_32f (packedInput, realOutput, specReal, workBuffer);
        }
    }

    void performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput) override
    {
        if constexpr (std::is_same_v<SampleType, double>)
        {
            const auto* input = reinterpret_cast<const Ipp64fc*> (complexInput);
            auto* output = reinterpret_cast<Ipp64fc*> (complexOutput);
            ippsFFTFwd_CToC_64fc (input, output, specComplex, workBuffer);
        }
        else
        {
            const auto* input = reinterpret_cast<const Ipp32fc*> (complexInput);
            auto* output = reinterpret_cast<Ipp32fc*> (complexOutput);
            ippsFFTFwd_CToC_32fc (input, output, specComplex, workBuffer);
        }
    }

    void performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput) override
    {
        if constexpr (std::is_same_v<SampleType, double>)
        {
            const auto* input = reinterpret_cast<const Ipp64fc*> (complexInput);
            auto* output = reinterpret_cast<Ipp64fc*> (complexOutput);
            ippsFFTInv_CToC_64fc (input, output, specComplex, workBuffer);
        }
        else
        {
            const auto* input = reinterpret_cast<const Ipp32fc*> (complexInput);
            auto* output = reinterpret_cast<Ipp32fc*> (complexOutput);
            ippsFFTInv_CToC_32fc (input, output, specComplex, workBuffer);
        }
    }

    String getBackendName() const override { return "Intel IPP"; }

private:
    using SpecComplex = std::conditional_t<std::is_same_v<SampleType, double>, IppsFFTSpec_C_64fc, IppsFFTSpec_C_32fc>;
    using SpecReal = std::conditional_t<std::is_same_v<SampleType, double>, IppsFFTSpec_R_64f, IppsFFTSpec_R_32f>;

    Ipp8u* workBuffer = nullptr;
    SpecComplex* specComplex = nullptr;
    SpecReal* specReal = nullptr;
};

#endif

//==============================================================================
// FFTW3 implementation
#if YUP_FFT_USING_FFTW3

template <typename SampleType>
class FFTW3Engine : public detail::FFTEngine<SampleType>
{
public:
    ~FFTW3Engine() override { this->cleanup(); }

    void initialize (int newFftSize) override
    {
        this->cleanup();

        this->fftSize = newFftSize;

        if constexpr (std::is_same_v<SampleType, double>)
        {
            tempComplexBuffer = static_cast<Complex*> (fftw_malloc (sizeof (Complex) * static_cast<size_t> (this->fftSize)));
            tempRealBuffer = static_cast<SampleType*> (fftw_malloc (sizeof (SampleType) * static_cast<size_t> (this->fftSize)));

            auto* complexData = tempComplexBuffer;
            auto* realData = tempRealBuffer;

            planComplexForward = fftw_plan_dft_1d (this->fftSize, complexData, complexData, FFTW_FORWARD, FFTW_ESTIMATE);
            planComplexInverse = fftw_plan_dft_1d (this->fftSize, complexData, complexData, FFTW_BACKWARD, FFTW_ESTIMATE);
            planRealForward = fftw_plan_dft_r2c_1d (this->fftSize, realData, complexData, FFTW_ESTIMATE);
            planRealInverse = fftw_plan_dft_c2r_1d (this->fftSize, complexData, realData, FFTW_ESTIMATE);
        }
        else
        {
            tempComplexBuffer = static_cast<Complex*> (fftwf_malloc (sizeof (Complex) * static_cast<size_t> (this->fftSize)));
            tempRealBuffer = static_cast<SampleType*> (fftwf_malloc (sizeof (SampleType) * static_cast<size_t> (this->fftSize)));

            auto* complexData = tempComplexBuffer;
            auto* realData = tempRealBuffer;

            planComplexForward = fftwf_plan_dft_1d (this->fftSize, complexData, complexData, FFTW_FORWARD, FFTW_ESTIMATE);
            planComplexInverse = fftwf_plan_dft_1d (this->fftSize, complexData, complexData, FFTW_BACKWARD, FFTW_ESTIMATE);
            planRealForward = fftwf_plan_dft_r2c_1d (this->fftSize, realData, complexData, FFTW_ESTIMATE);
            planRealInverse = fftwf_plan_dft_c2r_1d (this->fftSize, complexData, realData, FFTW_ESTIMATE);
        }
    }

    void cleanup() override
    {
        destroyPlan (planComplexForward);
        destroyPlan (planComplexInverse);
        destroyPlan (planRealForward);
        destroyPlan (planRealInverse);

        if (tempComplexBuffer != nullptr)
        {
            freeBuffer (tempComplexBuffer);
            tempComplexBuffer = nullptr;
        }

        if (tempRealBuffer != nullptr)
        {
            freeBuffer (tempRealBuffer);
            tempRealBuffer = nullptr;
        }
    }

    void performRealFFTForward (const SampleType* realInput, SampleType* complexOutput) override
    {
        std::copy_n (realInput, this->fftSize, tempRealBuffer);

        execute (planRealForward);

        const auto halfSize = this->fftSize / 2 + 1;
        for (int i = 0; i < halfSize; ++i)
        {
            complexOutput[i * 2] = tempComplexBuffer[i][0];     // real
            complexOutput[i * 2 + 1] = tempComplexBuffer[i][1]; // imag
        }
    }

    void performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput) override
    {
        // Convert interleaved to FFTW format
        const auto halfSize = this->fftSize / 2 + 1;
        for (int i = 0; i < halfSize; ++i)
        {
            tempComplexBuffer[i][0] = complexInput[i * 2];     // real
            tempComplexBuffer[i][1] = complexInput[i * 2 + 1]; // imag
        }

        execute (planRealInverse);

        std::copy_n (tempRealBuffer, this->fftSize, realOutput);
    }

    void performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput) override
    {
        std::copy_n (realInput, this->fftSize, tempRealBuffer);

        execute (planRealForward);

        const auto halfSize = this->fftSize / 2;
        packedOutput[0] = tempComplexBuffer[0][0];
        packedOutput[1] = tempComplexBuffer[halfSize][0];

        for (int i = 1; i < halfSize; ++i)
        {
            packedOutput[i * 2] = tempComplexBuffer[i][0];
            packedOutput[i * 2 + 1] = tempComplexBuffer[i][1];
        }
    }

    void performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput) override
    {
        const auto halfSize = this->fftSize / 2;
        tempComplexBuffer[0][0] = packedInput[0];
        tempComplexBuffer[0][1] = SampleType (0);
        tempComplexBuffer[halfSize][0] = packedInput[1];
        tempComplexBuffer[halfSize][1] = SampleType (0);

        for (int i = 1; i < halfSize; ++i)
        {
            tempComplexBuffer[i][0] = packedInput[i * 2];
            tempComplexBuffer[i][1] = packedInput[i * 2 + 1];
        }

        execute (planRealInverse);

        std::copy_n (tempRealBuffer, this->fftSize, realOutput);
    }

    void performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput) override
    {
        for (int i = 0; i < this->fftSize; ++i)
        {
            tempComplexBuffer[i][0] = complexInput[i * 2];     // real
            tempComplexBuffer[i][1] = complexInput[i * 2 + 1]; // imag
        }

        execute (planComplexForward);

        for (int i = 0; i < this->fftSize; ++i)
        {
            complexOutput[i * 2] = tempComplexBuffer[i][0];     // real
            complexOutput[i * 2 + 1] = tempComplexBuffer[i][1]; // imag
        }
    }

    void performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput) override
    {
        for (int i = 0; i < this->fftSize; ++i)
        {
            tempComplexBuffer[i][0] = complexInput[i * 2];     // real
            tempComplexBuffer[i][1] = complexInput[i * 2 + 1]; // imag
        }

        execute (planComplexInverse);

        for (int i = 0; i < this->fftSize; ++i)
        {
            complexOutput[i * 2] = tempComplexBuffer[i][0];     // real
            complexOutput[i * 2 + 1] = tempComplexBuffer[i][1]; // imag
        }
    }

    String getBackendName() const override { return "FFTW3"; }

private:
    using Complex = std::conditional_t<std::is_same_v<SampleType, double>, fftw_complex, fftwf_complex>;
    using Plan = std::conditional_t<std::is_same_v<SampleType, double>, fftw_plan, fftwf_plan>;

    void execute (Plan plan)
    {
        if constexpr (std::is_same_v<SampleType, double>)
            fftw_execute (plan);
        else
            fftwf_execute (plan);
    }

    void destroyPlan (Plan& plan)
    {
        if (plan == nullptr)
            return;

        if constexpr (std::is_same_v<SampleType, double>)
            fftw_destroy_plan (plan);
        else
            fftwf_destroy_plan (plan);

        plan = nullptr;
    }

    template <typename BufferType>
    void freeBuffer (BufferType*& buffer)
    {
        if constexpr (std::is_same_v<SampleType, double>)
            fftw_free (buffer);
        else
            fftwf_free (buffer);
    }

    Plan planComplexForward = nullptr;
    Plan planComplexInverse = nullptr;
    Plan planRealForward = nullptr;
    Plan planRealInverse = nullptr;
    Complex* tempComplexBuffer = nullptr;
    SampleType* tempRealBuffer = nullptr;
};

#endif

//==============================================================================
// Factory function to create appropriate implementation
template <typename SampleType>
std::unique_ptr<detail::FFTEngine<SampleType>> createFFTEngine()
{
#if YUP_FFT_USING_PFFFT
    return std::make_unique<PFFTEngine<SampleType>>();
#elif YUP_FFT_USING_VDSP
    return std::make_unique<VDSPEngine<SampleType>>();
#elif YUP_FFT_USING_IPP
    return std::make_unique<IPPEngine<SampleType>>();
#elif YUP_FFT_USING_FFTW3
    return std::make_unique<FFTW3Engine<SampleType>>();
#elif YUP_FFT_USING_OOURA
    return std::make_unique<OouraEngine<SampleType>>();
#else
    jassertfalse; // No FFT backend available
    return nullptr;
#endif
}

//==============================================================================
// Constructor implementations
template <typename SampleType>
FFTProcessor<SampleType>::FFTProcessor()
    : engine (createFFTEngine<SampleType>())
{
    setSize (512);
}

template <typename SampleType>
FFTProcessor<SampleType>::FFTProcessor (int fftSize)
    : engine (createFFTEngine<SampleType>())
{
    setSize (fftSize);
}

template <typename SampleType>
FFTProcessor<SampleType>::~FFTProcessor()
{
    if (engine)
        engine->cleanup();
}

template <typename SampleType>
FFTProcessor<SampleType>::FFTProcessor (FFTProcessor&& other) noexcept
    : fftSize (std::exchange (other.fftSize, 0))
    , scaling (other.scaling)
    , scalingFactor (other.scalingFactor)
    , engine (std::move (other.engine))
{
}

template <typename SampleType>
FFTProcessor<SampleType>& FFTProcessor<SampleType>::operator= (FFTProcessor&& other) noexcept
{
    if (this != &other)
    {
        if (engine)
            engine->cleanup();

        fftSize = std::exchange (other.fftSize, 0);
        scaling = other.scaling;
        scalingFactor = other.scalingFactor;
        engine = std::move (other.engine);
    }

    return *this;
}

//==============================================================================

template <typename SampleType>
void FFTProcessor<SampleType>::setScaling (FFTScaling newScaling) noexcept
{
    if (scaling != newScaling)
    {
        scaling = newScaling;

        updateScalingFactor();
    }
}

template <typename SampleType>
void FFTProcessor<SampleType>::setSize (int newSize)
{
    if (newSize < minFftSize || newSize > maxFftSize || ! isPowerOfTwo (newSize))
    {
        jassertfalse;
        if (fftSize > 0)
            return;

        newSize = 512;
    }

    if (newSize != fftSize)
    {
        fftSize = newSize;

        updateScalingFactor();

        if (engine)
            engine->initialize (fftSize);
    }
}

template <typename SampleType>
void FFTProcessor<SampleType>::performRealFFTForward (const SampleType* realInput, SampleType* complexOutput)
{
    jassert (realInput != nullptr && complexOutput != nullptr);
    jassert (engine != nullptr);

    engine->performRealFFTForward (realInput, complexOutput);

    applyScaling (complexOutput, fftSize * 2, true);
}

template <typename SampleType>
void FFTProcessor<SampleType>::performRealFFTInverse (const SampleType* complexInput, SampleType* realOutput)
{
    jassert (complexInput != nullptr && realOutput != nullptr);
    jassert (engine != nullptr);

    engine->performRealFFTInverse (complexInput, realOutput);

    applyScaling (realOutput, fftSize, false);
}

template <typename SampleType>
void FFTProcessor<SampleType>::performRealFFTForwardPacked (const SampleType* realInput, SampleType* packedOutput)
{
    jassert (realInput != nullptr && packedOutput != nullptr);
    jassert (engine != nullptr);

    engine->performRealFFTForwardPacked (realInput, packedOutput);

    applyScaling (packedOutput, fftSize, true);
}

template <typename SampleType>
void FFTProcessor<SampleType>::performRealFFTInversePacked (const SampleType* packedInput, SampleType* realOutput)
{
    jassert (packedInput != nullptr && realOutput != nullptr);
    jassert (engine != nullptr);

    engine->performRealFFTInversePacked (packedInput, realOutput);

    applyScaling (realOutput, fftSize, false);
}

template <typename SampleType>
void FFTProcessor<SampleType>::performComplexFFTForward (const SampleType* complexInput, SampleType* complexOutput)
{
    jassert (complexInput != nullptr && complexOutput != nullptr);
    jassert (engine != nullptr);

    engine->performComplexFFTForward (complexInput, complexOutput);

    applyScaling (complexOutput, fftSize * 2, true);
}

template <typename SampleType>
void FFTProcessor<SampleType>::performComplexFFTInverse (const SampleType* complexInput, SampleType* complexOutput)
{
    jassert (complexInput != nullptr && complexOutput != nullptr);
    jassert (engine != nullptr);

    engine->performComplexFFTInverse (complexInput, complexOutput);

    applyScaling (complexOutput, fftSize * 2, false);
}

template <typename SampleType>
String FFTProcessor<SampleType>::getBackendName() const
{
    return engine != nullptr ? engine->getBackendName() : "Unknown";
}

//==============================================================================

template <typename SampleType>
void FFTProcessor<SampleType>::updateScalingFactor()
{
    if (scaling == FFTScaling::unitary)
        scalingFactor = SampleType (1) / std::sqrt (static_cast<SampleType> (fftSize));

    else if (scaling == FFTScaling::asymmetric)
        scalingFactor = SampleType (1) / static_cast<SampleType> (fftSize);

    else
        scalingFactor = SampleType (1);
}

template <typename SampleType>
void FFTProcessor<SampleType>::applyScaling (SampleType* data, int numElements, bool isForward) const
{
    if (scaling == FFTScaling::none || (scaling == FFTScaling::asymmetric && ! isForward))
        return;

    FloatVectorOperationsBase<SampleType, int>::multiply (data, scalingFactor, numElements);
}

//==============================================================================

template class FFTProcessor<float>;
template class FFTProcessor<double>;

} // namespace yup

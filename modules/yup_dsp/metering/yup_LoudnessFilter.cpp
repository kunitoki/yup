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
LoudnessFilter::LoudnessFilter()
{
    updateCoefficients();
}

LoudnessFilter::~LoudnessFilter()
{
}

//==============================================================================
void LoudnessFilter::prepare (double newSampleRate, int maxBlockSize)
{
    ignoreUnused (maxBlockSize);

    if (newSampleRate > 0.0)
    {
        if (newSampleRate != sampleRate)
        {
            sampleRate = newSampleRate;
            updateCoefficients();
        }
    }

    reset();
}

void LoudnessFilter::reset() noexcept
{
    preFilter.reset();
    highpassFilter.reset();
}

//==============================================================================
float LoudnessFilter::processSample (float sample) noexcept
{
    return static_cast<float> (highpassFilter.processSample (preFilter.processSample (sample)));
}

void LoudnessFilter::processBlock (float* samples, int numSamples) noexcept
{
    jassert (samples != nullptr || numSamples == 0);
    jassert (numSamples >= 0);
    if (samples == nullptr)
        return;

    // Process through filter cascade
    for (int i = 0; i < numSamples; ++i)
        samples[i] = processSample (samples[i]);
}

//==============================================================================
void LoudnessFilter::calculatePreFilterCoefficients (double sampleRate,
                                                     double& b0,
                                                     double& b1,
                                                     double& b2,
                                                     double& a0,
                                                     double& a1,
                                                     double& a2)
{
    // Prototype fitted to the BS.1770 reference biquad at 48 kHz.
    constexpr double fc = 1681.974450955533;
    constexpr double gainDb = 3.999843853973347;
    constexpr double Q = 0.7071752369554196;

    const double K = std::tan (MathConstants<double>::pi * fc / sampleRate);
    const double V = std::pow (10.0, gainDb / 20.0);
    const double midGain = std::pow (V, 0.4996667741545416);
    const double norm = 1.0 / (1.0 + K / Q + K * K);

    // High-shelf biquad coefficients
    b0 = (V + midGain * K / Q + K * K) * norm;
    b1 = 2.0 * (K * K - V) * norm;
    b2 = (V - midGain * K / Q + K * K) * norm;
    a0 = 1.0;
    a1 = 2.0 * (K * K - 1.0) * norm;
    a2 = (1.0 - K / Q + K * K) * norm;
}

void LoudnessFilter::calculateHighpassCoefficients (double sampleRate,
                                                    double& b0,
                                                    double& b1,
                                                    double& b2,
                                                    double& a0,
                                                    double& a1,
                                                    double& a2)
{
    constexpr double fc = 38.13547087602444;
    constexpr double Q = 0.5003270373238773;

    const double K = std::tan (MathConstants<double>::pi * fc / sampleRate);
    const double norm = 1.0 / (1.0 + K / Q + K * K);

    // BS.1770 keeps the RLB numerator unscaled at every sample rate.
    b0 = 1.0;
    b1 = -2.0;
    b2 = 1.0;
    a0 = 1.0;
    a1 = 2.0 * (K * K - 1.0) * norm;
    a2 = (1.0 - K / Q + K * K) * norm;
}

//==============================================================================
void LoudnessFilter::updateCoefficients()
{
    // Calculate and set pre-filter coefficients
    double b0_pre, b1_pre, b2_pre, a0_pre, a1_pre, a2_pre;
    calculatePreFilterCoefficients (sampleRate, b0_pre, b1_pre, b2_pre, a0_pre, a1_pre, a2_pre);

    BiquadCoefficients<double> preCoeffs (b0_pre, b1_pre, b2_pre, a0_pre, a1_pre, a2_pre);
    preFilter.setCoefficients (preCoeffs);

    // Calculate and set highpass filter coefficients
    double b0_hp, b1_hp, b2_hp, a0_hp, a1_hp, a2_hp;
    calculateHighpassCoefficients (sampleRate, b0_hp, b1_hp, b2_hp, a0_hp, a1_hp, a2_hp);

    BiquadCoefficients<double> hpCoeffs (b0_hp, b1_hp, b2_hp, a0_hp, a1_hp, a2_hp);
    highpassFilter.setCoefficients (hpCoeffs);
}

} // namespace yup

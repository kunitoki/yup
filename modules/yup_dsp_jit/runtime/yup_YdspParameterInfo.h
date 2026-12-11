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
/** Metadata of one patch parameter, for building host UIs.

    Populated from the patch's `input parameter` endpoints: the qualified name
    (graph-level name, or "node.param"), the annotation style `[[ name: ... ]]`
    display name (falling back to the endpoint name), the value type, the
    declared default value (`input parameter float x = default`), and the
    `[[ min: ... ]]` / `[[ max: ... ]]` annotation bounds (falling back to
    `0` and `1` when not annotated).

    A parameter annotated `[[ values: { "a", "b", ... } ]]` is discrete: the
    annotation's labels are exposed in `discreteValues`, evenly spaced over
    [minValue, maxValue] (label i sits at minValue + i * step, with
    step = (maxValue - minValue) / (count - 1)). Hosts should snap the control
    to those steps and show the matching label instead of the raw number.

    `unit`, `stepSize` and `style` surface the optional `[[ unit: ... ]]`,
    `[[ step: ... ]]` and `[[ style: ... ]]` annotations verbatim, for a host UI
    to use as it sees fit (e.g. a unit suffix, a slider increment, or a hint
    about which control to render). All three are empty/zero when absent.

    `midValue` carries the optional `[[ mid: ... ]]` annotation: the value that
    should sit at the middle of a host slider's travel, so a UI can derive a
    logarithmic skew factor for the control. It is `std::nullopt` when absent.
    `bipolar` carries the optional `[[ bipolar: true ]]` annotation (default
    `false`), marking a parameter whose range is centered on zero.
*/
struct YdspParameterInfo
{
    String name;        // qualified name ("node.param" or graph-level "param")
    String displayName; // [[ name: "..." ]] annotation, else the endpoint name
    YdspElementType type = YdspElementType::float32;
    double defaultValue = 0.0;
    double minValue = 0.0;
    double maxValue = 1.0;
    StringArray discreteValues; // [[ values: "a", "b", ... ]] labels; empty for continuous parameters

    String unit;           // [[ unit: "..." ]] annotation (e.g. "Hz", "dB"), else empty
    double stepSize = 0.0; // [[ step: ... ]] annotation (UI increment), else 0 (continuous)
    String style;          // [[ style: "..." ]] annotation (host-defined control hint), else empty

    std::optional<double> midValue; // [[ mid: ... ]] annotation (slider midpoint for skew), else std::nullopt
    bool bipolar = false;           // [[ bipolar: true ]] annotation (range centered on zero), else false

    /** Returns true if this parameter carries a [[ values ]] annotation. */
    bool isDiscrete() const noexcept { return discreteValues.size() >= 2; }

    /** Returns the label for the discrete position closest to `value`, or an
        empty string when this parameter is not discrete. */
    String labelForValue (double value) const
    {
        if (! isDiscrete())
            return {};

        const auto count = discreteValues.size();
        const auto step = (maxValue - minValue) / static_cast<double> (count - 1);
        if (! (std::abs (step) > 0.0))
            return discreteValues[0];

        auto index = static_cast<int> (std::lround ((value - minValue) / step));

        return discreteValues[std::clamp (index, 0, static_cast<int> (count) - 1)];
    }
};

} // namespace yup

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

#include <yup_dsp_jit/yup_dsp_jit.h>
#include <yup_gui_markup/yup_gui_markup.h>
#include <yup_gui_widgets/yup_gui_widgets.h>

class YdspPanel final : private yup::DataTree::Listener
{
public:
    explicit YdspPanel (std::shared_ptr<yup::YdspAudioGraph> source)
        : graph (std::move (source))
    {
    }

    ~YdspPanel() override
    {
        params.removeListener (this);
    }

    yup::Result load (const yup::File& file)
    {
        auto& document = view.getDocument();
        document.setModel ("params", provider);
        document.setModel ("display", displayProvider);
        document.setInitializer<yup::Slider> ([this] (yup::Slider&) { ++controlCount; });

        for (int i = 0; i < graph->getParameterCount(); ++i)
        {
            const auto& info = graph->getParameterInfo (i);
            const auto slot = graph->getParameterSlot (info.name);
            const auto id = info.name.replaceCharacter ('.', '_');
            if (slot < 0 || info.type != yup::YdspElementType::float32 || params.hasProperty (id))
                return yup::Result::fail ("Unsupported panel parameter: " + info.name);

            const auto value = graph->getParameterBySlot (slot);
            bindings.push_back ({ id, slot, value });
            params.beginTransaction().setProperty (id, value);
            display.beginTransaction().setProperty (id, format (info, value));
            document.setInitializer<yup::Slider> (id, [&info] (yup::Slider& slider)
            {
                const auto step = info.isDiscrete() ? (info.maxValue - info.minValue) / (info.discreteValues.size() - 1)
                                                    : info.stepSize;
                slider.setRange (info.minValue, info.maxValue, step);
                if (info.midValue && ! info.isDiscrete())
                    slider.setSkewFactorFromMidpoint (*info.midValue);

                slider.setDefaultValue (info.defaultValue);
                slider.setClickingGrabFocus (false);
            });
        }

        if (auto result = view.getLoader().loadFile (file); result.failed())
            return result;

        if (! document.getDiagnostics().empty())
            return yup::Result::fail (yup::DataTreeDiagnostic::join (document.getDiagnostics(), "\n"));

        if (controlCount != graph->getParameterCount())
            return yup::Result::fail ("Panel control count differs from the edited patch");

        for (const auto& binding : bindings)
            if (document.findById<yup::Slider> (binding.id.toString()) == nullptr)
                return yup::Result::fail ("Panel has no control for " + binding.id.toString());

        params.addListener (this);
        return yup::Result::ok();
    }

    void refresh()
    {
        for (auto& binding : bindings)
        {
            const auto value = graph->getParameterBySlot (binding.slot);
            if (value != binding.snapshot)
            {
                binding.snapshot = value;
                const yup::ScopedValueSetter<bool> updating (readingGraph, true);
                params.beginTransaction().setProperty (binding.id, value);
            }
        }
    }

    yup::YuiView& getView() { return view; }

private:
    struct Binding
    {
        yup::Identifier id;
        int slot;
        float snapshot;
    };

    static yup::String format (const yup::YdspParameterInfo& info, double value)
    {
        if (info.isDiscrete())
            return info.labelForValue (value);

        if (info.unit == "s" && value < 1.0)
            return yup::String (value * 1000.0, 1) + " ms";

        const int places = info.stepSize >= 1.0 || std::abs (value) >= 100 ? 0 : 2;
        return yup::String (value, places) + (info.unit.isEmpty() ? "" : " " + info.unit);
    }

    void propertyChanged (yup::DataTree& tree, const yup::Identifier& id) override
    {
        for (size_t i = 0; i < bindings.size(); ++i)
        {
            if (bindings[i].id != id)
                continue;

            const auto value = static_cast<float> (tree.getProperty (id));
            if (! readingGraph)
                graph->setParameterBySlot (bindings[i].slot, value);

            display.beginTransaction().setProperty (id, format (graph->getParameterInfo (static_cast<int> (i)), value));
            break;
        }
    }

    std::shared_ptr<yup::YdspAudioGraph> graph;
    std::vector<Binding> bindings;
    int controlCount = 0;
    bool readingGraph = false;
    yup::DataTree params { "params" }, display { "display" };
    yup::DataTreeBindingProvider provider { params }, displayProvider { display };
    yup::YuiView view { "patch" };
};

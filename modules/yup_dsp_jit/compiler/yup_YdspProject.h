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
/** A YAML .ydsp-project manifest, loaded on the control thread.

    Version 1 requires formatVersion: 1, a nonempty sources list and a main
    processor or graph name. Source paths resolve relative to the manifest.
    Optional string metadata includes id, name, version, description,
    manufacturer, author, license and category; isInstrument is a boolean.
    The optional samples list contains mappings such as
    `{slot: 0, path: audio/kick.wav}`. Slots must be unique and contiguous
    from zero. Use manifest-relative paths with forward slashes and no
    empty, `.` or `..` components. The host chooses the decoder.

    Files retain separate scopes. References between files require explicit
    imports, which resolve relative to the importing file. Every imported
    source must be listed in the manifest.
*/
class YUP_API YdspProject
{
public:
    /** A sample to decode on the control thread and bind with YdspAudioGraph::bindSample(). */
    struct SampleResource
    {
        int slot = 0; ///< Zero-based binding slot.
        String path;  ///< Relative path as declared in the manifest.
        File file;    ///< Path resolved against the manifest directory, not checked for existence.
    };

    /** Parses a manifest. projectFile identifies its path and base directory.
        Errors include source excerpts in diagnostics; no source or sample files are read. */
    static ResultValue<YdspProject> parse (StringRef text, const File& projectFile, YdspDiagnostics& diagnostics);

    /** Reads and validates a manifest from disk. Does not compile DSP code. */
    static ResultValue<YdspProject> load (const File& projectFile, YdspDiagnostics& diagnostics);

    /** Returns the manifest file, used to resolve relative source paths. */
    const File& getFile() const noexcept { return file; }

    /** Returns the declared source paths in manifest order. */
    const StringArray& getSources() const noexcept { return sources; }

    /** Returns sample declarations in binding order, or an empty list if omitted. */
    const std::vector<SampleResource>& getSamples() const noexcept { return samples; }

    /** Returns the default entry-point name, before any host override. */
    const String& getMain() const noexcept { return main; }

    /** Returns all validated manifest properties, including patch metadata. */
    const var& getMetadata() const noexcept { return metadata; }

private:
    friend class YdspBundle;
    static ResultValue<std::vector<String>> samplePaths (const var& metadata);

    File file;
    StringArray sources;
    std::vector<SampleResource> samples;
    String main;
    var metadata;
};

} // namespace yup

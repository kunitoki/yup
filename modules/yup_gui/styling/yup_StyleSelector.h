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
/**
    A compiled stylesheet selector, matched against live components.

    A selector is made of compounds, each telling what a component is (`Slider`, `*`, `.class`,
    `#id`, `:hover`, `[property]`, `[property=value]`, `[width>600]`), where it is among the children
    of its parent (`:first-child`, `:last-child`, `:only-child`, `:nth-child(2n+1)`,
    `:nth-last-child(2)`) and what it is not (`:not(.muted)`, `:not(:hover, :pressed)`), joined
    by combinators telling how the components are related: a space for a descendant, `>` for a
    child, `+` for the next sibling and `~` for a later one.

    Specificity follows CSS too: ids count 10000, classes, attributes and pseudo-classes 100,
    and types 1, so more specific rules win inside a StyleSheet. A `:not()` counts as the most
    specific of what it holds.

    @code
    const auto selector = StyleSelector::parse (".panel > Slider:hover");
    if (selector.wasOk() && selector.getReference().matches (slider, &root))
        ...

    const auto list = StyleSelector::parseList ("TextButton, ComboBox:open");
    @endcode

    @see StyleSheet, StyleContext

    @tags{UI}
*/
class YUP_API StyleSelector
{
public:
    //==============================================================================
    /** Creates an empty selector that matches nothing. */
    StyleSelector() = default;

    //==============================================================================
    /** Parses a single selector.

        @param text The selector text.

        @returns The compiled selector, or a failure describing the syntax error.
    */
    static ResultValue<StyleSelector> parse (const String& text);

    /** Parses a comma-separated list of one or more selectors.

        Commas inside attribute brackets (`[text="a, b"]`), parentheses (`:not(.a, .b)`) and quoted strings are preserved,
        and each selector in the list is compiled independently with its own specificity.

        @param text The selector or comma-separated selector list text.

        @returns The compiled selectors in source order, or a failure describing the syntax error.
    */
    static ResultValue<std::vector<StyleSelector>> parseList (const String& text);

    /** Returns the pseudo-classes every component has, such as `hover` and `disabled`, with `root`,
        those telling where a component is among its siblings, such as `first-child`, and `not`,
        for a tool to list them. A selector also takes the state properties of a type as
        pseudo-classes, such as the `checked` of a ToggleButton.
    */
    static StringArray getPseudoClassNames();

    //==============================================================================
    /** Returns true when this selector matches a component.

        @param component      The component to match.
        @param styleRoot      The component the stylesheet is attached to, matched by `:root`,
                              and the point where the ancestor walk stops. May be nullptr.
        @param parentOverride Optional logical parent used for combinator matching on @p component
                              instead of @ref Component::getParentComponent (for transient popups).
    */
    bool matches (const Component& component,
                  const Component* styleRoot = nullptr,
                  const Component* parentOverride = nullptr) const;

    //==============================================================================
    /** Returns the CSS specificity of this selector. */
    int getSpecificity() const noexcept { return specificity; }

    /** Returns true when the selector matches nothing. */
    bool isEmpty() const noexcept { return compounds.empty(); }

    /** Returns the property names the selector reads, so a change can trigger a restyle.

        These are the attribute selector names and the state pseudo-classes that are not
        tracked by the core (`:checked`, `:dragging`, ...).
    */
    const Array<Identifier>& getReferencedProperties() const noexcept { return referencedProperties; }

    /** Returns true when a change of a property on a component can change which of its descendants
        the selector matches.

        A pseudo-class of the last compound is read on the component the selector matches, so a
        change of that state concerns the component alone, as the hover of `Slider:hover`. The
        pseudo-classes and the id of a compound before a space or a `>` select the descendants of the
        component having them, as the hover of `.row:hover .icon`, and so does an attribute of any
        compound, whose value a component can take from a parent. Before a `+` or a `~` they select
        the siblings after the component instead (see @ref selectsSiblingsBy).

        @param name A property name, among those @ref getReferencedProperties returns.
    */
    bool selectsDescendantsBy (const Identifier& name) const;

    /** Returns true when a change of a property on a component can change which of the siblings
        after it, and of their descendants, the selector matches: the property is read by a compound
        before a `+` or a `~`, as the `checked` of `ToggleButton:checked + Label`.

        @param name A property name, among those @ref getReferencedProperties returns.
    */
    bool selectsSiblingsBy (const Identifier& name) const;

    /** Returns true when the selector has a `+` or a `~`, so what a component is can change which of
        the siblings after it the selector matches.
    */
    bool hasSiblingCombinators() const noexcept { return readsSiblings; }

    /** Returns true when the selector reads where a component is among the children of its parent,
        with `:first-child`, `:nth-child()` and the like, or with a `+` or a `~`: adding, removing or
        moving a child can then change which of the children the selector matches.
    */
    bool dependsOnSiblingOrder() const noexcept { return readsSiblings || readsPositions; }

    //==============================================================================
    /** Returns the id a component must have for the selector to match it, as its last compound
        requires it, or an empty string when it requires none.
    */
    String getSubjectId() const;

    /** Returns the classes a component must have for the selector to match it, as its last compound
        requires them.
    */
    Array<Identifier> getSubjectClasses() const;

    /** Returns the type a component must be of, or derive from, for the selector to match it, as
        its last compound requires it, or an invalid name when it requires none.
    */
    Identifier getSubjectType() const;

    //==============================================================================
    /** Returns the selector text it was parsed from. */
    const String& toString() const noexcept { return source; }

private:
    //==============================================================================
    enum class AttributeOperator
    {
        exists,
        equals,
        notEquals,
        less,
        lessOrEqual,
        greater,
        greaterOrEqual
    };

    struct Attribute
    {
        Identifier name;
        String value;
        AttributeOperator op = AttributeOperator::exists;
    };

    enum class Combinator
    {
        descendant,
        child,
        nextSibling,
        laterSibling
    };

    /** Where a component is among the children of its parent: one of the places `step * n + offset`, counted from
        one, from the first child or from the last. */
    struct Position
    {
        int step = 0;
        int offset = 1;
        bool fromEnd = false;

        bool matches (const Component& component) const;
    };

    enum class PseudoKind
    {
        hovered,
        pressed,
        focused,
        focusWithin,
        disabled,
        enabled,
        stateProperty
    };

    struct PseudoClass
    {
        PseudoKind kind = PseudoKind::stateProperty;
        Identifier property;
    };

    struct PseudoEntry
    {
        const char* name;
        PseudoKind kind;
        const char* watchedProperty;
    };

    static Span<const PseudoEntry> getBuiltinPseudos() noexcept;

    struct Compound
    {
        Identifier type;
        String id;
        Array<Identifier> classes;
        std::vector<PseudoClass> pseudoClasses;
        std::vector<Attribute> attributes;
        std::vector<Position> positions;
        std::vector<Compound> negations;
        Combinator combinatorToPrevious = Combinator::descendant;
        bool isRoot = false;
        bool isUniversal = false;

        bool matches (const Component& component, const Component* styleRoot) const;
        bool reads (const Identifier& name, bool attributesOnly) const;
    };

    Result parseCompound (String::CharPointerType& position, Compound& compound, int& compoundSpecificity);
    Result parsePseudoClass (String::CharPointerType& position, Compound& compound, int& compoundSpecificity);
    Result parseAttribute (String::CharPointerType& position, Compound& compound);
    Result fail (const String& message) const;

    bool matchesFrom (const Component& component,
                      int compoundIndex,
                      const Component* styleRoot,
                      const Component* parentOverride) const;

    std::vector<Compound> compounds;
    Array<Identifier> referencedProperties;
    String source;
    int specificity = 0;
    bool readsSiblings = false;
    bool readsPositions = false;
};

} // namespace yup

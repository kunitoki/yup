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
    The base of the components that lay their children out with a layout algorithm.

    A layout component positions its visible children whenever it is resized, its children change,
    a child's layout item property changes, or a stylesheet restyles it. Subclasses implement
    @ref performLayout and read each child's layout item properties (`flexGrow`, `margin`,
    `gridArea`, ...) through the helpers here. A @ref ScopedLayoutBatch makes many such changes
    cost one layout.

    Its own properties are `padding`, the space kept inside its bounds, `gap`, the space kept
    between the children, and `fitContent`, which sizes it to its children.

    @see FlexBoxComponent, GridComponent, StackComponent

    @tags{GUI}
*/
class YUP_API LayoutComponent : public Component
{
public:
    //==============================================================================
    /** The names of the layout properties, those of the containers and those of their items. */
    struct YUP_API Properties
    {
        //! Container properties
        static const Identifier paddingId;
        static const Identifier gapId;
        static const Identifier fitContentId;
        static const Identifier fitWidthId;
        static const Identifier fitHeightId;
        static const Identifier directionId;
        static const Identifier wrapId;
        static const Identifier justifyId;
        static const Identifier alignId;
        static const Identifier columnsId;
        static const Identifier rowsId;
        static const Identifier areasId;

        //! Item properties
        static const Identifier flexGrowId;
        static const Identifier flexShrinkId;
        static const Identifier flexBasisId;
        static const Identifier orderId;
        static const Identifier alignSelfId;
        static const Identifier justifySelfId;
        static const Identifier marginId;
        static const Identifier preferredWidthId;
        static const Identifier preferredHeightId;
        static const Identifier minWidthId;
        static const Identifier maxWidthId;
        static const Identifier minHeightId;
        static const Identifier maxHeightId;
        static const Identifier gridAreaId;
        static const Identifier gridColumnId;
        static const Identifier gridRowId;
        static const Identifier gridColumnSpanId;
        static const Identifier gridRowSpanId;
    };

    //==============================================================================
    /** Creates a layout component. */
    LayoutComponent()
    {
        setOpaque (false);
    }

    /** Creates a layout component with an identifier. */
    explicit LayoutComponent (StringRef componentID)
        : Component (componentID)
    {
        setOpaque (false);
    }

    //==============================================================================
    /** Sets the space kept inside the bounds of the container, in pixels. */
    void setPadding (const EdgeSpacing<float>& newPadding);

    /** Returns the space kept inside the bounds of the container. */
    EdgeSpacing<float> getPadding() const;

    /** Sets the space kept between the children, in pixels. */
    void setGap (float newGap);

    /** Returns the space kept between the children. */
    float getGap() const;

    /** Makes the container as large as its children need, plus its padding.

        The container measures its visible children, each at its preferred size or, without one, at
        the size of its content (see Component::getContentSize) or else its current size, with
        their margins and the gap, and sets the result as its own
        `preferredWidth` and `preferredHeight`, which the layout it is in then gives it. Fitting
        containers inside one another measure from the innermost out.

        A FlexBoxComponent measures its children as one line and a StackComponent takes the largest
        of them. A GridComponent keeps its size.

        @see setFitAxes
    */
    void setFitContent (bool shouldFitContent);

    /** Returns true when the container sizes itself to its children. */
    bool getFitContent() const;

    /** Sets which of its sizes a fitting container fits, both by default: the other one keeps the
        preferred size it was given.
    */
    void setFitAxes (bool shouldFitWidth, bool shouldFitHeight);

    //==============================================================================
    /** Lays the children out again. Called automatically when anything affecting the layout changes.

        While a ScopedLayoutBatch exists the layout is done when it ends.
    */
    void updateLayout();

    //==============================================================================
    /** Holds layouts back while it exists, so that many changes cost one layout.

        A layout component lays its children out at each change: a child added or removed, a
        new size, a layout property. Adding a thousand children one by one lays them out a
        thousand times, each time over more of them. While a batch exists the layout components
        only take note of the changes, and each is laid out once when the batch ends, or when
        the last one ends if there are several. Until then the children keep the bounds they had.

        @code
        {
            const LayoutComponent::ScopedLayoutBatch batch;

            for (auto& row : rows)
                column.addAndMakeVisible (*row);
        }
        @endcode

        Loading a `.yui` document and applying a stylesheet already do this. A batch holds back
        the layout components used on the thread it is made on.
    */
    class YUP_API ScopedLayoutBatch
    {
    public:
        /** Starts holding the layouts back. */
        ScopedLayoutBatch();

        /** Lays out the components that changed, once this is the last batch to end. */
        ~ScopedLayoutBatch();

    private:
        YUP_DECLARE_NON_COPYABLE (ScopedLayoutBatch)
    };

    //==============================================================================
    /** Returns the static type info describing the Layout type. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

    /** @internal */
    void resized() override;

    /** @internal */
    void childrenChanged() override;

    /** @internal */
    void childLayoutChanged (Component& child) override;

    /** @internal */
    void layoutPropertyChanged() override;

    //==============================================================================
    /** Converts a number, an array of 4 edges, or a string of 1, 2 or 4 values in CSS order, into an edge spacing. */
    static EdgeSpacing<float> parseSpacing (const var& value);

protected:
    //==============================================================================
    /** Positions the children inside @p area, the bounds of the container minus its padding. */
    virtual void performLayout (Rectangle<float> area) = 0;

    //==============================================================================
    /** Returns the visible children, in the order they must be laid out in. */
    std::vector<Component*> getLayoutChildren() const;

    /** Reads a layout item property of a child as a number. */
    static float getItemNumber (const Component& child, const Identifier& name);

    /** Reads a layout item property of a child as an integer. */
    static int getItemInteger (const Component& child, const Identifier& name);

    /** Reads a layout item property of a child as a string. */
    static String getItemString (const Component& child, const Identifier& name);

    /** Reads the `margin` property of a child. */
    static EdgeSpacing<float> getItemMargin (const Component& child);

    /** Populates the shared sizing and margin fields of a layout item from @p child. */
    template <class Item>
    static void readItemSizing (Item& item, const Component& child)
    {
        item.width = getItemNumber (child, Properties::preferredWidthId);
        item.height = getItemNumber (child, Properties::preferredHeightId);
        item.margin = getItemMargin (child);

        if constexpr (requires { item.minWidth; })
        {
            item.minWidth = getItemNumber (child, Properties::minWidthId);
            item.maxWidth = getItemNumber (child, Properties::maxWidthId);
            item.minHeight = getItemNumber (child, Properties::minHeightId);
            item.maxHeight = getItemNumber (child, Properties::maxHeightId);
        }
    }

    /** Splits a track or area list on whitespace and commas. */
    static StringArray splitTokens (const String& text);

    //==============================================================================
    /** Returns the size the children need, without the padding, or nothing for a container that
        can't tell it, which then keeps its size when it is asked to fit its content.
    */
    virtual std::optional<Size<float>> measureContent() const { return std::nullopt; }

    /** Returns the size a child takes when its container is measured: its preferred size or,
        without one, the size of its content or else its current size, with its margins.
    */
    static Size<float> getMeasuredItemSize (const Component& child);

private:
    void fitToContent();

    bool isPerformingLayout = false;
    bool isLayoutPending = false;
    bool isLayoutHeld = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LayoutComponent)
};

} // namespace yup

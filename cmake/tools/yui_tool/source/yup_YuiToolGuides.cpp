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


#include "yup_YuiToolGuides.h"
#include "yup_YuiToolView.h"

#if YUP_MODULE_AVAILABLE_yup_renderer
#include <yup_renderer/yup_renderer.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <optional>
#include <utility>

using namespace yup;

namespace
{

const Color boundsColor (0xff3794ff);
const Color distanceColor (0xffffa500);

// The components of an interface written at a place of the file it was loaded from, which are many for what a
// component declared in the file holds: one for each time it is used
void collectWrittenAt (YuiDocument& document, Component& component, YuiToolPlace place, std::vector<WeakReference<Component>>& found)
{
    const auto sourceMap = document.getSourceMap();

    if (const auto element = document.getBuilder().findElementFor (&component); element.isValid() && sourceMap != nullptr)
    {
        DataTreeDiagnostic probe;
        probe.element = element;

        const auto located = sourceMap->locate (probe);

        if (located.source.isEmpty() && located.line == place.line && located.column == place.column)
            found.emplace_back (&component);
    }

    for (int index = 0; index < component.getNumChildComponents(); ++index)
        collectWrittenAt (document, *component.getChildComponent (index), place, found);
}

bool isInside (const Component& component, const Component& root)
{
    for (const auto* held = &component; held != nullptr; held = held->getParentComponent())
        if (held == &root)
            return true;

    return false;
}

String describeLength (float length)
{
    return std::abs (length - std::round (length)) < 0.05f ? String (roundToInt (length)) : String (length, 1);
}

// What outlines a component where a scene shows it, in the guides
struct SceneOutline
{
    Path lines;            // Empty when nothing of it shows
    String name;           // The part of a model a node is bound to, which a node is told by when it has one
    String size;           // Its size, as it is told after its name
    Rectangle<float> area; // The one of the scene, which the lines stay in
};

// What shows a component in place of its layout, as a part of a scene shows the components written inside it on its mesh,
// or nullptr for a component its layout places
Component* findCompositor (Component& component, const Component& root)
{
    for (auto* held = &component; held != nullptr && held != &root; held = held->getParentComponent())
        if (held->isManuallyComposited())
            return held->getParentComponent();

    return nullptr;
}

// Where an interface shows a point of one of its components, or nothing for a point that what shows the component does not
std::optional<Point<float>> findShownPoint (const Component& component, const Component& root, Point<float> point)
{
    std::optional<Point<float>> shown = point;

    for (const auto* held = &component; shown.has_value() && held != nullptr && held != &root; held = held->getParentComponent())
        shown = held->getParentPointFromLocal (*shown);

    return shown;
}

// The bounds of a component as its compositor shows them: a mesh may bend its sides, and show only a part of them
SceneOutline findShownOutline (const Component& component, const Component& compositor, const Component& root, Point<float> origin)
{
    constexpr int steps = 8;

    const auto bounds = component.getLocalBounds();
    const Point<float> corners[] { bounds.getTopLeft(), bounds.getTopRight(), bounds.getBottomRight(), bounds.getBottomLeft() };
    SceneOutline outline;

    for (size_t side = 0; side < std::size (corners); ++side)
    {
        const auto& end = corners[(side + 1) % std::size (corners)];
        std::optional<Point<float>> last;

        for (int step = 0; step <= steps; ++step)
        {
            const auto shown = findShownPoint (component, root, corners[side].lerp (end, static_cast<float> (step) / steps));

            if (shown.has_value() && last.has_value())
                outline.lines.addLine (*last - origin, *shown - origin);

            last = shown;
        }
    }

    outline.size = describeLength (bounds.getWidth()) + " x " + describeLength (bounds.getHeight());
    outline.area = compositor.getLocalBounds().translated (findYuiToolOrigin (compositor, root) - origin);

    return outline;
}

#if YUP_MODULE_AVAILABLE_yup_renderer

// Where the area a scene takes shows a point of its clip space
Point<float> findClipPoint (const std::array<float, 4>& clip, const Rectangle<float>& area)
{
    return { area.getX() + (clip[0] / clip[3] + 1.0f) * 0.5f * area.getWidth(),
             area.getY() + (1.0f - clip[1] / clip[3]) * 0.5f * area.getHeight() };
}

// A part of a scene where the scene shows it: the box around the meshes it draws with the parts inside it, the one
// SceneRenderer::setBoundsOverlay() outlines, or a cross where it is for a part drawing none, as a light
SceneOutline findNodeOutline (const Entity& entity, const SceneComponent& view, const Rectangle<float>& area, float pixel)
{
    SceneOutline outline;
    outline.area = area;

    if (! entity.isValid())
        return outline;

    const auto toClip = view.getViewProjection();
    const auto box = entity.computeWorldBounds();

    if (box.isEmpty())
    {
        const auto place = entity.getWorldMatrix().transformPoint (Vector3<float>());
        const auto clip = toClip.transformPoint4 (place.getX(), place.getY(), place.getZ(), 1.0f);

        if (clip[3] > 0.0f)
        {
            const auto center = findClipPoint (clip, area);
            const auto reach = 5.0f * pixel;

            outline.lines.addLine (center.translated (-reach, 0.0f), center.translated (reach, 0.0f));
            outline.lines.addLine (center.translated (0.0f, -reach), center.translated (0.0f, reach));
        }

        return outline;
    }

    std::array<std::array<float, 4>, 8> corners;
    auto farthest = 0.0f;

    for (size_t index = 0; index < corners.size(); ++index)
    {
        const auto corner = box.getCorner (static_cast<int> (index));

        corners[index] = toClip.transformPoint4 (corner.getX(), corner.getY(), corner.getZ(), 1.0f);
        farthest = jmax (farthest, corners[index][3]);
    }

    // An edge joins two corners that differ along one axis. It is cut short of the camera, where it would be shown
    // without end, and left out behind it
    const auto nearest = farthest * 0.01f;

    for (size_t index = 0; index < corners.size(); ++index)
    {
        for (size_t axis = 1; axis < corners.size(); axis <<= 1)
        {
            if ((index & axis) != 0)
                continue;

            auto from = corners[index];
            auto to = corners[index | axis];

            if (from[3] < to[3])
                std::swap (from, to);

            if (from[3] <= nearest)
                continue;

            if (to[3] < nearest)
            {
                const auto cut = (from[3] - nearest) / (from[3] - to[3]);

                for (size_t part = 0; part < to.size(); ++part)
                    to[part] = from[part] + (to[part] - from[part]) * cut;
            }

            outline.lines.addLine (findClipPoint (from, area), findClipPoint (to, area));
        }
    }

    const auto size = box.getSize();

    outline.size = String (size.getX(), 2) + " x " + String (size.getY(), 2) + " x " + String (size.getZ(), 2);

    return outline;
}

#endif

// What outlines a component a scene shows, a part of the scene or a component on one of its meshes, or nothing for a
// component its layout places
std::optional<SceneOutline> findSceneOutline (Component& component, const Component& root, Point<float> origin, float pixel)
{
#if YUP_MODULE_AVAILABLE_yup_renderer
    // A material is shown as the part of the scene it is the material of
    auto* part = dynamic_cast<SceneMaterialComponent*> (&component) != nullptr ? component.getParentComponent() : &component;

    if (const auto* node = dynamic_cast<const SceneNodeComponent*> (part))
    {
        if (const auto* view = SceneComponent::findFor (*part))
        {
            auto outline = findNodeOutline (node->getEntity(), *view, view->getLocalBounds().translated (findYuiToolOrigin (*view, root) - origin), pixel);
            outline.name = node->getNodeName();

            return outline;
        }
    }
#else
    ignoreUnused (pixel);
#endif

    if (const auto* compositor = findCompositor (component, root))
        return findShownOutline (component, *compositor, root, origin);

    return std::nullopt;
}

} // namespace

//==============================================================================

YuiToolGuides::YuiToolGuides()
{
    setOpaque (false);
}

void YuiToolGuides::setDocument (YuiDocument* newDocument, const File& newInput)
{
    document = newDocument;
    input = newInput;

    // What was picked of an interface that is gone leaves the caret to say what is shown
    picked.erase (std::remove_if (picked.begin(), picked.end(), [] (const WeakReference<Component>& component)
    {
        return component == nullptr;
    }), picked.end());

    hasPicked = hasPicked && ! picked.empty();

    findAtCaret();
    repaint();
}

void YuiToolGuides::setView (Point<float> newOrigin, float zoom)
{
    origin = newOrigin;
    pixel = 1.0f / jmax (0.05f, zoom);

    repaint();
}

void YuiToolGuides::setCaret (YuiToolPlace newCaret)
{
    if (newCaret.line != caret.line || newCaret.column != caret.column)
        hasPicked = false;

    caret = newCaret;

    findAtCaret();
    repaint();
}

void YuiToolGuides::setPicked (const std::vector<Component*>& components)
{
    picked.assign (components.begin(), components.end());
    hasPicked = true;

    repaint();
}

void YuiToolGuides::findAtCaret()
{
    atCaret.clear();

    auto* root = document != nullptr ? document->getRoot() : nullptr;

    if (root == nullptr || caret.line < 1 || ! input.existsAsFile())
        return;

    // A document knows its components by where their name is written, which is where the one the caret is in starts
    const YuiToolIndex index (input.loadFileAsString());

    if (const auto* block = index.findComponentAt (index.getOffset (caret)))
        collectWrittenAt (*document, *root, index.getPlace (block->start), atCaret);
}

//==============================================================================

float YuiToolGuides::getLabelWidth (const String& text) const
{
    // As wide as the text most likely is, which is then fitted in it
    return (static_cast<float> (text.length()) * 6.5f + 8.0f) * pixel;
}

void YuiToolGuides::paintLabel (Graphics& g, const Font& font, const String& text, Point<float> topLeft)
{
    const Size<float> size (getLabelWidth (text), 14.0f * pixel);
    const Rectangle<float> box (jlimit (0.0f, jmax (0.0f, getWidth() - size.getWidth()), topLeft.getX()),
                                jlimit (0.0f, jmax (0.0f, getHeight() - size.getHeight()), topLeft.getY()),
                                size.getWidth(),
                                size.getHeight());

    g.setFillColor (Color (0xff000000).withAlpha (0.75f));
    g.fillRect (box);
    g.setFillColor (Color (0xffffffff));
    g.fillFittedText (text, font, box, Justification::center);
}

void YuiToolGuides::paintDistance (Graphics& g, const Font& font, Point<float> from, float length, bool isAcross)
{
    if (length < 0.5f)
        return;

    const auto text = describeLength (length);

    g.setStrokeColor (distanceColor);
    g.strokeLine (from, isAcross ? from.translated (length, 0.0f) : from.translated (0.0f, length));

    // Next to the middle of the line: under one going across, right of one going down
    paintLabel (g, font, text, isAcross ? from.translated ((length - getLabelWidth (text)) * 0.5f, 3.0f * pixel)
                                        : from.translated (3.0f * pixel, length * 0.5f - 7.0f * pixel));
}

void YuiToolGuides::paintName (Graphics& g, const Font& font, const String& name, const Rectangle<float>& bounds)
{
    // Above the component, or inside it where there is no room above
    const auto room = 16.0f * pixel;

    paintLabel (g, font, name, { bounds.getX(), bounds.getY() >= room ? bounds.getY() - room : bounds.getY() + 2.0f * pixel });
}

void YuiToolGuides::paint (Graphics& g)
{
    const auto* root = document != nullptr ? document->getRoot() : nullptr;

    if (root == nullptr)
        return;

    // The lines and the texts keep their size on the screen, whatever the zoom the interface is seen at
    const auto font = ApplicationTheme::getGlobalTheme()->getDefaultFont().withHeight (11.0f * pixel);
    std::vector<Rectangle<float>> areas;

    g.setStrokeWidth (pixel);

    for (const auto& shown : hasPicked ? picked : atCaret)
    {
        auto* component = shown.get();

        if (component == nullptr || ! isInside (*component, *root))
            continue;

        // What a scene shows has no place in the layout: it is outlined where the scene shows it, and not at all where it does not
        if (const auto outline = findSceneOutline (*component, *root, origin, pixel))
        {
            const auto shownBounds = outline->lines.getBounds().intersection (outline->area);

            if (shownBounds.isEmpty())
                continue;

            areas.push_back (shownBounds);

            {
                const auto savedState = g.saveState();

                g.setClipPath (outline->area);
                g.setStrokeColor (boundsColor);
                g.strokePath (outline->lines);
            }

            auto name = describeYuiToolName (*component);

            if (outline->name.isNotEmpty())
                name << " " << outline->name.quoted();

            paintName (g, font, name + "  " + outline->size, shownBounds);
            continue;
        }

        const auto place = findYuiToolOrigin (*component, *root) - origin;
        const auto bounds = component->getLocalBounds().translated (place);

        areas.push_back (bounds);

        if (const auto* parent = component->getParentComponent(); parent != nullptr && component != root)
        {
            const auto held = parent->getLocalBounds().translated (findYuiToolOrigin (*parent, *root) - origin);

            areas.push_back (held);
            paintDistance (g, font, { held.getX(), bounds.getCenterY() }, bounds.getX() - held.getX(), true);
            paintDistance (g, font, { bounds.getRight(), bounds.getCenterY() }, held.getRight() - bounds.getRight(), true);
            paintDistance (g, font, { bounds.getCenterX(), held.getY() }, bounds.getY() - held.getY(), false);
            paintDistance (g, font, { bounds.getCenterX(), bounds.getBottom() }, held.getBottom() - bounds.getBottom(), false);
        }

        g.setStrokeColor (boundsColor);

        if (! component->getPaintMargin().isZero())
        {
            const float dots[] { 2.0f * pixel, 2.0f * pixel };
            Path outline;

            outline.addRectangle (component->getPaintBounds().translated (place));
            g.strokePath (outline.createDashed ({ dots, std::size (dots) }));
        }

        g.strokeRect (bounds);

        auto name = describeYuiToolName (*component);

        name << "  " << describeLength (bounds.getWidth()) << " x " << describeLength (bounds.getHeight());

        paintName (g, font, name, bounds);
    }

    // Only what changed under the guides is painted again: once what they show moved, they are painted whole
    if (areas != painted)
    {
        painted = std::move (areas);

        MessageManager::callAsync ([guides = WeakReference<Component> (this)]
        {
            if (auto* shown = guides.get())
                shown->repaint();
        });
    }
}

void YuiToolGuides::mouseDown (const MouseEvent& event)
{
    auto* root = document != nullptr ? document->getRoot() : nullptr;

    if (root == nullptr)
        return;

    // What a widget made for itself is picked as the widget
    auto* hit = root->findComponentAt (event.getPosition() + origin);

    while (hit != nullptr && hit != root && ! document->getBuilder().findElementFor (hit).isValid())
        hit = hit->getParentComponent();

    const auto isAdding = event.getModifiers().isShiftDown();

    // The components a mesh shows may cover it: a click on the one shown picks the part of the scene showing it
    if (hit != nullptr && ! isAdding && hasPicked && picked.size() == 1 && picked.front() == hit)
    {
        if (auto* compositor = findCompositor (*hit, *root))
            hit = compositor;
    }

    // With the shift key what is shown stays, and the component is added to it or taken away
    auto chosen = isAdding ? (hasPicked ? picked : atCaret) : Components();

    if (hit != nullptr)
    {
        const auto known = std::find_if (chosen.begin(), chosen.end(), [hit] (const WeakReference<Component>& component)
        {
            return component == hit;
        });

        if (known != chosen.end())
            chosen.erase (known);
        else
            chosen.emplace_back (hit);
    }

    picked = std::move (chosen);
    hasPicked = true;

    repaint();
}

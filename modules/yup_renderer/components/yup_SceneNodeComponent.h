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

class SceneModelComponent;
class SceneSurface;

//==============================================================================
/** A component that is an Entity of the Scene its SceneComponent shows.

    This is the `Node3D` of a `.yui` document, and the base of the other 3D components: the
    tree of components written inside a `Scene3D` is the tree of entities of its scene. A node
    makes its entity under the entity of the node it is in, or under the root of the scene when
    it is directly inside the `Scene3D`. The entity is there as soon as the component is under a
    scene, keeps among its siblings the place the component has among the components, and is
    destroyed with the component, taking the entities under it along. getEntity() gives it to
    code.

    A component taken out of its scene keeps its entity, out of the tree of the scene with the
    entities under it, so neither drawn nor updated, until the next display frame of the
    `Scene3D` it left: that frame destroys them, unless the component is back in the scene by
    then. So a component moved to another parent of its scene moves its entity under the entity
    of that parent, with all it holds: the entities of the nodes inside it, the model a
    `Model3D` instantiated, the mesh a `Mesh3D` built, and what code attached to them or set on
    their nodes. Until that frame the component still belongs to the scene it left, see
    SceneComponent::findFor(). A `Scene3D` that is hidden takes no frame: that frame is then the
    first one after it shows again. The entity is also released when that scene shows another one,
    when its document loads again, when a file it reads changes and when it is destroyed. In
    another scene the entities are made again, with all that the components describe. What code
    attached to them is then not kept: a subclass attaches it from entityChanged().

    A node paints nothing and takes no room in a layout: the properties of a 2D component it
    inherits (its bounds, the layout item ones, the 2D transform) have no effect, but for its
    opacity, which fades its meshes.
    Its own ones place the node, and are properties like any other, so bindings, style rules,
    transitions and keyframes drive them:

    - `position`: [x, y, z], relative to the parent.
    - `rotation`: [x, y, z] Euler angles in radians, so `45deg` is written as it is. The turn
      around z is applied first, then the one around x, then the one around y: x and y aim what
      looks down -z, a camera or a light, as an elevation and a heading. The angles are kept as
      they are given, so animating to `[0, 360deg, 0]` is a full turn.
    - `scale`: a number for every axis, or [x, y, z]. Write both ends of a transition the same
      way: a number and an array are not blended.
    - `lookAt`: [x, y, z], a point relative to the parent that the node turns its -z axis to. It
      replaces the rotation, and is followed when the position or the point changes.
    - `travel`: [x, y, z], how far the node moves over its range, relative to the parent, from
      where it is without it.
    - `turn`: [x, y, z] Euler angles in radians, as those of `rotation`, the node turns by over
      its range, in its own space: a knob turns around its own axis, whatever way its rotation
      orients it.
    - `value`: where the node is along its travel and its turn, from 0 to 1.
    - `dragSensitivity`: the speed of a drag on a node that only turns.
    - `fineDragScale`, `fineDragModifier`: what a drag is multiplied by while a key is held,
      0.1 and `shift` unless set, and that key: `none`, `shift`, `ctrl`, `alt` or `command`.
    - `unboundedDrag`: true for a drag to go on past the edges of the screen, the cursor hidden.
    - `visible`: false hides the entity, and so everything under it.
    - `opacity`: from 0 to 1, fades the meshes of the entity and of everything under it, on top
      of the materials they are drawn with: the opacities of the nodes a mesh is in multiply.
      A faded mesh is drawn as a blended one (Material::AlphaMode::blend), see OpacityNode.
    - `morphWeights`: [w0, w1, ...], the weight of each morph target of the mesh the entity
      deforms, in the order of the targets, for a node bound to the part of a model that has
      them. A target given no weight keeps the one of the model. Not set, the weights stay as
      the model, or a clip animating them, has them, and the mesh gets back the ones it had
      once the node sets them no more. A clip animating them sets them each time it poses the
      model, so the two take turns: the last one to write shows.

    The entity only gets a TransformNode once one of them is set, so a node used as a plain
    group costs nothing. A value that is not set reads as the identity one once the node has
    its entity, and as nothing before.

    @code
    Scene3D {
        Node3D {
            id: arm; position: [0, 1, 0]; rotation: [0, 0, lever.value * 90deg];

            Mesh3D { vertices: [0, 0, 0,  1, 0, 0,  0, 1, 0]; }
        }
    }
    @endcode

    With `node`, a `Node3D` inside a `Model3D` (directly, or inside another bound node of it) is
    bound to an entity of the model instead of making one: `node` is the name of the entity, the
    first one of that name met depth first, or the names leading to it from the root of the
    model separated by `/`. The node then drives the transform, the visibility and the opacity of that
    entity, which it does not own: what it does not set is left as the model has it, and reads
    as nothing, and the entity gets back what the model gave it when the node stops setting it
    or goes. The 3D components inside a bound node make their entities under the entity of the
    model, which is how a light is put on a part of it. Only a `Node3D` can be bound. Bind one
    node to an entity: two both drive it, the last one to write showing, and each gives it back
    what the model gave it when it goes, whichever goes first.

    @code
    Model3D {
        source: "models/device.glb";

        Node3D { node: "Knob"; rotation: [0, cutoff.value * 270deg, 0]; }
        Node3D { node: "Body/Lid"; visible: lid.checked;  Light3D { type: LightType.point; } }
    }
    @endcode

    A node takes the pointer where what it shows is the nearest thing under it, to the triangle
    (see SceneComponent::findNodeAt): a `Mesh3D` for its mesh, a `Node3D` bound to a part of a
    model for that part and the ones under it, a `Model3D` for the rest of its model. It then is
    a component like any other for the mouse: it has the `:hover` and `:pressed` states, a mouse
    cursor, and `onClick`, emitted when a press is released over it. A node that is not visible
    is not there for the pointer, one that is not enabled is, and takes it for nothing.

    @code
    style {
        Model3D:hover { scale: 1.1; transition: scale 150ms easeOut; }
    }

    Model3D {
        source: "models/device.glb";

        Node3D { node: "Knob"; onClick: action ("knob"); }
    }
    @endcode

    A node that sets `travel` or `turn` is a control. Its `value` places it: at 0 it is where
    its `position` and its `rotation` put it, or else where the model put the entity it is
    bound to, and at 1 it has moved by its travel and turned by its turn. Pressing it and moving
    the pointer changes the value, as the handle of a slider is dragged: along the line the node
    travels on, as the scene shows it, so the node stays under the pointer whatever the camera,
    or up and down for a node that only turns, the whole range taking 200 units of the pointer by default.
    The pointer keeps the node until it is released, also when it leaves what the node shows. A
    press that moved the value is not a click. The value tells its changes, so `<=>` links it
    with the value of a Slider, or of a model. The drag is finer while the fine drag modifier is
    held, and with `unboundedDrag` it hides the cursor and is not stopped by the edges of the
    screen.

    @code
    Model3D {
        source: "models/computer.glb";

        Node3D { node: "FaderA"; travel: [0, 0, -0.78]; value <=> cutoff.value; }
        Node3D { node: "KnobA"; rotation: [0, -45deg, 0]; turn: [0, -270deg, 0]; value <=> resonance.value; }
    }
    @endcode

    A component that is not part of the scene, written inside a node, is shown on the mesh the
    node draws: the one of its own entity, so the mesh of a `Mesh3D`, or of the part of a model
    a `Node3D` is bound to. The components of a node make its surface, the area from the origin
    to their far corner in their own units, which lies over the texture coordinates 0 to 1 of
    the mesh. They are rendered to a texture when they repaint, given to the material of the
    node in the slot `surface` names: `emissive`, the default, for an interface that glows like
    a screen whatever the light, or `baseColor` for one lit as the rest of the object. That
    material is the `Material3D` of the node when it has one, or else one of the surface's own,
    which looks as the mesh would without it. The pointer reaches the components where the mesh
    shows them, before the node itself and after the nodes inside it that are in front of the
    mesh there, so they are used as anywhere else. A node that draws no mesh of its own, or one
    whose texture coordinates span no area, as those of a mesh that was given none, shows
    nothing of them and says so in the diagnostics of the document.

    @code
    Mesh3D {
        vertices: [-1, -1, 0,  1, -1, 0,  1, 1, 0,  -1, 1, 0];
        uvs: [0, 1,  1, 1,  1, 0,  0, 0];
        indices: [0, 1, 2,  0, 2, 3];

        TextButton { width: 200; height: 200; text: "On a quad"; onClick: action ("pressed"); }
    }
    @endcode

    @see SceneComponent, SceneCameraComponent, SceneLightComponent, SceneMeshComponent, SceneModelComponent, SceneMaterialComponent
*/
class YUP_API SceneNodeComponent : public Component
{
public:
    //==============================================================================
    /** Creates a node, which makes its entity once it is added under a SceneComponent.

        @param componentID The ID of the component.
    */
    explicit SceneNodeComponent (StringRef componentID = {});

    /** Destructor. The entity the node made is destroyed with the entities under it, the entity
        of a model it is bound to gets back what the model gave it.
    */
    ~SceneNodeComponent() override;

    //==============================================================================
    /** Returns the entity of the node: the one it made, or the one of a model it is bound to.

        @returns The entity, or an invalid entity while the node is not in a scene or is bound
                 to an entity its model does not have. A node taken out of its scene keeps the
                 one it made, out of the tree of the scene, until the next display frame of
                 that scene.
    */
    Entity getEntity() const noexcept;

    //==============================================================================
    /** Binds the node to an entity of the model it is in, the `node` of a `Node3D`.

        @param newName The name of the entity, or the names leading to it from the root of the
                       model separated by `/`. Empty for the node to make an entity of its own.
    */
    void setNodeName (const String& newName);

    /** Returns the name of the entity of a model the node is bound to, or an empty string. */
    const String& getNodeName() const noexcept { return nodeName; }

    //==============================================================================
    /** Where the material of a node takes the texture of the components shown on its mesh. */
    enum class SurfaceSlot
    {
        emissive, ///< As emitted light: the components keep their colors whatever the light, like a screen.
        baseColor ///< As the base color: the components are lit like the rest of the object.
    };

    /** Chooses how the components inside the node are shown on its mesh, the `surface` of a `Node3D`.

        As emitted light the texture goes with an emissive factor of 1, and as base color with a
        base color of 1 that keeps its alpha: the components are shown with their own colors.
        Nothing else of the material changes, and it gets back what it had when the node has no
        component to show anymore.

        @param newSlot The slot of the material that takes the texture.
    */
    void setSurfaceSlot (SurfaceSlot newSlot);

    /** Returns how the components inside the node are shown on its mesh. */
    SurfaceSlot getSurfaceSlot() const noexcept { return surfaceSlot; }

    //==============================================================================
    /** Places the node along its travel and its turn, the `value` of a `Node3D`.

        A node that sets neither `travel` nor `turn` keeps the value, and is not moved by it.

        @param newValue Where the node is along its range: 0 where it is without its travel and
                        its turn, 1 once it has moved and turned by all of them. Limited to that
                        range.
    */
    void setValue (double newValue);

    /** Returns where the node is along its travel and its turn, from 0 to 1. */
    double getValue() const noexcept { return currentValue; }

    //==============================================================================
    /** Sets the drag speed of a node that turns without travelling.
        At 1 the full range takes 200 logical pixels. At 2 it takes 100.
        Nodes with travel follow the projected path instead.
    */
    void setDragSensitivity (double sensitivity) noexcept { dragSensitivity = jmax (0.001, sensitivity); }

    /** Returns the multiplier for a turn-only drag, 1 by default. */
    double getDragSensitivity() const noexcept { return dragSensitivity; }

    /** Sets how much slower a drag moves the value while the fine drag modifier is held.

        The movement of the pointer is multiplied by it, so 0.1, the default, makes the node move
        ten times slower.

        @param scale The multiplier, above 0.

        @see setFineDragModifiers
    */
    void setFineDragScale (double scale) noexcept { fineDragScale = jmax (0.001, scale); }

    /** Returns how much slower a drag moves the value while the fine drag modifier is held. */
    double getFineDragScale() const noexcept { return fineDragScale; }

    /** Sets the modifier keys that make a drag fine while they are held, Shift by default.

        Pressing or releasing them during a drag goes on from the value the node has, with no jump.

        @param modifiers The keys, all of which are to be held, such as KeyModifiers::shiftMask.
                         No key, a default KeyModifiers, for no fine drag.

        @see setFineDragScale
    */
    void setFineDragModifiers (KeyModifiers modifiers) noexcept { fineDragModifiers = modifiers; }

    /** Returns the modifier keys that make a drag fine. */
    KeyModifiers getFineDragModifiers() const noexcept { return fineDragModifiers; }

    /** Sets whether a drag goes on past the edges of the screen, with the cursor hidden. Defaults to false.

        The value stops at the ends of its range and moves again as soon as the drag turns back,
        and the cursor shows again where the node was pressed when the drag ends. Where the window
        can't do it, the drag stops at the edges of the screen as it does without.

        @see Component::enableUnboundedMouseMovement
    */
    void setUnboundedDrag (bool shouldBeUnbounded) noexcept { unboundedDrag = shouldBeUnbounded; }

    /** Returns true if a drag goes on past the edges of the screen. */
    bool isUnboundedDrag() const noexcept { return unboundedDrag; }

    //==============================================================================
    /** Called when the node is clicked: pressed, then released over it while it is enabled.

        A press on a component shown on the mesh of the node is the one of that component, and
        is not a click of the node. Nor is a press that dragged the node along its travel or
        its turn.
    */
    std::function<void()> onClick;

    //==============================================================================
    /** Returns the static type info describing the Node3D type. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

    //==============================================================================
    /** @internal */
    void setVisible (bool shouldBeVisible) override;
    /** @internal */
    bool hitTest (float x, float y) override;
    /** @internal */
    void mouseDown (const MouseEvent& event) override;
    /** @internal */
    void mouseDrag (const MouseEvent& event) override;
    /** @internal */
    void mouseUp (const MouseEvent& event) override;
    /** @internal */
    std::optional<Point<float>> getChildPointFromLocal (const Component& child, Point<float> localPoint) const override;
    /** @internal */
    std::optional<Point<float>> getLocalPointFromChild (const Component& child, Point<float> childPoint) const override;
    /** @internal */
    void childrenChanged() override;
    /** @internal */
    void visibilityChanged() override;
    /** @internal */
    void opacityChanged() override;
    /** @internal */
    void enablementChanged() override;
    /** @internal */
    void parentHierarchyChanged() override;
    /** @internal */
    void parentSizeChanged() override;
    /** @internal */
    void resized() override;
    /** @internal */
    void moved() override;
    /** @internal Gives the node components below a component the entities their place asks for: what a scene or a model instance that changed calls. */
    static void updateEntitiesBelow (Component& parent);
    /** @internal Returns the scene the node left with an entity it still keeps, or nullptr: the one it belongs to, with the components inside it, until that entity is released. */
    SceneComponent* getLeftScene() const;
    /** @internal Destroys the entity the node kept when it left a scene, unless it is in a scene again: what the scene it left calls at its next frame. */
    void releaseLeftEntity (const SceneComponent& leftScene);
    /** @internal Returns what shows the components inside the node on its mesh, or nullptr when it has none: what its scene updates, renders and lets go of. */
    SceneSurface* getSurface() const noexcept { return surface.get(); }

protected:
    //==============================================================================
    /** Called when the node has another entity than before, or none anymore.

        A subclass attaches what it shows to getEntity() from here, when it is valid. Nothing
        has to be taken away from the entity the node had: it was destroyed with its nodes. A
        node that moves to another parent of its scene keeps its entity, and is not called.
    */
    virtual void entityChanged() {}

    /** Repaints the SceneComponent the node is in, which draws its scene again. Call it after
        changing what the entity shows.
    */
    void repaintScene();

    /** Tells whether a value given to a property of the node can be used, and reports it in
        the diagnostics of the document when it can't.

        What was reported about the property before is withdrawn (SceneComponent::clearProblems),
        and a value that can't be used is reported (SceneComponent::reportProblem), which does
        nothing while the node is not in a scene. The setter of a property calls it before it
        keeps the value, and returns at once when it can't be used: who hears about the problem
        may destroy the node.

        @param property The property the value is given to.
        @param isUsable Whether the value can be used.
        @param expected What is expected of the value, as the problem is worded.

        @returns isUsable.
    */
    bool checkValue (const Identifier& property, bool isUsable, const String& expected);

private:
    //==============================================================================
    struct Transform
    {
        Vector3<float> position;
        Quaternion rotation;
        Vector3<float> scale { 1.0f, 1.0f, 1.0f };
    };

    /* A press of the pointer on the node, which drags it when it travels or turns. */
    struct Press
    {
        Point<float> position;      // Where the pointer was, in the scene
        double value = 0.0;         // Where the node was along its range
        bool hasMovedValue = false; // A press that dragged the node is not a click
        double scale = 1.0;         // What the drag is multiplied by: the fine drag scale while its modifier is held
    };

    bool isBound() const;
    void updateEntity (bool canKeepEntity = true);
    void releaseEntity();
    Entity findParentEntity();
    SceneModelComponent* findModel();
    Entity findModelEntity (String& problem);
    void placeEntity (Entity parentEntity);
    void applyTransform();
    void applyOpacity();
    Vector3<float> getRestPosition() const;
    std::optional<double> getDraggedValue (Point<float> pointerPosition);
    double getDragScale (const KeyModifiers& modifiers) const;
    void updateBounds();
    var getTransformValue (const var& value, const var& identity) const;
    void setTransformValue (var SceneNodeComponent::* member, const var& newValue, const Identifier& property);
    void applyMorphWeights (bool isLeaving = false);
    void setMorphWeights (const var& newWeights);

    Scene::Ptr scene; // Kept with the entity, which can then be asked at any time whether it is still there
    Entity entity;
    bool isEntityOwned = false;
    bool isEntityLeaving = false;         // Out of the tree of its scene, which the node left, until that scene releases it or the node is back in it
    WeakReference<Component> entityScene; // The SceneComponent the entity it made was last placed under: the one that releases it
    std::optional<Transform> boundTransform;
    bool boundVisible = true;
    bool drivesPosition = false;
    bool drivesRotation = false;
    bool drivesScale = false;
    bool drivesOpacity = false;
    String nodeName;
    var position;
    var rotation;
    var scale;
    var lookAt;
    var travel;
    var turn;
    double currentValue = 0.0;
    double dragSensitivity = 1.0;
    double fineDragScale = 0.1;
    KeyModifiers fineDragModifiers { KeyModifiers::shiftMask };
    bool unboundedDrag = false;
    var morphWeights;
    std::optional<std::vector<float>> modelWeights; // What the morph targets of the mesh had when the node first set their weights
    SurfaceSlot surfaceSlot = SurfaceSlot::emissive;
    std::optional<Press> press;
    std::optional<Point<float>> coveredPosition; // Where the pointer was last looked for and found over a node inside this one
    std::unique_ptr<SceneSurface> surface;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SceneNodeComponent)
};

} // namespace yup

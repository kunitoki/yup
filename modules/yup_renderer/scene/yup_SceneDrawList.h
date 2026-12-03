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
/** A flat, sorted list of everything to draw in an entity tree, built on the CPU.

    build() walks the collections of the scene of the tree (Scene::collect()), so its cost grows
    with the nodes it draws and not with the size of the tree. It keeps the entities under the
    root that no hidden entity hides, in the order their nodes were attached, with their cached
    world matrices and the material override of their nearest MaterialNode up to the root.
    Every primitive of every MeshNode becomes a DrawItem, every LightNode becomes a Light, and every
    ReflectionProbeNode becomes a ReflectionProbe, unless its influence is empty: a radius
    or an extent of 0 or less, or an entity scaled to 0. Every IrradianceVolumeNode becomes
    an IrradianceVolume, under the same conditions.

    Opaque and masked items are sorted by pipeline state (double-sided, then mirrored) and then
    by material, to limit state changes. Blended items are sorted back to front, so they are drawn over what is behind them.
    Their distance is the one of the center of their bounds, which tells little of a large surface
    lying under small ones, as a decal: Material::blendOrder comes before it, lower values first.

    The opacities of the OpacityNode parts from an entity up to the root multiply into
    DrawItem::opacity, which fades the item on top of its material. An item faded below 1 is a
    blended one, whatever its material: it is drawn and sorted with them, an alpha masked material
    still cutting it out, and as them it casts no shadow. One faded to 0 is not in the list.
    Items equal in what they are sorted by keep the order they were collected in, so the order of
    the opaque items does not follow the camera.

    With BuildOptions::projection, the items the camera cannot see are told apart
    (DrawItem::inView) and stay in the list: the passes drawing the view skip them, while they
    still cast shadows into it and keep their previous transforms.

    With BuildOptions::materialShaders, the items under a MaterialShaderNode are colored by its
    MaterialShader (DrawItem::materialShader), the nearest node up to the root winning as a
    MaterialNode does, and their material stays the one resolved without it. Every tier shades them
    forward: among the opaque and masked items they come last, sorted by shader as well, so
    getDeferredItems() holds the ones a full tier shades deferred and getForwardOpaqueItems() the
    others. Blended ones keep their place among the blended items.

    The items point into the meshes and materials of the tree: they stay valid until the tree
    changes or the list is built again.

    getLights() can hold a light that is not in the tree: when BuildOptions::addDefaultLight is
    set and the tree has no LightNode, it holds the default light owned by the list.

    With BuildOptions::selectLightsPerDraw, every item in view also lists the lights shading it: the
    maxLightsPerDraw most influential ones, faded out near the cutoff, see selectLights(), and
    the two reflection probes influencing it most, see selectReflectionProbes(), and the irradiance
    volume lighting it, see selectIrradianceVolume().

    @see SceneRenderer
*/
class YUP_API SceneDrawList
{
public:
    //==============================================================================
    /** The most lights shading one draw item. */
    static constexpr int maxLightsPerDraw = 8;

    //==============================================================================
    /** One primitive to draw. */
    struct DrawItem
    {
        Matrix4 world;                               ///< Model to world transform.
        Mesh* mesh = nullptr;                        ///< The mesh owning the primitive.
        MeshNode* node = nullptr;                    ///< The part drawing the mesh, which keeps its previous transform.
        int primitiveIndex = 0;                      ///< The primitive within the mesh.
        const Mesh::Primitive* primitive = nullptr;  ///< The primitive.
        const Material* material = nullptr;          ///< The resolved material, never nullptr.
        float opacity = 1.0f;                        ///< What multiplies the alpha the material draws with: the opacities of the OpacityNode parts up to the root, multiplied.
        float viewDistance = 0.0f;                   ///< Distance of the bounds center along the view direction.
        bool mirrored = false;                       ///< True if the world transform mirrors, which reverses the winding.
        bool inView = true;                          ///< False when the world bounds of the primitive are outside the view of BuildOptions::projection: the passes drawing the view skip the item.
        std::array<uint16, maxLightsPerDraw> lightIndices {}; ///< Indices into getLights(), most influential first, see BuildOptions::selectLightsPerDraw.
        std::array<float, maxLightsPerDraw> lightWeights = [] { std::array<float, maxLightsPerDraw> ones; ones.fill (1.0f); return ones; }(); ///< What scales the intensity of each of lightIndices, see selectLights().
        int numLights = 0;                           ///< How many lightIndices are valid.
        std::array<int, 2> reflectionProbes { -1, -1 }; ///< Indices into getReflectionProbes(), the most influential first, -1 when unused, see BuildOptions::selectLightsPerDraw.
        int irradianceVolume = -1;                   ///< Index into getIrradianceVolumes(), -1 for none, see BuildOptions::selectLightsPerDraw.
        const MaterialShaderNode* materialShader = nullptr; ///< The part whose MaterialShader colors the item instead of the lighting of its material, or nullptr, see BuildOptions::materialShaders.

        /** True when the item is blended over what is behind it: its material blends, or its opacity is below 1. */
        bool isBlended() const noexcept { return opacity < 1.0f || material->alphaMode == Material::AlphaMode::blend; }
    };

    /** One light, in world space. */
    struct Light
    {
        const LightNode* node = nullptr;             ///< The light settings.
        Vector3<float> position;                     ///< World position of the entity.
        Vector3<float> direction;                    ///< Unit direction the light shines towards, the entity -Z.
    };

    /** One reflection probe, in world space. */
    struct ReflectionProbe
    {
        ReflectionProbeNode* node = nullptr; ///< The probe settings.
        Matrix4 world;                       ///< Entity to world.
        Vector3<float> position;             ///< Capture position, the entity origin in world space.
        BoundingBox bounds;                  ///< World-space bounds of the influence volume, exact for a sphere under any rotation and scale.
    };

    /** One irradiance volume, in world space. */
    struct IrradianceVolume
    {
        IrradianceVolumeNode* node = nullptr; ///< The volume settings.
        Matrix4 world;                        ///< Entity to world.
        BoundingBox bounds;                   ///< World-space bounds of the box.
    };

    /** Options for build(). */
    struct BuildOptions
    {
        /** Adds a light owned by the list when the tree has no LightNode, see DefaultLightNode:
            a white directional light of intensity 3, shining towards (-0.35, -0.75, -0.55), that casts no shadows.
        */
        bool addDefaultLight = false;

        /** Fills DrawItem::lightIndices, DrawItem::lightWeights and DrawItem::numLights of every item in view with selectLights(),
            DrawItem::reflectionProbes with selectReflectionProbes() and DrawItem::irradianceVolume with selectIrradianceVolume().
        */
        bool selectLightsPerDraw = false;

        /** Tells whether the meshes under a MaterialShaderNode are colored by its shader: called
            with the shader of such a node of the visible tree, at most once per node and build.
            The meshes of a node whose shader it refuses are left to their materials, as a
            renderer does on a tier the shader has no variant for.

            Without it, the default, every MaterialShaderNode is ignored and DrawItem::materialShader
            stays nullptr, as the captures of reflection probes and irradiance volumes need.
        */
        std::function<bool (const MaterialShader::Ptr&)> materialShaders = nullptr;

        /** The projection the view is drawn with, the sub-pixel jitter of a temporal frame
            included (ViewData::getJitteredProjection()): with it, the items whose world bounds lie
            outside the frustum of the view matrix of build() and this projection get
            DrawItem::inView false.

            Any depth range is taken, 0 to 1 or -1 to 1, reversed or with an infinite far plane:
            an item is only left out when its bounds are wholly beyond one plane of the clip
            volume -w <= x, y, z <= w, which holds every one of them. So some items the camera
            cannot see stay in view, and none it sees is left out.

            Without it, the default, every item is in view, as a list drawn from several views
            needs: the captures of reflection probes and irradiance volumes.
        */
        std::optional<Matrix4> projection = std::nullopt;
    };

    //==============================================================================
    /** Creates an empty list. */
    SceneDrawList();

    /** Destructor. */
    ~SceneDrawList();

    //==============================================================================
    /** Rebuilds the list from an entity tree.

        @param root     The root of the tree to draw, usually Scene::getRoot().
        @param view     The view matrix, used to sort blended items by distance, and with
                        BuildOptions::projection to tell the items in view.
        @param options  What to add beyond the tree.
    */
    void build (const Entity& root, const Matrix4& view, const BuildOptions& options);

    /** Rebuilds the list from an entity tree with the default BuildOptions. */
    void build (const Entity& root, const Matrix4& view);

    /** Empties the list. */
    void clear();

    //==============================================================================
    /** Returns the opaque and masked items, sorted by pipeline state and material: getDeferredItems()
        followed by getForwardOpaqueItems().
    */
    Span<const DrawItem> getOpaqueItems() const noexcept { return opaqueItems; }

    /** Returns the opaque and masked items shaded by their material: the ones a full tier draws
        into its G-buffer and shades deferred.
    */
    Span<const DrawItem> getDeferredItems() const noexcept { return { opaqueItems.data(), numDeferredItems }; }

    /** Returns the opaque and masked items colored by a material shader (DrawItem::materialShader),
        which every tier shades forward. Empty without BuildOptions::materialShaders.
    */
    Span<const DrawItem> getForwardOpaqueItems() const noexcept { return { opaqueItems.data() + numDeferredItems, opaqueItems.size() - numDeferredItems }; }

    /** Returns the blended items, sorted by Material::blendOrder and then from the farthest to the nearest. */
    Span<const DrawItem> getBlendItems() const noexcept { return blendItems; }

    /** Returns the lights. */
    Span<const Light> getLights() const noexcept { return lights; }

    /** Returns the reflection probes. */
    Span<const ReflectionProbe> getReflectionProbes() const noexcept { return reflectionProbes; }

    /** Returns the irradiance volumes. */
    Span<const IrradianceVolume> getIrradianceVolumes() const noexcept { return irradianceVolumes; }

    /** Returns the material used by primitives without a material and without an override. */
    const Material& getDefaultMaterial() const noexcept { return *defaultMaterial; }

    //==============================================================================
    /** Picks up to maxLightsPerDraw lights for an object with the given world bounds, by influence.

        Directional lights come first, by intensity times color luminance. Then come the point and
        spot lights whose effective range (GpuSceneData::getEffectiveRange()) reaches the bounds, by
        intensity * luminance / max (squared distance to the bounds, radius^2 + 1e-4). A light with
        a range is also scaled by the window of the shaders, 1 - (distance / range)^4, so it ranks
        0 at the edge of its range and enters or leaves the selection there without a jump. Dark lights
        of every type (GpuSceneData::isDark()) are skipped, and so are spot lights whose cone,
        widened to a sphere bound, misses the bounds. Ties keep the lower index.

        When more lights qualify than fit, build() also gives each picked light a weight that
        scales its intensity (DrawItem::lightWeights), so a light crossing the cutoff fades instead of switching on or off
        within a frame: smoothstep (c, 2 c, rank), where c is the rank of the first light left
        out. A light at least twice as influential as that one keeps its full intensity, and so
        does every light when at most maxLightsPerDraw qualify, or a directional light when the
        light left out is not directional.

        @param worldBounds  The bounds of the object, in world space.
        @param lights       The lights to pick from.
        @param indices      Receives the indices into @p lights, most influential first.

        @returns How many indices were written.
    */
    static int selectLights (const BoundingBox& worldBounds, Span<const Light> lights, std::array<uint16, maxLightsPerDraw>& indices);

    /** Picks the two probes that take priority over @p itemBounds, the first one first.

        A probe is a candidate when its world bounds intersect @p itemBounds; an empty box
        intersects nothing. Candidates are ranked by the volume of their world bounds, smallest
        first, so a probe nested inside a larger one takes priority where both reach. Equal
        volumes are ranked by the distance from the item center to the probe position (the center
        of its influence), then by bake id, oldest first, and full ties keep the lower index.

        The shaders blend in that order: the first probe by its weight w0, the second by
        (1 - w0) * w1, the environment takes the rest. Only two probes are kept, so a draw moving
        until a third probe outranks the second switches between them abruptly.

        @param probes      The probes to pick from.
        @param itemBounds  The bounds of the object, in world space.

        @returns The indices into @p probes, the nearest first. Unused entries are -1.
    */
    static std::array<int, 2> selectReflectionProbes (Span<const ReflectionProbe> probes, const BoundingBox& itemBounds) noexcept;

    /** Picks the irradiance volume lighting an object: the smallest one whose world bounds contain
        the center of @p itemBounds, by the volume of those bounds. Ties keep the lower index.

        The raster tier lights each draw with the volume of its center, so an object spanning two
        volumes takes its light from one of them; the full tier picks per pixel.

        @param volumes     The volumes to pick from.
        @param itemBounds  The bounds of the object, in world space.

        @returns The index into @p volumes, or -1 when none contains the center or the bounds are empty.
    */
    static int selectIrradianceVolume (Span<const IrradianceVolume> volumes, const BoundingBox& itemBounds) noexcept;

private:
    /** What selectLights() ranks a light by, computed once per light rather than per draw. */
    struct LightRanking
    {
        float power = 0.0f;    // intensity * color luminance
        float range = 0.0f;    // GpuSceneData::getEffectiveRange()
        float cosOuter = 0.0f; // the cosine of the outer cone angle of a spot light
        bool dark = true;      // GpuSceneData::isDark()
    };

    static void rankLights (Span<const Light> lights, std::vector<LightRanking>& rankings);
    static int selectLights (const BoundingBox& worldBounds, Span<const Light> lights, Span<const LightRanking> rankings,
                             std::array<uint16, maxLightsPerDraw>& indices, std::array<float, maxLightsPerDraw>& weights);

    /** Whether an entity is visible up to the root of the build, the nearest MaterialNode override,
        the nearest MaterialShaderNode coloring its meshes and the opacities of the OpacityNode
        parts up to the root, multiplied.
    */
    struct EntityState
    {
        uint32 stamp = 0;
        bool active = false;
        float opacity = 1.0f;
        const Material* overrideMaterial = nullptr;
        const MaterialShaderNode* materialShader = nullptr;
    };

    void collect (Scene& scene, const Entity& root, const Matrix4& view, const BuildOptions& options);
    const EntityState& resolveEntity (Entity entity, const Entity& root, const BuildOptions& options);

    std::vector<DrawItem> opaqueItems;
    size_t numDeferredItems = 0; // The opaque items without a material shader, first in opaqueItems
    std::vector<DrawItem> blendItems;
    std::vector<Light> lights;
    std::vector<LightRanking> lightRankings;
    std::vector<ReflectionProbe> reflectionProbes;
    std::vector<IrradianceVolume> irradianceVolumes;
    Material::Ptr defaultMaterial;
    std::unique_ptr<LightNode> defaultLight;
    std::vector<EntityState> entityStates;
    std::vector<Entity> pendingEntities;
    uint32 buildStamp = 0;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SceneDrawList)
};

} // namespace yup

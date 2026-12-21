/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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
class GraphicsContext;
class GpuCanvas;
class GpuTexture;
class PaintSource;

//==============================================================================
/** A graphical interface for drawing operations within a defined rendering context.

    This class provides a high-level drawing interface to perform various graphical
    operations such as drawing shapes, setting colors, and managing the state of a
    drawing context. It utilizes an underlying GraphicsContext and Renderer for
    actual drawing operations.
*/
class YUP_API Graphics
{
public:
    //==============================================================================
    /** Represents a saved state of the Graphics object.

        This class allows Graphics states to be saved and restored, which is useful for complex rendering tasks where
        temporary changes to the state are made and later reverted.
    */
    class YUP_API SavedState
    {
    public:
        /** Saves the current state, just like Graphics::saveState().

            @param g Reference to the Graphics object whose state is to be saved.
        */
        SavedState (Graphics& g);

        /** Takes ownership of the pending restore. */
        SavedState (SavedState&&);

        /** Restores this guard's state before taking ownership of the other guard's restore. */
        SavedState& operator= (SavedState&&);

        /** Deleted copy constructor/assignment operators to avoid unintentional copying. */
        SavedState (const SavedState&) = delete;
        SavedState& operator= (const SavedState&) = delete;

        /** Destroys the SavedState, potentially restoring the Graphics state. */
        ~SavedState();

        /** Restores the saved state once. Further calls have no effect. */
        void restore();

    private:
        Graphics* g = nullptr;
    };

    //==============================================================================
    /** Represents an isolated transparency layer.

        A transparency layer renders into an offscreen GPU target first, then
        composites the completed result back to the parent Graphics with the layer opacity.
        This is required for correct group opacity when the layer contents overlap.

        The Graphics returned by getGraphics() uses layer-local coordinates: the
        target area's top-left corner is (0, 0), and the target area's size is the
        drawing area.
    */
    class YUP_API TransparencyLayer
    {
    public:
        /** Creates an invalid transparency layer. */
        TransparencyLayer() noexcept = default;

        /** Move constructor and assignment operator. */
        TransparencyLayer (TransparencyLayer&&) noexcept;
        TransparencyLayer& operator= (TransparencyLayer&&) noexcept;

        /** Deleted copy constructor/assignment operators to avoid unintentional copying. */
        TransparencyLayer (const TransparencyLayer&) = delete;
        TransparencyLayer& operator= (const TransparencyLayer&) = delete;

        /** Destroys the layer without committing it. */
        ~TransparencyLayer();

        /** Returns true when this layer has a valid offscreen Graphics target. */
        bool isValid() const noexcept;

        /** Returns the offscreen Graphics target used to draw this layer's contents. */
        Graphics& getGraphics() const noexcept;

        /** Adds a mask: an offscreen Graphics whose drawing masks this layer when it is committed.

            The mask has the layer's size and layer-local coordinates, like getGraphics().
            Each call adds another mask, and the masks multiply: the layer shows only where
            every mask lets it through. Where the GPU cannot apply masks, the layer is
            composited unmasked.

            @param mode How this mask's pixels turn into the layer's visibility.
            @return The mask Graphics, owned by the layer, or nullptr if the layer is invalid
                    or no offscreen target could be created for the mask.
        */
        Graphics* addMask (LayerMaskMode mode = LayerMaskMode::Alpha);

        /** Commits the offscreen contents and composites them back to the parent Graphics.

            This destroys the layer's Graphics and its masks, so any saveState()
            taken on them must end before committing.

            Returns false if the layer is invalid, has already been committed, or the
            offscreen target could not be finalized.
        */
        bool commit();

    private:
        friend class Graphics;

        TransparencyLayer (Graphics& parent, Rectangle<float> targetArea, float opacity, bool enableMasking);

        Graphics* parent = nullptr;
        Rectangle<float> targetArea;
        float opacity = 1.0f;
        float density = 1.0f;
        struct Mask
        {
            std::unique_ptr<Graphics> graphics;
            LayerMaskMode mode;
        };

        std::unique_ptr<Graphics> graphics;
        std::vector<Mask> masks;
        bool committed = false;
    };

    //==============================================================================
    /** Constructs a Graphics object with a specific GraphicsContext and Renderer.

        @param context Reference to the GraphicsContext that defines the drawing surface and capabilities.
        @param renderer Reference to the Renderer that executes the drawing commands.
    */
    Graphics (GraphicsContext& context, rive::Renderer& renderer, float scale = 1.0f) noexcept;

    /** Constructs a Graphics object for rendering into an Image on the GPU to be able to fetch it back on the CPU.

        The image must have valid dimensions. Begins the offscreen GPU frame immediately.

        @param context      Reference to the GraphicsContext to use for offscreen rendering.
        @param targetImage  Reference to the Image that will receive the rendered result.
        @param clearColor   ARGB clear color applied at the start of the offscreen frame.
    */
    Graphics (GraphicsContext& context, Image& targetImage, uint32_t clearColor = 0) noexcept;

    /** Constructs a Graphics object for rendering into an Image on the GPU. */
    Graphics (GraphicsContext& context, std::unique_ptr<RenderableTarget> target, uint32_t clearColor = 0) noexcept;

    /** Constructs a Graphics object owning a renderable target, with full control over the
        offscreen frame's msaa/dither/loadOp/clearColor. Begins the offscreen GPU frame immediately.

        @param scale  The pixels of the target a unit of this Graphics takes: 1 draws in pixels.
    */
    Graphics (GraphicsContext& context, std::unique_ptr<RenderableTarget> target, const GpuFrameDescriptor& frameDesc, float scale = 1.0f) noexcept;

    /** Constructs a Graphics object rendering into an externally-owned renderable target.

        The target is not owned by this Graphics and must outlive it. Begins the
        offscreen GPU frame immediately. Used by GpuCanvas, which owns the target.

        @param context      Reference to the GraphicsContext to use for offscreen rendering.
        @param target       Reference to the externally-owned renderable target.
        @param clearColor   ARGB clear color applied at the start of the offscreen frame.
    */
    Graphics (GraphicsContext& context, RenderableTarget& target, uint32_t clearColor = 0) noexcept;

    /** Constructs a Graphics object rendering into an externally-owned renderable target,
        with full control over the offscreen frame's msaa/dither/loadOp/clearColor.

        The target is not owned by this Graphics and must outlive it. Begins the
        offscreen GPU frame immediately. Used by GpuCanvas, which owns the target.

        The target stays sized in pixels: @p scale maps logical drawing units to target pixels,
        so the default drawing area covers the target size divided by @p scale.

        @param context    Reference to the GraphicsContext to use for offscreen rendering.
        @param target     Reference to the externally-owned renderable target.
        @param frameDesc  Frame descriptor for the offscreen frame. Its renderTargetWidth/
                          renderTargetHeight are ignored and overwritten from @p target.
        @param scale      The number of target pixels per logical drawing unit.
    */
    Graphics (GraphicsContext& context, RenderableTarget& target, const GpuFrameDescriptor& frameDesc, float scale = 1.0f) noexcept;

    /** Finalizes an uncommitted offscreen frame without retaining its result. */
    ~Graphics();

    //==============================================================================
    /** Saves the current state of the Graphics object.

        @return A SavedState object that can be used to restore the state later.
    */
    [[nodiscard]] SavedState saveState();

    //==============================================================================
    /** Takes the paint of another Graphics: its fill, its stroke and how it strokes, and its feather.

        What is drawn afterwards is painted as it would be there, which is what a layer needs
        to carry on with the paint set around it. The transform, the clip, the opacity, the
        tint and the blend mode are left as they are.

        @param other The Graphics to take the paint of.
    */
    void copyPaint (const Graphics& other);

    //==============================================================================
    /** Sets the feather for subsequent drawing operations.

        @param feather The new feather level.
    */
    void setFeather (float feather);

    /** Retrieves the current feather setting.

       @return The current feather level.
    */
    float getFeather() const;

    //==============================================================================
    /** Sets the opacity for subsequent drawing operations.

       @param opacity The new opacity level (0.0-1.0).
    */
    void setOpacity (float opacity);

    /** Retrieves the current opacity setting.

       @return The current opacity level.
    */
    float getOpacity() const;

    /** Begins an isolated transparency layer.

        Drawing into the returned layer's Graphics happens offscreen in layer-local
        coordinates. Calling TransparencyLayer::commit() composites the completed
        layer back into this Graphics using the current transform and clip state.

        The layer has the pixels its area takes on the device where it is begun, with
        the scale of the display and the current transform, so what is drawn through it
        is as sharp as what is drawn without it. A layer that would be larger than the
        device can make, or than 4096 x 4096 pixels, has fewer, and never fewer than one
        for each unit of its area.

        @param targetArea The area, in this Graphics' current coordinate space, where
                          the completed layer will be composited.
        @param opacity    The opacity used when compositing the completed layer.
        @param enableMasking Pass true when the layer will receive TransparencyLayer::addMask()
                          masks. It renders the layer in the GPU mode that can apply them, which
                          every backend supports but which is not the default elsewhere.
        @return A TransparencyLayer. Check isValid() before drawing into it.
    */
    [[nodiscard]] TransparencyLayer beginTransparencyLayer (Rectangle<float> targetArea, float opacity = 1.0f, bool enableMasking = false);

    /** Sets a color multiplied into everything drawn afterwards.

        The tint applies to fills, strokes, text and images, and is scoped by
        saveState() like the opacity. Opaque white leaves colors unchanged.

        @param tint The color to multiply in.
    */
    void setTint (Color tint);

    /** Retrieves the current tint.

        @return The color multiplied into subsequent drawing, opaque white by default.
    */
    Color getTint() const;

    //==============================================================================
    /** Sets the current drawing fill color.

        @param color The new color to use for subsequent fill drawing operations.
    */
    void setFillColor (Color color);

    /** Retrieves the current drawing fill color.

        @return The current color for fill drawing.
    */
    Color getFillColor() const;

    /** Sets the current color gradient for fills.

        @param gradient The new color gradient to use for subsequent fill drawing operations.
    */
    void setFillColorGradient (const ColorGradient& gradient);

    /** Retrieves the current color gradient for fills.

        @return The current color gradient for fill drawing.
    */
    ColorGradient getFillColorGradient() const;

    /** Fills subsequent shapes and text with an image.

        The image replaces the fill color or gradient until one of those is set
        again. The image's GPU texture is created now, and kept by the image for
        later frames, so pass the same Image each frame rather than a fresh copy.

        @param image          The image to paint with.
        @param imageTransform Maps image pixels to the drawing's coordinates. The
                              identity places the image at its natural size with
                              its top-left corner at the origin.
        @param sampling       How the image repeats and is filtered.
    */
    void setFillImage (const Image& image, const AffineTransform& imageTransform = {}, ImageSampling sampling = {});

    /** Fills subsequent shapes and text with live-rendered content.

        The source replaces the fill color or gradient until one of those is set
        again. Its content is drawn now into an offscreen canvas, if stale, at a
        resolution matching the current transform: changing the transform after
        setting the paint only affects its sharpness. The source must outlive the
        frame being drawn.

        Nothing is painted when the source has an empty content size, no GPU is
        available, or the source is set from within its own paintContent().

        @param source          The content to paint with.
        @param sourceTransform Maps content units to the drawing's coordinates. The
                               identity places the content box at its natural size
                               with its top-left corner at the origin.
        @param sampling        How the content repeats and is filtered.

        @see PaintSource
    */
    void setFillSource (PaintSource& source, const AffineTransform& sourceTransform = {}, ImageSampling sampling = {});

    /** Fills subsequent shapes and text with a GPU texture.

        The texture replaces the fill color or gradient until one of those is set
        again, and is sampled as is, without any CPU copy. A null or invalid texture
        paints nothing.

        @param texture          The texture to paint with, e.g. GpuCanvas::asTexture().
        @param textureTransform Maps texture pixels to the drawing's coordinates. The
                                identity places the texture at its natural size with
                                its top-left corner at the origin.
        @param sampling         How the texture repeats and is filtered.
    */
    void setFillTexture (const GpuTexture::Ptr& texture, const AffineTransform& textureTransform = {}, ImageSampling sampling = {});

    //==============================================================================
    /** Sets the current drawing stroke color.

        @param color The new color to use for subsequent stroke drawing operations.
    */
    void setStrokeColor (Color color);

    /** Retrieves the current drawing stroke color.

        @return The current color for stroke drawing.
    */
    Color getStrokeColor() const;

    /** Sets the current color gradient for strokes.

        @param gradient The new color gradient to use for subsequent stroke drawing operations.
    */
    void setStrokeColorGradient (const ColorGradient& gradient);

    /** Retrieves the current color gradient for strokes.

        @return The current color gradient for stroke drawing.
    */
    ColorGradient getStrokeColorGradient() const;

    /** Strokes subsequent shapes and text with an image.

        The image replaces the stroke color or gradient until one of those is set
        again. The image's GPU texture is created now, and kept by the image for
        later frames, so pass the same Image each frame rather than a fresh copy.

        @param image          The image to paint with.
        @param imageTransform Maps image pixels to the drawing's coordinates. The
                              identity places the image at its natural size with
                              its top-left corner at the origin.
        @param sampling       How the image repeats and is filtered.
    */
    void setStrokeImage (const Image& image, const AffineTransform& imageTransform = {}, ImageSampling sampling = {});

    /** Strokes subsequent shapes and text with live-rendered content.

        Works like setFillSource(), for strokes.

        @param source          The content to paint with.
        @param sourceTransform Maps content units to the drawing's coordinates.
        @param sampling        How the content repeats and is filtered.

        @see PaintSource, setFillSource
    */
    void setStrokeSource (PaintSource& source, const AffineTransform& sourceTransform = {}, ImageSampling sampling = {});

    /** Strokes subsequent shapes and text with a GPU texture.

        Works like setFillTexture(), for strokes.

        @param texture          The texture to paint with.
        @param textureTransform Maps texture pixels to the drawing's coordinates.
        @param sampling         How the texture repeats and is filtered.

        @see setFillTexture
    */
    void setStrokeTexture (const GpuTexture::Ptr& texture, const AffineTransform& textureTransform = {}, ImageSampling sampling = {});

    //==============================================================================
    /** Sets the stroke type for subsequent drawing operations.

        @param strokeType The new stroke type.
    */
    void setStrokeType (StrokeType strokeType);

    /** Retrieves the current stroke type.

        @return The current stroke type.
    */
    StrokeType getStrokeType() const;

    /** Sets the stroke width for subsequent drawing operations.

        @param strokeWidth The new stroke width.
    */
    void setStrokeWidth (float strokeWidth);

    /** Retrieves the current stroke width.

        @return The current stroke width.
    */
    float getStrokeWidth() const;

    /** Sets the stroke join style for drawing lines and paths.

        @param join The join style to use.
    */
    void setStrokeJoin (StrokeJoin join);

    /** Retrieves the current stroke join style.

        @return The stroke join style.
    */
    StrokeJoin getStrokeJoin() const;

    /** Sets the stroke cap style for drawing lines and paths.

        @param cap The cap style to use.
    */
    void setStrokeCap (StrokeCap cap);

    /** Retrieves the current stroke cap style.

        @return The stroke cap style.
    */
    StrokeCap getStrokeCap() const;

    /** Sets where strokes are drawn relative to the edge of their path.

        Inside and outside strokes need an enclosed area, so open paths (such as
        lines) are treated as closed; a line stroked inside draws nothing.

        @param position Inside, centered on, or outside the path's edge.
    */
    void setStrokePosition (StrokePosition position);

    /** Retrieves where strokes are drawn relative to the edge of their path.

        @return The stroke position, StrokePosition::Center by default.
    */
    StrokePosition getStrokePosition() const;

    /** Sets the miter limit used when drawing stroked paths with miter joins.
        The miter limit controls when miter joins are clipped to bevel joins.
        The SVG default is 4.0. The value is clamped to a minimum of 1.0.
    */
    void setStrokeMiterLimit (float limit);

    //==============================================================================
    /** Sets the blend mode for subsequent drawing operations.

        @param blendMode The new blend mode.
    */
    void setBlendMode (BlendMode blendMode);

    /** Retrieves the current blend mode.

        @return The current blend mode.
    */
    BlendMode getBlendMode() const;

    /** Sets how strongly BlendMode::Additive adds to what is already drawn.

        @param amount From 0 (like BlendMode::SrcOver) to 1 (fully additive, the default).
                      Other blend modes ignore it.
    */
    void setAdditiveAmount (float amount);

    /** Retrieves the strength of BlendMode::Additive.

        @return The additive amount, between 0 and 1.
    */
    float getAdditiveAmount() const;

    //==============================================================================
    /** Defines the area within which drawing operations are clipped.

        @param r The rectangle that defines the clipping region.
    */
    void setDrawingArea (const Rectangle<float>& r);

    /** Retrieves the current drawing area, within which all drawing operations are clipped.

        @return The current clipping rectangle.
    */
    Rectangle<float> getDrawingArea() const;

    //==============================================================================
    /** Defines the affine transformation to use when drawing.

        @param transform The affine transformation used when drawing.
    */
    void setTransform (const AffineTransform& transform);

    /** Adds a transformation to the current transformation matrix.
        The new transform is applied on top of the existing transform.

        @param transform The transformation to add to the current transform.
    */
    void addTransform (const AffineTransform& transform);

    /** Retrieves the current affine transformation.

        @return The current affine transformation.
    */
    AffineTransform getTransform() const;

    //==============================================================================
    /** Sets the clip path for subsequent drawing operations.

        The rectangle is in the current local coordinates, exactly like the coordinates passed to
        the drawing calls. See setClipPath (const Path&) for the details.

        @param clipRect The rectangle to clip to, in local coordinates.
    */
    void setClipPath (const Rectangle<float>& clipRect);

    /** Sets the clip path for subsequent drawing operations.

        The path is in the current local coordinates, exactly like the coordinates passed to the
        drawing calls: it is mapped by the current transform, the drawing area offset and the
        context scale at the time of the call. Changing the transform or the drawing area
        afterwards does not move the clip.

        The new clip intersects with any clip already in effect, until the state is restored
        (see saveState()).

        @param clipPath The path to clip to, in local coordinates.
    */
    void setClipPath (const Path& clipPath);

    /** Intersects the clip with the outline of a stroked path.

        The stroke is placed under the current transform, so its width scales with it.
        Its position decides which side of the path is kept: an inside stroke clips to
        the inner band only. getClipPath() then returns that band.

        @param path   The path to stroke.
        @param stroke The width, join, cap and position of the stroke.
    */
    void setClipStroke (const Path& path, const StrokeType& stroke);

    /** Intersects the clip with the outline of a path stroked with the current stroke type.

        @param path The path to stroke.

        @see setClipStroke, getStrokeType
    */
    void setClipStroke (const Path& path);

    /** Retrieves the last clip path set with setClipPath().

        The path is returned in the current local coordinates, so if the transform or the drawing
        area changed since the clip was set, the path is mapped into the new space. It is only the
        last clip set, not the intersection of all the clips currently in effect.

        @return The last clip path set, or an empty path if the current transform is not
                invertible.
    */
    Path getClipPath() const;

    //==============================================================================
    /** Draws a line between two points with a specified thickness.

        @param x1 The x-coordinate of the first point.
        @param y1 The y-coordinate of the first point.
        @param x2 The x-coordinate of the second point.
        @param y2 The y-coordinate of the second point.
        @param thickness The thickness of the line.
    */
    void strokeLine (float x1, float y1, float x2, float y2);

    /** Draws a line between two points with a specified thickness.

        @param p1 The first point.
        @param p2 The second point.
        @param thickness The thickness of the line.
    */
    void strokeLine (const Point<float>& p1, const Point<float>& p2);

    //==============================================================================
    /** Fills the entire drawing area with the current color or gradient. */
    void fillAll();

    //==============================================================================
    /** Fills a rectangle with the current color or gradient.

        @param x The x-coordinate of the rectangle's top-left corner.
        @param y The y-coordinate of the rectangle's top-left corner.
        @param width The width of the rectangle.
        @param height The height of the rectangle.
    */
    void fillRect (float x, float y, float width, float height);

    /** Fills a rectangle with the current color or gradient.

        @param r The rectangle to fill.
    */
    void fillRect (const Rectangle<float>& r);

    /** Draws a rectangle with a specified thickness.

        @param x The x-coordinate of the rectangle's top-left corner.
        @param y The y-coordinate of the rectangle's top-left corner.
        @param width The width of the rectangle.
        @param height The height of the rectangle.
        @param thickness The thickness of the line used to draw the rectangle.
    */
    void strokeRect (float x, float y, float width, float height);

    /** Draws a rectangle with a specified thickness.

        @param r The rectangle to draw.
        @param thickness The thickness of the line used to draw the rectangle.
    */
    void strokeRect (const Rectangle<float>& r);

    //==============================================================================
    /** Fills a rounded rectangle with specific corner radii.

        @param x The x-coordinate of the rounded rectangle's top-left corner.
        @param y The y-coordinate of the rounded rectangle's top-left corner.
        @param width The width of the rounded rectangle.
        @param height The height of the rounded rectangle.
        @param radiusTopLeft The radius of the top-left corner.
        @param radiusTopRight The radius of the top-right corner.
        @param radiusBottomLeft The radius of the bottom-left corner.
        @param radiusBottomRight The radius of the bottom-right corner.
    */
    void fillRoundedRect (float x, float y, float width, float height, float radiusTopLeft, float radiusTopRight, float radiusBottomLeft, float radiusBottomRight);

    /** Fills a rounded rectangle with specific corner radii.

        @param r The rectangle to fill.
        @param radiusTopLeft The radius of the top-left corner.
        @param radiusTopRight The radius of the top-right corner.
        @param radiusBottomLeft The radius of the bottom-left corner.
        @param radiusBottomRight The radius of the bottom-right corner.
    */
    void fillRoundedRect (const Rectangle<float>& r, float radiusTopLeft, float radiusTopRight, float radiusBottomLeft, float radiusBottomRight);

    /** Fills a rounded rectangle with a uniform corner radius.

        @param x The x-coordinate of the rounded rectangle's top-left corner.
        @param y The y-coordinate of the rounded rectangle's top-left corner.
        @param width The width of the rounded rectangle.
        @param height The height of the rounded rectangle.
        @param radius The radius of all corners.
    */
    void fillRoundedRect (float x, float y, float width, float height, float radius);

    /** Fills a rounded rectangle with a uniform corner radius.

        @param r The rectangle to fill.
        @param radius The radius of all corners.
    */
    void fillRoundedRect (const Rectangle<float>& r, float radius);

    /** Draws a rounded rectangle with specific corner radii and a specified thickness.

        @param x The x-coordinate of the rounded rectangle's top-left corner.
        @param y The y-coordinate of the rounded rectangle's top-left corner.
        @param width The width of the rounded rectangle.
        @param height The height of the rounded rectangle.
        @param radiusTopLeft The radius of the top-left corner.
        @param radiusTopRight The radius of the top-right corner.
        @param radiusBottomLeft The radius of the bottom-left corner.
        @param radiusBottomRight The radius of the bottom-right corner.
        @param thickness The thickness of the line used to draw the rounded rectangle.
    */
    void strokeRoundedRect (float x, float y, float width, float height, float radiusTopLeft, float radiusTopRight, float radiusBottomLeft, float radiusBottomRight);

    /** Draws a rounded rectangle with specific corner radii and a specified thickness.

        @param r The rectangle to draw.
        @param radiusTopLeft The radius of the top-left corner.
        @param radiusTopRight The radius of the top-right corner.
        @param radiusBottomLeft The radius of the bottom-left corner.
        @param radiusBottomRight The radius of the bottom-right corner.
        @param thickness The thickness of the line used to draw the rounded rectangle.
    */
    void strokeRoundedRect (const Rectangle<float>& r, float radiusTopLeft, float radiusTopRight, float radiusBottomLeft, float radiusBottomRight);

    /** Draws a rounded rectangle with a uniform corner radius and a specified thickness.

        @param x The x-coordinate of the rounded rectangle's top-left corner.
        @param y The y-coordinate of the rounded rectangle's top-left corner.
        @param width The width of the rounded rectangle.
        @param height The height of the rounded rectangle.
        @param radius The radius of all corners.
        @param thickness The thickness of the line used to draw the rounded rectangle.
    */
    void strokeRoundedRect (float x, float y, float width, float height, float radius);

    /** Draws a rounded rectangle with a uniform corner radius and a specified thickness.

        @param r The rectangle to draw.
        @param radius The radius of all corners.
        @param thickness The thickness of the line used to draw the rounded rectangle.
    */
    void strokeRoundedRect (const Rectangle<float>& r, float radius);

    //==============================================================================
    /** Fills an ellipse with the current color or gradient.

        @param r The rectangle that defines the ellipse.
    */
    void fillEllipse (const Rectangle<float>& r);

    void fillEllipse (float x, float y, float width, float height);

    /** Stroke an ellipse with the current color or gradient.

        @param r The rectangle that defines the ellipse.
    */
    void strokeEllipse (const Rectangle<float>& r);

    void strokeEllipse (float x, float y, float width, float height);

    //==============================================================================
    /** Fills a path with the current color or gradient.

        The path can be changed or cleared right after the call, what gets drawn is the outline it
        had when it was passed in.

        @param path The path to fill.
    */
    void fillPath (const Path& path);

    /** Draws a path with a specified thickness.

        The path can be changed or cleared right after the call, what gets drawn is the outline it
        had when it was passed in.

        @param path The path to draw.
        @param thickness The thickness of the line used to draw the path.
    */
    void strokePath (const Path& path);

    //==============================================================================
    /** Draws an image at a specific position.

        @param image The image to draw.
        @param pos The position to draw the image at.
    */
    void drawImageAt (const Image& image, const Point<float>& pos);

    /** Draws an image fitted in an area and clipped to it, or tiled over it from its corner.

        A tiled image is one fill, however many tiles the area holds. The fill, the feather and the
        clip are left as the image needed them: save the state around the call to keep them.

        @param image The image to draw.
        @param area The area the image is fitted in, in the current coordinate space.
        @param fitting How the image is scaled to the area, or `Fitting::tile` to repeat it.
        @param justification Where the image goes in the area when it does not cover it.
    */
    void drawFittedImage (const Image& image, const Rectangle<float>& area, Fitting fitting, Justification justification = Justification::center);

    /** Draws an image into a target rectangle.

        @param image The image to draw.
        @param targetArea The destination rectangle in the current coordinate space.
    */
    void drawImage (const Image& image, const Rectangle<float>& targetArea);

    //==============================================================================
    /** Draws a GPU texture directly into a target rectangle, without materialising an Image.

        This avoids the CPU-side ImagePixelData allocation that Image::fromTexture() requires.
        Obtain a GpuTexture::Ptr from GpuCanvas::asTexture() or keep one alive from a
        previous GpuCanvas render.

        @param texture    The texture to draw. Must be valid (non-null).
        @param targetArea The destination rectangle in the current coordinate space.
    */
    void drawTexture (const GpuTexture::Ptr& texture, const Rectangle<float>& targetArea);

    //==============================================================================
    /** Draws the content of a PaintSource into a target rectangle, through its filter when it has one.

        The content box of the source is stretched over the rectangle. Its raster is made
        for the size the rectangle has on screen, and kept until the source is marked dirty.

        @param source     The content to draw.
        @param targetArea The destination rectangle in the current coordinate space.

        @returns False when nothing was drawn: the source has an empty content size, no GPU
                 is available, or the source is drawn from within its own paintContent().

        @see PaintSource, PaintSource::setFilter
    */
    bool drawSource (PaintSource& source, const Rectangle<float>& targetArea);

    //==============================================================================
    /** Draws an image mapped onto a triangle mesh.

        The mesh is drawn with the current transform, opacity, tint, blend mode and additive
        amount. Nothing is drawn if the mesh is not valid (see ImageMesh::isValid()).

        @param image    The image to map onto the mesh.
        @param mesh     The mesh, whose GPU buffers are kept for the next draw.
        @param sampling How the image repeats and is filtered.
    */
    void drawImageMesh (const Image& image, const ImageMesh& mesh, ImageSampling sampling = {});

    /** Draws many copies of an image mesh in a single call.

        Each copy has its own transform, texture coordinate offset and scale, opacity and
        additive amount. The current transform, opacity and tint apply to all of them; the
        blend mode does not, copies are always drawn over what is below (or added to it).

        @param image     The image to map onto the mesh.
        @param mesh      The mesh every copy uses.
        @param instances The copies to draw.
        @param sampling  How the image repeats and is filtered.
    */
    void drawImageMeshInstanced (const Image& image, const ImageMesh& mesh, Span<const ImageMeshInstance> instances, ImageSampling sampling = {});

    //==============================================================================
    /** Draws an attributed text.

        @param text The text to draw.
        @param rect The rectangle that defines the text.
    */
    void fillFittedText (const StyledText& text, const Rectangle<float>& rect);

    /** Fills a text with a specified font and size.

        @param text The text to fill.
        @param rect The rectangle that defines the text.
        @param font The font to use.
        @param fontSize The size of the font.
        @param justification The justification of the text.
    */
    void fillFittedText (const String& text, const Font& font, const Rectangle<float>& rect, Justification justification = Justification::center);

    /** Draws an attributed text.

        @param text The text to draw.
        @param rect The rectangle that defines the text.
    */
    void strokeFittedText (const StyledText& text, const Rectangle<float>& rect);

    /** Draws a text with a specified font and size.

        @param text The text to draw.
        @param rect The rectangle that defines the text.
        @param font The font to use.
        @param fontSize The size of the font.
        @param justification The justification of the text.
    */
    void strokeFittedText (const String& text, const Font& font, const Rectangle<float>& rect, Justification justification = Justification::center);

    //==============================================================================
    /** Returns true if this Graphics renders to an offscreen Image target. */
    bool isOffscreen() const noexcept;

    /** Flushes the offscreen GPU frame. */
    bool commitOffscreenTarget();

    /** Flushes the offscreen GPU frame and sets the rendered GPU texture on the target Image.

        After this call, the Image can be passed to drawImage() without any CPU round-trip.

        Returns false if there is no target Image, the frame was already committed,
        or the rendered texture could not be obtained.
    */
    bool commitToImage();

    /** Reads the rendered pixels back to the Image's CPU pixel buffer.

        Implicitly calls commitToImage() first if not yet done.
        After this call, Image::getRawData() contains the rendered content.
        
        Returns false if not an offscreen context.
    */
    bool readPixelsToImage();

    //==============================================================================
    /** Retrieves the global context scale, the one used to construct the graphics instance. */
    float getContextScale() const;

    //==============================================================================
    /** Retrieves the graphics context this object was created with. */
    GraphicsContext& getGraphicsContext();

    /** Retrieves the factory used for creating graphical objects.

        @return Pointer to a rive::Factory object.
    */
    rive::Factory* getFactory();

    /** Retrieves the renderer used for drawing operations.

        @return Pointer to a rive::Renderer object.
    */
    rive::Renderer* getRenderer();

private:
    // Holds the texture rather than the Image: copying an Image drops its GPU texture.
    // The size is what the paint transform maps: pixels for images and textures, content units for sources.
    struct ImagePaint
    {
        rive::rcp<rive::gpu::Texture> texture;
        Size<float> size;
        AffineTransform transform;
        ImageSampling sampling;
    };

    ImagePaint makeImagePaint (const Image& image, const AffineTransform& imageTransform, ImageSampling sampling);
    ImagePaint makeSourcePaint (PaintSource& source, const AffineTransform& sourceTransform, ImageSampling sampling);
    static ImagePaint makeTexturePaint (const GpuTexture::Ptr& texture, const AffineTransform& textureTransform, ImageSampling sampling);

    struct RenderOptions
    {
        RenderOptions() noexcept = default;

        bool isFillColor() const noexcept
        {
            return isCurrentFillColor;
        }

        bool isStrokeColor() const noexcept
        {
            return isCurrentStrokeColor;
        }

        Color getFillColor() const noexcept
        {
            return fillColor;
        }

        Color getStrokeColor() const noexcept
        {
            return strokeColor;
        }

        bool isFillColorGradient() const noexcept
        {
            return ! isCurrentFillColor;
        }

        bool isStrokeColorGradient() const noexcept
        {
            return ! isCurrentStrokeColor;
        }

        ColorGradient getFillColorGradient() const noexcept
        {
            return fillGradient;
        }

        ColorGradient getStrokeColorGradient() const noexcept
        {
            return strokeGradient;
        }

        bool spreadsFillGradient() const noexcept
        {
            return ! fillImage.has_value() && ! isCurrentFillColor && fillGradient.getSpread() != ColorGradient::Spread::Pad;
        }

        bool spreadsStrokeGradient() const noexcept
        {
            return ! strokeImage.has_value() && ! isCurrentStrokeColor && strokeGradient.getSpread() != ColorGradient::Spread::Pad;
        }

        float getStrokeWidth() const noexcept
        {
            return strokeWidth;
        }

        float getFeather() const noexcept
        {
            return feather;
        }

        const Rectangle<float>& getDrawingArea() const noexcept
        {
            return drawingArea;
        }

        AffineTransform getTransform() const noexcept
        {
            return transform
                .translated (drawingArea.getX(), drawingArea.getY())
                .scaled (scale);
        }

        AffineTransform getFixedTransform() const noexcept
        {
            return AffineTransform()
                .translated (drawingArea.getX(), drawingArea.getY())
                .scaled (scale);
        }

        AffineTransform getTransform (float offsetX, float offsetY) const noexcept
        {
            return AffineTransform::translation (offsetX, offsetY)
                .followedBy (transform)
                .translated (drawingArea.getX(), drawingArea.getY())
                .scaled (scale);
        }

        float scale = 1.0f;
        StrokeJoin join = StrokeJoin::Miter;
        StrokeCap cap = StrokeCap::Butt;
        Color fillColor = 0xff000000;
        Color strokeColor = 0xff000000;
        ColorGradient fillGradient;
        ColorGradient strokeGradient;
        float strokeWidth = 1.0f;
        float feather = 0.0f;
        Rectangle<float> drawingArea;
        AffineTransform transform;
        Path clipPath;
        std::optional<StrokeType> clipStroke;
        AffineTransform clipTransform;
        BlendMode blendMode = BlendMode::SrcOver;
        float additiveAmount = 1.0f;
        float opacity = 1.0f;
        Color tint = 0xffffffff;
        StrokePosition strokePosition = StrokePosition::Center;
        std::optional<ImagePaint> fillImage;
        std::optional<ImagePaint> strokeImage;
        bool isCurrentFillColor = true;
        bool isCurrentStrokeColor = true;
    };

    RenderOptions& currentRenderOptions();
    const RenderOptions& currentRenderOptions() const;

    void setOffscreenDrawingArea();

    void pushState();
    void restoreState();

    void clipPath (rive::RawPath& path);

    bool setupFillPaint (rive::RiveRenderPaint& paint, const RenderOptions& options, const AffineTransform& transform, const Rectangle<float>& paintedArea, Point<float> imageOffset = {});
    bool setupStrokePaint (rive::RiveRenderPaint& paint, const RenderOptions& options, const AffineTransform& transform, const Rectangle<float>& paintedArea, Point<float> imageOffset = {});
    void setupPaintBlend (rive::RiveRenderPaint& paint, const RenderOptions& options);
    bool setupImagePaint (rive::RiveRenderPaint& paint, const ImagePaint& imagePaint, Point<float> imageOffset);
    void applyModulation (const RenderOptions& options);
    void renderStrokePath (const Path& path, const RenderOptions& options, const AffineTransform& transform);
    void renderFillPath (const Path& path, const RenderOptions& options, const AffineTransform& transform);
    bool renderTexture (rive::rcp<rive::gpu::Texture> texture, const Rectangle<float>& targetArea);

    void renderFittedText (const StyledText& text, const Rectangle<float>& rect, rive::RiveRenderPaint* paint, bool replacesStylePaints);
    void renderColorGlyphs (const StyledText& text, const rive::RiveRenderPaint* paint, std::vector<const StyledText::ColorGlyph*>& groupedGlyphs);
    void renderColorGlyphGroup (const StyledText& text, const Rectangle<float>& rect, const StyledText::ColorGlyph& colorGlyph, rive::ColorInt foregroundColor);
    void renderColorGlyphLayer (const StyledText::ColorGlyphLayer& glyphLayer, rive::ColorInt foregroundColor, rive::BlendMode blendMode, float additiveness);
    void renderColorGlyphImage (const Image& image, const rive::Font::ColorGlyphLayer& layer, rive::BlendMode blendMode, float additiveness);

    GraphicsContext& context;

    std::unique_ptr<RenderableTarget> ownedOffscreenTarget;
    RenderableTarget* offscreenTarget = nullptr;

    rive::Factory& factory;
    std::unique_ptr<rive::Renderer> ownedRenderer;
    rive::Renderer& renderer;
    float contextScale = 1.0f;

    Image* offscreenTargetImage = nullptr;
    bool committed = false;

    std::vector<RenderOptions> renderOptions;
    std::size_t renderOptionsDepth = 1;
};

} // namespace yup

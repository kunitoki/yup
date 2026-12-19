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

namespace detail
{

/* Orders the sources of pictures. The source a paint reads is most often the string the paint before read: String::compare()
   tells that without reading it, which a data URI or an inline SVG makes long. */
struct SourceOrder
{
    bool operator() (const String& first, const String& second) const noexcept { return first.compare (second) < 0; }
};

} // namespace detail

namespace
{

const Image& resolveDrawingImage (std::map<String, Image, detail::SourceOrder>& cache, const String& source, const Component* component, const DrawingStyle::ImageResolver& resolver)
{
    if (const auto found = cache.find (source); found != cache.end())
        return found->second;

    Image image;
    const auto trimmed = source.trim();

    if (auto resolved = resolver != nullptr ? resolver (trimmed) : std::nullopt; resolved.has_value() && resolved->isValid())
        image = std::move (*resolved);
    else if (auto loaded = detail::loadSourceImage (component, trimmed); loaded.wasOk())
        image = std::move (loaded.getReference());

    return cache.emplace (source, std::move (image)).first->second;
}

std::shared_ptr<Drawable> resolveDrawingSvg (std::map<String, std::shared_ptr<Drawable>, detail::SourceOrder>& cache,
                                             const String& source,
                                             bool inlineOnly,
                                             const Component* component)
{
    if (const auto found = cache.find (source); found != cache.end())
        return found->second;

    std::shared_ptr<Drawable> drawable;
    const auto trimmed = source.trim();

    if (trimmed.isNotEmpty())
        drawable = detail::loadSourceSvg (component, trimmed, inlineOnly || trimmed.startsWithChar ('<')).valueOr (nullptr);

    cache.emplace (source, drawable);
    return drawable;
}

/* The pixels a unit takes along x and along y under a transform, for a Graphics of a scale. */
Size<float> getPixelsPerUnit (const AffineTransform& transform, float contextScale) noexcept
{
    return { std::hypot (transform.getScaleX(), transform.getShearY()) * contextScale,
             std::hypot (transform.getShearX(), transform.getScaleY()) * contextScale };
}

/* The pixels a unit takes as a shader is told, which is given one number for both directions. */
float getShaderScale (Size<float> pixelsPerUnit) noexcept
{
    return std::sqrt (pixelsPerUnit.getWidth() * pixelsPerUnit.getHeight());
}

/* The pixels a length takes: one at least, and no more than a texture holds. */
int getNumPixels (float length, float pixelsPerUnit, int maxSize) noexcept
{
    const auto pixels = std::ceil (length * pixelsPerUnit);

    return pixels >= 1.0f ? static_cast<int> (jmin (static_cast<double> (pixels), static_cast<double> (maxSize))) : 1;
}

/* Returns an output of a state as the var a property of its type holds. */
var getOutputValue (const ExpressionState& state, int output, ComponentProperty::Type type)
{
    var value;

    DrawingScope::withExpressionType (type, [&] (auto tag)
    {
        using T = typename decltype (tag)::type;
        value = VariantConverter<T>::toVar (state.get (ExpressionOutput<T> { output }));
    });

    return value;
}

/* Returns the numbers an output of a state holds as an array, where they are. */
Span<const float> getOutputNumbers (const ExpressionState& state, int output)
{
    const auto numbers = state.get (ExpressionOutput<ExpressionArrayView<float>> { output });

    return { numbers.data, static_cast<size_t> (jmax (0, numbers.size)) };
}

} // namespace

//==============================================================================
struct DrawingStyle::Node
{
    enum class Kind
    {
        shape,
        image,
        svg,
        repeat,
        layer,
        group,
        clip,
        mask,
        clipShapes,
        pattern,
        marker,
        filter,
        filterPrimitive,
        shader,
        part
    };

    /* A primitive of a filter: what it always does, and the outputs of its program setting the rest. */
    struct FilterPrimitive
    {
        FilterGraph::Primitive base;
        ExpressionOutput<float> deviation, radius, scale, constant, exponent, azimuth, elevation, height, saturate, hueRotate;
        std::array<ExpressionOutput<float>, 4> coefficients;
        ExpressionOutput<Point<float>> offset, position;
        ExpressionOutput<Color> color;
        ExpressionOutput<BlendMode> mode;
    };

    /* What a pattern, a marker or a filtered layer reads from around it, by itself or through what it holds and
       what it is painted with: the turns of repeats, the bounds of levels and the tiles of patterns. It is what
       makes two of its pictures different when the component gives the same. */
    struct Around
    {
        bool isEmpty() const noexcept { return loops.empty() && levels.empty() && patterns.empty(); }

        std::vector<int> loops, levels, patterns;

        // How many repeats drawn turn after turn were compiled before it: the ones it reads of those are around it.
        // And whether it holds some, which run fewer turns the more the ones around it do
        int numLoops = 0;
        bool holdsLoops = false;
    };

    /* A shader a `use` runs: where the style keeps the one it found, and what its block declares with the output of the
       program holding the value of each, none for a property nothing sets. */
    struct ShaderUse
    {
        String name;
        int index = -1;
        std::vector<ShaderProperty> properties;
        std::vector<int> outputs;

        // The uniform block has the time and no property takes its name: the shader is drawn again at every frame
        bool isGivenTime = false;
    };

    bool hasMarkers() const noexcept
    {
        return std::any_of (markers.begin(), markers.end(), [] (int marker) { return marker >= 0; });
    }

    /* Whether what the node paints is not told by its program alone: a part is painted by the component, an image
       is looked for while painting, the markers of a shape are evaluated for every shape having them, and the time
       a shader is given goes by. A tile or a filtered layer that is not static is drawn again at every paint when
       it holds one. */
    bool paintsMoreThanItReads() const noexcept
    {
        return kind == Kind::part
            || kind == Kind::image
            || (kind == Kind::svg && ! svgInlineOnly)
            || hasMarkers()
            || (shader != nullptr && shader->isGivenTime);
    }

    Kind kind = Kind::shape;

    // The element the node was compiled from: its path in the drawing, as problems tell it, its name and its id
    String path;
    String type;
    String id;

    // The group the node is evaluated with, none for a node its element gives nothing to evaluate, and whether it
    // is run as the rows of a repeat. A shape, an image and an SVG also have what the style keeps of them
    ExpressionDrawing drawing;
    int slot = -1;
    int cache = -1;
    bool repeated = false;
    bool svgInlineOnly = false;

    // Whether everything the node is evaluated for was known when compiling: it then never changes
    bool isConstant = true;

    // Repeats holding containers or definitions: they are drawn turn after turn, and this is where the index of
    // the turn is kept
    int loopLevel = -1;

    // Groups drawing their children in a rectangle of their own: the level of its bounds, and how it is mapped.
    // A pattern has one for its tile, and a filtered layer is given the level its first group would take: the
    // levels below it are the bounds their elements read from around them
    int boundsLevel = -1;
    bool mapsToArea = false;
    bool clipsToArea = false;

    // Patterns, markers and filtered layers: what they draw never changes, as their elements only read what they
    // set themselves and what is around them. The others are drawn again when what their elements read changes
    bool isStatic = true;
    std::unique_ptr<Around> around;

    // Layers: the filter they are drawn through, and where the style keeps what it draws of them.
    // Filters: their primitives are their children
    std::unique_ptr<Node> filter;
    int filterIndex = -1;
    std::unique_ptr<FilterPrimitive> filterPrimitive;
    bool linearColors = false;

    // Uses painting a shader, and the primitives of a filter running one
    std::unique_ptr<ShaderUse> shader;

    // Parts: the part of the component that is painted, and whether the element tells where
    Identifier part;
    bool placesPart = false;

    // Markers: how they follow the shape they are drawn on
    bool reversesStart = false;
    bool scalesWithStrokeWidth = true;

    // Shapes: the markers drawn at their start, inner and end vertices
    std::array<int, 3> markers { -1, -1, -1 };

    ExpressionOutput<int> start, end;
    ExpressionOutput<bool> visible;
    ExpressionOutput<float> opacity, strokeWidth, angle;
    ExpressionOutput<BlendMode> blend;
    ExpressionOutput<Color> tint, fill, stroke;
    ExpressionOutput<AffineTransform> transform;
    ExpressionOutput<Rectangle<float>> area, clip, viewBox;
    ExpressionOutput<Size<float>> size;
    ExpressionOutput<Point<float>> reference;
    ExpressionOutput<Path> clipPath, maskPath;
    ExpressionOutput<LayerMaskMode> maskMode;
    ExpressionOutput<String> source;
    ExpressionOutput<Fitting> fitting;
    ExpressionOutput<Justification::Flags> justification;
    std::vector<std::unique_ptr<Node>> children;
    std::vector<std::unique_ptr<Node>> masks;
    std::vector<std::unique_ptr<Node>> clipShapes;

};

/* The elements evaluated together: one program, with what the style feeds it. Those of the drawing make one
   group, and what is evaluated at another time, or more than once, makes its own: the elements a repeat runs
   as its rows, what a repeat draws turn after turn, a pattern, a marker, and what each of them and a filtered
   layer hold. A group none of whose elements has anything to evaluate has no program. */
struct DrawingStyle::Group
{
    /* An input of a program fed from a drawing property: its value, or whether it is set. */
    struct PropertyInput
    {
        int input = -1;
        int property = -1;
        bool isSet = false;
    };

    /* An input of a program fed by the style: the bounds of a level, a pattern, or the index of a turn. */
    struct StyleInput
    {
        int input = -1;
        int index = -1;
    };

    CompiledExpression program;
    bool repeated = false;
    std::vector<PropertyInput> properties;
    std::vector<StyleInput> levels;
    std::vector<StyleInput> patterns;
    std::vector<StyleInput> loops;
};

/* An immutable compiled drawing, shared by the styles of components resolving its symbols alike. */
struct DrawingStyle::Compiled
{
    std::vector<std::unique_ptr<Node>> nodes;
    std::vector<std::unique_ptr<Node>> patterns;
    std::vector<std::unique_ptr<Node>> markers;
    std::vector<Group> groups;

    /* The shapes, and the images and SVGs, a style keeps something of. */
    int numShapes = 0;
    int numMedia = 0;
    std::map<String, const ExpressionType*> symbols;
    std::vector<ComponentProperty> properties;
    String name;

    /* Whether the drawing has a view box: the first of its nodes is then the group mapping it to the bounds. */
    bool hasViewBox = false;

    /* The functions its expressions were given (see PropertyFunctions), told by their number, 0 for none. */
    uint64 functionsSerial = 0;

    /* The parts of the component the drawing places, with whether each could be given bounds when compiling. */
    std::map<String, bool> parts;

    /* The drawings found by name through the resolver, as they were when compiling. */
    std::vector<std::pair<String, DataTree>> dependencies;

    /* A shader found by name through the resolver, with what compiling read of it: its block and, when it was loaded,
       the textures it reads, which tell its pictures from its series, and whether its uniform block has the time.
       The shader itself is kept by each style, which finds its own. */
    struct ShaderDependency
    {
        String name;
        DataTree block;
        bool isLoaded = false;
        StringArray textureNames;
        bool hasTime = false;
    };

    std::vector<ShaderDependency> shaderDependencies;

    /* The nodes running a shader, in the order a style keeps what it found for each. */
    std::vector<const Node*> shaders;

    /* The layers drawn through a filter, in the order a style keeps what it draws of each. */
    std::vector<const Node*> filtered;

    /* The rectangles `bounds` can be: the one of the component, then one per group with bounds of its own. */
    int numLevels = 1;

    /* The repeats drawn turn after turn, each with an index of its own. */
    int numLoops = 0;
};

/* The evaluation state of one group, per style instance. */
struct DrawingStyle::Slot
{
    std::unique_ptr<ExpressionState> state;
    DrawingScope::BoundInputs inputs;

    // The paint the group was last given the component for, and last evaluated for, and the levels and the turns
    // as it was last given them
    uint32 fedSerial = 0;
    uint32 preparedSerial = 0;
    uint32 evaluatedSerial = 0;
    uint32 contextSerial = 0;

    // Whether what it holds may have changed, as it was last asked, and when. And the paint it was first found
    // to read something else than it was evaluated with, none once it is evaluated again
    uint32 checkedSerial = 0;
    uint32 staleSerial = 0;
    bool hasChanged = false;

    // The rows of a repeat: how many of them its shapes last took from the state, none once it is evaluated
    // for something else
    int collectedRows = -1;
};

/* The pictures an image or an SVG element has loaded, per style instance. */
struct DrawingStyle::Media
{
    std::map<String, Image, detail::SourceOrder> imageCache;
    std::map<String, std::shared_ptr<Drawable>, detail::SourceOrder> svgCache;
};

/* What a style keeps for a shader it runs: the shader its resolver found and, for one it paints, the texture it was drawn
   into last with the uniforms it was given. And why the device could not draw it, where it is painted or in the filter
   running it, empty while it is drawn. */
struct DrawingStyle::ShaderState
{
    GpuImageShader::Ptr shader;
    GpuDevice::Ptr device;
    GpuTarget::Ptr target;
    ShaderUniforms drawn;
    String error;

    // The textures holding the series the shader samples, one for each texture it declares
    std::vector<detail::ShaderSeriesTexture> series;
};

/* The picture a shader is painted as: its size in pixels, and the uniforms it is given. */
struct DrawingStyle::ShaderPicture
{
    int width = 0;
    int height = 0;
    ShaderUniforms uniforms;
};

/* What the elements being painted share: the default font, and the area layers cover with the transform they are composited with. */
struct DrawingStyle::PaintContext
{
    const Font& font;
    Rectangle<float> layerArea;
    AffineTransform layerTransform;
};

/* What a tile or a filtered layer was drawn with from around it: the turns, the bounds of the levels and the tiles
   its Node::Around lists, in that order. */
struct DrawingStyle::Surroundings
{
    std::vector<int> turns;
    std::vector<Rectangle<float>> levels;
    std::vector<std::pair<PatternPaint, uint32>> tiles;
};

/* How much of what a raster is asked for it was drawn with: nothing, its elements but not what is made of them,
   or all of it. */
enum class DrawingStyle::KeptFit
{
    none,
    content,
    all
};

/* The rasters a style keeps of a pattern or of a filtered layer: one for each thing it is drawn with in a paint.
   That is one raster, unless the turns of a repeat or the shapes a marker is drawn on give it something else to
   draw. What is painted with a raster is only drawn once the frame ends, so a raster a paint used is not drawn
   again in that paint: another one is. */
template <class Source>
struct DrawingStyle::KeptSources
{
    /* Returns the raster drawn with what is asked for, to be painted with as it is. Failing that, one this paint
       did not use, the closest to what is asked for, or a new one: it has to be drawn again. */
    template <class Fit, class Make>
    std::pair<Source*, KeptFit> take (uint32 paintSerial, Fit&& fit, Make&& make)
    {
        if (usedSerial != paintSerial)
        {
            usedSerial = paintSerial;
            last = 0;
        }

        Source* spare = nullptr;
        auto spareFit = KeptFit::none;
        const auto numSources = sources.size();
        const auto first = last;
        auto spareIndex = numSources;

        // A paint asks for them in the order the one before did: the one found last, then the ones after it. Past
        // a few of them only one to draw again is looked for, so that many turns changing together stay cheap
        static constexpr size_t maxAsked = 32;

        for (size_t i = 0; i < numSources; ++i)
        {
            const auto index = (first + i) % numSources;
            auto& source = *sources[index];
            const bool isFree = source.usedSerial != paintSerial;

            if (i >= maxAsked)
            {
                if (spare != nullptr)
                    break;

                if (isFree)
                {
                    spare = std::addressof (source);
                    spareIndex = index;
                    break;
                }

                continue;
            }

            const auto sourceFit = fit (source);

            if (sourceFit == KeptFit::all)
            {
                last = index;
                source.usedSerial = paintSerial;
                return { std::addressof (source), sourceFit };
            }

            if (isFree && (spare == nullptr || sourceFit > spareFit))
            {
                spare = std::addressof (source);
                spareFit = sourceFit;
                spareIndex = index;
            }
        }

        if (spare == nullptr)
            spare = sources.emplace_back (make()).get();

        last = spareIndex;
        spare->usedSerial = paintSerial;
        return { spare, spareFit };
    }

    /* Lets go of the rasters a paint did not use, when it used some. */
    void trim (uint32 paintSerial)
    {
        if (usedSerial != paintSerial || sources.size() < 2)
            return;

        std::erase_if (sources, [paintSerial] (const auto& source)
        {
            return source->usedSerial != paintSerial;
        });

        last = 0;
    }

    /* Has every raster drawn again before it is painted with, each told from what it was by a number of its own. */
    void drawAgain (uint32& numRevisions)
    {
        for (auto& source : sources)
        {
            source->markDirty();
            source->revision = ++numRevisions;
        }
    }

    std::vector<std::unique_ptr<Source>> sources;
    size_t last = 0;

    // The paint the rasters were last taken in, and the one their elements were last asked in whether they changed
    uint32 usedSerial = 0;
    uint32 askedSerial = 0;
};

/* Draws the tile of a pattern for the shapes it paints. */
struct DrawingStyle::PatternSource final : PaintSource
{
    PatternSource (DrawingStyle& ownerToUse, const Node& nodeToDraw)
        : owner (ownerToUse)
        , node (nodeToDraw)
    {
    }

    Size<float> getContentSize() const override { return tile.getSize(); }

    void paintContent (Graphics& g) override { owner.drawPattern (g, *this); }

    DrawingStyle& owner;
    const Node& node;
    Rectangle<float> tile, contentBounds;
    AffineTransform contentTransform;
    PatternPaint paint;

    // What the tile was last asked to be drawn with, beside what its programs read of the component: the font, and
    // what is around the pattern. And the paint it was last used in, with the number telling it from what it was
    Font font;
    Surroundings around;
    uint32 usedSerial = 0;
    uint32 revision = 0;
};

/* The tiles kept of a pattern, and the one the shapes being drawn are painted with. */
struct DrawingStyle::PatternSources final : KeptSources<PatternSource>
{
    PatternSource* current = nullptr;
    uint32 preparedSerial = 0;
    uint32 preparedContext = 0;
};

/* Draws the elements of a layer for its filter. */
struct DrawingStyle::FilterSource final : PaintSource
{
    /* What the elements take from the Graphics the layer is drawn in when they set no paint of their own. */
    struct Paint
    {
        Color fill, stroke;
        StrokeType strokeType;
        float feather = 0.0f;

        bool operator== (const Paint&) const = default;
    };

    FilterSource (DrawingStyle& ownerToUse, const Node& nodeToDraw)
        : owner (ownerToUse)
        , node (nodeToDraw)
    {
    }

    Size<float> getContentSize() const override { return region.getSize(); }

    void paintContent (Graphics& g) override { owner.drawFilteredContent (g, *this); }

    DrawingStyle& owner;
    const Node& node;
    Rectangle<float> region;
    const Graphics* parent = nullptr;
    int numRows = 1;

    // What the elements were last asked to be drawn with, beside what their programs read of the component
    Font font;
    Paint paint;
    int numLoopTurns = 1;
    Surroundings around;
    uint32 usedSerial = 0;
    uint32 revision = 0;
};

/* What is kept of a filtered layer, and its filter as the paint going on gives it: the primitives are written again
   over those of the last paint, and a raster is only given them when it has others. */
struct DrawingStyle::FilterSources final : KeptSources<FilterSource>
{
    FilterGraph graph;
};

/* Tells a style that a file read through the document of its component changed. */
struct DrawingStyle::DocumentLink final : ComponentDocument::Listener
{
    explicit DocumentLink (DrawingStyle& ownerToUse)
        : owner (ownerToUse)
    {
    }

    void documentAssetChanged (ComponentDocument&, const String& path) override
    {
        owner.forgetPictures (path);
    }

    DrawingStyle& owner;
};

//==============================================================================
/* Lowers a drawing tree into the programs of its groups of elements, failing with the path of the offending element. */
class DrawingStyle::Compiler
{
public:
    Compiler (ExpressionContext& contextToUse,
              const DrawingScope& drawingScopeToUse,
              const DrawingResolver& drawingResolverToUse,
              const ShaderResolver& shaderResolverToUse,
              const PropertyFunctions* functionsToUse,
              Compiled& resultToBuild)
        : context (contextToUse)
        , drawingScope (drawingScopeToUse)
        , drawingResolver (drawingResolverToUse)
        , shaderResolver (shaderResolverToUse)
        , functions (functionsToUse)
        , result (resultToBuild)
    {
        result.functionsSerial = functions != nullptr ? functions->getSerial() : 0;
    }

    Result compile (const DataTree& drawing, DataTreeDiagnostic* failure = nullptr)
    {
        context.setSymbolResolver ([this] (const String& name)
        {
            return resolveSymbol (name);
        });

        auto outcome = Result::ok();

        try
        {
            if (drawing.getType().toString() != "drawing")
                fail ("The root element must be a 'drawing'", drawing);

            const auto name = drawing.getProperty ("name").toString();
            const auto path = name.isNotEmpty() ? name : String ("drawing");

            Scope scope;
            scope.functions = functions;
            scope.frame->symbols["objectBounds"] = { objectBoundsSymbol };

            expansions.push_back (drawing);
            currentGroup = addGroup (false);
            compileDrawing (drawing, path, std::move (scope), nullptr, result.nodes);
            finishGroups();
            result.name = name;
            result.hasViewBox = drawing.hasProperty ("viewBox");
            result.numLevels = numLevels;
            result.numLoops = numLoops;
        }
        catch (const Error& error)
        {
            if (failure != nullptr)
            {
                *failure = DataTreeDiagnostic {
                    .message = error.message,
                    .element = error.element.isValid() ? error.element : drawing,
                    .property = error.property
                };
            }

            outcome = Result::fail (error.message);
        }

        context.setSymbolResolver (nullptr);
        return outcome;
    }

    /* Lists the elements with the tables their properties are checked with. */
    static std::vector<ElementDescription> describeElements()
    {
        std::vector<ElementDescription> elements;

        for (const auto* type : { "rect", "ellipse", "circle", "arc", "line", "path", "polygon", "star", "vertex", "text" })
        {
            const auto* shape = findShape (type);
            elements.push_back ({ type, "shape", shape->geometry, getShapeProperties (*shape) });
        }

        {
            const auto* anchored = findShape ("text", true);
            elements.push_back ({ "text", "shape", anchored->geometry, getShapeProperties (*anchored) });
        }

        for (const auto& kind : getElementKinds())
        {
            auto properties = kind.properties;

            if (std::strcmp (kind.type, "group") == 0 || std::strcmp (kind.type, "use") == 0)
                addPropertyNames (properties, getInheritablePaint());

            elements.push_back ({ kind.type, kind.role, {}, properties });
        }

        // A use paints a shader as it paints a drawing, and runs one as a primitive of a filter
        elements.push_back ({ "use", "media", {}, getShaderUseProperties() });

        for (const auto& [type, primitive] : getFilterPrimitives())
        {
            auto properties = getFilterPrimitiveProperties();
            properties.addArray (primitive.second);
            elements.push_back ({ type, "filterPrimitive", {}, properties });
        }

        elements.push_back ({ "use", "filterPrimitive", {}, getShaderPrimitiveProperties (2) });

        return elements;
    }

    static StringArray listShapePaint()
    {
        StringArray names;
        addPropertyNames (names, getCommonPaint());
        return names;
    }

private:
    struct Error
    {
        String message;
        DataTree element;
        Identifier property;
    };

    /* A statement of a program, and the element property it comes from, for the problems compiling it finds. */
    struct Statement
    {
        Expression node;
        String label;
        DataTree element;
        Identifier property;

        // The let of the drawing it declares, when it is one: a group declares each once, for all its elements
        int let = -1;
    };

    using Statements = std::vector<Statement>;

    /* An input the compiler declares itself, fed from a drawing property rather than the component. */
    struct PropertyInput
    {
        const ExpressionType* type = nullptr;
        int property = -1;
        bool isSet = false;
    };

    /* What a value reads of what the compiler declares: the lets, by index, and the bounds of the shape it paints. */
    struct Uses
    {
        void add (const Uses& other)
        {
            lets.insert (lets.end(), other.lets.begin(), other.lets.end());
            objectBounds = objectBounds || other.objectBounds;
        }

        std::vector<int> lets;
        bool objectBounds = false;
    };

    /* A property value ready to be part of a program, and what it reads. */
    struct Value
    {
        Expression expression;
        Uses uses;
    };

    /* A paint property a group sets for its children: an expression, a pattern or a marker, or no paint at all. */
    struct Inherited
    {
        Value value;
        int definition = -1;
        bool isNone = false;
    };

    /* A let of the drawing, `_letN` being the one at the index N, and the lets it reads: all declared before it. */
    struct Let
    {
        Statement statement;
        std::vector<int> uses;
    };

    struct Frame;

    /* A pattern or a marker compiled where it is defined, or a drawing compiled where it is used,
       seeing the names that were visible where it is defined. */
    struct Definition
    {
        int index = -1;
        DataTree drawing;
        std::shared_ptr<const Frame> closure;
    };

    /* A visible name: the internal name it is read as, the let it is when it is one, and whether
       the scope declared it itself, so that it can't be declared again. */
    struct Symbol
    {
        String name;
        int let = -1;
        bool isDeclared = false;
    };

    /* What a scope adds to the scopes around it: the names it makes visible and the definitions
       they can refer to. The rest is found walking up the parents, so entering a scope copies nothing. */
    struct Frame
    {
        explicit Frame (std::shared_ptr<const Frame> parentToUse = nullptr)
            : parent (std::move (parentToUse))
        {
        }

        std::shared_ptr<const Frame> parent;
        std::map<String, Symbol> symbols;
        std::map<String, Definition> definitions;
    };

    /* What is visible to an element: the frame of what its scope declares, on top of the ones
       around it, the paint set by the groups around it and the level of its `bounds`. */
    struct Scope
    {
        explicit Scope (std::shared_ptr<const Frame> parent = nullptr)
            : frame (std::make_shared<Frame> (std::move (parent)))
        {
        }

        Scope enter() const
        {
            Scope inner (frame);
            inner.inherited = inherited;
            inner.boundsLevel = boundsLevel;
            inner.functions = functions;
            return inner;
        }

        std::shared_ptr<Frame> frame;
        std::map<String, Inherited> inherited;
        int boundsLevel = 0;

        // The functions the expressions call, which give way to what they are made of
        const PropertyFunctions* functions = nullptr;
    };

    /* A property compiled into the program of an element: the output it is written to, and the
       function it is given to first when there is one. */
    struct PropertyEntry
    {
        String name;
        Identifier property;
        String output;
        String function;
    };

    /* A shape: its geometry properties (`name=default` when optional), the statements drawing it
       from the `_name` locals holding them or the path it draws, the paint properties it adds
       (`property:output`), the bounding box of its geometry and whether markers follow it. What
       compiling one needs of these is worked out once, when the shape is listed. */
    struct Shape
    {
        /* A geometry property: the local holding it, the type it is given to when it is a point or a rect, and its default. */
        struct Geometry
        {
            String name;
            Identifier property;
            String local;
            const char* type = nullptr;
            std::optional<Expression> fallback;
        };

        Shape (const char* typeToUse,
               StringArray geometryToUse,
               const char* loweringText,
               const char* shapePathText,
               StringArray paintToUse,
               const char* objectBoundsText,
               bool acceptsMarkersToUse = false)
            : type (typeToUse)
            , geometry (std::move (geometryToUse))
            , paint (std::move (paintToUse))
            , acceptsMarkers (acceptsMarkersToUse)
        {
            for (const auto& entry : geometry)
            {
                const auto name = entry.upToFirstOccurrenceOf ("=", false, false);
                const auto fallback = entry.fromFirstOccurrenceOf ("=", false, false);

                geometryProperties.push_back ({ name,
                                                Identifier (name),
                                                "_" + name,
                                                findGeometryType (type, name),
                                                fallback.isNotEmpty() ? std::optional<Expression> (parseStatic (fallback)) : std::nullopt });
            }

            if (loweringText != nullptr)
                lowering = parseStatements (loweringText);

            if (shapePathText != nullptr)
                shapePath = parseStatic (shapePathText);

            if (objectBoundsText != nullptr)
                objectBounds = parseStatic (objectBoundsText);

            // The paint of the shape comes before the one every shape takes
            for (const StringArray* table : { static_cast<const StringArray*> (&paint), &getCommonPaint() })
                for (const auto& entry : makePropertyEntries (*table))
                    paintOutputs.emplace (entry.name, entry.output);

            allowed = getShapeProperties (*this);

            for (const auto& property : geometryProperties)
                allowed.add (property.name);

            addPropertyNames (allowed, getCommonPaint());
        }

        bool hasGeometry (const String& property) const
        {
            return std::any_of (geometryProperties.begin(), geometryProperties.end(), [&property] (const Geometry& candidate)
            {
                return candidate.name == property;
            });
        }

        /* Returns the output a paint property is written to, or an empty text when the shape doesn't take it. */
        String findPaintOutput (const String& property) const
        {
            const auto found = paintOutputs.find (property);
            return found != paintOutputs.end() ? found->second : String();
        }

        const char* type;
        StringArray geometry;
        StringArray paint;
        bool acceptsMarkers = false;

        std::vector<Geometry> geometryProperties;
        std::vector<Expression> lowering;
        std::optional<Expression> shapePath, objectBounds;
        std::map<String, String> paintOutputs;
        StringArray allowed;
    };

    /* Where a drawing is painted by a `use`, which sets its properties. */
    struct UseSite
    {
        const DataTree& element;
        const String& path;
        const Scope& scope;
    };

    /* Where the children of an element are: only shapes are allowed inside a clip path and inside a repeat
       running them as rows. A repeat drawn turn after turn holds what a group does. */
    enum class Placement
    {
        normal,
        repeat,
        clipShapes
    };

    /* Where the elements a layer or a clip keeps apart from the ones it draws go. */
    struct Sinks
    {
        Sinks (std::vector<std::unique_ptr<Node>>* masksToFill = nullptr, std::vector<std::unique_ptr<Node>>* clipShapesToFill = nullptr, std::unique_ptr<Node>* filterToSet = nullptr)
            : masks (masksToFill)
            , clipShapes (clipShapesToFill)
            , filter (filterToSet)
        {
        }

        std::vector<std::unique_ptr<Node>>* masks;
        std::vector<std::unique_ptr<Node>>* clipShapes;
        std::unique_ptr<Node>* filter;
    };

    static constexpr const char* objectBoundsSymbol = "_objectBounds";
    static constexpr const char* levelPrefix = "_bounds";
    static constexpr const char* patternPrefix = "_pattern";
    static constexpr const char* loopPrefix = "_loop";
    static constexpr const char* uniformPrefix = "_uniform_";
    static constexpr int maxUseDepth = 32;

    //==============================================================================
    [[noreturn]] static void fail (const String& message, const DataTree& element = {}, const Identifier& property = {})
    {
        throw Error { message, element, property };
    }

    static const Shape* findShape (const String& type, bool isAnchoredText = false)
    {
        static const StringArray fittedTextPaint { "font:labelFont", "justification:labelJustification", "stroke:labelStroke", "letterSpacing:labelLetterSpacing" };
        static const StringArray anchoredTextPaint { "font:labelFont", "textAnchor:labelTextAnchor", "stroke:labelStroke", "letterSpacing:labelLetterSpacing" };

        static const std::vector<Shape> shapes {
            { "rect", { "bounds" }, "rect = _bounds;", {}, { "cornerRadius", "topLeftRadius", "topRightRadius", "bottomLeftRadius", "bottomRightRadius", "cornerSize" }, "_bounds" },
            { "ellipse", { "bounds" }, "ellipse = _bounds;", {}, {}, "_bounds" },
            { "circle", { "center", "radius" }, "point = _center; radius = _radius;", {}, {}, "rect (_center.x - _radius, _center.y - _radius, _radius * 2, _radius * 2)" },
            { "arc", { "center", "radius", "from", "to" }, {}, "path().addArc (rect (_center.x - _radius, _center.y - _radius, _radius * 2, _radius * 2), _from, _to, true)", {}, {} },
            { "line", { "from", "to" }, "line = line (_from, _to);", {}, {}, "rect (min (_from.x, _to.x), min (_from.y, _to.y), abs (_to.x - _from.x), abs (_to.y - _from.y))", true },
            { "path", { "data" }, {}, "path (_data)", {}, {}, true },
            { "polygon", { "center", "sides", "radius", "angle=0" }, {}, "path().addPolygon (_center, _sides, _radius, _angle)", {}, {} },
            { "star", { "center", "points", "innerRadius", "outerRadius", "angle=0" }, {}, "path().addStar (_center, _points, _innerRadius, _outerRadius, _angle)", {}, {} },
            { "vertex", { "at" }, "vertex = _at;", {}, { "series", "base:vertexBase", "smooth:vertexSmooth" }, {} },
            { "text", { "bounds", "text" }, "labelRect = _bounds; label = _text;", {}, fittedTextPaint, "_bounds" }
        };

        static const Shape anchoredText { "text", { "anchor", "text" }, "labelAnchor = _anchor; label = _text;", {}, anchoredTextPaint, {} };

        if (isAnchoredText)
            return &anchoredText;

        for (const auto& shape : shapes)
            if (type == shape.type)
                return &shape;

        return nullptr;
    }

    static const StringArray& getCommonPaint()
    {
        static const StringArray paint { "fill", "fillGradient", "stroke", "strokeGradient", "strokeWidth", "strokeMiterLimit", "strokePosition",
                                         "dash:strokeDash", "dashOffset:strokeDashOffset", "cap:strokeCap",
                                         "join:strokeJoin", "feather", "opacity", "blend", "tint", "transform", "clip", "clipPath", "visible",
                                         "fillPattern", "strokePattern", "fillOpacity", "strokeOpacity" };
        return paint;
    }

    /* The paint properties a group sets for the shapes inside it, with the output checking their values. */
    static const StringArray& getInheritablePaint()
    {
        static const StringArray paint { "fill", "fillGradient", "fillPattern", "fillOpacity", "stroke", "strokeGradient", "strokePattern", "strokeOpacity",
                                         "strokeWidth", "strokeMiterLimit", "dash:strokeDash", "dashOffset:strokeDashOffset", "cap:strokeCap", "join:strokeJoin",
                                         "feather", "font:labelFont", "textAnchor:labelTextAnchor", "letterSpacing:labelLetterSpacing",
                                         "markerStart", "markerMid", "markerEnd" };
        return paint;
    }

    static void addPropertyNames (StringArray& names, const StringArray& table)
    {
        for (const auto& entry : table)
            names.add (entry.upToFirstOccurrenceOf (":", false, false));
    }

    /* Reads a table of `property`, `property:output` for one written to an output of another name,
       or `property:output:function` for one given to a function first. */
    static std::vector<PropertyEntry> makePropertyEntries (const StringArray& table)
    {
        std::vector<PropertyEntry> entries;
        entries.reserve (static_cast<size_t> (table.size()));

        for (const auto& entry : table)
        {
            const auto fields = StringArray::fromTokens (entry, ":", "");
            entries.push_back ({ fields[0], Identifier (fields[0]), fields.size() > 1 ? fields[1] : fields[0], fields.size() > 2 ? fields[2] : String() });
        }

        return entries;
    }

    static const std::vector<PropertyEntry>& getInheritablePaintEntries()
    {
        static const auto entries = makePropertyEntries (getInheritablePaint());
        return entries;
    }

    /* The properties a group or a use takes: its own, and the paint it hands down. */
    static StringArray getPaintingContainerProperties (const char* type)
    {
        auto properties = getElementProperties (type);
        addPropertyNames (properties, getInheritablePaint());
        return properties;
    }

    /* Parses a text the compiler itself is made of: these are parsed once and kept. */
    static Expression parseStatic (const String& text)
    {
        auto parsed = Expression::parse (text);
        jassert (parsed.wasOk());
        return parsed.wasOk() ? parsed.getReference() : Expression();
    }

    static std::vector<Expression> parseStatements (const String& text)
    {
        const auto program = parseStatic (text);

        if (program.getKind() != Expression::Kind::block)
            return { program };

        std::vector<Expression> statements;

        for (int i = 0; i < program.getNumInputs(); ++i)
            statements.push_back (program.getInput (i));

        return statements;
    }

    /* An element that is not a shape: what it is for a tool listing it, and the properties it
       takes. A group and a use also take the paint they hand down, and a use the properties of
       the drawing it paints. */
    struct ElementKind
    {
        const char* type;
        const char* role;
        StringArray properties;
    };

    static const std::vector<ElementKind>& getElementKinds()
    {
        static const StringArray media { "id", "bounds", "source", "fitting", "justification", "opacity", "blend", "tint", "transform", "clip", "clipPath", "visible" };

        static const std::vector<ElementKind> kinds {
            { "drawing", "container", { "id", "name", "viewBox", "fitting", "justification" } },
            { "property", "declaration", { "id", "name", "type", "value" } },
            { "let", "declaration", { "id", "name", "value" } },
            { "repeat", "container", { "id", "name", "from", "to" } },
            { "group", "container", { "id", "transform", "visible", "opacity", "blend", "color" } },
            { "viewport", "container", { "id", "bounds", "viewBox", "fitting", "justification", "visible" } },
            { "use", "container", { "id", "drawing", "bounds", "transform", "visible", "opacity", "blend", "color" } },
            { "layer", "container", { "id", "opacity", "blend", "clip", "clipPath", "mask", "maskMode", "visible" } },
            { "clip", "container", { "id", "bounds", "rect", "path", "clipPath", "visible" } },
            { "mask", "container", { "id", "mode", "maskMode", "visible" } },
            { "clipPath", "container", { "id" } },
            { "pattern", "definition", { "id", "name", "tile", "viewBox", "fitting", "justification", "transform" } },
            { "marker", "definition", { "id", "name", "size", "ref", "viewBox", "orient", "units" } },
            { "filter", "filter", { "id", "bounds", "linearColors" } },
            { "part", "media", { "id", "name", "bounds", "fill", "stroke", "strokeWidth", "opacity", "blend", "tint", "transform", "clip", "clipPath", "visible" } },
            { "image", "media", media },
            { "svg", "media", [] { auto properties = media; properties.add ("data"); return properties; }() }
        };

        return kinds;
    }

    static const StringArray& getElementProperties (const char* type)
    {
        const auto& kinds = getElementKinds();
        const auto found = std::find_if (kinds.begin(), kinds.end(), [type] (const ElementKind& kind)
        {
            return std::strcmp (kind.type, type) == 0;
        });

        jassert (found != kinds.end());
        return found->properties;
    }

    /* The primitives a filter is made of: what each does, and the properties it takes on top of
       the ones they all take. */
    static const std::map<String, std::pair<FilterGraph::Type, StringArray>>& getFilterPrimitives()
    {
        using Type = FilterGraph::Type;

        static const std::map<String, std::pair<Type, StringArray>> kinds {
            { "blur", { Type::blur, { "deviation" } } },
            { "offset", { Type::offset, { "offset" } } },
            { "flood", { Type::flood, { "color" } } },
            { "colorMatrix", { Type::colorMatrix, { "saturate", "hueRotate", "luminanceToAlpha", "matrix" } } },
            { "composite", { Type::composite, { "in2", "operator", "k1", "k2", "k3", "k4" } } },
            { "blend", { Type::blend, { "in2", "mode" } } },
            { "morphology", { Type::morphology, { "radius", "dilate" } } },
            { "lighting", { Type::lighting, { "scale", "constant", "specular", "exponent", "color", "azimuth", "elevation", "position", "height" } } },
            { "displacement", { Type::displacement, { "in2", "scale", "xChannel", "yChannel" } } },
            { "dropShadow", { Type::dropShadow, { "offset", "deviation", "color" } } }
        };

        return kinds;
    }

    static StringArray getFilterPrimitiveProperties()
    {
        return { "id", "in", "result" };
    }

    /* What a `use` takes to paint a shader, on top of the properties the shader declares: where it is painted, and how. */
    static const StringArray& getShaderUseProperties()
    {
        static const StringArray properties { "id", "drawing", "bounds", "transform", "visible", "opacity", "blend", "clip", "clipPath" };
        return properties;
    }

    /* What a `use` takes to run a shader in a filter, on top of the properties the shader declares: a second picture
       for a shader reading two. None of them is an expression. */
    static StringArray getShaderPrimitiveProperties (int numTextures)
    {
        auto properties = getFilterPrimitiveProperties();
        properties.add ("drawing");

        if (numTextures > 1)
            properties.add ("in2");

        return properties;
    }

    /* The properties a shape takes on top of its geometry and of the paint every shape takes. */
    static StringArray getShapeProperties (const Shape& shape)
    {
        StringArray properties { "id", "color" };
        addPropertyNames (properties, shape.paint);

        if (std::strcmp (shape.type, "text") == 0)
            properties.addArray ({ "maxLength", "maxWidth", "ellipsis" });

        if (shape.acceptsMarkers)
            properties.addArray ({ "markerStart", "markerMid", "markerEnd" });

        return properties;
    }

    static bool isFillPaint (const String& property) noexcept
    {
        return property == "fill" || property == "fillGradient" || property == "fillPattern";
    }

    static bool isStrokePaint (const String& property) noexcept
    {
        return property == "stroke" || property == "strokeGradient" || property == "strokePattern";
    }

    static bool isPatternProperty (const String& property) noexcept
    {
        return property == "fillPattern" || property == "strokePattern";
    }

    static int getMarkerIndex (const String& property) noexcept
    {
        return property == "markerStart" ? 0 : (property == "markerMid" ? 1 : (property == "markerEnd" ? 2 : -1));
    }

    /* `none` removes a paint, a pattern or a marker, instead of being read as an expression. */
    static bool isNone (const DataTree& element, const Identifier& property)
    {
        return element.getProperty (property).toString().trim() == "none";
    }

    static Expression wrapForOutput (const String& output, const Expression& value)
    {
        return output == "strokeDash" ? Expression::call ("dash", { value }) : value;
    }

    /* The type a geometry property is of when it is a point or a rect, or nullptr. The shapes read the
       members of these, which an array of numbers lacks until it is given to one. Naming the type around
       a value already of it adds nothing to the program. */
    static const char* findGeometryType (const char* shapeType, const String& property)
    {
        if (property == "bounds")
            return "rect";

        if (property == "center" || property == "anchor" || property == "at")
            return "point";

        return std::strcmp (shapeType, "line") == 0 && (property == "from" || property == "to") ? "point" : nullptr;
    }

    static String levelSymbol (int level)
    {
        return level == 0 ? String ("bounds") : levelPrefix + String (level);
    }

    /* Returns the number after the prefix of a name like `_bounds3`, or -1 for other names. */
    static int parseIndexedName (const String& name, const char* prefix)
    {
        const auto number = name.fromFirstOccurrenceOf (prefix, false, false);
        return name.startsWith (prefix) && number.isNotEmpty() && number.containsOnly ("0123456789") ? number.getIntValue() : -1;
    }

    static void eraseInherited (std::map<String, Inherited>& inherited, bool (*matches) (const String&) noexcept)
    {
        std::erase_if (inherited, [matches] (const auto& entry)
        {
            return matches (entry.first);
        });
    }

    /* What the statements of an element assign in the program of its group, by the names they assign, and the
       type of the last. */
    struct NodeOutputs
    {
        int find (StringRef name) const
        {
            for (const auto& [known, index] : named)
                if (known == name)
                    return index;

            return -1;
        }

        CompiledExpression program;
        std::vector<std::pair<String, int>> named;
        const ExpressionType* lastType = nullptr;
    };

    template <class T>
    static ExpressionOutput<T> findOutput (const NodeOutputs& outputs, StringRef name)
    {
        const auto index = outputs.find (name);
        const auto* type = index >= 0 ? outputs.program.getOutputType (index) : nullptr;

        return type != nullptr && type->is<T>() ? ExpressionOutput<T> { index } : ExpressionOutput<T> {};
    }

    /* A group being compiled: its program, the lets it has declared, and the pattern, the marker or the filtered
       layer its elements are drawn for, if any. */
    struct GroupBuild
    {
        GroupBuild (const ExpressionContext& contextToUse, Node* ownerToUse, bool isRepeated)
            : builder (contextToUse)
            , owner (ownerToUse)
            , repeated (isRepeated)
        {
        }

        ExpressionProgramBuilder builder;
        std::vector<bool> declaredLets;
        Node* owner = nullptr;
        bool repeated = false;
    };

    /* Compiles what follows into a group of its own, until it goes. */
    struct GroupScope
    {
        explicit GroupScope (Compiler& compilerToUse, bool repeated = false)
            : compiler (compilerToUse)
            , previous (compilerToUse.currentGroup)
        {
            compiler.currentGroup = compiler.addGroup (repeated);
        }

        ~GroupScope()
        {
            compiler.currentGroup = previous;
        }

        Compiler& compiler;
        const int previous;
    };

    int addGroup (bool repeated)
    {
        groups.push_back (std::make_unique<GroupBuild> (context, owner, repeated));
        return static_cast<int> (groups.size()) - 1;
    }

    //==============================================================================
    static String elementPath (const String& parentPath, const DataTree& element, int index)
    {
        return parentPath + "/" + element.getType().toString()
             + (element.hasProperty ("id") ? "#" + element.getProperty ("id").toString() : "[" + String (index) + "]");
    }

    static void checkElement (const DataTree& element, const String& path, const StringArray& allowed, bool allowChildren)
    {
        for (int i = 0; i < element.getNumProperties(); ++i)
        {
            const auto propertyName = element.getPropertyName (i);
            const auto property = propertyName.toString();

            if (! allowed.contains (property))
                fail (path + ": unknown property '" + property + "'", element, propertyName);
        }

        if (! allowChildren && element.getNumChildren() > 0)
            fail (path + ": a '" + element.getType().toString() + "' can't have children", element.getChild (0));
    }

    static String getRequired (const DataTree& element, const Identifier& property, const String& path)
    {
        if (! element.hasProperty (property))
            fail (path + ": missing the required property '" + property.toString() + "'", element);

        return element.getProperty (property).toString();
    }

    static String parseName (const DataTree& element, const String& path)
    {
        static const String letters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");

        const auto name = getRequired (element, "name", path);

        if (name.isEmpty() || ! letters.containsChar (name[0]) || ! name.containsOnly (letters + "0123456789_"))
            fail (path + ".name: '" + name + "' is not a valid name, use letters, digits and '_', starting with a letter", element, "name");

        return name;
    }

    static const Symbol* findSymbol (const Scope& scope, const String& name)
    {
        for (const auto* frame = scope.frame.get(); frame != nullptr; frame = frame->parent.get())
            if (const auto found = frame->symbols.find (name); found != frame->symbols.end())
                return &found->second;

        return nullptr;
    }

    /* Parses a property as a single expression, ready to be part of a program. References to
       lets are renamed to their internal names. */
    static Value parseValue (const DataTree& element, const Identifier& property, const String& path, const Scope& scope, bool isShapePaint = false)
    {
        const auto label = path + "." + property.toString();
        const auto text = getRequired (element, property, path);

        int offset = 0;
        auto parsed = Expression::parseExpression (text, offset);

        if (parsed.failed())
            fail (label + ": " + parsed.getErrorMessage(), element, property);

        if (offset != (int) text.getNumBytesAsUTF8())
            fail (label + ": unexpected text after the expression", element, property);

        if (scope.functions != nullptr && scope.functions->mayBeCalledBy (text))
        {
            parsed = scope.functions->inlineCalls (parsed.getReference());

            if (parsed.failed())
                fail (label + ": " + parsed.getErrorMessage(), element, property);
        }

        Value value { parsed.getReference(), {} };
        StringArray renamed;

        for (const auto& reference : parsed.getReference().getReferencedSymbols())
        {
            const auto name = reference.upToFirstOccurrenceOf (".", false, false);
            const auto* symbol = findSymbol (scope, name);

            if (symbol == nullptr || renamed.contains (symbol->name))
                continue;

            value.expression = value.expression.withRenamedSymbol (name, symbol->name);
            renamed.add (symbol->name);

            if (symbol->let >= 0)
                value.uses.lets.push_back (symbol->let);

            value.uses.objectBounds = value.uses.objectBounds || symbol->name == objectBoundsSymbol;
        }

        if (! isShapePaint && value.uses.objectBounds)
            fail (label + ": 'objectBounds' can only be read by the paint properties of a shape, or of the groups around it", element, property);

        return value;
    }

    /* Returns the lets the given ones are, with the lets they read, directly or through other lets,
       in declaration order. Compiling only those keeps each program small. */
    Statements selectLets (const Uses& uses)
    {
        selectedLets.clear();
        pendingLets.assign (uses.lets.begin(), uses.lets.end());
        letIsSelected.resize (lets.size(), false);

        while (! pendingLets.empty())
        {
            const auto index = pendingLets.back();
            pendingLets.pop_back();

            if (letIsSelected[static_cast<size_t> (index)])
                continue;

            letIsSelected[static_cast<size_t> (index)] = true;
            selectedLets.push_back (index);

            const auto& read = lets[static_cast<size_t> (index)].uses;
            pendingLets.insert (pendingLets.end(), read.begin(), read.end());
        }

        // A let is declared after the ones it reads, so the order of the indices is the one of the declarations
        std::sort (selectedLets.begin(), selectedLets.end());

        Statements statements;
        statements.reserve (selectedLets.size());

        for (const auto index : selectedLets)
        {
            statements.push_back (lets[static_cast<size_t> (index)].statement);
            statements.back().let = index;
            letIsSelected[static_cast<size_t> (index)] = false;
        }

        return statements;
    }

    /* Returns a compiler error without the `line:column:` it starts with when its node was parsed from a text. */
    static String withoutPosition (const String& error)
    {
        auto text = error.getCharPointer();

        for (int part = 0; part < 2; ++part)
        {
            if (! text.isDigit())
                return error;

            while (text.isDigit())
                ++text;

            if (*text != ':')
                return error;

            ++text;
        }

        return String (text).trimStart();
    }

    /* Adds statements to the program of a group: the lets of the drawing once for the group, where every element
       after finds them, and the others in a scope, so that the next element assigns the same outputs anew. What a
       discarded scope assigns is taken back: its statements are only compiled for the problems they have. */
    NodeOutputs addStatements (GroupBuild& group, const Statements& statements, const DataTree& fallbackElement, bool discards)
    {
        NodeOutputs outputs { group.builder.getProgram(), {}, nullptr };
        bool isInScope = false;

        for (const auto& statement : statements)
        {
            if (statement.let >= 0)
            {
                // The lets come before what reads them
                jassert (! isInScope);

                if (group.declaredLets.size() < lets.size())
                    group.declaredLets.resize (lets.size(), false);

                if (group.declaredLets[static_cast<size_t> (statement.let)])
                    continue;

                group.declaredLets[static_cast<size_t> (statement.let)] = true;
            }
            else if (! std::exchange (isInScope, true))
            {
                group.builder.beginScope();
            }

            const auto added = group.builder.add (statement.node);

            if (added.failed())
            {
                throw Error {
                    statement.label + ": " + withoutPosition (added.getErrorMessage()),
                    statement.element.isValid() ? statement.element : fallbackElement,
                    statement.property
                };
            }

            if (const auto index = added.getValue(); index >= 0)
            {
                outputs.named.emplace_back (outputs.program.getOutputName (index), index);
                outputs.lastType = outputs.program.getOutputType (index);
            }
        }

        if (isInScope && discards)
            group.builder.discardScope();
        else if (isInScope)
            group.builder.endScope();

        return outputs;
    }

    /* Compiles the statements of an element into the program of its group, and tells the node what it is evaluated
       with: the elements a repeat runs as its rows are in a group of theirs. */
    NodeOutputs compileNode (Node& node, const Statements& statements, const DataTree& element)
    {
        auto& group = *groups[static_cast<size_t> (currentGroup)];
        auto outputs = addStatements (group, statements, element, false);

        if (! outputs.named.empty())
        {
            node.slot = currentGroup;
            node.repeated = group.repeated;

            node.isConstant = std::all_of (outputs.named.begin(), outputs.named.end(), [&outputs] (const auto& output)
            {
                return outputs.program.isOutputConstant (output.second);
            });
        }

        return outputs;
    }

    /* Compiles statements for the problems they have, and returns the type of the last value they assign. The lets
       of the drawing they read stay declared for the elements of the group. */
    const ExpressionType* checkStatements (const Statements& statements, const DataTree& element)
    {
        return addStatements (*groups[static_cast<size_t> (currentGroup)], statements, element, true).lastType;
    }

    /* Finishes the programs of the groups, and tells what the style feeds each of them. The tile of a pattern, and
       what a filtered layer draws, is kept while the elements drawn for it only read what it sets itself. */
    void finishGroups()
    {
        result.groups.resize (groups.size());

        for (size_t index = 0; index < groups.size(); ++index)
        {
            auto& group = *groups[index];
            auto& built = result.groups[index];
            built.repeated = group.repeated;

            // A group with nothing to evaluate has no program
            auto finished = group.builder.build();
            if (finished.failed())
                continue;

            built.program = finished.getReference();
            const auto& program = built.program;

            for (int i = 0; i < program.getNumInputs(); ++i)
            {
                if (! program.usesInput (i))
                    continue;

                const auto name = program.getInputName (i);
                auto* const around = group.owner != nullptr ? group.owner->around.get() : nullptr;
                bool keepsTile = false;

                if (const auto found = propertyInputs.find (name); found != propertyInputs.end())
                {
                    built.properties.push_back ({ i, found->second.property, found->second.isSet });
                }
                else if (const auto level = parseIndexedName (name, levelPrefix); level >= 0)
                {
                    built.levels.push_back ({ i, level });
                    keepsTile = group.owner != nullptr && level >= group.owner->boundsLevel;

                    if (around != nullptr && ! keepsTile)
                        addOnce (around->levels, level);
                }
                else if (const auto pattern = parseIndexedName (name, patternPrefix); pattern >= 0)
                {
                    // Kept as long as the tile painted with is: told once every group is known
                    built.patterns.push_back ({ i, pattern });
                    keptWith.emplace_back (group.owner, result.patterns[(size_t) pattern].get());
                    keepsTile = true;

                    if (around != nullptr && isPatternAround (pattern, *group.owner))
                        addOnce (around->patterns, pattern);
                }
                else if (const auto loop = parseIndexedName (name, loopPrefix); loop >= 0)
                {
                    // The turns of the repeats around are part of what a picture is kept for, as the ones inside are
                    // of what it draws
                    built.loops.push_back ({ i, loop });
                    keepsTile = true;

                    if (around != nullptr && loop < around->numLoops)
                        addOnce (around->loops, loop);
                }
                else
                {
                    keepsTile = name == "_index";
                }

                if (group.owner != nullptr && ! keepsTile)
                    group.owner->isStatic = false;
            }
        }

        // What holds or is painted with something else changes when it does, and reads what it reads from around both
        for (bool hasChanged = true; hasChanged;)
        {
            hasChanged = false;

            for (const auto& [keeper, other] : keptWith)
            {
                if (keeper == nullptr)
                    continue;

                if (keeper->isStatic && ! other->isStatic)
                {
                    keeper->isStatic = false;
                    hasChanged = true;
                }

                auto& around = *keeper->around;
                const auto& read = *other->around;

                // The repeats of a marker run where the shape having it is drawn, those of a tile on their own
                if (other->kind == Node::Kind::marker && read.holdsLoops && ! around.holdsLoops)
                {
                    around.holdsLoops = true;
                    hasChanged = true;
                }

                for (const auto loop : read.loops)
                    hasChanged = (loop < around.numLoops && addOnce (around.loops, loop)) || hasChanged;

                for (const auto level : read.levels)
                    hasChanged = (level < keeper->boundsLevel && addOnce (around.levels, level)) || hasChanged;

                for (const auto pattern : read.patterns)
                    hasChanged = (isPatternAround (pattern, *keeper) && addOnce (around.patterns, pattern)) || hasChanged;
            }
        }
    }

    static bool addOnce (std::vector<int>& values, int value)
    {
        if (std::find (values.begin(), values.end(), value) != values.end())
            return false;

        values.push_back (value);
        return true;
    }

    /* Whether a pattern is defined around what is kept, and not among what it holds. */
    bool isPatternAround (int pattern, const Node& keeper) const
    {
        return result.patterns[(size_t) pattern]->boundsLevel < keeper.boundsLevel;
    }

    /* Declares a let under an internal name, so it can't clash with the outputs the elements assign, and returns its index. */
    int declare (Scope& scope,
                 const String& name,
                 const Value& value,
                 const String& path,
                 const String& label,
                 const DataTree& element,
                 const Identifier& property = {})
    {
        auto& symbols = scope.frame->symbols;

        if (const auto found = symbols.find (name); found != symbols.end() && found->second.isDeclared)
            fail (path + ".name: '" + name + "' is already defined", element, "name");

        const auto index = static_cast<int> (lets.size());
        const auto symbol = letSymbol (index);

        lets.push_back ({ { Expression::let (symbol, value.expression), label, element, property, index }, value.uses.lets });
        symbols[name] = { symbol, index, true };
        return index;
    }

    /* Returns what reading a let alone uses. */
    static Uses usesOfLet (int index)
    {
        Uses uses;
        uses.lets.push_back (index);
        return uses;
    }

    static String letSymbol (int index)
    {
        return "_let" + String (index);
    }

    /* The answers about the component decide whether another component can share the compilation, so
       they are recorded. The inputs fed by the style are the drawing's own, the same for every component. */
    const ExpressionType* resolveSymbol (const String& name)
    {
        if (const auto found = propertyInputs.find (name); found != propertyInputs.end())
            return found->second.type;

        if (const auto level = parseIndexedName (name, levelPrefix); level > 0 && level < numLevels)
            return context.getType<Rectangle<float>>();

        if (const auto index = parseIndexedName (name, patternPrefix); isPositiveAndBelow (index, (int) result.patterns.size()))
            return context.getType<PatternPaint>();

        if (const auto loop = parseIndexedName (name, loopPrefix); isPositiveAndBelow (loop, numLoops))
            return context.getType<int>();

        const auto* type = drawingScope.resolveSymbol (name);
        result.symbols.emplace (name, type);
        return type;
    }

    //==============================================================================
    /* Declares the properties of the drawing as lets of its root scope, visible to every element. Each
       reads the property input when the component has a value for it, else the default. The properties
       of a drawing painted by a `use` read what the `use` sets instead, else the default. */
    void declareProperties (const DataTree& drawing, const String& drawingPath, Scope& scope, const UseSite* use)
    {
        int index = 0;

        for (const auto& element : drawing)
        {
            if (element.getType().toString() != "property")
                continue;

            const auto path = elementPath (drawingPath, element, index++);

            static const auto allowed = getElementProperties ("property");
            checkElement (element, path, allowed, false);

            const auto name = parseName (element, path);
            const auto typeName = getRequired (element, "type", path);
            const auto type = ComponentProperty::getTypeFromName (typeName);
            const auto elementType = ComponentProperty::getElementTypeFromName (typeName);
            const auto* expressionType = drawingScope.getExpressionType (type, elementType);

            if (expressionType == nullptr)
                fail (path + ".type: '" + typeName + "' can't be used in a drawing, use number, integer, boolean, string, color, point, rectangle, transform, font or an array of scalar types", element, "type");

            if (use != nullptr)
            {
                declareUsedProperty (element, path, name, type, typeName, scope, *use);
                continue;
            }

            const auto property = (int) result.properties.size();
            const auto input = "_property_" + name;

            propertyInputs[input] = { expressionType, property, false };
            result.properties.push_back (ComponentProperty { .name = Identifier (name), .type = type, .elementType = elementType });

            // An array is empty when the component doesn't set it, so it needs no default
            if (type == ComponentProperty::Type::array)
            {
                if (element.hasProperty ("value"))
                    fail (path + ".value: an array property can't have a default", element, "value");

                declare (scope, name, { Expression::symbol (input), {} }, path, path, element);
                continue;
            }

            auto fallback = element.hasProperty ("value") ? parseValue (element, "value", path, scope) : Value { getDefault (type), {} };

            if (element.hasProperty ("value"))
                checkPropertyValue (fallback, type, typeName, path + ".value", element, "value");

            // A number default can be any number, the property is a float
            if (type == ComponentProperty::Type::number)
                fallback.expression = Expression::call ("float", { fallback.expression });

            const auto isSet = "_hasProperty_" + name;
            propertyInputs[isSet] = { context.getType<bool>(), property, true };

            declare (scope, name, { Expression::ternary (Expression::symbol (isSet), Expression::symbol (input), fallback.expression), fallback.uses }, path, path + ".value", element, element.hasProperty ("value") ? Identifier ("value") : Identifier {});
        }
    }

    /* Declares a property of a drawing painted by a `use`: the value the `use` sets, read where the `use` is, or its default. */
    void declareUsedProperty (const DataTree& element,
                              const String& path,
                              const String& name,
                              ComponentProperty::Type type,
                              const String& typeName,
                              Scope& scope,
                              const UseSite& use)
    {
        const Identifier argument (name);
        const bool isSet = use.element.hasProperty (argument);

        if (type == ComponentProperty::Type::array)
            fail (use.path + ": the array property '" + name + "' of the drawing can't be set by a 'use'", use.element, isSet ? argument : Identifier ("drawing"));

        Value value;

        if (isSet)
        {
            value = parseValue (use.element, argument, use.path, use.scope);
            checkPropertyValue (value, type, typeName, use.path + "." + name, use.element, argument);
        }
        else if (element.hasProperty ("value"))
        {
            value = parseValue (element, "value", path, scope);
            checkPropertyValue (value, type, typeName, path + ".value", element, "value");
        }
        else
        {
            value = { getDefault (type), {} };
        }

        if (type == ComponentProperty::Type::number)
            value.expression = Expression::call ("float", { value.expression });

        if (isSet)
            declare (scope, name, value, path, use.path + "." + name, use.element, argument);
        else
            declare (scope, name, value, path, path + ".value", element, element.hasProperty ("value") ? Identifier ("value") : Identifier {});
    }

    /* Returns the value a property has when neither the component nor the drawing gives it one. */
    static const Expression& getDefault (ComponentProperty::Type type)
    {
        static const auto integer = parseStatic ("0");
        static const auto boolean = parseStatic ("false");
        static const auto string = parseStatic ("\"\"");
        static const auto color = parseStatic ("#00000000");
        static const auto point = parseStatic ("point (0, 0)");
        static const auto rectangle = parseStatic ("rect (0, 0, 0, 0)");
        static const auto transform = parseStatic ("transform()");
        static const auto font = parseStatic ("font()");
        static const auto number = parseStatic ("0.0");

        switch (type)
        {
            case ComponentProperty::Type::integer:   return integer;
            case ComponentProperty::Type::boolean:   return boolean;
            case ComponentProperty::Type::string:    return string;
            case ComponentProperty::Type::color:     return color;
            case ComponentProperty::Type::point:     return point;
            case ComponentProperty::Type::rectangle: return rectangle;
            case ComponentProperty::Type::transform: return transform;
            case ComponentProperty::Type::font:      return font;
            default:                                 return number;
        }
    }

    /* Compiles the value of a property on its own, failing when its type doesn't match the property. */
    void checkPropertyValue (const Value& value,
                             ComponentProperty::Type type,
                             const String& typeName,
                             const String& label,
                             const DataTree& element,
                             const Identifier& property)
    {
        auto statements = selectLets (value.uses);
        statements.push_back ({ value.expression, label, element, property });

        const auto* actual = checkStatements (statements, element);
        jassert (actual != nullptr);

        const auto* expected = drawingScope.getExpressionType (type, ComponentProperty::Type::any);
        const auto isNumber = actual == context.getType<int>() || actual == context.getType<double>();

        if (actual != nullptr && actual != expected && ! (type == ComponentProperty::Type::number && isNumber))
            fail (label + ": the type '" + actual->getName() + "' doesn't match the property type '" + typeName + "'", element, property);
    }

    //==============================================================================
    /* Compiles a drawing: its properties, then its elements, mapped from its view box when it has one. */
    void compileDrawing (const DataTree& drawing, const String& path, Scope scope, const UseSite* use, std::vector<std::unique_ptr<Node>>& target)
    {
        static const auto allowed = getElementProperties ("drawing");
        checkElement (drawing, path, allowed, true);
        declareProperties (drawing, path, scope, use);

        if (! drawing.hasProperty ("viewBox"))
        {
            for (const auto* property : { "fitting", "justification" })
                if (drawing.hasProperty (property))
                    fail (path + "." + property + ": needs a 'viewBox' to fit in the bounds", drawing, property);

            compileElements (drawing, path, std::move (scope), Placement::normal, target);
            return;
        }

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::group;
        node->mapsToArea = true;
        node->boundsLevel = numLevels++;

        static const auto properties = makePropertyEntries ({ "viewBox:_viewBox", "fitting:_fitting", "justification:_justification" });
        compileProperties (*node, drawing, path, scope, properties, { areaOfLevel (scope.boundsLevel, path, drawing) });
        compileElements (drawing, path, enterLevel (scope, node->boundsLevel), Placement::normal, node->children);

        target.push_back (std::move (node));
    }

    void compileElements (const DataTree& parent,
                          const String& parentPath,
                          Scope scope,
                          Placement placement,
                          std::vector<std::unique_ptr<Node>>& target,
                          Sinks sinks = {})
    {
        static const StringArray containers { "layer", "group", "clip", "repeat", "viewport", "use", "drawing", "pattern", "marker" };

        std::map<String, int> counts;

        for (const auto& element : parent)
        {
            const auto type = element.getType().toString();
            const auto path = elementPath (parentPath, element, counts[type]++);

            if (type == "property")
            {
                // The properties of the drawing are declared up front, see declareProperties
                if (parent.getType().toString() != "drawing")
                    fail (path + ": a 'property' can only be declared at the top of a drawing", element);

                continue;
            }

            if (type == "let")
            {
                static const auto allowed = getElementProperties ("let");
                checkElement (element, path, allowed, false);

                const auto name = parseName (element, path);
                const auto let = declare (scope, name, parseValue (element, "value", path, scope), path, path + ".value", element, "value");

                auto check = selectLets (usesOfLet (let));
                check.push_back ({ Expression::symbol (letSymbol (let)), path + ".value", element, "value" });
                checkStatements (check, element);
                continue;
            }

            if (type == "mask")
            {
                if (sinks.masks == nullptr)
                    fail (path + ": a 'mask' can only appear inside a 'layer'", element);

                sinks.masks->push_back (compileMask (element, path, scope));
                continue;
            }

            if (type == "filter")
            {
                if (sinks.filter == nullptr)
                    fail (path + ": a 'filter' can only appear inside a 'layer'", element);

                if (*sinks.filter != nullptr)
                    fail (path + ": a 'layer' is drawn through a single 'filter'", element);

                // The filter is evaluated where its layer is: what the layer holds is not drawn again for it
                const ScopedValueSetter<int> evaluating (currentGroup, filterGroup);
                *sinks.filter = compileFilter (element, path, scope);
                continue;
            }

            if (type == "clipPath")
            {
                if (sinks.clipShapes == nullptr)
                    fail (path + ": a 'clipPath' can only appear inside a 'clip' or a 'layer'", element);

                sinks.clipShapes->push_back (compileClipShapes (element, path, scope));
                continue;
            }

            // The shapes of a clip path are run as the rows of the repeats holding them, which have no turn to draw
            // anything else in
            if (placement == Placement::repeat && containers.contains (type))
                fail (path + ": a '" + type + "' can't be nested inside a repeat", element);

            if (placement == Placement::clipShapes && type != "repeat" && findShape (type) == nullptr)
                fail (path + ": a '" + type + "' has no outline to clip to", element);

            if (type == "drawing")
            {
                // The drawing sees what is visible here and now, not what its scope declares later
                addDefinition (scope, "drawing", element, path, { -1, element, std::make_shared<Frame> (*scope.frame) });
                continue;
            }

            if (type == "pattern")
            {
                addDefinition (scope, "pattern", element, path, { compilePattern (element, path, scope), {}, nullptr });
                continue;
            }

            if (type == "marker")
            {
                addDefinition (scope, "marker", element, path, { compileMarker (element, path, scope), {}, nullptr });
                continue;
            }

            std::unique_ptr<Node> node;

            if (type == "layer")
                node = compileLayer (element, path, scope);
            else if (type == "group")
                node = compileGroup (element, path, scope);
            else if (type == "viewport")
                node = compileViewport (element, path, scope);
            else if (type == "use")
                node = compileUse (element, path, scope);
            else if (type == "clip")
                node = compileClip (element, path, scope);
            else if (type == "repeat")
                node = compileRepeat (element, path, scope);
            else if (type == "image")
                node = compileMedia (element, path, scope, placement == Placement::repeat, Node::Kind::image);
            else if (type == "svg")
                node = compileMedia (element, path, scope, placement == Placement::repeat, Node::Kind::svg);
            else if (type == "part")
                node = compilePart (element, path, scope);
            else
                node = compileShape (element, path, scope, placement == Placement::repeat);

            node->path = path;
            node->type = type;
            node->id = element.getProperty ("id").toString();

            target.push_back (std::move (node));
        }
    }

    //==============================================================================
    /* Makes a drawing, a pattern or a marker visible by name to the elements after it. */
    void addDefinition (Scope& scope, const char* kind, const DataTree& element, const String& path, Definition definition)
    {
        const auto name = parseName (element, path);
        const auto key = String (kind) + ":" + name;
        auto& definitions = scope.frame->definitions;

        if (definitions.find (key) != definitions.end())
            fail (path + ".name: the " + kind + " '" + name + "' is already defined", element, "name");

        definitions[key] = std::move (definition);
    }

    static const Definition* findDefinition (const Scope& scope, const char* kind, const String& name)
    {
        const auto key = String (kind) + ":" + name;

        for (const auto* frame = scope.frame.get(); frame != nullptr; frame = frame->parent.get())
            if (const auto found = frame->definitions.find (key); found != frame->definitions.end())
                return &found->second;

        return nullptr;
    }

    /* Reads a property naming a pattern or a marker, and returns where it is in the result. */
    int findDefinitionIndex (const DataTree& element, const Identifier& property, const String& path, const Scope& scope)
    {
        const auto* kind = isPatternProperty (property.toString()) ? "pattern" : "marker";
        const auto name = element.getProperty (property).toString().trim();

        if (const auto* definition = findDefinition (scope, kind, name))
            return definition->index;

        fail (path + "." + property.toString() + ": unknown " + kind + " '" + name + "'", element, property);
    }

    /* Returns the scope of the children of a group drawing them in bounds of its own. */
    static Scope enterLevel (const Scope& scope, int level)
    {
        auto inner = scope.enter();
        inner.boundsLevel = level;
        inner.frame->symbols["bounds"] = { levelSymbol (level) };
        return inner;
    }

    /* Returns the statement of an element drawing in the bounds of a level, when it has none of its own. */
    static Statement areaOfLevel (int level, const String& path, const DataTree& element)
    {
        return { Expression::output ("_area", Expression::symbol (levelSymbol (level))), path, element };
    }

    /* Returns the scope the properties of an element are read in, where its `color` is `currentColor`. */
    Scope enterElement (const DataTree& element, const String& path, const Scope& scope)
    {
        auto inner = scope.enter();

        if (! element.hasProperty ("color"))
            return inner;

        const auto let = declare (inner, "currentColor", parseValue (element, "color", path, scope), path, path + ".color", element, "color");

        auto check = selectLets (usesOfLet (let));
        check.push_back ({ Expression::output ("_color", Expression::symbol (letSymbol (let))), path + ".color", element, "color" });
        checkStatements (check, element);

        return inner;
    }

    /* Reads the paint a group sets for the shapes inside it, checking the values where they are written. */
    void inheritPaint (const DataTree& element, const String& path, Scope& scope)
    {
        Statements checks;
        Uses uses;

        for (const auto& entry : getInheritablePaintEntries())
        {
            const auto& property = entry.name;
            const auto& propId = entry.property;

            if (! element.hasProperty (propId))
                continue;

            if (isFillPaint (property))
                eraseInherited (scope.inherited, isFillPaint);
            else if (isStrokePaint (property))
                eraseInherited (scope.inherited, isStrokePaint);

            const bool namesDefinition = isPatternProperty (property) || getMarkerIndex (property) >= 0;

            if (isNone (element, propId) && (getMarkerIndex (property) >= 0 || property == "fill" || property == "stroke"))
            {
                scope.inherited.erase (property);

                if (property == "fill")
                    scope.inherited[property].isNone = true;

                continue;
            }

            if (namesDefinition)
            {
                scope.inherited[property] = { {}, findDefinitionIndex (element, propId, path, scope), false };
                continue;
            }

            const auto value = parseValue (element, propId, path, scope, true);

            checks.push_back ({ Expression::output (entry.output, wrapForOutput (entry.output, value.expression)), path + "." + property, element, propId });
            uses.add (value.uses);
            scope.inherited[property] = { value, -1, false };
        }

        if (checks.empty())
            return;

        auto statements = selectLets (uses);

        if (uses.objectBounds)
        {
            static const auto noBounds = parseStatic ("rect (0, 0, 0, 0)");
            statements.push_back ({ Expression::let (objectBoundsSymbol, noBounds), path, element });
        }

        statements.insert (statements.end(), checks.begin(), checks.end());
        checkStatements (statements, element);
    }

    /* Compiles properties of an element into the program of its group, after the statements it always needs. */
    void compileProperties (Node& node, const DataTree& element, const String& path, const Scope& scope, const std::vector<PropertyEntry>& properties, Statements assignments = {})
    {
        compileProperties (node, element, path, scope, properties, std::move (assignments), Uses());
    }

    /* Compiles properties of an element after statements that read the lets `uses` tells. */
    void compileProperties (Node& node,
                            const DataTree& element,
                            const String& path,
                            const Scope& scope,
                            const std::vector<PropertyEntry>& properties,
                            Statements assignments,
                            Uses uses)
    {
        for (const auto& entry : properties)
        {
            if (! element.hasProperty (entry.property))
                continue;

            const auto value = parseValue (element, entry.property, path, scope);
            const auto made = entry.function.isNotEmpty() ? Expression::call (entry.function, { value.expression }) : value.expression;

            assignments.push_back ({ Expression::output (entry.output, made), path + "." + entry.name, element, entry.property });
            uses.add (value.uses);
        }

        if (assignments.empty())
            return;

        auto statements = selectLets (uses);
        statements.insert (statements.end(), assignments.begin(), assignments.end());

        lastOutputs = compileNode (node, statements, element);
        const auto& outputs = lastOutputs;
        node.visible = findOutput<bool> (outputs, "visible");
        node.opacity = findOutput<float> (outputs, "opacity");
        node.blend = findOutput<BlendMode> (outputs, "blend");
        node.transform = findOutput<AffineTransform> (outputs, "transform");
        node.area = findOutput<Rectangle<float>> (outputs, "_area");
        node.viewBox = findOutput<Rectangle<float>> (outputs, "_viewBox");
        node.fitting = findOutput<Fitting> (outputs, "_fitting");
        node.justification = findOutput<Justification::Flags> (outputs, "_justification");
        node.size = findOutput<Size<float>> (outputs, "_size");
        node.reference = findOutput<Point<float>> (outputs, "_reference");
        node.angle = findOutput<float> (outputs, "_angle");
        node.clip = findOutput<Rectangle<float>> (outputs, "clip");
        node.clipPath = findOutput<Path> (outputs, "clipPath");
        node.maskPath = findOutput<Path> (outputs, "_maskPath");
        node.maskMode = findOutput<LayerMaskMode> (outputs, "_maskMode");
    }

    std::unique_ptr<Node> compileGroup (const DataTree& element, const String& path, const Scope& outerScope)
    {
        static const auto allowed = getPaintingContainerProperties ("group");
        checkElement (element, path, allowed, true);

        auto scope = enterElement (element, path, outerScope);
        inheritPaint (element, path, scope);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::group;

        static const auto properties = makePropertyEntries ({ "transform", "visible", "opacity", "blend" });
        compileProperties (*node, element, path, scope, properties);
        compileElements (element, path, scope.enter(), Placement::normal, node->children);
        return node;
    }

    std::unique_ptr<Node> compileViewport (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("viewport");
        checkElement (element, path, allowed, true);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::group;
        node->mapsToArea = true;
        node->clipsToArea = true;
        node->boundsLevel = numLevels++;

        Statements defaults;
        if (! element.hasProperty ("bounds"))
            defaults.push_back (areaOfLevel (scope.boundsLevel, path, element));

        static const auto properties = makePropertyEntries ({ "bounds:_area", "viewBox:_viewBox", "fitting:_fitting", "justification:_justification", "visible" });
        compileProperties (*node, element, path, scope, properties, std::move (defaults));
        compileElements (element, path, enterLevel (scope, node->boundsLevel), Placement::normal, node->children);
        return node;
    }

    /* Paints a drawing found by name: it sees what was visible where it was defined, and the bounds, the paint and the color of where it is used. */
    std::unique_ptr<Node> compileUse (const DataTree& element, const String& path, const Scope& outerScope)
    {
        const auto name = getRequired (element, "drawing", path).trim();

        DataTree drawing;
        std::shared_ptr<const Frame> closure;

        if (const auto* definition = findDefinition (outerScope, "drawing", name))
        {
            drawing = definition->drawing;
            closure = definition->closure;
        }
        else if (drawingResolver != nullptr)
        {
            drawing = drawingResolver (name);
        }

        // A shader is painted when no drawing has the name
        if (! drawing.isValid())
        {
            if (const auto shader = findShader (name, element, path); shader.block.isValid())
                return compileShader (element, path, outerScope, name, shader);
        }

        if (! drawing.isValid() || drawing.getType().toString() != "drawing")
            fail (path + ": unknown drawing '" + name + "'", element, "drawing");

        if (std::find (expansions.begin(), expansions.end(), drawing) != expansions.end() || (int) expansions.size() >= maxUseDepth)
            fail (path + ": the drawing '" + name + "' ends up using itself", element, "drawing");

        if (closure == nullptr && std::none_of (result.dependencies.begin(), result.dependencies.end(), [&name] (const auto& dependency) { return dependency.first == name; }))
            result.dependencies.push_back ({ name, drawing.clone() });

        static const auto ownProperties = getPaintingContainerProperties ("use");
        auto allowed = ownProperties;

        for (const auto& child : drawing)
            if (child.getType().toString() == "property")
                allowed.add (child.getProperty ("name").toString());

        checkElement (element, path, allowed, false);

        auto scope = enterElement (element, path, outerScope);
        inheritPaint (element, path, scope);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::group;
        node->boundsLevel = numLevels++;

        Statements defaults;
        if (! element.hasProperty ("bounds"))
            defaults.push_back (areaOfLevel (outerScope.boundsLevel, path, element));

        static const auto properties = makePropertyEntries ({ "bounds:_area", "transform", "visible", "opacity", "blend" });
        compileProperties (*node, element, path, scope, properties, std::move (defaults));

        // The body starts from the names of where the drawing is defined, not from the ones of where it is used
        Scope body (closure);
        body.functions = functions;
        body.inherited = scope.inherited;
        body.boundsLevel = node->boundsLevel;

        auto& symbols = body.frame->symbols;
        symbols["bounds"] = { levelSymbol (node->boundsLevel) };
        symbols["objectBounds"] = { objectBoundsSymbol };

        if (const auto* color = findSymbol (scope, "currentColor"))
            symbols["currentColor"] = { color->name, color->let };

        const UseSite site { element, path, scope };

        expansions.push_back (drawing);
        compileDrawing (drawing, path + "/" + name, std::move (body), &site, node->children);
        expansions.pop_back();

        return node;
    }

    //==============================================================================
    /* Finds the shader a `use` names, failing for one that can't be drawn. The block is invalid for a name that is no shader,
       and the shader null for one that is not loaded: its `use` is compiled against the block alone, for a style running
       nothing there until it is made again with the shader. */
    Shader findShader (const String& name, const DataTree& element, const String& path)
    {
        auto found = shaderResolver != nullptr ? shaderResolver (name) : Shader();

        if (! found.block.isValid())
            return found;

        if (found.block.hasProperty ("material"))
            fail (path + ": the shader '" + name + "' is a material, a drawing takes a shader with a 'fragment'", element, "drawing");

        // What compiling reads of the shader tells which styles can share the compilation
        if (std::none_of (result.shaderDependencies.begin(), result.shaderDependencies.end(), [&name] (const auto& dependency) { return dependency.name == name; }))
        {
            const bool isLoaded = found.shader != nullptr;

            result.shaderDependencies.push_back ({ name,
                                                   found.block.clone(),
                                                   isLoaded,
                                                   isLoaded ? found.shader->getInputTextureNames() : StringArray(),
                                                   isLoaded && found.shader->getUniformLayout().hasMember ("time") });
        }

        return found;
    }

    /* Returns the textures of a shader that are no pictures: the ones a `number[]` property of its block has the name of,
       which are filled with its numbers. None for a shader that is not loaded. */
    static StringArray listSeriesTextures (const Shader& found)
    {
        StringArray series;

        if (found.shader == nullptr)
            return series;

        std::vector<ShaderProperty> properties;

        for (const auto& property : ShaderProperty::readBlock (found.block, {}))
            if (property.problem.isEmpty())
                properties.push_back ({ property.name, property.type });

        for (const auto& textureName : found.shader->getInputTextureNames())
            if (detail::findShaderSeriesProperty (properties, textureName) >= 0)
                series.add (textureName);

        return series;
    }

    /* Reads what a `use` gives the shader it runs: each property the block of the shader declares is an output of the program
       of the element, set where the `use` is or else by its default. `allowed` holds what the element takes itself, and
       `reserved` those of them that are not expressions, which a property of their name is not set by. */
    void compileUniforms (Node& node,
                          const String& name,
                          const Shader& found,
                          const DataTree& element,
                          const String& path,
                          const Scope& scope,
                          StringArray allowed,
                          const StringArray& reserved,
                          Statements& assignments,
                          Uses& uses)
    {
        const auto declared = ShaderProperty::readBlock (found.block, name);

        for (const auto& property : declared)
            allowed.add (property.name.toString());

        checkElement (element, path, allowed, false);

        auto use = std::make_unique<Node::ShaderUse>();
        use->name = name;
        use->index = (int) result.shaders.size();

        int index = 0;

        for (const auto& input : declared)
        {
            const auto& property = input.element;
            const auto& propId = input.name;
            const auto& propertyName = propId.toString();
            const auto type = input.type;
            const auto propertyPath = path + "/" + name + "/property[" + String (index++) + "]";
            const auto typeName = property.getProperty ("type").toString().trim();
            const auto* expressionType = input.problem.isEmpty() ? drawingScope.getExpressionType (type, ComponentProperty::getElementTypeFromName (typeName)) : nullptr;

            if (expressionType == nullptr)
            {
                fail (path + ": the property '" + propertyName + "' of the shader '" + name + "' can't be of type '" + typeName
                          + "', a shader takes a number, an integer, a boolean, a color, a point, a rectangle or a number[]",
                      element,
                      "drawing");
            }

            use->properties.push_back ({ propId, type });

            const bool isSet = element.hasProperty (propId) && ! reserved.contains (propertyName);

            if (! isSet && ! property.hasProperty ("value"))
                continue;

            // The output is declared with the type of the property, so that the value is converted to it as it is assigned
            const auto output = uniformPrefix + propertyName;
            const auto value = isSet ? parseValue (element, propId, path, scope) : parseValue (property, "value", propertyPath, Scope());

            context.declareOutput (output, *expressionType);

            if (isSet)
                assignments.push_back ({ Expression::output (output, value.expression), path + "." + propertyName, element, propId });
            else
                assignments.push_back ({ Expression::output (output, value.expression), propertyPath + ".value", property, "value" });

            uses.add (value.uses);
        }

        use->isGivenTime = found.shader != nullptr && detail::isShaderGivenTime (*found.shader, use->properties);

        node.shader = std::move (use);
        result.shaders.push_back (std::addressof (node));
    }

    /* Finds the outputs of the program of a node holding the values of the properties of the shader it runs. */
    void bindUniforms (Node& node) const
    {
        // The outputs are those the node was just compiled with, none when it has nothing to evaluate
        for (const auto& property : node.shader->properties)
            node.shader->outputs.push_back (node.slot >= 0 ? lastOutputs.find (uniformPrefix + property.name.toString()) : -1);
    }

    /* Paints a shader found by name in the bounds of where it is used: what its block declares is set as the properties
       of a drawing are, and it is placed as an image is. */
    std::unique_ptr<Node> compileShader (const DataTree& element, const String& path, const Scope& scope, const String& name, const Shader& found)
    {
        // The textures a series fills are no pictures
        if (found.shader != nullptr && found.shader->getNumInputTextures() > listSeriesTextures (found).size())
            fail (path + ": the shader '" + name + "' reads a picture, run it in the 'filter' of a layer or as an 'effect:'", element, "drawing");

        // Its picture is drawn once and kept, so it has no place where it would be drawn for each turn
        if (repeatDepth > 0)
            fail (path + ": the shader '" + name + "' can't be painted inside a repeat", element, "drawing");

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::shader;

        Statements assignments;
        Uses uses;

        if (! element.hasProperty ("bounds"))
            assignments.push_back (areaOfLevel (scope.boundsLevel, path, element));

        static const auto properties = makePropertyEntries ({ "bounds:_area", "transform", "visible", "opacity", "blend", "clip", "clipPath" });

        compileUniforms (*node, name, found, element, path, scope, getShaderUseProperties(), { "id", "drawing" }, assignments, uses);
        compileProperties (*node, element, path, scope, properties, std::move (assignments), std::move (uses));
        bindUniforms (*node);

        // What is given the time changes at every frame, and so does the tile or the filtered layer it is drawn in
        if (node->shader->isGivenTime && owner != nullptr)
            owner->isStatic = false;

        return node;
    }

    /* What a pattern, a marker or a filtered layer about to be compiled reads from around it: nothing yet. */
    std::unique_ptr<Node::Around> makeAround() const
    {
        auto around = std::make_unique<Node::Around>();
        around->numLoops = numLoops;
        return around;
    }

    /* Compiles a pattern where it is defined, and returns where it is in the result. */
    int compilePattern (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("pattern");
        checkElement (element, path, allowed, true);
        getRequired (element, "tile", path);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::pattern;
        node->boundsLevel = numLevels++;
        node->around = makeAround();

        static const auto properties = makePropertyEntries ({ "tile:_area", "viewBox:_viewBox", "fitting:_fitting", "justification:_justification", "transform" });

        // Where its tiles are is evaluated once per paint, whatever is being drawn when it is first painted with,
        // and its tile when it is drawn: each is a group of its own
        {
            const GroupScope placing (*this);
            compileProperties (*node, element, path, scope, properties);
        }

        {
            const ScopedValueSetter<Node*> compiling (owner, node.get());
            const GroupScope tile (*this);
            compileElements (element, path, enterLevel (scope, node->boundsLevel), Placement::normal, node->children);
        }

        result.patterns.push_back (std::move (node));
        return (int) result.patterns.size() - 1;
    }

    /* Compiles a marker where it is defined, and returns where it is in the result. */
    int compileMarker (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("marker");
        checkElement (element, path, allowed, true);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::marker;
        node->boundsLevel = numLevels++;
        node->around = makeAround();

        static const auto following = makePropertyEntries ({ "size:_size", "ref:_reference", "viewBox:_viewBox" });
        static const auto angled = makePropertyEntries ({ "size:_size", "ref:_reference", "viewBox:_viewBox", "orient:_angle" });
        static const auto defaultSize = parseStatic ("size (3, 3)");
        static const auto defaultReference = parseStatic ("point (0, 0)");

        const auto* properties = &following;
        Statements defaults;

        if (! element.hasProperty ("size"))
            defaults.push_back ({ Expression::output ("_size", defaultSize), path, element });

        if (! element.hasProperty ("ref"))
            defaults.push_back ({ Expression::output ("_reference", defaultReference), path, element });

        // A marker follows the direction of the path unless it is given an angle
        if (const auto orient = element.getProperty ("orient").toString().trim(); orient == "autoStartReverse")
            node->reversesStart = true;
        else if (orient.isNotEmpty() && orient != "auto")
            properties = &angled;

        if (const auto units = element.getProperty ("units").toString().trim(); units == "userSpace")
            node->scalesWithStrokeWidth = false;
        else if (units.isNotEmpty() && units != "strokeWidth")
            fail (path + ".units: expected 'strokeWidth' or 'userSpace'", element, "units");

        // A marker is evaluated for every shape it is drawn on, and what it holds for the bounds it is given there.
        // What it reads is told to what is painted with it, wherever that is
        const ScopedValueSetter<Node*> compiling (owner, node.get());

        {
            const GroupScope placing (*this);
            compileProperties (*node, element, path, scope, *properties, std::move (defaults));
        }

        {
            const GroupScope content (*this);
            compileElements (element, path, enterLevel (scope, node->boundsLevel), Placement::normal, node->children);
        }

        node->around->holdsLoops = numLoops > node->around->numLoops;
        result.markers.push_back (std::move (node));
        return (int) result.markers.size() - 1;
    }

    /* Compiles the shapes a clip is made of: only their geometry is used. */
    std::unique_ptr<Node> compileClipShapes (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("clipPath");
        checkElement (element, path, allowed, true);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::clipShapes;

        auto inner = scope.enter();
        inner.inherited.clear();

        const ScopedValueSetter<bool> collecting (collectsOutlines, true);
        compileElements (element, path, std::move (inner), Placement::clipShapes, node->children);
        return node;
    }

    std::unique_ptr<Node> compileLayer (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("layer");
        checkElement (element, path, allowed, true);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::layer;

        static const auto properties = makePropertyEntries ({ "opacity", "blend", "clip", "clipPath", "mask:_maskPath:_toMaskPath", "maskMode:_maskMode", "visible" });
        compileProperties (*node, element, path, scope, properties);

        // What a filtered layer draws is kept, like the tile of a pattern, until what its elements read around it changes
        const bool isFiltered = element.getChildWithName ("filter").isValid();
        auto* const outerOwner = owner;

        if (isFiltered)
        {
            node->boundsLevel = numLevels;
            node->around = makeAround();
            node->filterIndex = (int) result.filtered.size();
            result.filtered.push_back (node.get());
        }

        {
            // What a filtered layer holds is a group of its own, which tells when it has to be drawn again
            const ScopedValueSetter<Node*> compiling (owner, isFiltered ? node.get() : owner);
            const ScopedValueSetter<int> filtering (filterGroup, currentGroup);
            const std::optional<GroupScope> content (isFiltered ? std::optional<GroupScope> (std::in_place, *this) : std::nullopt);
            compileElements (element, path, scope.enter(), Placement::normal, node->children, { &node->masks, &node->clipShapes, &node->filter });
        }

        // The tile the layer is part of is kept only while what the layer draws is: told once every group is known
        if (isFiltered)
        {
            node->around->holdsLoops = numLoops > node->around->numLoops;
            keptWith.emplace_back (outerOwner, node.get());
        }

        if (isFiltered && (! node->masks.empty() || element.hasProperty ("mask")))
            fail (path + ": a 'layer' with a 'filter' can't be masked, put it inside the masked 'layer'", element);

        return node;
    }

    /* Compiles the filter of a layer: where it is rendered, and its primitives in the order they run. */
    std::unique_ptr<Node> compileFilter (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("filter");
        checkElement (element, path, allowed, true);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::filter;
        node->linearColors = parseFlag (element, "linearColors", path);

        Statements defaults;
        if (! element.hasProperty ("bounds"))
            defaults.push_back (areaOfLevel (scope.boundsLevel, path, element));

        static const auto properties = makePropertyEntries ({ "bounds:_area" });
        compileProperties (*node, element, path, scope, properties, std::move (defaults));

        std::map<String, int> counts;

        for (const auto& child : element)
        {
            const auto type = child.getType().toString();
            node->children.push_back (compileFilterPrimitive (child, elementPath (path, child, counts[type]++), scope));
        }

        if (node->children.empty())
            fail (path + ": a 'filter' needs at least one primitive", element);

        return node;
    }

    /* What a primitive reads is named: the source of the layer, its alpha, or the result of a primitive before it. */
    static String getFilterInput (const DataTree& element, const Identifier& property)
    {
        const auto name = element.getProperty (property).toString().trim();
        return name == "source" ? String (FilterGraph::sourceGraphic) : (name == "sourceAlpha" ? String (FilterGraph::sourceAlpha) : name);
    }

    std::unique_ptr<Node> compileFilterPrimitive (const DataTree& element, const String& path, const Scope& scope)
    {
        using Type = FilterGraph::Type;

        if (element.getType().toString() == "use")
            return compileShaderPrimitive (element, path, scope);

        const auto& kinds = getFilterPrimitives();
        const auto kind = kinds.find (element.getType().toString());
        if (kind == kinds.end())
            fail (path + ": a 'filter' is made of blur, offset, flood, colorMatrix, composite, blend, morphology, lighting, displacement, dropShadow and use", element);

        auto allowed = getFilterPrimitiveProperties();
        allowed.addArray (kind->second.second);
        checkElement (element, path, allowed, false);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::filterPrimitive;
        node->filterPrimitive = std::make_unique<Node::FilterPrimitive>();

        auto& primitive = *node->filterPrimitive;
        auto& base = primitive.base;

        const auto getChoice = [&] (const Identifier& property, const StringArray& choices, int fallback)
        {
            if (! element.hasProperty (property))
                return fallback;

            const int index = choices.indexOf (element.getProperty (property).toString().trim());
            if (index < 0)
                fail (path + "." + property.toString() + ": expected " + choices.joinIntoString (", "), element, property);

            return index;
        };

        base.type = kind->second.first;
        base.in = getFilterInput (element, "in");
        base.in2 = getFilterInput (element, "in2");
        base.result = getFilterInput (element, "result");
        base.dilate = parseFlag (element, "dilate", path);
        base.specular = parseFlag (element, "specular", path);
        base.compositeOperator = static_cast<FilterGraph::CompositeOperator> (getChoice ("operator", { "over", "in", "out", "atop", "xor", "lighter", "arithmetic" }, 0));
        base.xChannel = static_cast<FilterGraph::Channel> (getChoice ("xChannel", { "red", "green", "blue", "alpha" }, 3));
        base.yChannel = static_cast<FilterGraph::Channel> (getChoice ("yChannel", { "red", "green", "blue", "alpha" }, 3));
        base.color = base.type == Type::lighting ? Colors::white : Colors::black;

        if (element.hasProperty ("position"))
            base.light = FilterGraph::Light::point;

        if (parseFlag (element, "luminanceToAlpha", path))
            base.matrix = FilterGraph::luminanceToAlphaMatrix();

        if (element.hasProperty ("matrix"))
        {
            auto values = StringArray::fromTokens (element.getProperty ("matrix").toString().trim().unquoted(), " ,", "");
            values.removeEmptyStrings();

            if (values.size() != static_cast<int> (base.matrix.size()))
                fail (path + ".matrix: expected a text of 20 numbers, the rows of red, green, blue and alpha", element, "matrix");

            for (int i = 0; i < values.size(); ++i)
                base.matrix[static_cast<size_t> (i)] = values[i].getFloatValue();
        }

        // The other properties are expressions: numbers, but for the two points, the color and the blend mode
        Statements assignments;
        Uses uses;
        StringArray given;

        for (const auto* name : { "deviation", "radius", "scale", "constant", "exponent", "azimuth", "elevation", "height", "saturate", "hueRotate", "k1", "k2", "k3", "k4", "offset", "position", "color", "mode" })
        {
            const Identifier propId (name);
            if (! element.hasProperty (propId))
                continue;

            const String property (name);
            const auto value = parseValue (element, propId, path, scope);
            const bool isNumber = property != "offset" && property != "position" && property != "color" && property != "mode";

            assignments.push_back ({ Expression::output (property == "mode" ? String ("blend") : "_" + property,
                                                         isNumber ? Expression::call ("float", { value.expression }) : value.expression),
                                     path + "." + property,
                                     element,
                                     propId });
            uses.add (value.uses);
            given.add (property);
        }

        if (assignments.empty())
            return node;

        auto statements = selectLets (uses);
        statements.insert (statements.end(), assignments.begin(), assignments.end());
        const auto outputs = compileNode (*node, statements, element);

        const auto number = [&outputs] (const char* name)
        {
            return findOutput<float> (outputs, "_" + String (name));
        };

        primitive.deviation = number ("deviation");
        primitive.radius = number ("radius");
        primitive.scale = number ("scale");
        primitive.constant = number ("constant");
        primitive.exponent = number ("exponent");
        primitive.azimuth = number ("azimuth");
        primitive.elevation = number ("elevation");
        primitive.height = number ("height");
        primitive.saturate = number ("saturate");
        primitive.hueRotate = number ("hueRotate");
        primitive.coefficients = { number ("k1"), number ("k2"), number ("k3"), number ("k4") };
        primitive.offset = findOutput<Point<float>> (outputs, "_offset");
        primitive.position = findOutput<Point<float>> (outputs, "_position");
        primitive.color = findOutput<Color> (outputs, "_color");
        primitive.mode = findOutput<BlendMode> (outputs, "blend");

        // A value of another type leaves its output not found
        const auto expect = [&] (const char* property, bool wasFound, const char* type)
        {
            if (given.contains (property) && ! wasFound)
                fail (path + "." + property + ": expected a " + type, element, Identifier (property));
        };

        expect ("offset", primitive.offset.isValid(), "point");
        expect ("position", primitive.position.isValid(), "point");
        expect ("color", primitive.color.isValid(), "color");
        expect ("mode", primitive.mode.isValid(), "blend mode");

        return node;
    }

    /* Compiles a shader run as a primitive of a filter: on the picture `in` names, and on the one `in2` names when it reads two. */
    std::unique_ptr<Node> compileShaderPrimitive (const DataTree& element, const String& path, const Scope& scope)
    {
        const auto name = getRequired (element, "drawing", path).trim();
        const auto found = findShader (name, element, path);

        if (! found.block.isValid())
            fail (path + ": unknown shader '" + name + "'", element, "drawing");

        // A filter gives its shaders the pictures they read, and nothing else
        if (const auto series = listSeriesTextures (found); ! series.isEmpty())
            fail (path + ": the shader '" + name + "' samples the series '" + series[0] + "' as a texture, which a 'filter' doesn't fill: paint it with a 'use', or set it as an 'effect:'", element, "drawing");

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::filterPrimitive;
        node->filterPrimitive = std::make_unique<Node::FilterPrimitive>();
        node->path = path;
        node->type = element.getType().toString();
        node->id = element.getProperty ("id").toString();

        auto& base = node->filterPrimitive->base;
        base.type = FilterGraph::Type::shader;
        base.in = getFilterInput (element, "in");
        base.in2 = getFilterInput (element, "in2");
        base.result = getFilterInput (element, "result");

        // A shader that is not loaded may read two pictures
        const auto allowed = getShaderPrimitiveProperties (found.shader != nullptr ? found.shader->getNumInputTextures() : 2);
        Statements assignments;
        Uses uses;

        compileUniforms (*node, name, found, element, path, scope, allowed, allowed, assignments, uses);

        // The time goes by for what keeps a component repainting while its shader is drawn, which a filter can't tell
        if (node->shader->isGivenTime)
            fail (path + ": the shader '" + name + "' has a 'time', which a 'filter' doesn't fill: declare 'property time: number;' in its block to set it here", element, "drawing");

        if (! assignments.empty())
        {
            auto statements = selectLets (uses);
            statements.insert (statements.end(), assignments.begin(), assignments.end());

            lastOutputs = compileNode (*node, statements, element);
        }

        bindUniforms (*node);
        return node;
    }

    /* Reads a property that is either `true` or `false`, false when it is not set. */
    static bool parseFlag (const DataTree& element, const Identifier& property, const String& path)
    {
        if (! element.hasProperty (property))
            return false;

        const auto value = element.getProperty (property).toString().trim();
        if (value != "true" && value != "false")
            fail (path + "." + property.toString() + ": expected true or false", element, property);

        return value == "true";
    }

    std::unique_ptr<Node> compileClip (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("clip");
        checkElement (element, path, allowed, true);

        if (element.hasProperty ("bounds") && element.hasProperty ("rect"))
            fail (path + ": specify either 'bounds' or 'rect', not both", element, "rect");

        if (element.hasProperty ("path") && element.hasProperty ("clipPath"))
            fail (path + ": specify either 'path' or 'clipPath', not both", element, "clipPath");

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::clip;

        static const auto properties = makePropertyEntries ({ "bounds:clip", "rect:clip", "path:clipPath", "clipPath", "visible" });
        compileProperties (*node, element, path, scope, properties);

        compileElements (element, path, scope.enter(), Placement::normal, node->children, { nullptr, &node->clipShapes });
        return node;
    }

    std::unique_ptr<Node> compileMask (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("mask");
        checkElement (element, path, allowed, true);

        if (element.hasProperty ("mode") && element.hasProperty ("maskMode"))
            fail (path + ": specify either 'mode' or 'maskMode', not both", element, "maskMode");

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::mask;

        static const auto properties = makePropertyEntries ({ "mode:_maskMode", "maskMode:_maskMode", "visible" });
        compileProperties (*node, element, path, scope, properties);

        compileElements (element, path, scope.enter(), Placement::normal, node->children);
        return node;
    }

    std::unique_ptr<Node> compileMedia (const DataTree& element, const String& path, const Scope& scope, bool repeated, Node::Kind kind)
    {
        static const auto svgProperties = getElementProperties ("svg");
        static const auto imageProperties = getElementProperties ("image");
        checkElement (element, path, kind == Node::Kind::svg ? svgProperties : imageProperties, false);

        Identifier sourceProp ("source");
        bool inlineOnly = false;

        if (kind == Node::Kind::svg)
        {
            const bool hasSource = element.hasProperty ("source");
            const bool hasData = element.hasProperty ("data");

            if (! hasSource && ! hasData)
                fail (path + ": missing the required property 'source'", element);

            if (hasSource && hasData)
                fail (path + ": specify either 'source' or 'data', not both", element, "data");

            if (hasData)
            {
                sourceProp = Identifier ("data");
                inlineOnly = true;
            }
        }
        else if (! element.hasProperty ("source"))
        {
            fail (path + ": missing the required property 'source'", element);
        }

        static const Identifier boundsProp ("bounds");
        static const auto optional = makePropertyEntries ({ "fitting:_fitting", "justification:_justification", "opacity", "blend", "tint", "transform", "clip", "clipPath", "visible" });

        Statements own;
        Uses uses;

        const auto add = [&] (const Identifier& property, const String& output)
        {
            const auto value = parseValue (element, property, path, scope);
            own.push_back ({ Expression::output (output, value.expression), path + "." + property.toString(), element, property });
            uses.add (value.uses);
        };

        if (element.hasProperty (boundsProp))
            add (boundsProp, "_area");
        else
            own.push_back (areaOfLevel (scope.boundsLevel, path, element));

        add (sourceProp, "_source");

        for (const auto& entry : optional)
            if (element.hasProperty (entry.property))
                add (entry.property, entry.output);

        auto statements = selectLets (uses);
        statements.insert (statements.end(), own.begin(), own.end());

        auto node = std::make_unique<Node>();
        node->kind = kind;
        node->svgInlineOnly = inlineOnly;
        node->cache = result.numMedia++;

        const auto outputs = compileNode (*node, statements, element);
        node->area = findOutput<Rectangle<float>> (outputs, "_area");
        node->source = findOutput<String> (outputs, "_source");
        node->fitting = findOutput<Fitting> (outputs, "_fitting");
        node->justification = findOutput<Justification::Flags> (outputs, "_justification");
        node->opacity = findOutput<float> (outputs, "opacity");
        node->blend = findOutput<BlendMode> (outputs, "blend");
        node->tint = findOutput<Color> (outputs, "tint");
        node->transform = findOutput<AffineTransform> (outputs, "transform");
        node->clip = findOutput<Rectangle<float>> (outputs, "clip");
        node->clipPath = findOutput<Path> (outputs, "clipPath");
        node->visible = findOutput<bool> (outputs, "visible");
        return node;
    }

    /* Compiles a part: what the theme paints of the component where the drawing tells, with the paint the drawing gives it.
       The component the drawing is compiled for has to declare it, and what it answers is recorded: another component
       shares the compilation when it answers alike. */
    std::unique_ptr<Node> compilePart (const DataTree& element, const String& path, const Scope& scope)
    {
        checkElement (element, path, getElementProperties ("part"), false);

        if (collectsOutlines)
            fail (path + ": a 'part' has no outline to clip to", element);

        const auto name = getRequired (element, "name", path).trim();
        const auto* part = Identifier::isValidIdentifier (name) ? drawingScope.findPart (Identifier (name)) : nullptr;

        if (part == nullptr)
        {
            const auto known = drawingScope.getPartNames();

            fail (path + ": the component has no part '" + name + "'"
                      + (known.isEmpty() ? String (", it declares none") : ", it has " + known.joinIntoString (", ")),
                  element,
                  "name");
        }

        if (element.hasProperty ("bounds") && ! part->isPlaceable)
            fail (path + ".bounds: the part '" + name + "' is laid out by the component, move it with a 'transform' instead", element, "bounds");

        result.parts.emplace (name, part->isPlaceable);

        // What a part paints changes with the component, whatever the drawing reads of it: nothing holding one is kept
        if (owner != nullptr)
            owner->isStatic = false;

        Statements own;
        Uses uses;

        if (element.hasProperty ("bounds"))
        {
            const auto value = parseValue (element, "bounds", path, scope);
            own.push_back ({ Expression::output ("_area", value.expression), path + ".bounds", element, "bounds" });
            uses.add (value.uses);
        }
        else
        {
            own.push_back (areaOfLevel (scope.boundsLevel, path, element));
        }

        for (const auto* property : { "fill", "stroke", "strokeWidth", "opacity", "blend", "tint", "transform", "clip", "clipPath", "visible" })
        {
            const Identifier propId (property);

            if (! element.hasProperty (propId))
                continue;

            const auto value = parseValue (element, propId, path, scope);
            own.push_back ({ Expression::output (property, value.expression), path + "." + property, element, propId });
            uses.add (value.uses);
        }

        auto statements = selectLets (uses);
        statements.insert (statements.end(), own.begin(), own.end());

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::part;
        node->part = Identifier (name);
        node->placesPart = element.hasProperty ("bounds");
        const auto outputs = compileNode (*node, statements, element);
        node->area = findOutput<Rectangle<float>> (outputs, "_area");
        node->fill = findOutput<Color> (outputs, "fill");
        node->stroke = findOutput<Color> (outputs, "stroke");
        node->strokeWidth = findOutput<float> (outputs, "strokeWidth");
        node->opacity = findOutput<float> (outputs, "opacity");
        node->blend = findOutput<BlendMode> (outputs, "blend");
        node->tint = findOutput<Color> (outputs, "tint");
        node->transform = findOutput<AffineTransform> (outputs, "transform");
        node->clip = findOutput<Rectangle<float>> (outputs, "clip");
        node->clipPath = findOutput<Path> (outputs, "clipPath");
        node->visible = findOutput<bool> (outputs, "visible");
        return node;
    }

    /* Whether a shape is drawn with markers: the ones it names, or the ones the groups around it set. */
    static bool hasMarkers (const DataTree& element, const Scope& scope)
    {
        const auto* shape = findShape (element.getType().toString());
        if (shape == nullptr || ! shape->acceptsMarkers)
            return false;

        for (const Identifier property : { "markerStart", "markerMid", "markerEnd" })
        {
            if (element.hasProperty (property))
            {
                if (! isNone (element, property))
                    return true;

                continue;
            }

            if (const auto found = scope.inherited.find (property.toString()); found != scope.inherited.end() && ! found->second.isNone)
                return true;
        }

        return false;
    }

    std::unique_ptr<Node> compileRepeat (const DataTree& element, const String& path, const Scope& scope)
    {
        static const auto allowed = getElementProperties ("repeat");
        checkElement (element, path, allowed, true);

        const auto name = parseName (element, path);
        const auto from = parseValue (element, "from", path, scope);
        const auto to = parseValue (element, "to", path, scope);

        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::repeat;

        auto uses = from.uses;
        uses.add (to.uses);

        const auto first = Expression::call ("int", { from.expression });

        auto statements = selectLets (uses);
        statements.push_back ({ Expression::output ("_start", first), path + ".from", element, "from" });
        statements.push_back ({ Expression::output ("_end", Expression::call ("int", { to.expression })), path + ".to", element, "to" });

        const auto outputs = compileNode (*node, statements, element);
        node->start = findOutput<int> (outputs, "_start");
        node->end = findOutput<int> (outputs, "_end");

        // A range that is known when compiling is counted now
        const auto constantStart = outputs.program.getConstantOutput (node->start);
        const auto constantEnd = outputs.program.getConstantOutput (node->end);

        if (constantStart.has_value() && constantEnd.has_value())
        {
            const auto count = static_cast<int64> (*constantEnd) - static_cast<int64> (*constantStart);

            if (count > maxRepeatCount)
                fail (path + ": repeat count (" + String (count) + ") exceeds the maximum of " + String (maxRepeatCount), element, "to");
        }

        // A repeat of shapes runs them as the rows of their programs. One holding containers, definitions, parts
        // or shapes with markers is drawn turn after turn instead, its index fed to the programs reading it
        static const StringArray drawnByTurns { "group", "use", "viewport", "clip", "repeat", "part", "layer", "pattern", "marker", "drawing" };
        bool isLoop = false;

        for (const auto& child : element)
            isLoop = isLoop || (! collectsOutlines && (drawnByTurns.contains (child.getType().toString()) || hasMarkers (child, scope)));

        if (isLoop)
            node->loopLevel = numLoops++;

        auto inner = scope.enter();
        declare (inner, name, { first + Expression::symbol (isLoop ? loopPrefix + String (node->loopLevel) : String ("_index")), from.uses }, path, path + ".from", element, "from");

        // What is drawn turn after turn is evaluated at every turn, and the shapes run as the rows of the repeat
        // for all its rows at once: a group of its own either way, which only evaluates what the repeat holds
        const ScopedValueSetter<int> repeating (repeatDepth, repeatDepth + 1);
        const GroupScope evaluating (*this, ! isLoop);
        compileElements (element, path, std::move (inner), isLoop ? Placement::normal : Placement::repeat, node->children);
        return node;
    }

    static void compileTextPlacement (Statements& own, const DataTree& element, const String& path,
                                      const std::map<String, Expression>& placement, bool limitsText, bool needsAnchoredBounds)
    {
        const auto find = [&placement] (const char* output, const Expression& fallback)
        {
            const auto found = placement.find (output);
            return found != placement.end() ? found->second : fallback;
        };

        const auto font = find ("labelFont", Expression::symbol ("defaultFont"));
        const auto spacing = find ("labelLetterSpacing", Expression (0.0f));

        if (limitsText)
        {
            const auto length = element.hasProperty ("maxLength") ? Expression::symbol ("_maxLength") : Expression (-1.0f);
            const auto width = element.hasProperty ("maxWidth") ? Expression::symbol ("_maxWidth") : Expression (-1.0f);
            const auto marker = Expression::symbol (element.hasProperty ("ellipsis") ? "_ellipsis" : "_ellipsisNone");
            const auto shortened = Expression::call ("_shortenText", { Expression::symbol ("_sourceText"), length, width, marker, font, spacing });
            own.push_back ({ Expression::let ("_text", shortened), path + ".text", element, "text" });
        }

        if (needsAnchoredBounds)
        {
            static const StringArray anchorNames { "start", "middle", "end" };
            static const std::vector<Expression> anchors { Expression::symbol ("textAnchor.start"), Expression::symbol ("textAnchor.middle"), Expression::symbol ("textAnchor.end") };
            static const auto textBounds = parseStatic ("_font.textBounds (_text, _anchor, _textAnchor, _letterSpacing)");
            const auto anchor = find ("labelTextAnchor", anchors.front()).withReplacedSymbols (anchorNames, anchors);
            const std::vector<Expression> values { font, anchor, spacing };
            const auto bounds = textBounds.withReplacedSymbols ({ "_font", "_textAnchor", "_letterSpacing" }, values);
            own.push_back ({ Expression::let (objectBoundsSymbol, bounds), path, element });
        }
    }

    std::unique_ptr<Node> compileShape (const DataTree& element, const String& path, const Scope& outerScope, bool repeated)
    {
        const auto type = element.getType().toString();
        const bool isText = type == "text";
        const auto* shape = findShape (type, isText && element.hasProperty ("anchor"));

        if (shape == nullptr)
            fail (path + ": unknown element '" + type + "'", element);

        if (isText && element.hasProperty ("anchor") && element.hasProperty ("bounds"))
            fail (path + ": specify either 'bounds' or 'anchor', not both", element, "anchor");

        // A vertex is one point of the line the turns of a repeat make together
        const bool isVertex = type == "vertex";

        if (isVertex && ! repeated)
            fail (path + ": a 'vertex' is one point of a line, it can only be among the shapes of a 'repeat' giving the others", element);

        checkElement (element, path, shape->allowed, false);

        std::optional<Scope> colored;
        const auto& scope = element.hasProperty ("color") ? colored.emplace (enterElement (element, path, outerScope)) : outerScope;

        Statements own, paint;
        Uses uses;
        const bool limitsText = isText && (element.hasProperty ("maxLength") || element.hasProperty ("maxWidth"));

        for (const auto& geometry : shape->geometryProperties)
        {
            const bool isExplicit = ! geometry.fallback.has_value() || element.hasProperty (geometry.property);
            const auto value = isExplicit ? parseValue (element, geometry.property, path, scope) : Value { *geometry.fallback, {} };
            const auto made = geometry.type != nullptr ? Expression::call (geometry.type, { value.expression }) : value.expression;

            const auto local = limitsText && geometry.name == "text" ? String ("_sourceText") : geometry.local;
            own.push_back ({ Expression::let (local, made), path + "." + geometry.name, element, isExplicit ? geometry.property : Identifier {} });
            uses.add (value.uses);
        }

        // The paint of the shape itself comes first, then the paint the groups around it set and it doesn't
        auto inherited = scope.inherited;
        std::array<int, 3> markers { -1, -1, -1 };
        bool hasFill = false, hasStroke = false;

        // What places a text from its anchor beside its geometry, for the bounds its paints read
        std::map<String, Expression> placement;

        const auto addPaint = [&] (const String& property, const String& output, const Expression& value, const DataTree& origin, const Identifier& originProperty)
        {
            if (isText)
                placement.insert_or_assign (output, value);

            paint.push_back ({ Expression::output (output, value), path + "." + property, origin, originProperty });
            hasFill = hasFill || isFillPaint (property);
            hasStroke = hasStroke || (isText ? output == "labelStroke" : isStrokePaint (property));
        };

        for (int i = 0; i < element.getNumProperties(); ++i)
        {
            const auto propId = element.getPropertyName (i);
            const auto property = propId.toString();
            if (property == "id" || property == "color" || shape->hasGeometry (property))
                continue;

            if (isText && (property == "maxLength" || property == "maxWidth" || property == "ellipsis"))
            {
                auto value = parseValue (element, propId, path, scope);
                if (property == "ellipsis")
                {
                    static const std::vector<Expression> modes { Expression::symbol ("_ellipsisNone"), Expression::symbol ("_ellipsisStart"),
                                                                 Expression::symbol ("_ellipsisMiddle"), Expression::symbol ("_ellipsisEnd") };
                    value.expression = value.expression.withReplacedSymbols ({ "none", "start", "middle", "end" }, modes);
                }

                const auto checked = Expression::call (property == "ellipsis" ? "_textEllipsis" : "_textLimit", { value.expression });
                own.push_back ({ Expression::let ("_" + property, checked), path + "." + property, element, propId });
                uses.add (value.uses);
                continue;
            }

            if (isFillPaint (property))
                eraseInherited (inherited, isFillPaint);
            else if (isStrokePaint (property))
                eraseInherited (inherited, isStrokePaint);
            else
                inherited.erase (property);

            if (const auto marker = getMarkerIndex (property); marker >= 0)
            {
                if (repeated)
                    fail (path + "." + property + ": a shape inside a repeat can't have markers", element, propId);

                if (! isNone (element, propId))
                    markers[(size_t) marker] = findDefinitionIndex (element, propId, path, scope);

                continue;
            }

            if (isNone (element, propId) && (property == "fill" || property == "stroke"))
            {
                if (property == "fill")
                    inherited[property].isNone = true;

                continue;
            }

            if (isPatternProperty (property))
            {
                addPaint (property, property, Expression::symbol (patternPrefix + String (findDefinitionIndex (element, propId, path, scope))), element, propId);
                continue;
            }

            const auto output = shape->findPaintOutput (property);
            const auto value = parseValue (element, propId, path, scope, true);

            addPaint (property, output, wrapForOutput (output, value.expression), element, propId);
            uses.add (value.uses);
        }

        bool fillIsNone = false;

        for (const auto& entry : getInheritablePaintEntries())
        {
            const auto& property = entry.name;
            const auto found = inherited.find (property);

            if (found == inherited.end())
                continue;

            if (found->second.isNone)
            {
                fillIsNone = true;
                continue;
            }

            if (const auto marker = getMarkerIndex (property); marker >= 0)
            {
                if (shape->acceptsMarkers && ! repeated && ! collectsOutlines)
                    markers[(size_t) marker] = found->second.definition;

                continue;
            }

            // Text is only stroked with a color
            const auto output = shape->findPaintOutput (property);
            if (output.isEmpty() || (isText && isStrokePaint (property) && property != "stroke"))
                continue;

            if (isPatternProperty (property))
            {
                addPaint (property, output, Expression::symbol (patternPrefix + String (found->second.definition)), element, {});
                continue;
            }

            addPaint (property, output, wrapForOutput (output, found->second.value.expression), element, {});
            uses.add (found->second.value.uses);
        }

        // A shape without a paint is filled with the color of the Graphics, so no fill at all has to be one drawing nothing
        if (fillIsNone && ! hasFill && ! hasStroke)
        {
            static const auto transparent = parseStatic ("#00000000");
            paint.push_back ({ Expression::output ("fill", transparent), path, element });
        }

        if (uses.objectBounds && isVertex)
            fail (path + ": 'objectBounds' is not available to a 'vertex', which is one point of its line", element);

        if (! shape->shapePath.has_value())
        {
            if (uses.objectBounds && shape->objectBounds.has_value())
                own.push_back ({ Expression::let (objectBoundsSymbol, *shape->objectBounds), path, element });

            const bool needsAnchoredBounds = isText && uses.objectBounds && ! shape->objectBounds.has_value();
            if (limitsText || needsAnchoredBounds)
                compileTextPlacement (own, element, path, placement, limitsText, needsAnchoredBounds);

            for (const auto& statement : shape->lowering)
                own.push_back ({ statement, path, element });
        }
        else if (uses.objectBounds)
        {
            own.push_back ({ Expression::let ("_shape", *shape->shapePath), path, element });
            own.push_back ({ Expression::let (objectBoundsSymbol, Expression::symbol ("_shape.bounds")), path, element });
            own.push_back ({ Expression::output ("path", Expression::symbol ("_shape")), path, element });
        }
        else
        {
            own.push_back ({ Expression::output ("path", *shape->shapePath), path, element });
        }

        auto statements = selectLets (uses);
        statements.reserve (statements.size() + own.size() + paint.size());
        statements.insert (statements.end(), std::make_move_iterator (own.begin()), std::make_move_iterator (own.end()));
        statements.insert (statements.end(), std::make_move_iterator (paint.begin()), std::make_move_iterator (paint.end()));

        auto node = std::make_unique<Node>();
        const auto outputs = compileNode (*node, statements, element);

        auto created = ExpressionDrawing::create (outputs.program, [&outputs] (StringRef name)
        {
            return outputs.find (name);
        });

        if (created.failed())
            fail (path + ": " + created.getErrorMessage(), element);

        node->drawing = std::move (created.getReference());
        node->cache = result.numShapes++;
        node->markers = markers;

        // What the shape is drawn for is kept only as long as its markers are, and reads what they read around it
        for (const auto marker : markers)
            if (marker >= 0 && owner != nullptr)
                keptWith.emplace_back (owner, result.markers[(size_t) marker].get());

        if (node->hasMarkers())
        {
            node->visible = findOutput<bool> (outputs, "visible");
            node->opacity = findOutput<float> (outputs, "opacity");
            node->strokeWidth = findOutput<float> (outputs, "strokeWidth");
            node->transform = findOutput<AffineTransform> (outputs, "transform");
            node->clip = findOutput<Rectangle<float>> (outputs, "clip");
            node->clipPath = findOutput<Path> (outputs, "clipPath");
        }

        return node;
    }

    ExpressionContext& context;
    const DrawingScope& drawingScope;
    const DrawingResolver& drawingResolver;
    const ShaderResolver& shaderResolver;
    const PropertyFunctions* functions;
    Compiled& result;
    std::map<String, PropertyInput> propertyInputs;
    std::vector<DataTree> expansions;
    std::vector<Let> lets;
    std::vector<int> selectedLets, pendingLets;
    std::vector<bool> letIsSelected;
    Node* owner = nullptr;
    bool collectsOutlines = false;
    int numLevels = 1;
    int numLoops = 0;
    int repeatDepth = 0;

    // The groups being compiled, the one the elements go to, and what is kept only as long as something else is
    std::vector<std::unique_ptr<GroupBuild>> groups;
    std::vector<std::pair<Node*, const Node*>> keptWith;
    int currentGroup = -1;
    int filterGroup = -1;

    // What the node compiled last assigns, for the shader it runs to find its uniforms
    NodeOutputs lastOutputs;
};

//==============================================================================
namespace
{

enum class DrawingEllipsis
{
    none,
    start,
    middle,
    end
};

String shortenDrawingText (const String& text, float maxLength, float maxWidth, DrawingEllipsis mode, const Font& font, float spacing)
{
    if (text.isEmpty() || maxLength == 0.0f || maxWidth == 0.0f)
        return {};

    const auto fits = [&] (const String& candidate)
    {
        if (maxWidth < 0.0f || candidate.isEmpty() || font.isEmpty())
            return true;

        StyledText shaped;
        {
            auto modifier = shaped.startUpdate();
            modifier.setWrap (StyledText::noWrap);
            modifier.appendText (candidate, font, -1.0f, spacing);
        }

        return shaped.getComputedTextBounds().getWidth() <= maxWidth;
    };

    const int length = text.length();
    const int limit = maxLength < 0.0f || maxLength >= static_cast<double> (length) ? length : static_cast<int> (maxLength);
    if (limit == length && fits (text))
        return text;

    const auto marker = mode == DrawingEllipsis::none ? String() : String::charToString (0x2026);
    const auto shorten = [&] (int keep)
    {
        const int suffix = mode == DrawingEllipsis::start ? keep : (mode == DrawingEllipsis::middle ? keep / 2 : 0);
        return text.substring (0, keep - suffix) + marker + text.substring (length - suffix);
    };

    // Shape whole candidates so kerning and spacing around the marker count towards the width.
    int high = length;
    if (limit < length)
    {
        high = limit - marker.length();
        const auto candidate = shorten (high);
        if (fits (candidate))
            return candidate;
    }

    if (! fits (marker))
        return {};

    int low = 0;
    while (high - low > 1)
    {
        const int mid = low + (high - low) / 2;
        if (fits (shorten (mid)))
            low = mid;
        else
            high = mid;
    }

    return shorten (low);
}

struct DrawingBaseContext
{
    DrawingBaseContext()
    {
        ExpressionDrawing::declareOutputs (context);
        DrawingScope::addExpressionArrayTypes (context);
        bounds = context.addInput<Rectangle<float>> ("bounds");
        font = context.addInput<Font> ("defaultFont");
        index = context.addInput<int> ("_index");
        context.declareOutput<int> ("_start");
        context.declareOutput<int> ("_end");
        context.declareOutput<Rectangle<float>> ("_area");
        context.declareOutput<String> ("_source");
        context.declareOutput<Fitting> ("_fitting");
        context.declareOutput<Justification::Flags> ("_justification");
        context.declareOutput<Path> ("_maskPath");
        context.declareOutput<LayerMaskMode> ("_maskMode");
        context.declareOutput<Rectangle<float>> ("_viewBox");
        context.declareOutput<Size<float>> ("_size");
        context.declareOutput<Point<float>> ("_reference");
        context.declareOutput<float> ("_angle");
        context.declareOutput<Color> ("_color");
        context.addEnum<DrawingEllipsis> ("_drawingEllipsis", {
            { "_ellipsisNone", DrawingEllipsis::none },
            { "_ellipsisStart", DrawingEllipsis::start },
            { "_ellipsisMiddle", DrawingEllipsis::middle },
            { "_ellipsisEnd", DrawingEllipsis::end },
        });
        context.addFunction ("_textEllipsis", [] (DrawingEllipsis mode) { return mode; });
        // Reserve -1 for omitted limits.
        context.addFunction ("_textLimit", [] (float value) { return jmax (0.0f, std::floor (value)); });
        context.addFunction ("_shortenText", &shortenDrawingText);
        context.addFunction ("_toMaskPath", [] (const Path& p) { return p; });
        context.addFunction ("_toMaskPath", [] (const Rectangle<float>& r)
        {
            Path p;
            p.addRectangle (r);
            return p;
        });
    }

    ExpressionContext context;
    ExpressionInput<Rectangle<float>> bounds;
    ExpressionInput<Font> font;
    ExpressionInput<int> index;
};

const DrawingBaseContext& getDrawingBaseContext()
{
    static const DrawingBaseContext base;
    return base;
}

} // namespace

//==============================================================================
/* The compilations in use, by drawing content. Weak entries, so a compilation goes away with its last style. */
class DrawingStyle::CompiledCache
{
public:
    static CompiledCache& getInstance()
    {
        static CompiledCache cache;
        return cache;
    }

    /* Returns a compilation whose symbols resolve in the scope to the types they had when compiled, and
       whose drawings and shaders found by name are still the same, if any. */
    std::shared_ptr<const Compiled> find (const DataTree& drawing,
                                          const DrawingScope& scope,
                                          const DrawingResolver& drawingResolver,
                                          const ShaderResolver& shaderResolver,
                                          uint64 functionsSerial)
    {
        const auto shape = getShape (drawing);

        for (auto it = entries.begin(); it != entries.end();)
        {
            if (it->compiled.expired())
            {
                it = entries.erase (it);
                continue;
            }

            // Most entries are told apart by their shape alone, without comparing their trees
            auto candidate = it->shape == shape ? it->compiled.lock() : nullptr;

            if (candidate != nullptr
                && candidate->functionsSerial == functionsSerial
                && it->drawing.isEquivalentTo (drawing)
                && std::all_of (candidate->symbols.begin(), candidate->symbols.end(), [&] (const auto& symbol)
                {
                    return scope.resolveSymbol (symbol.first) == symbol.second;
                })
                && std::all_of (candidate->parts.begin(), candidate->parts.end(), [&] (const auto& part)
                {
                    const auto* found = scope.findPart (Identifier (part.first));
                    return found != nullptr && found->isPlaceable == part.second;
                })
                && std::all_of (candidate->dependencies.begin(), candidate->dependencies.end(), [&] (const auto& dependency)
                {
                    return drawingResolver != nullptr && drawingResolver (dependency.first).isEquivalentTo (dependency.second);
                })
                && std::all_of (candidate->shaderDependencies.begin(), candidate->shaderDependencies.end(), [&] (const auto& dependency)
                {
                    // A drawing of that name would be painted in place of the shader
                    if (shaderResolver == nullptr || (drawingResolver != nullptr && drawingResolver (dependency.name).isValid()))
                        return false;

                    const auto found = shaderResolver (dependency.name);

                    if (! found.block.isEquivalentTo (dependency.block) || (found.shader != nullptr) != dependency.isLoaded)
                        return false;

                    return found.shader == nullptr
                        || (found.shader->getInputTextureNames() == dependency.textureNames
                            && found.shader->getUniformLayout().hasMember ("time") == dependency.hasTime);
                }))
            {
                return candidate;
            }

            ++it;
        }

        return nullptr;
    }

    void add (const DataTree& drawing, const std::shared_ptr<const Compiled>& compiled)
    {
        entries.erase (std::remove_if (entries.begin(), entries.end(), [] (const auto& entry)
        {
            return entry.compiled.expired();
        }),
                       entries.end());

        entries.push_back ({ drawing.clone(), getShape (drawing), compiled });
    }

private:
    struct Entry
    {
        DataTree drawing;
        size_t shape = 0;
        std::weak_ptr<const Compiled> compiled;
    };

    /* A number that trees which are equivalent share: the type of the root with how many properties and children
       it has, then the same of each of its children. Those are compared exactly, when the value of a property can
       be equal to another in more than one form. */
    static size_t getShape (const DataTree& tree)
    {
        const auto add = [] (size_t shape, const DataTree& element)
        {
            for (const auto part : { std::hash<Identifier>() (element.getType()), (size_t) element.getNumProperties(), (size_t) element.getNumChildren() })
                shape = shape * 1000003 + part;

            return shape;
        };

        auto shape = add (0, tree);

        for (const auto& child : tree)
            shape = add (shape, child);

        return shape;
    }

    std::vector<Entry> entries;
};

//==============================================================================
DrawingStyle::DrawingStyle (Component& target, DrawingScope::ComponentResolver resolverToUse)
    : targetComponent (&target)
    , componentResolver (std::move (resolverToUse))
    , context (getDrawingBaseContext().context)
    , scope (target, context)
{
    scope.setComponentResolver (componentResolver);
}

DrawingStyle::~DrawingStyle() = default;

ResultValue<DrawingStyle::Ptr> DrawingStyle::create (Component& target,
                                                     const DataTree& drawing,
                                                     DrawingScope::ComponentResolver componentResolver,
                                                     DataTreeDiagnostic* failure,
                                                     const DrawingResolver& drawingResolver,
                                                     const ShaderResolver& shaderResolver)
{
    DrawingStyle::Ptr style (new DrawingStyle (target, std::move (componentResolver)));
    style->drawingTree = drawing;

    const auto functions = PropertyFunctions::find (target);

    auto& cache = CompiledCache::getInstance();
    auto compiled = cache.find (drawing, style->scope, drawingResolver, shaderResolver, functions != nullptr ? functions->getSerial() : 0);

    if (compiled == nullptr)
    {
        auto result = std::make_shared<Compiled>();

        if (const auto compiledResult = Compiler (style->context, style->scope, drawingResolver, shaderResolver, functions.get(), *result).compile (drawing, failure); compiledResult.failed())
            return makeResultValueFail (compiledResult.getErrorMessage());

        cache.add (drawing, result);
        compiled = std::move (result);
    }

    style->instantiate (std::move (compiled), shaderResolver);
    return makeResultValueOk (std::move (style));
}

void DrawingStyle::instantiate (std::shared_ptr<const Compiled> compiledToUse, const ShaderResolver& shaderResolver)
{
    compiled = std::move (compiledToUse);
    slots = std::make_unique<Slot[]> (compiled->groups.size());
    shapeCaches = std::make_unique<ExpressionDrawing::Cache[]> ((size_t) compiled->numShapes);
    media = std::make_unique<Media[]> ((size_t) compiled->numMedia);
    shaderStates = std::make_unique<ShaderState[]> (compiled->shaders.size());
    propertyValues.resize (compiled->properties.size());
    propertyArrays.resize (compiled->properties.size());
    propertySeries.resize (compiled->properties.size());
    levelBounds.resize ((size_t) compiled->numLevels);
    loopIndices.resize ((size_t) compiled->numLoops);

    // The rasters of the patterns and of the filtered layers are made when they are first painted with
    patternSources = std::make_unique<PatternSources[]> (compiled->patterns.size());
    filterSources = std::make_unique<FilterSources[]> (compiled->filtered.size());

    // The compilation is shared with styles finding other shaders under the same names, so each keeps the ones it found
    bool isGivenTime = false;

    for (size_t i = 0; i < compiled->shaders.size(); ++i)
    {
        const auto& use = *compiled->shaders[i]->shader;

        if (shaderResolver != nullptr)
            shaderStates[i].shader = shaderResolver (use.name).shader;

        isGivenTime = isGivenTime || use.isGivenTime;
    }

    if (auto* target = targetComponent.get(); target != nullptr && isGivenTime)
        frameAttachment.emplace (*target, bindFront (&DrawingStyle::advance, this));

    for (size_t i = 0; i < compiled->groups.size(); ++i)
    {
        const auto& group = compiled->groups[i];
        auto& slot = slots[i];

        if (group.program.getNumOutputs() == 0)
            continue;

        // The rows of a repeat are told by their index alone: what does not read it is kept once for them all
        const int rowInputs[] { getDrawingBaseContext().index.index };

        slot.state = group.repeated ? std::make_unique<ExpressionState> (group.program, 64, rowInputs)
                                    : std::make_unique<ExpressionState> (group.program, 1);
        slot.inputs = scope.bindInputs (group.program);

        if (group.repeated)
            slot.state->bindRowIndex (getDrawingBaseContext().index);

        for (const auto& dependency : scope.getDependencies (group.program))
        {
            if (dependency.component == nullptr)
                continue;

            // The component repaints when one of its properties is set, which a state of it, as `hovered`, is not
            if (dependency.component == targetComponent.get())
                if (const auto* own = dependency.component->getTypeInfo().findProperty (dependency.property); own == nullptr || ! own->isState)
                    continue;

            const auto isKnown = std::any_of (dependencies.begin(), dependencies.end(), [&] (const auto& known)
            {
                return known.component == dependency.component && known.property == dependency.property;
            });

            if (! isKnown)
                dependencies.push_back (dependency);
        }
    }

    if (! dependencies.empty())
    {
        observer = std::make_unique<DependencyObserver>();
        observer->onChanged = [this] (Component& component, const Identifier& property)
        {
            auto* target = targetComponent.get();
            if (target == nullptr)
                return;

            const bool matches = std::any_of (dependencies.begin(), dependencies.end(), [&] (const auto& dependency)
            {
                return dependency.component == &component && dependency.property == property;
            });

            if (matches)
                target->repaint();
        };
        observer->onDeleted = [this] (Component& component)
        {
            for (auto& dependency : dependencies)
                if (dependency.component == &component)
                    dependency.component = nullptr;
        };
        observer->observe (dependencies);
    }
}

void DrawingStyle::advance (double elapsedSeconds)
{
    auto* target = targetComponent.get();

    // The time stands still while the component is hidden or has another style, and while its last paint drew no shader that
    // is given the time: one that is not visible, or that the device can't draw
    if (target == nullptr || ! target->isShowing() || target->getStyle().get() != this || ! paintedShaderTime)
        return;

    shaderTime = detail::advanceShaderTime (shaderTime, elapsedSeconds);
    target->repaint();
}

std::vector<DrawingStyle::ElementDescription> DrawingStyle::getElementDescriptions()
{
    return Compiler::describeElements();
}

StringArray DrawingStyle::getShapePaintProperties()
{
    return Compiler::listShapePaint();
}

const String& DrawingStyle::getName() const noexcept
{
    return compiled->name;
}

const std::vector<ComponentProperty>& DrawingStyle::getProperties() const noexcept
{
    return compiled->properties;
}

std::vector<DrawingStyle::Shader> DrawingStyle::getShaders() const
{
    std::vector<Shader> used;

    for (const auto& dependency : compiled->shaderDependencies)
    {
        // Every use of a name has the shader the resolver gave for it
        for (size_t i = 0; i < compiled->shaders.size(); ++i)
        {
            if (compiled->shaders[i]->shader->name == dependency.name)
            {
                used.push_back ({ dependency.block, shaderStates[i].shader });
                break;
            }
        }
    }

    return used;
}

std::vector<DrawingStyle::ShaderFailure> DrawingStyle::getShaderFailures() const
{
    std::vector<ShaderFailure> failures;

    for (size_t i = 0; i < compiled->shaders.size(); ++i)
    {
        const auto& kept = shaderStates[i];

        if (kept.error.isEmpty())
            continue;

        ShaderFailure failure;
        failure.shader.shader = kept.shader;
        failure.message = kept.error;

        for (const auto& dependency : compiled->shaderDependencies)
        {
            if (dependency.name == compiled->shaders[i]->shader->name)
                failure.shader.block = dependency.block;
        }

        failures.push_back (std::move (failure));
    }

    return failures;
}

void DrawingStyle::releaseResources()
{
    // With the device goes what it refused: the shaders are asked of the device of the next window
    for (size_t i = 0; i < compiled->shaders.size(); ++i)
    {
        auto& kept = shaderStates[i];

        kept.target = nullptr;
        kept.series.clear();
        kept.device = nullptr;
        kept.error.clear();
    }

    for (size_t i = 0; i < compiled->patterns.size(); ++i)
        for (auto& source : patternSources[i].sources)
            source->releaseResources();

    for (size_t i = 0; i < compiled->filtered.size(); ++i)
        for (auto& source : filterSources[i].sources)
            source->releaseResources();
}

ResultValue<DrawingStyle::Ptr> DrawingStyle::createWithShaders (const ShaderResolver& shaderResolver, DataTreeDiagnostic* failure) const
{
    auto* target = targetComponent.get();
    if (target == nullptr)
        return makeResultValueFail ("The component the drawing was created for is gone");

    // The drawings it paints are the ones it found: what gave them may be gone
    const auto findUsedDrawing = [this] (const String& name)
    {
        const auto used = std::find_if (compiled->dependencies.begin(), compiled->dependencies.end(), [&name] (const auto& dependency)
        {
            return dependency.first == name;
        });

        return used != compiled->dependencies.end() ? used->second : DataTree();
    };

    auto created = create (*target, drawingTree, componentResolver, failure, findUsedDrawing, shaderResolver);

    if (created.wasOk() && imageResolver != nullptr)
        created.getReference()->setImageResolver (imageResolver);

    return created;
}

void DrawingStyle::setImageResolver (ImageResolver newResolver)
{
    imageResolver = std::move (newResolver);

    // The images found so far, and what was drawn with them, may not be what the resolver gives
    for (int i = 0; i < compiled->numMedia; ++i)
        media[(size_t) i].imageCache.clear();

    redrawPictures();
}

void DrawingStyle::redrawPictures()
{
    for (size_t i = 0; i < compiled->patterns.size(); ++i)
        patternSources[i].drawAgain (numRevisions);

    drawFilteredLayersAgain();

    if (auto* target = targetComponent.get())
        target->repaint();
}

/* Follows the document the files of the images and of the SVG are read through, which tells when one of them changes.
   Another document has other files: what was read through the one before is read again by the paint going on. */
void DrawingStyle::followDocument (ComponentDocument* document)
{
    if (documentLink == nullptr && document != nullptr)
        documentLink = std::make_unique<DocumentLink> (*this);

    if (documentLink == nullptr || ! documentLink->follow (document))
        return;

    for (int i = 0; i < compiled->numMedia; ++i)
    {
        media[(size_t) i].imageCache.clear();
        media[(size_t) i].svgCache.clear();
    }
}

/* Forgets the images and the SVG read from a file that changed, and has what was drawn with them drawn again. */
void DrawingStyle::forgetPictures (const String& path)
{
    const auto isRead = [&path] (const auto& kept)
    {
        return kept.first.trim() == path;
    };

    size_t numForgotten = 0;

    for (int i = 0; i < compiled->numMedia; ++i)
        numForgotten += std::erase_if (media[(size_t) i].imageCache, isRead) + std::erase_if (media[(size_t) i].svgCache, isRead);

    if (numForgotten > 0)
        redrawPictures();
}

/* Reads what the programs take from the component for a paint, and returns the bounds it is painted in. An array is
   read once for all the programs: where the component keeps it when it is a series of the type the drawing declares,
   else converted from the var it is given as. */
Rectangle<float> DrawingStyle::readComponent (const Component& component)
{
    scope.beginUpdates();

    for (size_t i = 0; i < propertyValues.size(); ++i)
    {
        const auto& property = compiled->properties[i];

        propertySeries[i].reset();

        if (property.type == ComponentProperty::Type::array)
        {
            const auto* reflected = component.getTypeInfo().findProperty (property.name);

            if (reflected != nullptr && reflected->isSeries() && reflected->elementType == property.elementType)
            {
                propertySeries[i] = reflected->arrayGetter (component);
                continue;
            }
        }

        propertyValues[i] = component.findProperty (property.name);

        if (property.type == ComponentProperty::Type::array)
            propertyArrays[i].assign (property.elementType, propertyValues[i]);
    }

    const auto bounds = component.getLocalBounds();

    ++paintSerial;
    setLevelBounds (0, bounds);

    return bounds;
}

void DrawingStyle::paint (Graphics& g, const ApplicationTheme& theme, const Component& component)
{
    const auto font = theme.getDefaultFont();
    const auto bounds = readComponent (component);

    paintedShaderTime = false;

    const ScopedValueSetter<const Font*> painting (paintFont, std::addressof (font));
    const ScopedValueSetter<const Component*> painted (paintedComponent, std::addressof (component));
    drawNodes (g, compiled->nodes, { font, bounds, g.getTransform() }, 1);

    // What was kept for turns that are no longer drawn is let go of
    for (size_t i = 0; i < compiled->patterns.size(); ++i)
        patternSources[i].trim (paintSerial);

    for (size_t i = 0; i < compiled->filtered.size(); ++i)
        filterSources[i].trim (paintSerial);
}

int DrawingStyle::getNumKeptRasters() const noexcept
{
    size_t numRasters = 0;

    for (size_t i = 0; i < compiled->patterns.size(); ++i)
        numRasters += patternSources[i].sources.size();

    for (size_t i = 0; i < compiled->filtered.size(); ++i)
        numRasters += filterSources[i].sources.size();

    return static_cast<int> (numRasters);
}

/* Asks what a filtered layer holds whether the component gives it something new, once per paint and before any of
   it is evaluated: every raster kept of it is then drawn again before it is painted with. */
void DrawingStyle::askFilteredLayer (const Node& node, const PaintContext& context)
{
    auto& rasters = filterSources[(size_t) node.filterIndex];

    if (isContentChanged (node, context, rasters.askedSerial))
        rasters.drawAgain (numRevisions);
}

void DrawingStyle::drawFilteredLayersAgain()
{
    for (size_t i = 0; i < compiled->filtered.size(); ++i)
        filterSources[i].drawAgain (numRevisions);
}

std::vector<DrawingStyle::ElementBounds> DrawingStyle::measureElements (const Component& component)
{
    const auto theme = ApplicationTheme::getGlobalTheme();
    const auto font = theme != nullptr ? theme->getDefaultFont() : Font();
    const auto bounds = readComponent (component);

    std::vector<ElementBounds> measured;

    const ScopedValueSetter<const Font*> painting (paintFont, std::addressof (font));
    const ScopedValueSetter<const Component*> painted (paintedComponent, std::addressof (component));
    measureNodes (compiled->nodes, { font, bounds, {} }, {}, 1, measured);

    return measured;
}

std::optional<Path> DrawingStyle::getOutline (const Component& component)
{
    Path outline;
    outline.setUsingNonZeroWinding (true);

    const ScopedValueSetter<Path*> collecting (measuredOutline, std::addressof (outline));
    measureElements (component);

    return outline;
}

std::optional<Size<float>> DrawingStyle::getContentSize (const Component& component)
{
    if (! compiled->hasViewBox || compiled->nodes.empty() || ! compiled->nodes.front()->viewBox.isValid())
        return std::nullopt;

    const auto theme = ApplicationTheme::getGlobalTheme();
    const auto font = theme != nullptr ? theme->getDefaultFont() : Font();
    const auto bounds = readComponent (component);
    const auto& root = *compiled->nodes.front();

    const ScopedValueSetter<const Font*> painting (paintFont, std::addressof (font));
    const ScopedValueSetter<const Component*> painted (paintedComponent, std::addressof (component));

    auto* slot = prepare (root, { font, bounds, {} });
    if (slot == nullptr)
        return std::nullopt;

    const auto viewBox = slot->state->get (root.viewBox);
    return viewBox.isEmpty() ? std::nullopt : std::make_optional (viewBox.getSize());
}

/* Evaluates the rectangle a group draws what it holds in, and makes it the bounds of what it holds. Returns false
   when there is nothing to draw in. A group mapping what it holds gives the mapping, and the area it is clipped to. */
bool DrawingStyle::enterGroupBounds (const Node& node, Slot& slot, AffineTransform& mapping, std::optional<Rectangle<float>>& clip)
{
    const auto area = slot.state->get (node.area);
    auto childBounds = area;

    if (node.mapsToArea)
    {
        childBounds = node.viewBox.isValid() ? slot.state->get (node.viewBox) : area.withZeroPosition();

        if (area.isEmpty() || childBounds.isEmpty())
            return false;

        if (node.clipsToArea)
            clip = area;

        mapping = node.viewBox.isValid()
                    ? childBounds.getTransformToFit (area,
                                                     node.fitting.isValid() ? slot.state->get (node.fitting) : Fitting::scaleToFit,
                                                     Justification (node.justification.isValid() ? slot.state->get (node.justification) : Justification::center))
                    : AffineTransform::translation (area.getX(), area.getY());
    }

    setLevelBounds (node.boundsLevel, childBounds);
    return true;
}

Rectangle<float> DrawingStyle::measureNodes (const std::vector<std::unique_ptr<Node>>& children,
                                             const PaintContext& context,
                                             const AffineTransform& transform,
                                             int numRows,
                                             std::vector<ElementBounds>& measured)
{
    Rectangle<float> covered;

    for (const auto& node : children)
    {
        const auto bounds = measureNode (*node, context, transform, numRows, measured);

        if (! bounds.isEmpty())
            covered = covered.isEmpty() ? bounds : covered.unionWith (bounds);
    }

    return covered;
}

/* Follows drawNode without drawing: what an element is drawn under is what places it. */
Rectangle<float> DrawingStyle::measureNode (const Node& node,
                                            const PaintContext& context,
                                            const AffineTransform& transform,
                                            int numRows,
                                            std::vector<ElementBounds>& measured)
{
    auto* slot = prepare (node, context);

    // An element is told before what it holds, as it is painted
    const auto index = measured.size();
    measured.push_back ({ node.path, node.type, node.id, {}, {}, numRows, {} });

    if (node.kind == Node::Kind::shape)
    {
        const auto outline = getShapeOutline (node, *slot, numRows, true);
        auto bounds = outline.getBoundsTransformed (transform);

        // Shapes turning the same way add up under the non-zero rule, however they overlap
        if (measuredOutline != nullptr)
            measuredOutline->appendPath (outline.isClockwise() ? outline : outline.reversed(), transform);

        const auto labelBounds = [&] (bool ofGlyphs)
        {
            if (! node.repeated)
                return node.drawing.getEvaluatedLabelBounds (*slot->state, &context.font, ofGlyphs);

            slot->collectedRows = -1;
            return node.drawing.getLabelBounds (*slot->state, numRows, &context.font, ofGlyphs);
        };

        const auto glyphs = labelBounds (true).transformed (transform);

        // A text takes the pointer over the box of its glyphs: glyph by glyph it would be hard to press
        if (measuredOutline != nullptr && ! glyphs.isEmpty())
            measuredOutline->addRectangle (glyphs);

        if (bounds.isEmpty())
            bounds = labelBounds (false).transformed (transform);

        measured[index].bounds = bounds;
        measured[index].textBounds = glyphs;

        return bounds;
    }

    if (node.kind == Node::Kind::image || node.kind == Node::Kind::svg)
    {
        Rectangle<float> bounds;

        for (int startRow = 0; startRow < numRows;)
        {
            const auto numEvaluated = evaluateRows (node, *slot, startRow, numRows);
            if (numEvaluated <= 0)
                break;

            const auto* visibleLanes = node.visible.isValid() ? slot->state->getLanes (node.visible).data() : nullptr;
            const auto* areaLanes = slot->state->getLanes (node.area).data();
            const auto* transformLanes = node.transform.isValid() ? slot->state->getLanes (node.transform).data() : nullptr;

            for (int lane = 0; lane < numEvaluated; ++lane)
            {
                if ((visibleLanes != nullptr && ! visibleLanes[lane]) || areaLanes[lane].isEmpty())
                    continue;

                const auto area = areaLanes[lane].transformed (transformLanes != nullptr ? transformLanes[lane].followedBy (transform) : transform);
                bounds = bounds.isEmpty() ? area : bounds.unionWith (area);

                if (measuredOutline != nullptr)
                    measuredOutline->addRectangle (area);
            }

            startRow += numEvaluated;
        }

        measured[index].bounds = bounds;
        return bounds;
    }

    // What is not drawn is not told
    const auto skip = [&measured, index]
    {
        measured.resize (index);
        return Rectangle<float>();
    };

    if (slot != nullptr && node.visible.isValid() && ! slot->state->get (node.visible))
        return skip();

    Rectangle<float> bounds;

    switch (node.kind)
    {
        case Node::Kind::repeat:
        {
            const auto count = getRepeatCount (node, *slot);

            if (node.loopLevel < 0)
            {
                if (count > 0)
                    bounds = measureNodes (node.children, context, transform, count, measured);

                break;
            }

            const auto unite = [] (const Rectangle<float>& covered, const Rectangle<float>& added)
            {
                return covered.isEmpty() ? added : (added.isEmpty() ? covered : covered.unionWith (added));
            };

            const ScopedValueSetter<int> turns (numLoopTurns, numLoopTurns * jmax (1, count));
            const auto first = static_cast<std::ptrdiff_t> (measured.size());

            for (int turn = 0; turn < count; ++turn)
            {
                setLoopIndex (node.loopLevel, turn);

                // An element is told once: what a turn draws is added to what the turns before it drew
                std::vector<ElementBounds> drawn;
                bounds = unite (bounds, measureNodes (node.children, context, transform, numRows, drawn));

                for (auto& element : drawn)
                {
                    const auto known = std::find_if (measured.begin() + first, measured.end(), [&element] (const ElementBounds& other)
                    {
                        return other.path == element.path;
                    });

                    if (known == measured.end())
                    {
                        measured.push_back (std::move (element));
                        continue;
                    }

                    known->bounds = unite (known->bounds, element.bounds);
                    known->textBounds = unite (known->textBounds, element.textBounds);
                    known->numRows += element.numRows;
                }
            }

            break;
        }

        case Node::Kind::group:
        {
            auto childTransform = (slot != nullptr && node.transform.isValid()) ? slot->state->get (node.transform).followedBy (transform) : transform;

            if (node.boundsLevel >= 0)
            {
                AffineTransform mapping;
                std::optional<Rectangle<float>> clip;

                if (! enterGroupBounds (node, *slot, mapping, clip))
                    return skip();

                childTransform = mapping.followedBy (childTransform);
            }

            bounds = measureNodes (node.children, context, childTransform, numRows, measured);
            break;
        }

        case Node::Kind::clip:
        case Node::Kind::layer:
            // What a filtered layer holds is evaluated here with nothing drawn: its rasters are told now if it changed
            if (node.filter != nullptr)
                askFilteredLayer (node, context);

            bounds = measureNodes (node.children, context, transform, numRows, measured);

            if (node.filter != nullptr)
                measureFilterShaders (*node.filter, context, transform, numRows, measured);

            break;

        case Node::Kind::shader:
        {
            const auto area = slot->state->get (node.area);
            const auto placed = node.transform.isValid() ? slot->state->get (node.transform).followedBy (transform) : transform;

            bounds = area.transformed (placed);
            measured[index].uniforms = prepareShader (node, slot, area, placed, 1.0f, std::numeric_limits<int>::max()).uniforms;
            break;
        }

        case Node::Kind::part:
        {
            const auto* painted = getPaintedComponent();
            const auto* part = painted != nullptr ? painted->getTypeInfo().findPart (node.part) : nullptr;
            if (part == nullptr)
                return skip();

            const auto area = node.placesPart && part->isPlaceable ? slot->state->get (node.area) : part->getArea (*painted);

            bounds = area.transformed (node.transform.isValid() ? slot->state->get (node.transform).followedBy (transform) : transform);
            break;
        }

        case Node::Kind::shape:
        case Node::Kind::image:
        case Node::Kind::svg:
        case Node::Kind::mask:
        case Node::Kind::clipShapes:
        case Node::Kind::pattern:
        case Node::Kind::marker:
        case Node::Kind::filter:
        case Node::Kind::filterPrimitive:
            return skip();
    }

    measured[index].bounds = bounds;
    return bounds;
}

/* Tells the shaders a filter runs, each with the bounds of the filter and the uniforms it is given. */
void DrawingStyle::measureFilterShaders (const Node& filterNode,
                                         const PaintContext& context,
                                         const AffineTransform& transform,
                                         int numRows,
                                         std::vector<ElementBounds>& measured)
{
    auto* filterSlot = prepare (filterNode, context);
    if (filterSlot == nullptr)
        return;

    const auto region = filterSlot->state->get (filterNode.area);

    for (const auto& child : filterNode.children)
        if (child->shader != nullptr)
            measured.push_back ({ child->path, child->type, child->id, region.transformed (transform), {}, numRows, readFilterUniforms (*child, context, region, transform, 1.0f) });
}

/* Makes a rectangle the bounds of a level, and a turn the index of a repeat: the groups reading them are given
   them again once one is another. */
void DrawingStyle::setLevelBounds (int level, const Rectangle<float>& bounds)
{
    auto& current = levelBounds[(size_t) level];

    if (current == bounds)
        return;

    current = bounds;
    ++contextSerial;
}

void DrawingStyle::setLoopIndex (int loop, int turn)
{
    auto& current = loopIndices[(size_t) loop];

    if (current == turn)
        return;

    current = turn;
    ++contextSerial;
}

/* Gives the state of a group what its program reads of the component, once per paint: its bounds and its states,
   the font and the properties of the drawing. */
void DrawingStyle::feedComponent (const Group& group, Slot& slot, const PaintContext& context)
{
    if (slot.fedSerial == paintSerial)
        return;

    auto& state = *slot.state;
    const auto& base = getDrawingBaseContext();

    slot.fedSerial = paintSerial;
    state.set (base.bounds, levelBounds.front());
    state.set (base.font, context.font);
    scope.updateInputs (slot.inputs, state);

    for (const auto& input : group.properties)
    {
        const auto& value = propertyValues[(size_t) input.property];
        const auto& property = compiled->properties[(size_t) input.property];

        if (input.isSet)
            state.set (ExpressionInput<bool> { input.input }, ! value.isVoid());
        else if (const auto& series = propertySeries[(size_t) input.property])
            DrawingScope::bindArrayView (state, input.input, property.elementType, *series);
        else if (property.type == ComponentProperty::Type::array)
            propertyArrays[(size_t) input.property].attach (state, input.input);
        else if (! value.isVoid())
            DrawingScope::setInputValue (state, input.input, property.type, property.elementType, value, propertyArrays[(size_t) input.property]);
    }
}

/* Returns the state of the group a node is evaluated with, given what it reads and evaluated: once per paint, and
   again when the style set a level or a turn it reads to something else. The rows of a repeat are evaluated by
   what draws them. */
DrawingStyle::Slot* DrawingStyle::prepare (const Node& node, const PaintContext& context)
{
    if (node.slot < 0)
        return nullptr;

    const auto& group = compiled->groups[(size_t) node.slot];
    auto& slot = slots[(size_t) node.slot];
    auto& state = *slot.state;

    if (slot.preparedSerial != paintSerial || slot.contextSerial != contextSerial)
    {
        slot.preparedSerial = paintSerial;
        slot.contextSerial = contextSerial;
        feedComponent (group, slot, context);

        for (const auto& input : group.levels)
            state.set (ExpressionInput<Rectangle<float>> { input.input }, levelBounds[(size_t) input.index]);

        for (const auto& input : group.patterns)
            state.set (ExpressionInput<PatternPaint> { input.input }, preparePattern (input.index, context).paint);

        for (const auto& input : group.loops)
            state.set (ExpressionInput<int> { input.input }, loopIndices[(size_t) input.index]);
    }

    // What is drawn from here on shows what the group now reads
    slot.staleSerial = 0;

    if (! group.repeated && (slot.evaluatedSerial != paintSerial || state.hasChangedInputs()))
    {
        slot.evaluatedSerial = paintSerial;
        state.evaluate();
    }

    return &slot;
}

/* Evaluates rows of a node run as the rows of a repeat, and returns how many were. A node evaluated with its group
   has its one row evaluated already. */
int DrawingStyle::evaluateRows (const Node& node, Slot& slot, int startRow, int numRows)
{
    if (node.repeated)
    {
        slot.collectedRows = -1;
        return slot.state->evaluateBlock (startRow, numRows - startRow);
    }

    jassert (numRows == 1);
    return startRow == 0 ? 1 : 0;
}

Path DrawingStyle::getShapeOutline (const Node& node, Slot& slot, int numRows, bool applyTransforms)
{
    if (! node.repeated)
        return node.drawing.getEvaluatedOutline (*slot.state, applyTransforms);

    slot.collectedRows = -1;
    return node.drawing.getOutline (*slot.state, numRows, applyTransforms);
}

Path DrawingStyle::getLabelOutline (const Node& node, Slot& slot, int numRows, const Font& font)
{
    if (! node.repeated)
        return node.drawing.getEvaluatedLabelOutline (*slot.state, std::addressof (font));

    slot.collectedRows = -1;
    return node.drawing.getLabelOutline (*slot.state, numRows, std::addressof (font));
}

/* Draws what a repeat of shapes holds for its rows. The rows are evaluated once for all the shapes, each taking
   its own from every block of them, then each element is drawn for all its rows, in its turn. While the group
   reads what it read when the rows were last taken, they are not evaluated: the shapes draw the ones they kept. */
void DrawingStyle::drawRows (Graphics& g, const Node& repeat, const PaintContext& context, int numRows)
{
    Slot* rows = nullptr;

    for (const auto& child : repeat.children)
        if (auto* slot = prepare (*child, context); slot != nullptr && child->kind == Node::Kind::shape)
            rows = slot;

    if (rows != nullptr && ! (rows->collectedRows == numRows && rows->state->isUpToDate()))
    {
        for (int startRow = 0; startRow < numRows;)
        {
            const auto numEvaluated = rows->state->evaluateBlock (startRow, numRows - startRow);
            if (numEvaluated <= 0)
                break;

            bool hasTakenRows = false;

            for (const auto& child : repeat.children)
                if (child->kind == Node::Kind::shape)
                    hasTakenRows = child->drawing.collectRows (*rows->state, startRow, numRows, shapeCaches[(size_t) child->cache]) || hasTakenRows;

            // The first block told every shape that its rows are the ones it kept
            if (! hasTakenRows)
                break;

            startRow += numEvaluated;
        }
    }

    drawNodes (g, repeat.children, context, numRows);

    // What else the repeat holds was evaluated for the same rows
    if (rows != nullptr)
        rows->collectedRows = numRows;
}

/* Tells, once per paint, whether the elements of a tile or of a filtered layer may draw something else than the
   rasters kept of them show, for what the component gives them: they are not evaluated, only given the component.
   What is around them is not asked here, as each raster is kept for what was around it (see isDrawnWith). A group
   told to read something else, which was not evaluated since, has nothing new to tell: nothing drawn since shows
   it, as what a group that is not visible holds. Whatever evaluates the elements where nothing is drawn, as
   measuring or drawing a layer without its filter do, has to mark what is kept of them. */
bool DrawingStyle::isContentChanged (const Node& node, const PaintContext& context, uint32& askedSerial)
{
    if (node.isStatic || askedSerial == paintSerial)
        return false;

    const auto lastAsked = std::exchange (askedSerial, paintSerial);

    // Each group is asked anew
    ++checkSerial;

    return hasContentChanged (node.children, context, node.boundsLevel, lastAsked);
}

bool DrawingStyle::hasContentChanged (const std::vector<std::unique_ptr<Node>>& nodes, const PaintContext& context, int numLevels, uint32 lastAsked)
{
    // The ones that always may are found before anything is given to the programs of the others
    const bool holdsMoreThanIsRead = std::any_of (nodes.begin(), nodes.end(), [] (const auto& node)
    {
        return node->paintsMoreThanItReads();
    });

    if (holdsMoreThanIsRead)
        return true;

    // Every group is asked, whatever the ones before it tell: one that is not would tell later what it could now
    bool hasChanged = false;

    for (const auto& node : nodes)
        hasChanged = hasContentChanged (*node, context, numLevels, lastAsked) || hasChanged;

    return hasChanged;
}

bool DrawingStyle::hasContentChanged (const Node& node, const PaintContext& context, int numLevels, uint32 lastAsked)
{
    if (node.paintsMoreThanItReads())
        return true;

    bool hasChanged = false;

    if (node.slot >= 0)
    {
        const auto& group = compiled->groups[(size_t) node.slot];
        auto& slot = slots[(size_t) node.slot];

        // A group is asked once for all its elements
        if (slot.checkedSerial != checkSerial)
        {
            slot.checkedSerial = checkSerial;
            feedComponent (group, slot, context);

            if (slot.state->isUpToDate())
                slot.staleSerial = 0;
            else if (slot.staleSerial == 0)
                slot.staleSerial = paintSerial;

            slot.hasChanged = slot.staleSerial > lastAsked;

            // The tiles of the patterns defined among the elements are part of what they draw
            for (const auto& input : group.patterns)
            {
                const auto& pattern = *compiled->patterns[(size_t) input.index];

                if (pattern.boundsLevel >= numLevels)
                    slot.hasChanged = hasContentChanged (pattern, context, numLevels, lastAsked) || slot.hasChanged;
            }
        }

        hasChanged = slot.hasChanged;
    }

    hasChanged = hasContentChanged (node.children, context, numLevels, lastAsked) || hasChanged;
    hasChanged = hasContentChanged (node.masks, context, numLevels, lastAsked) || hasChanged;
    hasChanged = hasContentChanged (node.clipShapes, context, numLevels, lastAsked) || hasChanged;

    return (node.filter != nullptr && hasContentChanged (*node.filter, context, numLevels, lastAsked)) || hasChanged;
}

/* Tells whether a raster was drawn with what is now around its pattern or its filtered layer, and keeps what is. */
bool DrawingStyle::isDrawnWith (const Node& node, const Surroundings& kept, const PaintContext& context)
{
    const auto& around = *node.around;

    for (size_t i = 0; i < around.loops.size(); ++i)
        if (kept.turns[i] != loopIndices[(size_t) around.loops[i]])
            return false;

    for (size_t i = 0; i < around.levels.size(); ++i)
        if (kept.levels[i] != levelBounds[(size_t) around.levels[i]])
            return false;

    for (size_t i = 0; i < around.patterns.size(); ++i)
    {
        const auto& tile = preparePattern (around.patterns[i], context);

        if (kept.tiles[i] != std::make_pair (tile.paint, tile.revision))
            return false;
    }

    return true;
}

void DrawingStyle::keepSurroundings (const Node& node, Surroundings& kept, const PaintContext& context)
{
    const auto& around = *node.around;

    kept.turns.resize (around.loops.size());
    kept.levels.resize (around.levels.size());
    kept.tiles.resize (around.patterns.size());

    for (size_t i = 0; i < around.loops.size(); ++i)
        kept.turns[i] = loopIndices[(size_t) around.loops[i]];

    for (size_t i = 0; i < around.levels.size(); ++i)
        kept.levels[i] = levelBounds[(size_t) around.levels[i]];

    for (size_t i = 0; i < around.patterns.size(); ++i)
    {
        const auto& tile = preparePattern (around.patterns[i], context);
        kept.tiles[i] = { tile.paint, tile.revision };
    }
}

/* Evaluates a pattern for what is being drawn: where its tiles are, and which of the tiles kept of it is the one to
   paint with, drawn again when it has to be. It is done once per paint, and again once a level or a turn is another:
   a pattern defined in a repeat has a tile for each turn giving it something else to draw. */
DrawingStyle::PatternSource& DrawingStyle::preparePattern (int index, const PaintContext& context)
{
    auto& tiles = patternSources[(size_t) index];

    if (tiles.current != nullptr && tiles.preparedSerial == paintSerial && tiles.preparedContext == contextSerial)
        return *tiles.current;

    const auto& node = *compiled->patterns[(size_t) index];
    auto& state = *prepare (node, context)->state;

    const auto tile = state.get (node.area);
    const auto contentBounds = node.viewBox.isValid() ? state.get (node.viewBox) : tile.withZeroPosition();
    AffineTransform contentTransform;

    if (node.viewBox.isValid())
    {
        contentTransform = contentBounds.getTransformToFit (tile.withZeroPosition(),
                                                           node.fitting.isValid() ? state.get (node.fitting) : Fitting::scaleToFit,
                                                           Justification (node.justification.isValid() ? state.get (node.justification) : Justification::center));
    }

    // A static tile only changes with where it is drawn and what is around it, any other one with what its
    // elements read of the component too
    if (isContentChanged (node, context, tiles.askedSerial))
        tiles.drawAgain (numRevisions);

    const auto [source, fit] = tiles.take (paintSerial, [&] (const PatternSource& candidate)
    {
        const bool isKept = tile == candidate.tile
                         && contentBounds == candidate.contentBounds
                         && contentTransform == candidate.contentTransform
                         && context.font == candidate.font
                         && isDrawnWith (node, candidate.around, context);

        return isKept ? KeptFit::all : KeptFit::none;
    }, [&]
    {
        return std::make_unique<PatternSource> (*this, node);
    });

    if (fit != KeptFit::all)
    {
        source->markDirty();
        source->revision = ++numRevisions;
        source->tile = tile;
        source->contentBounds = contentBounds;
        source->contentTransform = contentTransform;
        source->font = context.font;
        keepSurroundings (node, source->around, context);
    }

    source->paint = { source,
                      AffineTransform::translation (tile.getX(), tile.getY())
                          .followedBy (node.transform.isValid() ? state.get (node.transform) : AffineTransform()) };

    tiles.current = source;
    tiles.preparedSerial = paintSerial;
    tiles.preparedContext = contextSerial;

    return *source;
}

void DrawingStyle::drawPattern (Graphics& g, PatternSource& source)
{
    // A tile asked for outside of a paint is not drawn, and is not kept as if it were
    if (paintFont == nullptr)
    {
        source.markDirty();
        return;
    }

    const auto savedState = g.saveState();
    const PaintContext context { *paintFont, source.tile.withZeroPosition(), g.getTransform() };

    ++numRastersDrawn;
    g.setTransform (source.contentTransform.followedBy (g.getTransform()));
    setLevelBounds (source.node.boundsLevel, source.contentBounds);

    // The repeats of a tile are its own, whatever is being drawn when the tile is asked for
    const ScopedValueSetter<int> turns (numLoopTurns, 1);
    drawNodes (g, source.node.children, context, 1);
}

/* Draws the markers of a shape at its vertices, with the transform, the clip and the opacity of the shape. */
void DrawingStyle::drawMarkers (Graphics& g, const Node& node, Slot& slot, const PaintContext& context)
{
    auto& state = *slot.state;

    if (node.visible.isValid() && ! state.get (node.visible))
        return;

    const PathMarkers placements (getShapeOutline (node, slot, 1, false));
    const std::array<Span<const PathMarkers::Placement>, 3> vertices { placements.getStarts(), placements.getMids(), placements.getEnds() };

    const auto savedState = g.saveState();
    const auto strokeWidth = node.strokeWidth.isValid() ? state.get (node.strokeWidth) : g.getStrokeWidth();

    if (node.clip.isValid())
        g.setClipPath (state.get (node.clip));

    if (node.clipPath.isValid())
        g.setClipPath (state.get (node.clipPath));

    if (node.transform.isValid())
        g.setTransform (state.get (node.transform).followedBy (g.getTransform()));

    if (node.opacity.isValid())
        g.setOpacity (g.getOpacity() * jlimit (0.0f, 1.0f, state.get (node.opacity)));

    for (size_t i = 0; i < vertices.size(); ++i)
    {
        if (node.markers[i] < 0 || vertices[i].empty())
            continue;

        const auto& marker = *compiled->markers[(size_t) node.markers[i]];
        auto& markerState = *prepare (marker, context)->state;

        PathMarkers::Shape shape;
        shape.reference = markerState.get (marker.reference);
        shape.size = markerState.get (marker.size);
        shape.scalesWithStrokeWidth = marker.scalesWithStrokeWidth;

        if (marker.viewBox.isValid())
            shape.viewBox = markerState.get (marker.viewBox);

        if (marker.angle.isValid())
            shape.angle = markerState.get (marker.angle);

        setLevelBounds (marker.boundsLevel, shape.viewBox.value_or (Rectangle<float> (Point<float>(), shape.size)));

        for (auto placement : vertices[i])
        {
            if (i == 0 && marker.reversesStart)
                placement.angle += MathConstants<float>::pi;

            const auto markerSavedState = g.saveState();
            g.setTransform (PathMarkers::getTransform (placement, shape, strokeWidth).followedBy (g.getTransform()));
            drawNodes (g, marker.children, context, 1);
        }
    }
}

/* Returns the geometry of shapes, to clip to. */
Path DrawingStyle::collectOutline (const std::vector<std::unique_ptr<Node>>& shapes, const PaintContext& context, int numRows)
{
    Path outline;

    for (const auto& shape : shapes)
    {
        auto* slot = prepare (*shape, context);

        if (shape->kind == Node::Kind::shape)
        {
            // A text is clipped to through its glyphs. Either turns the way the others do, to add up with them
            for (const auto& shapeOutline : { getShapeOutline (*shape, *slot, numRows, true), getLabelOutline (*shape, *slot, numRows, context.font) })
                if (! shapeOutline.isEmpty())
                    outline.appendPath (shapeOutline.isClockwise() ? shapeOutline : shapeOutline.reversed());

            continue;
        }

        const auto count = jlimit<int64> (0, maxRepeatCount, (int64) slot->state->get (shape->end) - slot->state->get (shape->start));
        if (count > 0)
            outline.appendPath (collectOutline (shape->children, context, (int) count));
    }

    return outline;
}

void DrawingStyle::applyClips (Graphics& g, const Node& node, Slot* slot, const PaintContext& context, int numRows)
{
    if (slot != nullptr && node.clip.isValid())
        g.setClipPath (slot->state->get (node.clip));

    if (slot != nullptr && node.clipPath.isValid())
        g.setClipPath (slot->state->get (node.clipPath));

    for (const auto& shapes : node.clipShapes)
        g.setClipPath (collectOutline (shapes->children, context, numRows));
}

/* The turns a repeat runs. Those of a repeat drawn turn after turn count with the turns of the ones
   around it, so that repeats inside one another run no more than a repeat does. */
int DrawingStyle::getRepeatCount (const Node& node, const Slot& slot) const
{
    const auto limit = node.loopLevel >= 0 ? maxRepeatCount / numLoopTurns : maxRepeatCount;

    return static_cast<int> (jlimit<int64> (0, limit, static_cast<int64> (slot.state->get (node.end)) - slot.state->get (node.start)));
}

void DrawingStyle::drawNodes (Graphics& g, const std::vector<std::unique_ptr<Node>>& children, const PaintContext& context, int numRows)
{
    for (const auto& node : children)
        drawNode (g, *node, context, numRows);
}

void DrawingStyle::drawNode (Graphics& g, const Node& node, const PaintContext& context, int numRows)
{
    auto* slot = prepare (node, context);

    if (node.kind == Node::Kind::shape)
    {
        // The rows of a repeat were taken from its state by drawRows, the others were evaluated with their group
        auto& cache = shapeCaches[(size_t) node.cache];

        if (node.repeated)
            node.drawing.drawCollected (g, &context.font, cache);
        else
            node.drawing.drawEvaluated (g, *slot->state, &context.font, &cache);

        if (node.hasMarkers())
            drawMarkers (g, node, *slot, context);

        return;
    }

    if (node.kind == Node::Kind::image || node.kind == Node::Kind::svg)
    {
        const auto* target = targetComponent.get();
        followDocument (ComponentDocument::findFor (target));

        for (int startRow = 0; startRow < numRows;)
        {
            const auto numEvaluated = evaluateRows (node, *slot, startRow, numRows);
            if (numEvaluated <= 0)
                break;

            const auto* visibleLanes = node.visible.isValid() ? slot->state->getLanes (node.visible).data() : nullptr;
            const auto* areaLanes = slot->state->getLanes (node.area).data();
            const auto* sourceLanes = slot->state->getLanes (node.source).data();
            const auto* fittingLanes = node.fitting.isValid() ? slot->state->getLanes (node.fitting).data() : nullptr;
            const auto* justLanes = node.justification.isValid() ? slot->state->getLanes (node.justification).data() : nullptr;
            const auto* opacityLanes = node.opacity.isValid() ? slot->state->getLanes (node.opacity).data() : nullptr;
            const auto* blendLanes = node.blend.isValid() ? slot->state->getLanes (node.blend).data() : nullptr;
            const auto* tintLanes = node.tint.isValid() ? slot->state->getLanes (node.tint).data() : nullptr;
            const auto* transformLanes = node.transform.isValid() ? slot->state->getLanes (node.transform).data() : nullptr;
            const auto* clipLanes = node.clip.isValid() ? slot->state->getLanes (node.clip).data() : nullptr;
            const auto* clipPathLanes = node.clipPath.isValid() ? slot->state->getLanes (node.clipPath).data() : nullptr;

            for (int lane = 0; lane < numEvaluated; ++lane)
            {
                if (visibleLanes != nullptr && ! visibleLanes[lane])
                    continue;

                const auto targetArea = areaLanes[lane];
                const auto& src = sourceLanes[lane];
                if (targetArea.isEmpty() || src.isEmpty())
                    continue;

                const float opacity = opacityLanes != nullptr ? jlimit (0.0f, 1.0f, opacityLanes[lane]) : 1.0f;
                if (opacity <= 0.0f)
                    continue;

                const auto fitting = fittingLanes != nullptr ? fittingLanes[lane] : Fitting::scaleToFit;
                const Justification justification (justLanes != nullptr ? justLanes[lane] : Justification::center);

                const auto savedState = g.saveState();

                if (clipLanes != nullptr)
                    g.setClipPath (clipLanes[lane]);

                if (clipPathLanes != nullptr)
                    g.setClipPath (clipPathLanes[lane]);

                if (transformLanes != nullptr)
                    g.setTransform (transformLanes[lane].followedBy (g.getTransform()));

                if (opacity < 1.0f)
                    g.setOpacity (g.getOpacity() * opacity);

                if (blendLanes != nullptr)
                    g.setBlendMode (blendLanes[lane]);

                if (tintLanes != nullptr)
                    g.setTint (tintLanes[lane]);

                if (node.kind == Node::Kind::svg)
                {
                    if (const auto drawable = resolveDrawingSvg (media[(size_t) node.cache].svgCache, src, node.svgInlineOnly, target))
                        drawable->paint (g, targetArea, fitting, justification);
                }
                else if (const auto& image = resolveDrawingImage (media[(size_t) node.cache].imageCache, src, target, imageResolver); image.isValid())
                {
                    g.drawFittedImage (image, targetArea, fitting, justification);
                }
            }

            startRow += numEvaluated;
        }

        return;
    }

    if (slot != nullptr && node.visible.isValid() && ! slot->state->get (node.visible))
        return;

    switch (node.kind)
    {
        case Node::Kind::repeat:
        {
            const auto count = getRepeatCount (node, *slot);

            if (node.loopLevel < 0)
            {
                if (count > 0)
                    drawRows (g, node, context, count);

                break;
            }

            // What holds containers is drawn turn after turn, each reading its index
            const ScopedValueSetter<int> turns (numLoopTurns, numLoopTurns * jmax (1, count));

            for (int turn = 0; turn < count; ++turn)
            {
                setLoopIndex (node.loopLevel, turn);
                drawNodes (g, node.children, context, numRows);
            }

            break;
        }

        case Node::Kind::group:
        {
            const auto opacity = (slot != nullptr && node.opacity.isValid()) ? jlimit (0.0f, 1.0f, slot->state->get (node.opacity)) : 1.0f;

            if (opacity <= 0.0f)
                break;

            const auto savedState = g.saveState();

            if (opacity < 1.0f)
                g.setOpacity (g.getOpacity() * opacity);

            if (slot != nullptr && node.blend.isValid())
                g.setBlendMode (slot->state->get (node.blend));

            if (slot != nullptr && node.transform.isValid())
                g.setTransform (slot->state->get (node.transform).followedBy (g.getTransform()));

            if (node.boundsLevel >= 0)
            {
                // The children are drawn in bounds of their own: the area itself, or a view box mapped to it
                AffineTransform mapping;
                std::optional<Rectangle<float>> clip;

                if (! enterGroupBounds (node, *slot, mapping, clip))
                    break;

                if (clip.has_value())
                    g.setClipPath (*clip);

                if (node.mapsToArea)
                    g.setTransform (mapping.followedBy (g.getTransform()));
            }

            drawNodes (g, node.children, context, numRows);
            break;
        }

        case Node::Kind::clip:
        {
            const auto savedState = g.saveState();

            applyClips (g, node, slot, context, numRows);
            drawNodes (g, node.children, context, numRows);
            break;
        }

        case Node::Kind::layer:
        {
            const auto opacity = (slot != nullptr && node.opacity.isValid()) ? jlimit (0.0f, 1.0f, slot->state->get (node.opacity)) : 1.0f;

            if (opacity <= 0.0f)
                break;

            const bool hasBlend = slot != nullptr && node.blend.isValid() && slot->state->get (node.blend) != BlendMode::SrcOver;
            const bool hasMaskPath = slot != nullptr && node.maskPath.isValid();
            const bool hasMasks = hasMaskPath || ! node.masks.empty();

            // The shapes the layer is clipped to are evaluated with what it holds, which is asked before they are
            if (node.filter != nullptr)
                askFilteredLayer (node, context);

            const auto savedState = g.saveState();
            applyClips (g, node, slot, context, numRows);

            if (node.filter != nullptr)
            {
                // What the filter makes of the layer gets its opacity and its blend mode
                const auto filteredState = g.saveState();
                g.setOpacity (g.getOpacity() * opacity);

                if (hasBlend)
                    g.setBlendMode (slot->state->get (node.blend));

                if (drawFilteredLayer (g, node, context, numRows))
                    break;

                // Drawn as they are, the elements are evaluated where no raster is made of them: the ones kept of
                // them are no longer what their states tell
                filterSources[(size_t) node.filterIndex].drawAgain (numRevisions);
            }

            if (opacity >= 1.0f && ! hasBlend && ! hasMasks)
            {
                drawNodes (g, node.children, context, numRows);
                break;
            }

            if (hasBlend)
                g.setBlendMode (slot->state->get (node.blend));

            // The layer covers the area of the drawing, where it keeps its resolution, and its
            // children are drawn into it under the transforms of the groups around them
            const auto layerOrigin = AffineTransform::translation (-context.layerArea.getX(), -context.layerArea.getY());
            const auto childTransform = g.getTransform().followedBy (context.layerTransform.inverted()).followedBy (layerOrigin);
            const PaintContext layerContext { context.font, context.layerArea.withZeroPosition(), {} };
            bool wasDrawn = false;

            {
                const auto layerSavedState = g.saveState();
                g.setTransform (context.layerTransform);

                auto layer = g.beginTransparencyLayer (context.layerArea, opacity, hasMasks);
                if (layer.isValid())
                {
                    // The layer starts from the default paint, shapes without one inherit the caller's
                    auto& layerGraphics = layer.getGraphics();
                    layerGraphics.setFillColor (g.getFillColor());
                    layerGraphics.setStrokeColor (g.getStrokeColor());
                    layerGraphics.setStrokeWidth (g.getStrokeWidth());
                    layerGraphics.setStrokeJoin (g.getStrokeJoin());
                    layerGraphics.setStrokeCap (g.getStrokeCap());
                    layerGraphics.setStrokePosition (g.getStrokePosition());
                    layerGraphics.setTransform (childTransform);

                    drawNodes (layerGraphics, node.children, layerContext, numRows);

                    const auto defaultMaskMode = (slot != nullptr && node.maskMode.isValid())
                                                   ? slot->state->get (node.maskMode)
                                                   : LayerMaskMode::Alpha;

                    if (hasMaskPath)
                    {
                        if (auto* maskGraphics = layer.addMask (defaultMaskMode))
                        {
                            maskGraphics->setTransform (childTransform);
                            maskGraphics->setFillColor (Color (0xffffffff));
                            maskGraphics->fillPath (slot->state->get (node.maskPath));
                        }
                    }

                    for (const auto& maskNode : node.masks)
                    {
                        auto* maskSlot = prepare (*maskNode, context);
                        if (maskSlot != nullptr)
                        {
                            if (maskNode->visible.isValid() && ! maskSlot->state->get (maskNode->visible))
                                continue;
                        }

                        const auto mode = (maskSlot != nullptr && maskNode->maskMode.isValid())
                                            ? maskSlot->state->get (maskNode->maskMode)
                                            : defaultMaskMode;

                        if (auto* maskGraphics = layer.addMask (mode))
                        {
                            maskGraphics->setTransform (childTransform);
                            maskGraphics->setFillColor (Color (0xffffffff));
                            drawNodes (*maskGraphics, maskNode->children, layerContext, numRows);
                        }
                    }

                    layer.commit();
                    wasDrawn = true;
                }
            }

            if (! wasDrawn)
            {
                g.setOpacity (g.getOpacity() * opacity);
                drawNodes (g, node.children, context, numRows);
            }

            break;
        }

        case Node::Kind::shader:
            drawShader (g, node, *slot, context, numRows);
            break;

        case Node::Kind::part:
            drawPart (g, node, *slot, context, numRows);
            break;

        case Node::Kind::shape:
        case Node::Kind::image:
        case Node::Kind::svg:
        case Node::Kind::mask:
        case Node::Kind::clipShapes:
        case Node::Kind::pattern:
        case Node::Kind::marker:
        case Node::Kind::filter:
        case Node::Kind::filterPrimitive:
            break;
    }
}

/* Paints a part of the component with the paint its element sets, where the element tells or where the component puts it.
   The part is the one the component being painted declares, and the theme paints it as it does for the painter of the
   component. */
void DrawingStyle::drawPart (Graphics& g, const Node& node, Slot& slot, const PaintContext& context, int numRows)
{
    const auto* painted = getPaintedComponent();
    const auto* part = painted != nullptr ? painted->getTypeInfo().findPart (node.part) : nullptr;
    if (part == nullptr)
        return;

    auto& state = *slot.state;
    const auto opacity = node.opacity.isValid() ? jlimit (0.0f, 1.0f, state.get (node.opacity)) : 1.0f;

    if (opacity <= 0.0f)
        return;

    const auto savedState = g.saveState();

    applyClips (g, node, std::addressof (slot), context, numRows);

    if (node.transform.isValid())
        g.setTransform (state.get (node.transform).followedBy (g.getTransform()));

    if (opacity < 1.0f)
        g.setOpacity (g.getOpacity() * opacity);

    if (node.blend.isValid())
        g.setBlendMode (state.get (node.blend));

    if (node.tint.isValid())
        g.setTint (state.get (node.tint));

    if (node.fill.isValid())
        g.setFillColor (state.get (node.fill));

    if (node.stroke.isValid())
        g.setStrokeColor (state.get (node.stroke));

    if (node.strokeWidth.isValid())
        g.setStrokeWidth (state.get (node.strokeWidth));

    const auto area = node.placesPart && part->isPlaceable ? state.get (node.area) : part->getArea (*painted);

    ApplicationTheme::paintComponentPart (g, *painted, node.part, area);
}

/* The component being painted: the one given to paint, or the one the style was made for when a tile or a filtered
   layer is drawn on its own. */
const Component* DrawingStyle::getPaintedComponent() const
{
    return paintedComponent != nullptr ? paintedComponent : targetComponent.get();
}

/* Returns the uniforms a `use` gives the shader it runs: the values of the properties set where it is or by their default,
   read from the state of its program once it is evaluated, and zeros for the others. */
ShaderUniforms DrawingStyle::readUniforms (const Node& node, const Slot* slot) const
{
    const auto& use = *node.shader;
    const auto& shader = shaderStates[(size_t) use.index].shader;

    if (shader == nullptr)
        return {};

    auto uniforms = shader->createUniforms();

    for (size_t i = 0; slot != nullptr && i < use.properties.size(); ++i)
    {
        const auto& property = use.properties[i];

        if (use.outputs[i] < 0)
            continue;

        // An array is given where it is. The block has no member for one that fills a texture, which takes nothing
        if (property.type == ComponentProperty::Type::array)
            uniforms.set (property.name.toString(), getOutputNumbers (*slot->state, use.outputs[i]));
        else
            ShaderProperty::setUniform (uniforms, property, getOutputValue (*slot->state, use.outputs[i], property.type));
    }

    return uniforms;
}

/* Returns the revision of the series whose numbers are at an address: one the drawing declares as a property, or one its
   elements read from a component. Returns 0 for numbers that are no series, or whose revision is not tracked. */
uint32 DrawingStyle::findSeriesRevision (const void* numbers) const noexcept
{
    if (numbers == nullptr)
        return 0;

    for (const auto& series : propertySeries)
    {
        if (series.has_value() && series->data == numbers)
            return series->revision;
    }

    return scope.findSeriesRevision (numbers);
}

/* Returns the uniforms a filter gives a shader it runs, for the picture the bounds of the filter are under a transform:
   the pixels the layer takes where it is drawn, whatever the raster the filter runs on, whose size is another matter. */
ShaderUniforms DrawingStyle::readFilterUniforms (const Node& node,
                                                 const PaintContext& context,
                                                 const Rectangle<float>& region,
                                                 const AffineTransform& transform,
                                                 float contextScale)
{
    auto* slot = prepare (node, context);

    return prepareShader (node, slot, region, transform, contextScale, std::numeric_limits<int>::max()).uniforms;
}

/* Returns the picture a shader is painted as in an area: the pixels the area takes under a transform, for a Graphics of a
   scale, and the uniforms the shader is given for them. The slot is the one of the node, null when it sets nothing. */
DrawingStyle::ShaderPicture DrawingStyle::prepareShader (const Node& node,
                                                         const Slot* slot,
                                                         const Rectangle<float>& area,
                                                         const AffineTransform& transform,
                                                         float contextScale,
                                                         int maxSize) const
{
    const auto pixelsPerUnit = getPixelsPerUnit (transform, contextScale);

    ShaderPicture picture;
    picture.width = getNumPixels (area.getWidth(), pixelsPerUnit.getWidth(), maxSize);
    picture.height = getNumPixels (area.getHeight(), pixelsPerUnit.getHeight(), maxSize);
    picture.uniforms = readUniforms (node, slot);

    detail::setShaderStandardUniforms (picture.uniforms, node.shader->properties, picture.width, picture.height, getShaderScale (pixelsPerUnit), shaderTime);

    return picture;
}

/* Paints a shader in the bounds of its element: drawn into a texture of the size the bounds take in pixels, kept until
   what the shader is given changes, then drawn there under the transform, the opacity, the blend mode and the clips of
   the element. */
void DrawingStyle::drawShader (Graphics& g, const Node& node, Slot& slot, const PaintContext& context, int numRows)
{
    auto& state = *slot.state;
    auto& kept = shaderStates[(size_t) node.shader->index];

    const auto area = state.get (node.area);
    const auto opacity = node.opacity.isValid() ? jlimit (0.0f, 1.0f, state.get (node.opacity)) : 1.0f;

    // Without a GPU there is no texture of any size, and nothing is drawn
    const auto device = g.getGraphicsContext().getGpuDevice();
    const auto maxSize = device != nullptr ? static_cast<int> (device->getMaximumTextureSize (GpuTextureType::texture2D)) : 0;

    if (kept.shader == nullptr || area.isEmpty() || opacity <= 0.0f || maxSize <= 0)
        return;

    const auto savedState = g.saveState();

    applyClips (g, node, std::addressof (slot), context, numRows);

    if (node.transform.isValid())
        g.setTransform (state.get (node.transform).followedBy (g.getTransform()));

    if (opacity < 1.0f)
        g.setOpacity (g.getOpacity() * opacity);

    if (node.blend.isValid())
        g.setBlendMode (state.get (node.blend));

    auto picture = prepareShader (node, std::addressof (slot), area, g.getTransform(), g.getContextScale(), maxSize);

    // The series the shader samples are in textures of their own, each written again only when its series changed.
    // A texture no series fills is a picture, which a shader painted here is not given: it can't be drawn
    std::array<GpuTexture::Ptr, GpuImageShader::maxInputTextures> inputs;
    const auto& textureNames = kept.shader->getInputTextureNames();
    bool seriesChanged = false;

    kept.series.resize (static_cast<size_t> (textureNames.size()));

    for (int i = 0; i < textureNames.size(); ++i)
    {
        const auto property = detail::findShaderSeriesProperty (node.shader->properties, textureNames[i]);

        if (property < 0)
            continue;

        const auto output = node.shader->outputs[static_cast<size_t> (property)];
        const auto numbers = output >= 0 ? getOutputNumbers (state, output) : Span<const float>();

        inputs[static_cast<size_t> (i)] = detail::updateShaderSeriesTexture (kept.series[static_cast<size_t> (i)], device, numbers, findSeriesRevision (numbers.data()), seriesChanged);
    }

    // The picture drawn last is the one to draw while nothing it was made of changed
    const bool isKept = kept.target != nullptr
                     && kept.device == device
                     && kept.target->getWidth() == picture.width
                     && kept.target->getHeight() == picture.height
                     && kept.drawn == picture.uniforms
                     && ! seriesChanged;

    // What this device refused before is not asked of it again, nor told again
    const bool wasRefused = kept.error.isNotEmpty() && kept.device == device;

    const auto texture = isKept ? kept.target->asTexture()
                                : detail::runImageShader (g.getGraphicsContext(),
                                                          kept.device,
                                                          kept.target,
                                                          kept.error,
                                                          *kept.shader,
                                                          picture.uniforms,
                                                          picture.width,
                                                          picture.height,
                                                          Span<const GpuTexture::Ptr> (inputs.data(), static_cast<size_t> (textureNames.size())));

    if (! wasRefused && kept.error.isNotEmpty())
        detail::requestShaderFailureReport (targetComponent.get());

    if (texture == nullptr)
    {
        kept.target = nullptr;
        return;
    }

    kept.drawn = std::move (picture.uniforms);
    paintedShaderTime = paintedShaderTime || node.shader->isGivenTime;

    g.drawTexture (texture, area);
}

/* Draws a layer through its filter: its elements in a raster covering the bounds of the filter, kept while they
   stay the same, then what the filter makes of it. Returns false when it can't, for the layer to be drawn as it is. */
bool DrawingStyle::drawFilteredLayer (Graphics& g, const Node& node, const PaintContext& context, int numRows)
{
    const auto& filterNode = *node.filter;

    auto* filterSlot = prepare (filterNode, context);
    if (filterSlot == nullptr)
        return false;

    const auto region = filterSlot->state->get (filterNode.area);
    if (region.isEmpty())
        return false;

    auto& rasters = filterSources[(size_t) node.filterIndex];

    // The primitives are written again over those of the last paint, which a raster is only given when they differ
    auto& filter = rasters.graph;
    filter.linearColors = filterNode.linearColors;
    filter.primitives.clear();

    for (const auto& child : filterNode.children)
    {
        const auto& outputs = *child->filterPrimitive;
        auto primitive = outputs.base;

        if (child->shader != nullptr)
        {
            primitive.shader = shaderStates[(size_t) child->shader->index].shader;
            primitive.uniforms = readFilterUniforms (*child, context, region, g.getTransform(), g.getContextScale());
        }
        else if (auto* slot = prepare (*child, context))
        {
            auto& state = *slot->state;

            const auto read = [&state] (const ExpressionOutput<float>& output, float& value)
            {
                if (output.isValid())
                    value = state.get (output);
            };

            if (outputs.deviation.isValid())
                primitive.deviation = Point<float> (state.get (outputs.deviation), state.get (outputs.deviation));

            if (outputs.radius.isValid())
                primitive.radius = Point<float> (state.get (outputs.radius), state.get (outputs.radius));

            if (outputs.offset.isValid())
                primitive.offset = state.get (outputs.offset);

            if (outputs.color.isValid())
                primitive.color = state.get (outputs.color);

            if (outputs.mode.isValid())
                primitive.blendMode = state.get (outputs.mode);

            if (outputs.saturate.isValid())
                primitive.matrix = FilterGraph::saturationMatrix (state.get (outputs.saturate));

            if (outputs.hueRotate.isValid())
                primitive.matrix = FilterGraph::hueRotationMatrix (state.get (outputs.hueRotate));

            if (outputs.position.isValid())
            {
                // A light is placed like the elements of the layer, the filter from the corner of its bounds
                const auto position = state.get (outputs.position) - region.getTopLeft();
                primitive.lightPosition[0] = position.getX();
                primitive.lightPosition[1] = position.getY();
            }

            read (outputs.scale, primitive.scale);
            read (outputs.constant, primitive.lightingConstant);
            read (outputs.exponent, primitive.specularExponent);
            read (outputs.azimuth, primitive.lightAzimuth);
            read (outputs.elevation, primitive.lightElevation);
            read (outputs.height, primitive.lightPosition[2]);

            for (size_t i = 0; i < outputs.coefficients.size(); ++i)
                read (outputs.coefficients[i], primitive.coefficients[i]);
        }

        filter.primitives.push_back (std::move (primitive));
    }

    askFilteredLayer (node, context);

    // A raster is kept for what the elements were drawn with beside that: the region, the paint and the font they
    // start from, the turns the repeats they hold are left and what is around the layer. One whose filter alone is
    // another only has its filter run again
    const FilterSource::Paint inherited { g.getFillColor(), g.getStrokeColor(), g.getStrokeType(), g.getFeather() };
    const auto turnsAround = node.around->holdsLoops ? numLoopTurns : 1;

    const auto [source, fit] = rasters.take (paintSerial, [&] (const FilterSource& candidate)
    {
        const bool isKept = region == candidate.region
                         && inherited == candidate.paint
                         && turnsAround == candidate.numLoopTurns
                         && context.font == candidate.font
                         && isDrawnWith (node, candidate.around, context);

        if (! isKept)
            return KeptFit::none;

        return candidate.getFilter() == filter ? KeptFit::all : KeptFit::content;
    }, [&]
    {
        auto created = std::make_unique<FilterSource> (*this, node);

        // A layer that is drawn once and filtered once only keeps what the filter made of it. One whose
        // elements or whose filter may change keeps what it draws too, for the filter to run on it again
        const bool isFilterConstant = std::all_of (filterNode.children.begin(), filterNode.children.end(), [] (const auto& primitive)
        {
            return primitive->isConstant && primitive->shader == nullptr;
        });

        created->setKeepsContent (! (node.isStatic && isFilterConstant));
        return created;
    });

    if (fit == KeptFit::none)
    {
        source->markDirty();
        source->region = region;
        source->paint = inherited;
        source->numLoopTurns = turnsAround;
        source->font = context.font;
        keepSurroundings (node, source->around, context);
    }

    if (fit != KeptFit::all)
        source->setFilter (filter);

    // The source only draws while the layer is
    const ScopedValueSetter<const Graphics*> parentScope (source->parent, std::addressof (g));
    const ScopedValueSetter<int> rowsScope (source->numRows, numRows);

    const bool drawn = g.drawSource (*source, region);

    // What prevented the filter from running a shader it has is kept where the shader is used: a primitive for each child
    const auto& filterState = source->getFilterState();
    int primitive = 0;

    for (const auto& child : filterNode.children)
    {
        const bool hasFailed = primitive++ == filterState.getFailedPrimitive();

        if (child->shader == nullptr)
            continue;

        // A shader that is not loaded was told when it was not: only what a shader could not be drawn for is kept
        auto& kept = shaderStates[(size_t) child->shader->index];
        const auto error = hasFailed && kept.shader != nullptr ? filterState.getShaderError() : String();

        if (error == kept.error)
            continue;

        kept.error = error;

        if (error.isNotEmpty())
            detail::requestShaderFailureReport (targetComponent.get());
    }

    return drawn;
}

void DrawingStyle::drawFilteredContent (Graphics& g, FilterSource& source)
{
    // A layer asked for outside of its paint is not drawn, and is not kept as if it were
    if (paintFont == nullptr || source.parent == nullptr)
    {
        source.markDirty();
        return;
    }

    const auto savedState = g.saveState();

    // The elements are drawn where they are, with the paint set around the layer
    g.copyPaint (*source.parent);
    g.setTransform (AffineTransform::translation (-source.region.getX(), -source.region.getY()).followedBy (g.getTransform()));

    const PaintContext context { *paintFont, source.region, g.getTransform() };

    ++numRastersDrawn;
    drawNodes (g, source.node.children, context, source.numRows);
}

} // namespace yup

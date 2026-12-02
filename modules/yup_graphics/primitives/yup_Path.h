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
/** Represents a 2D geometric path.

    The Path class encapsulates a series of geometric operations and shapes that can be described
    using lines, curves, and basic geometric shapes. It provides methods to construct and manipulate
    these paths with operations such as moving to a point, drawing lines, curves, rectangles,
    rounded rectangles, ellipses, and arcs. It supports both simple constructs such as lines and
    complex cubic Bezier curves.

    This class uses an internal storage mechanism to keep track of each segment in the path,
    allowing for efficient modifications and rendering. The Path can be used for drawing operations,
    hit testing, and bounding box calculations.
*/
class YUP_API Path
{
public:
    //==============================================================================
    /** Represents the type of operation in a path segment. */
    enum class Verb
    {
        MoveTo,  /**< Move to a point without drawing. */
        LineTo,  /**< Draw a line to a point. */
        QuadTo,  /**< Draw a quadratic Bezier curve. */
        CubicTo, /**< Draw a cubic Bezier curve. */
        Close    /**< Close the current sub-path. */
    };

    /** Boolean operations for closed filled paths.

        These operations are intended for closed filled paths, clip paths, and Lottie-style
        mask composition. Curves are flattened before clipping because the underlying
        clipping engine operates on polygon contours.
    */
    enum class BooleanOperation
    {
        Union,     /**< Fills the area covered by either path. */
        Intersect, /**< Fills the area shared by both paths. */
        Subtract,  /**< Fills this path with the other path removed. */
        Xor        /**< Fills areas covered by exactly one of the paths. */
    };

    //==============================================================================
    /** Represents a segment in a path with its verb and associated points. */
    struct Segment
    {
        Verb verb;                  /**< The type of path operation. */
        Point<float> point;         /**< The main point (end point for most operations). */
        Point<float> controlPoint1; /**< First control point for curves. */
        Point<float> controlPoint2; /**< Second control point for cubic curves. */

        /** Creates a MoveTo or LineTo segment. */
        Segment (Verb v, Point<float> p)
            : verb (v)
            , point (p)
            , controlPoint1 (0.0f, 0.0f)
            , controlPoint2 (0.0f, 0.0f)
        {
        }

        /** Creates a QuadTo segment. */
        Segment (Verb v, Point<float> p, Point<float> c1)
            : verb (v)
            , point (p)
            , controlPoint1 (c1)
            , controlPoint2 (0.0f, 0.0f)
        {
        }

        /** Creates a CubicTo segment. */
        Segment (Verb v, Point<float> p, Point<float> c1, Point<float> c2)
            : verb (v)
            , point (p)
            , controlPoint1 (c1)
            , controlPoint2 (c2)
        {
        }

        /** Creates a Close segment. */
        static Segment close()
        {
            return Segment (Verb::Close, Point<float> (0.0f, 0.0f));
        }
    };

    //==============================================================================
    /** Constructs an empty path. */
    Path();

    /** Initializes a path and moves to the specified coordinates.

        This constructor creates a path and immediately moves the current point to
        the coordinates (x, y), starting a new sub-path.

        @param x The x-coordinate to move to.
        @param y The y-coordinate to move to.
    */
    Path (float x, float y);

    /** Initializes a path and moves to the specified point.

        This constructor creates a path and immediately moves the current point to
        the given point, starting a new sub-path.

        @param p The point to move to.
    */
    Path (const Point<float>& p);

    //==============================================================================
    /** Copy and move constructors and assignment operators.

        Copying is cheap: a copy shares the outline of the path it was copied from, until one of
        the two changes its own. The same holds for a path that was drawn, it can be changed or
        cleared right away, as the draw keeps the outline the path had.
    */
    Path (const Path& other) noexcept;
    Path (Path&& other) noexcept = default;
    Path& operator= (const Path& other) noexcept;
    Path& operator= (Path&& other) noexcept = default;

    //==============================================================================
    /** Reserves memory for a specified number of segments.

        This method allocates memory in advance for a number of segments, potentially improving
        performance by reducing the number of memory allocations required as segments are added.

        @param numSegments The number of segments for which to reserve space.
    */
    void reserveSpace (int numSegments);

    /** Returns the number of segments in the path.

        This method counts the total number of segments that have been added to the path,
        including all types of moves and draws.

        @return The number of segments in the path.
    */
    int size() const;

    bool isEmpty() const { return size() == 0; }

    //==============================================================================
    /** Clears all the segments from the path.

        This method removes all segments from the path, effectively resetting it to an empty state.
    */
    void clear();

    //==============================================================================
    /** Moves the current point to specified coordinates, starting a new sub-path.

        This command does not produce any visible output but updates the current point to
        the specified coordinates. It starts a new sub-path that subsequent commands are considered
        part of.

        @param x The x-coordinate to move to.
        @param y The y-coordinate to move to.
    */
    Path& moveTo (float x, float y);

    /** Moves the current point to a specified point, starting a new sub-path.

        This command does not produce any visible output but updates the current point to
        the specified point. It starts a new sub-path that subsequent commands are considered
        part of.

        @param p The point to move to.
    */
    Path& moveTo (const Point<float>& p);

    //==============================================================================
    /** Draws a line from the current point to specified coordinates.

        This method draws a straight line from the current point to the coordinates (x, y),
        then updates the current point to these coordinates.

        @param x The x-coordinate of the endpoint.
        @param y The y-coordinate of the endpoint.
    */
    Path& lineTo (float x, float y);

    /** Draws a line from the current point to a specified point.

        This method draws a straight line from the current point to the specified point,
        then updates the current point to this new location.

        @param p The point to draw the line to.
    */
    Path& lineTo (const Point<float>& p);

    //==============================================================================
    /** Draws a quadratic Bezier curve to specified coordinates with one control point.

        This method draws a quadratic Bezier curve from the current point to the point (x, y),
        using (x1, y1) as the control point. The current point is then set to (x, y).

        @param x The x-coordinate of the endpoint.
        @param y The y-coordinate of the endpoint.
        @param x1 The x-coordinate of the control point.
        @param y1 The y-coordinate of the control point.
    */
    Path& quadTo (float x, float y, float x1, float y1);

    /** Draws a quadratic Bezier curve to specified coordinates with one control point.

        This method draws a quadratic Bezier curve from the current point to the point p,
        using (x1, y1) as the control point. The current point is then set to p.

        @param p The endpoint.
        @param x1 The x-coordinate of the control point.
        @param y1 The y-coordinate of the control point.
    */
    Path& quadTo (const Point<float>& p, float x1, float y1);

    //==============================================================================
    /** Draws a cubic Bezier curve with two control points and an endpoint.

        This method draws a cubic Bezier curve from the current point using (x, y) as the first
        control point, (x1, y1) as the second control point, and (x2, y2) as the endpoint. The
        current point is then updated to (x2, y2).

        @param x The x-coordinate of the first control point.
        @param y The y-coordinate of the first control point.
        @param x1 The x-coordinate of the second control point.
        @param y1 The y-coordinate of the second control point.
        @param x2 The x-coordinate of the endpoint.
        @param y2 The y-coordinate of the endpoint.
    */
    Path& cubicTo (float x, float y, float x1, float y1, float x2, float y2);

    /** Draws a cubic Bezier curve with two control points and an endpoint.

        This method draws a cubic Bezier curve from the current point using p as the first control
        point, (x1, y1) as the second control point, and (x2, y2) as the endpoint. The current point
        is then updated to (x2, y2).

        @param p The first control point.
        @param x1 The x-coordinate of the second control point.
        @param y1 The y-coordinate of the second control point.
        @param x2 The x-coordinate of the endpoint.
        @param y2 The y-coordinate of the endpoint.
    */
    Path& cubicTo (const Point<float>& p, float x1, float y1, float x2, float y2);

    //==============================================================================
    /** Closes the current sub-path by drawing a line to the start point of the sub-path.

        This method completes the current sub-path by drawing a line back to the starting point
        of the sub-path, effectively closing any open figures and making them ready for fill
        operations. This does not affect the current point.
    */
    Path& close();

    //==============================================================================
    /** Adds a straight line segment to the path between two points.

        This method appends a line from point p1 to point p2 to the path. This operation updates
        the current point to p2.

        @param p1 The starting point of the line.
        @param p2 The ending point of the line.
    */
    Path& addLine (const Point<float>& p1, const Point<float>& p2);

    /** Adds a line segment described by a Line object to the path.

        This method appends the line specified by the Line object to the path, updating
        the current point to the end of the line.

        @param line The line to add to the path.
    */
    Path& addLine (const Line<float>& line);

    //==============================================================================
    /** Adds a rectangle to the path.

        This method appends a rectangle with the specified position and size to the path. The rectangle
        is added as a closed sub-path, starting and ending at the top-left corner.

        @param x The x-coordinate of the top-left corner of the rectangle.
        @param y The y-coordinate of the top-left corner of the rectangle.
        @param width The width of the rectangle.
        @param height The height of the rectangle.
    */
    Path& addRectangle (float x, float y, float width, float height);

    /** Adds a rectangle described by a Rectangle object to the path.

        This method appends the rectangle specified by the Rectangle object to the path,
        adding it as a closed sub-path, starting and ending at the top-left corner of the rectangle.

        @param rect The rectangle to add to the path.
    */
    Path& addRectangle (const Rectangle<float>& rect);

    //==============================================================================
    /** Adds a rounded rectangle to the path.

        This method appends a rounded rectangle with specified position, size, and corner radii
        to the path. Each corner can have a different radius, allowing for complex shapes.
        The rounded rectangle is added as a closed sub-path.

        @param x The x-coordinate of the top-left corner.
        @param y The y-coordinate of the top-left corner.
        @param width The width of the rectangle.
        @param height The height of the rectangle.
        @param radiusTopLeft The radius of the top-left corner.
        @param radiusTopRight The radius of the top-right corner.
        @param radiusBottomLeft The radius of the bottom-left corner.
        @param radiusBottomRight The radius of the bottom-right corner.
    */
    Path& addRoundedRectangle (float x, float y, float width, float height, float radiusTopLeft, float radiusTopRight, float radiusBottomLeft, float radiusBottomRight);

    /** Adds a rounded rectangle to the path.

        This method appends a rounded rectangle with specified position, size, and corner radius
        to the path. Each corner has the same radius, allowing for simple rounded corners.
        The rounded rectangle is added as a closed sub-path.

        @param x The x-coordinate of the top-left corner.
        @param y The y-coordinate of the top-left corner.
        @param width The width of the rectangle.
    */
    Path& addRoundedRectangle (float x, float y, float width, float height, float radius);

    /** Adds a rounded rectangle described by a Rectangle object with specific corner radii to the path.

        This method appends a rounded rectangle specified by the Rectangle object and corner radii
        to the path. Each corner of the rectangle can have a different radius, which provides flexibility
        in the appearance of the corners. The rounded rectangle is added as a closed sub-path.

        @param rect The rectangle to which rounded corners are to be added.
        @param radiusTopLeft The radius of the top-left corner.
        @param radiusTopRight The radius of the top-right corner.
        @param radiusBottomLeft The radius of the bottom-left corner.
        @param radiusBottomRight The radius of the bottom-right corner.
    */
    Path& addRoundedRectangle (const Rectangle<float>& rect, float radiusTopLeft, float radiusTopRight, float radiusBottomLeft, float radiusBottomRight);

    /** Adds a rounded rectangle to the path.

        This method appends a rounded rectangle with specified position, size, and corner radius
        to the path. Each corner has the same radius, allowing for simple rounded corners.
        The rounded rectangle is added as a closed sub-path.

        @param rect The rectangle to which rounded corners are to be added.
    */
    Path& addRoundedRectangle (const Rectangle<float>& rect, float radius);

    /** Adds a rectangle with elliptical corners to the path.

        Every corner is a quarter of an ellipse with the given horizontal and vertical radii, which
        are limited to half the width and half the height of the rectangle. The rounded rectangle
        is added as a closed sub-path.

        @param rect The rectangle to which rounded corners are to be added.
        @param cornerSize The horizontal and vertical radii of the corners.
    */
    Path& addRoundedRectangle (const Rectangle<float>& rect, const Size<float>& cornerSize);

    //==============================================================================
    /** Adds an ellipse to the path.

        This method appends an ellipse with the specified position and size to the path.
        The ellipse is defined within a bounding rectangle, starting and ending at the
        rightmost point of the ellipse.

        @param x The x-coordinate of the top-left corner of the bounding rectangle.
        @param y The y-coordinate of the top-left corner of the bounding rectangle.
        @param width The width of the bounding rectangle.
        @param height The height of the bounding rectangle.
    */
    Path& addEllipse (float x, float y, float width, float height);

    /** Adds an ellipse described by a Rectangle object to the path.

        This method appends an ellipse defined within the bounding rectangle specified
        by the Rectangle object to the path. The ellipse starts and ends at the rightmost
        point of the ellipse, forming a complete and closed sub-path.

        @param rect The rectangle that bounds the ellipse.
    */
    Path& addEllipse (const Rectangle<float>& rect);

    //==============================================================================
    /** Adds a centered ellipse to the path.

        This method appends an ellipse centered at (centerX, centerY) with specified radii.
        The ellipse starts and ends at the rightmost point of the ellipse, forming a complete
        and closed sub-path.

        @param centerX The x-coordinate of the center of the ellipse.
        @param centerY The y-coordinate of the center of the ellipse.
        @param radiusX The horizontal radius of the ellipse.
    */
    Path& addCenteredEllipse (float centerX, float centerY, float radiusX, float radiusY);

    /** Adds a centered ellipse to the path.

        This method appends an ellipse centered at the specified point with given radii.
        The ellipse starts and ends at the rightmost point of the ellipse, forming a complete
        and closed sub-path.

        @param center The center point of the ellipse.
        @param radiusX The horizontal radius of the ellipse.
    */
    Path& addCenteredEllipse (const Point<float>& center, float radiusX, float radiusY);

    /** Adds a centered ellipse to the path.

        This method appends an ellipse centered at the specified point with given diameter.
        The ellipse starts and ends at the rightmost point of the ellipse, forming a complete
        and closed sub-path.

        @param center The center point of the ellipse.
        @param diameter The diameter of the ellipse.
    */
    Path& addCenteredEllipse (const Point<float>& center, const Size<float>& diameter);

    //==============================================================================
    /** Adds an arc to the path.

        This method appends an arc defined within a bounding rectangle, between two radial angles.
        The arc can optionally start as a new sub-path or continue from the current point.

        @param x The x-coordinate of the top-left corner of the bounding rectangle.
        @param y The y-coordinate of the top-left corner of the bounding rectangle.
        @param width The width of the bounding rectangle.
        @param height The height of the bounding rectangle.
        @param fromRadians The starting angle of the arc, in radians.
        @param toRadians The ending angle of the arc, in radians.
        @param startAsNewSubPath Whether to start this as a new sub-path or continue from the current point.
    */
    Path& addArc (float x, float y, float width, float height, float fromRadians, float toRadians, bool startAsNewSubPath);

    /** Adds an arc described by a Rectangle object to the path.

        This method appends an arc that is defined within the bounding rectangle specified by
        the Rectangle object, between two radial angles. The arc can either start as a new sub-path
        or connect to the current point depending on the specified boolean.

        @param rect The rectangle that bounds the arc.
        @param fromRadians The starting angle of the arc, in radians.
        @param toRadians The ending angle of the arc, in radians.
        @param startAsNewSubPath Whether to start this as a new sub-path or continue from the current point.
    */
    Path& addArc (const Rectangle<float>& rect, float fromRadians, float toRadians, bool startAsNewSubPath);

    //==============================================================================
    /** Adds a centered arc to the path.

        This method appends an arc centered at (centerX, centerY) with specified radii and rotation,
        between two radial angles. The arc can start as a new sub-path or continue from the current point.

        @param centerX The x-coordinate of the center of the arc.
        @param centerY The y-coordinate of the center of the arc.
        @param radiusX The horizontal radius of the arc.
        @param radiusY The vertical radius of the arc.
        @param rotationOfEllipse The rotation angle of the ellipse, in radians.
        @param fromRadians The starting angle of the arc, in radians.
        @param toRadians The ending angle of the arc, in radians.
        @param startAsNewSubPath Whether to start this as a new sub-path or continue from the current point.
    */
    Path& addCenteredArc (float centerX, float centerY, float radiusX, float radiusY, float rotationOfEllipse, float fromRadians, float toRadians, bool startAsNewSubPath);

    /** Adds a centered arc described by a Point object to the path.

        This method appends an arc centered at the specified point with given radii and rotation,
        between two radial angles. The arc can either start as a new sub-path or connect to the current point
        depending on the specified boolean.

        @param center The center point of the arc.
        @param radiusX The horizontal radius of the arc.
        @param radiusY The vertical radius of the arc.
        @param rotationOfEllipse The rotation angle of the ellipse, in radians.
        @param fromRadians The starting angle of the arc, in radians.
        @param toRadians The ending angle of the arc, in radians.
        @param startAsNewSubPath Whether to start this as a new sub-path or continue from the current point.
    */
    Path& addCenteredArc (const Point<float>& center, float radiusX, float radiusY, float rotationOfEllipse, float fromRadians, float toRadians, bool startAsNewSubPath);

    /** Adds a centered arc described by a Point and Size object to the path.

        This method appends an arc centered at the specified point with given diameter and rotation,
        between two radial angles. The arc can either start as a new sub-path or connect to the current point
        depending on the specified boolean.

        @param center The center point of the arc.
        @param diameter The diameter of the arc.
        @param rotationOfEllipse The rotation angle of the ellipse, in radians.
    */
    Path& addCenteredArc (const Point<float>& center, const Size<float>& diameter, float rotationOfEllipse, float fromRadians, float toRadians, bool startAsNewSubPath);

    //==============================================================================
    /** Adds a triangle to the path.

        This method appends a triangle with the specified vertices to the path.

        @param x1 The x-coordinate of the first vertex.
        @param y1 The y-coordinate of the first vertex.
        @param x2 The x-coordinate of the second vertex.
        @param y2 The y-coordinate of the second vertex.
        @param x3 The x-coordinate of the third vertex.
        @param y3 The y-coordinate of the third vertex.
    */
    void addTriangle (float x1, float y1, float x2, float y2, float x3, float y3);

    /** Adds a triangle to the path.

        This method appends a triangle with the specified vertices to the path.

        @param p1 The first vertex of the triangle.
        @param p2 The second vertex of the triangle.
        @param p3 The third vertex of the triangle.
    */
    void addTriangle (const Point<float>& p1, const Point<float>& p2, const Point<float>& p3);

    //==============================================================================
    /** Adds a quadrilateral to the path.

        This method appends a quadrilateral with the specified vertices to the path.
        The vertices should be provided in order (clockwise or counter-clockwise).

        @param x1 The x-coordinate of the first vertex.
        @param y1 The y-coordinate of the first vertex.
        @param x2 The x-coordinate of the second vertex.
        @param y2 The y-coordinate of the second vertex.
        @param x3 The x-coordinate of the third vertex.
        @param y3 The y-coordinate of the third vertex.
        @param x4 The x-coordinate of the fourth vertex.
        @param y4 The y-coordinate of the fourth vertex.
    */
    void addQuadrilateral (float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4);

    /** Adds a quadrilateral to the path.

        This method appends a quadrilateral with the specified vertices to the path.
        The vertices should be provided in order (clockwise or counter-clockwise).

        @param p1 The first vertex of the quadrilateral.
        @param p2 The second vertex of the quadrilateral.
        @param p3 The third vertex of the quadrilateral.
        @param p4 The fourth vertex of the quadrilateral.
    */
    void addQuadrilateral (const Point<float>& p1, const Point<float>& p2, const Point<float>& p3, const Point<float>& p4);

    //==============================================================================
    /** Adds a regular polygon to the path.

        This method appends a regular polygon with the specified number of sides, centered at the given point
        with the specified radius. The polygon starts at the given angle.

        @param centre The center point of the polygon.
        @param numberOfSides The number of sides for the polygon (minimum 3).
        @param radius The radius from the center to each vertex.
        @param startAngle The starting angle in radians (0.0f starts at the right).
    */
    Path& addPolygon (const Point<float>& centre, int numberOfSides, float radius, float startAngle = 0.0f);

    //==============================================================================
    /** Adds a star shape to the path.

        This method appends a star shape with the specified number of points, centered at the given point
        with inner and outer radii. The star starts at the given angle.

        @param centre The center point of the star.
        @param numberOfPoints The number of points for the star (minimum 3).
        @param innerRadius The radius from the center to the inner vertices.
        @param outerRadius The radius from the center to the outer vertices.
        @param startAngle The starting angle in radians (0.0f starts at the right).
    */
    Path& addStar (const Point<float>& centre, int numberOfPoints, float innerRadius, float outerRadius, float startAngle = 0.0f);

    //==============================================================================
    /** Adds a speech bubble shape to the path.

        This method creates a rounded rectangle with an arrow pointing to the specified tip position,
        suitable for speech bubbles or callout shapes.

        @param bodyArea The main rectangular area of the bubble.
        @param maximumArea The maximum area the bubble (including arrow) can occupy.
        @param arrowTipPosition The point where the arrow should point to.
        @param cornerSize The radius of the rounded corners.
        @param arrowBaseWidth The width of the arrow at its base.
    */
    Path& addBubble (const Rectangle<float>& bodyArea, const Rectangle<float>& maximumArea, const Point<float>& arrowTipPosition, float cornerSize, float arrowBaseWidth);

    //==============================================================================
    /** Converts the path to the outline of its stroke.

        Filling the returned path gives the appearance of stroking this path, and makes it
        possible to apply fill-only effects (such as a feather) to a stroke.

        Curves are flattened to line segments. Closed contours are outlined on both sides,
        giving a ring with a hole; open contours end with the given cap. Overlapping parts
        of the stroke are merged, so the result is made of simple (non self-intersecting)
        contours using the non-zero winding rule, with outer contours wound clockwise.

        @param strokeWidth The width of the stroke. A width of zero or less returns an empty path.
        @param join        How segments meet. Miter joins use a miter limit of 4, beyond which
                           the corner is squared off.
        @param cap         How the ends of open contours are drawn.

        @return A new Path representing the outline of the stroke.
    */
    Path createStrokePolygon (float strokeWidth,
                              StrokeJoin join = StrokeJoin::Round,
                              StrokeCap cap = StrokeCap::Butt) const;

    /** Converts the path to the outline of the area it fills.

        The area covered by this path under its own fill rule (non-zero or even-odd) is
        returned as simple, non-overlapping contours: self-intersecting contours are split
        at their crossings and overlapping contours are merged. Outer contours are wound
        clockwise and holes counter-clockwise, using the non-zero winding rule, so the
        result fills the same area whatever fill rule is applied to it.

        Curves are flattened to line segments and open contours are implicitly closed, as
        when filling.

        Calling this on a path it returned, as long as that path hasn't been modified since,
        returns it as is without recomputing it. A cached result can therefore be filled with
        a feather, which needs this outline, at no extra cost.

        @return A Path representing the outline of the filled area.
    */
    [[nodiscard]] Path createFillPolygon() const;

    //==============================================================================
    /** Creates a new path with rounded corners applied to this path.

        This method generates a new path where sharp corners are replaced with
        rounded corners of the specified radius.

        @param cornerRadius The radius of the rounded corners.

        @return A new Path with rounded corners applied.
    */
    Path withRoundedCorners (float cornerRadius) const;

    /** Creates a dashed path from the contours of this path.

        Odd-length dash patterns are repeated once to alternate dashes and gaps. Curves are
        flattened along the path so dashes follow curved segments smoothly, and dash phase
        resets at the start of each sub-path.

        @param dashLengths Alternating dash and gap lengths. Empty or non-positive patterns return a copy of this path.
        @param dashOffset  Phase offset into the dash pattern before the first segment begins.

        @return A new Path made of open sub-paths for each visible dash segment.
    */
    [[nodiscard]] Path createDashed (Span<const float> dashLengths, float dashOffset = 0.0f) const;

    //==============================================================================

    /** Starts a new sub-path at the specified point.

        This method starts a new sub-path at the given point, which becomes the current point.
        Sub-paths are used to create multiple disconnected shapes within a single path.

        @param x The x-coordinate of the starting point.
        @param y The y-coordinate of the starting point.
    */
    void startNewSubPath (float x, float y);

    /** Starts a new sub-path at the specified point.

        This method starts a new sub-path at the given point, which becomes the current point.
        Sub-paths are used to create multiple disconnected shapes within a single path.

        @param p The starting point of the sub-path.
    */
    void startNewSubPath (const Point<float>& p);

    /** Closes the current sub-path.

        This method closes the current sub-path by adding a line segment from the current point
        to the starting point of the sub-path. The current point is updated to the starting point.
    */
    void closeSubPath();

    //==============================================================================
    /** Checks if the current sub-path is closed.

        This method checks if the current sub-path is closed by comparing the current point
        to the starting point of the sub-path.

        @param tolerance The tolerance for the comparison.
    */
    bool isClosed (float tolerance = 0.001f) const;

    /** Checks if the current sub-path is explicitly closed.

        This method checks if the current sub-path is explicitly closed by checking if the
        last segment is a Close segment.
    */
    bool isExplicitlyClosed() const;

    //==============================================================================
    /** Sets whether the path should use the non-zero winding fill rule.

        This method sets the fill rule for the path. When set to true, the path uses the
        non-zero winding rule for determining which areas are inside the path ("nonzero").
        When set to false, the path uses the even-odd rule ("evenodd").

        The non-zero winding rule is the default.

        @param shouldUseNonZeroWinding True for non-zero winding rule, false for even-odd rule.
    */
    void setUsingNonZeroWinding (bool shouldUseNonZeroWinding);

    /** Returns whether the path is using the non-zero winding fill rule.

        @return True if using non-zero winding rule, false if using even-odd rule.
    */
    bool isUsingNonZeroWinding() const;

    //==============================================================================
    /** Combines this path with another path using a boolean-style operation.

        The returned path contains closed line contours produced by clipping flattened
        versions of the input paths.

        @param other      The path to combine with this path.
        @param operation  The boolean-style operation to apply.

        @return A new composed path.
    */
    [[nodiscard]] Path combinedWith (const Path& other, BooleanOperation operation) const;

    /** Replaces this path with the result of combining it with another path.

        @param other      The path to combine with this path.
        @param operation  The boolean-style operation to apply.

        @return A reference to this path.
    */
    Path& combineWith (const Path& other, BooleanOperation operation);

    //==============================================================================
    /** Appends another path to this one.

        This method appends all segments of another path to this path. It effectively concatenates
        the other path onto this one, continuing from the current point of this path.

        @param other The path to append to this path.
    */
    Path& appendPath (const Path& other);

    /** Appends another path to this one applying a transformation.

        This method appends all segments of another path to this path applying an affine transformation to its point
        before being added.

        @param other The path with transformation to append to this path.
    */
    Path& appendPath (const Path& other, const AffineTransform& transform);

    //==============================================================================
    /** Swaps the contents of this path with another path.

        This method efficiently swaps the internal data of this path with another path.

        @param other The path to swap with.
    */
    void swapWithPath (Path& other) noexcept;

    //==============================================================================
    /** Creates a copy of this path.
    
        @return A new Path object that is a copy of this path.
    */
    Path createCopy() const;

    //==============================================================================
    /** Transforms the path by applying an affine transformation.

        This method applies an affine transformation to the path, modifying its shape and position.
        The transformation is specified by an AffineTransform object.

        @param t The affine transformation to apply.

        @return A reference to this path after the transformation.
    */
    Path& transform (const AffineTransform& t);

    /** Returns a new path with the specified transformation applied.

        This method creates a new path with the same shape as this path, but with the specified
        transformation applied. The transformation is specified by an AffineTransform object.

        @param t The affine transformation to apply.

        @return A new Path with the transformation applied.
    */
    Path transformed (const AffineTransform& t) const;

    //==============================================================================
    /** Returns true if this path runs clockwise.

        A path runs clockwise when the area its contours go around clockwise, with the y axis pointing down,
        outweighs the area they go around the other way. The holes of a shape therefore do not turn it around.
        The area is estimated from flattened curves, and a path enclosing no area counts as clockwise.

        Under the non-zero winding rule, contours running opposite ways cancel each other where they overlap.
        Use this with reversed() to make paths run the same way before appending them into one.

        @return True if the path runs clockwise as a whole.
    */
    [[nodiscard]] bool isClockwise() const;

    /** Returns a copy of this path running the other way.

        Each contour goes through the same points in the opposite order, and the contours come in the opposite
        order. Curves stay curves, closed contours stay closed and the fill rule is kept.

        @return A new Path running the other way.
    */
    [[nodiscard]] Path reversed() const;

    //==============================================================================
    /** Scales the path to fit within the specified bounds.

        This method transforms the path so that it fits within the given rectangular area.
        If preserveProportions is true, the aspect ratio is maintained.

        @param x The x-coordinate of the target area.
        @param y The y-coordinate of the target area.
        @param width The width of the target area.
        @param height The height of the target area.
        @param preserveProportions Whether to maintain the original aspect ratio.
    */
    void scaleToFit (float x, float y, float width, float height, bool preserveProportions) noexcept;

    //==============================================================================
    /** Returns the bounding box of this path.

        @return The bounding rectangle that contains all points in this path.
    */
    Rectangle<float> getBounds() const;

    /** Returns the bounding box of this path after applying a transformation.

        @param transform The transformation to apply before calculating the bounds.
        @return The bounding rectangle that contains all transformed points in this path.
    */
    Rectangle<float> getBoundsTransformed (const AffineTransform& transform) const;

    //==============================================================================
    /** Gets a point at a specific position along the path.

        This method returns a point located at the specified normalized distance along the path.
        The distance parameter should be between 0.0 (start of path) and 1.0 (end of path).

        @param distance The normalized distance along the path (0.0 to 1.0).
        @return The point at the specified distance along the path.
    */
    Point<float> getPointAlongPath (float distance) const;

    /** Calculates the approximate arc length of this path.

        Curved segments are measured with adaptive Gaussian quadrature. Smaller
        tolerances produce more accurate lengths at a higher CPU cost.

        @param tolerance Maximum numerical integration error in path units.
        @return The approximate total length of all drawable path contours.
    */
    float getLength (float tolerance = 0.5f) const;

    /** Returns a path containing a normalized arc-length range of this path.

        @p start and @p end are normalized positions on the path, where 0.0 is the
        beginning and 1.0 is the end. If @p start is greater than @p end, the range
        wraps around the end of the path. @p offset is also normalized and is added
        to both endpoints before trimming.

        Curved segments are split with De Casteljau subdivision, so the returned
        path preserves line, quadratic, and cubic segment types where possible.

        @param start Normalized start position.
        @param end Normalized end position.
        @param offset Normalized offset added to start and end.
        @param tolerance Maximum numerical integration error in path units.
        @return A new path containing the trimmed section.
    */
    Path getTrimmedPath (float start, float end, float offset = 0.0f, float tolerance = 0.5f) const;

    /** Replaces this path with a normalized arc-length range of itself.

        This is the mutating counterpart of getTrimmedPath().

        @param start Normalized start position.
        @param end Normalized end position.
        @param offset Normalized offset added to start and end.
        @param tolerance Maximum numerical integration error in path units.
        @return A reference to this path after trimming.
    */
    Path& trim (float start, float end, float offset = 0.0f, float tolerance = 0.5f);

    //==============================================================================
    /** Tells whether a point lies in the area the path fills, with its own winding rule.

        Open sub-paths are closed as they are when filled. A path holding no area, as a line
        does, contains no point.

        @param point The point to test, in the coordinates of the path.

        @return True if filling the path would paint the point.
    */
    bool contains (const Point<float>& point) const;

    //==============================================================================
    /** Converts the path to an SVG path data string.

        This method converts the path to a string representation using SVG path data format.
        The resulting string can be used with fromString() to recreate the path.

        @return A string containing the SVG path data representation of this path.
    */
    String toString() const;

    /** Parses the path data from a string.

        This method parses the path data from a string in SVG path data format and updates the path accordingly.

        @param pathData The string containing the SVG path data.

        @return True if the path data was parsed successfully, false otherwise.
    */
    bool fromString (const String& pathData);

    //==============================================================================
    /** A forward iterator for iterating through path segments. */
    class Iterator
    {
    public:
        /** Creates an iterator for the given path. */
        Iterator (const rive::RawPath& rawPath, bool atEnd = false);

        /** Copy constructor. */
        Iterator (const Iterator& other) = default;

        /** Assignment operator. */
        Iterator& operator= (const Iterator& other) = default;

        /** Dereference operator to get the current segment. */
        Segment operator*() const;

        /** Pre-increment operator. */
        Iterator& operator++();

        /** Post-increment operator. */
        Iterator operator++ (int);

        /** Equality comparison. */
        bool operator== (const Iterator& other) const;

        /** Inequality comparison. */
        bool operator!= (const Iterator& other) const;

    private:
        void updateToValidPosition();
        Segment createCurrentSegment() const;

        const rive::RawPath* rawPath;
        size_t verbIndex;
        size_t pointIndex;
        bool isAtEnd;
    };

    /** Provides an iterator to the beginning of the path data.

        This method returns an iterator pointing to the first segment in the path's data.
        It allows for iteration over the path's segments from the beginning to the end.

        @return A PathIterator to the beginning of the path data.
    */
    Iterator begin();

    /** Provides a constant iterator to the beginning of the path data.

        This method returns a constant iterator pointing to the first segment in the path's
        data. It ensures that the path data cannot be modified during the iteration.

        @return A constant PathIterator to the beginning of the path data.
    */
    Iterator begin() const;

    /** Provides an iterator to the end of the path data.

        This method returns an iterator pointing just past the last segment in the path's data.
        It is used in conjunction with begin() for range-based iteration over the path's segments.

        @return A PathIterator to the end of the path data.
    */
    Iterator end();

    /** Provides a constant iterator to the end of the path data.

        This method returns a constant iterator pointing just past the last segment in the path's
        data. It ensures safe iteration over the path segments without modifying them.

        @return A constant PathIterator to the end of the path data.
    */
    Iterator end() const;

    //==============================================================================

    friend bool operator== (const Path& lhs, const Path& rhs) noexcept;
    friend bool operator!= (const Path& lhs, const Path& rhs) noexcept;

    //==============================================================================
    /** @internal Constructs a path from a raw render path. */
    explicit Path (rive::rcp<rive::RiveRenderPath> newPath);
    /** @internal Returns the raw render path to use in the renderer. */
    rive::RiveRenderPath* getRenderPath() const;
    /** @internal Returns a render path whose filled area winds clockwise, cached across draws. */
    rive::RiveRenderPath* getClockwiseRenderPath() const;
    /** @internal */
    void appendPath (rive::rcp<rive::RiveRenderPath> other);
    /** @internal */
    void appendPath (rive::rcp<rive::RiveRenderPath> other, const AffineTransform& transform);

private:
    rive::RiveRenderPath& getExclusiveRenderPath (bool keepOutline = true);
    void detachRenderPath (bool keepOutline);

    rive::rcp<rive::RiveRenderPath> path;
    uint64 fillPolygonMutationID = 0;
    uint64 simpleContourMutationID = 0;
    mutable rive::rcp<rive::RiveRenderPath> cachedClockwisePath;
    mutable uint64 cachedClockwiseMutationID = 0;
    mutable bool cachedClockwiseNonZero = true;
    mutable bool renderPathMayBeShared = false;
};

//==============================================================================
#ifndef DOXYGEN

template <>
struct VariantConverter<Path>
{
    static Path fromVar (const var& v)
    {
        if (! v.isString())
            return {};

        Path result;
        result.fromString (v.toString());
        return result;
    }

    static var toVar (const Path& path)
    {
        return var (path.toString());
    }
};

#endif // DOXYGEN

} // namespace yup

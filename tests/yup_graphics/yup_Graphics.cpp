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

#include <gtest/gtest.h>

#include <yup_graphics/yup_graphics.h>

#include <cmath>

using namespace yup;

class GraphicsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        context = GraphicsContext::createContext (GpuPlatform::Headless, {});
        ASSERT_NE (context, nullptr);
        renderer = context->makeRenderer (200, 200);
        ASSERT_NE (renderer, nullptr);
        graphics = std::make_unique<Graphics> (*context, *renderer);
    }

    static void expectBoundsNear (const Path& path, const Rectangle<float>& expected)
    {
        const auto bounds = path.getBounds();
        EXPECT_NEAR (bounds.getX(), expected.getX(), 1.0e-3f);
        EXPECT_NEAR (bounds.getY(), expected.getY(), 1.0e-3f);
        EXPECT_NEAR (bounds.getWidth(), expected.getWidth(), 1.0e-3f);
        EXPECT_NEAR (bounds.getHeight(), expected.getHeight(), 1.0e-3f);
    }

    std::unique_ptr<GraphicsContext> context;
    std::unique_ptr<rive::Renderer> renderer;
    std::unique_ptr<Graphics> graphics;
};

TEST_F (GraphicsTest, Default_Constructor)
{
    EXPECT_FLOAT_EQ (graphics->getContextScale(), 1.0f);
    EXPECT_EQ (graphics->getStrokeJoin(), StrokeJoin::Miter);
    EXPECT_EQ (graphics->getStrokeCap(), StrokeCap::Butt);
    EXPECT_EQ (graphics->getFillColor(), Color (0xff000000));
    EXPECT_EQ (graphics->getStrokeColor(), Color (0xff000000));
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 1.0f);
    EXPECT_FLOAT_EQ (graphics->getFeather(), 0.0f);
    EXPECT_TRUE (graphics->getDrawingArea().isEmpty());
    EXPECT_TRUE (graphics->getTransform().isIdentity());
    EXPECT_EQ (graphics->getBlendMode(), BlendMode::SrcOver);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 1.0f);
}

TEST_F (GraphicsTest, Fill_Color_Operations)
{
    // Test setting and getting fill color
    Color testColor (0xff00ff00); // Green
    graphics->setFillColor (testColor);
    EXPECT_EQ (graphics->getFillColor(), testColor);

    // Test with alpha
    Color transparentRed (0x80ff0000);
    graphics->setFillColor (transparentRed);
    EXPECT_EQ (graphics->getFillColor(), transparentRed);
}

TEST_F (GraphicsTest, Stroke_Color_Operations)
{
    // Test setting and getting stroke color
    Color testColor (0xff0000ff); // Blue
    graphics->setStrokeColor (testColor);
    EXPECT_EQ (graphics->getStrokeColor(), testColor);

    // Test with different alpha
    Color semiTransparentYellow (0xc0ffff00);
    graphics->setStrokeColor (semiTransparentYellow);
    EXPECT_EQ (graphics->getStrokeColor(), semiTransparentYellow);
}

TEST_F (GraphicsTest, Color_Gradient_Operations)
{
    // Test fill gradient
    ColorGradient fillGradient (
        Color (0xffff0000), 0.0f, 0.0f, // Red start
        Color (0xff0000ff),
        100.0f,
        100.0f, // Blue end
        ColorGradient::Linear);
    graphics->setFillColorGradient (fillGradient);

    auto retrievedFillGradient = graphics->getFillColorGradient();
    EXPECT_EQ (retrievedFillGradient.getType(), ColorGradient::Linear);
    EXPECT_EQ (retrievedFillGradient.getStartColor(), Color (0xffff0000));
    EXPECT_EQ (retrievedFillGradient.getFinishColor(), Color (0xff0000ff));

    // Test stroke gradient
    ColorGradient strokeGradient (
        Color (0xff00ff00), 50.0f, 50.0f, // Green center
        Color (0xffffff00),
        0.0f,
        0.0f, // Yellow edge
        ColorGradient::Radial);
    graphics->setStrokeColorGradient (strokeGradient);

    auto retrievedStrokeGradient = graphics->getStrokeColorGradient();
    EXPECT_EQ (retrievedStrokeGradient.getType(), ColorGradient::Radial);
    EXPECT_EQ (retrievedStrokeGradient.getStartColor(), Color (0xff00ff00));
    EXPECT_EQ (retrievedStrokeGradient.getFinishColor(), Color (0xffffff00));
}

TEST_F (GraphicsTest, Stroke_Properties)
{
    // Test stroke width
    graphics->setStrokeWidth (5.0f);
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 5.0f);

    // Test negative stroke width (should be clamped to 0)
    graphics->setStrokeWidth (-2.0f);
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 0.0f);

    // Test stroke join
    graphics->setStrokeJoin (StrokeJoin::Round);
    EXPECT_EQ (graphics->getStrokeJoin(), StrokeJoin::Round);

    graphics->setStrokeJoin (StrokeJoin::Bevel);
    EXPECT_EQ (graphics->getStrokeJoin(), StrokeJoin::Bevel);

    // Test stroke cap
    graphics->setStrokeCap (StrokeCap::Round);
    EXPECT_EQ (graphics->getStrokeCap(), StrokeCap::Round);

    graphics->setStrokeCap (StrokeCap::Butt);
    EXPECT_EQ (graphics->getStrokeCap(), StrokeCap::Butt);
}

TEST_F (GraphicsTest, Rendering_Properties)
{
    // Test feather
    graphics->setFeather (2.5f);
    EXPECT_FLOAT_EQ (graphics->getFeather(), 2.5f);

    // Test negative feather (should be clamped to 0)
    graphics->setFeather (-1.0f);
    EXPECT_FLOAT_EQ (graphics->getFeather(), 0.0f);

    // Test opacity
    graphics->setOpacity (0.7f);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.7f);

    // Test opacity clamping
    graphics->setOpacity (1.5f);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 1.0f);

    graphics->setOpacity (-0.2f);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.0f);

    // Test blend modes
    graphics->setBlendMode (BlendMode::Screen);
    EXPECT_EQ (graphics->getBlendMode(), BlendMode::Screen);

    graphics->setBlendMode (BlendMode::Multiply);
    EXPECT_EQ (graphics->getBlendMode(), BlendMode::Multiply);

    graphics->setBlendMode (BlendMode::Overlay);
    EXPECT_EQ (graphics->getBlendMode(), BlendMode::Overlay);
}

TEST_F (GraphicsTest, Drawing_Area_Operations)
{
    Rectangle<float> testArea (10.0f, 20.0f, 100.0f, 150.0f);
    graphics->setDrawingArea (testArea);

    auto retrievedArea = graphics->getDrawingArea();
    EXPECT_FLOAT_EQ (retrievedArea.getX(), 10.0f);
    EXPECT_FLOAT_EQ (retrievedArea.getY(), 20.0f);
    EXPECT_FLOAT_EQ (retrievedArea.getWidth(), 100.0f);
    EXPECT_FLOAT_EQ (retrievedArea.getHeight(), 150.0f);
}

TEST_F (GraphicsTest, Transform_Operations_Identity)
{
    // Test setting identity transform
    auto identityTransform = AffineTransform::identity();
    graphics->setTransform (identityTransform);
    EXPECT_TRUE (graphics->getTransform().isIdentity());

    // Test translation
    auto translation = AffineTransform::translation (50.0f, 30.0f);
    graphics->setTransform (translation);
    auto retrievedTransform = graphics->getTransform();
    EXPECT_FLOAT_EQ (retrievedTransform.getTranslateX(), 50.0f);
    EXPECT_FLOAT_EQ (retrievedTransform.getTranslateY(), 30.0f);

    // Test scaling
    auto scaling = AffineTransform::scaling (2.0f, 1.5f);
    graphics->setTransform (scaling);
    retrievedTransform = graphics->getTransform();
    EXPECT_FLOAT_EQ (retrievedTransform.getScaleX(), 2.0f);
    EXPECT_FLOAT_EQ (retrievedTransform.getScaleY(), 1.5f);
}

TEST_F (GraphicsTest, Transform_Operations_Rotation)
{
    // Test rotation
    constexpr float pi = 3.14159265358979323846f;
    constexpr float angle = pi / 4.0f; // 45 degrees

    auto rotation = AffineTransform::rotation (angle);
    graphics->setTransform (rotation);
    auto retrievedTransform = graphics->getTransform();
    EXPECT_NEAR (retrievedTransform.getScaleX(), std::cos (angle), 1e-5f);
    EXPECT_NEAR (retrievedTransform.getShearY(), std::sin (angle), 1e-5f);
}

TEST_F (GraphicsTest, State_Save_And_Restore)
{
    // Set up initial state
    graphics->setFillColor (Color (0xffff0000));
    graphics->setStrokeWidth (3.0f);
    graphics->setOpacity (0.8f);
    graphics->setBlendMode (BlendMode::Screen);

    // Save state and modify values
    {
        auto savedState = graphics->saveState();

        graphics->setFillColor (Color (0xff00ff00));
        graphics->setStrokeWidth (7.0f);
        graphics->setOpacity (0.5f);
        graphics->setBlendMode (BlendMode::Multiply);

        // Check modified values
        EXPECT_EQ (graphics->getFillColor(), Color (0xff00ff00));
        EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 7.0f);
        EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.5f);
        EXPECT_EQ (graphics->getBlendMode(), BlendMode::Multiply);
    } // savedState destructor should restore here

    // Check that original values are restored
    EXPECT_EQ (graphics->getFillColor(), Color (0xffff0000));
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 3.0f);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.8f);
    EXPECT_EQ (graphics->getBlendMode(), BlendMode::Screen);
}

TEST_F (GraphicsTest, Drawing_Operations_Do_Not_Crash)
{
    // Set up drawing area
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    // Test basic drawing operations (just ensure they don't crash)
    EXPECT_NO_THROW ({
        graphics->fillAll();
        graphics->strokeLine (10.0f, 10.0f, 50.0f, 50.0f);
        graphics->fillRect (20.0f, 20.0f, 30.0f, 40.0f);
        graphics->strokeRect (60.0f, 60.0f, 25.0f, 35.0f);
        graphics->fillRoundedRect (100.0f, 100.0f, 40.0f, 30.0f, 5.0f);
        graphics->strokeRoundedRect (150.0f, 150.0f, 30.0f, 20.0f, 3.0f, 4.0f, 5.0f, 6.0f);
    });
}

TEST_F (GraphicsTest, Path_Drawing_Operations)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    // Create a simple path
    Path testPath;
    testPath.moveTo (10.0f, 10.0f);
    testPath.lineTo (50.0f, 10.0f);
    testPath.lineTo (50.0f, 50.0f);
    testPath.lineTo (10.0f, 50.0f);
    testPath.close();

    // Test path drawing operations
    EXPECT_NO_THROW ({
        graphics->fillPath (testPath);
        graphics->strokePath (testPath);
    });
}

TEST_F (GraphicsTest, Clipping_Operations)
{
    // Test rectangle clipping
    Rectangle<float> clipRect (25.0f, 25.0f, 150.0f, 150.0f);
    EXPECT_NO_THROW ({
        graphics->setClipPath (clipRect);
    });

    // Test path clipping
    Path clipPath;
    clipPath.addEllipse (50.0f, 50.0f, 100.0f, 100.0f);
    EXPECT_NO_THROW ({
        graphics->setClipPath (clipPath);
    });
}

TEST_F (GraphicsTest, Factory_And_Renderer_Access)
{
    // Test that we can access factory and renderer
    auto* factory = graphics->getFactory();
    EXPECT_NE (factory, nullptr);

    auto* renderer = graphics->getRenderer();
    EXPECT_NE (renderer, nullptr);
}

TEST_F (GraphicsTest, Context_Scale)
{
    // Test with different scale
    auto scaledRenderer = context->makeRenderer (200, 200);
    Graphics scaledGraphics (*context, *scaledRenderer, 2.0f);

    EXPECT_FLOAT_EQ (scaledGraphics.getContextScale(), 2.0f);
}

TEST_F (GraphicsTest, Line_Drawing_With_Points)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    Point<float> p1 (10.0f, 20.0f);
    Point<float> p2 (30.0f, 40.0f);

    EXPECT_NO_THROW ({
        graphics->strokeLine (p1, p2);
    });
}

TEST_F (GraphicsTest, Rectangle_Variations)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    Rectangle<float> rect (10.0f, 20.0f, 50.0f, 30.0f);

    EXPECT_NO_THROW ({
        graphics->fillRect (rect);
        graphics->strokeRect (rect);
        graphics->fillRoundedRect (rect, 5.0f);
        graphics->strokeRoundedRect (rect, 3.0f);
        graphics->fillRoundedRect (rect, 2.0f, 3.0f, 4.0f, 5.0f);
        graphics->strokeRoundedRect (rect, 1.0f, 2.0f, 3.0f, 4.0f);
    });
}

TEST_F (GraphicsTest, Multiple_State_Nesting)
{
    // Test nested state saving and restoring
    graphics->setFillColor (Color (0xffff0000)); // Red

    {
        auto state1 = graphics->saveState();
        graphics->setFillColor (Color (0xff00ff00)); // Green

        {
            auto state2 = graphics->saveState();
            graphics->setFillColor (Color (0xff0000ff)); // Blue
            EXPECT_EQ (graphics->getFillColor(), Color (0xff0000ff));
        }

        EXPECT_EQ (graphics->getFillColor(), Color (0xff00ff00));
    }

    EXPECT_EQ (graphics->getFillColor(), Color (0xffff0000));
}

TEST_F (GraphicsTest, Opacity_Color_Interaction)
{
    // Test how opacity interacts with colors
    graphics->setFillColor (Color (0xffff0000)); // Opaque red
    graphics->setOpacity (0.5f);

    auto resultColor = graphics->getFillColor();
    // Color should NOT be multiplied by opacity
    EXPECT_EQ (resultColor.getAlpha(), 255); // 255 * 0.5 ≈ 127
    EXPECT_EQ (resultColor.getRed(), 255);
    EXPECT_EQ (resultColor.getGreen(), 0);
    EXPECT_EQ (resultColor.getBlue(), 0);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.5f);
}

TEST_F (GraphicsTest, Opacity_Gradient_Interaction)
{
    ColorGradient gradient (
        Color (0xffff0000), 0.0f, 0.0f, Color (0xff00ff00), 100.0f, 100.0f, ColorGradient::Linear);

    graphics->setFillColorGradient (gradient);
    graphics->setOpacity (0.3f);

    auto resultGradient = graphics->getFillColorGradient();

    // Neither color should be affected by opacity
    auto startColor = resultGradient.getStartColor();
    EXPECT_EQ (startColor.getAlpha(), 255);

    auto endColor = resultGradient.getFinishColor();
    EXPECT_EQ (endColor.getAlpha(), 255);

    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.3f);
}

TEST_F (GraphicsTest, Text_Rendering_Operations)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    // Create a styled text object
    StyledText styledText;
    {
        auto modifier = styledText.startUpdate();
        modifier.setMaxSize (Size<float> (180.0f, 100.0f));
        modifier.setHorizontalAlign (StyledText::center);
        modifier.setVerticalAlign (StyledText::middle);
        modifier.appendText ("abcdefg", Font());
    }

    Rectangle<float> textRect (10.0f, 10.0f, 180.0f, 100.0f);

    // These should not crash even with empty text
    EXPECT_NO_THROW ({
        graphics->fillFittedText (styledText, textRect);
        graphics->fillFittedText ("abcdefg", Font().withHeight (14.0f), textRect);
        graphics->strokeFittedText (styledText, textRect);
        graphics->strokeFittedText ("abcdefg", Font().withHeight (14.0f), textRect);
    });
}

TEST_F (GraphicsTest, Image_Drawing_Operations)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    // Create a simple test image
    Image testImage (10, 10, PixelFormat::RGBA);
    testImage.fill (0xffff0000); // Fill with red

    Point<float> drawPosition (50.0f, 60.0f);

    // This should not crash (though might not render in headless mode)
    EXPECT_NO_THROW ({
        graphics->drawImageAt (testImage, drawPosition);
    });
}

TEST_F (GraphicsTest, Transform_Accumulation)
{
    // Test that transforms accumulate properly using addTransform
    auto translation1 = AffineTransform::translation (10.0f, 20.0f);
    auto translation2 = AffineTransform::translation (5.0f, 15.0f);

    graphics->setTransform (translation1);
    graphics->addTransform (translation2);

    auto result = graphics->getTransform();

    // The transforms should be combined
    EXPECT_FLOAT_EQ (result.getTranslateX(), 15.0f); // 10 + 5
    EXPECT_FLOAT_EQ (result.getTranslateY(), 35.0f); // 20 + 15
}

TEST_F (GraphicsTest, Transform_SetReplace)
{
    // Test that setTransform replaces instead of accumulates
    auto translation1 = AffineTransform::translation (10.0f, 20.0f);
    auto translation2 = AffineTransform::translation (5.0f, 15.0f);

    graphics->setTransform (translation1);
    graphics->setTransform (translation2);

    auto result = graphics->getTransform();

    // The second transform should replace the first
    EXPECT_FLOAT_EQ (result.getTranslateX(), 5.0f);  // Only second transform
    EXPECT_FLOAT_EQ (result.getTranslateY(), 15.0f); // Only second transform
}

TEST_F (GraphicsTest, Edge_Case_Values)
{
    // Test edge case values
    graphics->setStrokeWidth (0.0f);
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 0.0f);

    graphics->setFeather (0.0f);
    EXPECT_FLOAT_EQ (graphics->getFeather(), 0.0f);

    graphics->setOpacity (0.0f);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.0f);

    graphics->setOpacity (1.0f);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 1.0f);

    // Test drawing with zero-sized rectangles (should not crash)
    EXPECT_NO_THROW ({
        graphics->fillRect (0.0f, 0.0f, 0.0f, 0.0f);
        graphics->strokeRect (10.0f, 10.0f, 0.0f, 5.0f);
    });
}

TEST_F (GraphicsTest, Complex_Path_Operations)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    Path complexPath;

    // Create a more complex path
    complexPath.moveTo (50.0f, 50.0f);
    complexPath.lineTo (100.0f, 50.0f);
    complexPath.quadTo (125.0f, 75.0f, 100.0f, 100.0f);
    complexPath.cubicTo (90.0f, 110.0f, 70.0f, 120.0f, 50.0f, 100.0f);
    complexPath.close();

    // Add a circle to the path
    complexPath.addCenteredEllipse (Point<float> (75.0f, 75.0f), 15.0f, 15.0f);

    EXPECT_NO_THROW ({
        graphics->fillPath (complexPath);
        graphics->strokePath (complexPath);
    });
}

TEST_F (GraphicsTest, All_Blend_Modes)
{
    // Test that all blend modes can be set without issues
    std::vector<BlendMode> allBlendModes = {
        BlendMode::SrcOver,
        BlendMode::Screen,
        BlendMode::Overlay,
        BlendMode::Darken,
        BlendMode::Lighten,
        BlendMode::ColorDodge,
        BlendMode::ColorBurn,
        BlendMode::HardLight,
        BlendMode::SoftLight,
        BlendMode::Difference,
        BlendMode::Exclusion,
        BlendMode::Multiply,
        BlendMode::Hue,
        BlendMode::Saturation,
        BlendMode::Color,
        BlendMode::Luminosity
    };

    for (auto blendMode : allBlendModes)
    {
        EXPECT_NO_THROW ({
            graphics->setBlendMode (blendMode);
            EXPECT_EQ (graphics->getBlendMode(), blendMode);
        });
    }
}

TEST_F (GraphicsTest, State_Independence)
{
    // Test that different graphics instances don't interfere
    auto secondRenderer = context->makeRenderer (200, 200);
    Graphics secondGraphics (*context, *secondRenderer);

    // Set different values on each instance
    graphics->setFillColor (Color (0xffff0000));
    secondGraphics.setFillColor (Color (0xff00ff00));

    graphics->setStrokeWidth (5.0f);
    secondGraphics.setStrokeWidth (10.0f);

    // Values should remain independent
    EXPECT_EQ (graphics->getFillColor(), Color (0xffff0000));
    EXPECT_EQ (secondGraphics.getFillColor(), Color (0xff00ff00));
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 5.0f);
    EXPECT_FLOAT_EQ (secondGraphics.getStrokeWidth(), 10.0f);
}

TEST_F (GraphicsTest, Large_Values)
{
    // Test with large coordinate values
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 10000.0f, 10000.0f));

    EXPECT_NO_THROW ({
        graphics->fillRect (1000.0f, 2000.0f, 3000.0f, 4000.0f);
        graphics->strokeLine (0.0f, 0.0f, 9999.0f, 9999.0f);
    });

    // Test with large stroke width
    graphics->setStrokeWidth (1000.0f);
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 1000.0f);
}

TEST_F (GraphicsTest, Ellipse_Fill_Operations)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));
    graphics->setFillColor (Color (0xff00ff00)); // Green

    // Test fillEllipse with Rectangle parameter
    Rectangle<float> ellipseRect (50.0f, 60.0f, 80.0f, 60.0f);
    EXPECT_NO_THROW ({
        graphics->fillEllipse (ellipseRect);
    });

    // Test fillEllipse with individual float parameters
    EXPECT_NO_THROW ({
        graphics->fillEllipse (10.0f, 20.0f, 40.0f, 30.0f);
    });

    // Test with zero dimensions
    EXPECT_NO_THROW ({
        graphics->fillEllipse (0.0f, 0.0f, 0.0f, 0.0f);
    });

    // Test with negative dimensions
    EXPECT_NO_THROW ({
        graphics->fillEllipse (-10.0f, -10.0f, 20.0f, 20.0f);
    });
}

TEST_F (GraphicsTest, Ellipse_Stroke_Operations)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));
    graphics->setStrokeColor (Color (0xffff0000)); // Red
    graphics->setStrokeWidth (2.0f);

    // Test strokeEllipse with Rectangle parameter
    Rectangle<float> ellipseRect (30.0f, 40.0f, 60.0f, 80.0f);
    EXPECT_NO_THROW ({
        graphics->strokeEllipse (ellipseRect);
    });

    // Test strokeEllipse with individual float parameters
    EXPECT_NO_THROW ({
        graphics->strokeEllipse (100.0f, 110.0f, 50.0f, 50.0f);
    });

    // Test with different stroke widths
    graphics->setStrokeWidth (10.0f);
    EXPECT_NO_THROW ({
        graphics->strokeEllipse (20.0f, 30.0f, 40.0f, 50.0f);
    });

    // Test with very thin stroke
    graphics->setStrokeWidth (0.1f);
    EXPECT_NO_THROW ({
        graphics->strokeEllipse (Rectangle<float> (5.0f, 5.0f, 15.0f, 15.0f));
    });
}

TEST_F (GraphicsTest, Ellipse_Edge_Cases)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    // Test perfect circle (equal width and height)
    EXPECT_NO_THROW ({
        graphics->fillEllipse (50.0f, 50.0f, 40.0f, 40.0f);
        graphics->strokeEllipse (100.0f, 100.0f, 40.0f, 40.0f);
    });

    // Test very thin ellipse (height much smaller than width)
    EXPECT_NO_THROW ({
        graphics->fillEllipse (10.0f, 10.0f, 100.0f, 2.0f);
        graphics->strokeEllipse (10.0f, 15.0f, 100.0f, 2.0f);
    });

    // Test very tall ellipse (width much smaller than height)
    EXPECT_NO_THROW ({
        graphics->fillEllipse (150.0f, 10.0f, 2.0f, 100.0f);
        graphics->strokeEllipse (155.0f, 10.0f, 2.0f, 100.0f);
    });

    // Test with single pixel dimensions
    EXPECT_NO_THROW ({
        graphics->fillEllipse (180.0f, 180.0f, 1.0f, 1.0f);
        graphics->strokeEllipse (185.0f, 185.0f, 1.0f, 1.0f);
    });
}

// =============================================================================
// StrokeType — set/get
// =============================================================================

TEST_F (GraphicsTest, StrokeType_DefaultIsDefaultConstructed)
{
    const StrokeType st = graphics->getStrokeType();
    EXPECT_FLOAT_EQ (st.getWidth(), graphics->getStrokeWidth());
}

TEST_F (GraphicsTest, StrokeType_SetAndGetRoundtrips)
{
    const StrokeType st (5.0f, StrokeJoin::Round, StrokeCap::Square);
    graphics->setStrokeType (st);

    const StrokeType result = graphics->getStrokeType();
    EXPECT_FLOAT_EQ (result.getWidth(), 5.0f);
    EXPECT_EQ (result.getJoin(), StrokeJoin::Round);
    EXPECT_EQ (result.getCap(), StrokeCap::Square);
}

TEST_F (GraphicsTest, StrokeType_SetWidthAlsoUpdatesGetStrokeWidth)
{
    graphics->setStrokeType (StrokeType (7.5f));
    EXPECT_FLOAT_EQ (graphics->getStrokeWidth(), 7.5f);
}

TEST_F (GraphicsTest, StrokeType_SetCapAndJoinAlsoUpdatesGetters)
{
    graphics->setStrokeType (StrokeType (1.0f, StrokeJoin::Bevel, StrokeCap::Round));
    EXPECT_EQ (graphics->getStrokeCap(), StrokeCap::Round);
    EXPECT_EQ (graphics->getStrokeJoin(), StrokeJoin::Bevel);
}

// =============================================================================
// beginTransparencyLayer
// =============================================================================

TEST_F (GraphicsTest, TransparencyLayer_BeginDoesNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        auto layer = graphics->beginTransparencyLayer (Rectangle<float> (0.0f, 0.0f, 100.0f, 100.0f), 0.5f);
        (void) layer;
    });
}

TEST_F (GraphicsTest, TransparencyLayer_InvalidLayerCommitReturnsFalse)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    // Default-constructed layer is invalid and commit must return false
    Graphics::TransparencyLayer layer;
    EXPECT_FALSE (layer.isValid());
    EXPECT_FALSE (layer.commit());
}

TEST_F (GraphicsTest, TransparencyLayer_CommitTwiceAlwaysReturnsFalseOnSecondCall)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    auto layer = graphics->beginTransparencyLayer (Rectangle<float> (0.0f, 0.0f, 50.0f, 50.0f), 0.75f);
    // First commit: true if supported, false if not — either is acceptable
    layer.commit();
    // Second commit must always be false (already committed or was never valid)
    EXPECT_FALSE (layer.commit());
}

TEST_F (GraphicsTest, TransparencyLayer_WithZeroOpacityDoesNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        auto layer = graphics->beginTransparencyLayer (Rectangle<float> (0.0f, 0.0f, 50.0f, 50.0f), 0.0f);
        if (layer.isValid())
            layer.commit();
    });
}

TEST_F (GraphicsTest, TransparencyLayer_WithFullOpacityDoesNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        auto layer = graphics->beginTransparencyLayer (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f), 1.0f);
        if (layer.isValid())
        {
            layer.getGraphics().setFillColor (Color (0xFFAAAAAA));
            layer.getGraphics().fillRect (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));
            layer.commit();
        }
    });
}

TEST_F (GraphicsTest, TransparencyLayer_NestedLayersDoNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        auto outer = graphics->beginTransparencyLayer (Rectangle<float> (0.0f, 0.0f, 100.0f, 100.0f), 0.8f);
        if (outer.isValid())
        {
            auto inner = outer.getGraphics().beginTransparencyLayer (Rectangle<float> (10.0f, 10.0f, 40.0f, 40.0f), 0.5f);
            if (inner.isValid())
            {
                inner.getGraphics().setFillColor (Color (0xFF00FF00));
                inner.getGraphics().fillRect (Rectangle<float> (0.0f, 0.0f, 40.0f, 40.0f));
                inner.commit();
            }
            outer.commit();
        }
    });
}

// =============================================================================
// drawImage with targetArea (the non-At variant)
// =============================================================================

TEST_F (GraphicsTest, DrawImage_WithTargetAreaDoesNotCrash)
{
    Image testImage (64, 64, PixelFormat::RGBA);
    testImage.fill (0xFFFF0000u);
    testImage.createTextureIfNotPresent (*context);

    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        graphics->drawImage (testImage, Rectangle<float> (10.0f, 10.0f, 80.0f, 80.0f));
    });
}

TEST_F (GraphicsTest, DrawImage_StretchedToLargerAreaDoesNotCrash)
{
    Image testImage (16, 16, PixelFormat::RGBA);
    testImage.fill (0xFF0000FFu);
    testImage.createTextureIfNotPresent (*context);

    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        graphics->drawImage (testImage, Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));
    });
}

TEST_F (GraphicsTest, DrawImage_ShrunkToSmallerAreaDoesNotCrash)
{
    Image testImage (128, 128, PixelFormat::RGBA);
    testImage.fill (0xFF00FF00u);
    testImage.createTextureIfNotPresent (*context);

    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        graphics->drawImage (testImage, Rectangle<float> (50.0f, 50.0f, 10.0f, 10.0f));
    });
}

// =============================================================================
// drawFittedImage
// =============================================================================

TEST_F (GraphicsTest, DrawFittedImage_ClipsToTheAreaOnlyWhenTheImageOverflowsIt)
{
    Image testImage (64, 32, PixelFormat::RGBA);
    testImage.fill (0xFFFF0000u);
    testImage.createTextureIfNotPresent (*context);

    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    const Rectangle<float> area (10.0f, 10.0f, 40.0f, 40.0f);

    graphics->drawFittedImage (testImage, area, Fitting::scaleToFit);
    EXPECT_TRUE (graphics->getClipPath().isEmpty());

    graphics->drawFittedImage (testImage, area, Fitting::scaleToFill);
    expectBoundsNear (graphics->getClipPath(), area);
}

TEST_F (GraphicsTest, DrawFittedImage_EmptyInputsLeaveStateAlone)
{
    const Image image (16, 16);
    const Rectangle<float> clip (1.0f, 2.0f, 20.0f, 30.0f);
    graphics->setClipPath (clip);
    graphics->setFeather (2.0f);

    graphics->drawFittedImage (image, {}, Fitting::scaleToFill);
    expectBoundsNear (graphics->getClipPath(), clip);
    graphics->drawFittedImage (image, { 0.0f, 0.0f, 0.0f, 20.0f }, Fitting::tile);
    graphics->drawFittedImage (Image(), clip, Fitting::tile);
    EXPECT_FLOAT_EQ (graphics->getFeather(), 2.0f);
}

TEST_F (GraphicsTest, DrawFittedImage_TilesWithOneFillAndNoClip)
{
    Image testImage (16, 16, PixelFormat::RGBA);
    testImage.fill (0xFF0000FFu);
    testImage.createTextureIfNotPresent (*context);

    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));
    graphics->setFeather (2.0f);

    graphics->drawFittedImage (testImage, { 10.0f, 10.0f, 100.0f, 60.0f }, Fitting::tile);

    EXPECT_TRUE (graphics->getClipPath().isEmpty());
    EXPECT_FLOAT_EQ (graphics->getFeather(), 0.0f);
}

// =============================================================================
// Offscreen rendering: Graphics(context, Image) — readPixelsToImage / commitToImage
// =============================================================================

TEST_F (GraphicsTest, OffscreenRendering_ConstructionFromImageDoesNotCrash)
{
    Image target (32, 32, PixelFormat::RGBA);

    EXPECT_NO_THROW ({
        Graphics offscreen (*context, target, 0xFF000000u);
        (void) offscreen;
    });
}

TEST_F (GraphicsTest, OffscreenRendering_NonOffscreenGraphicsReadPixelsFails)
{
    EXPECT_FALSE (graphics->readPixelsToImage());
}

TEST_F (GraphicsTest, OffscreenRendering_NonOffscreenGraphicsCommitToImageFails)
{
    EXPECT_FALSE (graphics->commitToImage());
}

TEST_F (GraphicsTest, OffscreenRendering_ImageBackedContextNotOffscreenOnHeadless)
{
    Image target (16, 16, PixelFormat::RGBA);
    Graphics offscreen (*context, target, 0xFF000000u);

    // On headless contexts, creating an image-backed Graphics results in a
    // non-offscreen object because createOffscreenTarget returns null.
    // Both commitToImage and readPixelsToImage must not crash.
    EXPECT_NO_THROW ({
        offscreen.commitToImage();
        offscreen.readPixelsToImage();
    });
}

// =============================================================================
// getClipPath
// =============================================================================

TEST_F (GraphicsTest, GetClipPath_DefaultIsEmpty)
{
    const Path clip = graphics->getClipPath();
    EXPECT_TRUE (clip.isEmpty());
}

TEST_F (GraphicsTest, GetClipPath_ReturnsSetRectangleClip)
{
    const Rectangle<float> clipRect (10.0f, 20.0f, 80.0f, 60.0f);
    graphics->setClipPath (clipRect);

    const Path clip = graphics->getClipPath();
    EXPECT_FALSE (clip.isEmpty());
}

TEST_F (GraphicsTest, GetClipPath_ReturnsSetPathClip)
{
    Path clipPath;
    clipPath.addEllipse (20.0f, 20.0f, 60.0f, 60.0f);
    graphics->setClipPath (clipPath);

    const Path clip = graphics->getClipPath();
    EXPECT_FALSE (clip.isEmpty());
}

TEST_F (GraphicsTest, GetClipPath_RoundTripsInLocalCoordinates)
{
    graphics->setDrawingArea ({ 30.0f, 40.0f, 100.0f, 100.0f });
    graphics->setTransform (AffineTransform::rotation (0.3f).scaled (1.5f));
    graphics->setClipPath (Rectangle<float> (10.0f, 20.0f, 50.0f, 60.0f));

    expectBoundsNear (graphics->getClipPath(), { 10.0f, 20.0f, 50.0f, 60.0f });
}

TEST_F (GraphicsTest, GetClipPath_RemapsWhenTransformChangesAfterClipping)
{
    graphics->setDrawingArea ({ 30.0f, 40.0f, 100.0f, 100.0f });
    graphics->setClipPath (Rectangle<float> (0.0f, 0.0f, 100.0f, 100.0f));
    graphics->addTransform (AffineTransform::translation (10.0f, 10.0f));

    expectBoundsNear (graphics->getClipPath(), { -10.0f, -10.0f, 100.0f, 100.0f });
}

TEST_F (GraphicsTest, GetClipPath_RemapsWhenDrawingAreaChangesAfterClipping)
{
    graphics->setDrawingArea ({ 0.0f, 0.0f, 200.0f, 200.0f });
    graphics->setClipPath (Rectangle<float> (0.0f, 0.0f, 100.0f, 100.0f));
    graphics->setDrawingArea ({ 20.0f, 30.0f, 200.0f, 200.0f });

    expectBoundsNear (graphics->getClipPath(), { -20.0f, -30.0f, 100.0f, 100.0f });
}

TEST_F (GraphicsTest, GetClipPath_RespectsContextScale)
{
    Graphics scaledGraphics (*context, *renderer, 2.0f);
    scaledGraphics.setDrawingArea ({ 10.0f, 10.0f, 100.0f, 100.0f });
    scaledGraphics.setClipPath (Rectangle<float> (0.0f, 0.0f, 100.0f, 100.0f));

    expectBoundsNear (scaledGraphics.getClipPath(), { 0.0f, 0.0f, 100.0f, 100.0f });

    scaledGraphics.setDrawingArea ({ 20.0f, 20.0f, 100.0f, 100.0f });

    expectBoundsNear (scaledGraphics.getClipPath(), { -10.0f, -10.0f, 100.0f, 100.0f });
}

TEST_F (GraphicsTest, GetClipPath_RestoredWithSavedState)
{
    graphics->setClipPath (Rectangle<float> (0.0f, 0.0f, 100.0f, 100.0f));

    {
        const auto savedState = graphics->saveState();
        graphics->setDrawingArea ({ 5.0f, 5.0f, 50.0f, 50.0f });
        graphics->setClipPath (Rectangle<float> (10.0f, 10.0f, 20.0f, 20.0f));

        expectBoundsNear (graphics->getClipPath(), { 10.0f, 10.0f, 20.0f, 20.0f });
    }

    expectBoundsNear (graphics->getClipPath(), { 0.0f, 0.0f, 100.0f, 100.0f });
}

TEST_F (GraphicsTest, GetClipPath_SingularTransformReturnsEmpty)
{
    graphics->setClipPath (Rectangle<float> (0.0f, 0.0f, 100.0f, 100.0f));
    graphics->setTransform (AffineTransform::scaling (0.0f, 1.0f));

    EXPECT_TRUE (graphics->getClipPath().isEmpty());

    graphics->setClipPath (Rectangle<float> (0.0f, 0.0f, 50.0f, 50.0f));
    EXPECT_TRUE (graphics->getClipPath().isEmpty());
}

// =============================================================================
// setStrokeMiterLimit
// =============================================================================

TEST_F (GraphicsTest, SetStrokeMiterLimit_DoesNotCrash)
{
    EXPECT_NO_THROW ({
        graphics->setStrokeMiterLimit (4.0f);
        graphics->setStrokeMiterLimit (1.0f);
        graphics->setStrokeMiterLimit (10.0f);
    });
}

// =============================================================================
// fillFittedText / strokeFittedText with String + Justification
// =============================================================================

TEST_F (GraphicsTest, FillFittedText_StringWithJustificationDoesNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));
    graphics->setFillColor (Color (0xFF000000));

    EXPECT_NO_THROW ({
        graphics->fillFittedText ("Hello", Font().withHeight (14.0f), Rectangle<float> (10.0f, 10.0f, 100.0f, 30.0f), Justification::topLeft);
        graphics->fillFittedText ("Hello", Font().withHeight (14.0f), Rectangle<float> (10.0f, 50.0f, 100.0f, 30.0f), Justification::center);
        graphics->fillFittedText ("Hello", Font().withHeight (14.0f), Rectangle<float> (10.0f, 90.0f, 100.0f, 30.0f), Justification::bottomRight);
    });
}

TEST_F (GraphicsTest, StrokeFittedText_StringWithJustificationDoesNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));
    graphics->setStrokeColor (Color (0xFF000000));
    graphics->setStrokeWidth (1.0f);

    EXPECT_NO_THROW ({
        graphics->strokeFittedText ("World", Font().withHeight (16.0f), Rectangle<float> (10.0f, 10.0f, 120.0f, 40.0f), Justification::center);
    });
}

// =============================================================================
// drawTexture — public API with GpuTexture::Ptr
// =============================================================================

TEST_F (GraphicsTest, DrawTexture_WithNullTextureIsNoOp)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        graphics->drawTexture (GpuTexture::Ptr {}, Rectangle<float> (0.0f, 0.0f, 64.0f, 64.0f));
    });
}

TEST_F (GraphicsTest, DrawTexture_WithDefaultConstructedPtrIsNoOp)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    GpuTexture::Ptr tex;
    EXPECT_NO_THROW ({
        graphics->drawTexture (tex, Rectangle<float> (10.0f, 10.0f, 100.0f, 100.0f));
    });
}

// =============================================================================
// isOffscreen — returns false for non-offscreen Graphics
// =============================================================================

TEST_F (GraphicsTest, IsOffscreen_ReturnsFalseForRendererBackedGraphics)
{
    EXPECT_FALSE (graphics->isOffscreen());
}

// =============================================================================
// commitOffscreenTarget — fails on non-offscreen Graphics
// =============================================================================

TEST_F (GraphicsTest, CommitOffscreenTarget_FailsOnNonOffscreenGraphics)
{
    EXPECT_FALSE (graphics->commitOffscreenTarget());
}

// =============================================================================
// getGraphicsContext / getFactory / getRenderer
// =============================================================================

TEST_F (GraphicsTest, GetGraphicsContext_ReturnsValidContext)
{
    auto& ctx = graphics->getGraphicsContext();
    EXPECT_EQ (ctx.getPlatform(), GpuPlatform::Headless);
}

TEST_F (GraphicsTest, SetMiterLimit_DoesNotCrash)
{
    EXPECT_NO_THROW ({
        graphics->setStrokeMiterLimit (0.0f);
        graphics->setStrokeMiterLimit (10.0f);
        graphics->setStrokeMiterLimit (100.0f);
    });
}

// =============================================================================
// SavedState move semantics
// =============================================================================

TEST_F (GraphicsTest, SavedState_DirectConstructionRestoresState)
{
    {
        Graphics::SavedState state (*graphics);
        graphics->setTransform (AffineTransform::translation (10.0f, 20.0f));
    }

    EXPECT_TRUE (graphics->getTransform().isIdentity());
    graphics->fillRect (0.0f, 0.0f, 10.0f, 10.0f);
}

TEST_F (GraphicsTest, SavedState_MoveAssignmentRestoresBothFrames)
{
    const auto translation = AffineTransform::translation (10.0f, 20.0f);
    {
        auto outer = graphics->saveState();
        graphics->setTransform (translation);
        auto inner = graphics->saveState();
        graphics->setTransform (AffineTransform::scaling (2.0f));
        inner = std::move (outer);
        EXPECT_EQ (graphics->getTransform(), translation);
    }

    EXPECT_TRUE (graphics->getTransform().isIdentity());
}

TEST_F (GraphicsTest, SavedState_MoveAssignmentRestoresPreviousGraphicsImmediately)
{
    auto otherRenderer = context->makeRenderer (200, 200);
    ASSERT_NE (otherRenderer, nullptr);
    Graphics other (*context, *otherRenderer);
    auto source = graphics->saveState();
    auto destination = other.saveState();
    graphics->setOpacity (0.5f);
    other.setOpacity (0.25f);

    destination = std::move (source);
    EXPECT_FLOAT_EQ (other.getOpacity(), 1.0f);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.5f);
    destination.restore();
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 1.0f);
}

TEST_F (GraphicsTest, SavedState_MoveConstructorDoesNotCrash)
{
    auto state1 = graphics->saveState();
    Graphics::SavedState state2 (std::move (state1));
    // state1.g is now nullptr, restore on state1 does nothing.
}

// =============================================================================
// drawImageAt — Point-based overload
// =============================================================================

TEST_F (GraphicsTest, DrawImageAt_WithValidImageDoesNotCrash)
{
    Image img (16, 16, PixelFormat::RGBA);
    img.fill (0xFF0000FFu);

    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    EXPECT_NO_THROW ({
        graphics->drawImageAt (img, Point<float> (50.0f, 50.0f));
    });
}

// =============================================================================
// TransparencyLayer — move semantics
// =============================================================================

TEST_F (GraphicsTest, TransparencyLayer_MoveConstructorDoesNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    auto layer1 = graphics->beginTransparencyLayer (Rectangle<float> (0.0f, 0.0f, 50.0f, 50.0f), 0.5f);
    Graphics::TransparencyLayer layer2 (std::move (layer1));

    if (layer2.isValid())
        layer2.commit();
}

TEST_F (GraphicsTest, TransparencyLayer_MoveAssignmentDoesNotCrash)
{
    graphics->setDrawingArea (Rectangle<float> (0.0f, 0.0f, 200.0f, 200.0f));

    auto layer1 = graphics->beginTransparencyLayer (Rectangle<float> (0.0f, 0.0f, 50.0f, 50.0f), 0.5f);
    auto layer2 = graphics->beginTransparencyLayer (Rectangle<float> (50.0f, 50.0f, 100.0f, 100.0f), 1.0f);

    layer2 = std::move (layer1);

    if (layer2.isValid())
        layer2.commit();
}

// =============================================================================
// Coverage: blend-mode fallback, single-stop gradients, fitted text
// =============================================================================

TEST_F (GraphicsTest, InvalidBlendModeFallsBackToSrcOver)
{
    graphics->setBlendMode (static_cast<BlendMode> (0x7FFFFFFF));

    EXPECT_NO_THROW (graphics->fillRect (10.0f, 10.0f, 30.0f, 30.0f));
}

TEST_F (GraphicsTest, SingleColorStopGradientFills)
{
    ColorGradient singleStop (
        Color (0xFFFF0000), 0.0f, 0.0f, Color (0xFFFF0000), 0.0f, 0.0f, ColorGradient::Linear);
    singleStop.clearStops();
    singleStop.addColorStop (Color (0xFF00FF00), 0.0f);

    graphics->setFillColorGradient (singleStop);

    EXPECT_NO_THROW (graphics->fillRect (10.0f, 10.0f, 50.0f, 30.0f));
}

TEST_F (GraphicsTest, StrokeFittedTextWithEmptyStyledTextReturnsEarly)
{
    StyledText emptyText;

    EXPECT_NO_THROW (graphics->strokeFittedText (emptyText, Rectangle<float> (0.0f, 0.0f, 100.0f, 30.0f)));
}

TEST_F (GraphicsTest, Additive_Blend_And_Amount)
{
    EXPECT_FLOAT_EQ (graphics->getAdditiveAmount(), 1.0f);

    graphics->setBlendMode (BlendMode::Additive);
    EXPECT_EQ (graphics->getBlendMode(), BlendMode::Additive);

    graphics->setAdditiveAmount (0.25f);
    EXPECT_FLOAT_EQ (graphics->getAdditiveAmount(), 0.25f);

    graphics->setAdditiveAmount (2.0f);
    EXPECT_FLOAT_EQ (graphics->getAdditiveAmount(), 1.0f);

    graphics->setAdditiveAmount (-1.0f);
    EXPECT_FLOAT_EQ (graphics->getAdditiveAmount(), 0.0f);
}

TEST_F (GraphicsTest, Stroke_Position)
{
    EXPECT_EQ (graphics->getStrokePosition(), StrokePosition::Center);

    graphics->setStrokePosition (StrokePosition::Inside);
    EXPECT_EQ (graphics->getStrokePosition(), StrokePosition::Inside);
    EXPECT_EQ (graphics->getStrokeType().getPosition(), StrokePosition::Inside);

    graphics->setStrokeType (StrokeType (2.0f).withPosition (StrokePosition::Outside));
    EXPECT_EQ (graphics->getStrokePosition(), StrokePosition::Outside);
}

TEST_F (GraphicsTest, Tint)
{
    EXPECT_EQ (graphics->getTint(), Color (0xffffffff));

    graphics->setTint (Color (0xff3366cc));
    EXPECT_EQ (graphics->getTint(), Color (0xff3366cc));
}

TEST_F (GraphicsTest, New_State_Is_Scoped_By_Save_State)
{
    {
        const auto state = graphics->saveState();

        graphics->setAdditiveAmount (0.5f);
        graphics->setStrokePosition (StrokePosition::Outside);
        graphics->setTint (Color (0xff00ff00));
        graphics->setFillImage (Image (4, 4));
    }

    EXPECT_FLOAT_EQ (graphics->getAdditiveAmount(), 1.0f);
    EXPECT_EQ (graphics->getStrokePosition(), StrokePosition::Center);
    EXPECT_EQ (graphics->getTint(), Color (0xffffffff));
}

TEST_F (GraphicsTest, Drawing_With_New_Paint_Features_Does_Not_Crash)
{
    Path path;
    path.addRectangle (10.0f, 10.0f, 50.0f, 40.0f);

    const Image image (8, 8);
    const ImageSampling sampling { ImageWrap::Repeat, ImageWrap::Mirror, ImageFilter::Nearest };

    graphics->setBlendMode (BlendMode::Additive);
    graphics->setAdditiveAmount (0.5f);
    graphics->setTint (Color (0xffff8800));
    graphics->setStrokePosition (StrokePosition::Inside);

    graphics->setFillImage (image, AffineTransform::scaling (2.0f), sampling);
    graphics->setStrokeImage (image);
    graphics->setStrokeWidth (4.0f);

    EXPECT_NO_THROW (graphics->fillPath (path));
    EXPECT_NO_THROW (graphics->strokePath (path));
    EXPECT_NO_THROW (graphics->fillRect (0.0f, 0.0f, 20.0f, 20.0f));
    EXPECT_NO_THROW (graphics->drawImage (image, { 0.0f, 0.0f, 16.0f, 16.0f }));

    graphics->setFillColor (Color (0xff112233));
    graphics->setStrokeColor (Color (0xff445566));

    EXPECT_NO_THROW (graphics->fillPath (path));
    EXPECT_NO_THROW (graphics->strokePath (path));
}

TEST (ImageSamplingTests, Defaults_To_Clamped_Linear)
{
    const ImageSampling sampling;

    EXPECT_EQ (sampling.wrapX, ImageWrap::Clamp);
    EXPECT_EQ (sampling.wrapY, ImageWrap::Clamp);
    EXPECT_EQ (sampling.filter, ImageFilter::Linear);
}

TEST_F (GraphicsTest, Clip_Stroke_Reports_The_Stroke_Outline)
{
    Path path;
    path.addRectangle (10.0f, 10.0f, 50.0f, 40.0f);

    graphics->setClipStroke (path, StrokeType (4.0f));

    expectBoundsNear (graphics->getClipPath(), { 8.0f, 8.0f, 54.0f, 44.0f });
}

TEST_F (GraphicsTest, Clip_Stroke_Is_Scoped_By_Save_State)
{
    Path path;
    path.addRectangle (10.0f, 10.0f, 50.0f, 40.0f);

    {
        const auto state = graphics->saveState();
        graphics->setClipStroke (path, StrokeType (4.0f).withPosition (StrokePosition::Inside));
        EXPECT_FALSE (graphics->getClipPath().isEmpty());
    }

    EXPECT_TRUE (graphics->getClipPath().isEmpty());
}

TEST_F (GraphicsTest, Clip_Stroke_Handles_Every_Position_And_Empty_Paths)
{
    Path path;
    path.addEllipse (20.0f, 20.0f, 60.0f, 60.0f);

    for (auto position : { StrokePosition::Inside, StrokePosition::Center, StrokePosition::Outside })
    {
        const auto state = graphics->saveState();
        EXPECT_NO_THROW (graphics->setClipStroke (path, StrokeType (6.0f, StrokeJoin::Round).withPosition (position)));
        EXPECT_NO_THROW (graphics->fillRect (0.0f, 0.0f, 100.0f, 100.0f));
    }

    EXPECT_NO_THROW (graphics->setClipStroke (Path(), StrokeType (2.0f)));
}

TEST_F (GraphicsTest, Clip_Stroke_Outline_Follows_The_Position)
{
    Path path;
    path.addRectangle (10.0f, 10.0f, 50.0f, 40.0f);

    {
        const auto state = graphics->saveState();
        graphics->setClipStroke (path, StrokeType (4.0f).withPosition (StrokePosition::Inside));
        expectBoundsNear (graphics->getClipPath(), { 10.0f, 10.0f, 50.0f, 40.0f });
    }

    {
        const auto state = graphics->saveState();
        graphics->setClipStroke (path, StrokeType (4.0f).withPosition (StrokePosition::Outside));
        expectBoundsNear (graphics->getClipPath(), { 6.0f, 6.0f, 58.0f, 48.0f });
    }
}

TEST_F (GraphicsTest, Clip_Stroke_Uses_The_Current_Stroke_By_Default)
{
    Path path;
    path.addRectangle (10.0f, 10.0f, 50.0f, 40.0f);

    graphics->setStrokeWidth (4.0f);
    graphics->setStrokePosition (StrokePosition::Outside);
    graphics->setClipStroke (path);

    expectBoundsNear (graphics->getClipPath(), { 6.0f, 6.0f, 58.0f, 48.0f });
}

TEST_F (GraphicsTest, Clip_Path_Replaces_A_Stroke_Clip_In_Get_Clip_Path)
{
    Path path;
    path.addRectangle (10.0f, 10.0f, 50.0f, 40.0f);

    graphics->setClipStroke (path, StrokeType (4.0f));
    graphics->setClipPath (Rectangle<float> (20.0f, 20.0f, 10.0f, 10.0f));

    expectBoundsNear (graphics->getClipPath(), { 20.0f, 20.0f, 10.0f, 10.0f });
}

TEST_F (GraphicsTest, Drawing_Image_Meshes_Does_Not_Crash)
{
    const Image image (8, 8);
    auto mesh = ImageMesh::createGrid ({ 0.0f, 0.0f, 40.0f, 40.0f }, 3, 3);

    EXPECT_NO_THROW (graphics->drawImageMesh (image, mesh));

    mesh.setVertex (5, { 12.0f, 12.0f });
    EXPECT_NO_THROW (graphics->drawImageMesh (image, mesh, { ImageWrap::Repeat, ImageWrap::Repeat, ImageFilter::Nearest }));

    std::vector<ImageMeshInstance> instances (3);
    instances[1].transform = AffineTransform::translation (50.0f, 0.0f);
    instances[2].textureScale = { 0.5f, 0.5f };
    EXPECT_NO_THROW (graphics->drawImageMeshInstanced (image, mesh, instances));

    EXPECT_NO_THROW (graphics->drawImageMesh (image, ImageMesh()));
    EXPECT_NO_THROW (graphics->drawImageMeshInstanced (image, mesh, {}));
}

TEST_F (GraphicsTest, SaveState_Reuses_Slots_Without_Leaking_Gradients_Or_Colors)
{
    graphics->setFillColor (Colors::red);
    graphics->setStrokeColor (Colors::blue);
    graphics->setOpacity (0.8f);

    const ColorGradient fillGradient (Colors::white, 0.0f, 0.0f, Colors::black, 100.0f, 100.0f, ColorGradient::Linear);
    const ColorGradient strokeGradient (Colors::yellow, 0.0f, 0.0f, Colors::green, 50.0f, 50.0f, ColorGradient::Radial);

    {
        const auto outer = graphics->saveState();
        graphics->setFillColorGradient (fillGradient);
        graphics->setStrokeColorGradient (strokeGradient);
        graphics->setOpacity (0.5f);

        {
            const auto inner = graphics->saveState();
            graphics->setFillColor (Colors::cyan);
            EXPECT_EQ (graphics->getFillColor(), Colors::cyan);
            EXPECT_EQ (graphics->getStrokeColorGradient().getStartColor(), Colors::yellow);
            EXPECT_EQ (graphics->getStrokeColorGradient().getFinishColor(), Colors::green);
            EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.5f);
        }

        EXPECT_EQ (graphics->getFillColorGradient().getStartColor(), Colors::white);
        EXPECT_EQ (graphics->getFillColorGradient().getFinishColor(), Colors::black);
        EXPECT_EQ (graphics->getStrokeColorGradient().getStartColor(), Colors::yellow);
        EXPECT_EQ (graphics->getStrokeColorGradient().getFinishColor(), Colors::green);
        EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.5f);
    }

    EXPECT_EQ (graphics->getFillColor(), Colors::red);
    EXPECT_EQ (graphics->getStrokeColor(), Colors::blue);
    EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.8f);

    // Re-entering previously used stack slots inherits current base state cleanly.
    {
        const auto reused = graphics->saveState();
        EXPECT_EQ (graphics->getFillColor(), Colors::red);
        EXPECT_EQ (graphics->getStrokeColor(), Colors::blue);
        EXPECT_FLOAT_EQ (graphics->getOpacity(), 0.8f);
    }
}

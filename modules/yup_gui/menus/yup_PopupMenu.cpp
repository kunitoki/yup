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

namespace
{

//==============================================================================

static std::vector<PopupMenu::Ptr> activePopups;

constexpr float separatorHeight = 8.0f;
constexpr float defaultVerticalPadding = 4.0f;
constexpr float defaultItemHeight = 22.0f;
constexpr float defaultMenuWidth = 200.0f;

bool isNonInheritedPopupProperty (const Identifier& name)
{
    static const Identifier idProp ("id");
    static const Identifier visibleProp ("visible");
    static const Identifier xProp ("x");
    static const Identifier yProp ("y");
    static const Identifier widthProp ("width");
    static const Identifier heightProp ("height");
    static const Identifier boundsProp ("bounds");
    static const Identifier transformProp ("transform");
    static const Identifier filterStorageProp ("__styleFilter");

    return name == idProp
        || name == visibleProp
        || name == xProp
        || name == yProp
        || name == widthProp
        || name == heightProp
        || name == boundsProp
        || name == transformProp
        || name == filterStorageProp;
}

constexpr float horizontalTextPadding = 12.0f;
constexpr float tickedTextIndent = 8.0f;
constexpr float submenuArrowWidth = 24.0f;
constexpr float shortcutTextWidth = 80.0f;
constexpr float screenEdgePadding = 5.0f;
constexpr float dragScrollThreshold = 8.0f;

void removeActivePopup (PopupMenu* popupMenu)
{
    for (auto it = activePopups.begin(); it != activePopups.end();)
    {
        if (it->get() == popupMenu)
        {
            it = activePopups.erase (it);
        }
        else
        {
            ++it;
        }
    }
}

PopupMenu* findActivePopupAt (Point<float> globalPos)
{
    for (auto it = activePopups.rbegin(); it != activePopups.rend(); ++it)
    {
        auto* popupMenu = dynamic_cast<PopupMenu*> (it->get());
        if (popupMenu != nullptr && popupMenu->getScreenBounds().contains (globalPos))
            return popupMenu;
    }

    return nullptr;
}

bool isInsideAnyActivePopup (Point<float> globalPos)
{
    return findActivePopupAt (globalPos) != nullptr;
}

MouseEvent makePopupMouseEvent (const MouseEvent& event, PopupMenu& popupMenu, Point<float> globalPos)
{
    return event.withPosition (popupMenu.screenToLocal (globalPos))
        .withSourceComponent (&popupMenu);
}

void installGlobalMouseListener()
{
    static bool mouseListenerAdded = []
    {
        static struct GlobalMouseListener : MouseListener
        {
            void mouseDown (const MouseEvent& event) override
            {
                const auto globalPos = event.getScreenPosition();

                if (! isInsideAnyActivePopup (globalPos))
                {
                    if (! activePopups.empty())
                        PopupMenu::dismissAllPopups();

                    return;
                }

                // Walk the component hierarchy from the event source.
                // If any ancestor is a PopupMenu the click is inside a popup - don't dismiss.
                auto* comp = event.getSourceComponent();
                while (comp != nullptr)
                {
                    if (dynamic_cast<PopupMenu*> (comp) != nullptr)
                        return;
                    comp = comp->getParentComponent();
                }

                if (auto* popupMenu = findActivePopupAt (globalPos))
                {
                    popupMenu->mouseDown (makePopupMouseEvent (event, *popupMenu, globalPos));
                    return;
                }

                if (! activePopups.empty())
                    PopupMenu::dismissAllPopups();
            }

            void mouseMove (const MouseEvent& event) override
            {
                const auto globalPos = event.getScreenPosition();
                if (auto* popupMenu = findActivePopupAt (globalPos))
                {
                    YUP_MODULE_DBG (GUI_POPUPMENU, "GlobalMouseListener::mouseMove: dispatching to popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (popupMenu)) << " globalPos=" << globalPos.toString());
                    popupMenu->mouseMove (makePopupMouseEvent (event, *popupMenu, globalPos));
                }
            }
        } globalMouseListener {};

        Desktop::getInstance()->addGlobalMouseListener (&globalMouseListener);

        MessageManager::getInstance()->registerShutdownCallback ([]
        {
            PopupMenu::dismissAllPopups();
        });

        return true;
    }();
}

//==============================================================================

Point<int> calculatePositionAtPoint (Point<int> targetPoint, Size<int> menuSize, Justification alignment)
{
    Point<int> position = targetPoint;

    switch (alignment.getFlags())
    {
        default:
        case Justification::topLeft:
            // Menu's top-left at target point (default)
            break;

        case Justification::centerTop:
            position.setX (targetPoint.getX() - menuSize.getWidth() / 2);
            break;

        case Justification::topRight:
            position.setX (targetPoint.getX() - menuSize.getWidth());
            break;

        case Justification::centerLeft:
            position.setY (targetPoint.getY() - menuSize.getHeight() / 2);
            break;

        case Justification::center:
            position = targetPoint - (menuSize / 2).toPoint<int>();
            break;

        case Justification::centerRight:
            position.setX (targetPoint.getX() - menuSize.getWidth());
            position.setY (targetPoint.getY() - menuSize.getHeight() / 2);
            break;

        case Justification::bottomLeft:
            position.setY (targetPoint.getY() - menuSize.getHeight());
            break;

        case Justification::centerBottom:
            position.setX (targetPoint.getX() - menuSize.getWidth() / 2);
            position.setY (targetPoint.getY() - menuSize.getHeight());
            break;

        case Justification::bottomRight:
            position = targetPoint - menuSize.toPoint<int>();
            break;
    }

    return position;
}

//==============================================================================

Point<int> calculatePositionRelativeToArea (Rectangle<int> targetArea, Size<int> menuSize, PopupMenu::Placement placement)
{
    Point<int> position;

    // Handle special case first
    if (placement.side == PopupMenu::Side::centered)
    {
        return targetArea.getCenter() - (menuSize / 2).toPoint<int>();
    }

    // Set position based on side (primary axis)
    switch (placement.side)
    {
        case PopupMenu::Side::below:
            position.setY (targetArea.getBottom());
            break;

        case PopupMenu::Side::above:
            position.setY (targetArea.getY() - menuSize.getHeight());
            break;

        case PopupMenu::Side::toRight:
            position.setX (targetArea.getRight());
            break;

        case PopupMenu::Side::toLeft:
            position.setX (targetArea.getX() - menuSize.getWidth());
            break;

        default:
            break;
    }

    // Set alignment on perpendicular axis (secondary axis)
    if (placement.side == PopupMenu::Side::below || placement.side == PopupMenu::Side::above)
    {
        // For above/below: align horizontally
        if (placement.alignment == Justification::centerTop || placement.alignment == Justification::center || placement.alignment == Justification::centerBottom)
            position.setX (targetArea.getCenterX() - menuSize.getWidth() / 2);

        else if (placement.alignment == Justification::topRight || placement.alignment == Justification::centerRight || placement.alignment == Justification::bottomRight)
            position.setX (targetArea.getRight() - menuSize.getWidth());

        else // Default: left-aligned
            position.setX (targetArea.getX());
    }
    else if (placement.side == PopupMenu::Side::toLeft || placement.side == PopupMenu::Side::toRight)
    {
        // For left/right: align vertically
        if (placement.alignment == Justification::centerLeft || placement.alignment == Justification::center || placement.alignment == Justification::centerRight)
            position.setY (targetArea.getCenterY() - menuSize.getHeight() / 2);

        else if (placement.alignment == Justification::bottomLeft || placement.alignment == Justification::centerBottom || placement.alignment == Justification::bottomRight)
            position.setY (targetArea.getBottom() - menuSize.getHeight());

        else // Default: top-aligned
            position.setY (targetArea.getY());
    }

    return position;
}

//==============================================================================

Point<int> constrainPositionToAvailableArea (Point<int> desiredPosition,
                                             const Size<int>& menuSize,
                                             const Rectangle<int>& availableArea,
                                             const Rectangle<int>& targetArea)
{
    // Add padding to keep menu slightly away from screen edges
    auto constrainedArea = availableArea.reduced (static_cast<int> (screenEdgePadding));

    Point<int> position = desiredPosition;

    // Only make minimal adjustments to keep menu visible
    // Don't override the placement strategy, just nudge the menu if needed
    Rectangle<int> menuBounds (position, menuSize);

    // Horizontal constraint - only adjust if menu goes off screen
    if (menuBounds.getRight() > constrainedArea.getRight())
    {
        // Move left just enough to fit
        position.setX (constrainedArea.getRight() - menuSize.getWidth());
    }
    else if (menuBounds.getX() < constrainedArea.getX())
    {
        // Move right just enough to fit
        position.setX (constrainedArea.getX());
    }

    // Vertical constraint - only adjust if menu goes off screen
    if (menuBounds.getBottom() > constrainedArea.getBottom())
    {
        // Move up just enough to fit
        position.setY (constrainedArea.getBottom() - menuSize.getHeight());
    }
    else if (menuBounds.getY() < constrainedArea.getY())
    {
        // Move down just enough to fit
        position.setY (constrainedArea.getY());
    }

    return position;
}

float measureMenuTextWidth (const String& text, const Font& font)
{
    if (text.isEmpty())
        return 0.0f;

    auto styledText = StyledText();
    {
        auto modifier = styledText.startUpdate();
        modifier.setWrap (StyledText::noWrap);
        modifier.appendText (text, font);
    }

    return styledText.getComputedTextBounds().getWidth();
}

} // namespace

//==============================================================================

PopupMenu::Item::Item (const String& itemText, int itemID, bool isEnabled, bool isTicked)
    : text (itemText)
    , itemID (itemID)
    , isEnabled (isEnabled)
    , isTicked (isTicked)
{
}

PopupMenu::Item::Item (const String& itemText, PopupMenu::Ptr subMenu, bool isEnabled)
    : text (itemText)
    , isEnabled (isEnabled)
    , subMenu (std::move (subMenu))
{
}

PopupMenu::Item::Item (std::unique_ptr<Component> component, int itemID)
    : itemID (itemID)
    , customComponent (std::move (component))
{
}

PopupMenu::Item::~Item() = default;

bool PopupMenu::Item::isSeparator() const
{
    return text.isEmpty() && itemID == 0 && subMenu == nullptr && customComponent == nullptr;
}

bool PopupMenu::Item::isSubMenu() const
{
    return subMenu != nullptr;
}

bool PopupMenu::Item::isCustomComponent() const
{
    return customComponent != nullptr;
}

//==============================================================================

PopupMenu::Options::Options()
    : parentComponent (nullptr)
    , targetComponent (nullptr)
    , focusComponent (nullptr)
    , alignment (Justification::topLeft)
    , placement (Placement::below())
    , positioningMode (PositioningMode::atPoint)
    , dismissOnSelection (true)
    , dismissAllPopups (true)
{
}

PopupMenu::Options& PopupMenu::Options::withParentComponent (Component* parentComponent)
{
    this->parentComponent = parentComponent;
    return *this;
}

PopupMenu::Options& PopupMenu::Options::withPosition (Point<int> position, Justification alignment)
{
    this->positioningMode = PositioningMode::atPoint;
    this->targetPosition = position;
    this->alignment = alignment;
    return *this;
}

PopupMenu::Options& PopupMenu::Options::withPosition (Point<float> position, Justification alignment)
{
    return withPosition (position.to<int>(), alignment);
}

PopupMenu::Options& PopupMenu::Options::withTargetArea (Rectangle<int> area, Placement placement)
{
    this->positioningMode = PositioningMode::relativeToArea;
    this->targetArea = area;
    this->placement = placement;
    return *this;
}

PopupMenu::Options& PopupMenu::Options::withTargetArea (Rectangle<float> area, Placement placement)
{
    return withTargetArea (area.to<int>(), placement);
}

PopupMenu::Options& PopupMenu::Options::withRelativePosition (Component* component, Placement placement)
{
    this->positioningMode = PositioningMode::relativeToComponent;
    this->targetComponent = component;
    this->placement = placement;
    return *this;
}

PopupMenu::Options& PopupMenu::Options::withFocusComponent (Component* component)
{
    this->focusComponent = component;
    return *this;
}

PopupMenu::Options& PopupMenu::Options::withMinimumWidth (int minWidth)
{
    this->minWidth = minWidth;
    return *this;
}

PopupMenu::Options& PopupMenu::Options::withMaximumWidth (int maxWidth)
{
    this->maxWidth = maxWidth;
    return *this;
}

//==============================================================================

PopupMenu::PopupMenu (const Options& options)
    : options (options)
{
    setOpaque (false);
    setAlwaysOnTop (true);
    setWantsKeyboardFocus (true);
    setMouseCursor (MouseCursor::Hand);
}

PopupMenu::~PopupMenu()
{
    if (isVisible())
        dismiss();

    clearInheritedStyle();
    detachStyledPopup();
}

const ComponentTypeInfo& PopupMenu::getClassTypeInfo()
{
    const auto layoutNumber = [] (Identifier name, Identifier storageId, var defaultValue, String description)
    {
        return ComponentProperty {
            .name = std::move (name),
            .storageId = std::move (storageId),
            .type = ComponentProperty::Type::number,
            .defaultValue = std::move (defaultValue),
            .layoutEffect = ComponentProperty::LayoutEffect::own,
            .description = std::move (description)
        };
    };

    static const auto info = ComponentTypeBuilder<PopupMenu> (Identifier ("PopupMenu"))
                                 .color ("backgroundColor", Style::menuBackground, "The background color of the menu.")
                                 .color ("borderColor", Style::menuBorder, "The border color of the menu.")
                                 .color ("itemTextColor", Style::menuItemText, "The text color of enabled menu items.")
                                 .color ("itemTextDisabledColor", Style::menuItemTextDisabled, "The text color of disabled menu items.")
                                 .color ("itemBackgroundColor", Style::menuItemBackground, "The background color of menu items.")
                                 .color ("itemHighlightedBackgroundColor", Style::menuItemBackgroundHighlighted, "The background color of the highlighted menu item.")
                                 .color ("itemActiveSubmenuBackgroundColor", Style::menuItemBackgroundActiveSubmenu, "The background color of an item with an open submenu.")
                                 .number ("cornerRadius", Style::cornerRadiusId, 4.0, "The corner radius of the menu panel.")
                                 .number ("outlineWidth", Style::outlineWidthId, 1.0, "The border stroke width of the menu panel.")
                                 .number ("itemCornerRadius", Style::itemCornerRadiusId, 2.0, "The corner radius of item highlight rectangles.")
                                 .addProperty (layoutNumber ("itemHeight", Style::itemHeightId, defaultItemHeight, "The height of standard menu rows."))
                                 .addProperty (layoutNumber ("verticalPadding", Style::verticalPaddingId, defaultVerticalPadding, "The top and bottom inner padding of the menu."))
                                 .signal ("onItemSelected", &PopupMenu::onItemSelected, "Emitted when an item is selected.", { { "itemID", ComponentProperty::Type::integer } })
                                 .series ("itemBounds", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.bounds, [] (const Item& item, int) { return item.area; }); }, "The area of each item, empty for the ones scrolled out of the menu.")
                                 .series ("itemTexts", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.texts, [] (const Item& item, int) { return item.text; }); }, "The text of each item.")
                                 .series ("itemShortcuts", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.shortcuts, [] (const Item& item, int) { return item.shortcutKeyText; }); }, "The shortcut shown beside each item, empty for the ones without one.")
                                 .series ("itemColors", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.colors, [] (const Item& item, int) { return item.textColor.value_or (Color (0x00000000)); }); }, "The color each item asks for its text, transparent for the ones taking the color of the menu.")
                                 .series ("itemEnabled", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.enabled, [] (const Item& item, int) { return item.isEnabled; }); }, "Whether each item can be chosen.")
                                 .series ("itemTicked", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.ticked, [] (const Item& item, int) { return item.isTicked; }); }, "Whether each item is ticked.")
                                 .series ("itemHovered", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.hovered, [] (const Item& item, int) { return item.isHovered; }); }, "Whether each item is the one under the mouse pointer, or the one the keyboard moved to.")
                                 .series ("itemSeparator", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.separator, [] (const Item& item, int) { return item.isSeparator(); }); }, "Whether each item is a separator.")
                                 .series ("itemSubMenu", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.subMenu, [] (const Item& item, int) { return item.isSubMenu(); }); }, "Whether each item opens a menu of its own.")
                                 .series ("itemActive", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.active, [&m] (const Item&, int index) { return m.isItemShowingSubmenu (index); }); }, "Whether the menu of each item is open.")
                                 .series ("itemCustom", [] (const PopupMenu& m) { return m.readItems (m.itemSeries.custom, [] (const Item& item, int) { return item.isCustomComponent(); }); }, "Whether each item is a component of its own, which paints itself.")
                                 .readOnly ("needsScrolling", &PopupMenu::needsScrolling, false, "Whether the menu holds more items than it shows at once.")
                                 .readOnly ("canScrollUp", &PopupMenu::canScrollUp, false, "Whether there are items above the ones shown.")
                                 .readOnly ("canScrollDown", &PopupMenu::canScrollDown, false, "Whether there are items below the ones shown.")
                                 .readOnly ("scrollUpBounds", &PopupMenu::getScrollUpBounds, {}, "The area telling that there are items above the ones shown.")
                                 .readOnly ("scrollDownBounds", &PopupMenu::getScrollDownBounds, {}, "The area telling that there are items below the ones shown.")
                                 .build();

    return info;
}

//==============================================================================

PopupMenu::Ptr PopupMenu::create (const Options& options)
{
    return new PopupMenu (options);
}

//==============================================================================

void PopupMenu::dismissAllPopups()
{
    YUP_MODULE_DBG (GUI_POPUPMENU, "dismissAllPopups: count=" << activePopups.size());

    auto popupsToClose = std::exchange (activePopups, {});

    for (const auto& popup : popupsToClose)
    {
        if (auto* popupMenu = dynamic_cast<PopupMenu*> (popup.get()))
            popupMenu->dismiss();
    }
}

//==============================================================================

void PopupMenu::addItem (const String& text, int itemID, bool isEnabled, bool isTicked, const String& shortcutText)
{
    auto item = std::make_unique<Item> (text, itemID, isEnabled, isTicked);
    item->shortcutKeyText = shortcutText;
    items.push_back (std::move (item));
}

void PopupMenu::addSeparator()
{
    items.push_back (std::make_unique<Item>());
}

void PopupMenu::addSubMenu (const String& text, PopupMenu::Ptr subMenu, bool isEnabled)
{
    auto item = std::make_unique<Item> (text, std::move (subMenu), isEnabled);
    items.push_back (std::move (item));
}

void PopupMenu::addCustomItem (std::unique_ptr<Component> component, int itemID)
{
    auto item = std::make_unique<Item> (std::move (component), itemID);
    items.push_back (std::move (item));
}

//==============================================================================

int PopupMenu::getNumItems() const
{
    return static_cast<int> (items.size());
}

void PopupMenu::clear()
{
    items.clear();
}

//==============================================================================

void PopupMenu::setupMenuItems()
{
    const auto globalTheme = ApplicationTheme::getGlobalTheme();
    const auto defaultFont = globalTheme != nullptr ? globalTheme->getDefaultFont()
                                                    : Font();
    const auto& itemFont = defaultFont;
    const auto shortcutFont = defaultFont.withHeight (defaultFont.getHeight() - 1.0f);
    const bool anyItemIsTicked = isAnyItemTicked();

    const auto minimumWidth = static_cast<float> (jmax (0, options.minWidth.value_or (static_cast<int> (defaultMenuWidth))));
    const auto maximumWidth = static_cast<float> (jmax (static_cast<int> (minimumWidth),
                                                        options.maxWidth.value_or (std::numeric_limits<int>::max())));

    float width = minimumWidth;
    const auto padY = getResolvedVerticalPadding();
    const auto rowHeight = getResolvedItemHeight();

    // First pass: calculate total content height and determine width
    totalContentHeight = padY; // Top padding
    for (const auto& item : items)
    {
        if (item->isCustomComponent())
        {
            width = jmax (width, static_cast<float> (item->customComponent->getWidth()));
            totalContentHeight += item->customComponent->getHeight();
        }
        else
        {
            totalContentHeight += item->isSeparator() ? separatorHeight : rowHeight;

            if (! item->isSeparator())
            {
                auto itemWidth = horizontalTextPadding * 2.0f
                               + measureMenuTextWidth (item->text, itemFont);

                if (anyItemIsTicked)
                    itemWidth += tickedTextIndent;

                if (item->shortcutKeyText.isNotEmpty())
                    itemWidth += jmax (shortcutTextWidth,
                                       measureMenuTextWidth (item->shortcutKeyText, shortcutFont) + horizontalTextPadding);

                if (item->isSubMenu())
                    itemWidth += submenuArrowWidth;

                width = jmax (width, itemWidth);
            }
        }
    }
    totalContentHeight += padY; // Bottom padding
    width = jlimit (minimumWidth, maximumWidth, width);

    // Calculate available content height properly (without depending on current position)
    calculateAvailableHeight();

    // Determine if scrolling is needed
    showScrollIndicators = needsScrolling();

    // Initialize visible item range if not set
    if (visibleItemRange.isEmpty())
        visibleItemRange = Range<int> (0, 0);

    updateVisibleItemRange();

    const auto menuHeight = padY * 2.0f
                          + getVisibleItemsHeight()
                          + (showScrollIndicators ? scrollIndicatorHeight * 2.0f : 0.0f);
    setSize (static_cast<int> (std::ceil (width)),
             static_cast<int> (std::ceil (jmax (rowHeight, menuHeight))));

    // Remove all child components first
    for (auto& item : items)
    {
        if (item->isCustomComponent() && item->customComponent != nullptr)
            removeChildComponent (item->customComponent.get());
    }

    // Second pass: set up visible items only
    layoutVisibleItems (width);

    // Force a complete repaint to avoid rendering artifacts
    repaint();
}

//==============================================================================

void PopupMenu::positionMenu()
{
    auto menuSize = getSize().to<int>();
    Rectangle<int> targetArea;
    Rectangle<int> availableArea;

    // Determine coordinate system and available area
    if (options.parentComponent)
    {
        // Working in parent component's local coordinates
        availableArea = options.parentComponent->getLocalBounds().to<int>();
    }
    else
    {
        // Working in screen coordinates
        availableArea = Rectangle<int> (0, 0, 1920, 1080); // TODO: Move to magic
        if (auto* desktop = Desktop::getInstance())
        {
            Screen::Ptr screen;

            if (options.positioningMode == PositioningMode::atPoint)
                screen = desktop->getScreenContaining (options.targetPosition.to<float>());
            else if (options.positioningMode == PositioningMode::relativeToArea)
                screen = desktop->getScreenContaining (options.targetArea.to<float>());
            else if (options.positioningMode == PositioningMode::relativeToComponent && options.targetComponent)
                screen = desktop->getScreenContaining (options.targetComponent);

            if (screen == nullptr)
                screen = desktop->getScreenContaining (this);

            if (screen != nullptr)
                availableArea = screen->workArea;
        }
    }

    // Calculate position based on positioning mode
    Point<int> position;

    switch (options.positioningMode)
    {
        case PositioningMode::atPoint:
            position = calculatePositionAtPoint (options.targetPosition, menuSize, options.alignment);
            break;

        case PositioningMode::relativeToArea:
            targetArea = options.targetArea;
            position = calculatePositionRelativeToArea (targetArea, menuSize, options.placement);
            break;

        case PositioningMode::relativeToComponent:
            if (options.targetComponent)
            {
                // Get target component bounds in appropriate coordinate system
                if (options.parentComponent)
                {
                    // Check if target is a direct child of parent
                    if (options.targetComponent->getParentComponent() == options.parentComponent)
                    {
                        // Target is direct child - use its bounds directly
                        targetArea = options.targetComponent->getBounds().to<int>();
                    }
                    else
                    {
                        // Target is not a direct child - need coordinate conversion
                        // Transform target component's local bounds to parent component's coordinate space
                        targetArea = options.parentComponent->getLocalArea (options.targetComponent, options.targetComponent->getLocalBounds()).to<int>();
                    }
                }
                else
                {
                    // No parent component - use screen coordinates
                    targetArea = options.targetComponent->getScreenBounds().to<int>();
                }

                position = calculatePositionRelativeToArea (targetArea, menuSize, options.placement);
            }
            else
            {
                // Fallback to center of available area
                position = availableArea.getCenter() - Point<int> { menuSize.getWidth() / 2, menuSize.getHeight() / 2 };
            }
            break;
    }

    // Adjust position to fit within available area
    position = constrainPositionToAvailableArea (position, menuSize, availableArea, targetArea);

    setTopLeft (position);
}

//==============================================================================

int PopupMenu::getItemIndexAt (Point<float> position) const
{
    // Check if click is in scroll indicator areas
    if (showScrollIndicators)
    {
        if (getScrollUpBounds().contains (position) || getScrollDownBounds().contains (position))
            return -1; // Click was on scroll indicators
    }

    // Check visible items only
    for (int i = visibleItemRange.getStart(); i < jmin (visibleItemRange.getEnd(), static_cast<int> (items.size())); ++i)
    {
        const auto& item = *items[i];
        if (item.area.contains (position))
            return i;
    }

    return -1;
}

const PopupMenu::Item* PopupMenu::findTextItem (int itemIndex) const
{
    if (! isPositiveAndBelow (itemIndex, getNumItems()))
        return nullptr;

    const auto& item = *items[static_cast<size_t> (itemIndex)];

    return item.area.isEmpty() || item.isSeparator() || item.isCustomComponent() ? nullptr : std::addressof (item);
}

bool PopupMenu::isAnyItemTicked() const
{
    return std::any_of (items.begin(), items.end(), [] (const auto& item)
    {
        return item->isTicked;
    });
}

Rectangle<float> PopupMenu::getItemTextBounds (int itemIndex) const
{
    const auto* item = findTextItem (itemIndex);
    if (item == nullptr)
        return {};

    auto textBounds = item->area.reduced (horizontalTextPadding, 2.0f);

    if (isAnyItemTicked())
        textBounds = textBounds.withTrimmedLeft (tickedTextIndent);

    if (item->shortcutKeyText.isNotEmpty())
        textBounds = textBounds.withTrimmedRight (shortcutTextWidth);

    if (item->isSubMenu())
        textBounds = textBounds.withTrimmedRight (submenuArrowWidth);

    return textBounds;
}

Rectangle<float> PopupMenu::getItemTickBounds (int itemIndex) const
{
    const auto* item = findTextItem (itemIndex);
    if (item == nullptr || ! item->isTicked)
        return {};

    return Rectangle<float> (item->area.getX() + 4.0f, item->area.getCenterY() - 6.0f, 12.0f, 12.0f);
}

Rectangle<float> PopupMenu::getItemShortcutBounds (int itemIndex) const
{
    const auto* item = findTextItem (itemIndex);
    if (item == nullptr || item->shortcutKeyText.isEmpty())
        return {};

    return Rectangle<float> (item->area.getRight() - shortcutTextWidth, item->area.getY() + 2.0f, 75.0f, item->area.getHeight() - 2.0f);
}

Rectangle<float> PopupMenu::getItemArrowBounds (int itemIndex) const
{
    const auto* item = findTextItem (itemIndex);
    if (item == nullptr || ! item->isSubMenu())
        return {};

    const auto arrowHeight = jmin (12.0f, jmax (4.0f, item->area.getHeight() - 8.0f));

    return Rectangle<float> (item->area.getRight() - 16.0f, item->area.getCenterY() - arrowHeight * 0.5f, 8.0f, arrowHeight);
}

//==============================================================================

void PopupMenu::show (std::function<void (int)> callback)
{
    showCustom (options, false, std::move (callback));
}

//==============================================================================

void PopupMenu::showCustom (const Options& options, bool isSubmenu, std::function<void (int)> callback)
{
    YUP_MODULE_DBG (GUI_POPUPMENU, "showCustom: isSubmenu=" << (isSubmenu ? 1 : 0) << " isOnDesktop=" << (isOnDesktop() ? 1 : 0) << " numItems=" << getNumItems() << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

    if (! isSubmenu)
    {
        dismissAllPopups();
        parentMenu = nullptr;
    }

    clearInheritedStyle();
    detachStyledPopup();

    isBeingDismissed = false;
    this->options = options;
    menuCallback = std::move (callback);

    if (! isSubmenu)
        focusComponentToRestore = getFocusComponentForDismissal();

    if (isEmpty())
    {
        dismiss();
        return;
    }

    installGlobalMouseListener();

    // Inside a parent the menu has room around it for its drop shadow; a desktop window has none.
    setPaintMargin (options.parentComponent != nullptr ? shadowMargin : 0.0f);

    if (options.parentComponent)
    {
        // When we have a parent component, add as child to work in local coordinates
        if (getParentComponent() != options.parentComponent)
            options.parentComponent->addChildComponent (this);
    }
    else
    {
        // When we have no parent component, add to desktop to work in screen coordinates
        auto nativeOptions = ComponentNative::Options {}
                                 .withDecoration (false)
                                 .withResizableWindow (false)
                                 .withTemporaryWindow (true)
                                 .withMouseCapture (true);

        if (! isOnDesktop())
        {
            YUP_MODULE_DBG (GUI_POPUPMENU, "showCustom: adding to desktop [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
            addToDesktop (nativeOptions);
        }
    }

    applyPopupStyling (isSubmenu);

    removeActivePopup (this);
    activePopups.push_back (this);

    setupMenuItems();
    positionMenu();
    scrollTickedItemUnderMouse();

    setVisible (true);
    toFront (true);

    YUP_MODULE_DBG (GUI_POPUPMENU, "showCustom EXIT: visible=" << (isVisible() ? 1 : 0) << " size=" << getWidth() << "x" << getHeight() << " screenBounds=" << getScreenBounds().toString() << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
}

void PopupMenu::applyPopupStyling (bool isSubmenu)
{
    if (isSubmenu)
    {
        if (const auto* parent = getParentMenu())
            inheritFromParentMenu (*parent);

        return;
    }

    auto* context = options.targetComponent != nullptr ? options.targetComponent->findStyleContext() : nullptr;
    if (context == nullptr)
        context = findStyleContext();

    if (context != nullptr)
    {
        styledContextRoot = &context->getRoot();
        context->stylePopup (*this, options.targetComponent);
    }

    if (options.targetComponent != nullptr)
        inheritFromTarget (*options.targetComponent);
}

void PopupMenu::inheritFromTarget (const Component& source)
{
    if (getPalette() == nullptr && (getStyleState() == nullptr || getStyleState()->getStylePalette() == nullptr))
    {
        if (const auto* sourcePalette = source.findPalette())
        {
            setPalette (*sourcePalette);
            inheritedStyle.palette = true;
        }
    }

    for (const auto* storageId : { &Style::menuBackground,
                                   &Style::menuBorder,
                                   &Style::menuItemText,
                                   &Style::menuItemTextDisabled,
                                   &Style::menuItemBackground,
                                   &Style::menuItemBackgroundHighlighted,
                                   &Style::menuItemBackgroundActiveSubmenu,
                                   &Style::cornerRadiusId,
                                   &Style::outlineWidthId,
                                   &Style::itemCornerRadiusId,
                                   &Style::itemHeightId,
                                   &Style::verticalPaddingId })
    {
        if (getProperties().contains (*storageId))
            continue;

        if (getStyleState() != nullptr && getStyleState()->getStyleValue (*storageId) != nullptr)
            continue;

        const auto inherited = source.findPropertySource (*storageId);
        if (inherited.layer == PropertySource::Layer::explicitly || inherited.layer == PropertySource::Layer::styled)
        {
            setProperty (*storageId, inherited.value);
            inheritedStyle.properties.addIfNotAlreadyThere (*storageId);
        }
    }
}

void PopupMenu::inheritFromParentMenu (const PopupMenu& parent)
{
    if (getPalette() == nullptr)
    {
        if (const auto* parentPalette = parent.findPalette())
        {
            setPalette (*parentPalette);
            inheritedStyle.palette = true;
        }
    }

    const auto& parentProps = parent.getProperties();
    for (int i = 0; i < parentProps.size(); ++i)
    {
        const auto name = parentProps.getName (i);
        if (isNonInheritedPopupProperty (name) || getProperties().contains (name))
            continue;

        setProperty (name, *parentProps.getVarPointerAt (i));
        inheritedStyle.properties.addIfNotAlreadyThere (name);
    }

    if (const auto* parentState = parent.getStyleState())
    {
        auto copyStyledSet = [this, parentState] (const NamedValueSet& values)
        {
            for (int i = 0; i < values.size(); ++i)
            {
                const auto name = values.getName (i);
                if (isNonInheritedPopupProperty (name) || getProperties().contains (name))
                    continue;

                if (const auto* val = parentState->getStyleValue (name))
                {
                    setProperty (name, *val);
                    inheritedStyle.properties.addIfNotAlreadyThere (name);
                }
            }
        };

        copyStyledSet (parentState->getAnimatedValues());
        copyStyledSet (parentState->getComputedValues());
    }

    if (getStyle() == nullptr && parent.getStyle() != nullptr)
    {
        setStyle (parent.getStyle());
        inheritedStyle.style = true;
    }

    if (exactlyEqual (getOpacity(), 1.0f) && ! exactlyEqual (parent.getOpacity(), 1.0f))
    {
        inheritedStyle.previousOpacity = getOpacity();
        setOpacity (parent.getOpacity());
    }

    StyleContext::copyVisualStyle (parent, *this);
    inheritedStyle.visualStyle = true;

    if (getComponentEffect() == nullptr && parent.getComponentEffect() != nullptr)
    {
        setComponentEffect (parent.getComponentEffect());
        inheritedStyle.effect = true;
    }

    if (options.parentComponent != nullptr)
    {
        const auto ownMargin = getPaintMargin();
        const auto parentMargin = parent.getPaintMargin();
        setPaintMargin (jmax (ownMargin.getLeft(), parentMargin.getLeft()),
                        jmax (ownMargin.getTop(), parentMargin.getTop()),
                        jmax (ownMargin.getRight(), parentMargin.getRight()),
                        jmax (ownMargin.getBottom(), parentMargin.getBottom()));
    }
}

void PopupMenu::clearInheritedStyle()
{
    for (const auto& prop : inheritedStyle.properties)
        removeProperty (prop);

    if (inheritedStyle.previousOpacity.has_value())
        setOpacity (*inheritedStyle.previousOpacity);

    if (inheritedStyle.palette)
        setPalette (std::nullopt);

    if (inheritedStyle.style)
        setStyle (nullptr);

    if (inheritedStyle.effect)
        setComponentEffect (nullptr);

    if (inheritedStyle.visualStyle)
        StyleContext::clearVisualStyle (*this);

    inheritedStyle = {};
}

Component* PopupMenu::getStyleRoot() const noexcept
{
    const auto* menu = this;

    while (const auto* parent = menu->getParentMenu())
        menu = parent;

    return menu->styledContextRoot.get();
}

void PopupMenu::detachStyledPopup()
{
    if (auto* rootComp = styledContextRoot.get())
        if (auto* context = rootComp->getStyleContext())
            context->releaseSubtree (*this);

    styledContextRoot = nullptr;
}

void PopupMenu::refreshSubmenuStyle()
{
    if (currentSubmenu != nullptr && currentSubmenu->isVisible())
    {
        currentSubmenu->clearInheritedStyle();
        currentSubmenu->inheritFromParentMenu (*this);
        currentSubmenu->setupMenuItems();
        currentSubmenu->positionMenu();
        currentSubmenu->repaint();
        currentSubmenu->refreshSubmenuStyle();
    }
}

//==============================================================================

void PopupMenu::dismiss()
{
    dismiss (0);
}

void PopupMenu::dismiss (int itemID)
{
    if (isBeingDismissed)
        return;

    YUP_MODULE_DBG (GUI_POPUPMENU, "dismiss: itemID=" << itemID << " isOnDesktop=" << (isOnDesktop() ? 1 : 0) << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

    isBeingDismissed = true;

    hideSubmenus();

    setVisible (false);

    if (getParentComponent() == nullptr && isOnDesktop())
        removeFromDesktop();

    clearInheritedStyle();
    detachStyledPopup();
    parentMenu = nullptr;

    selectedItemIndex = -1;

    restoreFocusAfterDismissal();

    auto itemCallback = std::exchange (menuCallback, {});
    auto selectionCallback = onItemSelected;

    removeActivePopup (this);

    if (itemCallback != nullptr)
        itemCallback (itemID);

    if (selectionCallback != nullptr)
        selectionCallback (itemID);
}

//==============================================================================

bool PopupMenu::isBeingShown() const
{
    return isVisible() && ! isBeingDismissed;
}

//==============================================================================

Component* PopupMenu::getFocusComponentForDismissal() const
{
    if (options.focusComponent != nullptr)
        return options.focusComponent;

    auto* referenceComponent = options.targetComponent != nullptr ? options.targetComponent
                                                                  : options.parentComponent;
    if (referenceComponent == nullptr)
        return nullptr;

    if (auto* nativeComponent = referenceComponent->getNativeComponent())
        return nativeComponent->getFocusedComponent();

    return nullptr;
}

void PopupMenu::restoreFocusAfterDismissal()
{
    auto focusToRestore = std::exchange (focusComponentToRestore, {});
    if (focusToRestore == nullptr || focusToRestore == this)
        return;

    if (auto* nativeToRestore = focusToRestore->getNativeComponent())
        nativeToRestore->setFocusedComponent (focusToRestore.get());
}

//==============================================================================

void PopupMenu::layoutPropertyChanged()
{
    if (isVisible() && ! isBeingDismissed && ! items.empty())
    {
        setupMenuItems();
        positionMenu();
        repaint();
    }
}

float PopupMenu::getResolvedItemHeight() const
{
    return jmax (1.0f, findPropertyAs<float> ("itemHeight"));
}

float PopupMenu::getResolvedVerticalPadding() const
{
    return jmax (0.0f, findPropertyAs<float> ("verticalPadding"));
}

float PopupMenu::getItemHeight (const Item& item) const
{
    if (item.isCustomComponent())
        return item.customComponent->getHeight();

    return item.isSeparator() ? separatorHeight : getResolvedItemHeight();
}

void PopupMenu::paint (Graphics& g)
{
    auto style = getStyle();
    for (const auto* menu = getParentMenu(); style == nullptr && menu != nullptr; menu = menu->getParentMenu())
        style = menu->getStyle();

    if (style == nullptr)
        style = ApplicationTheme::findComponentStyle (*this);

    if (style != nullptr)
        style->paint (g, *ApplicationTheme::getGlobalTheme(), *this);
}

//==============================================================================

void PopupMenu::mouseDown (const MouseEvent& event)
{
    isDragScrolling = false;

    // Items act on release: a finger may be starting a drag, which must not flash the row under it
    if (! getLocalBounds().contains (event.getPosition()))
        dismiss();
}

void PopupMenu::mouseUp (const MouseEvent& event)
{
    // A release ending a drag picks nothing and keeps the menu, wherever the finger is
    if (std::exchange (isDragScrolling, false))
        return;

    if (! getLocalBounds().contains (event.getPosition()))
    {
        dismiss();
        return;
    }

    // Scrolls on release: the press can reach the menu twice, through the global listener too
    if (showScrollIndicators)
    {
        if (getScrollUpBounds().contains (event.getPosition()))
        {
            scrollUp();
            return;
        }

        if (getScrollDownBounds().contains (event.getPosition()))
        {
            scrollDown();
            return;
        }
    }

    auto itemIndex = getItemIndexAt (event.getPosition());
    if (! isPositiveAndBelow (itemIndex, getNumItems()))
        return;

    auto& item = *items[itemIndex];
    if (item.isSeparator() || ! item.isEnabled)
        return;

    if (item.isSubMenu())
    {
        setSelectedItemIndex (itemIndex, true);
        showSubmenu (itemIndex);
        return;
    }

    hideSubmenus();
    dismiss (item.itemID);
}

void PopupMenu::mouseDrag (const MouseEvent& event)
{
    // Only a finger drags the list, a mouse scrolls with the wheel and the arrows
    if (! event.isTouch() || ! needsScrolling())
        return;

    if (! isDragScrolling)
    {
        if (std::abs (event.getPosition().getY() - event.getLastMouseDownPosition().getY()) < dragScrollThreshold)
            return;

        isDragScrolling = true;
        dragAnchorY = event.getLastMouseDownPosition().getY();
        setSelectedItemIndex (-1, true);
    }

    dragScroll (event.getPosition().getY());
}

void PopupMenu::mouseMove (const MouseEvent& event)
{
    int itemIndex = getItemIndexAt (event.getPosition());

    if (itemIndex >= 0 && isItemSelectable (itemIndex))
    {
        YUP_MODULE_DBG (GUI_POPUPMENU, "mouseMove: itemIndex=" << itemIndex << " (" << items[itemIndex]->text << ") [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

        // Set selection on hover for selectable items
        setSelectedItemIndex (itemIndex, true);

        // Show submenu if it's a submenu item, but don't set selection on the submenu
        auto& item = *items[itemIndex];
        if (item.isSubMenu() && item.isEnabled)
        {
            showSubmenu (itemIndex);

            // Submenu opened via hover should have no initial selection
            if (currentSubmenu)
            {
                currentSubmenu->selectedItemIndex = -1;
                currentSubmenu->repaint();
            }
        }
    }
    else if (itemIndex < 0)
    {
        YUP_MODULE_DBG (GUI_POPUPMENU, "mouseMove: itemIndex=" << itemIndex << " (no item) [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

        // Mouse is not over any item, clear selection
        setSelectedItemIndex (-1, true);
    }
}

void PopupMenu::mouseEnter (const MouseEvent& event)
{
    // A finger enters right before pressing, it has no hover to show
    if (event.isTouch())
        return;

    int itemIndex = getItemIndexAt (event.getPosition());
    YUP_MODULE_DBG (GUI_POPUPMENU, "mouseEnter: itemIndex=" << itemIndex << " hasVisibleSubmenu=" << (hasVisibleSubmenu() ? 1 : 0) << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

    if (itemIndex >= 0 && isItemSelectable (itemIndex))
    {
        setSelectedItemIndex (itemIndex, true);
    }
}

void PopupMenu::mouseExit (const MouseEvent& event)
{
    YUP_MODULE_DBG (GUI_POPUPMENU, "mouseExit: hasVisibleSubmenu=" << (hasVisibleSubmenu() ? 1 : 0) << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

    // Don't clear the hover if we're showing a submenu - the mouse likely
    // "left" due to a submenu window appearing on top, not because the user
    // intentionally moved away. updateSubmenuVisibility keeps submenus open.
    if (hasVisibleSubmenu())
        return;

    setSelectedItemIndex (-1, true);
}

bool PopupMenu::mouseWheel (const MouseEvent& event, const MouseWheelData& wheel)
{
    ignoreUnused (event);

    if (! needsScrolling())
        return false;

    auto deltaY = wheel.getDeltaY();

    if (deltaY > 0)
    {
        const auto canScroll = canScrollUp();
        scrollUp();
        return canScroll;
    }
    else if (deltaY < 0)
    {
        const auto canScroll = canScrollDown();
        scrollDown();
        return canScroll;
    }

    return false;
}

bool PopupMenu::keyDown (const KeyPress& key, const Point<float>& position)
{
    auto keyCode = key.getKey();

    if (keyCode == KeyPress::escapeKey)
        dismissAllPopups();

    else if (keyCode == KeyPress::upKey)
        navigateUp();

    else if (keyCode == KeyPress::downKey)
        navigateDown();

    else if (keyCode == KeyPress::leftKey)
        navigateLeft();

    else if (keyCode == KeyPress::rightKey)
        navigateRight();

    else if (keyCode == KeyPress::enterKey)
        selectCurrentItem();

    return true;
}

//==============================================================================
// Submenu functionality

void PopupMenu::showSubmenu (int itemIndex)
{
    YUP_MODULE_DBG (GUI_POPUPMENU, "showSubmenu ENTER: itemIndex=" << itemIndex << " currentSubmenuItemIndex=" << submenuItemIndex << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

    if (! canShowSubmenu (itemIndex))
    {
        YUP_MODULE_DBG (GUI_POPUPMENU, "showSubmenu EXIT: canShowSubmenu=false [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
        return;
    }

    auto& item = *items[itemIndex];

    // If we're already showing this submenu, no need to do anything
    if (isAlreadyShowingSubmenu (itemIndex, item))
    {
        YUP_MODULE_DBG (GUI_POPUPMENU, "showSubmenu EXIT: alreadyShowing [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
        return;
    }

    // Hide current submenu if different item
    if (submenuItemIndex != itemIndex)
    {
        YUP_MODULE_DBG (GUI_POPUPMENU, "showSubmenu: hiding previous submenu (prev=" << submenuItemIndex << ") [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
        hideSubmenus();
    }

    isShowingSubmenu = true;
    submenuItemIndex = itemIndex;
    currentSubmenu = item.subMenu;

    if (! currentSubmenu)
        return;

    currentSubmenu->parentMenu = this;

    // Reset the submenu's state before showing to ensure clean positioning
    currentSubmenu->resetInternalState();

    // Configure submenu options
    auto submenuOptions = prepareSubmenuOptions (currentSubmenu);

    // Position the submenu
    positionSubmenu (submenuOptions);

    currentSubmenu->showCustom (submenuOptions, true, [parent = WeakReference<Component> (this)] (int selectedID)
    {
        auto* menu = static_cast<PopupMenu*> (parent.get());
        if (menu == nullptr)
            return;

        YUP_MODULE_DBG (GUI_POPUPMENU, "showSubmenu callback: selectedID=" << selectedID << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (menu)) << "]");

        menu->isShowingSubmenu = false;

        if (selectedID != 0)
            menu->dismiss (selectedID);
    });

    YUP_MODULE_DBG (GUI_POPUPMENU, "showSubmenu EXIT: submenu visible=" << (currentSubmenu->isVisible() ? 1 : 0) << " submenu popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (currentSubmenu.get())) << " screenBounds=" << currentSubmenu->getScreenBounds().toString() << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

    // Repaint to show active submenu highlight
    repaint();
}

bool PopupMenu::canShowSubmenu (int itemIndex) const
{
    if (! isPositiveAndBelow (itemIndex, getNumItems()))
        return false;

    auto& item = *items[itemIndex];
    return item.isSubMenu() && item.subMenu != nullptr;
}

bool PopupMenu::isAlreadyShowingSubmenu (int itemIndex, const Item& item) const
{
    return submenuItemIndex == itemIndex
        && currentSubmenu
        && currentSubmenu == item.subMenu
        && (currentSubmenu->isVisible() || isShowingSubmenu);
}

void PopupMenu::positionSubmenu (Options& submenuOptions)
{
    if (submenuItemIndex < 0 || ! isPositiveAndBelow (submenuItemIndex, getNumItems()))
        return;

    auto& item = *items[submenuItemIndex];
    auto itemBounds = item.area;
    auto placement = calculateSubmenuPlacement (itemBounds, submenuOptions);

    applySubmenuPlacement (submenuOptions, itemBounds, placement);
}

PopupMenu::Options PopupMenu::prepareSubmenuOptions (PopupMenu::Ptr submenu)
{
    Options submenuOptions = submenu->getOptions();
    submenuOptions.parentComponent = options.parentComponent;
    return submenuOptions;
}

PopupMenu::Placement PopupMenu::calculateSubmenuPlacement (Rectangle<float> itemBounds, const Options& submenuOptions)
{
    // Calculate available space to determine best positioning
    Rectangle<float> availableArea;
    Rectangle<float> menuBounds;

    if (options.parentComponent)
    {
        availableArea = options.parentComponent->getLocalBounds().to<float>();
        menuBounds = getBounds().to<float>();
    }
    else
    {
        availableArea = Rectangle<float> (0, 0, 1920, 1080); // TODO: move to magic
        if (auto* desktop = Desktop::getInstance())
        {
            Screen::Ptr screen = desktop->getScreenContaining (getScreenBounds().to<float>());
            if (screen == nullptr)
                screen = desktop->getPrimaryScreen();
            if (screen != nullptr)
                availableArea = screen->workArea.to<float>();
        }
        menuBounds = getScreenBounds().to<float>();
    }

    // Calculate space available on right and left sides
    auto rightSpaceAvailable = availableArea.getRight() - menuBounds.getRight();
    auto leftSpaceAvailable = menuBounds.getX() - availableArea.getX();

    // Assume submenu needs at least 150 pixels width (reasonable minimum)
    const int minSubmenuWidth = submenuOptions.minWidth.value_or (150); // TODO: Move to Style properties
    bool useRightSide = rightSpaceAvailable >= minSubmenuWidth;

    // If right side doesn't have enough space, try left side
    if (! useRightSide && leftSpaceAvailable >= minSubmenuWidth)
        useRightSide = false;
    else if (! useRightSide)
        useRightSide = true; // Default to right even if cramped

    return useRightSide ? Placement::toRight (Justification::topLeft) : Placement::toLeft (Justification::topRight);
}

void PopupMenu::applySubmenuPlacement (Options& submenuOptions, Rectangle<float> itemBounds, Placement placement)
{
    if (options.parentComponent)
    {
        // Position relative to parent component - need to transform coordinates properly
        auto menuPosInParent = getTopLeft().to<float>(); // This menu's position within parent
        auto itemBoundsInParent = itemBounds.translated (menuPosInParent);

        submenuOptions.withTargetArea (itemBoundsInParent, placement);
    }
    else
    {
        // Use screen coordinates when no parent
        Point<float> anchorPoint;
        if (placement.side == Side::toRight)
            anchorPoint = getScreenBounds().getTopLeft().to<float>() + itemBounds.getTopRight();
        else
            anchorPoint = getScreenBounds().getTopLeft().to<float>() + itemBounds.getTopLeft();

        submenuOptions.withTargetArea (Rectangle<float> (anchorPoint.getX(), anchorPoint.getY(), 1, itemBounds.getHeight()), placement);
    }
}

void PopupMenu::hideSubmenus()
{
    if (currentSubmenu)
    {
        YUP_MODULE_DBG (GUI_POPUPMENU, "hideSubmenus: dismissing submenu popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (currentSubmenu.get())) << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
        cleanupSubmenu (currentSubmenu);

        currentSubmenu = nullptr;
        submenuItemIndex = -1;
        isShowingSubmenu = false;
    }

    takeKeyboardFocus();

    repaint();
}

void PopupMenu::cleanupSubmenu (PopupMenu::Ptr submenu)
{
    if (! submenu)
        return;

    submenu->hideSubmenus();
    submenu->setVisible (false);

    removeActivePopup (submenu.get());

    if (submenu->getParentComponent())
    {
        submenu->getParentComponent()->removeChildComponent (submenu.get());
    }
    else if (submenu->isOnDesktop())
    {
        submenu->removeFromDesktop();
    }

    submenu->clearInheritedStyle();
    submenu->detachStyledPopup();
    submenu->parentMenu = nullptr;
    submenu->resetInternalState();
}

void PopupMenu::resetInternalState()
{
    hideSubmenus();

    // Reset flags that might prevent re-showing
    isBeingDismissed = false;
    setSelectedItemIndex (-1, false);

    // Reset scrolling state for scrollable menus
    visibleItemRange = Range<int> (0, 0);

    // Clear any callback that might interfere
    menuCallback = nullptr;
}

bool PopupMenu::hasVisibleSubmenu() const
{
    return currentSubmenu != nullptr && currentSubmenu->isVisible();
}

bool PopupMenu::isItemShowingSubmenu (int itemIndex) const
{
    return hasVisibleSubmenu() && submenuItemIndex == itemIndex;
}

bool PopupMenu::submenuContains (const Point<float>& position) const
{
    if (! hasVisibleSubmenu())
        return false;

    return currentSubmenu->getScreenBounds().contains (position);
}

void PopupMenu::updateSubmenuVisibility (int hoveredItemIndex)
{
    if (isPositiveAndBelow (hoveredItemIndex, getNumItems()))
    {
        auto& item = *items[hoveredItemIndex];
        if (item.isSubMenu() && item.isEnabled)
        {
            if (submenuItemIndex == hoveredItemIndex && hasVisibleSubmenu())
            {
                YUP_MODULE_DBG (GUI_POPUPMENU, "updateSubmenuVisibility: already showing submenu for itemIndex=" << hoveredItemIndex << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
                return;
            }

            YUP_MODULE_DBG (GUI_POPUPMENU, "updateSubmenuVisibility: showing submenu for itemIndex=" << hoveredItemIndex << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
            showSubmenu (hoveredItemIndex);
        }
        else
        {
            if (hasVisibleSubmenu())
            {
                YUP_MODULE_DBG (GUI_POPUPMENU, "updateSubmenuVisibility: hiding submenu (hovered non-submenu itemIndex=" << hoveredItemIndex << ") [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
                hideSubmenus();
            }
        }

        return;
    }

    if (hasVisibleSubmenu() && hoveredItemIndex >= 0 && submenuItemIndex != hoveredItemIndex)
    {
        if (isPositiveAndBelow (hoveredItemIndex, getNumItems()))
        {
            auto& newItem = *items[hoveredItemIndex];
            if (newItem.isSubMenu() && newItem.isEnabled)
            {
                YUP_MODULE_DBG (GUI_POPUPMENU, "updateSubmenuVisibility: switching submenu to itemIndex=" << hoveredItemIndex << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
                showSubmenu (hoveredItemIndex);
                return;
            }
            else
            {
                YUP_MODULE_DBG (GUI_POPUPMENU, "updateSubmenuVisibility: hiding submenu (hovered non-submenu itemIndex=" << hoveredItemIndex << ") [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
                hideSubmenus();
                return;
            }
        }
    }
}

//==============================================================================

void PopupMenu::selectCurrentItem()
{
    int currentIndex = getSelectedItemIndex();
    if (currentIndex < 0 || currentIndex >= static_cast<int> (items.size()))
        return;

    auto& item = *items[currentIndex];

    if (item.isEnabled && ! item.isSeparator())
    {
        if (item.isSubMenu())
        {
            if (! isItemShowingSubmenu (currentIndex))
            {
                showSubmenu (currentIndex);
                if (currentSubmenu)
                    currentSubmenu->parentMenu = this;
            }
        }
        else
        {
            dismiss (item.itemID);
        }
    }
}

void PopupMenu::setSelectedItemIndex (int index, bool fromMouse)
{
    if (selectedItemIndex == index)
    {
        YUP_MODULE_DBG (GUI_POPUPMENU, "setSelectedItemIndex: unchanged index=" << index << " fromMouse=" << (fromMouse ? 1 : 0) << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");
        if (fromMouse)
            updateSubmenuVisibility (index);

        return;
    }

    if (selectedItemIndex >= 0 && selectedItemIndex < static_cast<int> (items.size()))
        items[selectedItemIndex]->isHovered = false;

    selectedItemIndex = index;

    if (selectedItemIndex >= 0 && selectedItemIndex < static_cast<int> (items.size()))
        items[selectedItemIndex]->isHovered = true;

    YUP_MODULE_DBG (GUI_POPUPMENU, "setSelectedItemIndex: index=" << index << " fromMouse=" << (fromMouse ? 1 : 0) << " [popup=" << String::toHexString (reinterpret_cast<pointer_sized_uint> (this)) << "]");

    if (fromMouse)
        updateSubmenuVisibility (index);

    repaint();
}

bool PopupMenu::isItemSelectable (int index) const
{
    if (index < 0 || index >= static_cast<int> (items.size()))
        return false;

    const auto& item = *items[index];
    return item.isEnabled && ! item.isSeparator();
}

int PopupMenu::getSelectedItemIndex() const
{
    return selectedItemIndex;
}

int PopupMenu::getFirstSelectableItemIndex() const
{
    for (int i = 0; i < static_cast<int> (items.size()); ++i)
    {
        if (isItemSelectable (i))
            return i;
    }

    return -1;
}

int PopupMenu::getLastSelectableItemIndex() const
{
    for (int i = static_cast<int> (items.size()) - 1; i >= 0; --i)
    {
        if (isItemSelectable (i))
            return i;
    }

    return -1;
}

int PopupMenu::getNextSelectableItemIndex (int currentIndex, bool forward) const
{
    if (items.empty())
        return -1;

    int itemCount = static_cast<int> (items.size());

    if (currentIndex < 0)
        return forward ? getFirstSelectableItemIndex() : getLastSelectableItemIndex();

    const int step = forward ? 1 : -1;
    int nextIndex = currentIndex + step;

    // Wrap around
    if (nextIndex >= itemCount)
        nextIndex = 0;
    else if (nextIndex < 0)
        nextIndex = itemCount - 1;

    // Find the next selectable item
    const int startIndex = nextIndex;

    do
    {
        if (isItemSelectable (nextIndex))
            return nextIndex;

        nextIndex += step;
        if (nextIndex >= itemCount)
            nextIndex = 0;
        else if (nextIndex < 0)
            nextIndex = itemCount - 1;

    } while (nextIndex != startIndex);

    return -1; // No selectable items found
}

int PopupMenu::getNextSelectableItemIndex (int currentIndex) const
{
    return getNextSelectableItemIndex (currentIndex, true);
}

int PopupMenu::getPreviousSelectableItemIndex (int currentIndex) const
{
    if (items.empty() || currentIndex < 0)
        return -1;

    int itemCount = static_cast<int> (items.size());

    // Start from the previous item
    for (int i = currentIndex - 1; i >= 0; --i)
    {
        if (isItemSelectable (i))
            return i;
    }

    // Wrap around to the end
    for (int i = itemCount - 1; i > currentIndex; --i)
    {
        if (isItemSelectable (i))
            return i;
    }

    return -1; // No selectable items found
}

//==============================================================================

void PopupMenu::calculateAvailableHeight()
{
    const auto minimumMenuHeight = getResolvedItemHeight() + (getResolvedVerticalPadding() * 2.0f);

    if (options.parentComponent)
    {
        const auto parentBounds = options.parentComponent->getLocalBounds().to<float>();
        availableContentHeight = jmax (minimumMenuHeight, parentBounds.getHeight() - (screenEdgePadding * 2.0f));
        return;
    }

    // Use screen bounds
    if (auto* desktop = Desktop::getInstance())
    {
        Screen::Ptr screen;

        if (options.positioningMode == PositioningMode::atPoint)
            screen = desktop->getScreenContaining (options.targetPosition.to<float>());
        else if (options.positioningMode == PositioningMode::relativeToArea)
            screen = desktop->getScreenContaining (options.targetArea.to<float>());
        else if (options.positioningMode == PositioningMode::relativeToComponent && options.targetComponent)
            screen = desktop->getScreenContaining (options.targetComponent);

        if (screen == nullptr)
            screen = desktop->getPrimaryScreen();

        if (screen != nullptr)
            availableContentHeight = jmax (minimumMenuHeight, screen->workArea.getHeight() - (screenEdgePadding * 2.0f));
        else
            availableContentHeight = 800.0f; // Fallback

        return;
    }

    availableContentHeight = 800.0f; // Fallback
}

void PopupMenu::layoutVisibleItems (float width)
{
    // Clear all item areas first to prevent rendering artifacts
    for (auto& item : items)
    {
        item->area = Rectangle<float>();
    }

    float currentY = getResolvedVerticalPadding();
    if (showScrollIndicators)
        currentY += scrollIndicatorHeight; // Space for up arrow

    for (int i = visibleItemRange.getStart(); i < visibleItemRange.getEnd() && i < static_cast<int> (items.size()); ++i)
    {
        auto& item = *items[i];

        if (item.isCustomComponent())
        {
            // Custom component
            const float componentHeight = item.customComponent->getHeight();
            item.area = Rectangle<float> (0.0f, currentY, width, componentHeight);
            item.customComponent->setBounds (item.area);
            addAndMakeVisible (item.customComponent.get());
            currentY += componentHeight;
        }
        else
        {
            // Regular text item or separator
            const auto height = getItemHeight (item);
            item.area = Rectangle<float> (0.0f, currentY, width, height);
            currentY += height;
        }
    }
}

void PopupMenu::updateScrolling()
{
    // This method is now simplified - it just updates the visible range
    // The available height calculation is done separately in calculateAvailableHeight()
    showScrollIndicators = needsScrolling();
    updateVisibleItemRange();
}

void PopupMenu::updateVisibleItemRange()
{
    if (! needsScrolling())
    {
        // All items are visible
        visibleItemRange = Range<int> (0, static_cast<int> (items.size()));
        return;
    }

    float availableHeight = availableContentHeight;
    if (showScrollIndicators)
        availableHeight -= 2 * scrollIndicatorHeight;

    availableHeight -= 2.0f * getResolvedVerticalPadding(); // Top and bottom padding

    // Get the current start index (preserve it if already set correctly)
    int startIndex = visibleItemRange.getStart();

    // Ensure start index is valid
    startIndex = jlimit (0, jmax (0, static_cast<int> (items.size()) - 1), startIndex);

    // Calculate visible item count by iterating through items starting from startIndex
    int visibleCount = 0;
    float usedHeight = 0.0f;

    for (int i = startIndex; i < static_cast<int> (items.size()); ++i)
    {
        const auto itemHeightToAdd = getItemHeight (*items[i]);

        if (usedHeight + itemHeightToAdd > availableHeight)
            break;

        usedHeight += itemHeightToAdd;
        visibleCount++;
    }

    // Ensure we show at least one item
    if (visibleCount == 0 && startIndex < static_cast<int> (items.size()))
        visibleCount = 1;

    while (startIndex > 0)
    {
        const auto previousItemHeight = getItemHeight (*items[startIndex - 1]);
        if (usedHeight + previousItemHeight > availableHeight)
            break;

        --startIndex;
        ++visibleCount;
        usedHeight += previousItemHeight;
    }

    visibleItemRange = Range<int> (startIndex, startIndex + visibleCount);
}

float PopupMenu::getVisibleItemsHeight() const
{
    float height = 0.0f;

    for (int i = visibleItemRange.getStart(); i < visibleItemRange.getEnd() && i < static_cast<int> (items.size()); ++i)
        height += getItemHeight (*items[i]);

    return height;
}

void PopupMenu::applyVisibleItemRange()
{
    // Recalculate the end based on available space
    updateVisibleItemRange();

    // Re-layout visible items using the exact height of the visible rows.
    const auto menuHeight = getResolvedVerticalPadding() * 2.0f
                          + getVisibleItemsHeight()
                          + (showScrollIndicators ? scrollIndicatorHeight * 2.0f : 0.0f);
    setSize (getWidth(), static_cast<int> (std::ceil (jmax (getResolvedItemHeight(), menuHeight))));
    layoutVisibleItems (getWidth());

    // Repaint to update the display
    repaint();
}

void PopupMenu::scrollTickedItemUnderMouse()
{
    if (! needsScrolling())
        return;

    const auto ticked = std::find_if (items.begin(), items.end(), [] (const auto& item)
    {
        return item->isTicked && ! item->isSeparator();
    });

    if (ticked == items.end())
        return;

    const auto tickedIndex = static_cast<int> (std::distance (items.begin(), ticked));
    const auto tickedHalfHeight = getItemHeight (**ticked) * 0.5f;
    const auto firstRowY = getResolvedVerticalPadding() + scrollIndicatorHeight;

    auto mouseY = firstRowY;
    if (auto* desktop = Desktop::getInstance())
        mouseY = screenToLocal (desktop->getCurrentMouseLocation()).getY();

    // Every scroll offset showing the ticked row is a candidate, the closest one to the mouse wins
    auto bestStart = 0;
    auto bestDistance = std::numeric_limits<float>::max();

    for (int start = 0; start <= tickedIndex; ++start)
    {
        visibleItemRange = Range<int> (start, start);
        updateVisibleItemRange();

        if (! visibleItemRange.contains (tickedIndex))
            continue;

        auto rowY = firstRowY;
        for (int i = visibleItemRange.getStart(); i < tickedIndex; ++i)
            rowY += getItemHeight (*items[static_cast<std::size_t> (i)]);

        const auto distance = std::abs (rowY + tickedHalfHeight - mouseY);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestStart = visibleItemRange.getStart();
        }
    }

    visibleItemRange = Range<int> (bestStart, bestStart);
    applyVisibleItemRange();
    positionMenu();
}

void PopupMenu::scrollUp()
{
    if (canScrollUp())
    {
        // Update the visible range start
        int newStart = jmax (0, visibleItemRange.getStart() - scrollSpeed);
        visibleItemRange = Range<int> (newStart, newStart);

        applyVisibleItemRange();
    }
}

void PopupMenu::scrollDown()
{
    if (canScrollDown())
    {
        // Update the visible range start
        int newStart = jmin (static_cast<int> (items.size()) - 1, visibleItemRange.getStart() + scrollSpeed);
        visibleItemRange = Range<int> (newStart, newStart);

        applyVisibleItemRange();
    }
}

void PopupMenu::dragScroll (float y)
{
    // Scrolls a row each time the finger travels its height, the anchor follows the scrolled rows
    for (;;)
    {
        const auto delta = y - dragAnchorY;

        if (delta > 0.0f && canScrollUp())
        {
            const auto rowHeight = jmax (1.0f, getItemHeight (*items[static_cast<size_t> (visibleItemRange.getStart() - 1)]));
            if (delta < rowHeight)
                return;

            scrollUp();
            dragAnchorY += rowHeight;
        }
        else if (delta < 0.0f && canScrollDown())
        {
            const auto rowHeight = jmax (1.0f, getItemHeight (*items[static_cast<size_t> (visibleItemRange.getStart())]));
            if (-delta < rowHeight)
                return;

            scrollDown();
            dragAnchorY -= rowHeight;
        }
        else
        {
            // Past either end, scrolling back starts as soon as the finger turns around
            dragAnchorY = y;
            return;
        }
    }
}

bool PopupMenu::canScrollUp() const
{
    return visibleItemRange.getStart() > 0;
}

bool PopupMenu::canScrollDown() const
{
    return visibleItemRange.getEnd() < static_cast<int> (items.size());
}

int PopupMenu::getVisibleItemCount() const
{
    return jmax (0, visibleItemRange.getLength());
}

bool PopupMenu::needsScrolling() const
{
    return totalContentHeight > availableContentHeight;
}

Rectangle<float> PopupMenu::getMenuContentBounds() const
{
    auto bounds = getLocalBounds().to<float>();

    if (showScrollIndicators)
    {
        bounds.removeFromTop (scrollIndicatorHeight);
        bounds.removeFromBottom (scrollIndicatorHeight);
    }

    return bounds;
}

Rectangle<float> PopupMenu::getScrollUpBounds() const
{
    if (! showScrollIndicators)
        return {};

    auto bounds = getLocalBounds().to<float>();
    return bounds.removeFromTop (scrollIndicatorHeight);
}

Rectangle<float> PopupMenu::getScrollDownBounds() const
{
    if (! showScrollIndicators)
        return {};

    auto bounds = getLocalBounds().to<float>();
    return bounds.removeFromBottom (scrollIndicatorHeight);
}

//==============================================================================
// Keyboard navigation

void PopupMenu::navigateUp()
{
    int currentIndex = getSelectedItemIndex();
    if (currentIndex == -1)
    {
        // No current selection, select the last selectable item
        int lastIndex = getLastSelectableItemIndex();
        if (lastIndex < 0)
            return;

        setSelectedItemIndex (lastIndex, false);

        // Ensure the selected item is visible by scrolling if needed
        if (needsScrolling() && lastIndex < visibleItemRange.getStart())
        {
            while (lastIndex < visibleItemRange.getStart() && canScrollUp())
                scrollUp();
        }
    }
    else
    {
        // Move to previous selectable item
        int newIndex = getPreviousSelectableItemIndex (currentIndex);
        if (newIndex < 0)
            return;

        setSelectedItemIndex (newIndex, false);

        // Ensure the selected item is visible by scrolling if needed
        if (needsScrolling() && newIndex < visibleItemRange.getStart())
        {
            while (newIndex < visibleItemRange.getStart() && canScrollUp())
                scrollUp();
        }
    }
}

void PopupMenu::navigateDown()
{
    int currentIndex = getSelectedItemIndex();
    if (currentIndex == -1)
    {
        // No current selection, select the first selectable item
        int firstIndex = getFirstSelectableItemIndex();
        if (firstIndex < 0)
            return;

        setSelectedItemIndex (firstIndex, false);

        // Ensure the selected item is visible by scrolling if needed
        if (needsScrolling() && firstIndex >= visibleItemRange.getEnd())
        {
            while (firstIndex >= visibleItemRange.getEnd() && canScrollDown())
                scrollDown();
        }
    }
    else
    {
        // Move to next selectable item
        int newIndex = getNextSelectableItemIndex (currentIndex);
        if (newIndex < 0)
            return;

        setSelectedItemIndex (newIndex, false);

        // Ensure the selected item is visible by scrolling if needed
        if (needsScrolling() && newIndex >= visibleItemRange.getEnd())
        {
            while (newIndex >= visibleItemRange.getEnd() && canScrollDown())
                scrollDown();
        }
    }
}

void PopupMenu::navigateLeft()
{
    int currentIndex = getSelectedItemIndex();
    if (currentIndex < 0 || currentIndex >= static_cast<int> (items.size()))
        return;

    auto& item = *items[currentIndex];
    if (item.isSubMenu() && isItemShowingSubmenu (currentIndex))
    {
        // Determine submenu placement to decide if left arrow should close it
        auto itemBounds = item.area;
        auto submenuOptions = prepareSubmenuOptions (item.subMenu);
        auto placement = calculateSubmenuPlacement (itemBounds, submenuOptions);

        if (placement.side == Side::toRight)
        {
            // Submenu is on the right, left arrow closes it and keeps current item selected
            hideSubmenus();
            return;
        }
        else if (placement.side == Side::toLeft)
        {
            // Submenu is on the left, left arrow enters it and selects first item
            enterSubmenuViaKeyboard (currentIndex);
            return;
        }
    }
    else if (item.isSubMenu() && item.isEnabled)
    {
        // Submenu is not open, check if left arrow should open it
        auto itemBounds = item.area;
        auto submenuOptions = prepareSubmenuOptions (item.subMenu);
        auto placement = calculateSubmenuPlacement (itemBounds, submenuOptions);

        if (placement.side == Side::toLeft)
        {
            // Submenu would be on the left, open it and select first item
            enterSubmenuViaKeyboard (currentIndex);
            return;
        }
    }

    // If we have a parent menu, return focus to it and keep the submenu item selected
    if (parentMenu)
    {
        if (auto parent = parentMenu.get())
        {
            if (auto popupParent = dynamic_cast<PopupMenu*> (parent))
                popupParent->hideSubmenus();
        }
    }
}

void PopupMenu::navigateRight()
{
    int currentIndex = getSelectedItemIndex();
    if (currentIndex < 0 || currentIndex >= static_cast<int> (items.size()))
        return;

    auto& item = *items[currentIndex];

    if (! item.isSubMenu() || ! item.isEnabled)
        return;

    if (isItemShowingSubmenu (currentIndex))
    {
        // Determine submenu placement to decide if right arrow should enter or close it
        auto itemBounds = item.area;
        auto submenuOptions = prepareSubmenuOptions (item.subMenu);
        auto placement = calculateSubmenuPlacement (itemBounds, submenuOptions);

        if (placement.side == Side::toLeft)
        {
            // Submenu is on the left, right arrow closes it
            hideSubmenus();
            return;
        }
        else if (placement.side == Side::toRight)
        {
            // Submenu is on the right and already open, enter it and select first item
            enterSubmenuViaKeyboard (currentIndex);
            return;
        }
    }
    else
    {
        // Determine if we should open the submenu
        auto itemBounds = item.area;
        auto submenuOptions = prepareSubmenuOptions (item.subMenu);
        auto placement = calculateSubmenuPlacement (itemBounds, submenuOptions);

        if (placement.side == Side::toRight)
        {
            // Submenu would be on the right, open it and select first item
            enterSubmenuViaKeyboard (currentIndex);
            return;
        }
    }
}

void PopupMenu::enterSubmenuViaKeyboard (int itemIndex)
{
    if (itemIndex < 0 || itemIndex >= static_cast<int> (items.size()))
        return;

    auto& item = *items[itemIndex];
    if (! item.isSubMenu() || ! item.isEnabled)
        return;

    if (! isItemShowingSubmenu (itemIndex))
        showSubmenu (itemIndex);

    if (currentSubmenu == nullptr)
        return;

    currentSubmenu->parentMenu = this;

    const int firstIndex = currentSubmenu->getFirstSelectableItemIndex();
    if (firstIndex >= 0)
        currentSubmenu->setSelectedItemIndex (firstIndex, false);
}

} // namespace yup

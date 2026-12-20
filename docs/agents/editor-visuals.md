# Starlight editor visual guidelines

Every editor change must preserve a compact, viewport-first workspace and a list-first project launcher. Both use the same neutral charcoal surfaces, text hierarchy and interaction colors. Apply these rules to new panels, dialogs, menus and states as well as changes to existing widgets.

## Workspace

- Keep the viewport the largest area. In the default 1200 × 760 window, give it roughly three quarters of the width. Stack the Outliner above the taller Inspector on the right. Keep the Console shallow beneath the viewport. Preserve user docking and saved proportions.
- Put workspace commands in a single slim bar with the scene name at the trailing edge. Place panel actions beside the content they affect. Keep navigation hints in a narrow strip under the viewport.
- Use flat, edge-to-edge docks with one title strip and a thin dark divider. Reserve rounded corners for individual controls. Avoid nested cards, shadows, gradients and decorative headers.
- In the Outliner, use compact alternating rows with a 16 px type glyph and one name. Highlight the whole selected row. Keep selection visible when focus moves to the Inspector.
- In the Inspector, show the selected name, component action and expandable sections in that order. Use semibold section labels, right-aligned muted property names and left-aligned values. Keep values aligned across sections. Give editable fields a visible boundary so read-only values remain distinct.

## Launcher and forms

- Start the launcher at 640 × 380. Place **Recent Projects** on the left and **New Project…** and **Open Project…** on the right in one header. Let the list take the remaining space.
- Each project gets one full-width row. Use a small outline folder, a semibold name and a muted path underneath. Allow two font lines plus 20 px for spacing. Elide long names at the end and paths in the middle. Preserve the full text for tooltips and assistive technology. Keep the final directory visible whenever possible.
- With no recent projects, show one short sentence explaining how to begin. Keep both actions in place. Show errors inline beside the affected content and allow the message to wrap.
- Align form labels and fields in columns. Keep Browse next to the path. Put confirmation and cancellation in the footer using platform button order. Emphasize only the default action.

## Shared measurements

Use Qt logical pixels and the system UI font. Size rows from font metrics where text can grow.

| Element | Rule |
| --- | --- |
| Text | 13 px regular for labels, commands and values. Use semibold for names and sections, 16 px for the launcher heading and 11 px only for secondary viewport hints. |
| Spacing | 4 px between related workspace controls, 8 px horizontal panel inset, 12 px between dialog groups and 16 px around dialogs. Lists may run flush to dock edges. |
| Controls | 22 px minimum Outliner row height. Use 3 × 8 px vertical and horizontal padding for toolbar actions and 5 × 12 px for dialog buttons. |
| Edges | 1 px separators and focus borders, 3 px control radius. Reserve border space so focus never moves the layout. |
| Icons | Simple outline shapes with a consistent stroke around 1.25–1.5 px. Use distinct silhouettes. Reserve orange for models and pale yellow for lights. |

## Color and feedback

Use the roles in [EditorTheme.cpp](../../src/editor/EditorTheme.cpp). Read palette brushes in delegates and item models. Keep shared colors and scoped style selectors in the theme, and layout geometry in the owning widget. Reuse an existing role before introducing a new shade.

Before adding an icon, check [WorkspaceIcon.hh](../../src/editor/WorkspaceIcon.hh) and panels that display the same object. When two panels use the same glyph, share its drawing code and take its color from the palette or a named theme value. If an older panel defines that color locally, move the shared value into the theme when adding the second use.

| Role | Color | Use |
| --- | --- | --- |
| Shadow / Base | `#171717` / `#212121` | Dividers / recessed lists, fields and bars |
| AlternateBase / Window | `#272727` / `#2B2B2B` | Alternate rows and readouts / panel body |
| Mid / Button | `#393939` / `#494949` | Section strips and row hover / raised controls |
| Text / PlaceholderText | `#E6E6E6` / `#BDBDBD` | Primary text / paths, hints and property labels |
| Highlight / HighlightedText | `#365F91` / `#FFFFFF` | Selection, pressed actions and default confirmation |
| Focus / disabled text | `#82B4EF` / `#909090` | Keyboard focus border / unavailable actions |
| Error | `#FF998C` | Inline error text that explains what failed |

Keep hover neutral and preserve selection under the pointer. Keyboard focus must remain distinguishable from selection. Pair color with text, shape or a visible outline. Never use accent fills as decoration.

## Verification before handoff

1. Run focused editor tests using the [build guide](../build.md). Exercise keyboard navigation and activation for changed controls. Use the native macOS smoke check when changes affect dialogs, modal behavior, focus, or integration with the running editor.
2. Inspect affected widgets in the themed editor using approved Computer Use access or widget captures. Select the applicable states and sizes based on the change. Check for clipped text, layout shifts, unreadable labels, long names and paths, and relevant empty, selected, focused, disabled and error states.
3. Use a disposable project for interactive testing. For workspace layout changes, check dock resizing and layout restoration. For launcher changes, check the affected first-launch and recent-project states. Report what was tested and any unverified states.

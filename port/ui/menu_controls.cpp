// The F1 menu's Controls tab (port/ui/menu_rows.h, docs/F1_MENU.md).
//
// A place held for the keyboard and mouse controls: their key bindings and mouse settings go here. Settings that
// are settings-file keys are Rows (add the key to render.c's set_option / render_get_option / option_names, or to
// the controls' own settings, then a Row line below); anything else (a key binding's "press a key" capture) is
// drawn with Dear ImGui directly in controls_tab.
#include "imgui.h"

#include "menu_rows.h"

namespace menu {

namespace {

// (empty until the keyboard and mouse controls fill it)
const Row controls_rows[] = {
    {nullptr, "Controls", "", RowKind::heading},
};

const ImVec4 colour_dim(0.62f, 0.62f, 0.62f, 1.0f);

} // namespace

void controls_tab() {
    menu_draw_rows(controls_rows, (int)(sizeof controls_rows / sizeof controls_rows[0]));
    ImGui::TextColored(colour_dim, "Keyboard: arrows or WASD move, K or Space cross, L circle, J square, I triangle,");
    ImGui::TextColored(colour_dim, "Q / E L1 / R1, Z / C L2 / R2, Enter start, Backspace select. Tab fast-forwards.");
    ImGui::TextColored(colour_dim, "A controller works as the PS1's pad (the left stick is the d-pad).");
    ImGui::Spacing();
    ImGui::TextColored(colour_dim, "Key bindings and mouse settings will be here.");
}

} // namespace menu

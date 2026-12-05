// The F1 menu's Controls tab (port/ui/menu_rows.h, docs/F1_MENU.md): the keyboard and mouse controls
// (port/include/port/controls.h, docs/CONTROLS.md). The mouse settings, then every action's bindings: click a
// binding, then press the key or mouse button for it (Escape cancels). Changes save to [controls] at once.
#include <cstdio>

#include "imgui.h"

#include <port/controls.h>

#include "menu_rows.h"

namespace menu {

namespace {

const ImVec4 colour_dim(0.62f, 0.62f, 0.62f, 1.0f);

int listen_action = -1, listen_slot = -1;

void save() {
    port_controls_save();
}

void mouse_settings() {
    ImGui::SeparatorText("Mouse");
    float sens = (float)port_controls_mouse_sensitivity();
    ImGui::SetNextItemWidth(320.0f);
    if (ImGui::SliderFloat("Sensitivity", &sens, 0.05f, 5.0f, "%.2f", ImGuiSliderFlags_Logarithmic)) {
        port_controls_set_mouse_sensitivity(sens);
        save();
    }
    bool look = port_controls_mouse_look() != 0;
    if (ImGui::Checkbox("Mouse look", &look)) {
        port_controls_set_mouse_look(look);
        save();
    }
    ImGui::SameLine(0.0f, 30.0f);
    bool invert = port_controls_mouse_invert_y() != 0;
    if (ImGui::Checkbox("Invert Y", &invert)) {
        port_controls_set_mouse_invert_y(invert);
        save();
    }
    ImGui::SameLine(0.0f, 30.0f);
    bool lead = port_controls_mouse_lead() != 0;
    if (ImGui::Checkbox("Mouse lead", &lead)) {
        port_controls_set_mouse_lead(lead);
        save();
    }
    ImGui::TextColored(colour_dim, "Mouse lead: the picture turns with the mouse at once, before the game's next tick.");
    ImGui::TextColored(colour_dim, "F8 lets the mouse go; a click takes it back.");
}

void bindings() {
    ImGui::SeparatorText("Keys and Buttons");
    if (listen_action >= 0 && !port_controls_listening()) {
        save(); /* the press came (or Escape cancelled it) */
        listen_action = listen_slot = -1;
    }
    const int slots = 2; /* (the settings file holds up to PORT_CONTROLS_MAX_BINDS) */
    if (ImGui::BeginTable("binds", 1 + slots, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn("Also", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableHeadersRow();
        for (int a = 0; a < port_controls_action_count(); a++) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(port_controls_action_label(a));
            for (int s = 0; s < slots; s++) {
                ImGui::TableNextColumn();
                char label[96];
                const char *name = port_controls_binding(a, s);
                if (listen_action == a && listen_slot == s) {
                    std::snprintf(label, sizeof label, "press a key...##%d_%d", a, s);
                } else {
                    std::snprintf(label, sizeof label, "%s##%d_%d", name[0] ? name : "-", a, s);
                }
                if (ImGui::Button(label, ImVec2(-1.0f, 0.0f)) && listen_action < 0) {
                    listen_action = a;
                    listen_slot = s;
                    port_controls_listen(a, s);
                }
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && listen_action < 0 && name[0]) {
                    port_controls_set_binding(a, s, nullptr);
                    save();
                }
            }
        }
        ImGui::EndTable();
    }
    ImGui::TextColored(colour_dim, "Click a binding, then press the key or mouse button (Escape cancels). Right-click clears.");
    if (ImGui::Button("Reset to defaults")) {
        port_controls_reset_defaults();
        save();
    }
    ImGui::Spacing();
    ImGui::TextColored(colour_dim, "A controller works as the PS1's pad (the left stick is the d-pad).");
}

} // namespace

void controls_tab() {
    mouse_settings();
    bindings();
}

} // namespace menu

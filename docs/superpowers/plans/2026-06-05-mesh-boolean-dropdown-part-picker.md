# Mesh Boolean Dropdown Part Picker Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let users pick the two Mesh Boolean operands from an in-panel dropdown of the object's parts, in addition to the existing 3D click.

**Architecture:** Confined entirely to `GLGizmoMeshBoolean`. First extract a shared `select_volume()` helper that both the 3D-click path and the new dropdown call (so they can't drift), then replace each operand slot's "Select" button with an ImGui combo listing the object's volumes. No changes to `ObjectList`, `Selection`, or event plumbing.

**Tech Stack:** C++17, wxWidgets, Dear ImGui (`ImGui::BeginCombo`/`Selectable`), OrcaSlicer gizmo framework.

**Spec:** `docs/superpowers/specs/2026-06-05-mesh-boolean-dropdown-part-picker-design.md`

**Build note:** This branch's deps require keg-only tools on PATH. Every build step uses:
```bash
export PATH="/opt/homebrew/opt/gettext/bin:/opt/homebrew/opt/texinfo/bin:$PATH"
./build_release_macos.sh -s -b
```
`-s` = slicer only (deps already built), `-b` = no CMake reconfigure (we only edit existing files). Incremental builds take seconds. Success = the log ends with `** BUILD SUCCEEDED **` and `Build completed`.

---

## Task 1: Extract shared `select_volume()` helper and refactor the 3D-click path

This is a behavior-preserving refactor. After it, the 3D click must work exactly as before, but the operand-setting logic lives in one reusable method.

**Files:**
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.hpp` (private section, ~line 92)
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp` (add definition after `gizmo_event`, ~line 82; refactor the two state blocks at lines 67–79)

- [ ] **Step 1: Declare the helper in the header**

In `GLGizmoMeshBoolean.hpp`, in the `private:` section, add the declaration just above `generate_new_volume` (currently line 92):

```cpp
    // Fill the source (as_source == true) or tool slot with the object's
    // volume at volume_idx: sets mv + volume_idx + trafo, preserves the
    // "same volume can't be both slots" invariant, and advances the
    // selecting state. Shared by the 3D-click path and the dropdown picker.
    void select_volume(int volume_idx, bool as_source);

    void generate_new_volume(bool delete_input, TriangleMesh& mesh_result, const std::vector<std::optional<TriangleSelector::SavedPainting>>& saved_paintings);
```

- [ ] **Step 2: Define the helper in the .cpp**

In `GLGizmoMeshBoolean.cpp`, immediately after the closing brace of `gizmo_event` (line 82, before `on_mouse`), add:

```cpp
void GLGizmoMeshBoolean::select_volume(int volume_idx, bool as_source)
{
    const ModelObject* mo = m_c->selection_info() ? m_c->selection_info()->model_object() : nullptr;
    if (mo == nullptr || volume_idx < 0 || volume_idx >= int(mo->volumes.size()))
        return;

    ModelVolume* mv = mo->volumes[volume_idx];
    if (as_source) {
        m_src.trafo = mv->get_matrix();
        m_src.volume_idx = volume_idx;
        set_src_volume(mv);
        m_selecting_state = MeshBooleanSelectingState::SelectTool;
    }
    else {
        m_tool.trafo = mv->get_matrix();
        m_tool.volume_idx = volume_idx;
        set_tool_volume(mv);
    }
}
```

- [ ] **Step 3: Refactor `gizmo_event` to use the helper**

In `GLGizmoMeshBoolean.cpp`, replace the two state blocks (currently lines 67–79):

```cpp
        if (get_selecting_state() == MeshBooleanSelectingState::SelectTool) {
            m_tool.trafo = mo->volumes[closest_hit_mesh_id]->get_matrix();
            m_tool.volume_idx = closest_hit_mesh_id;
            set_tool_volume(mo->volumes[closest_hit_mesh_id]);
            return true;
        }
        if (get_selecting_state() == MeshBooleanSelectingState::SelectSource) {
            m_src.trafo = mo->volumes[closest_hit_mesh_id]->get_matrix();
            m_src.volume_idx = closest_hit_mesh_id;
            set_src_volume(mo->volumes[closest_hit_mesh_id]);
            m_selecting_state = MeshBooleanSelectingState::SelectTool;
            return true;
        }
```

with:

```cpp
        if (get_selecting_state() == MeshBooleanSelectingState::SelectTool) {
            select_volume(closest_hit_mesh_id, /*as_source=*/false);
            return true;
        }
        if (get_selecting_state() == MeshBooleanSelectingState::SelectSource) {
            select_volume(closest_hit_mesh_id, /*as_source=*/true);
            return true;
        }
```

- [ ] **Step 4: Build and verify it compiles**

Run:
```bash
export PATH="/opt/homebrew/opt/gettext/bin:/opt/homebrew/opt/texinfo/bin:$PATH"
./build_release_macos.sh -s -b 2>&1 | tail -5
```
Expected: output ends with `** BUILD SUCCEEDED **` and `Build completed`.

- [ ] **Step 5: Manual sanity — 3D click unchanged**

Run `open build/arm64/OrcaSlicer/OrcaSlicer.app`. Load a multi-part object (e.g. import two STLs and combine into one object as parts), select it, open the Mesh Boolean gizmo (Ctrl+B). Click a part in 3D for Part 1, another for Part 2. Expected: slots fill and bounding boxes highlight exactly as before this change.

- [ ] **Step 6: Commit**

```bash
git add src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.hpp src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp
git commit -m "refactor: extract select_volume() helper in Mesh Boolean gizmo

Behavior-preserving: gizmo_event now routes 3D-click operand selection
through a shared select_volume() helper, so a forthcoming dropdown picker
can reuse the exact same path.

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 2: Replace the operand "Select" buttons with dropdown part pickers

**Files:**
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp`, `on_render_input_window` — replace the two operand-slot blocks (currently lines 295–349: the "Part 1" block through the "Part 2" `x`-button block).

- [ ] **Step 1: Replace the two operand-slot blocks with combos**

In `GLGizmoMeshBoolean.cpp`, replace lines 295–349 (everything from `ImGui::AlignTextToFramePadding();` preceding `cap_str1`, through the closing `}` of the `if (m_tool.mv) { ... }` block) with the following. Leave the operation-tab `selectable(...)` lambda above (lines 226–257) and the `operate_button` lambda untouched — they are still used.

```cpp
    // Active model object backing the part dropdowns (non-null while the
    // gizmo is active, but guard defensively).
    const ModelObject* mo = m_c->selection_info() ? m_c->selection_info()->model_object() : nullptr;

    // Width that comfortably fits the longest part name plus the combo arrow.
    float combo_width = (float)select_btn_length;
    if (mo) {
        for (const ModelVolume* mv : mo->volumes)
            combo_width = std::max(combo_width, ImGui::CalcTextSize(mv->name.c_str()).x);
        combo_width += ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().FramePadding.x;
    }

    // Small borderless "x" that clears a slot (kept from the previous UI).
    auto clear_button = [this](VolumeInfo& slot, const char* id) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, { 0, 0, 0, 0 });
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyleColorVec4(ImGuiCol_Button));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyleColorVec4(ImGuiCol_Button));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyleColorVec4(ImGuiCol_Button));
        ImGui::PushStyleColor(ImGuiCol_Border, { 0, 0, 0, 0 });
        if (ImGui::Button((into_u8(ImGui::TextSearchCloseIcon) + id).c_str(), { 18, 18 }))
            slot.reset();
        ImGui::PopStyleColor(5);
    };

    // Dropdown listing every part of the object for one operand slot.
    auto part_combo = [this, mo, combo_width](bool as_source, const char* id) {
        VolumeInfo& slot = as_source ? m_src : m_tool;
        std::string preview;
        if (slot.mv) {
            preview = slot.mv->name;
            if (preview.empty())
                preview = _u8L("Part") + " " + std::to_string(slot.volume_idx + 1);
        }
        else
            preview = _u8L("Select a part...");

        ImGui::PushItemWidth(combo_width);
        if (ImGui::BeginCombo(id, preview.c_str())) {
            // Opening a slot's combo makes it the target for subsequent 3D clicks.
            m_selecting_state = as_source ? MeshBooleanSelectingState::SelectSource
                                          : MeshBooleanSelectingState::SelectTool;
            if (mo) {
                for (int i = 0; i < int(mo->volumes.size()); ++i) {
                    std::string label = mo->volumes[i]->name;
                    if (label.empty())
                        label = _u8L("Part") + " " + std::to_string(i + 1);
                    label += "##" + std::to_string(i);
                    const bool is_selected = (slot.volume_idx == i);
                    if (ImGui::Selectable(label.c_str(), is_selected))
                        select_volume(i, as_source);
                    if (is_selected)
                        ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopItemWidth();
    };

    ImGui::AlignTextToFramePadding();
    std::string cap_str1 = m_operation_mode != MeshBooleanOperation::Difference ? _u8L("Part 1") : _u8L("Subtract from");
    m_imgui->text(cap_str1);
    ImGui::SameLine(max_cap_length);
    part_combo(true, "##select_source_volume");
    if (m_src.mv)
        clear_button(m_src, "##src");

    ImGui::AlignTextToFramePadding();
    std::string cap_str2 = m_operation_mode != MeshBooleanOperation::Difference ? _u8L("Part 2") : _u8L("Subtract with");
    m_imgui->text(cap_str2);
    ImGui::SameLine(max_cap_length);
    part_combo(false, "##select_tool_volume");
    if (m_tool.mv)
        clear_button(m_tool, "##tool");
```

- [ ] **Step 2: Build and verify it compiles**

Run:
```bash
export PATH="/opt/homebrew/opt/gettext/bin:/opt/homebrew/opt/texinfo/bin:$PATH"
./build_release_macos.sh -s -b 2>&1 | tail -5
```
Expected: ends with `** BUILD SUCCEEDED **` and `Build completed`.

- [ ] **Step 3: Manual verification (the full spec checklist)**

Run `open build/arm64/OrcaSlicer/OrcaSlicer.app`, load a multi-part object, select it, open Mesh Boolean (Ctrl+B). Verify:
1. Each slot now shows a dropdown previewing `Select a part...`.
2. Picking Part 1 then Part 2 from the dropdowns fills the slots, highlights the bounding boxes (white = source, teal = tool), and enables the operation button.
3. 3D-clicking a part updates the corresponding dropdown's preview text (sync both directions).
4. The `x` button clears a slot back to `Select a part...`.
5. Switching tabs (Union / Difference / Intersection) relabels the captions (`Part 1`/`Subtract from`, etc.) and the chosen parts persist.
6. Run each of Union, Difference, Intersection on two overlapping parts → a correct merged/subtracted/intersected volume is produced.
7. A part with an empty name shows as `Part N` in both the preview and the list; an object with two identically-named parts lists both selectably (no ImGui id collision).

- [ ] **Step 4: Commit**

```bash
git add src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp
git commit -m "feat: pick Mesh Boolean operands from a part dropdown

Each operand slot's 'Select' button is now an ImGui combo listing the
object's parts. Picking from it fills the slot via the shared
select_volume() helper; 3D-click still works and updates the same
dropdown. No changes to the object list or shared selection paths.

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Self-Review Notes

- **Spec coverage:** shared helper (Task 1) ✓; combo replaces Select with placeholder + all-volumes list (Task 2 Step 1) ✓; folded name label into preview ✓; kept `x` clear button ✓; duplicate-name `##idx` ids and empty-name `Part N` fallback ✓; open-combo sets `m_selecting_state` ✓; eligible set = all `mo->volumes`, unchanged ✓; manual verification checklist ✓ (Task 2 Step 3).
- **Type consistency:** `select_volume(int, bool)` declared (Task 1 Step 1) and defined (Step 2) with matching signature; called identically in `gizmo_event` (Task 1 Step 3) and `part_combo` (Task 2). `VolumeInfo::reset()` and `set_src_volume`/`set_tool_volume` are existing members reused as-is.
- **No placeholders:** every code/command step is concrete.

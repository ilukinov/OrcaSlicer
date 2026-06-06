# Mesh Boolean Dropdown Polish Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the Mesh Boolean part dropdown white-backgrounded, and render the source ("Subtract from") part translucent green in Difference mode so an inner tool part is visible through it.

**Architecture:** Both changes are confined to `GLGizmoMeshBoolean`. Fix 1 pushes a local white ImGui style around each combo. Fix 2 mutates the source `GLVolume`'s `color` + `force_transparent`/`force_native_color` flags (the existing render loop then draws it in the transparent pass), and restores them by re-finding the volume via its `CompositeID` on every exit path.

**Tech Stack:** C++17, Dear ImGui, OrcaSlicer GLVolume rendering (`3DScene.{hpp,cpp}`).

**Spec:** `docs/superpowers/specs/2026-06-05-mesh-boolean-dropdown-polish-design.md`

**Confirmed facts (already verified against the code):**
- `GLGizmoBase.hpp` (included by the gizmo header) already includes `libslic3r/Color.hpp` and `slic3r/GUI/3DScene.hpp`, so `ColorRGBA`, `GLVolume`, and `GLVolume::CompositeID` are usable in `GLGizmoMeshBoolean.{hpp,cpp}` with **no new includes**.
- `GLCanvas3D::get_volumes()` returns `const GLVolumeCollection&`; its public `volumes` (`std::vector<GLVolume*>`) yields `GLVolume*` whose pointee is mutable, so `vol->color = ...` is legal.
- `GLVolume`: `ColorRGBA color;`, `bool force_transparent;`, `bool force_native_color;`, `void set_render_color();`, `CompositeID composite_id;`, accessors `object_idx()/volume_idx()/instance_idx()`.
- `GLVolume::CompositeID` has `operator==`. `ColorRGBA(float,float,float,float)` ctor exists.
- `Selection`: `get_object_idx()`, `get_instance_idx()`.

**Build note (every build step):**
```bash
export PATH="/opt/homebrew/opt/gettext/bin:/opt/homebrew/opt/texinfo/bin:$PATH"
./build_release_macos.sh -s -b 2>&1 | tail -6
```
Success = output contains `** BUILD SUCCEEDED **` and a `Build completed` line. There is no automated test harness for gizmo UI; the build is the compile gate and a human runs the manual checks separately.

---

## Task 1: White dropdown background (Fix 1)

**File:**
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp` — the `part_combo` lambda inside `on_render_input_window`.

- [ ] **Step 1: Wrap the combo in a local white style**

In the `part_combo` lambda, locate the section that currently begins at `ImGui::PushItemWidth(combo_width);` and ends at `ImGui::PopItemWidth();`. Replace that whole section with the version below — it adds 8 `PushStyleColor` calls before `PushItemWidth` and a matching `PopStyleColor(8)` after `PopItemWidth`:

```cpp
        // White dropdown background. White needs dark text to stay readable, so
        // text is darkened and the selected/hovered item uses the teal accent.
        ImGui::PushStyleColor(ImGuiCol_PopupBg,       ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg,       ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,ImVec4(238 / 255.0f, 238 / 255.0f, 238 / 255.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(238 / 255.0f, 238 / 255.0f, 238 / 255.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Text,          ImVec4(50 / 255.0f, 58 / 255.0f, 61 / 255.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Header,        ImVec4(0.0f, 0.59f, 0.53f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0.0f, 0.59f, 0.53f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive,  ImVec4(0.0f, 0.59f, 0.53f, 1.0f));

        ImGui::PushItemWidth(combo_width);
        if (ImGui::BeginCombo(id, preview.c_str())) {
            // Opening a slot's combo makes it the target for subsequent 3D clicks.
            if (ImGui::IsWindowAppearing())
                m_selecting_state = as_source ? MeshBooleanSelectingState::SelectSource
                                              : MeshBooleanSelectingState::SelectTool;
            if (mo) {
                for (int i = 0; i < int(mo->volumes.size()); ++i) {
                    std::string label = mo->volumes[i]->name;
                    if (label.empty())
                        label = _u8L("Part") + " " + std::to_string(i + 1);
                    label += "##" + std::to_string(i);
                    const bool is_selected = (slot.mv && slot.volume_idx == i);
                    if (ImGui::Selectable(label.c_str(), is_selected))
                        select_volume(i, as_source);
                    if (is_selected)
                        ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopItemWidth();

        ImGui::PopStyleColor(8);
```

- [ ] **Step 2: Build (compile gate)**

Run the build command from the Build note. Expected: `** BUILD SUCCEEDED **`. Fix any compile error and rebuild. Do not launch the app.

- [ ] **Step 3: Commit**

```bash
git add src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp
git commit -m "feat: white background for Mesh Boolean part dropdown

Push a local white PopupBg/FrameBg style with dark text and a teal
selected-item highlight around each combo, so the dropdown is readable
on white instead of the dark toolbar theme.

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 2: See-through source volume in Difference mode (Fix 2)

**Files:**
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.hpp` — add members + 3 private method declarations.
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp` — define the 3 methods; call them from `on_render` and `on_set_state`.

- [ ] **Step 1: Add members and method declarations to the header**

In `GLGizmoMeshBoolean.hpp`, in the `private:` section, add immediately after the existing `VolumeInfo m_tool;` line:

```cpp
    // Difference-mode see-through: the source volume is rendered translucent
    // green while m_operation_mode == Difference and a source is selected.
    bool                  m_src_transparency_applied = false;
    GLVolume::CompositeID m_transparent_volume_id;
    ColorRGBA             m_saved_src_color;
    bool                  m_saved_force_transparent  = false;
    bool                  m_saved_force_native_color = false;
```

And add these private method declarations next to the existing `select_volume`
declaration (above `generate_new_volume`):

```cpp
    // Look up the live GLVolume backing the current source selection (mutable
    // pointee), or nullptr if not found. Used by the see-through override.
    GLVolume* get_source_glvolume();
    // Apply/refresh the Difference-mode translucent override on the source
    // volume, restoring a previously-overridden volume first if the target
    // changed or the override no longer applies. Called every on_render frame.
    void apply_src_transparency();
    // Restore the overridden volume's saved color/flags by re-finding it via
    // its CompositeID. Safe no-op if nothing is applied or it can't be found.
    void restore_src_transparency();
```

- [ ] **Step 2: Define the three methods in the .cpp**

In `GLGizmoMeshBoolean.cpp`, add these definitions immediately after the
`select_volume` definition (which ends right before `on_mouse`):

```cpp
GLVolume* GLGizmoMeshBoolean::get_source_glvolume()
{
    if (m_src.volume_idx < 0)
        return nullptr;
    const Selection& selection = m_parent.get_selection();
    const int object_id   = selection.get_object_idx();
    const int instance_id = selection.get_instance_idx();
    for (GLVolume* v : m_parent.get_volumes().volumes) {
        if (v->object_idx() == object_id && v->instance_idx() == instance_id && v->volume_idx() == m_src.volume_idx)
            return v;
    }
    return nullptr;
}

void GLGizmoMeshBoolean::restore_src_transparency()
{
    if (!m_src_transparency_applied)
        return;
    for (GLVolume* v : m_parent.get_volumes().volumes) {
        if (v->composite_id == m_transparent_volume_id) {
            v->color              = m_saved_src_color;
            v->force_transparent  = m_saved_force_transparent;
            v->force_native_color = m_saved_force_native_color;
            v->set_render_color();
            break;
        }
    }
    m_src_transparency_applied = false;
}

void GLGizmoMeshBoolean::apply_src_transparency()
{
    const bool should_apply = (m_operation_mode == MeshBooleanOperation::Difference && m_src.mv != nullptr);
    GLVolume* src_vol = should_apply ? get_source_glvolume() : nullptr;

    // Restore first if we're applied to a stale/wrong target or no longer should be.
    if (m_src_transparency_applied) {
        const bool same_target = src_vol != nullptr && src_vol->composite_id == m_transparent_volume_id;
        if (!should_apply || !same_target)
            restore_src_transparency();
    }

    // Apply the override to the current source volume if needed.
    if (should_apply && !m_src_transparency_applied && src_vol != nullptr) {
        m_saved_src_color          = src_vol->color;
        m_saved_force_transparent  = src_vol->force_transparent;
        m_saved_force_native_color = src_vol->force_native_color;
        m_transparent_volume_id    = src_vol->composite_id;

        src_vol->color              = ColorRGBA(0.3f, 0.7f, 0.4f, 0.4f);
        src_vol->force_native_color = true;
        src_vol->force_transparent  = true;
        src_vol->set_render_color();

        m_src_transparency_applied = true;
    }
}
```

- [ ] **Step 3: Restore on object change inside on_render**

In `GLGizmoMeshBoolean::on_render`, the `if (last_mo != curr_mo) { ... }` branch
resets state and returns. Add a restore call as the FIRST statement inside that
branch so a previously-overridden volume on the old object is reverted. Change:

```cpp
    if (last_mo != curr_mo) {
        last_mo = curr_mo;
        m_src.reset();
```
to:

```cpp
    if (last_mo != curr_mo) {
        restore_src_transparency();
        last_mo = curr_mo;
        m_src.reset();
```

- [ ] **Step 4: Drive the override at the end of on_render**

In `GLGizmoMeshBoolean::on_render`, add a call to `apply_src_transparency();` as
the LAST statement of the function, immediately after the two
`m_parent.get_selection().render_bounding_box(...)` calls:

```cpp
    m_parent.get_selection().render_bounding_box(src_bb, src_color, m_parent.get_scale());
    m_parent.get_selection().render_bounding_box(tool_bb, tool_color, m_parent.get_scale());

    apply_src_transparency();
}
```

- [ ] **Step 5: Reset/restore in on_set_state**

In `GLGizmoMeshBoolean::on_set_state`, the `if (m_state == EState::On)` branch
should start fresh and the `EState::Off` branch must restore before resetting.

In the `EState::On` branch, add after `m_src.reset(); m_tool.reset();`:

```cpp
        m_src_transparency_applied = false;
```

In the `EState::Off` branch, add `restore_src_transparency();` as the FIRST
statement of the branch (before `m_src.reset();`):

```cpp
    else if (m_state == EState::Off) {
        restore_src_transparency();
        m_src.reset();
        m_tool.reset();
```

- [ ] **Step 6: Build (compile gate)**

Run the build command from the Build note. Expected: `** BUILD SUCCEEDED **`. Fix any compile error and rebuild. Do not launch the app.

- [ ] **Step 7: Commit**

```bash
git add src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.hpp src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.cpp
git commit -m "feat: see-through source part in Mesh Boolean Difference mode

While in Difference mode with a source selected, render the source
('Subtract from') GLVolume translucent green (force_native_color +
force_transparent), so a tool part inside it is visible. The override is
restored by re-finding the volume via its CompositeID on mode change,
source change, object change, and gizmo close (pointer-safe, no-op if the
volume was consumed by an executed operation).

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

- [ ] **Step 8: Manual verification (human, after both tasks build)**

1. Object with one part fully inside another → select it → open Mesh Boolean → choose **Difference**.
2. Pick the outer part as "Subtract from" → it turns translucent green; the inner part is visible through it.
3. Pick the inner part as "Subtract with" via the dropdown → run Difference → correct subtracted result.
4. Source returns to normal opaque when: switching to Union/Intersection, clearing the source (`x`), switching to another object, and closing the gizmo.
5. Union and Intersection never make the source translucent.
6. (Fix 1) The dropdown background is white with readable dark text and a teal selected-item highlight.

---

## Self-Review Notes

- **Spec coverage:** Fix 1 white PopupBg/FrameBg + dark text + teal Header, scoped per-combo, balanced 8 push/8 pop (Task 1) ✓. Fix 2 trigger (Difference && source set) ✓; effect (greenish 0.4α + force flags) ✓; applied in on_render where the source volume is found ✓; restore via CompositeID on mode-change/source-change/object-change/gizmo-close ✓ (Steps 3–5); safe no-op when volume absent ✓ (restore loop `break`s only on match); per-frame apply/restore logic ✓ (Step 2). Source bbox kept (unchanged render_bounding_box calls) ✓.
- **Type consistency:** `apply_src_transparency` / `restore_src_transparency` / `get_source_glvolume` declared (Step 1) and defined (Step 2) with identical signatures; members `m_src_transparency_applied`, `m_transparent_volume_id` (`GLVolume::CompositeID`), `m_saved_src_color` (`ColorRGBA`), `m_saved_force_transparent`, `m_saved_force_native_color` declared once (Step 1) and used consistently. `ColorRGBA(0.3f,0.7f,0.4f,0.4f)` matches the confirmed ctor.
- **No placeholders:** every code/command step is concrete.
- **Interaction:** picking the inner part relies on the dropdown (3D raycast still hits the outer mesh first) — by design; raycasting untouched.

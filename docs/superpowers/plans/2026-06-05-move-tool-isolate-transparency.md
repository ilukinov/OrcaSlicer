# Move Tool Isolate Transparency Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a persistent "Fade other objects" toggle to the Move tool that renders every non-selected model object translucent (its own color, ~0.35 alpha) while the tool is open.

**Architecture:** A checkbox in the Move panel (`do_render_move_window`) drives a `bool` owned by `GLGizmoMove3D`, persisted to `app_config`. `GLGizmoMove3D::on_render` reconciles per-frame which scene volumes should be faded (all model volumes not in the current selection) using `Selection::contains_volume`, mutating each target volume's `color.a` + `force_transparent` and restoring originals via a `CompositeID`-keyed map.

**Tech Stack:** C++17, Dear ImGui, OrcaSlicer GLVolume rendering, `app_config`.

**Spec:** `docs/superpowers/specs/2026-06-05-move-tool-isolate-transparency-design.md`

**Confirmed facts (verified in code — use directly):**
- Move gizmo: `GLGizmoMove3D` in `src/slic3r/GUI/Gizmos/GLGizmoMove.{hpp,cpp}`. It has `on_render()` (3D, ~line 130), `on_set_state()` (lines 83-89; only an `On` branch today), and `on_render_input_window()` (lines 287-291) which calls `m_object_manipulation->do_render_move_window(m_imgui, "Move", x, y, bottom_limit)`.
- `do_render_move_window` is move-specific, in `GizmoObjectManipulation.{hpp,cpp}` (decl `GizmoObjectManipulation.hpp:138`, def `GizmoObjectManipulation.cpp:731`). Its bottom section (cpp ~869-871) is `Spacing(); Separator(); Spacing();` then `float f_scale = ...` then the tooltip/Done buttons and `imgui_wrapper->end()`.
- `ImGuiWrapper::bbl_checkbox(const wxString&, bool&)` returns true when the value changed (`ImGuiWrapper.hpp:143`).
- `Selection::contains_volume(unsigned int volume_idx)` (`Selection.hpp:280`) — `volume_idx` is the index into `GLVolumeCollection::volumes` (scene-volume index).
- `GLVolume`: public `ColorRGBA color;`, `bool force_transparent : 1;`, `bool is_wipe_tower : 1;`, `void set_render_color();`, `CompositeID composite_id;`, accessors `object_idx()/volume_idx()`. `GLVolume::CompositeID` has `operator<` (valid `std::map` key). `ColorRGBA` has `r()/g()/b()` and ctor `ColorRGBA(float,float,float,float)`.
- `m_parent.get_volumes().volumes` is `std::vector<GLVolume*>` with mutable pointees.
- `wxGetApp()` + `app_config->get_bool("key")` / `set_bool("key", bool)` are available in both `GizmoObjectManipulation.cpp` (include at line 9) and `GLGizmoMove.cpp` (include at line 3). `ColorRGBA`/`GLVolume`/`CompositeID` are visible in `GLGizmoMove.hpp` via `GLGizmoBase.hpp`. `<map>` is available transitively (used in `3DScene.hpp`).

**Build note (every build step):**
```bash
export PATH="/opt/homebrew/opt/gettext/bin:/opt/homebrew/opt/texinfo/bin:$PATH"
./build_release_macos.sh -s -b 2>&1 | tail -6
```
Success = `** BUILD SUCCEEDED **` + a `Build completed` line. No automated test harness for gizmo UI; the build is the compile gate and a human runs the manual checks.

---

## Task 1: Persistent "Fade other objects" checkbox (no visual effect yet)

**Files:**
- Modify: `src/slic3r/GUI/Gizmos/GizmoObjectManipulation.hpp` — add a param to `do_render_move_window`.
- Modify: `src/slic3r/GUI/Gizmos/GizmoObjectManipulation.cpp` — render the checkbox.
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMove.hpp` — add the bool member.
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMove.cpp` — pass the bool, load it on activate.

- [ ] **Step 1: Add the optional checkbox param to the declaration**

In `GizmoObjectManipulation.hpp`, line 138, change:
```cpp
    void do_render_move_window(ImGuiWrapper *imgui_wrapper, std::string window_name, float x, float y, float bottom_limit);
```
to:
```cpp
    void do_render_move_window(ImGuiWrapper *imgui_wrapper, std::string window_name, float x, float y, float bottom_limit, bool* isolate_other_objects = nullptr);
```

- [ ] **Step 2: Update the definition signature and render the checkbox**

In `GizmoObjectManipulation.cpp`, line 731, change the definition signature to match:
```cpp
void GizmoObjectManipulation::do_render_move_window(ImGuiWrapper *imgui_wrapper, std::string window_name, float x, float y, float bottom_limit, bool* isolate_other_objects)
```

Then, in that same function, find this block (around lines 869-872):
```cpp
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    float f_scale = m_glcanvas.get_gizmos_manager().get_layout_scale();
```
and replace it with:
```cpp
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (isolate_other_objects != nullptr) {
        if (imgui_wrapper->bbl_checkbox(_L("Fade other objects"), *isolate_other_objects))
            wxGetApp().app_config->set_bool("move_isolate_others", *isolate_other_objects);
        ImGui::Spacing();
    }
    float f_scale = m_glcanvas.get_gizmos_manager().get_layout_scale();
```

- [ ] **Step 3: Add the bool member to the gizmo**

In `GLGizmoMove.hpp`, inside the `class GLGizmoMove3D` private data (e.g. right after line 34 `GizmoObjectManipulation* m_object_manipulation;`), add:
```cpp
    // "Fade other objects" toggle (persisted to app_config as move_isolate_others).
    bool m_isolate_other_objects = false;
```

- [ ] **Step 4: Pass the bool from the gizmo's input window**

In `GLGizmoMove.cpp`, `on_render_input_window` (lines 287-291), change:
```cpp
    if (m_object_manipulation)
        m_object_manipulation->do_render_move_window(m_imgui, "Move", x, y, bottom_limit);
```
to:
```cpp
    if (m_object_manipulation)
        m_object_manipulation->do_render_move_window(m_imgui, "Move", x, y, bottom_limit, &m_isolate_other_objects);
```

- [ ] **Step 5: Load the persisted value when the gizmo activates**

In `GLGizmoMove.cpp`, `on_set_state` (lines 83-89), in the `if (get_state() == On)` branch, add after `change_cs_by_selection();`:
```cpp
        m_isolate_other_objects = wxGetApp().app_config->get_bool("move_isolate_others");
```

- [ ] **Step 6: Build (compile gate)**

Run the build command from the Build note. Expected: `** BUILD SUCCEEDED **`. Fix any compile error and rebuild. Do not launch the app.

- [ ] **Step 7: Commit**

```bash
git add src/slic3r/GUI/Gizmos/GizmoObjectManipulation.hpp src/slic3r/GUI/Gizmos/GizmoObjectManipulation.cpp src/slic3r/GUI/Gizmos/GLGizmoMove.hpp src/slic3r/GUI/Gizmos/GLGizmoMove.cpp
git commit -m "feat: add persistent 'Fade other objects' toggle to Move tool

Checkbox in the Move panel backed by a GLGizmoMove3D bool, persisted to
app_config (move_isolate_others) and loaded when the gizmo activates. No
rendering effect yet — that lands in the next change.

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Task 2: Apply the fade to non-selected objects

**Files:**
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMove.hpp` — add the faded-state map + 2 method declarations.
- Modify: `src/slic3r/GUI/Gizmos/GLGizmoMove.cpp` — define the methods; call from `on_render` and `on_set_state`.

- [ ] **Step 1: Add the faded-state map and method declarations to the header**

In `GLGizmoMove.hpp`, add `#include <map>` near the top (after the existing includes, e.g. after line 6 `#include "GizmoObjectManipulation.hpp"`):
```cpp
#include <map>
```

Then, in the `class GLGizmoMove3D` private section, add right after the `m_isolate_other_objects` member from Task 1:
```cpp
    // Volumes currently faded by the isolate toggle, with their saved originals,
    // keyed by CompositeID so restore survives volume-vector reallocation.
    struct FadedVolumeState { ColorRGBA saved_color; bool saved_force_transparent = false; };
    std::map<GLVolume::CompositeID, FadedVolumeState> m_faded_volumes;
```

And add two private method declarations (e.g. in the existing `private:` method block near `calc_projection`):
```cpp
    // Reconcile per-frame: fade every non-selected model volume when the toggle
    // is on, and un-fade volumes that are no longer targets.
    void update_object_fade();
    // Restore every faded volume to its saved original and clear the record.
    void restore_object_fade();
```

- [ ] **Step 2: Define the two methods in the .cpp**

In `GLGizmoMove.cpp`, add these definitions just before the closing `} // namespace GUI` (after `change_cs_by_selection`, around line 341):
```cpp
void GLGizmoMove3D::update_object_fade()
{
    const Selection& selection = m_parent.get_selection();
    unsigned int i = 0;
    for (GLVolume* v : m_parent.get_volumes().volumes) {
        const bool is_target = m_isolate_other_objects
                            && v->object_idx() >= 0 && v->volume_idx() >= 0 && !v->is_wipe_tower
                            && !selection.contains_volume(i);
        const auto it = m_faded_volumes.find(v->composite_id);
        const bool recorded = it != m_faded_volumes.end();
        if (is_target && !recorded) {
            m_faded_volumes[v->composite_id] = { v->color, v->force_transparent };
            const ColorRGBA c = v->color;
            v->color = ColorRGBA(c.r(), c.g(), c.b(), 0.35f);
            v->force_transparent = true;
            v->set_render_color();
        }
        else if (!is_target && recorded) {
            v->color = it->second.saved_color;
            v->force_transparent = it->second.saved_force_transparent;
            v->set_render_color();
            m_faded_volumes.erase(it);
        }
        ++i;
    }
}

void GLGizmoMove3D::restore_object_fade()
{
    if (m_faded_volumes.empty())
        return;
    for (GLVolume* v : m_parent.get_volumes().volumes) {
        const auto it = m_faded_volumes.find(v->composite_id);
        if (it != m_faded_volumes.end()) {
            v->color = it->second.saved_color;
            v->force_transparent = it->second.saved_force_transparent;
            v->set_render_color();
        }
    }
    m_faded_volumes.clear();
}
```

- [ ] **Step 3: Drive the reconciliation each frame from on_render**

In `GLGizmoMove.cpp`, `on_render()` ends at the closing `}` on line 273 (after the grabber-connection rendering). Add `update_object_fade();` as the LAST statement of `on_render`, immediately before that closing brace:
```cpp
        }
    }

    update_object_fade();
}
```
(The two `}` above close the existing inner blocks; `update_object_fade();` is the final statement of the function body. Confirm by reading the end of `on_render` before editing.)

- [ ] **Step 4: Restore on gizmo deactivate**

In `GLGizmoMove.cpp`, `on_set_state` currently has only an `if (get_state() == On) { ... }` block. Add an `else if` for the Off transition so the fade is cleared when the tool closes:
```cpp
void GLGizmoMove3D::on_set_state() {
    if (get_state() == On) {
        m_last_selected_obejct_idx = -1;
        m_last_selected_volume_idx = -1;
        change_cs_by_selection();
        m_isolate_other_objects = wxGetApp().app_config->get_bool("move_isolate_others");
    }
    else if (get_state() == Off) {
        restore_object_fade();
    }
}
```
(This keeps the Task 1 `m_isolate_other_objects = ...` load line inside the `On` branch and adds the new `Off` branch.)

- [ ] **Step 5: Build (compile gate)**

Run the build command from the Build note. Expected: `** BUILD SUCCEEDED **`. Fix any compile error and rebuild. Do not launch the app.

- [ ] **Step 6: Manual verification (human)**

1. Plate with several objects → select one → open Move → enable "Fade other objects": all other objects become translucent (keeping their colors); the selected one stays solid.
2. Select a different object while still in Move → fade set updates (new one solid, previous one fades).
3. Multi-select two objects → both solid, the rest fade.
4. Toggle off → everything snaps back opaque. Close Move → opaque.
5. Reopen OrcaSlicer → toggle state remembered.
6. Single-object plate → enabling fades nothing. Wipe tower / bed never fade.

- [ ] **Step 7: Commit**

```bash
git add src/slic3r/GUI/Gizmos/GLGizmoMove.hpp src/slic3r/GUI/Gizmos/GLGizmoMove.cpp
git commit -m "feat: fade non-selected objects while Move tool isolate is on

on_render reconciles each frame which scene volumes are faded (all model
volumes not in the selection), lowering alpha to 0.35 + force_transparent
and restoring originals via a CompositeID-keyed map. Cleared on gizmo
close. Selected object(s), wipe tower, and bed are never faded.

Co-Authored-By: Claude Opus 4.8 (1M context) <noreply@anthropic.com>"
```

---

## Self-Review Notes

- **Spec coverage:** toggle + persistence via app_config + load on activate (Task 1) ✓; checkbox in Move panel only, label "Fade other objects" ✓; fade targets = non-selected model volumes via `contains_volume`, excluding wipe tower / `object_idx()<0` / `volume_idx()<0` (Task 2 Step 2) ✓; own color + 0.35 alpha + `force_transparent`, no `force_native_color` ✓; per-frame reconciliation handles selection change + multi-select + toggle-off ✓; `restore_object_fade` on gizmo close ✓; CompositeID-keyed pointer-safe restore ✓; single-object/no-op + wipe-tower exclusion covered by the target predicate ✓.
- **Type consistency:** `update_object_fade()` / `restore_object_fade()` declared (Task 2 Step 1) and defined (Step 2) and called (Steps 3,4) identically. `m_isolate_other_objects` introduced in Task 1 Step 3, used in Task 1 Steps 4-5 and Task 2 Step 2. `FadedVolumeState{ColorRGBA saved_color; bool saved_force_transparent;}` defined once and used consistently. `do_render_move_window` new param `bool* isolate_other_objects = nullptr` matches between decl (Task 1 Step 1) and def (Step 2) and call (Step 4).
- **No placeholders:** every code/command step is concrete.
- **Persistence path:** immediate save on toggle (checkbox handler, Task 1 Step 2) + load on activate (Task 1 Step 5 / Task 2 Step 4) — satisfies "persist across sessions" without relying on a close event.

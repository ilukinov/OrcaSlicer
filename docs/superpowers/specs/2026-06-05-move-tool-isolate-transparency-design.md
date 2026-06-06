# Move Tool — Fade Other Objects (Isolate Transparency)

**Date:** 2026-06-05
**Branch:** `feature/move-tool-isolate-transparency`
**Component:** `GLGizmoMove3D` (`src/slic3r/GUI/Gizmos/GLGizmoMove.{hpp,cpp}`)
**Pattern reuse:** the Mesh Boolean see-through transparency approach (color + `force_transparent` + `set_render_color()`, restored via `GLVolume::CompositeID`).

## Problem

When moving an object on a crowded plate, surrounding objects obscure it. The
user wants an opt-in toggle in the Move tool that renders every other object
semi-transparent so the object being moved stands out, keeping spatial context.

## Goal

Add a persistent checkbox to the Move tool panel. When enabled, all model
objects **except the current selection** (the object(s) being moved) render
translucent — keeping their own colors — for as long as the Move tool is open.

## Non-goals

- No change to move behavior, snapping, or the manipulation fields.
- No recoloring/tinting of faded objects (preserve their own color).
- The bed, wipe tower, and non-model auxiliary geometry are not faded.
- No transparency on the selected (moved) object(s).

## Design

### Toggle & persistence

- New member `bool m_isolate_other_objects = false;` on `GLGizmoMove3D`.
- Rendered as a checkbox in the Move panel via the existing ImGui idiom
  `m_imgui->bbl_checkbox(_L("Fade other objects"), m_isolate_other_objects)`.
  The Move panel is produced by `on_render_input_window`, which currently
  delegates to `GizmoObjectManipulation::do_render_move_window()`; the checkbox
  is added to the Move tool's panel (exact insertion point — appended within the
  same window vs. a small addition to `do_render_move_window` — is settled at
  plan time after reading that function; it must appear only for the Move tool,
  not other gizmos that share `GizmoObjectManipulation`).
- Persistence via `app_config` key `"move_isolate_others"`: loaded into the
  member when the gizmo turns On (`on_set_state`), and written with
  `app_config->set_bool(...)` whenever the checkbox changes. Default off on first
  use.
- Turning the checkbox off immediately restores all faded volumes (calls
  `restore_all()`).

### Fade targets

In `on_render` (called every frame while the gizmo is active), iterate
`m_parent.get_volumes().volumes` with index `i`. A volume is a **fade target**
when ALL hold:
- `m_isolate_other_objects` is true,
- it is a real model object volume: `composite_id.object_id >= 0` and not the
  wipe tower (`!is_wipe_tower`),
- it is NOT selected: `!m_parent.get_selection().contains_volume(i)`
  (`contains_volume` takes the scene-volume index — the position in the
  `volumes` vector).

Selected volumes (the moved object, including multi-selection) stay fully
opaque.

### Fade appearance — own color, translucent

For each fade target, preserve RGB and lower alpha to **0.35**, set
`force_transparent = true`, and call `set_render_color()`:
```cpp
ColorRGBA c = v->color;
v->color = ColorRGBA(c.r(), c.g(), c.b(), 0.35f);
v->force_transparent = true;
v->set_render_color();
```
`force_native_color` is intentionally NOT set: faded volumes are non-selected,
so they already render with their normal color (including any out-of-bounds
tint), and the `force_transparent` tail of `set_render_color` applies the
lowered alpha. The render loop routes a volume with transparent `render_color`
into the transparent pass automatically (`3DScene.cpp` `volumes_to_render`); no
custom draw code.

### Lifecycle / restore

State tracked in a member:
```cpp
struct FadedState { ColorRGBA saved_color; bool saved_force_transparent; };
std::map<GLVolume::CompositeID, FadedState> m_faded_volumes;
```
(`GLVolume::CompositeID` has `operator<`, so it is a valid map key.)

A single reconciliation pass in `on_render` (the same loop that classifies
targets):
- target not yet in `m_faded_volumes` → save `{color, force_transparent}`, apply
  the fade, insert the record.
- a recorded volume that is no longer a target (now selected, or toggle off, or
  no longer a model volume) → restore `{color, force_transparent}`,
  `set_render_color()`, erase the record.

`restore_all()` — iterate `m_faded_volumes`, re-find each volume by
`composite_id` in `m_parent.get_volumes().volumes`, restore its saved fields and
`set_render_color()`, then clear the map. Records whose volume can no longer be
found are skipped (safe no-op). `restore_all()` is invoked when:
- the gizmo deactivates (`on_set_state(EState::Off)`),
- the checkbox is switched from on to off.

This covers selection changes (handled per-frame by the reconciliation pass),
multi-select, object deletion (stale record skipped on restore), and tool close.

### Why per-volume save/restore (not a global flag)

`force_transparent` alone does not fade an opaque volume (its alpha comes from
`color.a`, which is 1.0 for opaque objects), so the alpha must be lowered on the
volume's `color`. That requires saving and restoring each affected volume's
original color — hence the `CompositeID`-keyed map, mirroring the boolean
feature's pointer-safe restore but scaled to many volumes.

## Scope & boundaries

Confined to `GLGizmoMove.{hpp,cpp}` plus one `app_config` key. If a minimal hook
is needed in `GizmoObjectManipulation::do_render_move_window` to host the
checkbox, it is limited to the Move panel. No changes to `3DScene`, `Selection`,
or the render pipeline. No serialization/`.3mf` impact (transient render state +
a UI config key only).

## Verification (manual)

This is gizmo UI + rendering with no automated test harness.
1. Plate with several objects → select one → open Move → enable "Fade other
   objects": all other objects become translucent (keeping their colors); the
   selected one stays solid.
2. Select a different object (still in Move) → the fade set updates: the newly
   selected one becomes solid, the previously selected one fades.
3. Multi-select two objects → both stay solid, the rest fade.
4. Toggle off → everything snaps back opaque. Close the Move tool → opaque.
5. Reopen OrcaSlicer → the toggle state is remembered (persisted).
6. Single-object plate → enabling the toggle fades nothing (no-op).
7. Wipe tower / bed are never faded.

# Mesh Boolean — Dropdown Part Picker

**Date:** 2026-06-05
**Branch:** `feature/mesh-boolean-dropdown-picker`
**Component:** `GLGizmoMeshBoolean` (`src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.{hpp,cpp}`)

## Problem

In the Mesh Boolean gizmo, the two operands (Part 1 / Part 2, internally
"source" and "tool") can currently be chosen **only** by clicking the mesh in
the 3D view. For objects with many or overlapping parts, hitting the exact part
with a 3D click is awkward. Users want to pick operands from a list of the
object's parts instead.

## Goal

Add a dropdown part-picker to each operand slot in the gizmo panel, so operands
can be selected from a list of the object's parts **in addition to** the
existing 3D click. The two input methods are interchangeable and stay in sync.

## Non-goals

- No change to which volumes are eligible as operands (still all of the
  object's volumes — exactly the set a 3D click can already pick).
- No multi-select / two-at-once selection model.
- No changes to the boolean math, undo/redo, or the resulting-volume creation.
- No separate browser window / popup (a self-contained in-panel dropdown only).

## Approach

Chosen over two alternatives (intercepting object-list clicks; a "Browse…"
popup window) because it is the lowest-risk and smallest change: it lives
entirely inside the gizmo's own ImGui panel and touches no shared selection
code. Rejected alternatives:

- **Click in the side object list** — would require intercepting the
  `ObjectList` selection path and preventing the gizmo from deactivating when
  the 3D selection collapses to a single volume. Highest regression risk;
  couples `ObjectList` to gizmo internals.
- **Browse button + popup window** — a whole new dialog to build and style;
  overkill for typical part counts.

## Scope & boundaries

All changes are confined to `GLGizmoMeshBoolean.{hpp,cpp}`. **No changes** to
`ObjectList`, `Selection`, `GLCanvas3D`, or any event plumbing. The gizmo
already has the full part list available via
`m_c->selection_info()->model_object()->volumes`.

## Design

### Shared selection helper

Extract a private helper that both input methods call, so they share one code
path and cannot drift:

```cpp
// Sets mv + volume_idx + trafo for the chosen slot, preserving the existing
// "same volume can't be both slots" reset invariant, and advances
// m_selecting_state. as_source == true fills the source slot, else the tool.
void select_volume(int volume_idx, bool as_source);
```

- For `as_source`: set `m_src.{volume_idx,trafo}`, call `set_src_volume(mv)`
  (which already clears `m_tool` if it was the same volume), and advance
  `m_selecting_state` to `SelectTool` (mirrors current 3D auto-advance).
- For tool: set `m_tool.{volume_idx,trafo}`, call `set_tool_volume(mv)`.
- `trafo` is the volume matrix `mo->volumes[volume_idx]->get_matrix()`, exactly
  as `gizmo_event()` computes it today.

`gizmo_event()` (the 3D-click path) is refactored to call this helper instead of
inlining the three field assignments, so the 3D path behavior is unchanged.

### UI change (`on_render_input_window`)

For each slot, replace the `"Select"` selectable with an ImGui combo:

- **Preview text:** the slot's current volume name, or `"Select a part..."`
  when the slot is empty.
- **Items:** iterate `model_object()->volumes`; label each by `name`, with a
  unique `##<idx>` ImGui id suffix to disambiguate duplicate names, and a
  `"Part <N>"` fallback label for volumes with an empty name.
- **On select:** call `select_volume(idx, as_source)` for that slot.
- **On open:** set `m_selecting_state` to that slot so a subsequent 3D click
  targets the slot the user is looking at.
- The existing `x` clear button is kept (it resets the slot's `VolumeInfo`). The
  separate name-text label is folded into the combo preview (it would otherwise
  duplicate the preview).
- Combo styling follows the existing toolbar/gizmo style already used in the
  panel.

### Data flow & sync

```
dropdown pick ─┐
               ├─> select_volume(idx, as_source) ─> m_src / m_tool ─> existing
3D click ──────┘                                    bbox highlight + make_boolean
```

The combo preview reads `m_src`/`m_tool` every frame, so a 3D click immediately
updates what the dropdown shows, and a dropdown pick is reflected by the
existing bbox highlight — the two inputs stay in sync with no extra state.

## Edge cases

- **Duplicate part names:** unique `##<idx>` ImGui ids prevent collisions.
- **Empty part name:** display `"Part <N>"` fallback.
- **Same part for both slots:** existing `set_src_volume`/`set_tool_volume`
  reset logic clears the other slot; preserved.
- **Object switched / no model object:** existing `on_render` reset (on
  `last_mo != curr_mo`) clears both slots; combo falls back to the placeholder.

## Verification

This is ImGui gizmo UI with no unit-test harness. Verification is manual and
will be documented in the PR:

1. Build (`./build_release_macos.sh -s`), load a multi-part object, open the
   Mesh Boolean gizmo.
2. Pick Part 1 and Part 2 from the dropdowns → slots fill, bounding boxes
   highlight, operate button enables.
3. 3D-click a part → the corresponding dropdown updates to that part (sync).
4. Clear (`x`), switch operation tabs (Union/Difference/Intersection), and run
   each operation → results are correct.
5. Confirm the pure 3D-click workflow is unchanged (it shares `select_volume`).

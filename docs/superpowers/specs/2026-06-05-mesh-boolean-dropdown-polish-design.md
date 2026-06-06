# Mesh Boolean — Dropdown Styling + Difference See-Through

**Date:** 2026-06-05
**Branch:** `feature/mesh-boolean-dropdown-picker`
**Component:** `GLGizmoMeshBoolean` (`src/slic3r/GUI/Gizmos/GLGizmoMeshBoolean.{hpp,cpp}`)
**Builds on:** `docs/superpowers/specs/2026-06-05-mesh-boolean-dropdown-part-picker-design.md`

Two independent follow-up improvements to the just-added part-dropdown picker.

---

## Fix 1 — White dropdown background

### Problem
The part dropdown renders with a dark/black background. The gizmo panel uses
`ImGuiWrapper::push_toolbar_style`, whose dark theme gives the combo a
transparent frame and a dark `ImGuiCol_PopupBg` with white text. The dropdown
should have a white background.

### Design
Push a local ImGui style around each `BeginCombo` in the `part_combo` lambda and
pop it after the combo block. White background requires dark text for
readability, so both are set together. Scoped to the two combos only — the
surrounding panel labels keep their normal white-on-dark look.

Colors pushed (then popped, balanced count):

| ImGui color | Value | Purpose |
|---|---|---|
| `ImGuiCol_PopupBg` | `{1, 1, 1, 1}` (white) | open list background |
| `ImGuiCol_FrameBg` | `{1, 1, 1, 1}` (white) | closed combo box |
| `ImGuiCol_FrameBgHovered` | `{238/255, 238/255, 238/255, 1}` | closed box hover |
| `ImGuiCol_FrameBgActive` | `{238/255, 238/255, 238/255, 1}` | closed box active |
| `ImGuiCol_Text` | `{50/255, 58/255, 61/255, 1}` (dark) | readable on white |
| `ImGuiCol_Header` | `{0, 0.59, 0.53, 1}` (teal) | selected item highlight |
| `ImGuiCol_HeaderHovered` | `{0, 0.59, 0.53, 1}` (teal) | hovered item highlight |
| `ImGuiCol_HeaderActive` | `{0, 0.59, 0.53, 1}` (teal) | active item highlight |

That is 8 `PushStyleColor` calls; pop exactly 8 after the combo block. The dark
text applies only inside the combo (preview text + list items); it is pushed
before `BeginCombo` and popped after, so it covers both the closed preview and
the open list.

### Verification (manual)
Open the gizmo, open a part dropdown: the closed box and the open list are
white, item text is dark and readable, the selected/hovered item shows the teal
highlight. Surrounding labels ("Part 1", etc.) are unchanged.

---

## Fix 2 — See-through source volume in Difference mode

### Problem
When subtracting one part from another where the tool part sits inside the
source part, the opaque source hides the tool. The user wants the source
("Subtract from") part rendered translucent so the inner tool part is visible —
similar to how negative parts look, but tinted green to distinguish it.

### Design

**Trigger.** While the gizmo is active, `m_operation_mode == Difference` AND a
source volume is selected (`m_src.mv != nullptr`). Activates as soon as the
source is picked (before the tool is chosen) so the user can see into the source
to locate and pick the inner part via the dropdown.

**Effect.** On the source `GLVolume`, set:
- `color = {0.3f, 0.7f, 0.4f, 0.4f}` — greenish, 0.4 alpha (same opacity as
  negative parts, distinct hue).
- `force_native_color = true` — use the volume's own color, ignoring
  selection/hover tint.
- `force_transparent = true` — apply the alpha channel.

The existing render machinery handles the rest: `GLVolumeCollection::render`
recomputes `render_color` from `color` + these flags every frame
(`3DScene.cpp:1072`), and `volumes_to_render` routes a volume with a transparent
`render_color` into the transparent pass (`3DScene.cpp:951,956-958`). No custom
draw code is needed. The tool and all other parts render normally.

**Where.** In `GLGizmoMeshBoolean::on_render()`, which already iterates the
selection's volumes and identifies the source `GLVolume` (the one with
`volume_idx == m_src.volume_idx`) to draw its bounding box. The override is
applied to that same volume in that loop. The source's white bounding box
continues to be drawn on top of the translucent volume (kept, per design
decision).

**Restore (pointer-safe).** Raw `GLVolume*` can be invalidated when the scene
rebuilds, so restoration does not rely on a stored pointer. The gizmo stores:
- a flag `m_src_transparency_applied`,
- the applied volume's identity as `GLVolume::CompositeID m_transparent_volume_id`,
- the saved originals: `ColorRGBA m_saved_src_color`, `bool m_saved_force_transparent`,
  `bool m_saved_force_native_color`.

Restore re-finds the volume by scanning `m_parent.get_volumes().volumes` for a
matching `composite_id` and writes the three saved fields back (then calls
`set_render_color()`). It is invoked when any of these become true:
- operation mode changes away from `Difference`,
- the source is cleared or changed to a different volume,
- the active object changes (the `last_mo` change branch in `on_render`),
- the gizmo deactivates (`on_set_state(EState::Off)`, BEFORE it resets `m_src`).

If no volume matches the saved id (e.g. the source was consumed by an executed
boolean op), restore is a safe no-op and the flag is cleared.

**Logic per `on_render` frame:**
1. Determine `should_apply = (m_operation_mode == Difference && m_src.mv)`.
2. Find the current source `GLVolume` (already done for the bbox).
3. If `m_src_transparency_applied` and (`!should_apply` OR the target volume's
   composite id differs from `m_transparent_volume_id`): restore first.
4. If `should_apply` and not currently applied to that volume: save originals,
   record composite id, apply the override, set the flag.

### Interaction note
Picking the inner tool part is done via the **part dropdown** (the previously
added feature); 3D-ray picking still hits the solid outer mesh first, so the
see-through is a purely visual aid that pairs with the dropdown. Raycasting/
picking behavior is unchanged.

### Verification (manual)
1. Create an object with one part fully inside another. Select it, open Mesh
   Boolean, choose **Difference**.
2. Pick the outer part as "Subtract from" → it turns translucent green and the
   inner part is visible through it.
3. Pick the inner part as "Subtract with" via the dropdown; run Difference →
   correct subtracted result.
4. Confirm the source returns to normal opaque rendering when: switching to
   Union/Intersection, clearing the source, switching to another object, and
   closing the gizmo.
5. Confirm Union and Intersection never make the source translucent.

---

## Scope & boundaries
Both fixes are confined to `GLGizmoMeshBoolean.{hpp,cpp}`. No changes to
`3DScene`, `Selection`, `ObjectList`, or `ImGuiWrapper`. Backward compatibility
unaffected (no serialization changes). The transparency override is transient
render state, never persisted.

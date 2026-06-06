#ifndef slic3r_GLGizmoMeshBoolean_hpp_
#define slic3r_GLGizmoMeshBoolean_hpp_

#include "GLGizmoBase.hpp"
#include "GLGizmosCommon.hpp"
#include "libslic3r/Model.hpp"

namespace Slic3r {

namespace GUI {

enum class MeshBooleanSelectingState {
    Undef,
    SelectSource,
    SelectTool,

};
enum class MeshBooleanOperation{
    Undef,
    Union,
    Difference,
    Intersection,
};
struct VolumeInfo {
    ModelVolume* mv{ nullptr };
    int volume_idx{-1};
    Transform3d trafo;
    void reset() {
        mv = nullptr;
        volume_idx = -1;
        trafo = Transform3d::Identity();
    };
    template<class Archive>
    void serialize(Archive& ar) {
        ar(volume_idx, trafo);
    }

    std::optional<TriangleSelector::SavedPainting> save_painting() const;
};
class GLGizmoMeshBoolean : public GLGizmoBase
{
public:
    GLGizmoMeshBoolean(GLCanvas3D& parent, const std::string& icon_filename, unsigned int sprite_id);
    ~GLGizmoMeshBoolean();

    void set_enable(bool enable) { m_enable = enable; }
    bool get_enable() { return m_enable; }
    MeshBooleanSelectingState get_selecting_state() { return m_selecting_state; }
    void set_src_volume(ModelVolume* mv) { 
        m_src.mv = mv;
        if (m_src.mv == m_tool.mv)
            m_tool.reset();
    }
    void set_tool_volume(ModelVolume* mv) { 
        m_tool.mv = mv;
        if (m_tool.mv == m_src.mv)
            m_src.reset();
    }

    bool gizmo_event(SLAGizmoEventType action, const Vec2d &mouse_position, bool shift_down, bool alt_down, bool control_down);

    /// <summary>
    /// Implement when want to process mouse events in gizmo
    /// Click, Right click, move, drag, ...
    /// </summary>
    /// <param name="mouse_event">Keep information about mouse click</param>
    /// <returns>Return True when use the information and don't want to
    /// propagate it otherwise False.</returns>
    bool on_mouse(const wxMouseEvent &mouse_event) override;

protected:
    virtual bool on_init() override;
    virtual std::string on_get_name() const override;
    virtual bool on_is_activable() const override;
    virtual void on_render() override;
    virtual void on_set_state() override;
    virtual CommonGizmosDataID on_get_requirements() const override;
    virtual void on_render_input_window(float x, float y, float bottom_limit);

    void on_load(cereal::BinaryInputArchive &ar) override;
    void on_save(cereal::BinaryOutputArchive &ar) const override;

private:
    bool m_enable{ false };
    MeshBooleanOperation m_operation_mode;
    MeshBooleanSelectingState m_selecting_state;
    bool m_diff_delete_input = false;
    bool m_inter_delete_input = false;
    VolumeInfo m_src;
    VolumeInfo m_tool;

    // Difference-mode see-through: the source volume is rendered translucent
    // green while m_operation_mode == Difference and a source is selected.
    bool                  m_src_transparency_applied = false;
    GLVolume::CompositeID m_transparent_volume_id{};
    ColorRGBA             m_saved_src_color{};
    bool                  m_saved_force_transparent  = false;
    bool                  m_saved_force_native_color = false;

    // Fill the source (as_source == true) or tool slot with the object's
    // volume at volume_idx: sets mv + volume_idx + trafo and preserves the
    // "same volume can't be both slots" invariant. Selecting the source also
    // advances the selecting state to SelectTool; selecting the tool leaves it.
    // Re-fetches the model object and bounds-checks volume_idx so it is a safe,
    // reusable entry point for both the 3D-click path and the dropdown picker.
    void select_volume(int volume_idx, bool as_source);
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
    void generate_new_volume(bool delete_input, TriangleMesh& mesh_result, const std::vector<std::optional<TriangleSelector::SavedPainting>>& saved_paintings);
};

} // namespace GUI
} // namespace Slic3r

#endif // slic3r_GLGizmoMeshBoolean_hpp_
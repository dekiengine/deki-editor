#pragma once

#include <cstdint>

#include <deki-editor/EditorExport.h>
#include <deki/Engine.h>  // Deki::ColorFormat
#include <deki/Vector.h>
#include <deki/providers/Rect.h>
namespace Deki
{
class Object;
class Scene;
class ICamera;
}
struct ImDrawList;

namespace DekiEditor
{

/// Everything BeginObject() needs to set up an object's gizmo context.
struct SceneViewContext
{
    Deki::Object* object = nullptr;
    ImDrawList* drawList = nullptr;
    float screenX = 0.0f;
    float screenY = 0.0f;
    float worldX = 0.0f;
    float worldY = 0.0f;
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    float rotation = 0.0f;
    float zoom = 1.0f;            // Editor wheel zoom * dpi, without pixels-per-meter
    float pixelsPerMeter = 1.0f;  // Project pixels-per-meter (camera world scale)
    float displayWidth = 0.0f;
    float displayHeight = 0.0f;
    bool isSelected = false;
};

/// The scene view's current render context, for gizmo code to read:
///
///   auto& view = SceneView::Get();
///   float halfW = sprite->width * view.GetScaleX() * view.GetZoom() * 0.5f;
///
/// SceneViewPanel calls BeginObject/EndObject around each object's gizmos.
/// The scene itself is drawn by DekiRenderSystem.
class DEKI_EDITOR_API SceneView
{
public:
    static SceneView& Get();

    // =========================================================================
    // Current object state, valid between BeginObject and EndObject
    // =========================================================================

    /// Screen position of the object's centre.
    float GetScreenX() const { return m_ScreenX; }
    float GetScreenY() const { return m_ScreenY; }

    float GetWorldX() const { return m_WorldX; }
    float GetWorldY() const { return m_WorldY; }

    /// World scale.
    float GetScaleX() const { return m_ScaleX; }
    float GetScaleY() const { return m_ScaleY; }

    /// Rotation in radians, engine convention.
    float GetRotation() const { return m_Rotation; }

    /// View zoom: editor wheel zoom * dpi, without pixels-per-meter.
    float GetZoom() const { return m_Zoom; }

    /// Pixels per meter of the scene view: the project's art density.
    float GetPixelsPerMeter() const { return m_PixelsPerMeter; }

    /// World meters to screen pixels (zoom * pixelsPerMeter). Use it for any
    /// gizmo size given in world units (the camera's visible area, an emission
    /// shape's radius). For accents of fixed screen size (crosshairs, handle
    /// dots) use GetZoom().
    float GetWorldToScreenScale() const { return m_Zoom * m_PixelsPerMeter; }

    /// Display size for the current component.
    float GetDisplayWidth() const { return m_DisplayWidth; }
    float GetDisplayHeight() const { return m_DisplayHeight; }

    bool IsCurrentObjectSelected() const { return m_IsSelected; }

    Deki::Object* GetCurrentObject() const { return m_CurrentObject; }

    // =========================================================================
    // Preview screen, set by the editor each frame
    // =========================================================================

    /// Width in pixels of the screen the Play view previews: the resolution
    /// picked in its toolbar, or for an aspect ratio, the panel's size at that
    /// ratio. Play mode runs at it, and gizmos use it to show what that screen
    /// sees. 320 until the Play view has set it.
    int GetPreviewWidth() const { return m_PreviewWidth > 0 ? m_PreviewWidth : 320; }

    /// Height in pixels of the previewed screen (see GetPreviewWidth).
    int GetPreviewHeight() const { return m_PreviewHeight > 0 ? m_PreviewHeight : 240; }

    /// Pixel format of the previewed screen. Play mode renders in it, and the
    /// Scene view, so both show what that screen can.
    Deki::ColorFormat GetPreviewFormat() const { return m_PreviewFormat; }
    void SetPreviewFormat(Deki::ColorFormat format) { m_PreviewFormat = format; }

    /// How the previewed screen shows a picture: in colour, or as an e-ink
    /// panel does, its few inks ordered-dithered. The views draw in colour and
    /// show it this way; nothing in the game changes.
    enum class PreviewLook : uint8_t
    {
        Colour = 0,
        EinkMono = 1,    // black and white
        EinkGrey4 = 2,   // 4 greys
        EinkGrey16 = 3,  // 16 greys
        EinkRed = 4,     // black, white and red
    };
    PreviewLook GetPreviewLook() const { return m_PreviewLook; }
    void SetPreviewLook(PreviewLook look) { m_PreviewLook = look; }

    /// Previews a screen of this size. The Play view calls it every frame.
    void SetPreviewSize(int width, int height)
    {
        m_PreviewWidth = width;
        m_PreviewHeight = height;
    }

    // =========================================================================
    // Gizmo drawing, in screen pixels
    //
    // These wrap the internal draw list so package gizmos never touch ImGui.
    // Colours are packed with Rgba(). Outside BeginObject/EndObject there is no
    // draw list and they do nothing.
    // =========================================================================

    /// Packs an RGBA colour (components 0-255) for the Draw* methods.
    static uint32_t Rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
    {
        return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(g) << 8) |
               static_cast<uint32_t>(r);
    }

    void DrawLine(float x0, float y0, float x1, float y1, uint32_t rgba, float thickness = 1.0f);
    void DrawRect(float x0, float y0, float x1, float y1, uint32_t rgba, float thickness = 1.0f, float rounding = 0.0f);
    void DrawRectFilled(float x0, float y0, float x1, float y1, uint32_t rgba, float rounding = 0.0f);
    void DrawCircle(float cx, float cy, float radius, uint32_t rgba, float thickness = 1.0f);
    void DrawCircleFilled(float cx, float cy, float radius, uint32_t rgba);

    // =========================================================================
    // Gizmo handles
    // =========================================================================

    /// Whether the pointer is over the scene canvas and free to act on it.
    /// A gizmo checks this before reacting to the mouse.
    bool IsPointerOnCanvas() const { return m_PointerOnCanvas; }

    /// A gizmo calls this every frame the pointer is on one of its handles, or
    /// a handle is being dragged: a click then goes to the handle instead of
    /// selecting or moving an object.
    void ClaimMouse() { m_MouseClaimed = true; }

    // =========================================================================
    // Internal: called by SceneObjectRenderer
    // =========================================================================

    /// Sets the context for one object's gizmos, from `ctx`.
    void BeginObject(const SceneViewContext& ctx);

    void EndObject();

    void SetPointerOnCanvas(bool onCanvas) { m_PointerOnCanvas = onCanvas; }
    bool IsMouseClaimed() const { return m_MouseClaimed; }
    void ClearMouseClaim() { m_MouseClaimed = false; }

    // =========================================================================
    // The 3D view
    //
    // Where the Scene view draws in 3D, it calls the selected object's
    // OnDrawGizmosSelected after the picture, with these set, so a package
    // can work in the world: a terrain's brush follows the mouse over the
    // ground. Its Draw* calls are in screen pixels, as in 2D; a claimed
    // mouse (ClaimMouse) neither picks nor moves objects.
    // =========================================================================

    /// Whether the Scene view draws in 3D this frame.
    bool Is3D() const { return m_Is3D; }
    /// The eye and the way from it through the mouse, in world space. False
    /// in 2D.
    bool MouseRay(Deki::Vector3& origin, Deki::Vector3& direction) const;
    /// A world point's screen pixel. False in 2D, or behind the eye.
    bool WorldToScreen(const Deki::Vector3& world, float& x, float& y) const;

    /// Internal: SceneView3D, each frame. `viewProjection` is column-major,
    /// as Deki::Mat4's m[column][row]; the canvas is in screen pixels.
    void Set3D(bool on, const float (&viewProjection)[4][4], const Deki::Vector3& eye,
               const Deki::Vector3& mouseDirection, float canvasX, float canvasY, float canvasWidth,
               float canvasHeight);
    /// Internal: the 2D view, each frame.
    void Leave3D() { m_Is3D = false; }
    /// Internal: the draw list gizmos draw into outside BeginObject.
    void SetDrawList(ImDrawList* drawList) { m_DrawList = drawList; }

private:
    SceneView() = default;
    ~SceneView() = default;

    SceneView(const SceneView&) = delete;
    SceneView& operator=(const SceneView&) = delete;

    Deki::Object* m_CurrentObject = nullptr;
    ImDrawList* m_DrawList = nullptr;

    float m_ScreenX = 0.0f;
    float m_ScreenY = 0.0f;
    float m_WorldX = 0.0f;
    float m_WorldY = 0.0f;
    float m_ScaleX = 1.0f;
    float m_ScaleY = 1.0f;
    float m_Rotation = 0.0f;
    float m_Zoom = 1.0f;
    float m_PixelsPerMeter = 1.0f;
    float m_DisplayWidth = 0.0f;
    float m_DisplayHeight = 0.0f;
    bool m_IsSelected = false;

    int m_PreviewWidth = 0;
    int m_PreviewHeight = 0;
    Deki::ColorFormat m_PreviewFormat = Deki::ColorFormat::ARGB8888;

    bool m_PointerOnCanvas = false;
    bool m_MouseClaimed = false;

    // The 3D view's, last: a package built before them reads the members
    // above where they were.
    bool m_Is3D = false;
    float m_ViewProjection[4][4] = {};
    Deki::Vector3 m_Eye;
    Deki::Vector3 m_MouseDirection;
    float m_CanvasX = 0.0f;
    float m_CanvasY = 0.0f;
    float m_CanvasWidth = 0.0f;
    float m_CanvasHeight = 0.0f;

    PreviewLook m_PreviewLook = PreviewLook::Colour;
};

/// Draws only `areas` of a picture of `scene` seen through `camera`, in
/// `buffer` (`width` x `height` pixels in `format`), exactly as a whole picture
/// would draw them, and writes nothing outside them. The caller clears them
/// first. Returns false when it cannot, and then draws nothing. With no areas
/// it only says whether it can.
///
/// The Scene view uses it to move its picture with the view and draw only
/// what the move uncovered. The rendering package sets it.
using SceneAreaRenderer = bool (*)(Deki::Scene* scene, Deki::ICamera* camera, uint8_t* buffer, int32_t width,
                                   int32_t height, Deki::ColorFormat format, const Deki::Rect* areas,
                                   int32_t areaCount);

/// Sets the area renderer, or clears it with null (before its package unloads).
DEKI_EDITOR_API void SetSceneAreaRenderer(SceneAreaRenderer renderer);

/// The area renderer, or null when no package set one.
DEKI_EDITOR_API SceneAreaRenderer GetSceneAreaRenderer();

}  // namespace DekiEditor

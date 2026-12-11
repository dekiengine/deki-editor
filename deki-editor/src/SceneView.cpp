#ifdef DEKI_EDITOR

#include <deki-editor/SceneView.h>
#include "imgui.h"

namespace DekiEditor
{

// ============================================================================
// Singleton Implementation
// ============================================================================

SceneView& SceneView::Get()
{
    static SceneView s_Instance;
    return s_Instance;
}

// ============================================================================
// State Management
// ============================================================================

void SceneView::BeginObject(const SceneViewContext& ctx)
{
    m_CurrentObject = ctx.object;
    m_DrawList = ctx.drawList;
    m_ScreenX = ctx.screenX;
    m_ScreenY = ctx.screenY;
    m_WorldX = ctx.worldX;
    m_WorldY = ctx.worldY;
    m_ScaleX = ctx.scaleX;
    m_ScaleY = ctx.scaleY;
    m_Rotation = ctx.rotation;
    m_Zoom = ctx.zoom;
    m_PixelsPerMeter = ctx.pixelsPerMeter;
    m_DisplayWidth = ctx.displayWidth;
    m_DisplayHeight = ctx.displayHeight;
    m_IsSelected = ctx.isSelected;
}

// ============================================================================
// Gizmo Drawing. Packages call these instead of ImGui; they draw into the
// current ImDrawList and do nothing when there is none.
// ============================================================================

void SceneView::DrawLine(float x0, float y0, float x1, float y1, uint32_t rgba, float thickness)
{
    if (m_DrawList)
    {
        m_DrawList->AddLine(ImVec2(x0, y0), ImVec2(x1, y1), static_cast<ImU32>(rgba), thickness);
    }
}

void SceneView::DrawRect(float x0, float y0, float x1, float y1, uint32_t rgba, float thickness, float rounding)
{
    if (m_DrawList)
    {
        m_DrawList->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), static_cast<ImU32>(rgba), rounding, 0, thickness);
    }
}

void SceneView::DrawRectFilled(float x0, float y0, float x1, float y1, uint32_t rgba, float rounding)
{
    if (m_DrawList)
    {
        m_DrawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), static_cast<ImU32>(rgba), rounding);
    }
}

void SceneView::DrawCircle(float cx, float cy, float radius, uint32_t rgba, float thickness)
{
    if (m_DrawList)
    {
        m_DrawList->AddCircle(ImVec2(cx, cy), radius, static_cast<ImU32>(rgba), 0, thickness);
    }
}

void SceneView::DrawCircleFilled(float cx, float cy, float radius, uint32_t rgba)
{
    if (m_DrawList)
    {
        m_DrawList->AddCircleFilled(ImVec2(cx, cy), radius, static_cast<ImU32>(rgba));
    }
}

void SceneView::EndObject()
{
    m_CurrentObject = nullptr;
    m_DrawList = nullptr;
    m_ScreenX = 0.0f;
    m_ScreenY = 0.0f;
    m_WorldX = 0.0f;
    m_WorldY = 0.0f;
    m_ScaleX = 1.0f;
    m_ScaleY = 1.0f;
    m_Rotation = 0.0f;
    m_Zoom = 1.0f;
    m_PixelsPerMeter = 1.0f;
    m_DisplayWidth = 0.0f;
    m_DisplayHeight = 0.0f;
    m_IsSelected = false;
}

void SceneView::Set3D(bool on, const float (&viewProjection)[4][4], const Deki::Vector3& eye,
                      const Deki::Vector3& mouseDirection, float canvasX, float canvasY, float canvasWidth,
                      float canvasHeight)
{
    m_Is3D = on;
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            m_ViewProjection[c][r] = viewProjection[c][r];
        }
    }
    m_Eye = eye;
    m_MouseDirection = mouseDirection;
    m_CanvasX = canvasX;
    m_CanvasY = canvasY;
    m_CanvasWidth = canvasWidth;
    m_CanvasHeight = canvasHeight;
}

bool SceneView::MouseRay(Deki::Vector3& origin, Deki::Vector3& direction) const
{
    if (!m_Is3D)
    {
        return false;
    }
    origin = m_Eye;
    direction = m_MouseDirection;
    return true;
}

bool SceneView::WorldToScreen(const Deki::Vector3& p, float& x, float& y) const
{
    if (!m_Is3D)
    {
        return false;
    }
    const auto& m = m_ViewProjection;
    const float cx = m[0][0] * p.x + m[1][0] * p.y + m[2][0] * p.z + m[3][0];
    const float cy = m[0][1] * p.x + m[1][1] * p.y + m[2][1] * p.z + m[3][1];
    const float w = m[0][3] * p.x + m[1][3] * p.y + m[2][3] * p.z + m[3][3];
    if (w <= 1e-4f)
    {
        return false;
    }
    x = m_CanvasX + (cx / w * 0.5f + 0.5f) * m_CanvasWidth;
    y = m_CanvasY + (0.5f - cy / w * 0.5f) * m_CanvasHeight;
    return true;
}

namespace
{
SceneAreaRenderer s_AreaRenderer = nullptr;
}

void SetSceneAreaRenderer(SceneAreaRenderer renderer)
{
    s_AreaRenderer = renderer;
}

SceneAreaRenderer GetSceneAreaRenderer()
{
    return s_AreaRenderer;
}

}  // namespace DekiEditor

#endif  // DEKI_EDITOR

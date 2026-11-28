// The views' format picker (PreviewLook.h): kept apart from the dithering,
// which the tests build without ImGui.

#include "PreviewLook.h"

#include <deki-editor/Localization.h>
#include <deki-editor/TextureFormatResolve.h>

#include "imgui.h"
#include "imgui_internal.h"

namespace DekiEditor
{

namespace
{
struct Panel
{
    SceneView::PreviewLook look;
    const char* name;
};

constexpr Panel kPanels[] = {
    { SceneView::PreviewLook::EinkMono, TrMark("E-ink, black and white") },
    { SceneView::PreviewLook::EinkGrey4, TrMark("E-ink, 4 greys") },
    { SceneView::PreviewLook::EinkGrey16, TrMark("E-ink, 16 greys") },
    { SceneView::PreviewLook::EinkRed, TrMark("E-ink, black, white and red") },
};
}  // namespace

const char* PreviewFormatLabel(Deki::ColorFormat format, SceneView::PreviewLook look)
{
    for (const Panel& p : kPanels)
    {
        if (p.look == look)
        {
            return Tr(p.name);
        }
    }
    return ColorFormatName(format);
}

bool PreviewFormatItems(Deki::ColorFormat& format, SceneView::PreviewLook& look)
{
    bool picked = false;
    for (Deki::ColorFormat f : { Deki::ColorFormat::RGB565, Deki::ColorFormat::RGB565A8, Deki::ColorFormat::RGB888,
                                 Deki::ColorFormat::ARGB8888 })
    {
        if (ImGui::Selectable(ColorFormatName(f), look == SceneView::PreviewLook::Colour && format == f,
                              ImGuiSelectableFlags_SpanAvailWidth))
        {
            format = f;
            look = SceneView::PreviewLook::Colour;
            picked = true;
        }
    }
    ImGui::Separator();
    for (const Panel& p : kPanels)
    {
        if (ImGui::Selectable(Tr(p.name), look == p.look, ImGuiSelectableFlags_SpanAvailWidth))
        {
            // Drawn in full colour, shown in the panel's inks.
            format = Deki::ColorFormat::ARGB8888;
            look = p.look;
            picked = true;
        }
    }
    return picked;
}

}  // namespace DekiEditor

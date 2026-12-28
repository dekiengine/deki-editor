#include "PlayViewPanel.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>
#include "../PanelMaximize.h"
#include <deki-editor/EditorTheme.h>
#include <deki-editor/Localization.h>
#include <deki-editor/Motion.h>
#include <deki-editor/IconsTabler.h>
#include "EditorApp.h"
#include "inspector/InspectorUtils.h"
#include <nlohmann/json.hpp>
#include "core/Project.h"
#include <deki-editor/SceneView.h>
#include <deki-editor/EditorSettings.h>
#include <deki-editor/build/PlatformConfig.h>
#include <deki-editor/TextureFormatResolve.h>
#include "scene_view/EditModeRenderer.h"
#include "scene_view/PreviewLook.h"
#include "services/FrameCaptureService.h"
#include "services/TouchInput.h"
#include "InspectorPanel.h"
#include "SceneViewPanel.h"
#include <deki-editor/CommandHistory.h>
#include <iterator>
#include <utility>
#include <deki/assets/AssetManager.h>
#include <deki/Scene.h>
#include <deki/Object.h>
#include <deki/ICamera.h>
#include <deki/ScreenAnchor.h>
#include <deki/Engine.h>
#include "InputKeys.h"
#include "imgui.h"
#include "imgui_internal.h"  // ImGuiSelectableFlags_SpanAvailWidth
#include <deki-editor/EditorTexture.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace DekiEditor
{

using InspectorUtils::BeginPropertyRow;

// Where a w x h game image goes in the canvas. `scale` is canvas pixels per
// game pixel, which input mapping divides by.
struct FittedRect
{
    ImVec2 p1, p2;
    ImVec2 clipMin, clipMax;  // the canvas: a picture bigger than it is cropped
    float scale = 1.0f;       // canvas pixels per game pixel
};

// Places the picture at one game pixel per screen pixel (at the window's DPI),
// centred in the canvas. It is never scaled to fit: a screen bigger than the
// panel is cropped.
static FittedRect PlaceInCanvas(int w, int h, const ImVec2& canvasTopLeft, const ImVec2& avail)
{
    FittedRect r;
    r.scale = ImGui::GetWindowDpiScale();
    const float texW = std::round(w * r.scale);
    const float texH = std::round(h * r.scale);
    r.p1 = ImVec2(std::floor(canvasTopLeft.x + (avail.x - texW) * 0.5f),
                  std::floor(canvasTopLeft.y + (avail.y - texH) * 0.5f));
    r.p2 = ImVec2(r.p1.x + texW, r.p1.y + texH);
    r.clipMin = canvasTopLeft;
    r.clipMax = ImVec2(canvasTopLeft.x + avail.x, canvasTopLeft.y + avail.y);
    return r;
}

// Sharp pixels, clipped to the canvas, with its outline.
static void AddGameImage(ImDrawList* drawList, uint32_t texture, const FittedRect& fit)
{
    drawList->PushClipRect(fit.clipMin, fit.clipMax, true);
    EditorTexture::AddImageNearest(drawList, texture, fit.p1, fit.p2);
    drawList->AddRect(fit.p1, fit.p2, ImGui::ColorConvertFloat4ToU32(Palette::Line3), 0.0f, 0, 1.0f);
    drawList->PopClipRect();
}

PlayViewPanel::PlayViewPanel(EditorApp* app)
    : m_App(app),
      m_PreviewRenderer(std::make_unique<EditModeRenderer>())
{
}

PlayViewPanel::~PlayViewPanel() = default;

namespace
{
// Gamepads, read straight from SDL, as the keys a handheld's buttons send: the
// same table as deki-sdl3-integration's SDL3Gamepad, so a game plays the same
// in the Play view as in a desktop build.
// The keys the pads hold this frame: at most one of each of the 13 a pad sends.
// And their sticks, as sticks: the one pushed furthest on any pad, x and y
// from -1 to 1 with up positive, for games that read them (DekiInput::GetStick).
struct PadKeys
{
    uint32_t keys[16];
    int count = 0;
    float stickX[2] = {};
    float stickY[2] = {};
    void Add(uint32_t key)
    {
        if (count < 16 && !Has(key))
        {
            keys[count++] = key;
        }
    }
    bool Has(uint32_t key) const { return std::find(keys, keys + count, key) != keys + count; }
};

PadKeys GamepadKeys()
{
    static bool s_Started = false;
    static std::vector<SDL_Gamepad*> s_Pads;
    if (!s_Started)
    {
        s_Started = true;
        if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD))
        {
            DEKI_LOG_EDITOR("Play view: no gamepads (%s)", SDL_GetError());
        }
    }
    s_Pads.erase(std::remove_if(s_Pads.begin(), s_Pads.end(),
                                [](SDL_Gamepad* pad)
                                {
                                    if (SDL_GamepadConnected(pad))
                                    {
                                        return false;
                                    }
                                    SDL_CloseGamepad(pad);
                                    return true;
                                }),
                 s_Pads.end());
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i)
    {
        if (std::none_of(s_Pads.begin(), s_Pads.end(),
                         [&](SDL_Gamepad* pad) { return SDL_GetGamepadID(pad) == ids[i]; }))
        {
            if (SDL_Gamepad* pad = SDL_OpenGamepad(ids[i]))
            {
                s_Pads.push_back(pad);
            }
        }
    }
    SDL_free(ids);

    constexpr Sint16 kThreshold = 16000;
    PadKeys keys;
    for (SDL_Gamepad* pad : s_Pads)
    {
        auto button = [pad](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
        auto axis = [pad](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(pad, a); };
        auto add = [&](bool down, uint32_t key)
        {
            if (down)
            {
                keys.Add(key);
            }
        };
        add(button(SDL_GAMEPAD_BUTTON_DPAD_UP) || axis(SDL_GAMEPAD_AXIS_LEFTY) < -kThreshold, Deki::InputKeys::Up);
        add(button(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || axis(SDL_GAMEPAD_AXIS_LEFTY) > kThreshold, Deki::InputKeys::Down);
        add(button(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || axis(SDL_GAMEPAD_AXIS_LEFTX) < -kThreshold, Deki::InputKeys::Left);
        add(button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || axis(SDL_GAMEPAD_AXIS_LEFTX) > kThreshold, Deki::InputKeys::Right);
        add(button(SDL_GAMEPAD_BUTTON_SOUTH) || button(SDL_GAMEPAD_BUTTON_START), Deki::InputKeys::Enter);
        add(button(SDL_GAMEPAD_BUTTON_EAST), Deki::InputKeys::Esc);
        add(button(SDL_GAMEPAD_BUTTON_WEST), Deki::InputKeys::Space);
        add(button(SDL_GAMEPAD_BUTTON_NORTH), 9);  // Tab
        add(button(SDL_GAMEPAD_BUTTON_BACK), Deki::InputKeys::Backspace);
        add(button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), Deki::InputKeys::A + ('q' - 'a'));
        add(button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), Deki::InputKeys::A + ('e' - 'a'));
        add(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kThreshold, Deki::InputKeys::A + ('z' - 'a'));
        add(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kThreshold, Deki::InputKeys::A + ('c' - 'a'));
        const SDL_GamepadAxis sticks[2][2] = { { SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY },
                                               { SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY } };
        for (int stick = 0; stick < 2; ++stick)
        {
            const float x = std::clamp(axis(sticks[stick][0]) / 32767.0f, -1.0f, 1.0f);
            const float y = std::clamp(-axis(sticks[stick][1]) / 32767.0f, -1.0f, 1.0f);
            if (x * x + y * y > keys.stickX[stick] * keys.stickX[stick] + keys.stickY[stick] * keys.stickY[stick])
            {
                keys.stickX[stick] = x;
                keys.stickY[stick] = y;
            }
        }
    }
    return keys;
}

// deki-input's Keys::Delete, which Deki::InputKeys does not have.
constexpr uint32_t kDeleteKey = 127;
}  // namespace

void PlayViewPanel::ForwardText()
{
    ImGuiIO& io = ImGui::GetIO();
    // The system's typing is on only while a widget asks for it each frame.
    ImGuiContext& context = *ImGui::GetCurrentContext();
    context.PlatformImeData.WantTextInput = true;
    if (const ImGuiViewport* viewport = ImGui::GetWindowViewport())
    {
        context.PlatformImeData.ViewportId = viewport->ID;
    }

    // Ctrl, or Cmd on a Mac. With Alt as well it is AltGr, which types.
    if (io.KeyCtrl && !io.KeyAlt)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_V, false))
        {
            m_App->HandlePlayModeText(ImGui::GetClipboardText(), true);
        }
        return;
    }
    std::string typed;
    for (const ImWchar character : io.InputQueueCharacters)
    {
        char utf8[5] = {};
        ImTextCharToUtf8(utf8, character);
        typed += utf8;
    }
    m_App->HandlePlayModeText(typed.c_str(), false);
}

void PlayViewPanel::Draw()
{
    if (!isOpen)
    {
        return;
    }

    if (const Project* project = m_App->GetProject(); project && project->GetPath() != m_PreviewProject)
    {
        LoadPreview(project->GetPath());
    }
    ApplyPreviewSize();
    if (!m_App->IsStopped())
    {
        // The running game follows the previewed screen.
        m_App->ResizePlayMode(SceneView::Get().GetPreviewWidth(), SceneView::Get().GetPreviewHeight());
    }

    // While the game runs, the arrows, Enter and Space are the game's: without
    // NoNavInputs they also walked the toolbar's pickers and opened them.
    const ImGuiWindowFlags navFlags = m_App->IsPlaying() ? ImGuiWindowFlags_NoNavInputs : ImGuiWindowFlags_None;
    const bool visible = ImGui::Begin(TrLabel("PLAY VIEW###Play View"), &isOpen,
                                      DekiEditor::MaximizedWindowFlags("PLAY VIEW###Play View") |
                                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | navFlags);

    // Forward keyboard state to the game while playing with the play view
    // focused (InputKeys.h codes, as the desktop build's keyboard uses).
    // Runs on every draw, even when stopped or unfocused, so releases always
    // reach the game and no key sticks down.
    {
        const bool acceptKeys = m_App->IsPlaying() && ImGui::IsWindowFocused();
        // A key is down while the keyboard or a gamepad holds it.
        const PadKeys padKeys = m_App->IsPlaying() ? GamepadKeys() : PadKeys{};
        // While a text box in the game wants text, a key that types sends the
        // character it typed (capitals, accents) instead of itself.
        const bool typing = acceptKeys && m_App->PlayModeWantsText();
        if (typing)
        {
            ForwardText();
        }
        // The sticks while the game has the keys; at rest otherwise, so one
        // held when focus leaves does not keep walking.
        for (int stick = 0; stick < 2; ++stick)
        {
            m_App->HandlePlayModeStick(stick, acceptKeys ? padKeys.stickX[stick] : 0.0f,
                                       acceptKeys ? padKeys.stickY[stick] : 0.0f);
        }
        int slot = 0;
        auto forward = [&](ImGuiKey imguiKey, uint32_t dekiKey)
        {
            if (slot >= static_cast<int>(std::size(m_PlayKeyDown)))
            {
                return;  // a key past the table's room is not forwarded
            }
            const bool types = dekiKey >= Deki::InputKeys::Space && dekiKey < 127;
            const bool down =
                acceptKeys && ((ImGui::IsKeyDown(imguiKey) && !(typing && types)) || padKeys.Has(dekiKey));
            if (down != m_PlayKeyDown[slot])
            {
                m_PlayKeyDown[slot] = down;
                m_App->HandlePlayModeKey(dekiKey, down);
            }
            else if (down && typing && (dekiKey == Deki::InputKeys::Backspace || dekiKey == kDeleteKey) &&
                     ImGui::IsKeyPressed(imguiKey, true))
            {
                // Held in a text box, it goes on deleting, as the system's
                // key repeat does in a desktop build.
                m_App->HandlePlayModeKey(dekiKey, true);
            }
            ++slot;
        };

        forward(ImGuiKey_Space, Deki::InputKeys::Space);
        forward(ImGuiKey_Enter, Deki::InputKeys::Enter);
        forward(ImGuiKey_Escape, Deki::InputKeys::Esc);
        forward(ImGuiKey_Backspace, Deki::InputKeys::Backspace);
        forward(ImGuiKey_UpArrow, Deki::InputKeys::Up);
        forward(ImGuiKey_DownArrow, Deki::InputKeys::Down);
        forward(ImGuiKey_LeftArrow, Deki::InputKeys::Left);
        forward(ImGuiKey_RightArrow, Deki::InputKeys::Right);
        for (int i = 0; i < 26; ++i)  // ImGuiKey_A..Z and Deki::InputKeys::A..Z are both contiguous
        {
            forward(static_cast<ImGuiKey>(ImGuiKey_A + i), Deki::InputKeys::A + static_cast<uint32_t>(i));
        }
        // The rest a desktop keyboard gives a game (deki-input's Keys): Tab
        // moves focus between widgets, and a key that types a character is
        // that character, so a text field or spinbox can be typed into.
        forward(ImGuiKey_Tab, 9);
        forward(ImGuiKey_Delete, kDeleteKey);
        for (int i = 0; i < 10; ++i)  // ImGuiKey_0..9 are contiguous, like '0'..'9'
        {
            forward(static_cast<ImGuiKey>(ImGuiKey_0 + i), '0' + static_cast<uint32_t>(i));
        }
        const std::pair<ImGuiKey, char> punctuation[] = {
            { ImGuiKey_Minus, '-' },       { ImGuiKey_Equal, '=' },       { ImGuiKey_Period, '.' },
            { ImGuiKey_Comma, ',' },       { ImGuiKey_Slash, '/' },       { ImGuiKey_Semicolon, ';' },
            { ImGuiKey_Apostrophe, '\'' }, { ImGuiKey_LeftBracket, '[' }, { ImGuiKey_RightBracket, ']' },
        };
        for (const auto& [imguiKey, character] : punctuation)
        {
            forward(imguiKey, static_cast<uint32_t>(character));
        }
    }

    // A hidden tab (another tab selected in its dock) or a collapsed window
    // draws nothing: drawing would render the whole scene every frame behind
    // the Scene view, which costs the editor a lot of frame rate. The key
    // releases above still go through, so no game key sticks down.
    if (!visible)
    {
        m_PreviewStale = true;  // the scene may change while hidden
        ImGui::End();
        return;
    }

    // Toolbar strip in ConsolePanel's style: the simulate-touch cell and the
    // pickers on the left with 1px dividers, an fps readout on the right, and
    // a hairline along the bottom.
    {
        const float dpi = m_App->Dpi(1.0f);
        const float rowH = 34.0f * dpi;
        const ImVec2 rowMin = ImGui::GetCursorScreenPos();
        const float avail = ImGui::GetContentRegionAvail().x;
        const ImVec2 rowMax(rowMin.x + avail, rowMin.y + rowH);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 colLine = ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Line2);
        const ImU32 colDim = ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Dim);
        const ImU32 colAccent = ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Accent);
        const ImU32 colHoverBg = IM_COL32(255, 255, 255, 6);

        float cursorX = rowMin.x;
        auto drawDivider = [&](float x) { dl->AddLine(ImVec2(x, rowMin.y), ImVec2(x, rowMax.y), colLine, 1.0f); };

        drawDivider(cursorX);

        // Simulate-touch cell: a hand icon, accent when on, dim when off.
        {
            const bool on = m_TouchInputMode;
            const char* icon = ICON_TI_HAND_FINGER;
            const ImVec2 iconSz = ImGui::CalcTextSize(icon);
            const float w = iconSz.x + 22.0f * dpi;
            ImGui::SetCursorScreenPos(ImVec2(cursorX, rowMin.y));
            bool clicked = ImGui::InvisibleButton("##simtouch", ImVec2(w, rowH));
            bool hovered = ImGui::IsItemHovered();
            if (hovered)
            {
                DekiEditor::Tooltip(on ? TrMark("Simulate touch: on") : TrMark("Simulate touch: off"));
            }
            if (const float hoverT = DekiEditor::Motion::ItemHover(hovered); hoverT > 0.0f)
            {
                dl->AddRectFilled(ImVec2(cursorX, rowMin.y), ImVec2(cursorX + w, rowMax.y),
                                  DekiEditor::Motion::WithAlpha(colHoverBg, hoverT));
            }
            if (const float pressT = DekiEditor::Motion::ItemPress(); pressT > 0.0f)
            {
                dl->AddRectFilled(ImVec2(cursorX, rowMin.y), ImVec2(cursorX + w, rowMax.y),
                                  DekiEditor::Motion::PressShade(pressT));
            }
            dl->AddText(ImVec2(cursorX + (w - iconSz.x) * 0.5f, rowMin.y + (rowH - iconSz.y) * 0.5f),
                        on ? colAccent : colDim, icon);
            cursorX += w;
            drawDivider(cursorX);
            if (clicked)
            {
                m_TouchInputMode = !m_TouchInputMode;
            }
        }

        // Sound cell: a speaker, dim while the game is heard, accent and
        // crossed out while it is muted.
        {
            const char* icon = m_Muted ? ICON_TI_VOLUME_OFF : ICON_TI_VOLUME;
            const ImVec2 iconSz = ImGui::CalcTextSize(icon);
            const float w = iconSz.x + 22.0f * dpi;
            ImGui::SetCursorScreenPos(ImVec2(cursorX, rowMin.y));
            const bool clicked = ImGui::InvisibleButton("##mute", ImVec2(w, rowH));
            const bool hovered = ImGui::IsItemHovered();
            if (hovered)
            {
                DekiEditor::Tooltip(m_Muted ? TrMark("Sound: off") : TrMark("Sound: on"));
            }
            if (const float hoverT = DekiEditor::Motion::ItemHover(hovered); hoverT > 0.0f)
            {
                dl->AddRectFilled(ImVec2(cursorX, rowMin.y), ImVec2(cursorX + w, rowMax.y),
                                  DekiEditor::Motion::WithAlpha(colHoverBg, hoverT));
            }
            if (const float pressT = DekiEditor::Motion::ItemPress(); pressT > 0.0f)
            {
                dl->AddRectFilled(ImVec2(cursorX, rowMin.y), ImVec2(cursorX + w, rowMax.y),
                                  DekiEditor::Motion::PressShade(pressT));
            }
            dl->AddText(ImVec2(cursorX + (w - iconSz.x) * 0.5f, rowMin.y + (rowH - iconSz.y) * 0.5f),
                        m_Muted ? colAccent : colDim, icon);
            cursorX += w;
            drawDivider(cursorX);
            if (clicked)
            {
                SetMuted(!m_Muted);
            }
        }

        DrawPreviewPicker(cursorX, rowMin, rowH, dpi);
        drawDivider(cursorX);
        DrawFormatPicker(cursorX, rowMin, rowH, dpi);
        drawDivider(cursorX);

        // Right-aligned fps readout for the editor and the game. Game fps is
        // sampled per game tick in EditorApp::UpdatePlayMode and is 0 outside
        // play.
        {
            const float editorFps = ImGui::GetIO().Framerate;
            const float gameFps = m_App->GetGameFPS();
            char fpsBuf[64];
            if (m_App->IsPlaying() && gameFps > 0.0f)
            {
                snprintf(fpsBuf, sizeof(fpsBuf), Tr("Editor %.0f fps    Game %.0f fps"), editorFps, gameFps);
            }
            else
            {
                snprintf(fpsBuf, sizeof(fpsBuf), Tr("Editor %.0f fps"), editorFps);
            }

            if (DekiEditor::g_FontMonoSmall)
            {
                ImGui::PushFont(DekiEditor::g_FontMonoSmall,
                                DekiEditor::Fonts::CssPx(DekiEditor::g_FontMonoSmall, 11.5f));
            }
            const ImVec2 fpsSz = ImGui::CalcTextSize(fpsBuf);
            const float padR = 12.0f * dpi;
            const float fpsX = rowMax.x - fpsSz.x - padR;
            if (fpsX > cursorX + 8.0f * dpi)
            {
                dl->AddText(ImVec2(fpsX, rowMin.y + (rowH - fpsSz.y) * 0.5f), colDim, fpsBuf);
            }
            if (DekiEditor::g_FontMonoSmall)
            {
                ImGui::PopFont();
            }
        }

        // Move the layout cursor below the row and draw the bottom hairline.
        ImGui::SetCursorScreenPos(ImVec2(rowMin.x, rowMax.y));
        dl->AddLine(ImVec2(rowMin.x, rowMax.y), ImVec2(rowMax.x, rowMax.y), colLine, 1.0f);
    }

    ImVec2 availSize = ImGui::GetContentRegionAvail();
    m_CanvasTopLeft = ImGui::GetCursorScreenPos();
    m_CanvasSize = availSize;
    m_CanvasDpi = std::max(ImGui::GetWindowDpiScale(), 0.01f);

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    // Without a render pipeline, show a message in the screen's outline.
    auto* project = m_App->GetProject();
    if (project && project->GetRenderPipelineGuid().empty())
    {
        const int vpW = SceneView::Get().GetPreviewWidth();
        const int vpH = SceneView::Get().GetPreviewHeight();

        if (vpW > 0 && vpH > 0)
        {
            const FittedRect fit = PlaceInCanvas(vpW, vpH, m_CanvasTopLeft, availSize);
            const ImVec2 p1 = fit.p1, p2 = fit.p2;
            const float texScreenW = p2.x - p1.x, texScreenH = p2.y - p1.y;

            drawList->AddRect(p1, p2, ImGui::ColorConvertFloat4ToU32(Palette::Line3), 0.0f, 0, 1.0f);

            const char* msg = Tr("No render pipeline configured");
            ImVec2 textSize = ImGui::CalcTextSize(msg);
            float tx = p1.x + (texScreenW - textSize.x) * 0.5f;
            float ty = p1.y + (texScreenH - textSize.y) * 0.5f;
            drawList->AddText(ImVec2(tx, ty), ImGui::ColorConvertFloat4ToU32(Palette::Amber), msg);
        }

        ImGui::InvisibleButton("PlayViewCanvas", availSize);
        ImGui::End();
        return;
    }

    // Stopped: show what the scene's camera sees.
    if (m_App->IsStopped())
    {
        auto* scene = m_App->GetCurrentScene();

        if (scene && project)
        {
            const int vpW = SceneView::Get().GetPreviewWidth();
            const int vpH = SceneView::Get().GetPreviewHeight();

            // The first object in the scene tree with an ICamera
            Deki::ICamera* cam = nullptr;
            std::function<Deki::ICamera*(Deki::Object*)> findCamera = [&](Deki::Object* obj) -> Deki::ICamera*
            {
                Deki::ICamera* c = obj->FindInterface<Deki::ICamera>();
                if (c)
                {
                    return c;
                }
                for (auto* child : obj->GetChildren())
                {
                    c = findCamera(child);
                    if (c)
                    {
                        return c;
                    }
                }
                return nullptr;
            };
            for (Deki::Object* obj : scene->GetObjects())
            {
                cam = findCamera(obj);
                if (cam)
                {
                    break;
                }
            }

            if (cam && vpW > 0 && vpH > 0)
            {
                // Size the renderer to the previewed screen
                if (!m_PreviewRenderer->IsInitialized() || m_PreviewRenderer->GetWidth() != vpW ||
                    m_PreviewRenderer->GetHeight() != vpH)
                {
                    m_PreviewRenderer->Initialize(vpW, vpH);
                    m_PreviewStale = true;
                }

                // Render through the scene camera, only when what it shows changed.
                uint8_t clearR, clearG, clearB;
                cam->GetClearColor(clearR, clearG, clearB);
                const uint64_t generation = CommandHistory::Instance().GetGeneration();
                const uint64_t assetEpoch = Deki::AssetManager::Get()->GetEpoch();
                const bool renderNeeded =
                    m_PreviewStale || m_PreviewRenderer->PreviewChanged() || m_PreviewScene != scene ||
                    m_PreviewCamera != cam || m_PreviewGeneration != generation || m_PreviewAssetEpoch != assetEpoch ||
                    m_PreviewClear[0] != clearR || m_PreviewClear[1] != clearG || m_PreviewClear[2] != clearB ||
                    // Live edits change objects without a command (see SceneViewPanel).
                    InspectorPanel::IsAnyLiveEditing() || SceneViewPanel::IsEditingObjects();
                if (renderNeeded)
                {
                    // Anchors for this camera and size. The editor placed them
                    // earlier in the frame, before the size picked this frame
                    // applied, and a size change alone does not render again.
                    Deki::ScreenAnchor::PlaceAll(scene, *cam, vpW, vpH);
                    m_PreviewRenderer->RenderScene(scene, cam, clearR, clearG, clearB);
                    m_PreviewStale = false;
                    m_PreviewScene = scene;
                    m_PreviewCamera = cam;
                    m_PreviewGeneration = generation;
                    m_PreviewAssetEpoch = assetEpoch;
                    m_PreviewClear[0] = clearR;
                    m_PreviewClear[1] = clearG;
                    m_PreviewClear[2] = clearB;
                }

                uint32_t texId = m_PreviewRenderer->GetTextureId();
                if (texId != 0)
                {
                    const FittedRect fit = PlaceInCanvas(vpW, vpH, m_CanvasTopLeft, availSize);
                    AddGameImage(drawList, texId, fit);

                    char resInfo[64];
                    snprintf(resInfo, sizeof(resInfo), "%dx%d", vpW, vpH);
                    drawList->AddText(ImVec2(m_CanvasTopLeft.x + 10, m_CanvasTopLeft.y + 10),
                                      ImGui::ColorConvertFloat4ToU32(Palette::Dim), resInfo);
                }
            }
        }

        ImGui::InvisibleButton("PlayViewCanvas", availSize);
        ImGui::End();
        return;
    }

    // Play and pause edit a copy of the scene; render fresh after Stop.
    m_PreviewStale = true;

    // Until the first play frame is ready, keep showing the stopped preview.
    if (!m_App->IsPlayModeReady())
    {
        uint32_t previewTex = m_PreviewRenderer->GetTextureId();
        if (previewTex != 0)
        {
            const FittedRect fit = PlaceInCanvas(m_PreviewRenderer->GetWidth(), m_PreviewRenderer->GetHeight(),
                                                 m_CanvasTopLeft, availSize);
            AddGameImage(drawList, previewTex, fit);
        }

        ImGui::InvisibleButton("PlayViewCanvas", availSize);
        ImGui::End();
        return;
    }

    // Playing or paused: show the game's frame.
    uint32_t playTexId = m_App->GetPlayModeTextureId();
    int playW = m_App->GetPlayModeWidth();
    int playH = m_App->GetPlayModeHeight();

    if (playTexId != 0 && playW > 0 && playH > 0)
    {
        const FittedRect fit = PlaceInCanvas(playW, playH, m_CanvasTopLeft, availSize);
        const ImVec2 p1 = fit.p1, p2 = fit.p2;
        const float dpiScale = fit.scale;  // canvas pixels per game pixel

        AddGameImage(drawList, playTexId, fit);

        const char* status = m_App->IsPlaying() ? Tr("PLAYING") : Tr("PAUSED");
        const ImU32 statusColor = ImGui::ColorConvertFloat4ToU32(m_App->IsPlaying() ? Palette::Green : Palette::Amber);
        drawList->AddText(ImVec2(m_CanvasTopLeft.x + 10, m_CanvasTopLeft.y + 10), statusColor, status);

        char resInfo[64];
        snprintf(resInfo, sizeof(resInfo), "%dx%d", playW, playH);
        drawList->AddText(ImVec2(m_CanvasTopLeft.x + 10, m_CanvasTopLeft.y + 25),
                          ImGui::ColorConvertFloat4ToU32(Palette::Dim), resInfo);

        // REC indicator while capturing frames (F9 toggles it)
        auto* captureService = m_App->GetFrameCaptureService();
        if (captureService && captureService->IsCapturing())
        {
            float recX = m_CanvasTopLeft.x + availSize.x - 70;
            float recY = m_CanvasTopLeft.y + 10;

            drawList->AddCircleFilled(ImVec2(recX, recY + 6), 6, ImGui::ColorConvertFloat4ToU32(Palette::Red));

            char recText[32];
            snprintf(recText, sizeof(recText), "REC %d", captureService->GetFrameCount());
            drawList->AddText(ImVec2(recX + 10, recY), ImGui::ColorConvertFloat4ToU32(Palette::Fg), recText);
        }

        ImGui::InvisibleButton("PlayViewCanvas", availSize);

        // A finger on the running game is the game's touch, pressed the moment
        // it lands, not the editor's tap-or-hold-or-scroll.
        DekiEditor::TouchInput::Get().AddDirectRegion(p1, p2);

        // Forward mouse and touch input to the game
        {
            bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
            ImGuiIO& io = ImGui::GetIO();
            ImVec2 mousePos = io.MousePos;

            // Screen position to game pixels
            float gameX = (mousePos.x - p1.x) / dpiScale;
            float gameY = (mousePos.y - p1.y) / dpiScale;

            // Inside the game image itself, not just the canvas
            bool inBounds =
                hovered && mousePos.x >= p1.x && mousePos.x < p2.x && mousePos.y >= p1.y && mousePos.y < p2.y;

            bool isDown = inBounds && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            bool isUp = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
            bool hasDelta = (io.MouseDelta.x != 0 || io.MouseDelta.y != 0);
            bool isMove = hasDelta && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || inBounds);

            if (isDown)
            {
                m_PlayModeDragging = true;
            }

            if (m_PlayModeDragging && (isDown || isMove || isUp))
            {
                m_App->HandlePlayModeInput(gameX, gameY, isDown, isMove, isUp);
            }
            else if (!m_TouchInputMode && inBounds && hasDelta && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                // Hover: the mouse moves over the game with no button down
                m_App->HandlePlayModeInput(gameX, gameY, false, true, false);
            }

            // The other buttons and the wheel. One pressed over the game is
            // let go wherever the mouse is by then.
            constexpr struct
            {
                ImGuiMouseButton imgui;
                Deki::HostMouse::Button deki;
            } kOtherButtons[] = { { ImGuiMouseButton_Right, Deki::HostMouse::Button::Right },
                                  { ImGuiMouseButton_Middle, Deki::HostMouse::Button::Middle } };
            for (size_t i = 0; i < std::size(kOtherButtons); ++i)
            {
                bool& held = m_PlayModeButtonDown[i];
                if (!held && inBounds && ImGui::IsMouseClicked(kOtherButtons[i].imgui))
                {
                    held = true;
                    m_App->HandlePlayModeMouseButton(kOtherButtons[i].deki, gameX, gameY, true);
                }
                else if (held && !ImGui::IsMouseDown(kOtherButtons[i].imgui))
                {
                    held = false;
                    m_App->HandlePlayModeMouseButton(kOtherButtons[i].deki, gameX, gameY, false);
                }
            }
            if (inBounds && io.MouseWheel != 0.0f)
            {
                m_App->HandlePlayModeWheel(gameX, gameY, io.MouseWheel);
            }

            // The mouse left the game while hovering (not dragging): send a move
            // far off screen so the game clears its hover state.
            if (!m_TouchInputMode && !inBounds && m_WasHoveringInBounds && !m_PlayModeDragging)
            {
                m_App->HandlePlayModeInput(-9999, -9999, false, true, false);
            }
            m_WasHoveringInBounds = inBounds;

            if (isUp)
            {
                m_PlayModeDragging = false;
                if (m_TouchInputMode)
                {
                    m_App->HandlePlayModeInput(-9999, -9999, false, true, false);
                }
            }
        }
    }
    else
    {
        ImGui::InvisibleButton("PlayViewCanvas", availSize);
    }

    ImGui::End();
}

namespace
{
// Screen sizes the picker offers, as Unity's Game view does. An aspect ratio
// previews the largest screen of that shape that fits the panel; a resolution
// is exactly that many pixels.
//
// Ids, as stored per project: "free" (Free Aspect: the panel's size),
// "aspect:W:H", "res:WxH", or a platform id (that platform's screen).
constexpr const char* kFreeAspect = "free";

struct BuiltInAspect
{
    int w, h;
};
constexpr BuiltInAspect kAspects[] = { { 16, 9 }, { 16, 10 }, { 4, 3 }, { 3, 2 }, { 21, 9 }, { 9, 16 } };

constexpr const char* kUserSizesKey = "playView.userScreens";
constexpr const char* kMutedKey = "playView.muted";
// The game's sound outputs go through the same SDL as the editor (the SDL3
// package's sound card outputs): this hint, set, has them play silence. The
// package reads it by this name.
constexpr const char* kMutedHint = "DEKI_AUDIO_MUTED";

std::string AspectId(int w, int h)
{
    return "aspect:" + std::to_string(w) + ":" + std::to_string(h);
}

std::string ResolutionId(int w, int h)
{
    return "res:" + std::to_string(w) + "x" + std::to_string(h);
}

bool ParseAspect(const std::string& id, int& w, int& h)
{
    return sscanf(id.c_str(), "aspect:%d:%d", &w, &h) == 2 && w > 0 && h > 0;
}

bool ParseResolution(const std::string& id, int& w, int& h)
{
    return sscanf(id.c_str(), "res:%dx%d", &w, &h) == 2 && w > 0 && h > 0 && w <= 8192 && h <= 8192;
}
}  // namespace

std::string PlayViewPanel::UserScreen::Id() const
{
    return aspect ? AspectId(w, h) : ResolutionId(w, h);
}

void PlayViewPanel::SetMuted(bool muted)
{
    m_Muted = muted;
    EditorSettings::SetString(kMutedKey, m_Muted ? "1" : "0");
    ApplyMuted();
}

void PlayViewPanel::ApplyMuted() const
{
    SDL_SetHint(kMutedHint, m_Muted ? "1" : "0");
}

void PlayViewPanel::LoadUserScreens()
{
    m_UserScreens.clear();
    try
    {
        const nlohmann::json list = nlohmann::json::parse(EditorSettings::GetString(kUserSizesKey, "[]"));
        for (const auto& e : list)
        {
            UserScreen s;
            s.name = e.value("name", std::string());
            s.aspect = e.value("aspect", false);
            s.w = e.value("w", 0);
            s.h = e.value("h", 0);
            s.inches = e.value("inches", 0.0f);
            if (s.w > 0 && s.h > 0)
            {
                m_UserScreens.push_back(s);
            }
        }
    }
    catch (...)
    {
        // A hand-edited list that does not parse counts as empty.
    }
}

void PlayViewPanel::SaveUserScreens() const
{
    nlohmann::json list = nlohmann::json::array();
    for (const UserScreen& s : m_UserScreens)
    {
        nlohmann::json e = { { "name", s.name }, { "aspect", s.aspect }, { "w", s.w }, { "h", s.h } };
        if (!s.aspect && s.inches > 0.0f)
        {
            e["inches"] = s.inches;
        }
        list.push_back(e);
    }
    EditorSettings::SetString(kUserSizesKey, list.dump());
}

std::string PlayViewPanel::ScreenLabel(const std::string& id) const
{
    for (const UserScreen& s : m_UserScreens)
    {
        if (!s.name.empty() && s.Id() == id)
        {
            return s.name;
        }
    }
    int w = 0, h = 0;
    if (id == kFreeAspect)
    {
        return Tr("Free Aspect");
    }
    if (ParseAspect(id, w, h))
    {
        return std::to_string(w) + ":" + std::to_string(h);
    }
    if (ParseResolution(id, w, h))
    {
        return std::to_string(w) + "x" + std::to_string(h);
    }
    const PlatformConfig* p = PlatformRegistry::Instance().GetPlatform(id);
    return p ? p->displayName : id;
}

void PlayViewPanel::SelectPreview(const std::string& id)
{
    // Anything unknown is Free Aspect. That includes "", which older settings
    // files store.
    int w = 0, h = 0;
    m_PreviewId = kFreeAspect;
    if (ParseAspect(id, w, h) || ParseResolution(id, w, h) ||
        (!id.empty() && PlatformRegistry::Instance().GetPlatform(id)))
    {
        m_PreviewId = id;
    }

    // A platform's own format; full colour for anything else. Play keeps the
    // format it started with.
    if (!m_App->IsStopped())
    {
        return;
    }
    m_PreviewFormat = Deki::ColorFormat::ARGB8888;
    m_PreviewLook = SceneView::PreviewLook::Colour;
    if (const PlatformConfig* platform = PlatformRegistry::Instance().GetPlatform(m_PreviewId))
    {
        Deki::ColorFormat f;
        if (ParseColorFormat(platform->colorFormat, f))
        {
            m_PreviewFormat = f;
        }
    }
}

void PlayViewPanel::LoadPreview(const std::string& projectPath)
{
    m_PreviewProject = projectPath;
    if (!m_UserScreensLoaded)
    {
        LoadUserScreens();
        m_UserScreensLoaded = true;
        m_Muted = EditorSettings::GetString(kMutedKey, "0") == "1";
        ApplyMuted();
    }

    SelectPreview(EditorSettings::GetString("playView.screen:" + projectPath));

    // Set after SelectPreview, which picks the screen's own format.
    Deki::ColorFormat format;
    if (ParseColorFormat(EditorSettings::GetString("playView.format:" + projectPath), format))
    {
        m_PreviewFormat = format;
    }
    const int look = std::atoi(EditorSettings::GetString("playView.look:" + projectPath, "0").c_str());
    m_PreviewLook = look >= 0 && look <= static_cast<int>(SceneView::PreviewLook::EinkRed)
                        ? static_cast<SceneView::PreviewLook>(look)
                        : SceneView::PreviewLook::Colour;
}

void PlayViewPanel::SavePreview() const
{
    if (m_PreviewProject.empty())
    {
        return;
    }
    EditorSettings::SetString("playView.screen:" + m_PreviewProject, m_PreviewId);
    EditorSettings::SetString("playView.format:" + m_PreviewProject, ColorFormatName(m_PreviewFormat));
    EditorSettings::SetString("playView.look:" + m_PreviewProject, std::to_string(static_cast<int>(m_PreviewLook)));
}

float PlayViewPanel::PreviewDiagonalInches() const
{
    if (const PlatformConfig* platform = PlatformRegistry::Instance().GetPlatform(m_PreviewId))
    {
        return platform->screenDiagonalInches;
    }
    for (const UserScreen& s : m_UserScreens)
    {
        if (!s.aspect && s.Id() == m_PreviewId)
        {
            return s.inches;
        }
    }
    // Free Aspect and the aspect ratios follow the panel, which has no size on
    // any glass.
    return 0.0f;
}

void PlayViewPanel::ApplyPreviewSize()
{
    // One format for both views: one picked in the Scene view's toolbar is
    // taken up here, and kept with the project.
    SceneView& view = SceneView::Get();
    if (m_PreviewPushed && m_App->IsStopped() &&
        (view.GetPreviewFormat() != m_PushedFormat || view.GetPreviewLook() != m_PushedLook))
    {
        m_PreviewFormat = view.GetPreviewFormat();
        m_PreviewLook = view.GetPreviewLook();
        SavePreview();
    }
    view.SetPreviewFormat(m_PreviewFormat);
    view.SetPreviewLook(m_PreviewLook);
    m_PushedFormat = m_PreviewFormat;
    m_PushedLook = m_PreviewLook;
    m_PreviewPushed = true;
    // What a device build reads from its project_data.bin, so a layout that
    // fits a small screen does so here too.
    Deki::Engine::GetInstance().SetScreenDiagonalInches(PreviewDiagonalInches());
    int aw = 0, ah = 0;
    if (ParseResolution(m_PreviewId, aw, ah))
    {
        SceneView::Get().SetPreviewSize(aw, ah);
        return;
    }
    if (const PlatformConfig* platform = PlatformRegistry::Instance().GetPlatform(m_PreviewId))
    {
        if (platform->screenWidth > 0 && platform->screenHeight > 0)
        {
            SceneView::Get().SetPreviewSize(platform->screenWidth, platform->screenHeight);
            return;
        }
    }
    else if (m_PreviewId != kFreeAspect && !ParseAspect(m_PreviewId, aw, ah))
    {
        // The platform went away (another project, a removed package).
        SelectPreview(kFreeAspect);
    }

    // Free Aspect and the aspect ratios follow the panel, using last frame's
    // canvas since this runs before the window is laid out.
    // In screen pixels.
    const int canvasW = static_cast<int>(m_CanvasSize.x / m_CanvasDpi);
    const int canvasH = static_cast<int>(m_CanvasSize.y / m_CanvasDpi);
    if (canvasW <= 0 || canvasH <= 0)
    {
        return;  // not laid out yet; SceneView keeps its last size
    }
    int w = canvasW, h = canvasH;
    if (ParseAspect(m_PreviewId, aw, ah))
    {
        // The largest aw:ah screen that fits the panel.
        if (static_cast<int64_t>(canvasW) * ah > static_cast<int64_t>(canvasH) * aw)
        {
            w = static_cast<int>(static_cast<int64_t>(canvasH) * aw / ah);
        }
        else
        {
            h = static_cast<int>(static_cast<int64_t>(canvasW) * ah / aw);
        }
    }
    SceneView::Get().SetPreviewSize(std::max(w, 1), std::max(h, 1));
}

// The screen picker: the standard toolbar dropdown, with the list Unity's
// Game view has: Free Aspect, aspect ratios, every known platform's screen,
// the user's own sizes, and Add... for more. The user's sizes apply to every
// project; right-click one to remove it. Play runs at the previewed size and
// follows a change while it runs.
void PlayViewPanel::DrawPreviewPicker(float& cursorX, const ImVec2& rowMin, float rowH, float dpi)
{
    (void)dpi;
    // The entry's name and the size it previews at, shown once when they match.
    const std::string label = ScreenLabel(m_PreviewId);
    char size[32];
    snprintf(size, sizeof(size), "%dx%d", SceneView::Get().GetPreviewWidth(), SceneView::Get().GetPreviewHeight());
    char preview[160];
    snprintf(preview, sizeof(preview), "%s", label == size ? size : (label + "  " + size).c_str());

    ImGui::SetCursorScreenPos(ImVec2(cursorX, rowMin.y));
    const float width = SchematicToolbarComboWidth(preview);
    ImGui::SetNextItemWidth(width);
    const bool open = SchematicBeginToolbarCombo("##previewsize", preview, rowH);
    if (!open && ImGui::IsItemHovered())
    {
        DekiEditor::Tooltip(
            "Screen to preview: a resolution, or an aspect ratio at the panel's size. Play runs at it.");
    }
    cursorX += width;

    if (open)
    {
        auto row = [this](const std::string& id, const std::string& label, int userIndex)
        {
            if (ImGui::Selectable((label + "##" + id + std::to_string(userIndex)).c_str(), m_PreviewId == id,
                                  ImGuiSelectableFlags_SpanAvailWidth))
            {
                SelectPreview(id);
                SavePreview();
            }
            if (m_PreviewId == id)
            {
                ImGui::SetItemDefaultFocus();
            }
            if (userIndex < 0)
            {
                return;
            }
            PushContextMenuPopupStyle();
            if (ImGui::BeginPopupContextItem())
            {
                PushContextMenuItemStyle();
                if (ImGui::MenuItem(TrLabel("Remove")))
                {
                    m_RemoveUserScreen = userIndex;
                }
                ImGui::PopStyleVar();
                ImGui::EndPopup();
            }
            ImGui::PopStyleVar();
        };
        auto userLabel = [](const UserScreen& s)
        {
            std::string dims = s.aspect ? std::to_string(s.w) + ":" + std::to_string(s.h)
                                        : std::to_string(s.w) + "x" + std::to_string(s.h);
            if (!s.aspect && s.inches > 0.0f)
            {
                char inches[16];
                snprintf(inches, sizeof(inches), "  %.3g\"", s.inches);
                dims += inches;
            }
            return s.name.empty() ? dims : s.name + "  " + dims;
        };

        row(kFreeAspect, Tr("Free Aspect"), -1);

        ImGui::Separator();
        for (const BuiltInAspect& a : kAspects)
        {
            row(AspectId(a.w, a.h), std::to_string(a.w) + ":" + std::to_string(a.h), -1);
        }
        for (size_t i = 0; i < m_UserScreens.size(); ++i)
        {
            if (m_UserScreens[i].aspect)
            {
                row(m_UserScreens[i].Id(), userLabel(m_UserScreens[i]), static_cast<int>(i));
            }
        }

        ImGui::Separator();
        for (const auto& [id, name] : PlatformRegistry::Instance().GetPlatformDisplayList())
        {
            const PlatformConfig* p = PlatformRegistry::Instance().GetPlatform(id);
            if (!p || p->screenWidth <= 0 || p->screenHeight <= 0)
            {
                continue;
            }
            std::string label = name + "  " + std::to_string(p->screenWidth) + "x" + std::to_string(p->screenHeight);
            if (p->screenDiagonalInches > 0.0f)
            {
                char inches[16];
                snprintf(inches, sizeof(inches), "  %.3g\"", p->screenDiagonalInches);
                label += inches;
            }
            row(id, label, -1);
        }
        for (size_t i = 0; i < m_UserScreens.size(); ++i)
        {
            if (!m_UserScreens[i].aspect)
            {
                row(m_UserScreens[i].Id(), userLabel(m_UserScreens[i]), static_cast<int>(i));
            }
        }

        ImGui::Separator();
        if (ImGui::Selectable(TrLabel("Add..."), false, ImGuiSelectableFlags_SpanAvailWidth))
        {
            m_OpenAddScreen = true;
        }

        SchematicEndToolbarCombo();
    }

    if (m_RemoveUserScreen >= 0 && m_RemoveUserScreen < static_cast<int>(m_UserScreens.size()))
    {
        m_UserScreens.erase(m_UserScreens.begin() + m_RemoveUserScreen);
        SaveUserScreens();
    }
    m_RemoveUserScreen = -1;

    DrawAddScreenDialog();
}

// Adds a screen size of the user's own: an aspect ratio or a resolution, with
// an optional name. Kept for every project, like Unity's custom Game view sizes.
void PlayViewPanel::DrawAddScreenDialog()
{
    if (m_OpenAddScreen)
    {
        m_OpenAddScreen = false;
        m_NewScreen = UserScreen{};
        m_NewScreen.w = 1920;
        m_NewScreen.h = 1080;
        m_NewScreenName[0] = '\0';
        ImGui::OpenPopup(TrLabel("Add Screen Size"));
    }
    if (!BeginSchematicModal(TrLabel("Add Screen Size"), 360.0f))
    {
        return;
    }

    BeginPropertyContext();
    BeginPropertyRow("Name");
    ImGui::InputTextWithHint("##name", Tr("Optional"), m_NewScreenName, sizeof(m_NewScreenName));
    BeginPropertyRow("Type");
    int type = m_NewScreen.aspect ? 0 : 1;
    const char* types[] = { TrMark("Aspect Ratio"), TrMark("Resolution") };
    if (SchematicCombo("##type", &type, types, 2))
    {
        m_NewScreen.aspect = (type == 0);
    }
    BeginPropertyRow("Width");
    SchematicDragInt("##w", &m_NewScreen.w, 1.0f, 1, 8192);
    BeginPropertyRow("Height");
    SchematicDragInt("##h", &m_NewScreen.h, 1.0f, 1, 8192);
    if (!m_NewScreen.aspect)
    {
        InspectorUtils::SetNextRowTooltip("The screen's diagonal in inches, for scenes that lay out for small "
                                          "screens. 0: unknown.");
        BeginPropertyRow("Diagonal");
        SchematicDragFloat("##inches", &m_NewScreen.inches, 0.01f, 0.0f, 100.0f,
                           m_NewScreen.inches > 0.0f ? "%.2f in" : "unknown");
        m_NewScreen.inches = std::clamp(m_NewScreen.inches, 0.0f, 100.0f);
    }
    EndPropertyContext();
    m_NewScreen.w = std::clamp(m_NewScreen.w, 1, 8192);
    m_NewScreen.h = std::clamp(m_NewScreen.h, 1, 8192);

    const int button = SchematicDialogButtons({ { "Cancel" }, { "Add", DialogButton::Primary } });
    if (button == 1)
    {
        m_NewScreen.name = m_NewScreenName;
        m_UserScreens.push_back(m_NewScreen);
        SaveUserScreens();
        SelectPreview(m_NewScreen.Id());
        SavePreview();
        ImGui::CloseCurrentPopup();
    }
    else if (button == 0)
    {
        ImGui::CloseCurrentPopup();
    }
    EndSchematicModal();
}

// The previewed screen's pixel format, in a toolbar dropdown next to its size,
// or an e-ink panel's look. Picking a size selects that screen's format; this
// overrides it. Both views draw in it (the Scene view's toolbar has the same
// picker); Play renders in it, so it is locked while playing.
void PlayViewPanel::DrawFormatPicker(float& cursorX, const ImVec2& rowMin, float rowH, float dpi)
{
    (void)dpi;
    const char* preview = PreviewFormatLabel(m_PreviewFormat, m_PreviewLook);
    const bool locked = !m_App->IsStopped();
    ImGui::SetCursorScreenPos(ImVec2(cursorX, rowMin.y));
    const float width = SchematicToolbarComboWidth(preview);
    ImGui::SetNextItemWidth(width);
    ImGui::BeginDisabled(locked);
    const bool open = SchematicBeginToolbarCombo("##previewformat", preview, rowH);
    if (!open && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        DekiEditor::Tooltip(locked ? TrMark("The pixel format is fixed while playing")
                                   : TrMark("Pixel format of the previewed screen, for the Play and Scene views. "
                                            "Play renders in it."));
    }
    cursorX += width;
    if (open)
    {
        if (PreviewFormatItems(m_PreviewFormat, m_PreviewLook))
        {
            SavePreview();
        }
        SchematicEndToolbarCombo();
    }
    ImGui::EndDisabled();
}

}  // namespace DekiEditor

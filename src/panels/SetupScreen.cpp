#include "SetupScreen.h"

#include <deki-editor/EditorTheme.h>
#include <deki-editor/IconsTabler.h>
#include <deki-editor/Localization.h>
#include <deki-editor/ProcessLaunch.h>
#include <deki/LogSystem.h>

#include "imgui.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <thread>

namespace DekiEditor
{

namespace
{

// How often to look again while something is missing: soon enough that an
// install that just finished shows within a moment, rarely enough that the
// probes (a program started per tool) cost nothing noticeable.
constexpr auto kRecheckEvery = std::chrono::seconds(3);

constexpr ImVec4 kSecondary = ImVec4(0.72f, 0.71f, 0.69f, 1.0f);

void TextAt(ImDrawList* dl, ImFont* font, float cssPx, ImVec2 pos, ImU32 col, const char* text, float wrap = 0.0f)
{
    ImGui::PushFont(font ? font : ImGui::GetFont(), cssPx);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, col, text, nullptr, wrap);
    ImGui::PopFont();
}

float HeightIn(ImFont* font, float cssPx, const char* text, float wrap)
{
    ImGui::PushFont(font ? font : ImGui::GetFont(), cssPx);
    const float h = ImGui::CalcTextSize(text, nullptr, false, wrap).y;
    ImGui::PopFont();
    return h;
}

// Starts the tool's installer where the person can watch it and answer it:
// winget in a console window of its own, which stays open if it fails;
// Apple's installer dialog on macOS.
bool StartInstaller(const std::string& command)
{
#ifdef _WIN32
    std::error_code ec;
    const std::string from = std::filesystem::temp_directory_path(ec).string();
    return LaunchDetachedInDirectory("cmd.exe", { "/c", command + " || pause" }, from);
#else
    return LaunchDetached("/bin/sh", { "-c", command });
#endif
}

}  // namespace

SetupScreen::SetupScreen()
{
    StartCheck();
}

bool SetupScreen::IsComplete() const
{
    return m_HaveResults && PrerequisitesSatisfied(m_Results);
}

void SetupScreen::StartCheck()
{
    if (m_Running)
    {
        return;
    }
    m_LastCheck = std::chrono::steady_clock::now();
    auto check = std::make_shared<Check>();
    m_Running = check;
    std::thread(
        [check]
        {
            std::vector<Prerequisite> results = CheckPrerequisites();
            std::lock_guard<std::mutex> lock(check->mutex);
            check->results = std::move(results);
            check->done = true;
        })
        .detach();
}

void SetupScreen::TakeFinishedCheck()
{
    if (!m_Running)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_Running->mutex);
        if (!m_Running->done)
        {
            return;
        }
        m_Results = std::move(m_Running->results);
    }
    m_Running.reset();
    m_CheckAsked = false;
    m_LastCheck = std::chrono::steady_clock::now();
    const bool wasComplete = IsComplete();
    m_HaveResults = true;
    if (!wasComplete && IsComplete())
    {
        DEKI_LOG_INFO("Setup: every tool Deki needs is on this computer");
    }
}

void SetupScreen::DrawItem(const Prerequisite& item, float width)
{
    const float s = ImGui::GetStyle().FontScaleDpi;
    const float padX = 18.0f * s;
    const float padY = 14.0f * s;
    const float iconW = 28.0f * s;
    const float textX = padX + iconW;
    const float wrap = width - textX - padX;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();

    const char* why = Tr(item.why.c_str());
    const float nameH = HeightIn(g_FontUI, 15.0f, item.name.c_str(), wrap);
    const float whyH = HeightIn(g_FontUISmall, 13.0f, why, wrap);
    float cardH = padY * 2.0f + nameH + 4.0f * s + whyH;

    std::string command;
    float commandH = 0.0f;
    const float buttonsH = ImGui::GetFrameHeight();
    if (!item.ok)
    {
        command = item.install;
        commandH = HeightIn(g_FontMono, 13.0f, command.c_str(), wrap);
        cardH += 12.0f * s + commandH + 12.0f * s + buttonsH;
    }

    const ImVec4 mark = item.ok ? Palette::Green : Palette::Amber;
    dl->AddRectFilled(at, ImVec2(at.x + width, at.y + cardH), ImGui::GetColorU32(Palette::Panel), 6.0f * s);
    dl->AddRect(at, ImVec2(at.x + width, at.y + cardH), ImGui::GetColorU32(Palette::Line2), 6.0f * s);
    TextAt(dl, g_FontUI, 17.0f, ImVec2(at.x + padX, at.y + padY - 1.0f * s), ImGui::GetColorU32(mark),
           item.ok ? ICON_TI_CIRCLE_CHECK : ICON_TI_ALERT_TRIANGLE);

    float y = at.y + padY;
    TextAt(dl, g_FontUI, 15.0f, ImVec2(at.x + textX, y), ImGui::GetColorU32(Palette::Fg), item.name.c_str(), wrap);
    if (item.ok)
    {
        const char* found = Tr("Installed");
        ImGui::PushFont(g_FontUISmall, 12.0f);
        const float foundW = ImGui::CalcTextSize(found).x;
        ImGui::PopFont();
        TextAt(dl, g_FontUISmall, 12.0f, ImVec2(at.x + width - padX - foundW, y + 2.0f * s),
               ImGui::GetColorU32(Palette::Green), found);
    }
    y += nameH + 4.0f * s;
    TextAt(dl, g_FontUISmall, 13.0f, ImVec2(at.x + textX, y), ImGui::GetColorU32(kSecondary), why, wrap);
    y += whyH;

    if (!item.ok)
    {
        y += 12.0f * s;
        const ImVec2 boxMin(at.x + textX - 8.0f * s, y - 6.0f * s);
        const ImVec2 boxMax(at.x + width - padX + 8.0f * s, y + commandH + 6.0f * s);
        dl->AddRectFilled(boxMin, boxMax, ImGui::GetColorU32(Palette::Bg3), 4.0f * s);
        TextAt(dl, g_FontMono, 13.0f, ImVec2(at.x + textX, y), ImGui::GetColorU32(Palette::Fg), command.c_str(), wrap);
        y += commandH + 12.0f * s;

        ImGui::SetCursorScreenPos(ImVec2(at.x + textX, y));
        ImGui::PushID(item.name.c_str());
        if (!item.runInstall.empty())
        {
            char label[96];
            std::snprintf(label, sizeof(label), Tr(ICON_TI_DOWNLOAD "  Install %s"), item.name.c_str());
            if (ImGui::Button(label))
            {
                if (StartInstaller(item.runInstall))
                {
                    m_InstallStarted = true;
                    DEKI_LOG_INFO("Setup: started the installer of %s: %s", item.name.c_str(), item.runInstall.c_str());
                }
                else
                {
                    DEKI_LOG_WARNING("Setup: could not start the installer of %s: %s", item.name.c_str(),
                                     item.runInstall.c_str());
                }
            }
            ImGui::SameLine();
        }
        if (ImGui::Button(Tr(ICON_TI_COPY "  Copy the command")))
        {
            ImGui::SetClipboardText(item.install.c_str());
        }
        if (!item.page.empty())
        {
            ImGui::SameLine();
            if (ImGui::Button(Tr(ICON_TI_EXTERNAL_LINK "  Download page")))
            {
                SDL_OpenURL(item.page.c_str());
            }
        }
        ImGui::PopID();
    }

    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(width, cardH + 10.0f * s));
}

void SetupScreen::Draw()
{
    TakeFinishedCheck();
    if (!m_Running && std::chrono::steady_clock::now() - m_LastCheck >= kRecheckEvery)
    {
        StartCheck();
    }

    const float s = ImGui::GetStyle().FontScaleDpi;
    const float pad = 40.0f * s;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 start = ImGui::GetCursorPos();
    const float contentW = std::min(avail.x - pad * 2.0f, 720.0f * s);

    ImGui::SetCursorPos(ImVec2(start.x + std::max(pad, (avail.x - contentW) * 0.5f), start.y + pad * 1.5f));
    ImGui::BeginGroup();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 origin = ImGui::GetCursorScreenPos();
    TextAt(dl, g_FontDisplay, 28.0f, origin, ImGui::GetColorU32(Palette::Fg), Tr("Set up Deki"));
    const char* intro = Tr("Deki needs these on this computer before it can open or build a project. Install what "
                           "is missing: this screen notices by itself, with no need to restart Deki.");
    const float introH = HeightIn(g_FontUISmall, 14.0f, intro, contentW);
    TextAt(dl, g_FontUISmall, 14.0f, ImVec2(origin.x, origin.y + 42.0f * s), ImGui::GetColorU32(kSecondary), intro,
           contentW);
    ImGui::Dummy(ImVec2(contentW, 42.0f * s + introH + 22.0f * s));

    if (!m_HaveResults)
    {
        ImGui::TextColored(kSecondary, "%s", Tr("Checking this computer..."));
        ImGui::EndGroup();
        return;
    }

    for (const Prerequisite& item : m_Results)
    {
        if (item.required)
        {
            DrawItem(item, contentW);
        }
    }

    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));
    if (m_InstallStarted)
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + contentW);
        ImGui::TextColored(kSecondary, "%s",
                           Tr("Finish the installer in its own window. Deki goes on as soon as it is done."));
        ImGui::PopTextWrapPos();
    }
    ImGui::BeginDisabled(m_Running != nullptr);
    if (ImGui::Button(Tr(ICON_TI_REFRESH "  Check again")))
    {
        StartCheck();
        m_CheckAsked = true;
    }
    ImGui::EndDisabled();
    // Only a check someone asked for says so: the ones every few seconds
    // would make the line blink.
    if (m_Running && m_CheckAsked)
    {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kSecondary, "%s", Tr("Checking..."));
    }

    ImGui::EndGroup();
}

}  // namespace DekiEditor

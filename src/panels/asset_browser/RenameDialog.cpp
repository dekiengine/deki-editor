#include "AssetBrowserDialogs.h"
#include "../AssetBrowserPanel.h"
#include "../../EditorApp.h"
#include <deki-editor/EditorTheme.h>
#include <deki-editor/Localization.h>
#include "imgui.h"
#include <filesystem>
#include <cstring>

namespace DekiEditor
{

RenameDialog::RenameDialog(AssetBrowserPanel* browser)
    : m_Browser(browser)
{
}

void RenameDialog::Open(int index, const std::string& currentName, bool isDirectory)
{
    m_ShouldOpen = true;
    m_RenameIndex = index;

    // The current name, without a file's extension.
    namespace fs = std::filesystem;
    if (isDirectory)
    {
        strncpy(m_RenameBuffer, currentName.c_str(), sizeof(m_RenameBuffer) - 1);
    }
    else
    {
        std::string stem = fs::path(currentName).stem().string();
        strncpy(m_RenameBuffer, stem.c_str(), sizeof(m_RenameBuffer) - 1);
    }
    m_RenameBuffer[sizeof(m_RenameBuffer) - 1] = '\0';
}

void RenameDialog::Draw()
{
    if (m_ShouldOpen)
    {
        ImGui::OpenPopup(TrLabel("Rename Asset"));
        m_ShouldOpen = false;
    }

    if (BeginSchematicModal(TrLabel("Rename Asset"), 440.0f))
    {
        const auto& entries = m_Browser->GetEntries();

        if (m_RenameIndex < 0 || m_RenameIndex >= static_cast<int>(entries.size()))
        {
            ImGui::CloseCurrentPopup();
            EndSchematicModal();
            return;
        }

        const auto& entry = entries[m_RenameIndex];
        bool isDirectory = entry.isDirectory;

        ImGui::Text(isDirectory ? Tr("Rename folder '%s'.") : Tr("Rename file '%s'."), entry.name.c_str());
        ImGui::Spacing();
        ImGui::TextColored(Palette::Dim, "%s", Tr("New name"));

        // Focus is requested before the item: SetKeyboardFocusHere(-1) after
        // it does not take on a modal's first frame, and typing goes nowhere.
        if (ImGui::IsWindowAppearing())
        {
            ImGui::SetKeyboardFocusHere();
        }

        ImGui::SetNextItemWidth(-FLT_MIN);
        bool enterPressed = ImGui::InputText("##renameinput", m_RenameBuffer, sizeof(m_RenameBuffer),
                                             ImGuiInputTextFlags_EnterReturnsTrue);

        ImGui::Spacing();
        ImGui::Spacing();

        bool canRename = m_RenameBuffer[0] != '\0';

        const int clicked = SchematicDialogButtons({ { "Cancel" }, { "Rename", DialogButton::Primary, canRename } });
        if (clicked == 0)
        {
            ImGui::CloseCurrentPopup();
        }
        if (clicked == 1 || (enterPressed && canRename))
        {
            m_Browser->RenameAssetWithData(entry.path, m_RenameBuffer);
            m_Browser->NavigateTo(m_Browser->GetCurrentPath());  // Refresh
            ImGui::CloseCurrentPopup();
        }

        EndSchematicModal();
    }
}

}  // namespace DekiEditor

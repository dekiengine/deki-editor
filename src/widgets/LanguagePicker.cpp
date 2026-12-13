#include "LanguagePicker.h"

#include <deki-editor/EditorTheme.h>
#include <deki-editor/Localization.h>

#include "imgui.h"

#include <string>

namespace DekiEditor
{

void DrawLanguagePicker(const char* id)
{
    const std::string current = Localization::Current();
    std::string preview = current;
    for (const Localization::Language& language : Localization::Languages())
    {
        if (language.code == current)
        {
            preview = language.name;
        }
    }

    if (!SchematicBeginCombo(id, preview.c_str()))
    {
        return;
    }
    for (const Localization::Language& language : Localization::Languages())
    {
        const bool selected = language.code == current;
        if (SchematicComboRow((language.name + "##" + language.code).c_str(), selected) && !selected)
        {
            Localization::SetLanguage(language.code);
        }
    }
    SchematicEndCombo();
}

}  // namespace DekiEditor

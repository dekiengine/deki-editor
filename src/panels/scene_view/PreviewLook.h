#pragma once

// How the previewed screen shows a picture (SceneView::PreviewLook): in
// colour, or as an e-ink panel does, its few inks ordered-dithered. The Scene
// and Play views draw in colour and pass the picture through this on its way
// to the screen; nothing in the game changes.

#include <deki-editor/SceneView.h>
#include <deki/Engine.h>  // Deki::ColorFormat

#include <cstdint>

namespace DekiEditor
{

/// `look`'s inks over `rgba` (RGBA8, `width` x `height`, rows `stride` pixels
/// apart), each pixel ordered-dithered by where it is in the whole picture:
/// (x0, y0) is the top-left pixel's place, so a part of a picture comes out
/// as it does in the whole. Colour leaves it as it is.
void ApplyPreviewLook(SceneView::PreviewLook look, uint8_t* rgba, int width, int height, int stride, int x0 = 0,
                      int y0 = 0);

/// What the views' format picker shows for a format and look: the format's
/// name, or the e-ink panel's.
const char* PreviewFormatLabel(Deki::ColorFormat format, SceneView::PreviewLook look);

/// The picker's choices, inside an open combo: the screen formats, then the
/// e-ink panels (which draw in ARGB8888). True when one was picked.
bool PreviewFormatItems(Deki::ColorFormat& format, SceneView::PreviewLook& look);

}  // namespace DekiEditor

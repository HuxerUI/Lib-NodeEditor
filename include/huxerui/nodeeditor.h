#pragma once

/// @file
/// @brief Umbrella header for HuxerUI::NodeEditor, an infinite canvas and controlled node graph editor.
///
/// Link `HuxerUI::NodeEditor` via `huxerui_use_library()` (CMake) or import `huxerui.nodeeditor`
/// (mcpp). No application installation hook is required. All graph data, selection, and camera
/// viewport values remain strictly application-controlled.

#include <huxerui/nodeeditor/controller.h>
#include <huxerui/nodeeditor/editor.h>
#include <huxerui/nodeeditor/events.h>
#include <huxerui/nodeeditor/geometry.h>
#include <huxerui/nodeeditor/style.h>
#include <huxerui/nodeeditor/types.h>

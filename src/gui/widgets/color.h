#pragma once

// Colours of the GUI, see docs/GUI.md.

namespace bt::gui {

constexpr const char* kColorBlack = "#000000";
constexpr const char* kColorWhite = "#ffffff";
constexpr const char* kColorGrayLight = "#c8c8c8";   // cards, tree
constexpr const char* kColorGrayMiddle = "#919191";  // secondary areas, pressed buttons
constexpr const char* kColorGrayDark = "#585858";    // window, tree header, scroll bar track
constexpr const char* kColorGrayHover = "#e0e0e0";
constexpr const char* kColorDisabledText = "#6c757d";

constexpr const char* kColorPass = "#13ae4b";
constexpr const char* kColorPassHover = "#119c43";
constexpr const char* kColorPassPressed = "#0f8b3c";
constexpr const char* kColorFail = "#d44646";
constexpr const char* kColorFailHover = "#be3f3f";
constexpr const char* kColorFailPressed = "#a93838";
constexpr const char* kColorSelection = "#5a86d5";

// Result rows and banners: background, text.
constexpr const char* kColorRunningFill = "#fff3cd";
constexpr const char* kColorRunningText = "#664d03";
constexpr const char* kColorPassFill = "#d1e7dd";
constexpr const char* kColorPassText = "#0f5132";
constexpr const char* kColorFailFill = "#f8d7da";
constexpr const char* kColorFailText = "#842029";
constexpr const char* kColorSkipFill = "#eeeeee";
constexpr const char* kColorSkipText = "#6c757d";

}  // namespace bt::gui

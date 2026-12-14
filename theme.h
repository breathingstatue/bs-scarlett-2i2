#pragma once
#include <windows.h>

// The host owns the dialog. Keep all styling local to its window tree.
void stylePanel(HWND window, HINSTANCE module);
void showHelperSettings(HWND window, bool active, bool keepActive);

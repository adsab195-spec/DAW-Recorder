#pragma once
#include <vector>
struct WinRect { int x, y, w, h; };
std::vector<WinRect> listWindows();
// Rounded corners (Windows 11) and hidden from screen capture.
void styleWindow(void* nativeHandle);

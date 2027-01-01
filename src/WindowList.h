#pragma once
#include <vector>
struct WinRect { int x, y, w, h; };
std::vector<WinRect> listWindows();
// Rounded corners (Windows 11) and hidden from screen capture.
void styleWindow(void* nativeHandle);
// Clips the window to a pill shape (Windows), or restores it.
void pillShape(void* nativeHandle, bool pill);
// Global mouse/keyboard state. combo is set only when a new key goes down.
struct InputState { int x = 0, y = 0; bool left = false, right = false, middle = false; const char* combo = nullptr; };
InputState readInput(bool keys);
void requestKeyAccess();
// Below-normal priority for this app and the processes it starts.
void lowPriority();

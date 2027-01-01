#include "WindowList.h"
#include <string>
#ifdef _WIN32
#include <windows.h>
static bool down(int k) { return (GetAsyncKeyState(k) & 0x8000) != 0; }
void requestKeyAccess() {}
struct Key { int code; const char* name; };
static const Key special[] = { {VK_SPACE,"Space"},{VK_RETURN,"Enter"},{VK_ESCAPE,"Esc"},{VK_TAB,"Tab"},{VK_BACK,"Backspace"},
    {VK_DELETE,"Delete"},{VK_LEFT,"Left"},{VK_RIGHT,"Right"},{VK_UP,"Up"},{VK_DOWN,"Down"},{VK_HOME,"Home"},{VK_END,"End"},
    {VK_PRIOR,"PgUp"},{VK_NEXT,"PgDn"},{VK_OEM_PLUS,"+"},{VK_OEM_MINUS,"-"},{VK_OEM_COMMA,","},{VK_OEM_PERIOD,"."} };
static std::string keyName(int k)
{
    if ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9')) return std::string(1, (char) k);
    if (k >= VK_F1 && k <= VK_F12) return "F" + std::to_string(k - VK_F1 + 1);
    if (k >= VK_NUMPAD0 && k <= VK_NUMPAD9) return "Num " + std::to_string(k - VK_NUMPAD0);
    for (auto& s : special) if (s.code == k) return s.name;
    return {};
}
static std::string modifiers()
{
    std::string m;
    if (down(VK_CONTROL)) m += "Ctrl + ";
    if (down(VK_MENU)) m += "Alt + ";
    if (down(VK_SHIFT)) m += "Shift + ";
    if (down(VK_LWIN) || down(VK_RWIN)) m += "Win + ";
    return m;
}
static void readMouse(InputState& s)
{
    POINT p;
    GetCursorPos(&p);
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    s = { (int) p.x, (int) p.y, down(swapped ? VK_RBUTTON : VK_LBUTTON), down(swapped ? VK_LBUTTON : VK_RBUTTON), down(VK_MBUTTON) };
}
#else
#include <CoreGraphics/CoreGraphics.h>
static bool down(int k) { return CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, (CGKeyCode) k); }
void requestKeyAccess() { CGRequestListenEventAccess(); }
// macOS virtual key codes 0..126; nullptr = not shown (modifiers etc.)
static const char* names[127] = {
    "A","S","D","F","H","G","Z","X","C","V",nullptr,"B","Q","W","E","R","Y","T","1","2","3","4","6","5","=","9","7","-","8","0",
    "]","O","U","[","I","P","Enter","L","J","'","K",";","\\",",","/","N","M",".","Tab","Space","`","Delete",nullptr,"Esc" };
static std::string keyName(int k)
{
    if (k == 123) return "Left";
    if (k == 124) return "Right";
    if (k == 125) return "Down";
    if (k == 126) return "Up";
    return names[k] ? names[k] : "";
}
static std::string modifiers()
{
    std::string m;
    if (down(59) || down(62)) m += "Ctrl + ";
    if (down(58) || down(61)) m += "Option + ";
    if (down(56) || down(60)) m += "Shift + ";
    if (down(55) || down(54)) m += "Cmd + ";
    return m;
}
static void readMouse(InputState& s)
{
    auto e = CGEventCreate(nullptr);
    const auto p = CGEventGetLocation(e);
    CFRelease(e);
    const auto src = kCGEventSourceStateCombinedSessionState;
    s = { (int) p.x, (int) p.y, CGEventSourceButtonState(src, kCGMouseButtonLeft),
          CGEventSourceButtonState(src, kCGMouseButtonRight), CGEventSourceButtonState(src, kCGMouseButtonCenter) };
}
#endif

InputState readInput(bool keys)
{
    InputState s;
    readMouse(s);
    static bool held[256] = {};
    static std::string combo;
  #ifdef _WIN32
    const int count = 256;
  #else
    const int count = 127;
  #endif
    for (int k = 8; keys && k < count + 0; ++k)
    {
        const auto name = keyName(k);
        if (name.empty()) continue;
        const bool now = down(k);
        if (now && ! held[k]) { combo = modifiers() + name; s.combo = combo.c_str(); }
        held[k] = now;
    }
  #ifndef _WIN32
    for (int k = 0; keys && k < 8; ++k)
    {
        const bool now = down(k);
        if (now && ! held[k]) { combo = modifiers() + keyName(k); s.combo = combo.c_str(); }
        held[k] = now;
    }
  #endif
    return s;
}

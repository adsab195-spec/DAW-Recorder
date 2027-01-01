// Visible windows, front to back. Kept apart from JUCE to avoid name clashes.
#include "WindowList.h"
#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
static BOOL CALLBACK visit(HWND h, LPARAM out)
{
    DWORD pid = 0, cloaked = 0;
    GetWindowThreadProcessId(h, &pid);
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    RECT r;
    if (IsWindowVisible(h) && ! IsIconic(h) && ! cloaked && pid != GetCurrentProcessId()
        && GetWindowTextLengthW(h) > 0 && lstrcmpW(cls, L"Progman") != 0
        && SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))))
        reinterpret_cast<std::vector<WinRect>*>(out)->push_back({ r.left, r.top, r.right - r.left, r.bottom - r.top });
    return TRUE;
}
std::vector<WinRect> listWindows()
{
    std::vector<WinRect> v;
    EnumWindows(visit, reinterpret_cast<LPARAM>(&v));
    return v;
}
#else
#include <CoreGraphics/CoreGraphics.h>
#include <unistd.h>
std::vector<WinRect> listWindows()
{
    std::vector<WinRect> v;
    auto list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (list == nullptr) return v;
    for (CFIndex i = 0; i < CFArrayGetCount(list); ++i)
    {
        auto d = (CFDictionaryRef) CFArrayGetValueAtIndex(list, i);
        int layer = -1, pid = 0;
        if (auto n = (CFNumberRef) CFDictionaryGetValue(d, kCGWindowLayer)) CFNumberGetValue(n, kCFNumberIntType, &layer);
        if (auto n = (CFNumberRef) CFDictionaryGetValue(d, kCGWindowOwnerPID)) CFNumberGetValue(n, kCFNumberIntType, &pid);
        CGRect r;
        auto b = (CFDictionaryRef) CFDictionaryGetValue(d, kCGWindowBounds);
        if (layer == 0 && pid != getpid() && b && CGRectMakeWithDictionaryRepresentation(b, &r))
            v.push_back({ (int) r.origin.x, (int) r.origin.y, (int) r.size.width, (int) r.size.height });
    }
    CFRelease(list);
    return v;
}
#endif

#ifdef _WIN32
void styleWindow(void* handle)
{
    auto h = (HWND) handle;
    SetWindowDisplayAffinity(h, 0x11); // WDA_EXCLUDEFROMCAPTURE
    int round = 2;
    DwmSetWindowAttribute(h, 33, &round, sizeof(round));
}
#else
#include <objc/message.h>
#include <objc/runtime.h>
void styleWindow(void* view)
{
    auto window = ((id (*)(id, SEL)) objc_msgSend)((id) view, sel_registerName("window"));
    ((void (*)(id, SEL, unsigned long)) objc_msgSend)(window, sel_registerName("setSharingType:"), 0);
}
#endif

void pillShape(void* handle, bool pill)
{
#ifdef _WIN32
    auto h = (HWND) handle;
    RECT r;
    GetWindowRect(h, &r);
    const int w = r.right - r.left, t = r.bottom - r.top;
    SetWindowRgn(h, pill ? CreateRoundRectRgn(0, 0, w + 1, t + 1, t, t) : nullptr, TRUE);
#else
    (void) handle; (void) pill;
#endif
}

#ifdef _WIN32
void lowPriority() { SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS); }
#else
#include <sys/resource.h>
void lowPriority() { setpriority(PRIO_PROCESS, 0, 10); }
#endif

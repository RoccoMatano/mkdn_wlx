#include "pch.h"
#include "md2html.h"
#include "min_ie_host.h"

void dbg_printf(const char* fmt, ...)
{
    va_list argptr;
    char buffer[1024];

    va_start(argptr, fmt);
    _vsnprintf(buffer, sizeof(buffer) - 1, fmt, argptr);
    buffer[sizeof(buffer) - 1] = 0;
    va_end(argptr);
    OutputDebugStringA(buffer);
}

////////////////////////////////////////////////////////////////////////////////

extern "C" BYTE __ImageBase;
HINSTANCE const IMG_HINST = reinterpret_cast<HINSTANCE>(&__ImageBase);
static ATOM wnd_class = 0;

////////////////////////////////////////////////////////////////////////////////

BOOL WINAPI entry_point(HINSTANCE, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_DETACH && wnd_class)
    {
        UnregisterClass(MAKEINTRESOURCE(wnd_class), IMG_HINST);
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MinimalIeHost* host = nullptr;
    if (msg == WM_NCCREATE)
    {
        auto* cs = reinterpret_cast<CREATESTRUCT*>(lp);
        host = static_cast<MinimalIeHost*>(cs->lpCreateParams);
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(host));
    }
    else
    {
        const auto ptr = GetWindowLongPtr(hwnd, GWLP_USERDATA);
        host = reinterpret_cast<MinimalIeHost*>(ptr);
    }
    if (host)
    {
        switch (msg)
        {
        case WM_SIZE:
            host->resize_browser(hwnd);
            return 0;
        case WM_SETFOCUS:
            host->pass_on_focus(hwnd);
            return 0;

        case WM_DESTROY:
            SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
            delete host;
            return 0;
        }
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

////////////////////////////////////////////////////////////////////////////////

PLUGIN_API void ListGetDetectString(PSTR detect_str, int maxlen)
{
    static const CHAR ds[] = "EXT=\"MD\"";
    strncpy(detect_str, ds, maxlen - 1);
    detect_str[maxlen - 1] = '\0';
}

////////////////////////////////////////////////////////////////////////////////

PLUGIN_API HWND ListLoadW(HWND parent, PCWSTR fname, int)
{
    if (FAILED(OleInitialize(nullptr)))
    {
        TRACE("OleInitialize failed\n");
        return nullptr;
    }

    auto* host = new MinimalIeHost();
    if (wnd_class == 0)
    {
        WNDCLASS wc{};
        wc.lpfnWndProc    = wnd_proc;
        wc.hInstance      = IMG_HINST;
        wc.lpszClassName  = L"mkdn_wlx";
        wc.style          = CS_HREDRAW | CS_VREDRAW;
        wnd_class = RegisterClass(&wc);
        if (wnd_class == 0)
        {
            return nullptr;
        }
    }

    auto html = md2html(fname);
    if (!html.data)
    {
        TRACE("md2html failed\n");
        return nullptr;
    }

    RECT rc;
    GetClientRect(parent, &rc);
    auto width = rc.right - rc.left;
    auto height = rc.bottom - rc.top;
    auto hwnd = CreateWindow(
        MAKEINTRESOURCE(wnd_class),
        L"",
        WS_CHILD | WS_VISIBLE,
        0,
        0,
        width,
        height,
        parent,
        nullptr,
        IMG_HINST,
        host
        );
    if (hwnd)
    {
        if (!host->create_browser(hwnd))
        {
            DestroyWindow(hwnd);
            hwnd = nullptr;
            TRACE("create_browser failed\n");
        }
        if (!host->write_html(html.data, html.size))
        {
            DestroyWindow(hwnd);
            hwnd = nullptr;
            TRACE("write_html failed\n");
        }
    }
    free(const_cast<char*>(html.data));
    return hwnd;
}

////////////////////////////////////////////////////////////////////////////////

PLUGIN_API void WINAPI ListCloseWindow(HWND list_wnd)
{
    DestroyWindow(list_wnd);
}

////////////////////////////////////////////////////////////////////////////////

PLUGIN_API INT WINAPI ListSearchTextW(HWND plugin, PCWSTR search, INT flags)
{
    const auto ptr = GetWindowLongPtr(plugin, GWLP_USERDATA);
    auto host = reinterpret_cast<MinimalIeHost*>(ptr);
    if (host)
    {
        if (flags & lcs_findfirst)
        {
            const bool match_case = flags & lcs_matchcase;
            const bool whole_words = flags & lcs_wholewords;
            host->find_text(search, match_case, whole_words);
        }
        else
        {
            host->find_next();
        }
    }
    return LISTPLUGIN_OK;
}

////////////////////////////////////////////////////////////////////////////////

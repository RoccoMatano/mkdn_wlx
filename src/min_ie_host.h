
#pragma once
#include "pch.h"

#define SURPRISINGLY_DISPENSABLE

// minimal IE host object NOT participating in ref counting.
class MinimalIeHost:
    public IOleClientSite,
    public IOleInPlaceSite,
    public IOleInPlaceFrame,
    public IDocHostUIHandler,
    public IDispatch
{
public:
    HWND m_parent = nullptr;
    IOleObject* m_oleo = nullptr;
    IWebBrowser2* m_browser = nullptr;
    IConnectionPoint* m_cp = nullptr;
    DWORD m_cookie = 0;

    // keyboard handling
    IOleInPlaceActiveObject* m_active = nullptr;
    HWND m_ieServer = nullptr;
    WNDPROC m_origProc = nullptr;

    // searching
    IDispatch* m_find_range = nullptr;
    BSTR m_find_text = nullptr;
    long m_find_flags = 0;

    ////////////////////////////////////////////////////////////////////////////

    MinimalIeHost() = default;

    ~MinimalIeHost()
    {
        clear_find();
        unhook_ie_server();
        if (m_cp)
        {
            if (m_cookie)
            {
                m_cp->Unadvise(m_cookie);
            }
            m_cp->Release();
        }
        if (m_browser)
        {
            m_browser->Release();
        }
        if (m_oleo)
        {
            m_oleo->Close(OLECLOSE_NOSAVE);
            m_oleo->SetClientSite(nullptr);
            m_oleo->Release();
        }
    }

    ////////////////////////////////////////////////////////////////////////////

    static void* operator new(size_t size)
    {
        return HeapAlloc(
            GetProcessHeap(),
            HEAP_ZERO_MEMORY | HEAP_GENERATE_EXCEPTIONS,
            size
            );
    }

    static void operator delete(void* p) noexcept
    {
        HeapFree(GetProcessHeap(), 0, p);
    }

    ////////////////////////////////////////////////////////////////////////////

    static HRESULT dispatch(
        IDispatch* obj,
        const wchar_t* name,
        WORD flags,
        VARIANT* args,
        UINT nargs,
        VARIANT* result
        )
    {
        if (nargs > 4)
        {
            return E_INVALIDARG;
        }
        DISPID id = 0;
        LPOLESTR oname = const_cast<LPOLESTR>(name);
        HRESULT hr = obj->GetIDsOfNames(
            IID_NULL,
            &oname,
            1,
            LOCALE_USER_DEFAULT,
            &id
            );
        if (FAILED(hr))
        {
            return hr;
        }
        VARIANT rev[4];     // IDispatch wants the arguments in reverse order
        for (UINT i = 0; i < nargs; ++i)
        {
            rev[i] = args[nargs - 1 - i];
        }
        DISPPARAMS params = {};
        params.cArgs = nargs;
        params.rgvarg = nargs != 0 ? rev : nullptr;
        return obj->Invoke(
            id,
            IID_NULL,
            LOCALE_USER_DEFAULT,
            flags,
            &params,
            result,
            nullptr,
            nullptr
            );
    }

    static HRESULT dispatch(IDispatch* obj, const wchar_t* name, VARIANT* arg)
    {
        return dispatch(obj, name, DISPATCH_METHOD, arg, arg ? 1 : 0, nullptr);
    }

    static IDispatch* dispatch(IDispatch* obj, const wchar_t* name, WORD flags)
    {
        VARIANT res;
        VariantInit(&res);
        IDispatch* out = nullptr;
        bool succ = (
            SUCCEEDED(dispatch(obj, name, flags, nullptr, 0, &res)) &&
            res.vt == VT_DISPATCH &&
            res.pdispVal != nullptr
            );

        if (succ)
        {
            out = res.pdispVal;
            out->AddRef();
        }
        VariantClear(&res);
        return out;
    }

    ////////////////////////////////////////////////////////////////////////////

    // Pumps messages until the browser has finished loading.
    // Returns false if WM_QUIT arrived.
    bool wait_for_ready()
    {
#ifndef SURPRISINGLY_DISPENSABLE
        for (;;)
        {
            READYSTATE state = READYSTATE_UNINITIALIZED;
            m_browser->get_ReadyState(&state);
            if (state == READYSTATE_COMPLETE)
            {
                return true;
            }
            MSG msg;
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_QUIT)
                {
                    PostQuitMessage(static_cast<int>(msg.wParam));
                    return false;
                }
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            Sleep(1);
        }
#else
        return true;
#endif
    }

    ////////////////////////////////////////////////////////////////////////////

    bool write_html(const char* utf8, int u8len)
    {
        int len = MultiByteToWideChar(CP_UTF8, 0, utf8, u8len, nullptr, 0);
        if (len <= 0)
        {
            return false;
        }
        clear_find();

        VARIANT empty;
        VariantInit(&empty);
        BSTR url = SysAllocString(L"about:blank");
        HRESULT hr = m_browser->Navigate(url, &empty, &empty, &empty, &empty);
        SysFreeString(url);
        if (FAILED(hr) || !wait_for_ready())
        {
            return false;
        }

        IDispatch* disp = nullptr;
        if (FAILED(m_browser->get_Document(&disp)) || disp == nullptr)
        {
            return false;
        }

        VARIANT arg;
        VariantInit(&arg);
        arg.vt = VT_BSTR;
        arg.bstrVal = SysAllocStringLen(nullptr, len - 1);
        if (arg.bstrVal == nullptr)
        {
            disp->Release();
            return false;
        }
        MultiByteToWideChar(CP_UTF8, 0, utf8, u8len, arg.bstrVal, len);

        // Late-bound calls to the HTML document (avoids needing mshtml.h).
        hr = dispatch(disp, L"write", &arg);
        if (SUCCEEDED(hr))
        {
            hr = dispatch(disp, L"close", nullptr);
        }
        VariantClear(&arg);
        disp->Release();

        // now it's time to hook the IE server window
        hook_ie_server();

        return SUCCEEDED(hr);
    }

    void clear_find()
    {
        if (m_find_range)
        {
            m_find_range->Release();
            m_find_range = nullptr;
        }
        if (m_find_text)
        {
            SysFreeString(m_find_text);
            m_find_text = nullptr;
        }
    }

    IDispatch* create_body_range()
    {
        if (m_browser == nullptr)
        {
            return nullptr;
        }
        IDispatch* doc = nullptr;
        if (FAILED(m_browser->get_Document(&doc)) || doc == nullptr)
        {
            return nullptr;
        }
        auto* body = dispatch(doc, L"body", DISPATCH_PROPERTYGET);
        doc->Release();
        if (body == nullptr)
        {
            return nullptr;
        }
        auto* range = dispatch(body, L"createTextRange", DISPATCH_METHOD);
        body->Release();
        return range;
    }

    bool search_in(IDispatch* range)
    {
        VARIANT args[3];
        for (VARIANT& a : args)
        {
            VariantInit(&a);
        }
        args[0].vt = VT_BSTR;           // not owned by the VARIANT: no clear
        args[0].bstrVal = m_find_text;
        args[1].vt = VT_I4;             // large count: search to the end
        args[1].lVal = INT_MAX;
        args[2].vt = VT_I4;
        args[2].lVal = m_find_flags;

        VARIANT res;
        VariantInit(&res);
        HRESULT hr = dispatch(range, L"findText", DISPATCH_METHOD, args, 3, &res);
        const bool found = (
            SUCCEEDED(hr) &&
            res.vt == VT_BOOL &&
            res.boolVal != VARIANT_FALSE
            );
        VariantClear(&res);

        if (found)
        {
            dispatch(range, L"select", DISPATCH_METHOD, nullptr, 0, nullptr);
            VARIANT top;
            VariantInit(&top);
            top.vt = VT_BOOL;
            top.boolVal = VARIANT_TRUE;
            dispatch(range, L"scrollIntoView", DISPATCH_METHOD, &top, 1, nullptr);
        }
        return found;
    }

    void find_text(const wchar_t* text, bool match_case, bool whole_words)
    {
        clear_find();
        if (!m_browser || !text || text[0] == L'\0')
        {
            return;
        }

        m_find_flags = 0;
        if (whole_words)
        {
            m_find_flags |= 2;
        }
        if (match_case)
        {
            m_find_flags |= 4;
        }
        m_find_text = SysAllocString(text);
        if (m_find_text == nullptr)
        {
            return;
        }

        IDispatch* range = create_body_range();
        if (range == nullptr)
        {
            clear_find();
            return;
        }
        if (search_in(range))
        {
            m_find_range = range;   // remember the position of the match
        }
        else
        {
            range->Release();
        }
    }

    void find_next()
    {
        if (!m_find_text)
        {
            return;
        }
        if (m_find_range)
        {
            VARIANT toEnd;              // collapse(false): continue at its end
            VariantInit(&toEnd);
            toEnd.vt = VT_BOOL;
            toEnd.boolVal = VARIANT_FALSE;
            dispatch(m_find_range, L"collapse", DISPATCH_METHOD, &toEnd, 1, nullptr);
            if (search_in(m_find_range))
            {
                return;
            }
        }
        // No match yet or end reached: (re)start from the top.
        IDispatch* range = create_body_range();
        if (!range)
        {
            return;
        }
        if (search_in(range))
        {
            if (m_find_range)
            {
                m_find_range->Release();
            }
            m_find_range = range;
            return;
        }
        range->Release();
        return;
    }

    ////////////////////////////////////////////////////////////////////////////

    void resize_browser(HWND parent)
    {
        if (m_oleo == nullptr)
        {
            return;
        }
        IOleInPlaceObject* inPlace = nullptr;
        HRESULT hr = m_oleo->QueryInterface(IID_PPV_ARGS(&inPlace));
        if (SUCCEEDED(hr))
        {
            RECT rc;
            GetClientRect(parent, &rc);
            inPlace->SetObjectRects(&rc, &rc);
            inPlace->Release();
        }
    }

    ////////////////////////////////////////////////////////////////////////////

    void pass_on_focus(HWND parent)
    {
        if (m_oleo != nullptr)
        {
            RECT rc;
            GetClientRect(parent, &rc);
            m_oleo->DoVerb(
                OLEIVERB_UIACTIVATE,
                nullptr,
                this,
                0,
                parent,
                &rc
                );
        }
    }

    ////////////////////////////////////////////////////////////////////////////

    void connect_events()
    {
        IConnectionPointContainer* cpc = nullptr;
        HRESULT hr = m_browser->QueryInterface(IID_PPV_ARGS(&cpc));
        if (SUCCEEDED(hr))
        {
            hr = cpc->FindConnectionPoint(DIID_DWebBrowserEvents2, &m_cp);
            if (SUCCEEDED(hr))
            {
                hr = m_cp->Advise(static_cast<IDispatch*>(this), &m_cookie);
                if (FAILED(hr))
                {
                    m_cookie = 0;
                }
            }
            cpc->Release();
        }
    }

    ////////////////////////////////////////////////////////////////////////////

    bool create_browser(HWND parent)
    {
        m_parent = parent;
        HRESULT hr = CoCreateInstance(
            CLSID_WebBrowser,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&m_oleo)
            );
        if (FAILED(hr))
        {
            TRACE("CreateInstance failed: %08x\n", hr);
            return false;
        }

#ifndef SURPRISINGLY_DISPENSABLE
        IPersistStreamInit* psi = nullptr;
        hr = m_oleo->QueryInterface(IID_PPV_ARGS(&psi));
        if (SUCCEEDED(hr))
        {
            psi->InitNew();
            psi->Release();
        }
#endif

        m_oleo->SetClientSite(this);

#ifndef SURPRISINGLY_DISPENSABLE
        OleSetContainedObject(m_oleo, TRUE);
#endif

        RECT rc;
        GetClientRect(parent, &rc);
        hr = m_oleo->DoVerb(
            OLEIVERB_INPLACEACTIVATE,
            nullptr,
            this,
            0,
            parent,
            &rc
            );
        if (FAILED(hr))
        {
            return false;
        }
        hr = m_oleo->QueryInterface(IID_PPV_ARGS(&m_browser));
        if (FAILED(hr))
        {
            return false;
        }
        m_browser->put_Silent(VARIANT_TRUE);
        connect_events();
        resize_browser(parent);
        return true;
    }

    ////////////////////////////////////////////////////////////////////////////

    // keyboard handling

    static const wchar_t* prop_name()
    {
        return L"MinimalIeHost";
    }

    static BOOL CALLBACK find_server(HWND hwnd, LPARAM lp)
    {
        wchar_t cls[32];
        if (GetClassName(hwnd, cls, 32))
        {
            if (wcscmp(cls, L"Internet Explorer_Server") == 0)
            {
                *reinterpret_cast<HWND*>(lp) = hwnd;
                return FALSE;
            }
        }
        return TRUE;
    }

    void hook_ie_server()
    {
        if (m_ieServer != nullptr)
        {
            return;
        }
        HWND ie = nullptr;
        EnumChildWindows(m_parent, find_server, reinterpret_cast<LPARAM>(&ie));
        if (ie == nullptr)
        {
            return;
        }
        if (m_active == nullptr)
        {
            m_browser->QueryInterface(IID_PPV_ARGS(&m_active));
        }
        SetProp(ie, prop_name(), this);
        auto new_proc = reinterpret_cast<LONG_PTR>(ie_subclass_proc);
        auto orig = SetWindowLongPtr(ie, GWLP_WNDPROC, new_proc);
        m_origProc = reinterpret_cast<WNDPROC>(orig);
        m_ieServer = ie;
        TRACE("hooked %p\n", ie);
    }

    void unhook_ie_server()
    {
        if (m_ieServer != nullptr && IsWindow(m_ieServer))
        {
            auto curr_proc = GetWindowLongPtr(m_ieServer, GWLP_WNDPROC);
            auto our_proc = reinterpret_cast<LONG_PTR>(ie_subclass_proc);
            if (curr_proc == our_proc)
            {
                auto orig_proc = reinterpret_cast<LONG_PTR>(m_origProc);
                TRACE("unhook\n");
                SetWindowLongPtr(m_ieServer, GWLP_WNDPROC, orig_proc);
                RemoveProp(m_ieServer, prop_name());
            }
        }
        m_ieServer = nullptr;
        m_origProc = nullptr;
        if (m_active != nullptr)
        {
            m_active->Release();
            m_active = nullptr;
        }
    }

    // Returns true if the key was consumed.
    bool handle_key(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

        // Esc, N, P and 1..9 are Total Commander lister keys.
        const bool is_lister_key = (
            wp == VK_ESCAPE ||
            wp == 'N' ||
            wp == 'P' ||
            (wp >= '1' && wp <= '9') ||
            (wp >= VK_F2 && wp <= VK_F7)
            );
        if (!ctrl && !alt && is_lister_key)
        {
            HWND lister = GetAncestor(m_parent, GA_ROOT);
            if (lister != nullptr)
            {
                TRACE("post msg to lister\n");
                PostMessage(lister, WM_KEYDOWN, wp, lp);
            }
            return true;
        }

        // Let MSHTML handle Ctrl+A, Ctrl+C, Tab, ...
        if (m_active != nullptr)
        {
            const DWORD pos = GetMessagePos();
            MSG m = {
                hwnd,
                msg,
                wp,
                lp,
                DWORD(GetMessageTime()),
                {SHORT(LOWORD(pos)), SHORT(HIWORD(pos))}
                };
            TRACE("hook trying TranslateAccelerator\n");
            const HRESULT hr = m_active->TranslateAccelerator(&m);
            return hr == S_OK;
        }
        return false;
    }

    static LRESULT CALLBACK
    ie_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        auto* self = static_cast<MinimalIeHost*>(GetProp(hwnd, prop_name()));
        if (self == nullptr || self->m_origProc == nullptr)
        {
            return DefWindowProc(hwnd, msg, wp, lp);
        }

        if (msg == WM_NCDESTROY)
        {
            auto orig = self->m_origProc;
            auto lp_orig = reinterpret_cast<LONG_PTR>(orig);
            SetWindowLongPtr(hwnd, GWLP_WNDPROC, lp_orig);
            RemoveProp(hwnd, prop_name());
            self->m_ieServer = nullptr;
            self->m_origProc = nullptr;
            return CallWindowProc(orig, hwnd, msg, wp, lp);
        }

        if (msg == WM_KEYDOWN && self->handle_key(hwnd, msg, wp, lp))
        {
            return 0;
        }
        return CallWindowProc(self->m_origProc, hwnd, msg, wp, lp);
    }

    ////////////////////////////////////////////////////////////////////////////

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID id, void** ppv) override
    {
        *ppv = nullptr;
        if (id == IID_IUnknown || id == IID_IOleClientSite)
        {
            *ppv = static_cast<IOleClientSite*>(this);
        }
        else if (id == IID_IOleWindow || id == IID_IOleInPlaceSite)
        {
            *ppv = static_cast<IOleInPlaceSite*>(this);
        }
        else if (id == IID_IOleInPlaceUIWindow || id == IID_IOleInPlaceFrame)
        {
            *ppv = static_cast<IOleInPlaceFrame*>(this);
        }
        else if (id == IID_IDocHostUIHandler)
        {
            *ppv = static_cast<IDocHostUIHandler*>(this);
        }
        else if (id == IID_IDispatch || id == DIID_DWebBrowserEvents2)
        {
            *ppv = static_cast<IDispatch*>(this);
        }
        if (*ppv == nullptr)
        {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 1;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    ////////////////////////////////////////////////////////////////////////////

    // IOleClientSite
    STDMETHODIMP SaveObject() override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP GetMoniker(DWORD, DWORD, IMoniker**) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP GetContainer(IOleContainer** pp) override
    {
        *pp = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP ShowObject() override
    {
        return S_OK;
    }

    STDMETHODIMP OnShowWindow(BOOL) override
    {
        return S_OK;
    }

    STDMETHODIMP RequestNewObjectLayout() override
    {
        return E_NOTIMPL;
    }

    ////////////////////////////////////////////////////////////////////////////

    // IOleWindow (shared by IOleInPlaceSite and IOleInPlaceFrame)
    STDMETHODIMP GetWindow(HWND* phwnd) override
    {
        *phwnd = m_parent;
        return S_OK;
    }

    STDMETHODIMP ContextSensitiveHelp(BOOL) override
    {
        return E_NOTIMPL;
    }

    ////////////////////////////////////////////////////////////////////////////

    // IOleInPlaceSite
    STDMETHODIMP CanInPlaceActivate() override
    {
        return S_OK;
    }

    STDMETHODIMP OnInPlaceActivate() override
    {
        return S_OK;
    }

    STDMETHODIMP OnUIActivate() override
    {
        return S_OK;
    }

    STDMETHODIMP GetWindowContext(
        IOleInPlaceFrame** ppFrame,
        IOleInPlaceUIWindow** ppDoc,
        LPRECT prcPos,
        LPRECT prcClip,
        LPOLEINPLACEFRAMEINFO pInfo) override
    {
        *ppFrame = static_cast<IOleInPlaceFrame*>(this);
        AddRef();
        *ppDoc = nullptr;
        GetClientRect(m_parent, prcPos);
        *prcClip = *prcPos;
        pInfo->cb = sizeof(OLEINPLACEFRAMEINFO);
        pInfo->fMDIApp = FALSE;
        pInfo->hwndFrame = m_parent;
        pInfo->haccel = nullptr;
        pInfo->cAccelEntries = 0;
        return S_OK;
    }

    STDMETHODIMP Scroll(SIZE) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP OnUIDeactivate(BOOL) override
    {
        return S_OK;
    }

    STDMETHODIMP OnInPlaceDeactivate() override
    {
        return S_OK;
    }

    STDMETHODIMP DiscardUndoState() override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP DeactivateAndUndo() override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP OnPosRectChange(LPCRECT) override
    {
        return S_OK;
    }

    ////////////////////////////////////////////////////////////////////////////

    // IOleInPlaceUIWindow / IOleInPlaceFrame
    STDMETHODIMP GetBorder(LPRECT) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP RequestBorderSpace(LPCBORDERWIDTHS) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP SetBorderSpace(LPCBORDERWIDTHS) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP SetActiveObject(
        IOleInPlaceActiveObject*,
        LPCOLESTR) override
    {
        return S_OK;
    }

    STDMETHODIMP InsertMenus(HMENU, LPOLEMENUGROUPWIDTHS) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP SetMenu(HMENU, HOLEMENU, HWND) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP RemoveMenus(HMENU) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP SetStatusText(LPCOLESTR) override
    {
        return S_OK;
    }

    // Also satisfies IDocHostUIHandler::EnableModeless
    STDMETHODIMP EnableModeless(BOOL) override
    {
        return S_OK;
    }

    STDMETHODIMP TranslateAccelerator(LPMSG, WORD) override
    {
        return E_NOTIMPL;
    }

    ////////////////////////////////////////////////////////////////////////////

    // IDocHostUIHandler
    STDMETHODIMP ShowContextMenu(
        DWORD,
        POINT*,
        IUnknown*,
        IDispatch*) override
    {
        return S_OK; // suppresses the menu
    }

    STDMETHODIMP GetHostInfo(DOCHOSTUIINFO* pInfo) override
    {
        pInfo->cbSize = sizeof(DOCHOSTUIINFO);
        pInfo->dwFlags = DOCHOSTUIFLAG_NO3DBORDER |
                         DOCHOSTUIFLAG_THEME |
                         DOCHOSTUIFLAG_DPI_AWARE |
                         DOCHOSTUIFLAG_DISABLE_HELP_MENU;
        pInfo->dwDoubleClick = DOCHOSTUIDBLCLK_DEFAULT;
        return S_OK;
    }

    STDMETHODIMP ShowUI(
        DWORD,
        IOleInPlaceActiveObject*,
        IOleCommandTarget*,
        IOleInPlaceFrame*,
        IOleInPlaceUIWindow*) override
    {
        return S_OK;
    }

    STDMETHODIMP HideUI() override
    {
        return S_OK;
    }

    STDMETHODIMP UpdateUI() override
    {
        return S_OK;
    }

    STDMETHODIMP OnDocWindowActivate(BOOL) override
    {
        return S_OK;
    }

    STDMETHODIMP OnFrameWindowActivate(BOOL) override
    {
        return S_OK;
    }

    STDMETHODIMP ResizeBorder(
        LPCRECT,
        IOleInPlaceUIWindow*,
        BOOL) override
    {
        return S_OK;
    }

    STDMETHODIMP TranslateAccelerator(
        LPMSG,
        const GUID*,
        DWORD) override
    {
        return S_FALSE;
    }

    STDMETHODIMP GetOptionKeyPath(LPOLESTR*, DWORD) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP GetDropTarget(IDropTarget*, IDropTarget**) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP GetExternal(IDispatch** pp) override
    {
        *pp = nullptr;
        return E_NOTIMPL;
    }

    STDMETHODIMP TranslateUrl(DWORD, OLECHAR*, OLECHAR** pp) override
    {
        *pp = nullptr;
        return E_NOTIMPL;
    }

    STDMETHODIMP FilterDataObject(IDataObject*, IDataObject** pp) override
    {
        *pp = nullptr;
        return E_NOTIMPL;
    }

    ////////////////////////////////////////////////////////////////////////////

    // Link handling (DWebBrowserEvents2 sink)

    static bool is_safe_scheme(const wchar_t* u)
    {
        return _wcsnicmp(u, L"http://", 7) == 0 ||
               _wcsnicmp(u, L"https://", 8) == 0 ||
               _wcsnicmp(u, L"mailto:", 7) == 0;
    }

    void open_externally(const wchar_t* url)
    {
        if (url != nullptr && is_safe_scheme(url))
        {
            ShellExecute(
                m_parent,
                L"open",
                url,
                nullptr,
                nullptr,
                SW_SHOWNORMAL
                );
        }
    }

    static const wchar_t* variant_to_string(const VARIANT* v)
    {
        if (v->vt == (VT_BYREF | VT_VARIANT) && v->pvarVal != nullptr)
        {
            v = v->pvarVal;
        }
        if (v->vt == VT_BSTR)
        {
            return v->bstrVal;
        }
        if (v->vt == (VT_BYREF | VT_BSTR) && v->pbstrVal != nullptr)
        {
            return *v->pbstrVal;
        }
        return nullptr;
    }

    static VARIANT_BOOL* variant_to_cancel(const VARIANT* v)
    {
        if (v->vt == (VT_BYREF | VT_BOOL))
        {
            return v->pboolVal;
        }
        return nullptr;
    }

    ////////////////////////////////////////////////////////////////////////////

    // IDispatch (event sink only)

    STDMETHODIMP GetTypeInfoCount(UINT* n) override
    {
        *n = 0;
        return S_OK;
    }

    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo**) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP Invoke(
        DISPID dispid,
        REFIID,
        LCID,
        WORD,
        DISPPARAMS* p,
        VARIANT*,
        EXCEPINFO*,
        UINT*) override
    {
        switch (dispid)
        {
        case DISPID_BEFORENAVIGATE2:
            // Arguments arrive in reverse order:
            // [6]=pDisp [5]=URL [4]=Flags [3]=TargetFrameName
            // [2]=PostData [1]=Headers [0]=Cancel
            if (p != nullptr && p->cArgs == 7)
            {
                const wchar_t* url = variant_to_string(&p->rgvarg[5]);
                VARIANT_BOOL* cancel = variant_to_cancel(&p->rgvarg[0]);
                if (url != nullptr &&
                    cancel != nullptr &&
                    wcsncmp(url, L"about:blank", 11) != 0)
                {
                    *cancel = VARIANT_TRUE;
                    open_externally(url);
                }
            }
            break;

        case DISPID_NEWWINDOW3:
            // [4]=ppDisp [3]=Cancel [2]=Flags [1]=UrlContext [0]=Url
            // Fires for target="_blank" links and Shift/Ctrl-clicks.
            if (p != nullptr && p->cArgs == 5)
            {
                VARIANT_BOOL* cancel = variant_to_cancel(&p->rgvarg[3]);
                if (cancel != nullptr)
                {
                    *cancel = VARIANT_TRUE;
                    open_externally(variant_to_string(&p->rgvarg[0]));
                }
            }
            break;
        }
        return S_OK;
    }
};

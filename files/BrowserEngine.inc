// ---------------------------------------------------------------------------
// Brave adblock engine integration for the embedded browser
// (included by Browser.cpp). The matching itself is done by Brave's
// open-source adblock-rust engine (see AdBlock.cpp / files/adblock-ffi/);
// this file only wires WebView2 events to it:
//
//   WebResourceRequested  -> engine.check_network_request() per request
//   NavigationCompleted / SourceChanged -> engine.url_cosmetic_resources():
///     hide selectors become an injected <style>, scriptlets run as JS.
//
// Controlled by the Settings toggle (g_adBlock). No hand-rolled blocklists,
// no auto-skip scripts - if a rule blocks or hides something, it's a rule
// from the filter lists, evaluated by Brave's engine.
// ---------------------------------------------------------------------------

bool g_adBlock = true;

std::string NarrowFromWide(LPWSTR w) {
    if (!w) return {};
    int n = ::WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s((size_t)std::max(n - 1, 0), '\0');
    if (n > 1) ::WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

const char* ResourceTypeName(COREWEBVIEW2_WEB_RESOURCE_CONTEXT ctx) {
    switch (ctx) {
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT:        return "document";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE:           return "image";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_MEDIA:           return "media";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FONT:            return "font";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_SCRIPT:          return "script";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_STYLESHEET:      return "stylesheet";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_XML_HTTP_REQUEST:return "xmlhttprequest";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FETCH:           return "fetch";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_WEBSOCKET:       return "websocket";
        case COREWEBVIEW2_WEB_RESOURCE_CONTEXT_PING:            return "ping";
        default:                                                return "other";
    }
}

std::string JsonEscape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 16);
    for (char c : in) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out += c;      break;
        }
    }
    return out;
}

// --- network layer: ask Brave's engine about every request ---
class ResourceHandler : public ICoreWebView2WebResourceRequestedEventHandler {
    ULONG m_ref = 1;
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2WebResourceRequestedEventHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2WebResourceRequestedEventArgs* args) override {
        if (!g_adBlock || !args || !AdBlock::Ready()) return S_OK;
        ICoreWebView2WebResourceRequest* req = nullptr;
        if (FAILED(args->get_Request(&req)) || !req) return S_OK;

        LPWSTR uriW = nullptr, methodW = nullptr, srcW = nullptr;
        req->get_Uri(&uriW);
        req->get_Method(&methodW);
        if (sender) sender->get_Source(&srcW);
        COREWEBVIEW2_WEB_RESOURCE_CONTEXT ctx = COREWEBVIEW2_WEB_RESOURCE_CONTEXT_OTHER;
        args->get_ResourceContext(&ctx);

        std::string url = NarrowFromWide(uriW);
        if (!url.empty() &&
            AdBlock::ShouldBlock(url, NarrowFromWide(srcW), ResourceTypeName(ctx), NarrowFromWide(methodW))) {
            req->put_Uri(L"about:blank");
        }
        if (uriW) ::CoTaskMemFree(uriW);
        if (methodW) ::CoTaskMemFree(methodW);
        if (srcW) ::CoTaskMemFree(srcW);
        req->Release();
        return S_OK;
    }
};

// --- cosmetic layer: apply the engine's per-page hide rules + scriptlets ---
class CosmeticHandler : public ICoreWebView2NavigationCompletedEventHandler,
                        public ICoreWebView2SourceChangedEventHandler {
    ULONG m_ref = 1;

    void Apply(ICoreWebView2* sender) {
        if (!g_adBlock || !sender || !AdBlock::Ready()) return;
        LPWSTR srcW = nullptr;
        if (FAILED(sender->get_Source(&srcW)) || !srcW) return;
        std::string pageUrl = NarrowFromWide(srcW);
        ::CoTaskMemFree(srcW);
        if (pageUrl.empty() || pageUrl.rfind("http", 0) != 0) return;

        std::string hide = AdBlock::CosmeticHideSelectors(pageUrl);
        if (!hide.empty()) {
            for (char& c : hide) if (c == '\n') c = ',';
            std::string css = hide + "{display:none!important}";
            std::string js =
                "(function(){var old=document.getElementById('pcs-engine-hide');"
                "if(old)old.remove();var s=document.createElement('style');"
                "s.id='pcs-engine-hide';s.textContent=\"" + JsonEscape(css) + "\";"
                "if(document.documentElement)document.documentElement.appendChild(s);})()";
            std::wstring wjs = Wide(js);
            sender->ExecuteScript(wjs.c_str(), nullptr);
        }
        std::string script = AdBlock::CosmeticScript(pageUrl);
        if (!script.empty()) {
            std::wstring wjs = Wide(script);
            sender->ExecuteScript(wjs.c_str(), nullptr);
        }
    }

public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown ||
            riid == IID_ICoreWebView2NavigationCompletedEventHandler ||
            riid == IID_ICoreWebView2SourceChangedEventHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs*) override {
        Apply(sender);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) override {
        Apply(sender);
        return S_OK;
    }
};

// --- per-tab page state: title + URL for the tab strip ---
class TabStateHandler : public ICoreWebView2DocumentTitleChangedEventHandler,
                        public ICoreWebView2SourceChangedEventHandler {
    ULONG m_ref = 1;
    Tab*  m_tab;
public:
    explicit TabStateHandler(Tab* tab) : m_tab(tab) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown ||
            riid == IID_ICoreWebView2DocumentTitleChangedEventHandler ||
            riid == IID_ICoreWebView2SourceChangedEventHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    void Refresh(ICoreWebView2* sender) {
        if (!sender || !m_tab) return;
        LPWSTR w = nullptr;
        if (SUCCEEDED(sender->get_DocumentTitle(&w)) && w) { m_tab->title = NarrowFromWide(w); ::CoTaskMemFree(w); }
        w = nullptr;
        if (SUCCEEDED(sender->get_Source(&w)) && w) { m_tab->url = NarrowFromWide(w); ::CoTaskMemFree(w); }
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, IUnknown*) override {
        Refresh(sender);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2SourceChangedEventArgs*) override {
        Refresh(sender);
        return S_OK;
    }
};

// --- links that want a new window become new TABS inside PC Station ---
class NewWindowHandler : public ICoreWebView2NewWindowRequestedEventHandler {
    ULONG m_ref = 1;
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2NewWindowRequestedEventHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR uriW = nullptr;
        args->get_Uri(&uriW);
        std::string url = NarrowFromWide(uriW);
        if (uriW) ::CoTaskMemFree(uriW);
        args->put_Handled(TRUE);   // never let a popup escape to another browser
        if (!url.empty() && url != "about:blank") Browser::NewTab(url);
        return S_OK;
    }
};

// --- downloads started in a page go to the aria2 Downloads panel ---
// When aria2 is not even present, the browser downloads the file itself
// and this handler reports the outcome, so a download is never silent.
class DlStateHandler : public ICoreWebView2StateChangedEventHandler {
    ULONG m_ref = 1;
    std::string m_name;
    bool m_reported = false;
public:
    explicit DlStateHandler(const std::string& name) : m_name(name) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2StateChangedEventHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2DownloadOperation* op, IUnknown*) override {
        if (!op || m_reported) return S_OK;
        COREWEBVIEW2_DOWNLOAD_STATE st = COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS;
        if (FAILED(op->get_State(&st))) return S_OK;
        if (st == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED) {
            m_reported = true;
            std::string name = m_name;
            LPWSTR rp = nullptr;
            if (SUCCEEDED(op->get_ResultFilePath(&rp)) && rp) {
                std::string full = NarrowFromWide(rp);
                ::CoTaskMemFree(rp);
                size_t slash = full.find_last_of("\\/");
                if (slash != std::string::npos && slash + 1 < full.size()) name = full.substr(slash + 1);
            }
            QueueDownloadEvent(name, 3);
        } else if (st == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED) {
            m_reported = true;
            QueueDownloadEvent(m_name, 4);
        }
        return S_OK;
    }
};

// In-page popup shown over the web content when a download starts (the
// app's own toasts render under the WebView and would be invisible). The
// popup posts a message back when clicked; WebMsgHandler turns that into
// a request to open the Downloads panel.
std::string JsEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\'': out += "\\'"; break;
            case '"':  out += "\\\""; break;
            case '<':  out += "\\x3c"; break;
            case '\n': case '\r': out += " "; break;
            default:   out += c;
        }
    }
    return out;
}

void ShowDownloadPopup(ICoreWebView2* wv, const std::string& name) {
    if (!wv) return;
    std::string js =
        "(function(){try{"
        "var old=document.getElementById('pcs-dl-toast');if(old)old.remove();"
        "var d=document.createElement('div');d.id='pcs-dl-toast';"
        "d.style.cssText='position:fixed;right:18px;bottom:18px;z-index:2147483647;background:#101826;color:#fff;border:1px solid #00d4ff;border-radius:14px;padding:12px 16px;font-family:sans-serif;box-shadow:0 8px 30px rgba(0,0,0,.55);cursor:pointer;max-width:340px';"
        "d.innerHTML='<div style=\"font-weight:700;font-size:14px\">Download started</div>"
        "<div style=\"opacity:.75;font-size:12px;margin:2px 0\">" + JsEscape(name) + "</div>"
        "<div style=\"color:#00d4ff;font-size:12px;font-weight:700\">Click to view downloads</div>';"
        "d.onclick=function(){try{window.chrome.webview.postMessage('pcs:downloads');}catch(e){}d.remove();};"
        "(document.body||document.documentElement).appendChild(d);"
        "setTimeout(function(){if(d.parentNode)d.remove();},7000);"
        "}catch(e){}})();";
    std::wstring wjs(js.begin(), js.end());
    wv->ExecuteScript(wjs.c_str(), nullptr);
}

class WebMsgHandler : public ICoreWebView2WebMessageReceivedEventHandler {
    ULONG m_ref = 1;
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2WebMessageReceivedEventHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR json = nullptr;
        if (SUCCEEDED(args->get_WebMessageAsJson(&json)) && json) {
            if (std::wstring(json).find(L"pcs:downloads") != std::wstring::npos)
                Browser::RequestOpenDownloads();
            ::CoTaskMemFree(json);
        }
        return S_OK;
    }
};

class DownloadHandler : public ICoreWebView2DownloadStartingEventHandler {
    ULONG m_ref = 1;
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2DownloadStartingEventHandler) {
            *ppv = this; AddRef(); return S_OK;
        }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --m_ref; if (r == 0) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* sender, ICoreWebView2DownloadStartingEventArgs* args) override {
        if (!args) return S_OK;
        ICoreWebView2DownloadOperation* op = nullptr;
        if (FAILED(args->get_DownloadOperation(&op)) || !op) return S_OK;
        LPWSTR uriW = nullptr;
        op->get_Uri(&uriW);
        std::string url = NarrowFromWide(uriW);
        if (uriW) ::CoTaskMemFree(uriW);
        if (url.empty()) { op->Release(); return S_OK; }
        std::string name = url;
        size_t slash = name.find_last_of('/');
        if (slash != std::string::npos) name = name.substr(slash + 1);
        size_t q = name.find_first_of("?#");
        if (q != std::string::npos) name = name.substr(0, q);
        if (name.empty()) name = "file";
        if (Downloader::EnginePresent()) {
            // aria2 takes it - now if the engine is up, queued if it is
            // still starting; the file can no longer vanish silently.
            bool ready = Downloader::EngineReady();
            Downloader::QueueUrl(url);
            args->put_Cancel(TRUE);
            args->put_Handled(TRUE);
            QueueDownloadEvent(name, ready ? 0 : 1);
            ShowDownloadPopup(sender, name);
        } else {
            // No aria2c.exe beside PCStation.exe: WebView2 downloads the
            // file itself (to the Windows Downloads folder) and we track
            // it to report saved/failed.
            EventRegistrationToken tk{};
            auto* sh = new DlStateHandler(name);
            op->add_StateChanged(sh, &tk);
            sh->Release();
            QueueDownloadEvent(name, 2);
        }
        op->Release();
        return S_OK;
    }
};

void SetupWebView(Tab* tab) {
    if (!tab || !tab->webview) return;
    ICoreWebView2* wv = tab->webview;
    wv->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
    EventRegistrationToken token{};
    auto* rh = new ResourceHandler();
    wv->add_WebResourceRequested(rh, &token);
    rh->Release();
    auto* ch = new CosmeticHandler();
    wv->add_NavigationCompleted(ch, &token);
    wv->add_SourceChanged(ch, &token);
    ch->Release();
    auto* th = new TabStateHandler(tab);
    wv->add_DocumentTitleChanged(th, &token);
    wv->add_SourceChanged(th, &token);
    th->Release();
    auto* nw = new NewWindowHandler();
    wv->add_NewWindowRequested(nw, &token);
    nw->Release();
    ICoreWebView2_4* wv4 = nullptr;
    if (SUCCEEDED(wv->QueryInterface(IID_ICoreWebView2_4, (void**)&wv4)) && wv4) {
        auto* dh = new DownloadHandler();
        wv4->add_DownloadStarting(dh, &token);
        dh->Release();
        wv4->Release();
    }
    auto* mh = new WebMsgHandler();
    wv->add_WebMessageReceived(mh, &token);
    mh->Release();
}

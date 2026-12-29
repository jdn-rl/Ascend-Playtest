#include "KeyPage.h"

#include "Http.h"
#include "Matches.h"

#include <chrono>
#include <windows.h>
#include <objbase.h>
#include <uiautomation.h>
#include <wrl/client.h>

namespace ascend::hub {

using Microsoft::WRL::ComPtr;

bool isKeyPage(std::wstring_view title)
{
    // Browsers title a page of plain data with its address. The login page's own address only holds this one encoded.
    return title.find(L"epicgames.com/id/api/redirect") != std::wstring_view::npos && title.find(L"/id/login") == std::wstring_view::npos;
}

namespace {

std::string taken(BSTR text)
{
    if (!text) return {};
    auto out = narrow({text, SysStringLen(text)});
    SysFreeString(text);
    return out;
}

// The page's text. Browsers build it when it is first asked for, so the first look may find nothing.
std::string pageText(IUIAutomation& automation, HWND window)
{
    ComPtr<IUIAutomationElement> root, page;
    if (FAILED(automation.ElementFromHandle(window, &root)) || !root) return {};
    ComPtr<IUIAutomationCondition> documents, texts;
    VARIANT kind{};
    kind.vt = VT_I4;
    kind.lVal = UIA_DocumentControlTypeId;
    if (FAILED(automation.CreatePropertyCondition(UIA_ControlTypePropertyId, kind, &documents))) return {};
    if (FAILED(root->FindFirst(TreeScope_Descendants, documents.Get(), &page)) || !page) return {};
    ComPtr<IUIAutomationTextPattern> pattern;
    if (SUCCEEDED(page->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern))) && pattern) {
        ComPtr<IUIAutomationTextRange> range;
        BSTR text = nullptr;
        if (SUCCEEDED(pattern->get_DocumentRange(&range)) && range && SUCCEEDED(range->GetText(4000, &text)))
            if (auto out = taken(text); !findCode(out).empty()) return out;
    }
    kind.lVal = UIA_TextControlTypeId;
    ComPtr<IUIAutomationElementArray> pieces;
    if (FAILED(automation.CreatePropertyCondition(UIA_ControlTypePropertyId, kind, &texts))
        || FAILED(page->FindAll(TreeScope_Descendants, texts.Get(), &pieces)) || !pieces) return {};
    int count = 0;
    pieces->get_Length(&count);
    std::string out;
    for (int i = 0; i < std::min(count, 200); ++i) {
        ComPtr<IUIAutomationElement> piece;
        BSTR name = nullptr;
        if (SUCCEEDED(pieces->GetElement(i, &piece)) && piece && SUCCEEDED(piece->get_CurrentName(&name))) out += taken(name);
    }
    return out;
}

ComPtr<IUIAutomation> reader()
{
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomation2> limits;
    if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation)))
        && SUCCEEDED(automation.As(&limits))) { // A browser that hangs must not keep Ascend waiting.
        limits->put_ConnectionTimeout(2000);
        limits->put_TransactionTimeout(2000);
    }
    return automation;
}

std::string keyIn(IUIAutomation& automation, HWND window)
{
    wchar_t title[512]{};
    if (!window || !GetWindowTextW(window, title, static_cast<int>(std::size(title))) || !isKeyPage(title)) return {};
    return findCode(pageText(automation, window));
}

} // namespace

std::string keyOn(void* window)
{
    const auto automation = reader();
    return automation ? keyIn(*automation.Get(), static_cast<HWND>(window)) : std::string{};
}

void KeyPage::start()
{
    if (reading_) return;
    stop();
    reading_ = true;
    thread_ = std::thread([this] { read(); });
}

void KeyPage::stop()
{
    reading_ = false;
    if (thread_.joinable()) thread_.join();
}

void KeyPage::read()
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    {
        if (const auto automation = reader()) {
            // Logging in with a code from an email can take a while.
            const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(15);
            while (reading_ && std::chrono::steady_clock::now() < until) {
                if (const auto code = keyIn(*automation.Get(), GetForegroundWindow()); !code.empty() && reading_) {
                    found_(code);
                    break;
                }
                for (int i = 0; i < 4 && reading_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    }
    CoUninitialize();
    reading_ = false;
}

} // namespace ascend::hub

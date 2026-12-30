#include "PanelState.h"
#include <cwchar>
#include <thread>

namespace panel_ui {

DialogState dialogs{};

namespace {
constexpr wchar_t kPinClass[] = L"NetMote.PinGate";
constexpr int kPinEdit = 8801, kPinConfirm = 8802, kPinSubmit = 8803, kPinCancel = 8804;
struct PinGateState {
    HWND window = nullptr, pin = nullptr, confirm = nullptr, owner = nullptr;
    HBRUSH editBrush = nullptr;
    HFONT font = nullptr, titleFont = nullptr;
    RECT submitRect{}, cancelRect{};
    std::wstring error;
    bool setup = false, accepted = false, done = false;
    int attempts = 0;
};

std::string pinUtf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), int(value.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(size_t(n), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), int(value.size()), out.data(), n, nullptr, nullptr)) return {};
    return out;
}

void closePinGate(PinGateState& state, bool accepted) {
    state.accepted = accepted;
    state.done = true;
    if (state.window && IsWindow(state.window)) DestroyWindow(state.window);
}

void drawPinText(HDC dc, const wchar_t* text, RECT r, HFONT font, COLORREF color, UINT flags = DT_LEFT | DT_VCENTER) {
    const auto oldFont = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text, -1, &r, flags | DT_NOPREFIX);
    SelectObject(dc, oldFont);
}

void submitPin(PinGateState& state) {
    auto pin = pinUtf8(getText(state.pin));
    auto confirmation = state.setup ? pinUtf8(getText(state.confirm)) : std::string{};
    if (pin.size() < 6 || pin.size() > 64) {
        state.error = L"PIN must contain 6 to 64 digits.";
        SetFocus(state.pin);
        InvalidateRect(state.window, nullptr, FALSE);
        return;
    }
    if (state.setup) {
        if (pin != confirmation) {
            state.error = L"The PIN entries do not match.";
            SetFocus(state.confirm);
            InvalidateRect(state.window, nullptr, FALSE);
            return;
        }
        auto verifier = tv::settings::createPanelPinVerifier(pin);
        std::string err;
        if (verifier.empty() || !tv::settings::update([&](tv::MutJsonVal root) { root.set("panelPinVerifier", verifier); }, &err)) {
            state.error = L"Could not save the PIN securely.";
            InvalidateRect(state.window, nullptr, FALSE);
            return;
        }
        closePinGate(state, true);
        return;
    }
    auto settings = tv::settings::read();
    if (tv::settings::verifyPanelPin(pin, settings.root().str("panelPinVerifier"))) {
        closePinGate(state, true);
        return;
    }
    ++state.attempts;
    if (state.attempts >= 5) {
        closePinGate(state, false);
        return;
    }
    state.error = L"Incorrect PIN. Try again.";
    SetWindowTextW(state.pin, L"");
    SetFocus(state.pin);
    InvalidateRect(state.window, nullptr, FALSE);
}

LRESULT CALLBACK pinGateProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    auto* state = reinterpret_cast<PinGateState*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(b);
        state = static_cast<PinGateState*>(cs->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }
    if (!state) return DefWindowProcW(w, msg, a, b);
    switch (msg) {
    case WM_CREATE: {
        state->editBrush = CreateSolidBrush(theme.card);
        state->font = CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        state->titleFont = CreateFontW(-px(17), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        const int left = px(26), inputW = px(348), inputH = px(34);
        state->pin = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_NUMBER | ES_AUTOHSCROLL,
            left + px(1), px(126), inputW - px(2), inputH, w, (HMENU)(INT_PTR)kPinEdit, nullptr, nullptr);
        if (state->setup) {
            state->confirm = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_NUMBER | ES_AUTOHSCROLL,
                left + px(1), px(194), inputW - px(2), inputH, w, (HMENU)(INT_PTR)kPinConfirm, nullptr, nullptr);
        }
        SendMessageW(state->pin, WM_SETFONT, (WPARAM)state->font, TRUE);
        if (state->confirm) SendMessageW(state->confirm, WM_SETFONT, (WPARAM)state->font, TRUE);
        SetFocus(state->pin);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)a;
        SetTextColor(dc, theme.ink);
        SetBkColor(dc, theme.card);
        return (LRESULT)state->editBrush;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(w, &ps);
        RECT client{};
        GetClientRect(w, &client);
        HBRUSH bg = CreateSolidBrush(theme.bg);
        FillRect(dc, &client, bg);
        DeleteObject(bg);
        HPEN border = CreatePen(PS_SOLID, std::max(1, px(1)), theme.line);
        auto oldPen = SelectObject(dc, border);
        auto oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, px(1), px(1), client.right - px(1), client.bottom - px(1), px(16), px(16));
        RoundRect(dc, px(25), px(83), px(535), px(197), px(7), px(7));
        RoundRect(dc, px(25), px(303), px(271), px(339), px(7), px(7));
        RoundRect(dc, px(289), px(303), px(535), px(339), px(7), px(7));
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(border);
        const int left = px(26), right = client.right - px(26);
        RECT title{left, px(20), right, px(48)};
        drawPinText(dc, state->setup ? L"Set up NetMote PIN" : L"Unlock NetMote", title, state->titleFont, theme.ink);
        RECT subtitle{left, px(52), right, px(83)};
        drawPinText(dc, state->setup ? L"Create a PIN to protect this control window." : L"Enter your PIN to open the control window.",
                    subtitle, state->font, theme.muted, DT_LEFT | DT_TOP | DT_WORDBREAK);
        RECT label{left, px(101), right, px(122)};
        drawPinText(dc, state->setup ? L"New PIN" : L"PIN", label, state->font, theme.muted);
        HPEN inputPen = CreatePen(PS_SOLID, std::max(1, px(1)), theme.line);
        oldPen = SelectObject(dc, inputPen);
        oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, left, px(124), right, px(162), px(7), px(7));
        if (state->setup) {
            RECT confirmLabel{left, px(168), right, px(190)};
            drawPinText(dc, L"Confirm PIN", confirmLabel, state->font, theme.muted);
            RoundRect(dc, left, px(192), right, px(230), px(7), px(7));
        }
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(inputPen);
        if (!state->error.empty()) {
            RECT error{left, state->setup ? px(234) : px(168), right, state->setup ? px(258) : px(192)};
            drawPinText(dc, state->error.c_str(), error, state->font, theme.warnOrange);
        }
        const int btnY = client.bottom - px(48), btnH = px(32), btnW = px(96), gap = px(10);
        state->submitRect = {right - btnW, btnY, right, btnY + btnH};
        state->cancelRect = {right - btnW * 2 - gap, btnY, right - btnW - gap, btnY + btnH};
        HBRUSH cancelBrush = CreateSolidBrush(theme.card);
        HPEN btnPen = CreatePen(PS_SOLID, std::max(1, px(1)), theme.line);
        oldPen = SelectObject(dc, btnPen);
        oldBrush = SelectObject(dc, cancelBrush);
        RoundRect(dc, state->cancelRect.left, state->cancelRect.top, state->cancelRect.right, state->cancelRect.bottom, px(8), px(8));
        SelectObject(dc, oldBrush);
        DeleteObject(cancelBrush);
        HBRUSH submitBrush = CreateSolidBrush(theme.accent);
        oldBrush = SelectObject(dc, submitBrush);
        RoundRect(dc, state->submitRect.left, state->submitRect.top, state->submitRect.right, state->submitRect.bottom, px(8), px(8));
        SelectObject(dc, oldBrush);
        DeleteObject(submitBrush);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        DeleteObject(btnPen);
        drawPinText(dc, L"Cancel", state->cancelRect, state->font, theme.ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        drawPinText(dc, state->setup ? L"Save PIN" : L"Unlock", state->submitRect, state->font, theme.accentText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, oldPen);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(a) == kPinSubmit) { submitPin(*state); return 0; }
        if (LOWORD(a) == kPinCancel) { closePinGate(*state, false); return 0; }
        break;
    case WM_LBUTTONUP: {
        POINT point{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
        if (PtInRect(&state->submitRect, point)) submitPin(*state);
        else if (PtInRect(&state->cancelRect, point)) closePinGate(*state, false);
        return 0;
    }
    case WM_NCHITTEST: {
        LRESULT hit = DefWindowProcW(w, msg, a, b);
        if (hit != HTCLIENT) return hit;
        POINT point{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
        ScreenToClient(w, &point);
        RECT client{};
        GetClientRect(w, &client);
        RECT title{0, 0, client.right - px(44), px(48)};
        return PtInRect(&title, point) ? HTCAPTION : HTCLIENT;
    }
    case WM_KEYDOWN:
        if (a == VK_RETURN) { submitPin(*state); return 0; }
        if (a == VK_ESCAPE) { closePinGate(*state, false); return 0; }
        break;
    case WM_CLOSE:
        closePinGate(*state, false);
        return 0;
    case WM_DESTROY:
        state->window = nullptr;
        if (state->editBrush) { DeleteObject(state->editBrush); state->editBrush = nullptr; }
        if (state->font) { DeleteObject(state->font); state->font = nullptr; }
        if (state->titleFont) { DeleteObject(state->titleFont); state->titleFont = nullptr; }
        return 0;
    }
    return DefWindowProcW(w, msg, a, b);
}
}

bool showPanelPinGate(HWND owner) {
    auto settings = tv::settings::read();
    PinGateState state{};
    state.owner = owner;
    state.setup = settings.root().str("panelPinVerifier").empty();
    WNDCLASSW wc{};
    wc.lpfnWndProc = pinGateProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kPinClass;
    RegisterClassW(&wc);
    RECT r{};
    GetWindowRect(owner, &r);
    const int w = px(400), h = px(state.setup ? 304 : 232);
    state.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kPinClass, L"NetMote PIN",
        WS_POPUP | WS_CLIPCHILDREN, (r.left + r.right - w) / 2, (r.top + r.bottom - h) / 2, w, h,
        owner, nullptr, GetModuleHandleW(nullptr), &state);
    if (!state.window) return false;
    EnableWindow(owner, FALSE);
    ShowWindow(state.window, SW_SHOW);
    UpdateWindow(state.window);
    MSG msg{};
    while (!state.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(state.window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    return state.accepted;
}
// --- Direct Port Popover ---

void applyPortFromPopover() {
    if (!dialogs.portWindow || dialogs.portApplying)
        return;
    auto txt = getText(dialogs.portEdit);
    if (dialogs.tokenMode) {
        auto token = pinUtf8(txt);
        const bool valid = token.size() >= 6 && token.size() <= 32 &&
            std::all_of(token.begin(), token.end(), [](unsigned char c) {
                return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                       (c >= '0' && c <= '9') || c == '-' || c == '_';
            });
        if (!valid) {
            dialogs.portHintText = L"Use 6–32 letters, digits, - or _.";
            dialogs.portHintError = true;
            InvalidateRect(dialogs.portWindow, nullptr, FALSE);
            return;
        }
        if (txt == model.directToken) {
            DestroyWindow(dialogs.portWindow);
            return;
        }
        dialogs.portApplying = true;
        auto doc = tv::MutJsonDoc::object();
        doc.root().set("token", token);
        DestroyWindow(dialogs.portWindow);
        sendDirectAction(doc.dump());
        return;
    }
    wchar_t *end = nullptr;
    auto portVal = std::wcstoul(txt.c_str(), &end, 10);
    if (txt.empty() || *end != L'\0' || portVal < 1024 || portVal > 65535 || portVal == 7443 || portVal == 17581) {
        dialogs.portHintText = T(tv::i18n::Key::DirectInvalidPort);
        dialogs.portHintError = true;
        InvalidateRect(dialogs.portWindow, nullptr, FALSE);
        return;
    }
    if (portVal == model.directPort) {
        DestroyWindow(dialogs.portWindow);
        return;
    }
    dialogs.portApplying = true;
    model.directPort = portVal;
    render();
    DestroyWindow(dialogs.portWindow);
    auto doc = tv::MutJsonDoc::object();
    doc.root().set("port", int(portVal));
    sendDirectAction(doc.dump());
}

namespace {

void drawPrimaryPopoverButton(const DRAWITEMSTRUCT &d) {
    ensureD2D();
    if (!theme.d2dRT) return;
    RECT r = d.rcItem;
    int bw = std::max(1L, r.right - r.left), bh = std::max(1L, r.bottom - r.top);
    HDC mem = CreateCompatibleDC(d.hDC);
    HBITMAP bmp = CreateCompatibleBitmap(d.hDC, bw, bh);
    auto oldBmp = SelectObject(mem, bmp);
    RECT lr{0, 0, bw, bh};

    theme.d2dRT->BindDC(mem, &lr);
    theme.d2dRT->BeginDraw();
    theme.d2dRT->SetTransform(D2D1::Matrix3x2F::Identity());
    theme.d2dRT->Clear(d2dColor(theme.card));

    bool hot = (d.hwndItem == hotButton);
    bool pressed = (d.itemState & ODS_SELECTED) != 0;
    COLORREF topC = pressed ? RGB(32, 96, 212) : hot ? RGB(48, 120, 242) : RGB(45, 117, 240);
    COLORREF botC = pressed ? RGB(40, 106, 224) : hot ? RGB(66, 138, 252) : RGB(58, 130, 246);
    fillGradientButton(0.0f, 0.0f, float(bw), float(bh), pxf(8.0f), topC, botC, pressed ? 0.08f : 0.16f);
    drawText(getText(d.hwndItem), theme.fmtSemiBold.Get(), 0.0f, 0.0f, float(bw), float(bh), theme.accentText,
             DWRITE_TEXT_ALIGNMENT_CENTER);
    theme.d2dRT->EndDraw();

    BitBlt(d.hDC, r.left, r.top, bw, bh, mem, 0, 0, SRCCOPY);
    if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) {
        RECT focus = r;
        InflateRect(&focus, -px(4), -px(4));
        DrawFocusRect(d.hDC, &focus);
    }
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void applyPopoverDwmStyle(HWND w) {
    BOOL dark = theme.darkMode ? TRUE : FALSE;
    DwmSetWindowAttribute(w, 20, &dark, sizeof dark);
    DWORD corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(w, 33, &corner, sizeof corner);
    COLORREF border = theme.line;
    DwmSetWindowAttribute(w, 34, &border, sizeof border);
}

void paintPortPopover(HWND w) {
    ensureD2D();
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(w, &ps);
    RECT cr{};
    GetClientRect(w, &cr);
    int cw = std::max(1L, cr.right), ch = std::max(1L, cr.bottom);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cw, ch);
    auto oldBmp = SelectObject(mem, bmp);

    if (theme.d2dRT) {
        RECT lr{0, 0, cw, ch};
        theme.d2dRT->BindDC(mem, &lr);
        theme.d2dRT->BeginDraw();
        theme.d2dRT->SetTransform(D2D1::Matrix3x2F::Identity());
        theme.d2dRT->Clear(d2dColor(theme.card));

        float pad = pxf(14.0f);
        drawText(dialogs.tokenMode ? L"Set permanent passcode" : T(tv::i18n::Key::DirectPortPopoverTitle), theme.fmtSemiBold.Get(), pad, pxf(12.0f),
                 float(cw) - pad * 2.0f, pxf(18.0f), theme.ink);

        // Rounded frame behind portEdit
        fillRoundRect(pad, pxf(36.0f), pxf(122.0f), pxf(28.0f), pxf(7.0f), theme.bg, theme.line, 1.0f, 1.0f);

        std::wstring hint = dialogs.portHintText.empty()
            ? (dialogs.tokenMode ? L"Saved until you change it." : T(tv::i18n::Key::DirectPortHint))
            : dialogs.portHintText;
        if (theme.dwFactory && theme.fmtSmall) {
            ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(theme.dwFactory->CreateTextLayout(hint.c_str(), UINT32(hint.size()), theme.fmtSmall.Get(),
                                                            float(cw) - pad * 2.0f, pxf(34.0f), &layout))) {
                layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
                auto br = makeBrush(dialogs.portHintError ? RGB(224, 68, 62) : theme.muted);
                theme.d2dRT->DrawTextLayout(D2D1::Point2F(pad, pxf(72.0f)), layout.Get(), br.Get(),
                                            D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
        theme.d2dRT->EndDraw();
    }

    BitBlt(dc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(w, &ps);
}

void layoutPortControls(HWND w, int s) {
    auto dpx = [s](int n) { return MulDiv(n, s * theme.textScale, 9600); };
    HFONT nextMono = CreateFontW(-dpx(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH,
                                 L"Consolas");
    if (nextMono) {
        if (dialogs.portEdit) SendMessageW(dialogs.portEdit, WM_SETFONT, (WPARAM)nextMono, TRUE);
        if (dialogs.portMonoFont) DeleteObject(dialogs.portMonoFont);
        dialogs.portMonoFont = nextMono;
    }
    auto mv = [&](HWND h, int x, int y, int cw, int ch) {
        if (h) MoveWindow(h, dpx(x), dpx(y), dpx(cw), dpx(ch), TRUE);
    };
    mv(dialogs.portEdit, 21, 41, dialogs.tokenMode ? 118 : 108, 18);
    mv(dialogs.portApplyBtn, 144, 36, 90, 28);
    InvalidateRect(w, nullptr, TRUE);
}
} // namespace

LRESULT CALLBACK portProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    switch (msg) {
    case WM_CREATE: {
        applyPopoverDwmStyle(w);
        auto curPort = dialogs.tokenMode ? model.directToken : std::to_wstring(model.directPort);
        dialogs.portEdit = CreateWindowExW(0, L"EDIT", curPort.c_str(),
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL |
                                               (dialogs.tokenMode ? 0 : ES_NUMBER),
                                           0, 0, 1, 1, w, (HMENU)(INT_PTR)PortEdit, GetModuleHandleW(nullptr), nullptr);
        dialogs.portApplyBtn = CreateWindowExW(0, L"BUTTON", T(tv::i18n::Key::DirectApplyBtn).c_str(),
                                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 1, 1, w,
                                               (HMENU)(INT_PTR)PortApply, GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(dialogs.portApplyBtn, hoverProc, 1, 0);
        layoutPortControls(w, GetDpiForWindow(w));
        SendMessageW(dialogs.portEdit, EM_SETSEL, 0, -1);
        SetFocus(dialogs.portEdit);
        return 0;
    }
    case WM_DPICHANGED: {
        auto r = reinterpret_cast<const RECT *>(b);
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
        layoutPortControls(w, HIWORD(a));
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        SetBkColor((HDC)a, theme.bg);
        SetTextColor((HDC)a, theme.ink);
        return (LRESULT)theme.surfaceBrush;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paintPortPopover(w);
        return 0;
    case WM_DRAWITEM:
        drawPrimaryPopoverButton(*(DRAWITEMSTRUCT *)b);
        return TRUE;
    case WM_ACTIVATE:
        if (LOWORD(a) == WA_INACTIVE) {
            DestroyWindow(w);
            return 0;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(a) == PortApply && HIWORD(a) == BN_CLICKED) {
            applyPortFromPopover();
            return 0;
        }
        break;
    case WM_DESTROY:
        if (dialogs.portMonoFont) { DeleteObject(dialogs.portMonoFont); dialogs.portMonoFont = nullptr; }
        dialogs.portEdit = nullptr;
        dialogs.portApplyBtn = nullptr;
        dialogs.portWindow = nullptr;
        dialogs.tokenMode = false;
        return 0;
    }
    return DefWindowProcW(w, msg, a, b);
}

void openPortPopover() {
    if (dialogs.portWindow) {
        DestroyWindow(dialogs.portWindow);
        return;
    }
    dialogs.portApplying = false;
    dialogs.tokenMode = false;
    dialogs.portHintText.clear();
    dialogs.portHintError = false;
    RECT pr = controlScreenRect(DirPortPill);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(mainWindow, MONITOR_DEFAULTTONEAREST), &mi);
    int w = px(248), h = px(110);
    int x = std::clamp<int>(pr.left, mi.rcWork.left + 6, mi.rcWork.right - w - 6);
    int y = pr.bottom + px(6);
    if (y + h > mi.rcWork.bottom - 6)
        y = std::max<int>(mi.rcWork.top + 6, pr.top - h - px(6));
    dialogs.portWindow = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, portClass, L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
                                         x, y, w, h, mainWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
}

void openDirectTokenPopover() {
    if (dialogs.portWindow) {
        DestroyWindow(dialogs.portWindow);
        return;
    }
    if (!model.directEnabled || !model.reachable) return;
    dialogs.portApplying = false;
    dialogs.tokenMode = true;
    dialogs.portHintText.clear();
    dialogs.portHintError = false;
    RECT pr = controlScreenRect(DirResetBtn);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(mainWindow, MONITOR_DEFAULTTONEAREST), &mi);
    int w = px(270), h = px(110);
    int x = std::clamp<int>(pr.left, mi.rcWork.left + 6, mi.rcWork.right - w - 6);
    int y = pr.bottom + px(6);
    if (y + h > mi.rcWork.bottom - 6)
        y = std::max<int>(mi.rcWork.top + 6, pr.top - h - px(6));
    dialogs.portWindow = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, portClass, L"",
        WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, x, y, w, h, mainWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
}

namespace {
constexpr wchar_t kLanSettingsClass[] = L"NetMote.LanSettings";
constexpr int kLanSubnets = 8903, kLanSave = 8905, kLanCancel = 8906, kLanNewPin = 8907, kLanConfirmPin = 8908;
struct LanDialogState {
    HWND window = nullptr, subnets = nullptr, newPin = nullptr, confirmPin = nullptr;
    HFONT font = nullptr, titleFont = nullptr;
    HBRUSH editBrush = nullptr;
    bool done = false, saved = false;
};
std::wstring textOf(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring out(size_t(std::max(0, n)) + 1, L'\0');
    int got = GetWindowTextW(h, out.data(), n + 1);
    out.resize(size_t(std::max(0, got)));
    return out;
}
std::string narrowUtf8(std::wstring_view value) {
    if (value.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), int(value.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(size_t(n), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), int(value.size()), out.data(), n, nullptr, nullptr)) return {};
    return out;
}
std::wstring widenUtf8(std::string_view value) {
    if (value.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), int(value.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(size_t(n), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), int(value.size()), out.data(), n)) return {};
    return out;
}
void closeLanDialog(LanDialogState& state, bool saved) {
    state.saved = saved;
    state.done = true;
    if (state.window && IsWindow(state.window)) DestroyWindow(state.window);
}
LRESULT CALLBACK lanSettingsProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    auto* state = reinterpret_cast<LanDialogState*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(b);
        state = static_cast<LanDialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }
    if (!state) return DefWindowProcW(w, msg, a, b);
    switch (msg) {
    case WM_CREATE: {
        state->font = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        state->titleFont = CreateFontW(-px(17), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        state->editBrush = CreateSolidBrush(theme.card);
        auto label = [&](const wchar_t* text, int y) {
            HWND h = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                     px(26), px(y), px(508), px(20), w, nullptr, nullptr, nullptr);
            SendMessageW(h, WM_SETFONT, (WPARAM)state->font, TRUE);
        };
        label(L"Additional LAN subnets (IPv4 CIDR, one per line)", 60);
        state->subnets = CreateWindowExW(0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_WANTRETURN,
            px(26), px(84), px(508), px(112), w, (HMENU)(INT_PTR)kLanSubnets, nullptr, nullptr);
        HWND help = CreateWindowExW(0, L"STATIC",
            L"Leave blank to scan connected Ethernet/Wi-Fi automatically. Up to 1024 addresses are scanned.",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_EDITCONTROL,
            px(26), px(204), px(508), px(40), w, nullptr, nullptr, nullptr);
        SendMessageW(help, WM_SETFONT, (WPARAM)state->font, TRUE);
        label(L"Change application PIN (leave blank to keep current PIN)", 256);
        HWND newLabel = CreateWindowExW(0, L"STATIC", L"New PIN", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            px(26), px(284), px(244), px(18), w, nullptr, nullptr, nullptr);
        HWND confirmLabel = CreateWindowExW(0, L"STATIC", L"Confirm PIN", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            px(290), px(284), px(244), px(18), w, nullptr, nullptr, nullptr);
        SendMessageW(newLabel, WM_SETFONT, (WPARAM)state->font, TRUE);
        SendMessageW(confirmLabel, WM_SETFONT, (WPARAM)state->font, TRUE);
        state->newPin = CreateWindowExW(0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_NUMBER | ES_AUTOHSCROLL,
            px(26), px(304), px(244), px(34), w, (HMENU)(INT_PTR)kLanNewPin, nullptr, nullptr);
        state->confirmPin = CreateWindowExW(0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_PASSWORD | ES_NUMBER | ES_AUTOHSCROLL,
            px(290), px(304), px(244), px(34), w, (HMENU)(INT_PTR)kLanConfirmPin, nullptr, nullptr);
        SendMessageW(state->subnets, WM_SETFONT, (WPARAM)state->font, TRUE);
        SendMessageW(state->newPin, WM_SETFONT, (WPARAM)state->font, TRUE);
        SendMessageW(state->confirmPin, WM_SETFONT, (WPARAM)state->font, TRUE);
        CreateWindowExW(0, L"BUTTON", L"Save", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            px(342), px(372), px(88), px(34), w, (HMENU)(INT_PTR)kLanSave, nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            px(440), px(372), px(94), px(34), w, (HMENU)(INT_PTR)kLanCancel, nullptr, nullptr);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)a;
        SetTextColor(dc, theme.ink);
        SetBkMode(dc, TRANSPARENT);
        return (LRESULT)GetStockObject(NULL_BRUSH);
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)a;
        SetTextColor(dc, theme.ink);
        SetBkColor(dc, theme.card);
        return (LRESULT)state->editBrush;
    }
    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(b);
        const bool primary = item->CtlID == kLanSave;
        const COLORREF fill = primary ? theme.accent : theme.card;
        HBRUSH brush = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, std::max(1, px(1)), primary ? theme.accent : theme.line);
        auto oldBrush = SelectObject(item->hDC, brush);
        auto oldPen = SelectObject(item->hDC, pen);
        RoundRect(item->hDC, item->rcItem.left, item->rcItem.top, item->rcItem.right, item->rcItem.bottom, px(8), px(8));
        SelectObject(item->hDC, oldBrush);
        SelectObject(item->hDC, oldPen);
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, primary ? theme.accentText : theme.ink);
        HFONT oldFont = (HFONT)SelectObject(item->hDC, state->font);
        wchar_t caption[32]{};
        GetWindowTextW(item->hwndItem, caption, ARRAYSIZE(caption));
        RECT textRect = item->rcItem;
        DrawTextW(item->hDC, caption, -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(item->hDC, oldFont);
        DeleteObject(pen);
        DeleteObject(brush);
        return TRUE;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(w, &ps);
        RECT client{};
        GetClientRect(w, &client);
        HBRUSH bg = CreateSolidBrush(theme.bg);
        FillRect(dc, &client, bg);
        DeleteObject(bg);
        HPEN border = CreatePen(PS_SOLID, std::max(1, px(1)), theme.line);
        auto oldPen = SelectObject(dc, border);
        auto oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, px(1), px(1), client.right - px(1), client.bottom - px(1), px(16), px(16));
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(border);
        RECT title{px(26), px(13), client.right - px(50), px(42)};
        drawPinText(dc, L"NetMote LAN settings", title, state->titleFont, theme.ink);
        RECT close{client.right - px(38), px(10), client.right - px(12), px(38)};
        drawPinText(dc, L"×", close, state->font, theme.muted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(a) == kLanCancel) { closeLanDialog(*state, false); return 0; }
        if (LOWORD(a) == kLanSave) {
            const auto newPin = pinUtf8(textOf(state->newPin));
            const auto confirmPin = pinUtf8(textOf(state->confirmPin));
            if ((!newPin.empty() || !confirmPin.empty()) &&
                (newPin.size() < 6 || newPin.size() > 64 || newPin != confirmPin)) {
                MessageBoxW(w, L"Enter matching PINs with at least 6 digits.", L"NetMote", MB_OK | MB_ICONWARNING);
                return 0;
            }
            auto doc = tv::MutJsonDoc::object();
            auto subnets = doc.root().addArr("subnets");
            std::wstring lines = textOf(state->subnets);
            size_t at = 0;
            while (at <= lines.size()) {
                size_t end = lines.find_first_of(L"\r\n", at);
                if (end == std::wstring::npos) end = lines.size();
                auto line = lines.substr(at, end - at);
                auto first = line.find_first_not_of(L" \t");
                auto last = line.find_last_not_of(L" \t");
                if (first != std::wstring::npos) subnets.push(narrowUtf8(line.substr(first, last - first + 1)));
                if (end == lines.size()) break;
                at = lines.find_first_not_of(L"\r\n", end);
                if (at == std::wstring::npos) break;
            }
            if (!panel::postLanSettings(doc.dump())) {
                MessageBoxW(w, L"Could not save settings. Check the IPv4 subnet entries.", L"NetMote", MB_OK | MB_ICONWARNING);
                return 0;
            }
            if (!newPin.empty()) {
                auto verifier = tv::settings::createPanelPinVerifier(newPin);
                std::string err;
                if (verifier.empty() || !tv::settings::update([&](tv::MutJsonVal root) { root.set("panelPinVerifier", verifier); }, &err)) {
                    MessageBoxW(w, L"LAN settings were saved, but the PIN could not be changed.", L"NetMote", MB_OK | MB_ICONWARNING);
                    return 0;
                }
            }
            closeLanDialog(*state, true);
            return 0;
        }
        break;
    case WM_CLOSE:
        closeLanDialog(*state, false);
        return 0;
    case WM_LBUTTONUP: {
        POINT point{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
        RECT close{0, 0, 0, 0};
        GetClientRect(w, &close);
        close.left = close.right - px(44);
        close.top = px(6);
        close.bottom = px(42);
        if (PtInRect(&close, point)) closeLanDialog(*state, false);
        return 0;
    }
    case WM_DESTROY:
        state->window = nullptr;
        if (state->editBrush) { DeleteObject(state->editBrush); state->editBrush = nullptr; }
        if (state->font) { DeleteObject(state->font); state->font = nullptr; }
        if (state->titleFont) { DeleteObject(state->titleFont); state->titleFont = nullptr; }
        return 0;
    }
    return DefWindowProcW(w, msg, a, b);
}
}

void openLanSettingsDialog() {
    if (auto existing = FindWindowW(kLanSettingsClass, nullptr)) {
        SetForegroundWindow(existing);
        return;
    }
    auto config = panel::fetchLanSettings();
    if (!config) {
        MessageBoxW(mainWindow, L"Could not read local LAN settings.", L"NetMote", MB_OK | MB_ICONWARNING);
        return;
    }
    LanDialogState state{};
    WNDCLASSW wc{};
    wc.lpfnWndProc = lanSettingsProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kLanSettingsClass;
    RegisterClassW(&wc);
    RECT r{};
    GetWindowRect(mainWindow, &r);
    const int dialogWidth = px(560), dialogHeight = px(430);
    state.window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, kLanSettingsClass,
        L"NetMote LAN settings", WS_POPUP | WS_CLIPCHILDREN,
        (r.left + r.right - dialogWidth) / 2, (r.top + r.bottom - dialogHeight) / 2,
        dialogWidth, dialogHeight, mainWindow, nullptr, GetModuleHandleW(nullptr), &state);
    if (!state.window) return;
    std::wstring routeText;
    config->root()["subnets"].forEachArray([&](tv::JsonVal item) {
        if (!item.isString()) return;
        if (!routeText.empty()) routeText += L"\r\n";
        routeText += widenUtf8(item.str());
    });
    SetWindowTextW(state.subnets, routeText.c_str());
    EnableWindow(mainWindow, FALSE);
    ShowWindow(state.window, SW_SHOW);
    MSG msg{};
    while (!state.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(state.window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(mainWindow, TRUE);
    SetForegroundWindow(mainWindow);
    if (state.saved) beginDiscovery(true);
}
namespace {
void paintVddDialog(HWND w) {
    ensureD2D();
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(w, &ps);
    RECT cr{};
    GetClientRect(w, &cr);
    int cw = std::max(1L, cr.right), ch = std::max(1L, cr.bottom);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cw, ch);
    auto oldBmp = SelectObject(mem, bmp);

    if (theme.d2dRT) {
        RECT lr{0, 0, cw, ch};
        theme.d2dRT->BindDC(mem, &lr);
        theme.d2dRT->BeginDraw();
        theme.d2dRT->SetTransform(D2D1::Matrix3x2F::Identity());
        theme.d2dRT->Clear(d2dColor(theme.card));

        auto edgeBr = makeBrush(theme.line, theme.highContrast ? 1.0f : theme.darkMode ? 0.85f : 1.0f);
        theme.d2dRT->DrawRectangle(D2D1::RectF(0.5f, 0.5f, float(cw) - 0.5f, float(ch) - 0.5f), edgeBr.Get(), 1.0f);

        float iconSz = pxf(38.0f);
        drawBrandIcon(pxf(20.0f), pxf(20.0f), iconSz, iconSz);

        float textX = pxf(72.0f);
        float textW = float(cw) - textX - pxf(20.0f);
        drawText(T(tv::i18n::Key::VddDialogTitle), theme.fmtHost.Get(), textX, pxf(18.0f), textW, pxf(22.0f), theme.ink);

        ComPtr<IDWriteTextLayout> bodyLayout;
        auto bodyStr = T(tv::i18n::Key::VddDialogBody);
        if (theme.fmtRegular &&
            SUCCEEDED(theme.dwFactory->CreateTextLayout(bodyStr.c_str(), UINT32(bodyStr.size()),
                                                        theme.fmtRegular.Get(), textW, pxf(48.0f), &bodyLayout))) {
            bodyLayout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            bodyLayout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, pxf(18.5f), pxf(14.5f));
            auto br = makeBrush(theme.muted);
            theme.d2dRT->DrawTextLayout(D2D1::Point2F(textX, pxf(44.0f)), bodyLayout.Get(), br.Get(),
                                        D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        auto statusStr = dialogs.vddStatusLbl ? getText(dialogs.vddStatusLbl) : L"";
        if (!statusStr.empty()) {
            float statusW = dialogs.vddBusy ? (float(cw) - pxf(40.0f)) : (float(cw) - pxf(230.0f));
            drawText(statusStr, theme.fmtSmall.Get(), pxf(20.0f), pxf(102.0f), statusW, pxf(24.0f), theme.accent);
        }

        theme.d2dRT->EndDraw();
    }

    BitBlt(dc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(w, &ps);
}

void drawVddButton(const DRAWITEMSTRUCT &d) {
    ensureD2D();
    if (!theme.d2dRT) return;
    RECT r = d.rcItem;
    int bw = std::max(1L, r.right - r.left), bh = std::max(1L, r.bottom - r.top);
    HDC mem = CreateCompatibleDC(d.hDC);
    HBITMAP bmp = CreateCompatibleBitmap(d.hDC, bw, bh);
    auto oldBmp = SelectObject(mem, bmp);
    RECT lr{0, 0, bw, bh};

    theme.d2dRT->BindDC(mem, &lr);
    theme.d2dRT->BeginDraw();
    theme.d2dRT->SetTransform(D2D1::Matrix3x2F::Identity());
    theme.d2dRT->Clear(d2dColor(theme.card));

    bool primary = (d.CtlID == VddInstall);
    bool hot = (d.hwndItem == hotButton);
    bool pressed = (d.itemState & ODS_SELECTED) != 0;
    bool enabled = !(d.itemState & ODS_DISABLED);
    COLORREF fg = !enabled ? theme.muted : primary ? theme.accentText : theme.ink;

    if (primary && enabled) {
        COLORREF topC = pressed ? RGB(32, 96, 212) : hot ? RGB(48, 120, 242) : RGB(45, 117, 240);
        COLORREF botC = pressed ? RGB(40, 106, 224) : hot ? RGB(66, 138, 252) : RGB(58, 130, 246);
        fillGradientButton(0.0f, 0.0f, float(bw), float(bh), pxf(8.0f), topC, botC, pressed ? 0.08f : 0.16f);
    } else {
        COLORREF fill = !enabled ? theme.bg : pressed ? theme.tint : hot ? theme.btnHover : theme.bg;
        COLORREF edge = !enabled ? theme.line : hot ? theme.muted : theme.line;
        fillRoundRect(0.0f, 0.0f, float(bw), float(bh), pxf(8.0f), fill, edge, 1.0f, 1.0f);
    }
    drawText(getText(d.hwndItem), theme.fmtSemiBold.Get(), 0.0f, 0.0f, float(bw), float(bh), fg,
             DWRITE_TEXT_ALIGNMENT_CENTER);
    theme.d2dRT->EndDraw();

    BitBlt(d.hDC, r.left, r.top, bw, bh, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void layoutVddControls(HWND w, int s) {
    auto dpx = [s](int n) { return MulDiv(n, s * theme.textScale, 9600); };
    RECT cr{};
    GetClientRect(w, &cr);
    int cw = cr.right, ch = cr.bottom;
    int btnH = dpx(32), pad = dpx(20), gap = dpx(8);
    int installW = dpx(104), cancelW = dpx(78);
    int btnY = ch - pad - btnH;
    if (dialogs.vddInstallBtn) MoveWindow(dialogs.vddInstallBtn, cw - pad - installW, btnY, installW, btnH, TRUE);
    if (dialogs.vddCancelBtn) MoveWindow(dialogs.vddCancelBtn, cw - pad - installW - gap - cancelW, btnY, cancelW, btnH, TRUE);
    InvalidateRect(w, nullptr, TRUE);
}
} // namespace

LRESULT CALLBACK vddProc(HWND w, UINT msg, WPARAM a, LPARAM b) {
    switch (msg) {
    case WM_CREATE: {
        BOOL dark = theme.darkMode ? TRUE : FALSE;
        DwmSetWindowAttribute(w, 20, &dark, sizeof dark);
        DWORD corner = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(w, 33, &corner, sizeof corner);

        dialogs.vddStatusLbl = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 1, 1, w, nullptr,
                                               GetModuleHandleW(nullptr), nullptr);
        dialogs.vddCancelBtn = CreateWindowExW(0, L"BUTTON", T(tv::i18n::Key::VddCancelBtn).c_str(),
                                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 1, 1, w,
                                               (HMENU)(INT_PTR)VddCancel, GetModuleHandleW(nullptr), nullptr);
        dialogs.vddInstallBtn = CreateWindowExW(0, L"BUTTON", T(tv::i18n::Key::VddInstallBtn).c_str(),
                                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 1, 1, w,
                                                (HMENU)(INT_PTR)VddInstall, GetModuleHandleW(nullptr), nullptr);
        SetWindowSubclass(dialogs.vddCancelBtn, hoverProc, 1, 0);
        SetWindowSubclass(dialogs.vddInstallBtn, hoverProc, 1, 0);
        layoutVddControls(w, GetDpiForWindow(w));
        return 0;
    }
    case WM_NCHITTEST: {
        LRESULT hit = DefWindowProcW(w, msg, a, b);
        return hit == HTCLIENT ? HTCAPTION : hit;
    }
    case WM_SIZE:
        layoutVddControls(w, GetDpiForWindow(w));
        return 0;
    case WM_DPICHANGED: {
        auto r = reinterpret_cast<const RECT *>(b);
        SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
        layoutVddControls(w, HIWORD(a));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paintVddDialog(w);
        return 0;
    case WM_DRAWITEM:
        drawVddButton(*(DRAWITEMSTRUCT *)b);
        return TRUE;
    case WM_COMMAND: {
        int id = LOWORD(a), code = HIWORD(a);
        if (code != BN_CLICKED)
            break;
        if (id == VddCancel && !dialogs.vddBusy) {
            DestroyWindow(w);
            return 0;
        }
        if (id == VddInstall && !dialogs.vddBusy) {
            dialogs.vddBusy = true;
            EnableWindow(dialogs.vddInstallBtn, FALSE);
            EnableWindow(dialogs.vddCancelBtn, FALSE);
            ShowWindow(dialogs.vddInstallBtn, SW_HIDE);
            ShowWindow(dialogs.vddCancelBtn, SW_HIDE);
            SetWindowTextW(dialogs.vddStatusLbl, T(tv::i18n::Key::VddDownloading).c_str());
            InvalidateRect(w, nullptr, FALSE);
            UpdateWindow(w);
            HWND owner = mainWindow;
            HWND dlg = w;
            std::thread([owner, dlg] {
                auto res = std::make_unique<tv::vdd::InstallResult>(
                    tv::vdd::downloadAndInstallDriver(dlg, 1920, 1080, true, [owner](const std::string &stage) {
                        WPARAM code = (stage == "downloading") ? 0 : (stage == "verifying") ? 1 : 2;
                        PostMessageW(owner, vddStageMsg, code, 0);
                    }));
                if (PostMessageW(owner, vddInstallDone, 0, (LPARAM)res.get()))
                    res.release();
            }).detach();
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        if (dialogs.vddBusy)
            return 0;
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        dialogs.vddStatusLbl = nullptr;
        dialogs.vddInstallBtn = nullptr;
        dialogs.vddCancelBtn = nullptr;
        dialogs.vddWindow = nullptr;
        return 0;
    }
    return DefWindowProcW(w, msg, a, b);
}

void openVddDialog() {
    if (dialogs.vddWindow) {
        SetForegroundWindow(dialogs.vddWindow);
        return;
    }
    RECT r{};
    GetWindowRect(mainWindow, &r);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(mainWindow, MONITOR_DEFAULTTONEAREST), &mi);
    int w = std::min<int>(px(372), mi.rcWork.right - mi.rcWork.left);
    int h = std::min<int>(px(148), mi.rcWork.bottom - mi.rcWork.top);
    int x = std::clamp<int>((r.left + r.right - w) / 2, mi.rcWork.left, mi.rcWork.right - w);
    int y = std::clamp<int>((r.top + r.bottom - h) / 2, mi.rcWork.top, mi.rcWork.bottom - h);
    dialogs.vddWindow = CreateWindowExW(WS_EX_TOOLWINDOW, vddClass, L"",
                                        WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, x, y, w, h, mainWindow, nullptr,
                                        GetModuleHandleW(nullptr), nullptr);
}

// --- Software Update ---

void startUpdateCheck(bool manual) {
    (void)manual;
    return;
    static ULONGLONG lastCheckedAtMs = 0;
    const ULONGLONG now = GetTickCount64();
    if (!manual && lastCheckedAtMs && now - lastCheckedAtMs < 300000) return;
    if (dialogs.updateCheckBusy) {
        dialogs.updateCheckManualPending |= manual;
        return;
    }
    if (dialogs.updateApplyBusy ||
        model.updateState == "downloading" || model.updateState == "verifying" || model.updateState == "installing")
        return;
    lastCheckedAtMs = now;
    dialogs.updateCheckBusy = true;
    dialogs.updateCheckManualPending = false;
    HWND owner = mainWindow;
    std::string lang = model.language;
    std::string skipped = model.skippedUpdateVersion;
    std::thread([owner, lang, manual, skipped] {
        bool hostReachable = false;
        auto result = std::make_unique<tv::updater::CheckResult>();
        if (auto hostDoc = requestHostUpdateCheck(manual, hostReachable)) {
            auto root = hostDoc->root();
            result->ok = root.boolean("ok", false);
            result->updateAvailable = root.boolean("updateAvailable", false);
            result->currentVersion = root.str("currentVersion", tv::updater::currentVersion());
            result->error = root.str("error");
            if (auto u = root["update"]; u.isObject()) {
                result->info.version = u.str("available");
                result->info.notes = u.str("notes");
            }
        } else if (!hostReachable) {
            *result = tv::updater::checkForUpdates(lang, manual, skipped);
        } else {
            result->currentVersion = tv::updater::currentVersion();
            result->error = "Host update check failed.";
        }
        if (PostMessageW(owner, updateChecked, manual ? 1 : 0, (LPARAM)result.get()))
            result.release();
    }).detach();
}

void promptAvailableUpdate() {
    if (dialogs.updatePromptOpen || dialogs.updateApplyBusy || model.updateState != "available")
        return;
    dialogs.updatePromptOpen = true;
    const std::string verStr = model.updateAvailable.empty() && dialogs.activeUpdateInfo
                                   ? dialogs.activeUpdateInfo->version
                                   : model.updateAvailable;
    const std::string notesStr = model.updateNotes.empty() && dialogs.activeUpdateInfo
                                     ? dialogs.activeUpdateInfo->notes
                                     : model.updateNotes;
    const std::wstring appTitle = T(tv::i18n::Key::AppTitle);
    std::wstring instruction = T(tv::i18n::Key::UpdateAvailableTitle);
    if (!verStr.empty())
        instruction += L" (v" + tv::i18n::toWide(verStr) + L")";
    const std::wstring content = tv::i18n::toWide(notesStr);
    const std::wstring updateNowLabel = T(tv::i18n::Key::UpdateNowBtn);
    const std::wstring updateLaterLabel = T(tv::i18n::Key::UpdateLaterBtn);

    constexpr int kBtnUpdateNow = 1001;
    constexpr int kBtnUpdateLater = 1002;
    TASKDIALOG_BUTTON buttons[2] = {
        {kBtnUpdateNow, updateNowLabel.c_str()},
        {kBtnUpdateLater, updateLaterLabel.c_str()},
    };
    TASKDIALOGCONFIG cfg{};
    cfg.cbSize = sizeof(cfg);
    cfg.hwndParent = mainWindow;
    cfg.hInstance = GetModuleHandleW(nullptr);
    cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    cfg.pszWindowTitle = appTitle.c_str();
    cfg.pszMainIcon = MAKEINTRESOURCEW(101);
    cfg.pszMainInstruction = instruction.c_str();
    cfg.pszContent = content.empty() ? nullptr : content.c_str();
    cfg.cButtons = 2;
    cfg.pButtons = buttons;
    cfg.nDefaultButton = kBtnUpdateNow;

    int pressed = 0;
    const HRESULT hr = TaskDialogIndirect(&cfg, &pressed, nullptr, nullptr);
    dialogs.updatePromptOpen = false;
    if (SUCCEEDED(hr) && pressed == kBtnUpdateNow && mainWindow && IsWindow(mainWindow) &&
        model.updateState == "available") {
        startUpdateInstall();
    }
}

void startUpdateInstall() {
    return;
    if (dialogs.updateApplyBusy) return;
    dialogs.updateApplyBusy = true;
    model.updateState = "downloading";
    model.updateProgress = 0.0;
    render();

    HWND owner = mainWindow;
    auto fallbackInfo = dialogs.activeUpdateInfo;
    std::string lang = model.language;
    DWORD pid = GetCurrentProcessId();
    std::thread([owner, fallbackInfo, lang, pid] {
        bool hostReachable = false;
        auto started = startHostUpdateInstall(true, pid, hostReachable);
        auto result = std::make_unique<tv::updater::ApplyResult>();
        if (started) {
            bool sawInstalling = false;
            tv::updater::ApplyStage lastStage = tv::updater::ApplyStage::Downloading;
            int lastPermille = -1;
            const ULONGLONG deadline = GetTickCount64() + 10ULL * 60ULL * 1000ULL;
            while (GetTickCount64() < deadline) {
                Sleep(250);
                auto stDoc = fetchHostUpdateState();
                if (!stDoc) {
                    if (sawInstalling) {
                        result->ok = true;
                    } else {
                        result->error = "Lost connection to NetMote host during update.";
                    }
                    break;
                }
                auto upd = stDoc->root()["update"];
                std::string phase = upd.str("state", "idle");
                if (phase == "downloading") {
                    int permille = std::clamp(int(upd.num("progress", 0.0) * 1000.0), 0, 1000);
                    if (lastStage != tv::updater::ApplyStage::Downloading || permille != lastPermille) {
                        lastStage = tv::updater::ApplyStage::Downloading;
                        lastPermille = permille;
                        PostMessageW(owner, updateStageMsg, static_cast<WPARAM>(lastStage), LPARAM(permille));
                    }
                } else if (phase == "verifying" && lastStage != tv::updater::ApplyStage::Verifying) {
                    lastStage = tv::updater::ApplyStage::Verifying;
                    PostMessageW(owner, updateStageMsg, static_cast<WPARAM>(lastStage), 1000);
                } else if (phase == "installing") {
                    sawInstalling = true;
                    if (lastStage != tv::updater::ApplyStage::Installing) {
                        lastStage = tv::updater::ApplyStage::Installing;
                        PostMessageW(owner, updateStageMsg, static_cast<WPARAM>(lastStage), 1000);
                    }
                } else if (phase == "error") {
                    result->error = upd.str("error", "Update failed.");
                    break;
                } else if (phase == "idle" || phase == "available") {
                    if (sawInstalling) {
                        result->ok = true;
                    } else {
                        result->error = "Update did not complete.";
                    }
                    break;
                }
            }
            if (!result->ok && result->error.empty()) {
                result->error = "Update timed out.";
            }
        } else if (!hostReachable) {
            std::optional<tv::updater::UpdateInfo> offlineInfo = fallbackInfo;
            auto refreshed = tv::updater::checkForUpdates(lang, true, "");
            if (refreshed.ok && refreshed.updateAvailable) {
                offlineInfo = std::move(refreshed.info);
            } else if (refreshed.ok) {
                offlineInfo.reset();
                result->error = "No update available.";
            } else if (!offlineInfo) {
                result->error = refreshed.error.empty() ? "No update available." : refreshed.error;
            }
            if (offlineInfo && !offlineInfo->urls.empty() && !offlineInfo->sha256.empty()) {
                *result = tv::updater::downloadAndApplyUpdate(
                    *offlineInfo, true, pid,
                    [owner](tv::updater::ApplyStage st) {
                        PostMessageW(owner, updateStageMsg, static_cast<WPARAM>(st), 0);
                    },
                    [owner](double p) {
                        int permille = std::clamp(int(p * 1000.0), 0, 1000);
                        PostMessageW(owner, updateStageMsg, static_cast<WPARAM>(tv::updater::ApplyStage::Downloading),
                                     LPARAM(permille));
                    });
            }
        } else {
            result->error = "No update available.";
        }
        if (PostMessageW(owner, updateApplied, 0, (LPARAM)result.get()))
            result.release();
    }).detach();
}

} // namespace panel_ui

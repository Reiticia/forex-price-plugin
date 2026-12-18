#include "OptionsWindow.h"

#include "BiquoteClient.h"
#include "Module.h"
#include "Quote.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cwchar>
#include <exception>
#include <string>

namespace fxprice
{
namespace
{
constexpr wchar_t kWindowClass[] = L"TrafficMonitorFxPriceOptions";
constexpr int kSymbolList = 1001;
constexpr int kSymbolEdit = 1002;
constexpr int kAddButton = 1003;
constexpr int kUpdateButton = 1004;
constexpr int kRemoveButton = 1005;
constexpr int kRefreshEdit = 1006;
constexpr int kSourceCombo = 1007;
constexpr int kStatusText = 1008;
constexpr int kShowBid = 1009;
constexpr int kShowAsk = 1010;
constexpr int kShowMid = 1011;
constexpr int kShowChange = 1012;
constexpr int kPrecisionEdit = 1013;
constexpr int kSymbolGroup = 1014;
constexpr int kGlobalGroup = 1015;
constexpr int kPrecisionHint = 1016;
constexpr int kChangeHint = 1017;
constexpr int kMoveUpButton = 1018;
constexpr int kMoveDownButton = 1019;
constexpr std::array<QuoteSource, 4> kSources{QuoteSource::Biquote, QuoteSource::BitgetEcn,
                                           QuoteSource::BitgetStandard, QuoteSource::BitgetPro};
constexpr UINT_PTR kValidationTimer = 1;

std::wstring Utf8ToWide(const std::string& text)
{
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                         text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    if (length <= 0) return L"行情查询失败，请稍后重试。";
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                       static_cast<int>(text.size()), result.data(), length);
    return result;
}

HWND AddControl(HWND parent, const wchar_t* className, const wchar_t* text,
                DWORD style, int x, int y, int width, int height, int id)
{
    HWND control = CreateWindowExW(
        0, className, text, WS_CHILD | WS_VISIBLE | style,
        x, y, width, height, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_moduleInstance, nullptr);
    if (control)
    {
        SendMessageW(control, WM_SETFONT,
                     reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    }
    return control;
}
} // namespace

bool OptionsWindow::Show(HWND parent, Settings& settings, IHttpTransport* transport)
{
    WinHttpTransport defaultTransport;
    OptionsWindow dialog(settings, transport ? *transport : defaultTransport);
    if (!dialog.Create(parent))
    {
        MessageBoxW(parent, L"无法创建选项窗口。", L"外汇行情", MB_OK | MB_ICONERROR);
        return false;
    }

    const bool parentWasEnabled = parent && IsWindowEnabled(parent);
    if (parentWasEnabled) EnableWindow(parent, FALSE);
    ShowWindow(dialog.window_, SW_SHOW);
    UpdateWindow(dialog.window_);

    MSG message{};
    while (IsWindow(dialog.window_))
    {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result <= 0)
        {
            if (result == 0) PostQuitMessage(static_cast<int>(message.wParam));
            break;
        }
        if (!IsDialogMessageW(dialog.window_, &message))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    // Also cover WM_QUIT / GetMessage failure without abandoning a running task.
    if (dialog.request_) dialog.request_->Cancel();
    if (dialog.validation_.valid()) dialog.validation_.wait();
    if (IsWindow(dialog.window_)) DestroyWindow(dialog.window_);
    if (parentWasEnabled)
    {
        EnableWindow(parent, TRUE);
        SetActiveWindow(parent);
    }
    if (dialog.accepted_) settings = std::move(dialog.draft_);
    return dialog.accepted_;
}

bool OptionsWindow::Create(HWND parent)
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.hInstance = g_moduleInstance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;

    RECT rectangle{0, 0, 660, 480};
    AdjustWindowRectEx(&rectangle, WS_CAPTION | WS_SYSMENU, FALSE,
                       WS_EX_DLGMODALFRAME);
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    if (parent)
    {
        RECT parentRect{};
        if (GetWindowRect(parent, &parentRect))
        {
            x = parentRect.left +
                ((parentRect.right - parentRect.left) -
                 (rectangle.right - rectangle.left)) / 2;
            y = parentRect.top +
                ((parentRect.bottom - parentRect.top) -
                 (rectangle.bottom - rectangle.top)) / 2;
        }
    }

    window_ = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kWindowClass, L"外汇行情设置",
        WS_CAPTION | WS_SYSMENU, x, y,
        rectangle.right - rectangle.left, rectangle.bottom - rectangle.top,
        parent, nullptr, g_moduleInstance, this);
    return window_ != nullptr;
}

LRESULT CALLBACK OptionsWindow::WindowProcedure(HWND window, UINT message,
                                                WPARAM wParam, LPARAM lParam)
{
    auto* self = reinterpret_cast<OptionsWindow*>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<OptionsWindow*>(create->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(self));
    }
    return self ? self->HandleMessage(message, wParam, lParam)
                : DefWindowProcW(window, message, wParam, lParam);
}

LRESULT OptionsWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
        CreateControls();
        return 0;
    case WM_COMMAND:
        if (validation_.valid() && LOWORD(wParam) != IDCANCEL) return 0;
        switch (LOWORD(wParam))
        {
        case kSourceCombo:
            if (HIWORD(wParam) == CBN_SELCHANGE)
            {
                const auto selected = SendDlgItemMessageW(window_, kSourceCombo, CB_GETCURSEL, 0, 0);
                if (selected >= 0 && selected < static_cast<LRESULT>(kSources.size()))
                {
                    pendingSource_ = kSources[static_cast<std::size_t>(selected)];
                    if (pendingSource_ != draft_.source)
                        BeginValidation({}, PendingAction::Source);
                }
            }
            return 0;
        case kSymbolList:
            if (HIWORD(wParam) == LBN_SELCHANGE)
            {
                LoadSelection();
                UpdateMoveButtons();
            }
            return 0;
        case kAddButton:
            AddNew();
            return 0;
        case kUpdateButton:
            UpdateSelected();
            return 0;
        case kMoveUpButton: MoveSelected(-1); return 0;
        case kMoveDownButton: MoveSelected(1); return 0;
        case kRemoveButton:
            RemoveSelected();
            return 0;
        case IDOK:
            Accept();
            return 0;
        case IDCANCEL:
            Close();
            return 0;
        default:
            break;
        }
        break;
    case WM_TIMER:
        if (wParam == kValidationTimer) CompleteValidation();
        return 0;
    case WM_CLOSE:
        Close();
        return 0;
    case WM_DESTROY:
        window_ = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}

void OptionsWindow::CreateControls()
{
    AddControl(window_, L"BUTTON", L"标的独立设置（最多 8 个）",
               BS_GROUPBOX, 18, 12, 624, 280, kSymbolGroup);
    list_ = AddControl(window_, L"LISTBOX", L"",
                       WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY,
                       30, 36, 486, 134, kSymbolList);
    AddControl(window_, L"BUTTON", L"上移", WS_TABSTOP | BS_PUSHBUTTON,
               530, 36, 100, 27, kMoveUpButton);
    AddControl(window_, L"BUTTON", L"下移", WS_TABSTOP | BS_PUSHBUTTON,
               530, 68, 100, 27, kMoveDownButton);

    // 标签与输入框保持间隔；独立设置和操作均放在交易对分组内。
    constexpr int kLabelWidth = 72;
    AddControl(window_, L"STATIC", L"交易对", 0, 30, 194, kLabelWidth, 20, -1);
    symbol_ = AddControl(window_, L"EDIT", L"",
                         WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                         110, 190, 160, 25, kSymbolEdit);
    SendMessageW(symbol_, EM_SETLIMITTEXT, 16, 0);

    // 小数位数仅作用于当前交易对，留空自动推断，填 0–10 固定显示位数。
    AddControl(window_, L"STATIC", L"小数位数", 0, 30, 238, kLabelWidth, 20, -1);
    precision_ = AddControl(window_, L"EDIT", L"",
                            WS_BORDER | WS_TABSTOP | ES_NUMBER,
                            110, 234, 48, 25, kPrecisionEdit);
    SendMessageW(precision_, EM_SETLIMITTEXT, 4, 0);
    AddControl(window_, L"STATIC", L"留空自动", 0, 170, 238, 240, 20, kPrecisionHint);

    AddControl(window_, L"BUTTON", L"添加新标的",
               WS_TABSTOP | BS_PUSHBUTTON, 530, 189, 100, 27, kAddButton);
    AddControl(window_, L"BUTTON", L"更新选中项",
               WS_TABSTOP | BS_PUSHBUTTON, 530, 221, 100, 27, kUpdateButton);
    AddControl(window_, L"BUTTON", L"删除选中项",
               WS_TABSTOP | BS_PUSHBUTTON, 530, 253, 100, 27, kRemoveButton);

    AddControl(window_, L"BUTTON", L"全局设置（应用于所有标的）",
               BS_GROUPBOX, 18, 302, 624, 100, kGlobalGroup);
    AddControl(window_, L"STATIC", L"数据源", 0, 30, 328, kLabelWidth, 20, -1);
    const HWND source = AddControl(window_, L"COMBOBOX", L"",
                                   WS_TABSTOP | CBS_DROPDOWNLIST,
                                   110, 324, 150, 120, kSourceCombo);
    for (std::size_t index = 0; index < kSources.size(); ++index)
    {
        SendMessageW(source, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(SourceName(kSources[index])));
        if (kSources[index] == draft_.source) SendMessageW(source, CB_SETCURSEL, index, 0);
    }

    AddControl(window_, L"STATIC", L"刷新间隔", 0, 310, 328, kLabelWidth, 20, -1);
    refresh_ = AddControl(window_, L"EDIT",
                          std::to_wstring(draft_.refreshSeconds).c_str(),
                          WS_BORDER | WS_TABSTOP | ES_NUMBER,
                          390, 324, 60, 25, kRefreshEdit);
    AddControl(window_, L"STATIC", L"秒（2–300）", 0, 462, 328, 156, 20, -1);

    // 勾选字段同时用于任务栏和工具提示。
    AddControl(window_, L"STATIC", L"任务栏内容", 0, 30, 358, kLabelWidth, 20, -1);
    showBid_ = AddControl(window_, L"BUTTON", L"买一价",
                          WS_TABSTOP | BS_AUTOCHECKBOX,
                          110, 354, 78, 22, kShowBid);
    showAsk_ = AddControl(window_, L"BUTTON", L"卖一价",
                          WS_TABSTOP | BS_AUTOCHECKBOX,
                          198, 354, 78, 22, kShowAsk);
    showMid_ = AddControl(window_, L"BUTTON", L"中间价",
                          WS_TABSTOP | BS_AUTOCHECKBOX,
                          286, 354, 78, 22, kShowMid);
    AddControl(window_, L"STATIC", L"涨跌幅", 0, 374, 358, 48, 20, -1);
    changeMode_ = AddControl(window_, L"COMBOBOX", L"",
                             WS_TABSTOP | CBS_DROPDOWNLIST,
                             426, 354, 150, 120, kShowChange);
    SendMessageW(changeMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"滚动24小时涨跌"));
    SendMessageW(changeMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"今日涨跌"));
    SendMessageW(changeMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"不显示"));
    SendMessageW(changeMode_, CB_SETCURSEL,
                 draft_.display.changeMode == ChangeMode::Today ? 1 :
                 draft_.display.changeMode == ChangeMode::Hidden ? 2 : 0, 0);
    SendMessageW(showBid_, BM_SETCHECK, draft_.display.showBid ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(showAsk_, BM_SETCHECK, draft_.display.showAsk ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(showMid_, BM_SETCHECK, draft_.display.showMid ? BST_CHECKED : BST_UNCHECKED, 0);


    AddControl(window_, L"STATIC", L"涨跌口径", 0, 30, 378, kLabelWidth, 20, -1);
    AddControl(window_, L"STATIC", draft_.source == QuoteSource::Biquote
                   ? L"今日相对日开盘；24H 为中间价对比 24 小时前"
                   : L"今日为买价对日开盘；24H 为买价对比 24 小时前",
               0, 110, 378, 520, 20, kChangeHint);

    status_ = AddControl(
        window_, L"STATIC",
        L"输入如 EURUSD.s、EUR/USD；会自动规范化。",
        0, 18, 412, 624, 24, kStatusText);
    AddControl(window_, L"BUTTON", L"确定",
               WS_TABSTOP | BS_DEFPUSHBUTTON, 454, 442, 88, 29, IDOK);
    AddControl(window_, L"BUTTON", L"取消",
               WS_TABSTOP | BS_PUSHBUTTON, 554, 442, 88, 29, IDCANCEL);

    RefreshList(draft_.symbols.empty() ? -1 : 0);
    SetFocus(list_);
}

void OptionsWindow::MoveSelected(int offset)
{
    const int index = SelectedIndex();
    const int next = index + offset;
    if (index < 0 || next < 0 || next >= static_cast<int>(draft_.symbols.size())) return;
    std::swap(draft_.symbols[index], draft_.symbols[next]);
    RefreshList(next, false);
    SetStatus(L"已调整顺序，点击“确定”后生效。");
}

void OptionsWindow::UpdateMoveButtons()
{
    const int index = SelectedIndex();
    EnableWindow(GetDlgItem(window_, kMoveUpButton), index > 0);
    EnableWindow(GetDlgItem(window_, kMoveDownButton),
                 index >= 0 && index + 1 < static_cast<int>(draft_.symbols.size()));
}

void OptionsWindow::RefreshList(int selection, bool reloadEditor)
{
    SendMessageW(list_, LB_RESETCONTENT, 0, 0);
    for (const SymbolConfig& symbol : draft_.symbols)
    {
        const std::wstring caption = DisplaySymbol(symbol.code, draft_.source) +
                                     L"    " + SourceName(draft_.source);
        SendMessageW(list_, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(caption.c_str()));
    }
    if (selection >= 0 && selection < static_cast<int>(draft_.symbols.size()))
    {
        SendMessageW(list_, LB_SETCURSEL, selection, 0);
        if (reloadEditor) LoadSelection();
    }
    UpdateMoveButtons();
}

int OptionsWindow::SelectedIndex() const
{
    return static_cast<int>(SendMessageW(list_, LB_GETCURSEL, 0, 0));
}

void OptionsWindow::LoadSelection()
{
    const int index = SelectedIndex();
    if (index < 0 || index >= static_cast<int>(draft_.symbols.size())) return;
    const SymbolConfig& symbol = draft_.symbols[static_cast<std::size_t>(index)];
    SetWindowTextW(symbol_, DisplaySymbol(symbol.code, draft_.source).c_str());
    if (symbol.precision >= 0)
        SetWindowTextW(precision_, std::to_wstring(symbol.precision).c_str());
    else
        SetWindowTextW(precision_, L"");
    SetStatus(L"修改后可点击“更新选中项”，点击“确定”也会保存当前编辑。");
}

int OptionsWindow::ReadPrecisionInput() const
{
    std::array<wchar_t, 8> precisionText{};
    GetWindowTextW(precision_, precisionText.data(),
                   static_cast<int>(precisionText.size()));
    if (precisionText[0] == L'\0') return -1; // 留空 = 自动推断
    wchar_t* end = nullptr;
    const long value = std::wcstol(precisionText.data(), &end, 10);
    if (end == precisionText.data() || *end != L'\0' || value < 0 || value > 10)
        return -2; // 非法输入
    return static_cast<int>(value);
}

SymbolConfig OptionsWindow::ReadSymbolConfig() const
{
    std::array<wchar_t, 32> value{};
    GetWindowTextW(symbol_, value.data(), static_cast<int>(value.size()));
    return {NormalizeSymbol(value.data()), ReadPrecisionInput()};
}

void OptionsWindow::AddNew()
{
    const SymbolConfig symbol = ReadSymbolConfig();
    if (!IsValidSymbol(symbol.code))
    {
        SetStatus(L"交易对格式无效：请输入两个三位货币代码，例如 EURUSD.s 或 EUR/USD。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (symbol.precision == -2)
    {
        SetStatus(L"小数位数必须是 0 到 10 之间的整数，或留空为自动判断。 ");
        SetFocus(precision_);
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (std::find_if(draft_.symbols.begin(), draft_.symbols.end(),
                     [&](const SymbolConfig& existing) {
                         return existing.code == symbol.code;
                     }) != draft_.symbols.end())
    {
        SetStatus(L"该交易对已经在监控列表中。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (draft_.symbols.size() >= kMaxSymbols)
    {
        SetStatus(L"最多只能同时监控 8 个交易对。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    BeginValidation(symbol, PendingAction::Add);
}

void OptionsWindow::UpdateSelected()
{
    const int selected = SelectedIndex();
    if (selected < 0 || selected >= static_cast<int>(draft_.symbols.size()))
    {
        SetStatus(L"请先在列表中选择要更新的交易对。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    const SymbolConfig symbol = ReadSymbolConfig();
    if (!IsValidSymbol(symbol.code))
    {
        SetStatus(L"交易对格式无效：请输入两个三位货币代码，例如 EURUSD.s 或 EUR/USD。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (symbol.precision == -2)
    {
        SetStatus(L"小数位数必须是 0 到 10 之间的整数，或留空为自动判断。 ");
        SetFocus(precision_);
        MessageBeep(MB_ICONWARNING);
        return;
    }
    const auto duplicate = std::find_if(draft_.symbols.begin(), draft_.symbols.end(),
                                        [&](const SymbolConfig& existing) {
                                            return existing.code == symbol.code;
                                        });
    if (duplicate != draft_.symbols.end() &&
        duplicate != draft_.symbols.begin() + selected)
    {
        SetStatus(L"该交易对已经在监控列表中。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (symbol.code != draft_.symbols[static_cast<std::size_t>(selected)].code)
    {
        BeginValidation(symbol, PendingAction::Update, selected);
        return;
    }
    draft_.symbols[static_cast<std::size_t>(selected)] = symbol;
    RefreshList(selected);
    SetStatus(L"列表已更新；点击“确定”后保存并立即刷新。 ");
}

void OptionsWindow::RemoveSelected()
{
    const int selected = SelectedIndex();
    if (selected < 0 || selected >= static_cast<int>(draft_.symbols.size()))
    {
        SetStatus(L"请先在列表中选择要删除的交易对。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    draft_.symbols.erase(draft_.symbols.begin() + selected);
    const int next = draft_.symbols.empty()
        ? -1 : (std::min)(selected, static_cast<int>(draft_.symbols.size() - 1));
    RefreshList(next);
    if (next < 0)
    {
        SetWindowTextW(symbol_, L"");
        SetWindowTextW(precision_, L"");
    }
    SetStatus(L"已从列表移除；点击“确定”后生效。 ");
}

void OptionsWindow::Accept()
{
    if (draft_.symbols.empty())
    {
        SetStatus(L"请至少添加一个外汇交易对。 ");
        MessageBeep(MB_ICONWARNING);
        return;
    }

    const int selected = SelectedIndex();
    if (selected >= 0 && selected < static_cast<int>(draft_.symbols.size()))
    {
        const SymbolConfig symbol = ReadSymbolConfig();
        if (!IsValidSymbol(symbol.code))
        {
            SetStatus(L"交易对格式无效：请输入两个三位货币代码，例如 EURUSD.s 或 EUR/USD。 ");
            MessageBeep(MB_ICONWARNING);
            return;
        }
        if (symbol.precision == -2)
        {
            SetStatus(L"小数位数必须是 0 到 10 之间的整数，或留空为自动判断。 ");
            SetFocus(precision_);
            MessageBeep(MB_ICONWARNING);
            return;
        }
        const auto duplicate = std::find_if(draft_.symbols.begin(), draft_.symbols.end(),
                                            [&](const SymbolConfig& existing) {
                                                return existing.code == symbol.code;
                                            });
        if (duplicate != draft_.symbols.end() &&
            duplicate != draft_.symbols.begin() + selected)
        {
            SetStatus(L"该交易对已经在监控列表中。 ");
            MessageBeep(MB_ICONWARNING);
            return;
        }
        if (symbol.code != draft_.symbols[static_cast<std::size_t>(selected)].code)
        {
            BeginValidation(symbol, PendingAction::Accept, selected);
            return;
        }
        draft_.symbols[static_cast<std::size_t>(selected)] = symbol;
    }

    std::array<wchar_t, 16> value{};
    GetWindowTextW(refresh_, value.data(), static_cast<int>(value.size()));
    wchar_t* end = nullptr;
    const long seconds = std::wcstol(value.data(), &end, 10);
    if (end == value.data() || *end != L'\0' || seconds < 2 || seconds > 300)
    {
        SetStatus(L"刷新间隔必须是 2 到 300 秒之间的整数。 ");
        SetFocus(refresh_);
        MessageBeep(MB_ICONWARNING);
        return;
    }
    draft_.refreshSeconds = static_cast<int>(seconds);

    draft_.display.showBid =
        SendMessageW(showBid_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    draft_.display.showAsk =
        SendMessageW(showAsk_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    draft_.display.showMid =
        SendMessageW(showMid_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const LRESULT mode = SendMessageW(changeMode_, CB_GETCURSEL, 0, 0);
    draft_.display.changeMode = mode == 1 ? ChangeMode::Today
        : mode == 2 ? ChangeMode::Hidden : ChangeMode::Rolling24h;

    accepted_ = true;
    DestroyWindow(window_);
}

void OptionsWindow::SetValidating(bool validating)
{
    for (const int id : {kSymbolList, kSymbolEdit, kPrecisionEdit,
                         kAddButton, kUpdateButton, kRemoveButton, kMoveUpButton,
                         kMoveDownButton, kSourceCombo, IDOK})
        EnableWindow(GetDlgItem(window_, id), !validating);
    if (!validating) UpdateMoveButtons();
}

void OptionsWindow::BeginValidation(const SymbolConfig& symbol, PendingAction action,
                                    int selection)
{
    if (validation_.valid()) return;
    const auto restoreSource = [&] {
        for (std::size_t i = 0; i < kSources.size(); ++i)
            if (kSources[i] == draft_.source)
                SendDlgItemMessageW(window_, kSourceCombo, CB_SETCURSEL, i, 0);
    };
    // 使用窗口定时器接收结果；后台任务不访问 HWND 或窗口对象。
    if (!SetTimer(window_, kValidationTimer, 100, nullptr))
    {
        restoreSource();
        SetStatus(L"无法启动标的校验，未添加或保存，请重试。 ");
        return;
    }
    pendingSymbol_ = symbol;
    pendingAction_ = action;
    pendingSelection_ = selection;
    SetValidating(true);
    SetStatus(L"正在查询该交易对的买卖报价，校验通过后才会添加或保存……");
    try
    {
        const QuoteSource source = action == PendingAction::Source ? pendingSource_ : draft_.source;
        std::vector<std::wstring> codes;
        if (action == PendingAction::Source)
            for (const auto& item : draft_.symbols) codes.push_back(item.code);
        else codes.push_back(symbol.code);
        request_ = std::make_shared<RequestControl>();
        validation_ = std::async(std::launch::async,
            [transport = &transport_, source, codes, control = request_] {
                if (codes.empty()) return std::string{};
                MarketClient client(*transport, source, control);
                std::string error;
                std::unordered_map<std::string, Quote> quotes;
                if (!client.Fetch(codes, quotes, error)) return error;
                for (const auto& code : codes)
                    if (quotes.find(WideToAscii(code)) == quotes.end())
                        return std::string("所选数据源没有全部标的的有效买卖报价");
                return std::string{};
            });
    }
    catch (const std::exception&)
    {
        KillTimer(window_, kValidationTimer);
        restoreSource();
        SetValidating(false);
        SetStatus(L"无法启动行情查询，未添加或保存，请重试。 ");
    }
}

void OptionsWindow::CompleteValidation()
{
    if (!validation_.valid() ||
        validation_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    KillTimer(window_, kValidationTimer);
    std::string error;
    try
    {
        error = validation_.get();
    }
    catch (const std::exception&)
    {
        error = "行情查询异常，请稍后重试";
    }
    SetValidating(false);
    if (closeRequested_)
    {
        DestroyWindow(window_);
        return;
    }
    if (!error.empty())
    {
        for (std::size_t i = 0; i < kSources.size(); ++i)
            if (kSources[i] == draft_.source)
                SendDlgItemMessageW(window_, kSourceCombo, CB_SETCURSEL, i, 0);
        SetStatus((L"校验失败，未添加或保存：" + Utf8ToWide(error)).c_str());
        SetFocus(symbol_);
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (pendingAction_ == PendingAction::Source)
    {
        draft_.source = pendingSource_;
        RefreshList(draft_.symbols.empty() ? -1 : 0);
        SetWindowTextW(GetDlgItem(window_, kChangeHint), draft_.source == QuoteSource::Biquote
            ? L"今日相对日开盘；24H 为中间价对比 24 小时前"
            : L"今日为买价对日开盘；24H 为买价对比 24 小时前");
        SetStatus(L"数据源校验通过，点击“确定”保存。模式决定实际报价及点差。");
    }
    else if (pendingAction_ == PendingAction::Add)
    {
        draft_.symbols.push_back(pendingSymbol_);
        RefreshList(static_cast<int>(draft_.symbols.size() - 1));
        SetStatus(L"报价校验通过，新交易对已添加；点击“确定”后保存。 ");
    }
    else
    {
        draft_.symbols[static_cast<std::size_t>(pendingSelection_)] = pendingSymbol_;
        if (pendingAction_ == PendingAction::Accept)
            Accept();
        else
        {
            RefreshList(pendingSelection_);
            SetStatus(L"报价校验通过，列表已更新；点击“确定”后保存。 ");
        }
    }
}

void OptionsWindow::Close()
{
    if (validation_.valid())
    {
        closeRequested_ = true;
        if (request_) request_->Cancel();
        SetStatus(L"正在取消行情请求，不会保存更改……");
        return;
    }
    DestroyWindow(window_);
}

void OptionsWindow::SetStatus(const wchar_t* text)
{
    SetWindowTextW(status_, text);
}
} // namespace fxprice

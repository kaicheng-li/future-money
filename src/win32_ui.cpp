#include "win32_ui.h"

#include "backtest_service.h"
#include "member_client.h"
#include "strategy_parameters.h"

#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <uxtheme.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <ctime>
#include <functional>
#include <cstdlib>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {
constexpr COLORREF kBackground = RGB(246, 248, 251);
constexpr COLORREF kCard = RGB(255, 255, 255);
constexpr COLORREF kBorder = RGB(222, 228, 236);
constexpr COLORREF kText = RGB(36, 48, 65);
constexpr COLORREF kMuted = RGB(102, 116, 136);
constexpr COLORREF kPrimary = RGB(33, 124, 216);
constexpr COLORREF kPrimaryHover = RGB(26, 103, 184);
constexpr COLORREF kPrimarySoft = RGB(226, 239, 251);
constexpr COLORREF kPositive = RGB(35, 139, 85);
constexpr COLORREF kNegative = RGB(201, 64, 64);
constexpr COLORREF kGrid = RGB(229, 234, 241);
constexpr COLORREF kTile = RGB(247, 249, 252);

enum : int {
    ID_MAIN = 100, ID_CONTRACT, ID_BUFFER,
    ID_START, ID_END, ID_EXCHANGE, ID_RUN, ID_EXPORT, ID_LOG, ID_PROGRESS, ID_COPY, ID_RENEW,
    ID_PARAMETER_2, ID_PARAMETER_3, ID_PARAMETER_4,
    ID_STRATEGY_FIRST = 200,  // 200..207 对应 StrategyMode 的 8 个取值
    WM_BACKTEST_RESULT = WM_APP + 1
};

// 工作线程 → UI 线程:把一个回调投递到窗口消息循环里执行
constexpr UINT WM_UI_CALL = WM_APP + 10;
void post_ui(HWND target, std::function<void()> fn) {
    auto* boxed = new std::function<void()>(std::move(fn));
    if (!IsWindow(target) || !PostMessageW(target, WM_UI_CALL, 0, reinterpret_cast<LPARAM>(boxed))) delete boxed;
}
std::string json_string_value(const Json& value, const char* key) {
    if (!value.is_object()) return {};
    const auto& map = value.as_object(); const auto it = map.find(key);
    return it != map.end() && it->second.is_string() ? it->second.as_string() : std::string();
}
void run_ui_call(LPARAM lp) {
    std::unique_ptr<std::function<void()>> fn(reinterpret_cast<std::function<void()>*>(lp));
    if (fn && *fn) (*fn)();
}

std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, result.data(), count);
    result.resize(static_cast<std::size_t>(count - 1));
    return result;
}

std::string narrow(const std::wstring& value) {
    if (value.empty()) return {};
    const int count = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), count, nullptr, nullptr);
    result.resize(static_cast<std::size_t>(count - 1));
    return result;
}

std::string text_utf8(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<std::size_t>(length + 1), L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<std::size_t>(length));
    return narrow(value);
}

void set_text(HWND control, const std::wstring& value) {
    SetWindowTextW(control, value.c_str());
}

HFONT make_font(int height, int weight = FW_NORMAL) {
    return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
}

std::wstring number(double value, int precision = 2) {
    std::wostringstream out;
    out << std::fixed << std::setprecision(precision) << value;
    return out.str();
}

void rounded_card(HDC dc, const RECT& rect, int radius = 12) {
    auto fill = CreateSolidBrush(kCard);
    auto pen = CreatePen(PS_SOLID, 1, kBorder);
    const auto old_brush = SelectObject(dc, fill);
    const auto old_pen = SelectObject(dc, pen);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(pen);
    DeleteObject(fill);
}

class ChartView {
public:
    explicit ChartView(HINSTANCE instance) : instance_(instance), font_(make_font(12)) {}
    ~ChartView() { if (font_) DeleteObject(font_); }

    HWND create(HWND parent) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = &ChartView::proc;
        wc.hInstance = instance_;
        wc.lpszClassName = L"ArbitrageTool.Chart";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassW(&wc);
        hwnd_ = CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD,
            0, 0, 100, 100, parent, nullptr, instance_, this);
        return hwnd_;
    }

    HWND hwnd() const { return hwnd_; }

    void set_data(const BacktestRun& run) {
        equity_ = run.analytics.equity_curve;
        drawdown_ = run.analytics.drawdown_curve;
        dates_.clear();
        dates_.reserve(run.result.rows.size());
        for (const auto& row : run.result.rows) dates_.push_back(wide(row.date));
        InvalidateRect(hwnd_, nullptr, TRUE);
    }

private:
    HINSTANCE instance_{};
    HWND hwnd_{};
    HFONT font_{};
    std::vector<double> equity_;
    std::vector<double> drawdown_;
    std::vector<std::wstring> dates_;

    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<ChartView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<ChartView*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd_ = hwnd;
        }
        if (self && message == WM_PAINT) { self->paint(); return 0; }
        return DefWindowProcW(hwnd, message, wp, lp);
    }

    void paint() {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd_, &ps);
        RECT client{}; GetClientRect(hwnd_, &client);
        FillRect(dc, &client, reinterpret_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kText);
        const auto old_font = SelectObject(dc, font_);

        RECT title{16, 10, client.right - 16, 34};
        DrawTextW(dc, L"累计盈亏与回撤", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (equity_.empty()) {
            SetTextColor(dc, kMuted);
            RECT empty{16, 38, client.right - 16, client.bottom - 14};
            DrawTextW(dc, L"完成一次回测后，这里会显示累计盈亏和回撤曲线。", -1, &empty, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, old_font);
            EndPaint(hwnd_, &ps);
            return;
        }

        RECT plot{52, 44, std::max(80L, client.right - 18), std::max(72L, client.bottom - 32)};
        double minimum = 0;
        double maximum = 0;
        for (double v : equity_) { minimum = std::min(minimum, v); maximum = std::max(maximum, v); }
        for (double v : drawdown_) { minimum = std::min(minimum, v); maximum = std::max(maximum, v); }
        if (std::abs(maximum - minimum) < 1e-9) { maximum += 1; minimum -= 1; }

        auto grid_pen = CreatePen(PS_SOLID, 1, kGrid);
        const auto old_pen = SelectObject(dc, grid_pen);
        SetTextColor(dc, kMuted);
        for (int i = 0; i <= 4; ++i) {
            const int y = plot.top + (plot.bottom - plot.top) * i / 4;
            MoveToEx(dc, plot.left, y, nullptr); LineTo(dc, plot.right, y);
            const double value = maximum - (maximum - minimum) * i / 4.0;
            RECT label{2, y - 9, plot.left - 7, y + 9};
            const auto value_text = number(value, 1);
            DrawTextW(dc, value_text.c_str(), -1, &label, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }

        auto point_for = [&](std::size_t index, double value) {
            const double x_ratio = equity_.size() <= 1 ? 0 : static_cast<double>(index) / static_cast<double>(equity_.size() - 1);
            const double y_ratio = (maximum - value) / (maximum - minimum);
            POINT point{};
            point.x = plot.left + static_cast<LONG>((plot.right - plot.left) * x_ratio);
            point.y = plot.top + static_cast<LONG>((plot.bottom - plot.top) * y_ratio);
            return point;
        };

        std::vector<POINT> equity_points; equity_points.reserve(equity_.size());
        std::vector<POINT> drawdown_points; drawdown_points.reserve(drawdown_.size());
        for (std::size_t i = 0; i < equity_.size(); ++i) equity_points.push_back(point_for(i, equity_[i]));
        for (std::size_t i = 0; i < drawdown_.size(); ++i) drawdown_points.push_back(point_for(i, drawdown_[i]));

        auto equity_pen = CreatePen(PS_SOLID, 2, kPrimary);
        SelectObject(dc, equity_pen);
        if (equity_points.size() > 1) Polyline(dc, equity_points.data(), static_cast<int>(equity_points.size()));
        auto drawdown_pen = CreatePen(PS_SOLID, 2, kNegative);
        SelectObject(dc, drawdown_pen);
        if (drawdown_points.size() > 1) Polyline(dc, drawdown_points.data(), static_cast<int>(drawdown_points.size()));

        SelectObject(dc, old_pen);
        DeleteObject(drawdown_pen);
        DeleteObject(equity_pen);
        DeleteObject(grid_pen);

        SetTextColor(dc, kMuted);
        if (!dates_.empty()) {
            RECT left{plot.left, plot.bottom + 5, plot.left + 130, plot.bottom + 24};
            RECT middle{(plot.left + plot.right) / 2 - 65, plot.bottom + 5, (plot.left + plot.right) / 2 + 65, plot.bottom + 24};
            RECT right{plot.right - 130, plot.bottom + 5, plot.right, plot.bottom + 24};
            DrawTextW(dc, dates_.front().c_str(), -1, &left, DT_LEFT | DT_SINGLELINE);
            DrawTextW(dc, dates_[dates_.size() / 2].c_str(), -1, &middle, DT_CENTER | DT_SINGLELINE);
            DrawTextW(dc, dates_.back().c_str(), -1, &right, DT_RIGHT | DT_SINGLELINE);
        }

        auto legend_blue = CreateSolidBrush(kPrimary);
        RECT blue{client.right - 170, 14, client.right - 158, 26}; FillRect(dc, &blue, legend_blue); DeleteObject(legend_blue);
        SetTextColor(dc, kText);
        RECT blue_text{client.right - 152, 9, client.right - 88, 31}; DrawTextW(dc, L"累计盈亏", -1, &blue_text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        auto legend_red = CreateSolidBrush(kNegative);
        RECT red{client.right - 80, 14, client.right - 68, 26}; FillRect(dc, &red, legend_red); DeleteObject(legend_red);
        RECT red_text{client.right - 62, 9, client.right - 10, 31}; DrawTextW(dc, L"回撤", -1, &red_text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(dc, old_font);
        EndPaint(hwnd_, &ps);
    }
};

struct ResultPayload {
    bool ok = false;
    std::unique_ptr<BacktestRun> run;
    std::string error;
    bool quota_error = false;   // 次数不足/会员到期
    bool auth_error = false;    // 登录失效
    bool has_info = false;
    MemberInfo info;            // 本次回测后服务端返回的最新会员状态
};

class MainWindow {
public:
    MainWindow(HINSTANCE instance, BacktestService& service, MemberClient& member, MemberInfo info)
        : instance_(instance), service_(service), member_(member), info_(std::move(info)), chart_(instance), body_font_(make_font(14)),
          small_font_(make_font(12)), title_font_(make_font(22, FW_SEMIBOLD)),
          section_font_(make_font(15, FW_SEMIBOLD)), value_font_(make_font(20, FW_SEMIBOLD)),
          background_brush_(CreateSolidBrush(kBackground)), edit_brush_(CreateSolidBrush(kCard)),
          tile_brush_(CreateSolidBrush(kTile)) {}

    ~MainWindow() {
        for (auto font : {body_font_, small_font_, title_font_, section_font_, value_font_}) if (font) DeleteObject(font);
        if (background_brush_) DeleteObject(background_brush_);
        if (edit_brush_) DeleteObject(edit_brush_);
        if (tile_brush_) DeleteObject(tile_brush_);
    }

    int show() {
        WNDCLASSW wc{};
        wc.lpfnWndProc = &MainWindow::proc;
        wc.hInstance = instance_;
        wc.lpszClassName = L"ArbitrageTool.Main";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = background_brush_;
        wc.style = CS_HREDRAW | CS_VREDRAW;
        RegisterClassW(&wc);

        hwnd_ = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"套利回测工具 v2.0",
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1120, 820,
            nullptr, nullptr, instance_, this);
        if (!hwnd_) { MessageBoxW(nullptr, L"主窗口创建失败。", L"启动失败", MB_OK | MB_ICONERROR); return 1; }
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        SetForegroundWindow(hwnd_);
        UpdateWindow(hwnd_);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(hwnd_, &message)) { TranslateMessage(&message); DispatchMessageW(&message); }
        }
        return static_cast<int>(message.wParam);
    }

private:
    HINSTANCE instance_{};
    BacktestService& service_;
    MemberClient& member_;
    MemberInfo info_;
    HWND hwnd_{};
    HWND title_{};
    HWND main_label_{}, contract_label_{}, buffer_label_{}, exchange_label_{}, start_label_{}, end_label_{};
    HWND main_{}, contract_{}, buffer_{}, exchange_{}, start_{}, end_{};
    std::array<HWND, 8> strategy_buttons_{};
    HWND description_{};
    HWND run_{}, export_{}, log_{}, status_{}, progress_{};
    HWND member_label_{}, copy_{}, renew_{};
    HWND kpi_heading_{}, log_heading_{};
    std::array<RECT, 4> kpi_tiles_{};
    RECT log_frame_{}, chart_frame_{};
    int strategy_group_split_ = 0;
    std::array<HWND, 4> kpi_names_{};
    std::array<HWND, 4> kpi_values_{};
    ChartView chart_;
    StrategyMode mode_ = StrategyMode::Bollinger;
    std::array<std::array<std::wstring, 4>, 8> parameter_values_{};
    std::array<bool, 8> parameters_seen_{};
    std::array<HWND, 3> parameter_labels_{};
    std::array<HWND, 3> parameter_edits_{};
    std::unique_ptr<BacktestRun> last_;
    bool running_ = false;
    std::chrono::steady_clock::time_point started_at_{};
    HFONT body_font_{}, small_font_{}, title_font_{}, section_font_{}, value_font_{};
    HBRUSH background_brush_{}, edit_brush_{};
    RECT config_card_{}, result_card_{};
    HBRUSH tile_brush_{};

    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd_ = hwnd;
        }
        return self ? self->handle(message, wp, lp) : DefWindowProcW(hwnd, message, wp, lp);
    }

    HWND control(const wchar_t* class_name, const wchar_t* text, DWORD style, int id = 0, DWORD ex_style = 0) {
        HWND control_hwnd = CreateWindowExW(ex_style, class_name, text, WS_CHILD | WS_VISIBLE | style,
            0, 0, 10, 10, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
        SendMessageW(control_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(body_font_), TRUE);
        return control_hwnd;
    }

    HWND label(const wchar_t* text, HFONT font = nullptr, DWORD style = SS_LEFT | SS_CENTERIMAGE) {
        HWND result = control(L"STATIC", text, style);
        if (font) SendMessageW(result, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return result;
    }

    static constexpr std::array<const wchar_t*, 8> kStrategyNames{
        L"BOLL", L"MACD", L"双均线", L"布林均值回归", L"海龟交易法", L"菲阿里四价", L"Dual Thrust", L"R-Breaker"};

    void create_controls() {
        title_ = label(L"套利回测工具", title_font_, SS_LEFT | SS_CENTERIMAGE);
        member_label_ = label(L"", small_font_, SS_RIGHT | SS_CENTERIMAGE);
        copy_ = control(L"BUTTON", L"复制邀请码", BS_OWNERDRAW | WS_TABSTOP, ID_COPY);
        renew_ = control(L"BUTTON", L"购买 / 续费", BS_OWNERDRAW | WS_TABSTOP, ID_RENEW);

        for (size_t i = 0; i < strategy_buttons_.size(); ++i)
            strategy_buttons_[i] = control(L"BUTTON", kStrategyNames[i], BS_OWNERDRAW | WS_TABSTOP,
                ID_STRATEGY_FIRST + static_cast<int>(i));

        main_label_ = label(L"品种代码", small_font_);
        contract_label_ = label(L"期货代码", small_font_);
        exchange_label_ = label(L"交易所（Tushare 备用）", small_font_);
        start_label_ = label(L"开始日期", small_font_);
        end_label_ = label(L"结束日期", small_font_);
        buffer_label_ = label(L"BOLL指标", small_font_);

        main_ = control(L"EDIT", L"RB", ES_AUTOHSCROLL | WS_TABSTOP, ID_MAIN, WS_EX_CLIENTEDGE);
        contract_ = control(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, ID_CONTRACT, WS_EX_CLIENTEDGE);
        exchange_ = control(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, ID_EXCHANGE);
        for (const wchar_t* name : {L"郑商所", L"上期所", L"大商所", L"中金所", L"上期能源", L"广期所"})
            SendMessageW(exchange_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
        SendMessageW(exchange_, CB_SETCURSEL, 1, 0);
        SendMessageW(exchange_, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), 24);

        SendMessageW(main_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"如 RB"));
        SendMessageW(contract_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"如 2601，留空 = 主连"));

        start_ = control(DATETIMEPICK_CLASSW, L"", DTS_SHORTDATEFORMAT | WS_TABSTOP, ID_START);
        end_ = control(DATETIMEPICK_CLASSW, L"", DTS_SHORTDATEFORMAT | WS_TABSTOP, ID_END);
        SendMessageW(start_, DTM_SETFORMATW, 0, reinterpret_cast<LPARAM>(const_cast<wchar_t*>(L"yyyy-MM-dd")));
        SendMessageW(end_, DTM_SETFORMATW, 0, reinterpret_cast<LPARAM>(const_cast<wchar_t*>(L"yyyy-MM-dd")));
        SYSTEMTIME start_time{2020, 1, 0, 1, 0, 0, 0, 0};
        SYSTEMTIME end_time{2020, 12, 0, 31, 0, 0, 0, 0};
        SendMessageW(start_, DTM_SETSYSTEMTIME, GDT_VALID, reinterpret_cast<LPARAM>(&start_time));
        SendMessageW(end_, DTM_SETSYSTEMTIME, GDT_VALID, reinterpret_cast<LPARAM>(&end_time));

        buffer_ = control(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, ID_BUFFER, WS_EX_CLIENTEDGE);
        for (size_t i = 0; i < parameter_edits_.size(); ++i) {
            parameter_labels_[i] = label(L"", small_font_);
            parameter_edits_[i] = control(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP,
                ID_PARAMETER_2 + static_cast<int>(i), WS_EX_CLIENTEDGE);
        }
        description_ = label(L"", small_font_, SS_LEFT);

        run_ = control(L"BUTTON", L"开始回测", BS_OWNERDRAW | WS_TABSTOP, ID_RUN);
        SendMessageW(run_, WM_SETFONT, reinterpret_cast<WPARAM>(section_font_), TRUE);

        kpi_heading_ = label(L"回测结果", section_font_);
        export_ = control(L"BUTTON", L"导出 CSV", BS_OWNERDRAW | WS_TABSTOP, ID_EXPORT);
        EnableWindow(export_, FALSE);
        const std::array<const wchar_t*, 4> names{L"累计盈亏", L"成交次数", L"胜率", L"最大回撤"};
        for (std::size_t i = 0; i < names.size(); ++i) {
            kpi_names_[i] = label(names[i], small_font_);
            kpi_values_[i] = label(L"--", value_font_, SS_LEFT | SS_CENTERIMAGE);
        }

        chart_.create(hwnd_);
        log_heading_ = label(L"交易明细", small_font_);
        log_ = control(L"EDIT", L"等待回测任务...", ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL, ID_LOG);
        SendMessageW(log_, WM_SETFONT, reinterpret_cast<WPARAM>(small_font_), TRUE);
        status_ = label(L"就绪。行情优先 akshare(新浪)，没有时用 Tushare。", small_font_);
        progress_ = control(PROGRESS_CLASSW, L"", PBS_MARQUEE, ID_PROGRESS);
        ShowWindow(progress_, SW_HIDE);

        std::vector<HWND> edits{main_, contract_, buffer_, exchange_, start_, end_, log_};
        edits.insert(edits.end(), parameter_edits_.begin(), parameter_edits_.end());
        for (HWND item : edits) SetWindowTheme(item, L"Explorer", nullptr);
        for (HWND item : {main_, contract_, buffer_, parameter_edits_[0], parameter_edits_[1], parameter_edits_[2]})
            SendMessageW(item, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(8, 8));
        SendMessageW(log_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(4, 4));
        set_mode(StrategyMode::Bollinger);
        update_member_bar();
    }

    void move(HWND control_hwnd, int x, int y, int width, int height) {
        SetWindowPos(control_hwnd, nullptr, x, y, std::max(1, width), std::max(1, height), SWP_NOZORDER | SWP_NOACTIVATE);
    }

    int text_width(HFONT font, const wchar_t* text) const {
        HDC dc = GetDC(hwnd_);
        const auto old = SelectObject(dc, font);
        SIZE size{};
        GetTextExtentPoint32W(dc, text, static_cast<int>(std::wcslen(text)), &size);
        SelectObject(dc, old);
        ReleaseDC(hwnd_, dc);
        return size.cx;
    }

    // 布局:顶栏 → 配置卡片(策略 / 行情 / 参数三行) → 结果卡片(指标 → 曲线 + 交易明细) → 状态栏
    void layout(int width, int height) {
        const int margin = 24;
        const int right_edge = width - margin;
        move(title_, margin, 14, 200, 36);
        move(renew_, right_edge - 104, 16, 104, 32);
        move(copy_, right_edge - 214, 16, 100, 32);
        move(member_label_, margin + 210, 14, std::max(100, right_edge - 230 - (margin + 210)), 36);

        config_card_ = RECT{margin, 62, width - margin, 298};
        const int left = config_card_.left + 20;
        const int right = config_card_.right - 20;

        // 第 1 行:策略分段按钮,原版与扩展两组
        int x = left;
        for (size_t i = 0; i < strategy_buttons_.size(); ++i) {
            if (i == 2) { strategy_group_split_ = x + 8; x += 17; }
            const int w = text_width(body_font_, kStrategyNames[i]) + 26;
            move(strategy_buttons_[i], x, 100, w, 34);
            x += w + 8;
        }

        // 第 2、3 行:五列网格,标签在上、输入框在下
        const int gap = 14;
        const int column = (right - left - gap * 4) / 5;
        const auto column_x = [&](int index) { return left + index * (column + gap); };
        const auto field = [&](HWND label_hwnd, HWND input, int index, int y) {
            move(label_hwnd, column_x(index), y, column, 20);
            move(input, column_x(index), y + 22, column, input == exchange_ ? 240 : 30);
        };
        field(main_label_, main_, 0, 158);
        field(contract_label_, contract_, 1, 158);
        field(exchange_label_, exchange_, 2, 158);
        field(start_label_, start_, 3, 158);
        field(end_label_, end_, 4, 158);

        const auto fields = parameter_fields(mode_);
        const std::array<HWND, 4> labels{buffer_label_, parameter_labels_[0], parameter_labels_[1], parameter_labels_[2]};
        const std::array<HWND, 4> inputs{buffer_, parameter_edits_[0], parameter_edits_[1], parameter_edits_[2]};
        int used = 0;
        for (size_t i = 0; i < inputs.size(); ++i) {
            if (!fields[i].label) continue;
            field(labels[i], inputs[i], used++, 230);
        }
        if (used < 4) {
            ShowWindow(description_, SW_SHOW);
            move(description_, column_x(used), 252, column_x(4) - gap - column_x(used), 34);
        } else ShowWindow(description_, SW_HIDE);
        move(run_, column_x(4), 250, column, 34);

        // 结果卡片
        result_card_ = RECT{margin, 312, width - margin, std::max(560, height - 52)};
        const int rl = result_card_.left + 20, rr = result_card_.right - 20;
        move(kpi_heading_, rl, 326, 200, 28);
        move(export_, rr - 104, 324, 104, 30);
        const int tile_gap = 12;
        const int tile_width = (rr - rl - tile_gap * 3) / 4;
        for (int i = 0; i < 4; ++i) {
            const int tx = rl + i * (tile_width + tile_gap);
            kpi_tiles_[static_cast<size_t>(i)] = RECT{tx, 364, tx + tile_width, 432};
            move(kpi_names_[static_cast<size_t>(i)], tx + 16, 372, tile_width - 32, 20);
            move(kpi_values_[static_cast<size_t>(i)], tx + 16, 394, tile_width - 32, 30);
        }

        const int body_top = 448, body_bottom = result_card_.bottom - 16;
        const int log_width = std::clamp((rr - rl) * 2 / 5, 280, 420);
        const int chart_right = rr - log_width - 16;
        chart_frame_ = RECT{rl, body_top, chart_right, body_bottom};
        move(chart_.hwnd(), rl + 6, body_top + 6, chart_right - rl - 12, body_bottom - body_top - 12);
        ShowWindow(chart_.hwnd(), SW_SHOW);
        log_frame_ = RECT{chart_right + 16, body_top, rr, body_bottom};
        move(log_heading_, log_frame_.left + 22, body_top + 16, log_width - 44, 24);
        move(log_, log_frame_.left + 16, body_top + 46, log_width - 24, body_bottom - body_top - 56);

        move(status_, margin + 4, height - 38, std::max(200, width - margin * 2 - 230), 24);
        move(progress_, width - margin - 200, height - 34, 200, 16);
        RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    void frame(HDC dc, const RECT& rect, COLORREF fill, COLORREF border, int radius) {
        auto brush = CreateSolidBrush(fill);
        auto pen = CreatePen(PS_SOLID, 1, border);
        const auto old_brush = SelectObject(dc, brush);
        const auto old_pen = SelectObject(dc, pen);
        RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
        SelectObject(dc, old_pen); SelectObject(dc, old_brush);
        DeleteObject(pen); DeleteObject(brush);
    }

    void draw_background(HDC dc) {
        RECT client{}; GetClientRect(hwnd_, &client);
        FillRect(dc, &client, background_brush_);
        rounded_card(dc, config_card_);
        rounded_card(dc, result_card_);

        SetBkMode(dc, TRANSPARENT);
        const auto old_font = SelectObject(dc, small_font_);
        SetTextColor(dc, kMuted);
        const int left = config_card_.left + 20;
        RECT original{left, 76, strategy_group_split_, 96};
        DrawTextW(dc, L"原版策略", -1, &original, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT extended{strategy_group_split_ + 9, 76, config_card_.right - 20, 96};
        DrawTextW(dc, L"扩展策略", -1, &extended, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        auto separator = CreatePen(PS_SOLID, 1, kBorder);
        const auto old_pen = SelectObject(dc, separator);
        MoveToEx(dc, strategy_group_split_, 102, nullptr); LineTo(dc, strategy_group_split_, 132);
        MoveToEx(dc, left, 148, nullptr); LineTo(dc, config_card_.right - 20, 148);
        MoveToEx(dc, left, 220, nullptr); LineTo(dc, config_card_.right - 20, 220);
        MoveToEx(dc, 24, client.bottom - 46, nullptr); LineTo(dc, client.right - 24, client.bottom - 46);
        SelectObject(dc, old_pen); DeleteObject(separator);

        for (const auto& tile : kpi_tiles_) frame(dc, tile, kTile, kTile, 10);
        frame(dc, chart_frame_, kCard, kBorder, 10);
        frame(dc, log_frame_, kCard, kBorder, 10);
        SelectObject(dc, old_font);
    }

    void draw_button(const DRAWITEMSTRUCT& item) {
        const bool pressed = (item.itemState & ODS_SELECTED) != 0;
        const bool disabled = (item.itemState & ODS_DISABLED) != 0;
        const bool focused = (item.itemState & ODS_FOCUS) != 0;
        const bool strategy = item.CtlID >= ID_STRATEGY_FIRST && item.CtlID < ID_STRATEGY_FIRST + 8;
        const bool selected = strategy && static_cast<int>(item.CtlID) - ID_STRATEGY_FIRST == static_cast<int>(mode_);
        const bool primary = item.CtlID == ID_RUN || item.CtlID == ID_RENEW || selected;
        const bool on_window = item.CtlID == ID_COPY || item.CtlID == ID_RENEW;

        // 圆角外侧先铺父窗口底色,避免出现灰色直角
        auto under = CreateSolidBrush(on_window ? kBackground : kCard);
        FillRect(item.hDC, &item.rcItem, under);
        DeleteObject(under);

        COLORREF fill_color = primary ? kPrimary : kCard;
        COLORREF border_color = primary ? kPrimary : kBorder;
        COLORREF text_color = primary ? RGB(255, 255, 255) : kText;
        if (strategy && !selected) { fill_color = kCard; text_color = kText; }
        if (pressed) fill_color = primary ? kPrimaryHover : kPrimarySoft;
        if (!primary && focused) border_color = kPrimary;
        if (disabled) { fill_color = RGB(240, 242, 245); text_color = RGB(160, 167, 177); border_color = RGB(226, 230, 235); }
        frame(item.hDC, item.rcItem, fill_color, border_color, strategy ? 34 : 10);

        wchar_t text[128]{}; GetWindowTextW(item.hwndItem, text, 128);
        SetBkMode(item.hDC, TRANSPARENT); SetTextColor(item.hDC, text_color);
        const auto old_font = SelectObject(item.hDC, item.CtlID == ID_RUN ? section_font_ : body_font_);
        RECT text_rect = item.rcItem;
        DrawTextW(item.hDC, text, -1, &text_rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(item.hDC, old_font);
    }

    void set_mode(StrategyMode mode) {
        auto& prior = parameter_values_[static_cast<size_t>(mode_)];
        if (parameters_seen_[static_cast<size_t>(mode_)]) {
            prior[0] = wide(text_utf8(buffer_));
            for (size_t i = 0; i < parameter_edits_.size(); ++i) prior[i + 1] = wide(text_utf8(parameter_edits_[i]));
        }
        mode_ = mode;
        const auto fields = parameter_fields(mode);
        auto& values = parameter_values_[static_cast<size_t>(mode)];
        if (!parameters_seen_[static_cast<size_t>(mode)]) {
            for (size_t i = 0; i < fields.size(); ++i) values[i] = fields[i].initial;
            parameters_seen_[static_cast<size_t>(mode)] = true;
        }
        set_text(buffer_, values[0]);
        set_text(buffer_label_, fields[0].label);
        for (size_t i = 0; i < parameter_edits_.size(); ++i) {
            const auto& field = fields[i + 1];
            set_text(parameter_labels_[i], field.label ? field.label : L"");
            set_text(parameter_edits_[i], values[i + 1]);
            ShowWindow(parameter_labels_[i], field.label ? SW_SHOW : SW_HIDE);
            ShowWindow(parameter_edits_[i], field.label ? SW_SHOW : SW_HIDE);
        }
        for (HWND button : strategy_buttons_) InvalidateRect(button, nullptr, TRUE);
        const wchar_t* description = L"";
        switch (mode) {
        case StrategyMode::Bollinger: description = L"BOLL：26 日布林带，按 BOLL.py 计算。指标留空为基础策略；填比例(如 0.02)则开仓后顺势再走该比例补一手。"; break;
        case StrategyMode::Macd: description = L"MACD：12 / 26 / 9，按 MACD.py 计算。指标留空为基础策略；填比例(如 0.02)则开仓后顺势再走该比例补一手。"; break;
        case StrategyMode::DualMovingAverage: description = L"快线上穿慢线做多、下穿做空；日线信号，次日开盘成交。"; break;
        case StrategyMode::BollingerReversion: description = L"跌破下轨做多、突破上轨做空，回到中轨平仓。"; break;
        case StrategyMode::Turtle: description = L"突破入场周期高低点入场，反向突破离场周期平仓。"; break;
        case StrategyMode::Fieri: description = L"突破昨日高低点入场，日盘收盘平仓。"; break;
        case StrategyMode::DualThrust: description = L"区间基于昨日行情。"; break;
        case StrategyMode::RBreaker: description = L"固定 5 分钟 K 线。"; break;
        }
        set_text(description_, description);
        set_text(status_, description);
        RECT client{};
        GetClientRect(hwnd_, &client);
        layout(client.right, client.bottom);
    }

    std::string date_value(HWND picker) const {
        SYSTEMTIME value{};
        SendMessageW(picker, DTM_GETSYSTEMTIME, 0, reinterpret_cast<LPARAM>(&value));
        char date[16]{};
        sprintf_s(date, "%04u%02u%02u", value.wYear, value.wMonth, value.wDay);
        return date;
    }

    Query query() const {
        Query result;
        result.mode = mode_;
        result.main_code = text_utf8(main_);
        result.contract_code = text_utf8(contract_);
        const bool legacy = mode_ == StrategyMode::Bollinger || mode_ == StrategyMode::Macd;
        if (legacy) result.buffer = text_utf8(buffer_);
        else {
            std::array<std::string, 4> values;
            values[0] = text_utf8(buffer_);
            for (size_t i = 0; i < parameter_edits_.size(); ++i) values[i + 1] = text_utf8(parameter_edits_[i]);
            result.parameters = parse_strategy_parameters(mode_, values);
        }
        result.start_date = date_value(start_);
        result.end_date = date_value(end_);
        result.exchange = text_utf8(exchange_);
        return result;
    }

    void update_member_bar() {
        std::wostringstream o;
        o << L"剩余 " << info_.remaining << L" 次";
        if (info_.member_expires_at > 0) o << L"  ·  会员至 " << wide(MemberClient::format_date(info_.member_expires_at));
        else if (info_.remaining > 0 && info_.earliest_expiry > 0) o << L"  ·  额度有效至 " << wide(MemberClient::format_date(info_.earliest_expiry));
        else o << L"  ·  非会员";
        if (!info_.invite_code.empty()) o << L"  ·  邀请码 " << wide(info_.invite_code);
        set_text(member_label_, o.str());
    }

    void refresh_member_async() {
        const MemberClient member = member_; const HWND target = hwnd_;
        std::thread([this, member, target] {
            const ApiResult me = member.me();
            post_ui(target, [this, me] {
                const MemberInfo fresh = MemberClient::parse_info(me);
                if (fresh.valid) { info_ = fresh; update_member_bar(); }
            });
        }).detach();
    }

    void show_renew_dialog() {
        std::wostringstream o;
        o << L"会员套餐:¥" << number(info_.price, 0) << L" / " << info_.plan_quota << L" 次 / 1 年\r\n"
          << L"续费后有效期从付款日起重新计算 1 年,剩余次数自动并入。\r\n\r\n"
          << (info_.payment_hint.empty() ? std::wstring(L"请联系管理员付款开通。") : wide(info_.payment_hint))
          << L"\r\n\r\n付款时请告知管理员你的注册手机号:" << wide(info_.phone)
          << L"\r\n管理员确认后,点击“确定”即可刷新状态。";
        MessageBoxW(hwnd_, o.str().c_str(), L"购买 / 续费", MB_OK | MB_ICONINFORMATION);
        refresh_member_async();
    }

    void copy_invite() {
        if (info_.invite_code.empty()) return;
        const std::wstring text = L"我在用「套利回测工具」,注册时填写我的邀请码 " + wide(info_.invite_code) + L" 即可。";
        if (!OpenClipboard(hwnd_)) return;
        EmptyClipboard();
        const SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
            if (void* ptr = GlobalLock(mem)) {
                std::memcpy(ptr, text.c_str(), bytes); GlobalUnlock(mem);
                if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
            } else GlobalFree(mem);
        }
        CloseClipboard();
        set_text(status_, L"邀请码已复制。好友注册成功后,你将获得 " + std::to_wstring(info_.reward_per_invite) + L" 次使用机会。");
    }

    void start_run() {
        if (running_) return;
        Query request;
        try { request = query(); }
        catch (const std::exception& error) {
            MessageBoxW(hwnd_, wide(error.what()).c_str(), L"参数有误", MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (request.main_code.empty()) {
            MessageBoxW(hwnd_, L"请填写品种代码，例如 RB。期货代码留空即回测主连。", L"参数不完整", MB_OK | MB_ICONINFORMATION);
            return;
        }
        running_ = true;
        started_at_ = std::chrono::steady_clock::now();
        EnableWindow(run_, FALSE); EnableWindow(export_, FALSE);
        ShowWindow(progress_, SW_SHOW); SendMessageW(progress_, PBM_SETMARQUEE, TRUE, 30);
        set_text(log_, L"正在连接行情数据源并执行回测...");
        set_text(status_, L"正在运行，请稍候...");

        const HWND target = hwnd_;
        BacktestService* service = &service_;
        const MemberClient member = member_;
        std::thread([target, service, request, member] {
            auto payload = std::make_unique<ResultPayload>();
            auto refresh_info = [&] {
                const MemberInfo fresh = MemberClient::parse_info(member.me());
                if (fresh.valid) { payload->info = fresh; payload->has_info = true; }
            };
            std::string run_token;
#ifndef ARBITRAGE_UI_PREVIEW
            // 先在服务端预扣 1 次;失败(次数不足/网络不通/登录失效)则不执行回测
            const ApiResult reserved = member.reserve();
            if (!reserved.ok) {
                payload->error = reserved.message;
                payload->quota_error = reserved.code == "no_quota";
                payload->auth_error = reserved.http_status == 401;
                if (!reserved.network_error) refresh_info();
                if (IsWindow(target)) PostMessageW(target, WM_BACKTEST_RESULT, 0, reinterpret_cast<LPARAM>(payload.release()));
                return;
            }
            run_token = json_string_value(reserved.data, "run_token");
#endif
            try {
                payload->run = std::make_unique<BacktestRun>(service->run(request));
                payload->ok = true;
            } catch (const std::exception& error) {
                payload->error = error.what();
            }
#ifndef ARBITRAGE_UI_PREVIEW
            member.finish(run_token, payload->ok);   // 成功→确认扣除;失败→退还
            refresh_info();
#endif
            if (IsWindow(target)) PostMessageW(target, WM_BACKTEST_RESULT, 0, reinterpret_cast<LPARAM>(payload.release()));
        }).detach();
    }

    std::wstring build_log(const BacktestRun& run) const {
        std::wostringstream out;
        out << L"数据源: " << wide(run.result.provider) << L"    样本数: " << run.result.rows.size() << L"\r\n";
        if (!run.result.message.empty()) out << wide(run.result.message) << L"\r\n";
        if (!run.result.data_notice.empty()) out << wide(run.result.data_notice) << L"\r\n";
        out << L"------------------------------------------------------------\r\n";
        std::size_t events = 0;
        for (const auto& row : run.result.rows) {
            if (row.buy == 0 && row.sell == 0 && row.profit == 0 && row.note.empty()) continue;
            out << wide(row.date) << L"  ";
            if (row.buy != 0) out << L"买入 @ " << number(row.buy) << L"  ";
            if (row.sell != 0) out << L"卖出 @ " << number(row.sell) << L"  ";
            if (row.profit != 0) out << L"盈亏 " << (row.profit > 0 ? L"+" : L"") << number(row.profit) << L"  ";
            if (!row.note.empty()) out << L"[" << wide(row.note) << L"]";
            out << L"\r\n";
            ++events;
        }
        if (events == 0) out << L"区间内没有产生完整交易。\r\n";
        return out.str();
    }

    void finish_run(ResultPayload* raw_payload) {
        std::unique_ptr<ResultPayload> payload(raw_payload);
        running_ = false;
        SendMessageW(progress_, PBM_SETMARQUEE, FALSE, 0); ShowWindow(progress_, SW_HIDE);
        EnableWindow(run_, TRUE);
        if (payload->has_info) { info_ = payload->info; update_member_bar(); }
        if (payload->auth_error) {
            set_text(status_, L"登录已失效,请重新启动程序并登录。");
            MessageBoxW(hwnd_, L"登录已失效(可能在其他设备登录或被管理员重置),请重新启动程序并登录。", L"需要重新登录", MB_OK | MB_ICONWARNING);
            return;
        }
        if (payload->quota_error) {
            set_text(log_, L"剩余次数不足或会员已到期,无法开始回测。");
            set_text(status_, L"剩余次数不足,请购买/续费。");
            show_renew_dialog();
            return;
        }
        if (!payload->ok || !payload->run) {
            set_text(log_, wide(payload->error));
            set_text(status_, L"执行失败，请检查数据源、代码和网络配置。");
            MessageBoxW(hwnd_, wide(payload->error).c_str(), L"回测失败", MB_OK | MB_ICONERROR);
            return;
        }

        last_ = std::move(payload->run);
        EnableWindow(export_, TRUE);
        const auto& analytics = last_->analytics;
        set_text(kpi_values_[0], number(analytics.total_profit));
        set_text(kpi_values_[1], std::to_wstring(analytics.trade_count));
        set_text(kpi_values_[2], number(analytics.win_rate * 100.0, 1) + L"%");
        set_text(kpi_values_[3], number(analytics.max_drawdown));
        chart_.set_data(*last_);
        set_text(log_, build_log(*last_));

        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started_at_).count();
        std::wostringstream status;
        status << L"回测完成 · " << wide(last_->result.provider) << L" · " << last_->result.rows.size()
               << L" 条数据 · 耗时 " << std::fixed << std::setprecision(1) << elapsed << L"s";
        if (last_->result.limited_data) status << L" · 部分时间范围无数据，详见日志";
        set_text(status_, status.str());
    }

    void export_result() {
        if (!last_) { MessageBoxW(hwnd_, L"请先完成一次回测。", L"提示", MB_OK | MB_ICONINFORMATION); return; }
        IFileSaveDialog* dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return;
        COMDLG_FILTERSPEC filter[] = {{L"CSV 文件", L"*.csv"}};
        dialog->SetFileTypes(1, filter); dialog->SetDefaultExtension(L"csv"); dialog->SetFileName(L"backtest_result.csv");
        if (SUCCEEDED(dialog->Show(hwnd_))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item))) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                    std::string error;
                    if (!service_.export_csv_file(narrow(path), last_->result, error))
                        MessageBoxW(hwnd_, wide(error).c_str(), L"导出失败", MB_OK | MB_ICONERROR);
                    else set_text(status_, L"CSV 已导出。");
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dialog->Release();
    }

    LRESULT handle(UINT message, WPARAM wp, LPARAM lp) {
        switch (message) {
        case WM_CREATE: create_controls(); return 0;
        case WM_SIZE: layout(LOWORD(lp), HIWORD(lp)); return 0;
        case WM_GETMINMAXINFO: {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lp);
            limits->ptMinTrackSize = POINT{900, 700}; return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{}; HDC dc = BeginPaint(hwnd_, &ps); draw_background(dc); EndPaint(hwnd_, &ps); return 0;
        }
        case WM_DRAWITEM: draw_button(*reinterpret_cast<DRAWITEMSTRUCT*>(lp)); return TRUE;
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wp);
            const HWND control_hwnd = reinterpret_cast<HWND>(lp);
            const bool on_window_background = control_hwnd == title_ || control_hwnd == status_ || control_hwnd == member_label_;
            const bool on_tile = std::find(kpi_names_.begin(), kpi_names_.end(), control_hwnd) != kpi_names_.end() ||
                                 std::find(kpi_values_.begin(), kpi_values_.end(), control_hwnd) != kpi_values_.end();
            const bool muted = control_hwnd == status_ || control_hwnd == member_label_ || control_hwnd == description_ ||
                std::find(kpi_names_.begin(), kpi_names_.end(), control_hwnd) != kpi_names_.end() ||
                control_hwnd == main_label_ || control_hwnd == contract_label_ || control_hwnd == exchange_label_ ||
                control_hwnd == start_label_ || control_hwnd == end_label_ || control_hwnd == buffer_label_ ||
                std::find(parameter_labels_.begin(), parameter_labels_.end(), control_hwnd) != parameter_labels_.end();
            COLORREF text = muted ? kMuted : kText;
            if (control_hwnd == kpi_values_[0] && last_) {
                const double total = last_->analytics.total_profit;
                text = total > 0 ? kPositive : (total < 0 ? kNegative : kText);
            }
            if (control_hwnd == kpi_values_[3] && last_ && last_->analytics.max_drawdown != 0) text = kNegative;
            const COLORREF back = on_window_background ? kBackground : (on_tile ? kTile : kCard);
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, back);
            SetTextColor(dc, text);
            return reinterpret_cast<LRESULT>(on_window_background ? background_brush_ : (on_tile ? tile_brush_ : edit_brush_));
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wp); SetBkColor(dc, kCard); SetTextColor(dc, kText);
            return reinterpret_cast<LRESULT>(edit_brush_);
        }
        case WM_COMMAND:
            if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) >= ID_STRATEGY_FIRST && LOWORD(wp) < ID_STRATEGY_FIRST + 8) {
                if (!running_) set_mode(static_cast<StrategyMode>(LOWORD(wp) - ID_STRATEGY_FIRST));
                return 0;
            }
            if (HIWORD(wp) == BN_CLICKED) {
                switch (LOWORD(wp)) {
                case ID_RUN: start_run(); return 0;
                case ID_EXPORT: export_result(); return 0;
                case ID_COPY: copy_invite(); return 0;
                case ID_RENEW: show_renew_dialog(); return 0;
                default: break;
                }
            }
            break;
        case WM_UI_CALL: run_ui_call(lp); return 0;
        case WM_BACKTEST_RESULT: finish_run(reinterpret_cast<ResultPayload*>(lp)); return 0;
        case WM_CLOSE:
            if (running_) { MessageBoxW(hwnd_, L"回测仍在运行，请等待任务完成后再关闭。", L"任务进行中", MB_OK | MB_ICONINFORMATION); return 0; }
            DestroyWindow(hwnd_); return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: break;
        }
        return DefWindowProcW(hwnd_, message, wp, lp);
    }
};

// ===================== 登录 / 注册窗口 =====================
// 左侧:GDI 双缓冲绘制的动态 K 线面板(30fps);右侧:纯色表单区(避免控件叠在动画上闪烁)。
constexpr COLORREF kWhite = RGB(255, 255, 255);
enum : int { LID_TAB_LOGIN = 11, LID_TAB_REG, LID_SUBMIT, LID_SEND };

double hash01(long long n) {
    unsigned long long x = static_cast<unsigned long long>(n) * 0x9E3779B97F4A7C15ULL;
    x ^= x >> 29; x *= 0xBF58476D1CE4E5B9ULL; x ^= x >> 32;
    return static_cast<double>(x & 0xFFFFFF) / static_cast<double>(0x1000000);
}
double base_price(double i) { return 0.5 + 0.22 * std::sin(i * 0.17) + 0.12 * std::sin(i * 0.053 + 1.3); }
double candle_price(long long i) { return base_price(static_cast<double>(i)) + (hash01(i) - 0.5) * 0.12; }

COLORREF mix(COLORREF a, COLORREF b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return RGB(static_cast<int>(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t),
               static_cast<int>(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
               static_cast<int>(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
}
double ease_out(double p) { p = std::clamp(p, 0.0, 1.0); return 1.0 - std::pow(1.0 - p, 3.0); }

struct HeroState { DWORD started = 0; HFONT big{}, mid{}, small_font{}, num{}; };

void paint_hero(HDC target, HWND hwnd, const HeroState& hs) {
    RECT rc{}; GetClientRect(hwnd, &rc);
    const int W = rc.right, H = rc.bottom;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, W, H);
    HGDIOBJ old_bmp = SelectObject(dc, bmp);
    const double t = static_cast<double>(GetTickCount() - hs.started) / 1000.0;

    // 渐变背景
    const COLORREF top = RGB(7, 18, 37), bottom = RGB(14, 52, 104);
    for (int y = 0; y < H; y += 2) {
        SetDCBrushColor(dc, mix(top, bottom, static_cast<double>(y) / H));
        RECT strip{0, y, W, y + 2}; FillRect(dc, &strip, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    // 网格
    HPEN grid = CreatePen(PS_SOLID, 1, RGB(20, 42, 76)); HGDIOBJ old_pen = SelectObject(dc, grid);
    for (int y = 60; y < H; y += 60) { MoveToEx(dc, 0, y, nullptr); LineTo(dc, W, y); }
    SelectObject(dc, old_pen); DeleteObject(grid);

    // 滚动 K 线
    const double step = 24.0, scroll = t * 28.0;
    const long long first = static_cast<long long>(std::floor(scroll / step));
    const double offset = std::fmod(scroll, step);
    auto py = [&](double v) { return static_cast<int>(H * 0.88 - v * H * 0.45); };
    HPEN up_pen = CreatePen(PS_SOLID, 1, RGB(30, 120, 118)), down_pen = CreatePen(PS_SOLID, 1, RGB(130, 60, 76));
    HBRUSH up_brush = CreateSolidBrush(RGB(26, 104, 104)), down_brush = CreateSolidBrush(RGB(112, 52, 68));
    const int count = static_cast<int>(W / step) + 3;
    for (int k = -1; k < count; ++k) {
        const long long idx = first + k;
        const double x = k * step - offset + step / 2;
        const double o = candle_price(idx), c = candle_price(idx + 1);
        const double hi = std::max(o, c) + hash01(idx * 7 + 1) * 0.05, lo = std::min(o, c) - hash01(idx * 7 + 2) * 0.05;
        const bool up = c >= o;
        SelectObject(dc, up ? up_pen : down_pen);
        MoveToEx(dc, static_cast<int>(x), py(hi), nullptr); LineTo(dc, static_cast<int>(x), py(lo));
        RECT body{static_cast<LONG>(x) - 6, py(std::max(o, c)), static_cast<LONG>(x) + 6, py(std::min(o, c)) + 1};
        if (body.bottom - body.top < 2) body.bottom = body.top + 2;
        FillRect(dc, &body, up ? up_brush : down_brush);
    }
    SelectObject(dc, old_pen);
    DeleteObject(up_pen); DeleteObject(down_pen); DeleteObject(up_brush); DeleteObject(down_brush);

    // 发光均线(粗线打底 + 细亮线)
    std::vector<POINT> line;
    for (int x = 0; x <= W; x += 6) line.push_back(POINT{x, py(base_price((x + scroll) / step))});
    HPEN glow = CreatePen(PS_SOLID, 6, RGB(22, 62, 118)), core = CreatePen(PS_SOLID, 2, RGB(110, 185, 255));
    SelectObject(dc, glow); Polyline(dc, line.data(), static_cast<int>(line.size()));
    SelectObject(dc, core); Polyline(dc, line.data(), static_cast<int>(line.size()));
    SelectObject(dc, old_pen); DeleteObject(glow); DeleteObject(core);

    // 文案(依次淡入)+ 数字滚动
    SetBkMode(dc, TRANSPARENT);
    const COLORREF fade_to = RGB(10, 30, 60);
    auto text_at = [&](const wchar_t* s, HFONT font, COLORREF color, int x, int y, double delay) {
        const double p = ease_out((t - delay) / 0.7);
        if (p <= 0) return;
        SelectObject(dc, font); SetTextColor(dc, mix(fade_to, color, p));
        TextOutW(dc, x, y + static_cast<int>((1.0 - p) * 16), s, static_cast<int>(wcslen(s)));
    };
    text_at(L"套利回测工具", hs.big, RGB(255, 255, 255), 40, 64, 0.1);
    text_at(L"布林带 / MACD 策略一键回测", hs.mid, RGB(168, 190, 220), 42, 128, 0.35);
    text_at(L"收益曲线 · 回撤指标 · 即时呈现", hs.mid, RGB(168, 190, 220), 42, 156, 0.5);
    struct Stat { int target; const wchar_t* unit; int x; };
    const Stat stats[] = {{100, L"次 / 年额度", 42}, {5, L"次 邀请奖励", 160}, {365, L"天 全年有效", 262}};
    for (const auto& s : stats) {
        const double p = ease_out((t - 0.7) / 1.3);
        const std::wstring n = std::to_wstring(static_cast<int>(std::round(s.target * p)));
        if (t > 0.7) {
            SelectObject(dc, hs.num); SetTextColor(dc, RGB(120, 190, 255)); TextOutW(dc, s.x, 212, n.c_str(), static_cast<int>(n.size()));
            SelectObject(dc, hs.small_font); SetTextColor(dc, RGB(140, 162, 194)); TextOutW(dc, s.x, 250, s.unit, static_cast<int>(wcslen(s.unit)));
        }
    }

    BitBlt(target, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_bmp); DeleteObject(bmp); DeleteDC(dc);
}

LRESULT CALLBACK hero_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    auto* hs = reinterpret_cast<HeroState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (message) {
    case WM_NCCREATE:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        return TRUE;
    case WM_CREATE: SetTimer(hwnd, 1, 33, nullptr); return 0;
    case WM_TIMER: InvalidateRect(hwnd, nullptr, FALSE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_DESTROY: KillTimer(hwnd, 1); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{}; HDC dc = BeginPaint(hwnd, &ps);
        if (hs) paint_hero(dc, hwnd, *hs);
        EndPaint(hwnd, &ps); return 0;
    }
    default: break;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}

struct LoginState {
    HINSTANCE instance{}; HWND window{}, hero{};
    HWND phone{}, password{}, code{}, invite{}, tab_login{}, tab_reg{}, submit{}, send{}, message{}, hint{}, subtitle{};
    HFONT font{}, title_font{}, small_font{}, tab_font{}; HBRUSH brush{};
    MemberClient* client{}; MemberInfo* info{};
    HeroState hero_state;
    bool register_mode = false, busy = false, finished = false, success = false, message_error = false;
    int cooldown = 0;
};

std::string json_string(const Json& value, const char* key) {
    if (!value.is_object()) return {};
    const auto& map = value.as_object(); const auto it = map.find(key);
    return it != map.end() && it->second.is_string() ? it->second.as_string() : std::string();
}

bool valid_phone(const std::string& p) {
    if (p.size() != 11 || p[0] != '1') return false;
    return std::all_of(p.begin(), p.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}

void set_message(LoginState& s, const std::wstring& text, bool error) {
    s.message_error = error; set_text(s.message, text);
    InvalidateRect(s.message, nullptr, TRUE);
}

void layout_form(LoginState& s) {
    const bool reg = s.register_mode;
    ShowWindow(s.code, reg ? SW_SHOW : SW_HIDE); ShowWindow(s.send, reg ? SW_SHOW : SW_HIDE); ShowWindow(s.invite, reg ? SW_SHOW : SW_HIDE);
    const int y = reg ? 392 : 292;
    SetWindowPos(s.submit, nullptr, 450, y, 360, 46, SWP_NOZORDER);
    SetWindowPos(s.message, nullptr, 450, y + 56, 360, 44, SWP_NOZORDER);
    set_text(s.submit, s.busy ? L"请稍候…" : (reg ? L"注  册" : L"登  录"));
    set_text(s.hint, reg ? L"注册即表示同意用户协议;被邀请人注册成功后,邀请人获得 +5 次使用机会"
                         : L"忘记密码或需要开通会员?请联系管理员");
    set_text(s.subtitle, reg ? L"使用手机号验证,创建新账号" : L"使用手机号登录你的账号");
    InvalidateRect(s.tab_login, nullptr, TRUE); InvalidateRect(s.tab_reg, nullptr, TRUE);
}

void set_login_mode(LoginState& s, bool reg) {
    if (s.busy) return;
    s.register_mode = reg; set_message(s, L"", false); layout_form(s);
    SetFocus(s.phone);
}

void do_send_code(LoginState& s) {
    if (s.busy || s.cooldown > 0) return;
    const std::string phone = text_utf8(s.phone);
    if (!valid_phone(phone)) { set_message(s, L"请输入正确的 11 位手机号", true); SetFocus(s.phone); return; }
    EnableWindow(s.send, FALSE); set_message(s, L"正在发送验证码…", false);
    const MemberClient client = *s.client; const HWND window = s.window; LoginState* state = &s;
    std::thread([=] {
        const ApiResult result = client.send_code(phone, "register");
        post_ui(window, [state, result] {
            if (result.ok) {
                state->cooldown = 60; SetTimer(state->window, 2, 1000, nullptr);
                set_text(state->send, L"重新获取(60s)");
                set_message(*state, L"验证码已发送,5 分钟内有效", false);
            } else {
                EnableWindow(state->send, TRUE); set_message(*state, wide(result.message), true);
            }
        });
    }).detach();
}

void on_auth_done(LoginState& s, const ApiResult& auth, const ApiResult& me, const std::string& token) {
    s.busy = false; EnableWindow(s.submit, TRUE); layout_form(s);
    if (!auth.ok) { set_message(s, wide(auth.message), true); return; }
    const MemberInfo info = MemberClient::parse_info(me);
    if (!info.valid) { set_message(s, L"登录成功,但读取会员信息失败:" + wide(me.message), true); return; }
    s.client->set_token(token); *s.info = info; s.success = true; s.finished = true;
    DestroyWindow(s.window);
}

void do_submit(LoginState& s) {
    if (s.busy) return;
    const bool reg = s.register_mode;
    const std::string phone = text_utf8(s.phone), password = text_utf8(s.password), code = text_utf8(s.code), invite = text_utf8(s.invite);
    if (!valid_phone(phone)) { set_message(s, L"请输入正确的 11 位手机号", true); SetFocus(s.phone); return; }
    if (password.size() < 6) { set_message(s, L"密码至少 6 位", true); SetFocus(s.password); return; }
    if (password.size() > 64) { set_message(s, L"密码最长 64 位", true); SetFocus(s.password); return; }
    if (reg && code.size() != 6) { set_message(s, L"请输入 6 位短信验证码", true); SetFocus(s.code); return; }
    s.busy = true; EnableWindow(s.submit, FALSE); set_message(s, L"", false); layout_form(s);
    MemberClient client = *s.client; const HWND window = s.window; LoginState* state = &s;
    std::thread([=]() mutable {
        const ApiResult auth = reg ? client.register_user(phone, code, password, invite) : client.login(phone, password);
        ApiResult me; std::string token;
        if (auth.ok) { token = json_string(auth.data, "token"); client.set_token(token); me = client.me(); }
        post_ui(window, [state, auth, me, token] { on_auth_done(*state, auth, me, token); });
    }).detach();
}

LRESULT CALLBACK login_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    auto* state = reinterpret_cast<LoginState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        state = static_cast<LoginState*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state)); state->window = hwnd;
    }
    if (!state) return DefWindowProcW(hwnd, message, wp, lp);
    switch (message) {
    case WM_UI_CALL: run_ui_call(lp); return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wp); const HWND control = reinterpret_cast<HWND>(lp);
        SetBkMode(dc, OPAQUE); SetBkColor(dc, kWhite);
        if (control == state->message) SetTextColor(dc, state->message_error ? kNegative : kPositive);
        else if (control == state->hint || control == state->subtitle) SetTextColor(dc, kMuted);
        else SetTextColor(dc, kText);
        return reinterpret_cast<LRESULT>(state->brush);
    }
    case WM_DRAWITEM: {
        const auto* d = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        const bool disabled = (d->itemState & ODS_DISABLED) != 0, pressed = (d->itemState & ODS_SELECTED) != 0;
        wchar_t text[64]{}; GetWindowTextW(d->hwndItem, text, 64);
        SetBkMode(d->hDC, TRANSPARENT);
        if (d->CtlID == LID_TAB_LOGIN || d->CtlID == LID_TAB_REG) {
            const bool selected = (d->CtlID == LID_TAB_REG) == state->register_mode;
            FillRect(d->hDC, &d->rcItem, state->brush);
            RECT line{d->rcItem.left, d->rcItem.bottom - (selected ? 3 : 1), d->rcItem.right, d->rcItem.bottom};
            HBRUSH b = CreateSolidBrush(selected ? kPrimary : kBorder); FillRect(d->hDC, &line, b); DeleteObject(b);
            SelectObject(d->hDC, state->tab_font); SetTextColor(d->hDC, selected ? kPrimary : kMuted);
            RECT r = d->rcItem; DrawTextW(d->hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            const bool solid = d->CtlID == LID_SUBMIT;
            COLORREF fill = solid ? (pressed ? kPrimaryHover : kPrimary) : kPrimarySoft;
            COLORREF color = solid ? kWhite : kPrimary;
            if (disabled) { fill = RGB(231, 235, 240); color = RGB(150, 158, 169); }
            FillRect(d->hDC, &d->rcItem, state->brush);
            HBRUSH b = CreateSolidBrush(fill); HPEN p = CreatePen(PS_SOLID, 1, disabled ? RGB(218, 223, 230) : (solid ? kPrimary : kPrimarySoft));
            HGDIOBJ ob = SelectObject(d->hDC, b), op = SelectObject(d->hDC, p);
            RoundRect(d->hDC, d->rcItem.left, d->rcItem.top, d->rcItem.right, d->rcItem.bottom, 10, 10);
            SelectObject(d->hDC, ob); SelectObject(d->hDC, op); DeleteObject(b); DeleteObject(p);
            SelectObject(d->hDC, state->font); SetTextColor(d->hDC, color);
            RECT r = d->rcItem; DrawTextW(d->hDC, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        return TRUE;
    }
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED) {
            switch (LOWORD(wp)) {
            case LID_TAB_LOGIN: set_login_mode(*state, false); return 0;
            case LID_TAB_REG: set_login_mode(*state, true); return 0;
            case LID_SUBMIT: do_submit(*state); return 0;
            case LID_SEND: do_send_code(*state); return 0;
            default: break;
            }
        }
        break;
    case WM_TIMER:
        if (wp == 2) {
            if (--state->cooldown <= 0) {
                state->cooldown = 0; KillTimer(hwnd, 2); set_text(state->send, L"获取验证码"); EnableWindow(state->send, TRUE);
            } else set_text(state->send, L"重新获取(" + std::to_wstring(state->cooldown) + L"s)");
            return 0;
        }
        break;
    case WM_CLOSE: state->finished = true; DestroyWindow(hwnd); return 0;
    default: break;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}

bool login(HINSTANCE instance, MemberClient& client, MemberInfo& info) {
    LoginState state; state.instance = instance; state.client = &client; state.info = &info;
    state.font = make_font(14); state.tab_font = make_font(15, FW_SEMIBOLD); state.title_font = make_font(26, FW_SEMIBOLD); state.small_font = make_font(12);
    state.brush = CreateSolidBrush(kWhite);
    state.hero_state.big = make_font(40, FW_SEMIBOLD); state.hero_state.mid = make_font(16);
    state.hero_state.small_font = make_font(12); state.hero_state.num = make_font(32, FW_SEMIBOLD);

    WNDCLASSW wc{}; wc.lpfnWndProc = login_proc; wc.hInstance = instance; wc.lpszClassName = L"ArbitrageTool.Login";
    wc.hbrBackground = state.brush; wc.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&wc);
    WNDCLASSW hero{}; hero.lpfnWndProc = hero_proc; hero.hInstance = instance; hero.lpszClassName = L"ArbitrageTool.Hero";
    hero.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&hero);

    const DWORD style = WS_CAPTION | WS_SYSMENU; RECT frame{0, 0, 860, 540};
    AdjustWindowRectEx(&frame, style, FALSE, WS_EX_APPWINDOW);
    const int w = frame.right - frame.left, h = frame.bottom - frame.top;
    state.window = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"登录 - 套利回测工具", style,
        (GetSystemMetrics(SM_CXSCREEN) - w) / 2, (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, nullptr, nullptr, instance, &state);
    if (!state.window) return false;

    state.hero_state.started = GetTickCount();
    state.hero = CreateWindowExW(0, hero.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0, 400, 540, state.window, nullptr, instance, &state.hero_state);

    auto add = [&](const wchar_t* cls, const wchar_t* text, DWORD style_bits, int x, int y, int cw, int ch, int id, HFONT font) {
        const bool edit = cls == std::wstring(L"EDIT");
        HWND child = CreateWindowExW(edit ? WS_EX_CLIENTEDGE : 0, cls, text, WS_CHILD | WS_VISIBLE | style_bits,
            x, y, cw, ch, state.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE); return child;
    };
    auto edit = [&](const wchar_t* cue, DWORD extra, int x, int y, int cw, int limit) {
        HWND e = add(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP | extra, x, y, cw, 38, 0, state.font);
        SendMessageW(e, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
        SendMessageW(e, EM_SETLIMITTEXT, static_cast<WPARAM>(limit), 0);
        SendMessageW(e, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(10, 10));
        return e;
    };
    add(L"STATIC", L"欢迎使用", SS_LEFT, 450, 40, 360, 40, 0, state.title_font);
    state.subtitle = add(L"STATIC", L"", SS_LEFT, 450, 86, 360, 22, 0, state.font);
    state.tab_login = add(L"BUTTON", L"登录", BS_OWNERDRAW | WS_TABSTOP, 450, 124, 178, 38, LID_TAB_LOGIN, state.tab_font);
    state.tab_reg = add(L"BUTTON", L"注册", BS_OWNERDRAW | WS_TABSTOP, 632, 124, 178, 38, LID_TAB_REG, state.tab_font);
    state.phone = edit(L"手机号", 0, 450, 182, 360, 11);
    state.password = edit(L"密码(至少 6 位)", ES_PASSWORD, 450, 232, 360, 64);
    state.code = edit(L"短信验证码", 0, 450, 282, 228, 6);
    state.send = add(L"BUTTON", L"获取验证码", BS_OWNERDRAW | WS_TABSTOP, 686, 282, 124, 38, LID_SEND, state.font);
    state.invite = edit(L"邀请码(选填)", 0, 450, 332, 360, 8);
    state.submit = add(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 450, 292, 360, 46, LID_SUBMIT, state.tab_font);
    state.message = add(L"STATIC", L"", SS_LEFT, 450, 348, 360, 44, 0, state.font);
    state.hint = add(L"STATIC", L"", SS_LEFT, 450, 480, 360, 40, 0, state.small_font);
    layout_form(state);

    ShowWindow(state.window, SW_SHOWNORMAL); SetForegroundWindow(state.window); SetFocus(state.phone);
    MSG msg{};
    while (!state.finished && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
            (msg.hwnd == state.phone || msg.hwnd == state.password || msg.hwnd == state.code || msg.hwnd == state.invite)) {
            do_submit(state); continue;
        }
        if (!IsDialogMessageW(state.window, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    for (HFONT f : {state.font, state.tab_font, state.title_font, state.small_font, state.hero_state.big, state.hero_state.mid, state.hero_state.small_font, state.hero_state.num})
        if (f) DeleteObject(f);
    DeleteObject(state.brush);
    return state.success;
}
}  // namespace

int run_win32_ui(void* instance, BacktestService& service) {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_DATE_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);
    auto native_instance = static_cast<HINSTANCE>(instance);
    MemberClient member; MemberInfo info;
#ifndef ARBITRAGE_UI_PREVIEW
    if (!login(native_instance, member, info)) return 0;
#else
    info.valid = true; info.remaining = 100; info.invite_code = "PREVIEW"; info.member_expires_at = static_cast<double>(std::time(nullptr)) + 365.0 * 86400;
#endif
    MainWindow window(native_instance, service, member, info);
    return window.show();
}

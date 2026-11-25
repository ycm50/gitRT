// 状态视图：分支/领先落后 + 改动列表 + 行操作（《技术实现设计》§9 状态面板）
#include "gui.h"

#include <shellapi.h>

#include <algorithm>

namespace grt::gui {

const wchar_t* kStatusViewClass = L"GitRT.StatusView";

enum : int {
    IDC_SV_LIST = 600,
    IDC_SV_REFRESH,
    IDC_SV_STAGE,
    IDC_SV_UNSTAGE,
    IDC_SV_DISCARD,
    IDC_SV_DIFF,
    IDC_SV_OPEN,
};

namespace {

// 一行 = 一条 porcelain 条目。★ 三个按钮原先只记了绝对路径（SvState::rowPaths），
// 于是「暂存 / 取消暂存 / 撤销改动」只能对*路径*下手，语义天然是错的（实测三条都坏）：
//   · 只改了一半的文件（X=M、Y=M）点「暂存」→ 把工作区剩下的改动也一起 add 了；
//   · 未跟踪文件点「取消暂存」/「撤销改动」→ git 直接 "pathspec did not match"；
//   · 已暂存的删除点「撤销改动」→ 只恢复了工作区，暂存区里的 D 还在。
// 现在按条目类型分别组装**正确的**命令（组装逻辑在 core 的 BuildStatusRowCommand，可单测）。
struct SvRow {
    std::wstring path;        // 相对仓库根（git 原样给的字节，已转 UTF-16）
    std::wstring origPath;    // 仅重命名/复制（type 2）
    char         x = '.', y = '.';
    char         type = '1';  // '1' | '2' | 'u' | '?'
    bool IsUntracked() const { return type == '?'; }
    bool IsConflicted() const { return type == 'u'; }
    // 「暂存」对这条有内容可做吗？（未跟踪/冲突直接 add；其余看工作区侧是否干净）
    bool NeedsStage() const {
        if (IsUntracked() || IsConflicted()) return true;
        return y != '.' && y != ' ';
    }
    // 「取消暂存」对这条有内容可做吗？（只有索引侧与 HEAD 不同才有意义）
    bool HasStaged() const {
        if (IsUntracked()) return false;
        if (IsConflicted()) return true;
        return x != '.' && x != ' ';
    }
};

struct SvState {
    HWND branchLabel = nullptr, branchVal = nullptr, abLabel = nullptr, abVal = nullptr, sumLabel = nullptr;
    HWND list = nullptr, refreshBtn = nullptr, stageBtn = nullptr, unstageBtn = nullptr;
    HWND discardBtn = nullptr, diffBtn = nullptr, openBtn = nullptr;
    HWND hintLabel = nullptr;
    std::vector<SvRow> rows;
};

// 未出生分支（还没有 HEAD）下 git restore 会 fatal: could not resolve 'HEAD'。
bool RepoHasHead() { return !App().status.oid.empty(); }

// 一行 → 一条命令。真正的 argv 组装在 core（BuildStatusRowCommand），这里只负责把
// 列表里的行映射回 porcelain 条目 —— 这样三条命令的语义可以被单元测试盯着（见 core_tests）。
void AppendRowCommand(std::vector<std::vector<std::wstring>>* out, const SvRow& row,
                      StatusRowAction action) {
    StatusEntry e;
    e.type = row.type;
    e.x = row.x;
    e.y = row.y;
    e.path = WideToUtf8(row.path);
    e.origPath = WideToUtf8(row.origPath);
    std::vector<std::wstring> argv;
    if (BuildStatusRowCommand(e, action, RepoHasHead(), &argv)) out->push_back(std::move(argv));
}

void RunGitListAndRefresh(HWND view, const std::vector<std::vector<std::wstring>>& argvList) {
    if (App().gitExe.empty() || App().repoRoot.empty()) return;
    std::wstring firstErr;
    int bad = 0;
    for (const auto& argv : argvList) {
        const RunResult r = RunGitSync(App().gitExe, argv, App().repoRoot, 60000);
        if (r.exitCode != 0) {
            ++bad;
            GRT_LOGW("gui", "行操作失败 rc=" << r.exitCode << " err=" << Redact(W(r.err)));
            if (firstErr.empty()) firstErr = Trim(W(r.err));
        }
    }
    if (bad) {
        ::MessageBoxW(view, (Str(IDS_MSG_FAILED) + L"\r\n" + firstErr).c_str(),
                      Str(IDS_TITLE_MAIN).c_str(), MB_OK | MB_ICONWARNING);
    }
    RefreshRepoStatus(view);
}

// 只保留被选中、且该操作确实有意义的行
std::vector<SvRow> SelectedRows(SvState* st, bool needsStage, bool needsUnstage) {
    std::vector<SvRow> out;
    if (!st->list) return out;
    const int count = ::SendMessageW(st->list, LVM_GETITEMCOUNT, 0, 0);
    for (int i = 0; i < count; ++i) {
        if (!(::SendMessageW(st->list, LVM_GETITEMSTATE, i, LVIS_SELECTED) & LVIS_SELECTED)) continue;
        if (i >= static_cast<int>(st->rows.size())) continue;
        const SvRow& row = st->rows[i];
        if (needsStage && !row.NeedsStage()) continue;
        if (needsUnstage && !row.HasStaged()) continue;
        out.push_back(row);
    }
    return out;
}

std::vector<std::wstring> Selected(SvState* st) {
    std::vector<std::wstring> out;
    for (const auto& row : SelectedRows(st, false, false)) out.push_back(App().repoRoot + L"\\" + row.path);
    return out;
}

// 三个按钮的可用状态跟着**当前选区**走：
// 以前一律"列表有行就亮"，于是对未跟踪文件点「取消暂存」时按钮亮着、点下去却什么也不做，
// 用户无法判断是"没选中"还是"这条本来就没内容"。现在没有选区就看整表、有选区就看选中的那几行。
void UpdateRowButtons(SvState* st) {
    if (!st) return;
    int stageN = 0, unstageN = 0, rowN = 0;
    const auto sel = SelectedRows(st, false, false);
    const std::vector<SvRow>& scan = sel.empty() ? st->rows : sel;
    for (const auto& r : scan) {
        ++rowN;
        if (r.NeedsStage()) ++stageN;
        if (r.HasStaged()) ++unstageN;
    }
    ::EnableWindow(st->stageBtn, stageN > 0);
    ::EnableWindow(st->unstageBtn, unstageN > 0);
    ::EnableWindow(st->discardBtn, rowN > 0);
}

// 刷新前记下选中的路径、刷新后按路径还原：
// ★ 这是「点一次有效、再点就完全没反应」的另一半原因 —— 每次行操作结束后都会重读 status 并
//   重建列表，重建 = 选区清零；用户看到的却是同一行还在，于是第二次点按钮命中"没选中"这条
//   早退分支，静默 return，什么都发生不了（刷新按钮 / 自动 fetch 也会走到这里）。
std::vector<std::wstring> RememberSelection(const SvState* st) {
    std::vector<std::wstring> sel;
    if (!st->list) return sel;
    const int count = ::SendMessageW(st->list, LVM_GETITEMCOUNT, 0, 0);
    for (int i = 0; i < count; ++i) {
        if (!(::SendMessageW(st->list, LVM_GETITEMSTATE, i, LVIS_SELECTED) & LVIS_SELECTED)) continue;
        if (i < static_cast<int>(st->rows.size())) sel.push_back(st->rows[i].path);
    }
    return sel;
}

void RestoreSelection(SvState* st, const std::vector<std::wstring>& sel) {
    if (!st->list || sel.empty()) return;
    for (size_t i = 0; i < st->rows.size(); ++i) {
        for (const auto& p : sel) {
            if (st->rows[i].path != p) continue;
            LVITEMW it{};
            it.mask = LVIF_STATE;
            it.state = LVIS_SELECTED | LVIS_FOCUSED;
            it.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
            ::SendMessageW(st->list, LVM_SETITEMSTATE, static_cast<WPARAM>(i),
                           reinterpret_cast<LPARAM>(&it));
            break;
        }
    }
}

void RefreshList(HWND hwnd, SvState* st) {
    if (!st->list) return;
    const std::vector<std::wstring> keepSel = RememberSelection(st);
    ::SendMessageW(st->list, LVM_DELETEALLITEMS, 0, 0);
    st->rows.clear();
    const AppState& app = App();

    // 顶部摘要
    std::wstring branch = W(app.status.head);
    if (branch.empty()) branch = app.status.detached ? Str(IDS_MSG_DETACHED) : L"-";
    SetText(st->branchVal, branch);

    // 领先/落后：带上游名（"origin/main  +2 / -1"），没设上游就如实说
    std::wstring ab;
    if (app.status.upstream.empty()) {
        ab = Str(IDS_MSG_NO_UPSTREAM);
    } else {
        ab = W(app.status.upstream) + L"   ";
        if (app.status.ahead == 0 && app.status.behind == 0) {
            ab += Str(IDS_MSG_UP_TO_DATE);
        } else {
            ab += L"+" + std::to_wstring(app.status.ahead) + L" / -" + std::to_wstring(app.status.behind);
        }
    }
    SetText(st->abVal, ab);

    if (!app.statusLoaded) {
        SetText(st->sumLabel, app.lastError.empty() ? Str(IDS_MSG_LOADING) : app.lastError);
    } else if (app.status.IsClean()) {
        SetText(st->sumLabel, Str(IDS_MSG_CLEAN));
    } else {
        SetText(st->sumLabel,
                std::to_wstring(app.status.entries.size()) + L" " + Str(IDS_MSG_ENTRIES) +
                    L"   [" + Str(IDS_SUM_STAGED) + L" " + std::to_wstring(app.status.staged) + L"  " +
                    Str(IDS_SUM_MODIFIED) + L" " + std::to_wstring(app.status.modified) + L"  " +
                    Str(IDS_SUM_UNTRACKED) + L" " + std::to_wstring(app.status.untracked) + L"  " +
                    Str(IDS_SUM_CONFLICTED) + L" " + std::to_wstring(app.status.conflicted) + L"]");
    }

    int row = 0;
    for (const auto& e : app.status.entries) {
        LVITEMW item{};
        const std::wstring status = DescribeEntry(e);
        item.mask = LVIF_TEXT;
        item.iItem = row;
        item.iSubItem = 0;
        item.pszText = const_cast<LPWSTR>(status.c_str());
        const int idx = static_cast<int>(::SendMessageW(st->list, LVM_INSERTITEMW, 0,
                                                       reinterpret_cast<LPARAM>(&item)));
        std::wstring shown = W(e.path);
        if (!e.origPath.empty()) shown = W(e.origPath) + L" \u2192 " + shown;
        LVITEMW sub{};
        sub.mask = LVIF_TEXT;
        sub.iItem = idx;
        sub.iSubItem = 1;
        sub.pszText = const_cast<LPWSTR>(shown.c_str());
        ::SendMessageW(st->list, LVM_SETITEMW, 0, reinterpret_cast<LPARAM>(&sub));
        SvRow r;
        r.path = W(e.path);
        r.origPath = W(e.origPath);
        r.x = e.x;
        r.y = e.y;
        r.type = e.type;
        st->rows.push_back(std::move(r));
        ++row;
    }
    RestoreSelection(st, keepSel);
    UpdateRowButtons(st);
    ::EnableWindow(st->diffBtn, app.repoRoot.empty() ? FALSE : TRUE);
    ::EnableWindow(st->openBtn, row > 0);
    if (app.repoRoot.empty()) {
        SetText(st->hintLabel, Str(IDS_LABEL_NO_REPO_HINT));
    } else if (row == 0) {
        SetText(st->hintLabel, app.repoRoot);
    } else {
        // 列表里还没有任何选区时也要把话说明白：这三个按钮都要求"先选中一行"
        SetText(st->hintLabel, app.repoRoot + L"   \u00b7   " + Str(IDS_MSG_ROW_ACTION_HINT));
    }
}

LRESULT CALLBACK ViewProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<SvState*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE:
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(new SvState()));
            return TRUE;
        case WM_CREATE: {
            st->branchLabel = MakeChild(hwnd, WC_STATICW, Str(IDS_LABEL_BRANCH), WS_CHILD | WS_VISIBLE, 0, 0,
                                        Th().fontSmall);
            st->branchVal = MakeChild(hwnd, WC_STATICW, L"-", WS_CHILD | WS_VISIBLE, 0, 0, Th().fontBold);
            st->abLabel = MakeChild(hwnd, WC_STATICW, Str(IDS_LABEL_AHEAD_BEHIND), WS_CHILD | WS_VISIBLE,
                                    0, 0, Th().fontSmall);
            st->abVal = MakeChild(hwnd, WC_STATICW, L"-", WS_CHILD | WS_VISIBLE, 0, 0, Th().fontBold);
            st->sumLabel = MakeChild(hwnd, WC_STATICW, Str(IDS_MSG_LOADING), WS_CHILD | WS_VISIBLE, 0, 0,
                                     Th().fontUi);
            st->hintLabel = MakeChild(hwnd, WC_STATICW, L"", WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, 0, 0,
                                      Th().fontSmall);
            st->list = MakeChild(hwnd, WC_LISTVIEWW, L"",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL |
                                     LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                                 WS_EX_CLIENTEDGE, IDC_SV_LIST, Th().fontUi);
            ::SendMessageW(st->list, LVM_SETEXTENDEDLISTVIEWSTYLE,
                            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
            col.cx = Scale(120);
            col.iSubItem = 0;
            col.pszText = const_cast<LPWSTR>(Str(IDS_COL_STATUS).c_str());
            ::SendMessageW(st->list, LVM_INSERTCOLUMNW, 0, reinterpret_cast<LPARAM>(&col));
            col.cx = Scale(520);
            col.iSubItem = 1;
            col.pszText = const_cast<LPWSTR>(Str(IDS_COL_FILE).c_str());
            ::SendMessageW(st->list, LVM_INSERTCOLUMNW, 1, reinterpret_cast<LPARAM>(&col));

            st->refreshBtn = MakeChild(hwnd, WC_BUTTONW, Str(IDS_BTN_REFRESH), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                       0, IDC_SV_REFRESH, Th().fontUi);
            st->stageBtn = MakeChild(hwnd, WC_BUTTONW, Str(IDS_BTN_STAGE), WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0,
                                     IDC_SV_STAGE, Th().fontUi);
            st->unstageBtn = MakeChild(hwnd, WC_BUTTONW, Str(IDS_BTN_UNSTAGE), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                       0, IDC_SV_UNSTAGE, Th().fontUi);
            st->discardBtn = MakeChild(hwnd, WC_BUTTONW, Str(IDS_BTN_DISCARD), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                       0, IDC_SV_DISCARD, Th().fontUi);
            st->diffBtn = MakeChild(hwnd, WC_BUTTONW, Str(IDS_BTN_DIFF), WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0,
                                    IDC_SV_DIFF, Th().fontUi);
            st->openBtn = MakeChild(hwnd, WC_BUTTONW, Str(IDS_BTN_OPEN_FOLDER), WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                    0, IDC_SV_OPEN, Th().fontUi);
            ThemeApply(hwnd);
            RefreshList(hwnd, st);
            return 0;
        }
        case WM_SIZE: {
            if (!st) break;
            RECT rc{};
            ::GetClientRect(hwnd, &rc);
            const int pad = Scale(10), btnH = Scale(30);
            int y = pad;
            const int halfW = (rc.right - pad * 3) / 2;
            ::MoveWindow(st->branchLabel, pad, y, halfW, Scale(16), TRUE);
            ::MoveWindow(st->abLabel, pad * 2 + halfW, y, halfW, Scale(16), TRUE);
            y += Scale(17);
            ::MoveWindow(st->branchVal, pad, y, halfW, Scale(22), TRUE);
            ::MoveWindow(st->abVal, pad * 2 + halfW, y, halfW, Scale(22), TRUE);
            y += Scale(24);
            ::MoveWindow(st->sumLabel, pad, y, rc.right - pad * 2, Scale(20), TRUE);
            y += Scale(22);
            ::MoveWindow(st->hintLabel, pad, y, rc.right - pad * 2, Scale(18), TRUE);
            y += Scale(20);

            const int btnRow = rc.bottom - pad - btnH;
            const int listBottom = btnRow - Scale(8);
            ::MoveWindow(st->list, pad, y, rc.right - pad * 2, (std::max)(Scale(60), listBottom - y), TRUE);
            // 列宽自适应
            const int total = rc.right - pad * 2 - Scale(4);
            ::SendMessageW(st->list, LVM_SETCOLUMNWIDTH, 0, Scale(130));
            ::SendMessageW(st->list, LVM_SETCOLUMNWIDTH, 1, (std::max)(Scale(200), total - Scale(140)));

            int bx = pad;
            auto place = [&](HWND h, int w) {
                ::MoveWindow(h, bx, btnRow, w, btnH, TRUE);
                bx += w + Scale(6);
            };
            place(st->refreshBtn, Scale(80));
            place(st->stageBtn, Scale(80));
            place(st->unstageBtn, Scale(96));
            place(st->discardBtn, Scale(96));
            place(st->diffBtn, Scale(96));
            place(st->openBtn, Scale(140));
            return 0;
        }
        case WM_COMMAND: {
            switch (LOWORD(wp)) {
                case IDC_SV_REFRESH:
                    RefreshRepoStatus(hwnd);
                    return 0;
                // ★ 没有选中行时以前是 `return 0` —— 点了完全没反应、也不说为什么，
                //   这就是"三个按钮都无效"最直观的来源。现在明确告知该怎么做。
                case IDC_SV_STAGE: {
                    auto sel = SelectedRows(st, true, false);
                    if (sel.empty()) {
                        // 有行但都不需要暂存（比如选中的全是已暂存的）→ 如实说：这事已经做完了
                        if (!SelectedRows(st, false, false).empty()) {
                            SetText(st->hintLabel, Str(IDS_MSG_NOTHING_TO_STAGE));
                            return 0;
                        }
                        ::MessageBoxW(hwnd, Str(IDS_MSG_NEED_ROW_SELECTION).c_str(),
                                      Str(IDS_TITLE_MAIN).c_str(), MB_OK | MB_ICONINFORMATION);
                        return 0;
                    }
                    std::vector<std::vector<std::wstring>> cmds;
                    for (const auto& r : sel) AppendRowCommand(&cmds, r, StatusRowAction::Stage);
                    RunGitListAndRefresh(hwnd, cmds);
                    return 0;
                }
                case IDC_SV_UNSTAGE: {
                    auto sel = SelectedRows(st, false, true);
                    if (sel.empty()) {
                        if (!SelectedRows(st, false, false).empty()) {
                            SetText(st->hintLabel, Str(IDS_MSG_NOTHING_TO_UNSTAGE));
                            return 0;
                        }
                        ::MessageBoxW(hwnd, Str(IDS_MSG_NEED_ROW_SELECTION).c_str(),
                                      Str(IDS_TITLE_MAIN).c_str(), MB_OK | MB_ICONINFORMATION);
                        return 0;
                    }
                    std::vector<std::vector<std::wstring>> cmds;
                    for (const auto& r : sel) AppendRowCommand(&cmds, r, StatusRowAction::Unstage);
                    RunGitListAndRefresh(hwnd, cmds);
                    return 0;
                }
                case IDC_SV_DISCARD: {
                    auto sel = SelectedRows(st, false, false);
                    if (sel.empty()) {
                        ::MessageBoxW(hwnd, Str(IDS_MSG_NEED_ROW_SELECTION).c_str(),
                                      Str(IDS_TITLE_MAIN).c_str(), MB_OK | MB_ICONINFORMATION);
                        return 0;
                    }
                    // 选中里有未跟踪文件时，撤销 = 直接删掉它（不可恢复），单独说清楚
                    int untracked = 0;
                    for (const auto& r : sel)
                        if (r.IsUntracked()) ++untracked;
                    std::wstring msg = Str(IDS_BTN_DISCARD) + L"\r\n\r\n" +
                                       std::to_wstring(sel.size()) + L" " + Str(IDS_MSG_ENTRIES) +
                                       L"\r\n" + Str(IDS_MSG_DANGER_HINT);
                    if (untracked > 0)
                        msg += L"\r\n" + std::to_wstring(untracked) + L" " + Str(IDS_MSG_DISCARD_UNTRACKED);
                    if (::MessageBoxW(hwnd, msg.c_str(), Str(IDS_TITLE_MAIN).c_str(),
                                      MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                        return 0;
                    std::vector<std::vector<std::wstring>> cmds;
                    for (const auto& r : sel) AppendRowCommand(&cmds, r, StatusRowAction::Discard);
                    RunGitListAndRefresh(hwnd, cmds);
                    return 0;
                }
                case IDC_SV_DIFF: {
                    if (App().gitExe.empty() || App().repoRoot.empty()) return 0;
                    std::vector<std::wstring> argv{L"diff"};
                    auto paths = Selected(st);
                    if (!paths.empty()) {
                        argv.push_back(L"--");
                        argv.insert(argv.end(), paths.begin(), paths.end());
                    }
                    const RunResult r = RunGitSync(App().gitExe, argv, App().repoRoot, 30000);
                    std::wstring body = W(r.out);
                    if (body.empty()) body = r.exitCode == 0 ? Str(IDS_MSG_NO_CHANGES) : W(r.err);
                    ShowTextWindow(hwnd, IDS_TITLE_DIFF, App().repoRoot, body);
                    return 0;
                }
                case IDC_SV_OPEN: {
                    auto paths = Selected(st);
                    if (paths.empty()) return 0;
                    const std::wstring arg = L"/select,\"" + paths.front() + L"\"";
                    ::ShellExecuteW(hwnd, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
                    return 0;
                }
                default:
                    break;
            }
            break;
        }
        case WM_NOTIFY: {
            const auto* hdr = reinterpret_cast<NMHDR*>(lp);
            if (hdr && hdr->idFrom == IDC_SV_LIST && hdr->code == LVN_ITEMCHANGED) {
                // 选区一变就重算三个按钮的可用状态（见 UpdateRowButtons）
                UpdateRowButtons(st);
            }
            break;
        }
        case WM_GRT_STATUS_RELOAD:
            RefreshList(hwnd, st);
            return 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORBTN: {
            LRESULT res = 0;
            if (HandleCtlColor(msg, reinterpret_cast<HDC>(wp), reinterpret_cast<HWND>(lp), &res)) return res;
            break;
        }
        case WM_ERASEBKGND:
            if (Th().dark) {
                RECT rc{};
                ::GetClientRect(hwnd, &rc);
                ::FillRect(reinterpret_cast<HDC>(wp), &rc, Th().panelBrush);
                return 1;
            }
            break;
        case WM_NCDESTROY:
            delete st;
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
        default:
            break;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

HWND CreateStatusView(HWND parent) {
    static bool done = false;
    if (!done) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = ViewProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kStatusViewClass;
        ::RegisterClassExW(&wc);
        done = true;
    }
    return ::CreateWindowExW(0, kStatusViewClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 10, 10,
                             parent, nullptr, ::GetModuleHandleW(nullptr), nullptr);
}

void StatusViewRelayout(HWND view, int x, int y, int w, int h) {
    if (view) ::MoveWindow(view, x, y, w, h, TRUE);
}

void StatusViewReload(HWND view) {
    if (view) ::SendMessageW(view, WM_GRT_STATUS_RELOAD, 0, 0);
}

std::vector<std::wstring> StatusViewSelectedPaths(HWND view) {
    if (!view) return {};
    auto* st = reinterpret_cast<SvState*>(::GetWindowLongPtrW(view, GWLP_USERDATA));
    return st ? Selected(st) : std::vector<std::wstring>{};
}

}  // namespace grt::gui

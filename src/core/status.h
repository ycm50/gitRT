#pragma once
// ---------------------------------------------------------------------------
// git status --porcelain=v2 -z 解析（《技术实现设计》§7.6）
//
// 已用本机 git 2.53.0.windows.3 实测固化的三条规则：
//   ① header 行在 -z 模式下同样以 NUL 结尾（不是 LF）→ 可统一按 NUL 切分
//   ② type 2（重命名/复制）：path 之后紧跟一个额外的 NUL 分隔的 origPath
//      "2 R. N... ... R100 b.txt\0a.txt\0"
//   ③ header 是可选的：无 upstream 时没有 # branch.ab；无储藏时没有 # stash
//      → 缺行属于正常情况，绝不能因此判定解析失败
// ---------------------------------------------------------------------------

#include "core.h"

namespace grt {

// 状态面板列表行的三个操作（顺序与界面上的按钮一致）
enum class StatusRowAction { Stage, Unstage, Discard };

struct StatusEntry {
    char        x = '.', y = '.';   // X = 暂存侧, Y = 工作区侧
    char        type = '1';         // '1' | '2' | 'u' | '?'
    std::string path;               // UTF-8 原始字节
    std::string origPath;           // 仅 type 2
};

struct RepoStatus {
    bool        parsed = false;
    std::string oid;
    std::string head;        // 分支名；分离头指针时为 "(detached)"
    std::string upstream;
    int         ahead = 0;
    int         behind = 0;
    int         stashCount = 0;
    bool        detached = false;
    std::vector<StatusEntry> entries;

    int staged = 0, modified = 0, untracked = 0, conflicted = 0;

    void Recount();
    bool IsClean() const { return staged == 0 && modified == 0 && untracked == 0 && conflicted == 0; }
};

RepoStatus ParsePorcelainV2(std::string_view bytes);

// 行操作的 argv 构造（状态面板的三个按钮共用，且**可单测**）。
// 为什么放在 core：以前这三条命令是在 GUI 的 WM_COMMAND 里拼的，
// 拼错了没人能断言 —— 结果就是「按了没反应 / 按了做错事」全靠人肉发现。
//
// 语义（用真 git 实测过，见 docs/kb/03 的测试清单）：
//   stage   : git add -A -- :(literal)<path>   （未跟踪也走这条）
//   unstage : git restore --staged -- :(literal)<path>
//             没有 HEAD（未出生分支）时改走 git rm --cached -r -- <path>，否则 git 报
//             "could not resolve HEAD"
//   discard : 已跟踪 → git restore --source=HEAD --staged --worktree -- <path>
//             未跟踪   → git clean -f -d -- <path>（没有 HEAD 版本可比，只能删）
// 路径一律带 :(literal) 前缀：文件名里有 * [ ] ? 时裸路径会被 git 当通配符。
bool StatusRowNeedsStage(const StatusEntry& e);
bool StatusRowHasStaged(const StatusEntry& e);
// 该行能不能做这个操作；能则把 argv 写进 *argv 并返回 true。
bool BuildStatusRowCommand(const StatusEntry& e, StatusRowAction action, bool hasHead,
                          std::vector<std::wstring>* argv);

// 状态字符 → 简短中文/符号说明（供列表显示）
std::wstring DescribeEntry(const StatusEntry& e);

}  // namespace grt

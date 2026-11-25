# 更新记录（Changelog）

本文件记录**用户可感知的变化**（新增 / 修复 / 变更 / 移除）。
更早的历史没有逐条归档：工程层面的决策、实测偏差与验证证据在
[docs/技术实现设计.md](docs/技术实现设计.md) 的 §15/§16，产品决策在 [docs/产品设计.md](docs/产品设计.md)。

版本号规则：**最新 git tag + 0.0.1**（每节上限 9，进位；一个 tag 都没有时用 `1.0.0`），
见 `packaging/scripts/next-version.ps1`。仓库目前**没有正式发版**，下面全部属于「未发布」。

---

## [未发布]

一轮工程收敛：把"能跑"变成"可验证、可回溯、安全边界写清楚"。完整记录（问题 → 改动 →
验证证据 → 取舍）在 [docs/改进规划.md](docs/改进规划.md)。

### 新增

- **参数的输入位**（用户报告）：勾选类选项现在可以**就地填参数**。
  例：推送面板勾「强制推送（安全版 --force-with-lease）」后，紧挨着它下方出现一个输入框
  （勾选前是灰的），可填 `origin/main` 或 `origin/main:abc1234`；
  留空则发 `--force-with-lease`，填了就发 `--force-with-lease=<值>`。
  未勾选时输入框内容**一律不进 argv**。实现是新的 `FlagKind::ToggleValue`（命令表声明式驱动），
  非法值在构造期就被拦下（不会丢给 git 报错）。**实测**三种状态各自的命令预览均正确。
- **无窗口的核心单元测试**（`src/tests/`，CTest 用例 `core_selftest`）：
  55 项断言覆盖 porcelain 固件、命令表 argv 构造与参数校验（含代理端口补全/作用域）、JSON 工具、AI 响应解析与安全闸门、
  本机端点判定、Key 加密不落明文。**零第三方依赖**（自写约 50 行断言框架 `check.h`），
  不依赖窗口与桌面会话。
- **`src/gui` 的 `PostMessageW` 交接统一改成 `unique_ptr` + `release()`**（新增 `src/gui/post_owned.h`）：
  把"工作线程 `new` 一个对象、交给窗口消息由 UI 线程接管"的 25+ 处写法收敛成一个规矩，
  并在两处原先**根本没检查返回值**（窗口已销毁时必漏）的地方补上回收。
- **可复现构建**：设 `SOURCE_DATE_EPOCH` 即启用（PE 头 TimeDateStamp + `-ffile-prefix-map` 去掉绝对路径）。
  **实测**：同 epoch 两次独立构建 SHA256 **逐字节一致**；epoch 改 1 秒则不同。
- **`GITRT_GH_EXE` + 假 gh 桩**（`tools/fake-gh.ps1` / `.bat`）：让「发布列表非空 → 字段解析」这条
  此前**在所有环境都是盲区**的路径被真正执行（以前没装 gh 只能 `[SKIP]`）。测试套件新增 H1–H7。
- **AI 助手支持本地免鉴权服务**：接口地址指向本机（`localhost` / `127.x` / `[::1]`）时
  **API Key 可以留空**，请求不带 `Authorization` 头 —— Ollama / LM Studio / vLLM / llama.cpp server
  这类本地服务不再需要"编一个假 Key"。
- **AI Key 可选用 Windows DPAPI 加密保存**（`CryptProtectData`，按当前用户）：首选项里勾选后
  文件里只留 `dpapi:<base64>`；**默认仍是明文**（保持可直接查看/修改的既有体验），不强制迁移。
- **明文 HTTP 告警**：接口地址是 `http://` 且非本机时，保存/测试会弹一次确认（默认按钮是"取消"），
  状态栏与 AI 窗口配置行常驻提醒 —— Key 与提示词（含仓库路径/分支/文件名）会明文过网。
- **仓库自带的开发知识库（`docs/kb/` + `.kb/kb.sqlite`）**：把"改这个仓库要先知道什么"写成 13 篇专题
  （架构/命令表/GUI 与窗口/构建与测试/约定与踩过的坑/安全边界/调试与排错/数据与状态模型/口径与名词…），
  用 kb-rag 引擎切块嵌入成 **SQLite 并随仓库提交** —— clone 下来直接检索，不需要重建、不需要 Python 环境。
  重建入口是新增的 `tools/kb-build.ps1`（增量入库 + `VACUUM` 压实；`-Force` 全量重灌、`-DryRun` 只生成模块地图）。
  `docs/kb/06-模块地图.md` **自动生成**：职责文本取自每个源文件头注释（.cpp 没注释就借用配对的 .h），
  所以"注释写清楚"等于"查得到"。为了消掉地图里的"（无文件头注释）"，顺带给 `src/gui/ui_util.cpp` 补了文件头。
  `.gitattributes` 里显式把 `*.sqlite` 标成 `binary`（行尾转换一次库就打不开了）。
  实测：24 篇 / 460 块 / 460 向量 / 2.48 MB，`health.ok=true`、`stale_docs=0`。
- **代理设置 / 取消代理设置**（用户需求）：命令表新增 `adv.proxy-set`（1608）与 `adv.proxy-unset`（1609），
  都在「高级」分组。
  - 参数是**端口号**：只填数字（如 `10808`），**构造期自动补全**成 `http://127.0.0.1:10808`；
    `0`/`70000`/`abc`/`10808a`/`http://127.0.0.1:10808` 这类输入在构造期就被拦下（不是丢给 git 报错）。
  - 新增 `ParamKind::ProxyPort`：它同时决定面板标签、`ES_NUMBER` 输入框，
    以及 `{port}` 展开时用的是**补全后的地址**（预览里看到的就是真正写进 git 的值）。
  - **「--global」是一个勾选框**（`FlagSpec{ "global", gitArg=nullptr }`，**默认勾上**）：
    勾上 → `git config --global …`（这台机器所有仓库），不勾 → 只改当前仓库。
    它不是普通 flag，而是模板里的 `{scope}` 占位符 —— `--global` 必须出现在 `config` 之后、键名之前，
    表内 flag 的追加顺序表达不了这个位置。
  - 「取消代理」写的是 `git config [--global] http.proxy ""`（空串 = 不走代理，见 git 文档），
    **不是 `--unset`**：键不存在时 `--unset` 退出码 5，面板会显示成"执行失败"，而用户要的正是"没有代理"。
  - 两条命令都只碰 `http.proxy` 一个键：**实测**（本机 git 2.56）`-c https.proxy=<坏端口>` 完全不影响 git，
    `-c http.proxy=<坏端口>` 立刻走代理失败 —— git 的 https:// 仓库读的就是 `http.proxy`。
  - 不需要仓库（`requiresRepo=false`）：勾了 `--global` 时它改的是 `~/.gitconfig`，任何目录都成立。
  单元测试新增 5 条断言（补全/作用域/空串形状/非法端口/端口两侧空白），CLI 实测见下方"验证"。
- **「打开终端」可以以管理员身份打开**（用户需求）：参数面板里新增复选
  「以管理员身份打开（会弹 UAC 提权）」，勾上后每一步都用 `ShellExecuteW` 的 `runas` 动词启动，
  由系统弹 UAC；用户点"否"时**不会再退到下一个终端**（那等于绕过他的选择），只静默返回。
- **命令分组调整 + 删掉一项重复命令**（用户需求）：**状态面板**移到「仓库」分组
  （它描述的就是"这个仓库现在什么样"）、**提交历史**移到「提交」分组（它读的是提交）；
  **「打开 GitRT 控制台」移除** —— 它和"把主窗口带到前台"是同一件事，命令 ID 1003 保留空缺不复用。
  命令表从 41 条变成 40 条（本增量又新增代理两条 → **42 条**）。
- **推送的「设置上游」不再预选**（用户需求）：`--set-upstream` 的默认值从"勾上"改为"不勾"，
  需要在面板里手动勾选；推送的默认命令回到纯粹的 `git push`。
- **合并提交支持"合并到基线"**（用户需求）：选中区间**触到根提交**时不再被拒绝 ——
  新提交**没有父**（等于一条全新的根），整段历史被覆盖成一个提交。
  含 HEAD 时走 `git commit-tree <tree> -m …`（不带 `-p`）+ `git reset --soft <新提交>`；
  不含 HEAD 时走同样的无父 `commit-tree` + `git rebase --onto`。
  **代价是仓库之后没有上游**（新根与原远端历史没有共同祖先、推送要 `--force`），
  所以状态行与确认框都会显式提示；CLI 输出 `touches_root=1` / `base=(none)`。
- **AI 助手不再拒绝"已有命令"里的 GUI 内部命令**（用户需求）：首选项 / 自检 / 合并提交 /
  标签·发布 / 提交历史这类 `ExecKind::Internal` 命令，以前在闸门处被一句
  "需要图形界面交互，请手动执行"直接拒掉 —— 它们同样是命令表里的既有命令，
  一律拒掉等于让 AI 对"打开合并提交窗口"这类意图无解。现在方案**照常通过校验**并标记 `needsGui`，
  点「执行」调用与菜单/参数面板**同一个分派**打开对应窗口。CLI 侧（`--ai`）如实报告
  `needs_gui=1` + `executed=0` 并以 exit=1 结束（脚本据此判断"没跑"）。
- **发布流程改为「纯手动触发 + 构建全部成功后才打 tag」**（用户需求）：
  workflow 现在**只有 `workflow_dispatch` 一个触发方式**（push / PR 都不再自动跑）——
  这条流水线的终点是创建 GitHub Release，发布是产品决策，不该因为推了代码就自动发版。
  `release` job 仍是 `needs: [build, package]` 且显式检查两者 `result == 'success'`，
  构建没全绿**不会**创建 tag / Release。手动触发时 **`tag` 输入必填**（形如 `v1.2.3`）。
- **同名 tag / Release 一律覆盖**（用户需求)：tag 用 `git tag -f` + `git push --force` 强制指向本次 commit
  （原来"已存在就跳过"会让新产物对不上旧 tag）；Release 先 `gh release delete --yes` 再重建，
  标题与 `--generate-notes` 说明都来自本次构建，不再出现"资产是新的、说明还是上一次的"半覆盖状态。
  发布包的版本号**直接取手动输入的 tag**（去掉前导 `v`），所以包名、exe `FileVersion`、Release tag 三者一致
  —— 以前是"最新 tag + 0.0.1"自动推算，会与手动 tag 打架，已改掉（`next-version.ps1` 保留供本地使用）。
- **CI 编译缓存（ccache）**：安装 `mingw-w64-ucrt-x86_64-ccache`，用 `actions/cache` 缓存
  `$RUNNER_TEMP/ccache`（Debug / Release 各一份 key），并把它接成
  `CMAKE_C_COMPILER_LAUNCHER` / `CMAKE_CXX_COMPILER_LAUNCHER`。构建后打印
  `ccache --show-stats`，命中率在日志里可直接看到。
- [`SECURITY.md`](SECURITY.md)：威胁模型、凭据处理、信任边界、审计位置索引。
- [`CONTRIBUTING.md`](CONTRIBUTING.md)：三条硬约束、提交前必跑的四件事、"测试该写在哪"对照表。
- [`.gitattributes`](.gitattributes) / [`.editorconfig`](.editorconfig)：行尾与缩进从"各机本地配置"
  变成仓库规则（此前 `git ls-files --eol` 有 130 个文件是"索引 LF / 工作区 CRLF"，全靠各机 `core.autocrlf`）。
- `packaging/scripts/stage-artifacts.ps1`：把 CI 产物归位成构建目录布局，
  于是**手动下载产物也能不重编译直接重打包**。
- `tools/check-docs.py`（**零依赖**，本机可选跑）：体检**站内链接目标是否存在**与
  **表格列数是否一致**。文档量比代码大，而 Markdown 的坏链接/粘错行不会报错、只会静默渲染歪 ——
  它上线当天就抓出 2 条死链、5 处未转义的 `|`、2 处表格结构损坏。
  用法：`python -X utf8 tools/check-docs.py`（**不进 CI**，原因见"变更"）。

### 修复

- **状态面板的「暂存 / 取消暂存 / 撤销改动」三个按钮点了没反应**（用户报告，附截图）：按钮本身没坏，坏的是
  **它们做的事**和**点下去之后发生的事**。
  - 三个按钮只记了选中行的**绝对路径**就下一条 git 命令，语义天然是错的：只改了一半的文件（`MM`）点
    「暂存」会把工作区剩下的改动一起 add；未跟踪文件点「取消暂存」/「撤销改动」git 直接回
    `pathspec did not match`；已暂存的删除（`D `）点「撤销改动」只回了工作区，暂存区里的 D 还在。
    现在按 porcelain 条目类型分别组装：`add -A` / `restore --staged`（没有 HEAD 的未出生分支改走
    `rm --cached -r`）/ `restore --source=HEAD --staged --worktree`（索引+工作区一起回退），未跟踪文件的
    「撤销改动」= `clean -f -d`（本来就没有 HEAD 版本可回去）。路径统一 `:(literal)`，文件名带 `* [ ]`
    不再被当通配符。
  - 没选中行时代码直接 `return 0`：不提示、不弹框。更隐蔽的是**每次行操作后列表重建会清空选区**，
    刷新按钮与自动 fetch 也走同一条路 —— 用户看到同一行还在，第二次点必然命中"没选中"分支，于是
    "点一次有效、再点就没反应"。现在刷新前后**按路径恢复选区**，没选中时弹说明，并区分
    "没选中"与"这条本来就没内容"（选中未跟踪文件时「取消暂存」自动灰掉，不再亮着却什么都不做）。
  组装逻辑移进 core（`BuildStatusRowCommand`），因此这些语义都能被 `core_selftest` 断言（新增 12 条）；
  另配 9 条真 git 端到端与 16 条 GUI 级点击验证。

- **右键启动后任务栏图标是空白方块**（用户报告：双击正常、右键不正常）：根因不是图标资源，
  而是**安装布局**。右键菜单经稀疏包的 COM surrogate 拉起 GUI，进程**带包身份**；带身份的进程
  若 `GitRT.exe` 落在 `ExternalLocation` 目录树内，任务栏按钮的图标会改取**清单里的
  `Square44x44Logo.png`**（44×44 透明底小图）→ 在 24 px 任务栏上就是一块空白深色方块。
  现在安装脚本把包内容单独放进 `<安装目录>master`（清单 + `Assets` + `GitRT.Shell.dll`），
  `-ExternalLocation` 指向 `master`，`GitRT.exe` 留在它外面 → 任务栏恢复用 exe 内嵌的 `gitrt.ico`。
  **实测**：同一 exe、同一台机，`ExtLoc=安装根` → 任务栏橙色像素 0；`ExtLoc=master` → 544~557（走真实
  COM 激活路径验证）。顺带把六种**确认无效**的修法记进文档，免得再走一遍：补徽标
  `targetsize-*`/`scale-*`（30 个 PNG）、去掉 `AppListEntry="none"`、`PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY`
  = `BREAKAWAY_OVERRIDE`（`err=50` ERROR_NOT_SUPPORTED）、WMI `Win32_Process::Create`（子进程仍带身份）、
  `explorer.exe` 当跳板（参数不透传）、重启资源管理器清缓存。见 [docs/支持矩阵.md](docs/支持矩阵.md) §2.1b、
  [docs/技术实现设计.md](docs/技术实现设计.md) §9.5c。

- **「标签列表」/「发布列表」点「执行」不再弹「该功能尚未实现」**（用户报告）：这两个命令的数据层
  （`LoadTags` / `LoadReleases`）与文本渲染早就有，但**没接到内部分派函数上** ——
  `ExecuteInternalCommand()` 没有它们的 `case`，于是落到 `default:` 弹出
  「该功能尚未实现（当前为 GUI 首个增量）」。菜单里看得见、点下去说没实现。
  现在它们打开**已有的标签 / 发布窗口**（列表 + 选中一行即自动填进表单 +
  打标签/推送/删除/创建发布全在同一个窗口里），与 `history.restore` / `remote.panel` 同一套打法。
  根因是"内部命令的去向"散在一个 switch 里、**没人能回答"每个命令都有去处吗"**，所以顺带做了两件事：
  - 把去向抽成唯一一份映射（`ActionOfInternal`），分派、参数面板的"是否专用窗口"判断、自检都问它；
  - 新增自检断言：**遍历命令表，凡内部命令都不许落到「未实现」**（失败时会点名是哪个命令），
    外加"窗口里的列表行数 == core 读到的条数"的抽验（只断言"窗口开了"不够，空壳窗口同样是"开了"），
    以及"重复点开要刷新"的抽验。
  CLI 侧：`--run tag.list` / `--run release.list` 会多打印一条 `hint=`，指出命令行里有
  `--tag-list` / `--release-list` 可以**直接**列出（退出码仍是 1 —— 确实什么都没执行）。
- **标签 / 发布窗口：已打开时再点一次会刷新列表**（原先是只把旧窗口提到前台）。
  「标签列表」「发布列表」这两个命令的语义就是"看当前有什么"，而期间可能在 CLI 或 gh 那边
  刚改过；不刷新就会显示过期数据。
- **回归时不再"挂死"而是"点名失败"**（做反向验证时发现的失败模式）：故意删掉一个命令的映射后，
  自检原先会**卡在模态框上永远不返回**（`MessageBoxW` 阻塞调用线程，自动化里没人去点它 →
  报告文件都不生成，CI 会拖到超时）。现在：自动化运行期间抑制模态框、自检里先确认映射再调用分派，
  同一场景变成 **2.5 秒内退出并列出 4 条失败**（含"未实现： 标签列表"）。另外给分派的 `switch`
  去掉了 `default:`，于是"新增一种去向却忘了分派"会变成 **编译错误**（`-Werror=switch`）。

- **GUI 25 处内存泄漏**（`-fanalyzer` 找出）：工作线程把结果 `new` 出来交给 `PostMessageW`，
  但目标窗口已销毁时该调用返回 `FALSE` —— 消息不投递、接收端永不 `delete`，那块内存就泄漏了
  （关掉进度窗口/标签窗口后任务才跑完即可复现）。已统一为"失败即自己回收"。
- **版本号三处漂移**：`project(VERSION 0.1.0)` / `GRT_VERSION="0.1.0"` / 资源 `FileVersion` 各自写死，
  与 `packaging/identity.json` 的 `0.1.0.0` 已经不一致（进 User-Agent、关于对话框、安装注册表）。
  现在**全部由 `identity.json` 派生**；并把它登记进 `CMAKE_CONFIGURE_DEPENDS` ——
  这是"改了 identity.json 却不生效"的根因（CMake 不会因为 `file(READ)` 过的文件变化而重新 configure，
  于是清单/资源/`clsid_values.h` 会停在上一次产物上）。
- **2 条长期存在的编译告警**（`-Wmisleading-indentation`、`-Wunused-function`），
  并新增 `GRT_WERROR` 门禁（**CI 开、本地默认关**）。
- **`Check(表达式, 消息)` 的实参求值顺序隐患**：消息里若调用会填充 `message` 的函数，
  打印出来的可能是空串（C++ 实参求值顺序未指定）。已改为先求值再拼消息。
- **文档渲染**：修掉 2 条站内死链（复合动作改名后残留）、5 处代码块里未转义的 `|`
  （GFM 会当成分隔符导致整行错位）、2 处表格结构损坏（两张表被逐行粘在一起、一个空行把表截断）。
  另外把 `docs/技术实现设计.md` §2.3 / §13.1 的"施工图 vs 实现"差异写成了显式注记，
  并修正其中**照抄会重新引入缺陷**的版本号写法。

### 变更

- **workflow 里删掉了全部测试环节**（用户要求）：`build` job 只保留"配置 + 构建 + 上传产物"，
  `package` job 只保留"组装发布包 + 上传"，`release` job 不变。移除的步骤：`CTest`、`GUI 自检`、
  `Shell 扩展自检 + 菜单树 dump`、`功能套件（远端与还原 / 合并提交 / 克隆选项）`，以及 `package` 的
  `安装/卸载端到端`。产物清单里也不再上传 `selftest-*.txt`（不再产出）。
  workflow 顶部注释、README 的「CI」与「本地检查」两节、`docs/kb/03-构建与测试.md`、
  `docs/技术实现设计.md` 里"已进 CI"的说法同步改掉 —— 现在测试的唯一入口是本机
  （`ctest` / `GitRT.exe --self-test` / `GitRT.ShellProbe.exe --self-test` / `tools/test-*.ps1`）。
  `GRT_WERROR=ON` 保留：它是**编译门禁**（告警即失败），不是测试。
  要重放 workflow 仍可用 `tools/ci-run-steps.ps1`（它按 workflow 抽取，所以只会重放剩下的构建步骤）。

- **CI 里去掉了 `docs`（文档体检）job**：它在本机一直通过，但在 runner 上**10 秒就失败** ——
  脚本要打印中文，而 runner 的 stdout 是西文代码页 → `UnicodeEncodeError`（本地是 GBK 所以照过；
  已用 `PYTHONIOENCODING=cp1252` 精确复现，`python -X utf8` 可修）。按用户要求先去掉这个检查，
  工具保留在 `tools/check-docs.py` 供本机手动跑。要恢复成门禁：加回 job 并在命令里带 `-X utf8`。
- **CTest 由 2 个用例变为 3 个**（新增 `core_selftest`）；`src/gui/main.cpp` 的 `--self-test`
  只保留需要真实窗口的断言（1017 → 662 行）。
- **CI 结构瘦身**：
  - 工具链「安装包清单 + 定位路径」合并为一个复合动作 `.github/actions/setup-ucrt64`
    （此前那段 60 行候选路径逻辑在多个 job 里逐字重复）；
  - 功能套件**只在 Release 那一路跑**（纯 CLI 行为，与构建类型无关；跑两遍只是重复最慢的一段）；
  - `package` job **改为复用 build job 的 Release 产物**，不再重装 MSYS2、不再重建；
  - 新增 `analysis` job（见"新增"）。
- **移除静态分析**（按用户要求）：删掉 `analysis` CI job、`GRT_ANALYZER` CMake 选项、
  `tools/analyzer-gate.ps1` 与 `tools/analyzer-baseline.txt`。它的历史产出**保留**：
  25 处 `PostMessageW` 交接泄漏已修（见"修复"），成因说明留在 `src/gui/post_owned.h` 头注释里，
  对应规矩写进了 `CONTRIBUTING.md` §3b —— 所以"没有自动检查了"这件事有明确的文字兜底。
  想临时再跑一次全量分析：加 `-fanalyzer` 编译即可，无需其它改动。
- **core 内部接口收敛**：4 份逐字相同的 `RunOut` → `git_runner.h` 的 `RunGitOut` / `RevParseShort`；
  删除死代码 `ShortHash`。这是内部改动，不影响行为。
- **AI 配置多了一个字段**：`GitRT.ai.json` 新增 `protectKey`（`true` 时 `apiKey` 为 `dpapi:<base64>`）；
  旧文件（没有该字段）照常按明文读取。
- 根目录的调研材料移入 [`docs/research/`](docs/research/)；`docs/技术实现设计.md` 加了目录
  （锚点由脚本按 GitHub slug 规则从真实标题生成）。

### 升级提示

- 无破坏性变更，**不需要重新填写 API Key**：老的 `GitRT.ai.json`（明文）继续可用。
- 想启用加密：首选项 → 勾「用 Windows 加密保存 Key（DPAPI）」→ 保存。**换机器或换用户后解不开**，
  届时会提示重新填写（文件本身不会被清空）。
- 用本地模型的用户：把接口地址改成 `http://127.0.0.1:<端口>/v1/chat/completions`，Key 留空即可。

### 本轮验证（本机实测）

| 项 | 结果 |
| --- | --- |
| `-DGRT_WERROR=ON` 构建 | **0 告警** |
| `ctest`（Debug） | **3/3 通过** —— `core_selftest` 0.02 s / `gui_selftest` 2.0 s / `shell_selftest` 0.05 s |
| `GitRT.CoreTests.exe` | **47 通过 / 0 失败**（约 22 ms） |
| `tools/test-{remote,squash,clone,tag-release}.ps1` | **62 / 29 / 15 / 62 通过 / 0 失败 / 1 跳过** |
| `tools/test-all.ps1 -SkipShell`（Phase A–C） | **全部通过**（含 C8 本机免 Key / C8b 远端仍拦下） |
| 静态分析（`-fanalyzer` + `-Werror`，从零编译） | 移除前测得 **0 告警**（该 job 已按用户要求删除） |
| `tools/demo-ai-settings.ps1`（GUI 驱动 + 截图） | **16 通过 / 0 失败** |
| 发布包组装（只用 CI 产物，不编译） | 清单校验 8 项全 OK → `app\` + `package\` + install/uninstall + zip，exit=0 |

### 本轮改动（按主题）

> **注意哈希的坑**：本地历史里，上面这批改动先是被 `git reset` 回 `29a8c3a`、再压成了**一个提交 `82132aa`**
> （它的消息由 8 条标题串成、且**首行后缺空行**，所以 `git log --oneline` 会显示成很长的一行）。
> 早期那批哈希已**不可达**（`git reflog` 里还能找到，`git branch/tag --contains` 均为空）。
> 所以这里按**主题**列，不再逐一挂哈希 —— 需要追溯细节看这一节上面对应的条目与
> [docs/改进规划.md](docs/改进规划.md) 里的验证证据。

| 主题 | 内容 | 提交 |
| --- | --- | --- |
| `fix(build)` | 版本号收敛到 `identity.json` 唯一真相源 | `29a8c3a` |
| `refactor(core)` | 收敛 4 份重复的 `RunOut`，去掉死代码 `ShortHash` | `82132aa` |
| `test` | 无窗口核心单测 `GitRT.CoreTests`（CTest 用例 `core_selftest`） | `82132aa` |
| `chore` | `.gitattributes` / `.editorconfig`（行尾规则进仓库） | `82132aa` |
| `ci` | 复合动作 `setup-ucrt64` + 功能套件只跑一次 + package 复用产物 | `82132aa` |
| `feat(ai)` | 本机服务免 Key；明文 HTTP（非本机）给明确告警 | `82132aa` |
| `feat(ai)` | 可选用 Windows DPAPI 加密保存 Key | `82132aa` |
| `feat(ci)` | `g++ -fanalyzer` 静态分析门禁（**后已移除**，见"变更"） | `82132aa` |
| `fix(gui)` | 修掉 25 处 `PostMessageW` 交接失败路径上的真实泄漏 | `82132aa` |
| `docs` | `SECURITY.md` / `CONTRIBUTING.md` + 研究文档归位 + 设计文档目录 | `82132aa` |
| `docs` | 修 2 条死链与 7 处表格渲染问题 + 设计文档"实现现状"注记 | `82132aa` |
| `feat(ci)` | 文档体检 `tools/check-docs.py`（后改为本机可选，见"变更"） | `82132aa` |
| `feat(gui)` | 「标签列表」「发布列表」点执行打开对应窗口 + 内部命令去向唯一映射 + 守卫断言 | `04954ed` |

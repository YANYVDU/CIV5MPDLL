# sp64 去 VP64 命名方案

目标：把 `sp64/` 里残留的 `VP64`/`vp64` 命名换成 SP 自己的名字，同时不破坏现有用户配置与部署。
分四批做，每批都要跑 `build_sp64.cmd` + headless 验证；涉及部署目录/共享内存的批次还要真实进一局。

## 现状盘点（2026-12-04）

| 类别 | 数量 / 位置 |
|---|---|
| 文件名 | `sp64/options/include/sp64_options.h`、`sp64/options/src/sp64_options.cpp`（已完成）、`sp64/proxy/helper/sp64helper.cpp`（已完成） |
| C++ 符号 | `vp64_options` → `sp64_options`（已完成）、`Vp64Opt` 556 处（待做） |
| 宏 / 环境变量 | `VP64_RENDER_EVENTS` 18、`VP64_FARM_GUARD` 12、`VP64_TURN_BUDGET` 11、`VP64_HIDDEN_EMBARK` 10、`VP64_LLVM_BIN` 5 等 |
| 用户文件名 | `VP64Options.ini`（62 个文件引用）、`sp64proxy.ini`（已完成，旧名 `vpproxy.ini`）、`sp64helper.exe`（已完成） |
| 目录名 | `VP64\`（13 个文件引用，`x64_dir=VP64`） |
| 共享内存 / 日志 | `VP64Shell_<pid>`（7）、`Logs\VP64\` |

## 建议的新名字

| 旧 | 新 |
|---|---|
| `vp64_options.h/.cpp` | `sp64_options.h/.cpp`（已完成） |
| `vp64helper.cpp/.exe` | `sp64helper.cpp/.exe`（已完成） |
| `vpproxy.ini` | `sp64proxy.ini`（已完成） |
| `VP64Options.ini` | `SP64Options.ini` |
| 部署目录 `VP64\` | `SP64\` |
| `VP64Shell_<pid>` | `SP64Shell_<pid>` |
| `Logs\VP64\` | `Logs\SP64\` |
| `VP64_*` 宏/环境变量 | `SP64_*` |

## 分批与风险

### 第 1 批：纯内部标识符（低风险）

- `vp64_options.h/.cpp` → `sp64_options.h/.cpp`；✅ 2026-12-04 已完成（82 处引用同步，构建 + headless 通过）；
- `vp64helper.cpp` 改名（输出 exe 名暂不改，避免断快捷方式）；
- 注释、CMake 变量名、构建脚本内部变量 `VP64_*` → `SP64_*`（同时接受旧名）。
- 验证：`build_sp64.cmd` 通过即可。

### 第 2 批：构建期文件名

- `vp64helper.exe` → `sp64helper.exe`：✅ 2026-12-04 已完成（源文件与输出名改名；server 的 `StartHelper` 在旧名不存在时回退 `vp64helper.exe`）；
- `vpproxy.ini` → `sp64proxy.ini`：✅ 2026-12-04 已完成（代理与 helper 先读新名，找不到回退旧 `vpproxy.ini`；kit 输出新名）；
- 验证：构建 + headless；部署目录里新旧文件并存时不重复加载。

### 第 3 批：运行时目录 / 共享内存（高风险，必须成套）

- 部署目录 `VP64\` → `SP64\`：代理里有硬编码假设，改目录名必须重编 **proxy + composite + server**（复合器按 `VP64Shell_<pid>` 共享内存名找段）；
- 共享内存 `VP64Shell_<pid>` → `SP64Shell_<pid>`：proxy、server、composite 三处同时改，否则互相找不到；
- `VP64Options.ini` → `SP64Options.ini`：加载器先读 `SP64Options.ini`，不存在时读旧 `VP64Options.ini` 并写一份新的（避免用户设置丢失）。
- 验证：构建 + 部署 + 真实进游戏（读档、开档、领袖画面、拖动镜头）+ 检查 `Logs\SP64\`。

### 第 4 批：文档与用户可见文本

- `sp64/README.md`、`BUILDING.md`、日志前缀、帮助文本、`sp64helper` 的弹窗文案；
- 部署文档与发布说明。

## 兼容底线

1. 用户已有的 `VP64Options.ini`、`vpproxy.ini`、`Logs\VP64\` 不能直接失效：先读新名，再回退旧名。
2. `VP64\` 目录名改动必须三件套一起重编，不能只换一边。
3. 每批独立提交，任何一批失败都能单独回滚。

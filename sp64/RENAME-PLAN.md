# sp64 去 VP64 命名方案

目标：把 `sp64/` 里残留的 `VP64`/`vp64` 命名换成 SP 自己的名字，同时不破坏现有用户配置与部署。
分四批做，每批都要跑 `build_sp64.cmd` + headless 验证；涉及部署目录/共享内存的批次还要真实进一局。

## 现状盘点（2026-12-04）

| 类别 | 状态 |
|---|---|
| 文件名 | `sp64_options.h/.cpp`（已完成）、`sp64helper.cpp`（已完成） |
| C++ 符号 | `Vp64Opt` → `Sp64Opt`（✅ 已完成，420 行 / 70 文件） |
| 用户文件名 | `sp64proxy.ini`（已完成，旧名 `vpproxy.ini` 回退）、`sp64helper.exe`（已完成）；`VP64Options.ini`（150 处，待做） |
| 宏 / 环境变量 | `SP64_RENDER_EVENTS` 19、`SP64_FARM_GUARD` 13、`SP64_TURN_BUDGET` 12、`SP64_HIDDEN_EMBARK` 11、`SP64_LLVM_BIN` 5 等 |
| 目录名 | `VP64\`（13 个文件引用，`x64_dir=VP64`） |
| 共享内存 / 日志 | `VP64Shell_<pid>`（12）、`Logs\VP64\` |

## 新名字

| 旧 | 新 |
|---|---|
| `vp64_options.h/.cpp` | `sp64_options.h/.cpp`（已完成） |
| `vp64helper.cpp/.exe` | `sp64helper.cpp/.exe`（已完成） |
| `vpproxy.ini` | `sp64proxy.ini`（已完成） |
| `Vp64Opt` | `Sp64Opt`（已完成） |
| `VP64Options.ini` | `SP64Options.ini` |
| 部署目录 `VP64\` | `SP64\` |
| `VP64Shell_<pid>` | `SP64Shell_<pid>` |
| `Logs\VP64\` | `Logs\SP64\` |
| `SP64_*` 宏/环境变量 | `SP64_*` |

## 已完成

1. 第 1 批：`vp64_options.h/.cpp` → `sp64_options.h/.cpp`（82 处引用，构建 + headless 通过）。
2. 第 2 批：`vp64helper` → `sp64helper`（server 回退旧名）；`vpproxy.ini` → `sp64proxy.ini`（代理与 helper 回退旧名）。
3. 第 4 批的符号部分：`Vp64Opt` → `Sp64Opt`（420 行 / 70 文件，构建 + headless 通过）。

## 剩余

### 第 3 批：运行时目录 / 共享内存（高风险，必须成套）

- 部署目录 `VP64\` → `SP64\`：代理里有硬编码假设，改目录名必须重编 **proxy + composite + server**（复合器按 `VP64Shell_<pid>` 共享内存名找段）；
- 共享内存 `VP64Shell_<pid>` → `SP64Shell_<pid>`：proxy、server、composite 三处同时改，否则互相找不到；
- `VP64Options.ini` → `SP64Options.ini`：加载器先读 `SP64Options.ini`，不存在时读旧 `VP64Options.ini` 并写一份新的（避免用户设置丢失）。
- 验证：构建 + 部署 + 真实进游戏（读档、开档、领袖画面、拖动镜头）+ 检查 `Logs\SP64\`。

### 第 4 批剩余：宏 / 环境变量 / 文档文本

- `SP64_RENDER_EVENTS`、`SP64_FARM_GUARD`、`SP64_TURN_BUDGET`、`SP64_HIDDEN_EMBARK`、`SP64_LLVM_BIN` 等宏/环境变量 → `SP64_*`；
- 日志前缀、帮助文本、弹窗文案、部署文档。

## 兼容底线

1. 用户已有的 `VP64Options.ini`、`vpproxy.ini`、`Logs\VP64\` 不能直接失效：先读新名，再回退旧名。
2. `VP64\` 目录名改动必须三件套一起重编，不能只换一边。
3. 每批独立提交，任何一批失败都能单独回滚。

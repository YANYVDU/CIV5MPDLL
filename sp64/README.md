# sp64/ — SP 的 64 位补丁源码

这是 SP 版 64 位补丁的源码树，从 `x64-build-src` 分支的 `64bit/`（VP64 工具链）分离出来，
去掉 VP 专属的文档、研究与发布流程，后续在这里继续去 VP 化。

## 结构

| 目录 | 内容 |
|---|---|
| `server/` | 64 位 server.exe（运行 x64 DLL、渲染世界） |
| `proxy/` | 32 位代理 `CvGameCore_Expansion2.dll` 与 `sp64helper.exe` |
| `shell/` | 复合器 `shell_composite.dll` |
| `ipc/` | 32/64 位共用的 IPC 与 CMake 核心 |
| `render/` | 服务端渲染（地形、单位、FOW、特效） |
| `models/` | 接口模型生成 |
| `options/` | 设置文件加载器（`VP64Options.ini`，待改名去 VP） |
| `exebuild/` | EXE 地址表与符号模式 |
| `tools/` | 构建工具：`x64-dll`（闭源库桩与 x64 DLL 构建）、`exebuild`、`d10`、`harness`、`export` |
| `deps/` | 锁文件（`dll.lock` 等，阶段 2 换成 SP 自己的） |

## 当前阶段（阶段 2：模型源已切到本仓库）

- 本目录是 `64bit/` 的复制，没有带过来的是 `research/`、`docs/`、`.github/`、`CONTRIBUTING*`；`tools/release/` 因 `settings.py`、`descriptor.py` 被构建引用而暂时保留。
- server/proxy 的接口模型与 DLL 头现在都来自本仓库根目录的 MPDLL 源码；`vp64/dll-src` 与旧 `build_vp64.cmd` 已删除。
- 根目录入口是 `build_sp64.cmd`；`build_x64.cmd` 优先使用本目录的 `tools/x64-dll`。
- 旧的 `64bit/` 保留到运行时验证通过。

## 阶段 2 头适配（2026-12-04）

从 VP64 fork 收回、现在放在本仓库源码里的四处（都是 x64 接口需要，不改 32 位行为）：

1. `CvGameCoreDLLUtil/include/CvDllInterfaces.h`：`ICvUnknown::Destroy` 由 protected 改 public；`ICvRandom::GetSeed` 返回 `unsigned long long`。
2. `CvGameCoreDLL_Expansion2/CvDllRandom.h/.cpp`：`GetSeed` 同步为 `unsigned long long`。
3. `CvGameCoreDLL_Expansion2/CvGlobals.h`：`(std::min)` 防 windef 的 `min` 宏。
4. `sp64/server/src/srv_common.h`：在 `CvGameCoreDLLUtil.h` 前 include `FireWorks/FFreeListArrayBase.h` 与 `FFastList.h`。

构建已通过（server、proxy、shell、x64 DLL、kit）。**purity 白名单从 169 降到 51**：`derive_purity` 的审计基线仍按 VP 源码文本，需要给 MPDLL 源码重做一次 `--make-baseline`。

headless 运行时验证（2026-12-04）：`server/run_server.py` 加载 `t1.Civ5Save` 跑 3 回合，exit 0；turn 2/3 用时 0.598 / 0.113 s；59 个 unserved 方法全部在 `unserved-allowlist.txt` 内。

## 构建

```cmd
build_sp64.cmd
```

产物在 `BuildTemp\vp64-kit`（阶段 2 改名）。

## 待办

1. 给 MPDLL 源码重做 purity 基线，恢复 169 条审计（当前 51/169）。
2. VP64 命名清理：第 1 批（options 模块 → `sp64_options.h/.cpp`）与第 2 批的 helper（`vp64helper.cpp/.exe` → `sp64helper`）已完成；剩余按 `RENAME-PLAN.md` 做（`sp64proxy.ini`、`VP64Options.ini`、`VP64\` 目录、`Vp64Opt` 符号等）。
3. 删旧 `64bit/`，更新文档。
4. 拆分 `tools/release` 中构建必需的部分与 VP 发布流程。

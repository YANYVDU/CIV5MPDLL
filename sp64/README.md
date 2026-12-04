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
| `options/` | 设置文件加载器（`SP64Options.ini`，待改名去 VP） |
| `exebuild/` | EXE 地址表与符号模式 |
| `tools/` | 构建工具：`x64-dll`（闭源库桩与 x64 DLL 构建）、`exebuild`、`d10`、`harness`、`export` |
| `deps/` | 锁文件（`dll.lock` 等，阶段 2 换成 SP 自己的） |
| `interfaces/` | server/proxy 的接口模型源：VP 头文件 + 导入库（无 .cpp），从 VP fork 精简而来 |

## 当前阶段（模型源：sp64/interfaces）

- 本目录是 `64bit/` 的复制，没有带过来的是 `research/`、`docs/`、`.github/`、`CONTRIBUTING*`；`tools/release/` 因 `settings.py`、`descriptor.py` 被构建引用而暂时保留。
- server/proxy 的接口模型与编译头来自 `sp64/interfaces`（从 VP fork 剥掉 .cpp 实现后只留 323 个头 + 10 个导入库）；`vp64/` 已删除，构建不再引用它。
- 根目录入口是 `build_sp64.cmd`；`build_x64.cmd` 优先使用本目录的 `tools/x64-dll`。
- 旧的 `64bit/` 保留到运行时验证通过。

## 阶段 2 头适配（2026-12-04）

从 VP64 fork 收回、现在放在本仓库源码里的四处（都是 x64 接口需要，不改 32 位行为）：

1. `CvGameCoreDLLUtil/include/CvDllInterfaces.h`：`ICvUnknown::Destroy` 由 protected 改 public；`ICvRandom::GetSeed` 返回 `unsigned long long`。
2. `CvGameCoreDLL_Expansion2/CvDllRandom.h/.cpp`：`GetSeed` 同步为 `unsigned long long`。
3. `CvGameCoreDLL_Expansion2/CvGlobals.h`：`(std::min)` 防 windef 的 `min` 宏。
4. `sp64/server/src/srv_common.h`：在 `CvGameCoreDLLUtil.h` 前 include `FireWorks/FFreeListArrayBase.h` 与 `FFastList.h`。

构建已通过（server、proxy、shell、x64 DLL、kit）。**purity 白名单从 169 降到 51**：`derive_purity` 的审计基线仍按 VP 源码文本，需要给 MPDLL 源码重做一次 `--make-baseline`。

## 2026-12-04 回归（根源码模型源）

用本仓库根目录的 DLL 头生成接口模型后，proxy/server 在加载模组（`INSERT INTO Defines` 之后）时 server 侧出现约 19k 个坏句柄，proxy 的 boot 线程随即栈溢出 `0xC00000FD`，游戏以 `0xC0000005` 退出。回退到 `vp64/dll-src` 后恢复正常（改名版 proxy/helper/ini 已验证可玩）。

补充排查（2026-12-04）：用 `extract_model.py` 对根目录源码重新提取接口模型成功——75 个接口、1615 个虚函数、vtable 槽位与 VP 模型一致，只有 `AddMessage` 的参数写法差异。因此**模型层不是根因**。头文件对比：`CvEnums.h` 只有 2 个同名常量值不同（`AI_HOMELAND_MOVE_NONE`、`NO_GREAT_WORK_ARTIFACT_CLASS`）；`CvEnumSerialization.h` 的差异是空格格式；`CvWeightedVector.h` 是模板实现差异。接口语义一致，根因暂未定位（可能在 server 与 x64 DLL 共用的模板头/编译宏），因此当前保留 VP 源模型作为可用配置。

headless 运行时验证（2026-12-04）：`server/run_server.py` 加载 `t1.Civ5Save` 跑 3 回合，exit 0；turn 2/3 用时 0.598 / 0.113 s；59 个 unserved 方法全部在 `unserved-allowlist.txt` 内。

## 构建

```cmd
build_sp64.cmd
```

产物在 `BuildTemp\vp64-kit`（阶段 2 改名）。

## 待办

1. 给 MPDLL 源码重做 purity 基线，恢复 169 条审计（当前 51/169）。
2. VP64 命名清理：第 1、2 批、`Vp64Opt`→`Sp64Opt`、`SP64Options.ini` 已完成；剩余按 `RENAME-PLAN.md` 做（`VP64\` 部署目录、`VP64Shell_<pid>` 共享内存、`SP64_*` 宏及文档文本）。
3. 删旧 `64bit/`，更新文档。
4. 拆分 `tools/release` 中构建必需的部分与 VP 发布流程。

## 读档验证（2026-12-04）

用 `sp64/server/run_server.py` 读 `帕卡尔_0013 BC-3090.Civ5Save`（复制到 ASCII 路径），DB 用游戏编译的 `cache\Civ5DebugDatabase.db`：exit 0，phase load ok，result passed（turn 13，27 个 unserved 全在 allowlist）。

## 真实游戏验收（2026-12-04）

把当前 kit 部署到 MODS 后进游戏：读档并跑了一回合，正常（用户确认）。

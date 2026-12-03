# sp64/ — SP 的 64 位补丁源码

这是 SP 版 64 位补丁的源码树，从 `x64-build-src` 分支的 `64bit/`（VP64 工具链）分离出来，
去掉 VP 专属的文档、研究与发布流程，后续在这里继续去 VP 化。

## 结构

| 目录 | 内容 |
|---|---|
| `server/` | 64 位 server.exe（运行 x64 DLL、渲染世界） |
| `proxy/` | 32 位代理 `CvGameCore_Expansion2.dll` 与 `vp64helper.exe` |
| `shell/` | 复合器 `shell_composite.dll` |
| `ipc/` | 32/64 位共用的 IPC 与 CMake 核心 |
| `render/` | 服务端渲染（地形、单位、FOW、特效） |
| `models/` | 接口模型生成 |
| `options/` | 设置文件加载器（`VP64Options.ini`，待改名去 VP） |
| `exebuild/` | EXE 地址表与符号模式 |
| `tools/` | 构建工具：`x64-dll`（闭源库桩与 x64 DLL 构建）、`exebuild`、`d10`、`harness`、`export` |
| `deps/` | 锁文件（`dll.lock` 等，阶段 2 换成 SP 自己的） |

## 当前阶段（物理分离）

- 本目录是 `64bit/` 的复制，没有带过来的是 `research/`、`docs/`、`.github/`、`CONTRIBUTING*`；`tools/release/` 因 `settings.py`、`descriptor.py` 被构建引用而暂时保留，阶段 2 再拆分。
- 根目录新增 `build_sp64.cmd`；`build_x64.cmd` 优先使用本目录的 `tools/x64-dll`。
- `vp64/dll-src` 暂时仍是 server/proxy 的接口模型源，构建脚本不变；阶段 2 改为 MPDLL 根源码并删除 `vp64/`。
- 旧的 `64bit/` 保留到 sp64 构建验证通过。

## 阶段 2 实验（2026-12-04）

- 把 `build_sp64.cmd` 的 `DLLSRC` 从 `vp64/dll-src` 切到根目录 MPDLL 源码：server 编译失败，根 `CvGameCoreDLLUtil` 头依赖闭源 FireWorks 的定义：
  - `CvStructs.h`：`IDInfo` 用 `FFreeList::INVALID_INDEX`；
  - `ICvDLLUtility.h`：`FFastList` 模板未声明。
- VP64 fork 的头做了 x64 适配（`IDInfo` 用 `-1` 等）。替换接口模型源前，先把这批头修复移植进本树（或建一层 `sp64/headers` 覆盖）。

## 构建

```cmd
build_sp64.cmd
```

产物在 `BuildTemp\vp64-kit`（阶段 2 改名）。

## 待办

1. 接口模型源切到根目录 MPDLL 源码，去掉 `vp64/dll-src`。
2. 源码里的 `VP64`/`vp64` 命名与 VP 设置项逐项替换或去掉。
3. 删旧 `64bit/` 与 `vp64/`，更新文档。

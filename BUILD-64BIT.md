# 从源码构建 64 位补丁 MPDLL（开发者速查）

1. **克隆**
   ```
   git clone -b V11dev-x64 https://github.com/YANYVDU/CIV5MPDLL
   cd CIV5MPDLL
   ```

2. **装 32 位工具链**（一次性）
   VS2008 SP1 + Windows SDK 6.0A + VS2022 + LLVM clang-cl
   脚本默认 clang-cl 在 `D:\Tools\LLVM\bin`；路径不同就改 `tools\build32_clang.py` 开头三行。

3. **拿 64 位运行时**（不用自己编）
   GitHub → Releases → 下载 `MPDLL-vp64-plugin-*.zip` → 解压到 `D:\vp64-kit`

4. **一键构建 + 打包**（约 1.5 分钟）
   ```
   release.cmd -Pack -PluginSource D:\vp64-kit
   ```
   只改 32 位：`release.cmd -SkipX64 -PluginSource D:\vp64-kit`

5. **产物位置**
   `%USERPROFILE%\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 68)`

6. **验证**
   游戏 → 单机 → 模组 → 勾选 `(1) CIV5MPDLL` → 重载
   - 32 位：`DLL\vp64helper.exe off`（默认）→ `Logs\VP64\vpproxy.log` 出现 `mode=off: ... loaded at`
   - 64 位：`DLL\vp64helper.exe on` → `Logs\VP64\run\<最新>\vpproxy.log` 出现 `mode=on`
   - 切模式前**必须完全退出游戏**，别手改 `vpproxy.ini`

**注意**：`VP64\CvGameCore_Expansion2_x64.dll` 和 `VP64\purity.tsv` 必须成对；存档与 2026-11-30 前的旧版不通用，32↔64 互通。

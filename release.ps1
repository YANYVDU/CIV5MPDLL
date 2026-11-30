<#
release.ps1 - 一键构建发布产物，并同步进模组工程目录。

  1. 64 位游戏核心：build_x64.cmd（clang-cl 19 + lld-link + 闭源库桩）
  2. 32 位游戏核心：tools\build32_clang.py --no-fireworks-lib（clang-cl -m32 + VC9 头 + 开源 FireWorks 桩）
  3. 插件：代理 CvGameCore_Expansion2.dll、shell_composite.*、vp64helper.exe、VP64\*
  4. ABI 校验（只许 MSVCP90/MSVCR90，导出 DllGetGameContext）
  5. 可选：civ5-mod-builder 打包进 MODS

用法：
  .\release.cmd                        # 32+64 位都编，同步进 (1) CIV5MPDLL\DLL，不打包
  .\release.cmd -SkipX64               # 只编 32 位（快）
  .\release.cmd -Pack                  # 编完直接打包进 MODS
  .\release.cmd -Pack -Stamp           # 打包目录名带提交短哈希
  .\release.cmd -SkipPlugin            # 不动插件文件（只更新 DLL）

说明：插件产物（代理/composite/server/x64 依赖）目前不由本仓库构建，默认从 MODS 里最新的
(1) CIV5MPDLL* 部署目录取；用 -PluginSource 指定其它来源。
注意：本脚本会把 (1) CIV5MPDLL\DLL\CvGameCore_Expansion2.dll 放成代理；
之后若再跑 build-mpdll.cmd（MSVC 旧路径），post-build 会把它覆盖回游戏 DLL。
#>
[CmdletBinding()]
param(
    [ValidateSet('release', 'debug')]
    [string]$Config = 'release',
    [switch]$SkipX64,
    [switch]$SkipX86,
    [switch]$SkipPlugin,
    [switch]$SkipAbiCheck,
    [switch]$SkipPurity,
    [switch]$Pack,
    [switch]$Stamp,
    [string]$PluginSource = '',
    [string]$ModsDir = '',
    [string]$Out32 = '',
    [string]$Dumpbin = '',
    [int]$Jobs = 12
)

$ErrorActionPreference = 'Stop'
$repo = $PSScriptRoot
$modRoot = Join-Path $repo '(1) CIV5MPDLL'
$modDll = Join-Path $modRoot 'DLL'
$proj = Join-Path $modRoot '(1) CIV5MPDLL.civ5proj'
$userMods = Join-Path $env:USERPROFILE "Documents\My Games\Sid Meier's Civilization 5\MODS"
if (-not $ModsDir) { $ModsDir = $userMods }
if (-not $Out32) { $Out32 = Join-Path $env:TEMP 'mpdll32-release' }
if (-not $Dumpbin) {
    $Dumpbin = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.29.30133\bin\HostX64\x86\dumpbin.exe'
}
$X86Name = 'CvGameCore_Expansion2_x86.openfires.dll'
$started = Get-Date

function Say([string]$m) { Write-Host ('[release] ' + $m) -ForegroundColor Cyan }
function Ok([string]$m) { Write-Host ('[release] OK: ' + $m) -ForegroundColor Green }
function Warn([string]$m) { Write-Host ('[release] WARN: ' + $m) -ForegroundColor Yellow }
function Die([string]$m) { Write-Host ('[release] FAIL: ' + $m) -ForegroundColor Red; exit 1 }
function Hash([string]$p) { return (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash.ToLower() }

Say ('repo: ' + $repo)

# ---------------------------------------------------------------- 0. 前置检查
if (-not (Test-Path -LiteralPath $modRoot)) { Die ('没有模组工程目录: ' + $modRoot) }
if (-not (Test-Path -LiteralPath $proj)) { Die ('没有模组工程文件: ' + $proj) }
if (-not (Test-Path -LiteralPath $modDll)) { New-Item -ItemType Directory -Force -Path $modDll | Out-Null }

$dirty = @(& git -C $repo status --untracked-files=no --porcelain)
if ($dirty.Count -gt 0) { Warn ('工作区有未提交改动（' + $dirty.Count + ' 项），发布产物会带上它们') }
$ahead = (& git -C $repo rev-parse --abbrev-ref HEAD).Trim()
$hash = (& git -C $repo rev-parse --short HEAD).Trim()
Say ('分支 ' + $ahead + ' @ ' + $hash)

# 提交号写进 commit_id.inc（这个文件不提交）
$commitId = Join-Path $repo 'update_commit_id.bat'
if (Test-Path -LiteralPath $commitId) {
    & cmd.exe /c ('"' + $commitId + '"') | Out-Null
    Ok 'commit_id.inc 已更新'
}

# ---------------------------------------------------------------- 1. 64 位
if (-not $SkipX64) {
    Say ('编译 64 位（' + $Config + '）...')
    $x64Script = Join-Path $repo 'build_x64.cmd'
    $t0 = Get-Date
    & cmd.exe /c ('"' + $x64Script + '"' + ' ' + $Config) | Out-Null
    if ($LASTEXITCODE -ne 0) { Die ('build_x64.cmd 退出码 ' + $LASTEXITCODE) }
    $cfg2 = if ($Config -eq 'debug') { 'Debug' } else { 'Release' }
    $x64Out = Join-Path $repo ('BuildOutput\VS2022_' + $cfg2 + 'x64\CvGameCore_Expansion2.dll')
    if (-not (Test-Path -LiteralPath $x64Out)) { Die ('64 位构建报告成功但没有产物: ' + $x64Out) }
    Ok (('64 位 ' + [int]((Get-Date) - $t0).TotalSeconds + ' s: ' + $x64Out))
}

# ---------------------------------------------------------------- 2. 32 位（开源版）
if (-not $SkipX86) {
    Say '编译 32 位（clang-cl -m32 + 开源 FireWorks 桩）...'
    $b32 = Join-Path $repo 'tools\build32_clang.py'
    if (-not (Test-Path -LiteralPath $b32)) { Die ('没有 ' + $b32) }
    $stubs = Join-Path $env:TEMP 'vp64src1\64bit\tools\x64-dll\closedlib-stubs'
    if (-not (Test-Path -LiteralPath $stubs)) { Die ('没有桩目录 ' + $stubs + '（VP64 工具链，可用 -PluginSource 之外的 VP64_TOOLCHAIN 环境变量改）') }
    $t0 = Get-Date
    $args32 = @($b32,
        '--src', $repo, '--out', $Out32, '--jobs', $Jobs, '--keep-going',
        '--linker', 'link', '--stubs', $stubs, '--no-fireworks-lib',
        '--extra-include', (Join-Path $stubs 'common'), '--extra-include', $stubs,
        '--drop-lib', 'CvGameCoreDLLUtilWin32.lib',
        '--drop-lib', 'CvWorldBuilderMapWin32.lib',
        '--drop-lib', 'FLuaWin32.lib',
        '--extra-src', (Join-Path $stubs 'CvGameCoreDLLUtil\CvEnumSerialization.cpp'),
        '--extra-src', (Join-Path $stubs 'CvGameCoreDLLUtil\CvStringUtils.cpp'),
        '--extra-src', (Join-Path $stubs 'CvWorldBuilderMap\CvWorldBuilderMapReader.cpp'),
        '--extra-src', (Join-Path $stubs 'CvWorldBuilderMap\CvWorldBuilderMapWriter.cpp'),
        '--extra-src', (Join-Path $stubs 'CvWorldBuilderMap\CvWorldBuilderMapStubs.cpp'),
        '--extra-src', (Join-Path $stubs 'FLua\FLuaValue.cpp'),
        '--extra-src', (Join-Path $stubs 'lua51\FLua_luastate.cpp'),
        '--extra-src', (Join-Path $repo 'tools\vp32_player_vote_serialization.cpp'))
    & python @args32
    if ($LASTEXITCODE -ne 0) { Die ('build32_clang.py 退出码 ' + $LASTEXITCODE) }
    $x86Out = Join-Path $Out32 'CvGameCore_Expansion2.dll'
    if (-not (Test-Path -LiteralPath $x86Out)) { Die ('32 位构建报告成功但没有产物: ' + $x86Out) }
    Ok (('32 位 ' + [int]((Get-Date) - $t0).TotalSeconds + ' s: ' + $x86Out))
}

# ---------------------------------------------------------------- 3. 同步 DLL 到模组目录
$copied = @()
if (-not $SkipX64) {
    $vp64 = Join-Path $modDll 'VP64'
    if (-not (Test-Path -LiteralPath $vp64)) { New-Item -ItemType Directory -Force -Path $vp64 | Out-Null }
    Copy-Item -LiteralPath $x64Out -Destination (Join-Path $vp64 'CvGameCore_Expansion2_x64.dll') -Force
    $copied += (Join-Path $vp64 'CvGameCore_Expansion2_x64.dll')
    $x64Pdb = [IO.Path]::ChangeExtension($x64Out, '.pdb')
    if (Test-Path -LiteralPath $x64Pdb) {
        Copy-Item -LiteralPath $x64Pdb -Destination (Join-Path $vp64 'CvGameCore_Expansion2_x64.pdb') -Force
    }
    Say 'purity.tsv 由第 4.5 步按新的 x64 DLL 重生成'
}
if (-not $SkipX86) {
    Copy-Item -LiteralPath $x86Out -Destination (Join-Path $modDll $X86Name) -Force
    $copied += (Join-Path $modDll $X86Name)
    $x86Pdb = [IO.Path]::ChangeExtension($x86Out, '.pdb')
    if (Test-Path -LiteralPath $x86Pdb) {
        Copy-Item -LiteralPath $x86Pdb -Destination (Join-Path $modDll 'CvGameCore_Expansion2_x86.openfires.pdb') -Force
    }
}

# ---------------------------------------------------------------- 4. 插件文件
if (-not $SkipPlugin) {
    if (-not $PluginSource) {
        # 优先用独立的插件暂存区（不依赖现网部署），其次才是 MODS 里最新的部署目录
        $stash = Join-Path (Split-Path $repo -Parent) '_review_tmp\vp64-plugin'
        if (Test-Path -LiteralPath (Join-Path $stash 'CvGameCore_Expansion2.dll')) {
            $PluginSource = $stash
        }
        else {
            $cand = Get-ChildItem -LiteralPath $ModsDir -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -like '(1) CIV5MPDLL*' } | Sort-Object LastWriteTime -Descending
            if ($cand.Count -eq 0) { Die ('没有插件来源：先建 _review_tmp\vp64-plugin，或用 -PluginSource 指定') }
            $PluginSource = Join-Path $cand[0].FullName 'DLL'
        }
    }
    if (-not (Test-Path -LiteralPath $PluginSource)) { Die ('插件来源不存在: ' + $PluginSource) }
    Say ('插件来源: ' + $PluginSource)

    $pluginFiles = @(
        @('CvGameCore_Expansion2.dll', 'CvGameCore_Expansion2.dll'),
        @('shell_composite.dll', 'shell_composite.dll'),
        @('shell_composite.ini', 'shell_composite.ini'),
        @('shell_composite.sha256', 'shell_composite.sha256'),
        @('vp64helper.exe', 'vp64helper.exe'),
        @('VP64\server.exe', 'VP64\server.exe'),
        @('VP64\CvGameDatabase_x64.dll', 'VP64\CvGameDatabase_x64.dll'),
        @('VP64\CvLocalization_x64.dll', 'VP64\CvLocalization_x64.dll'),
        @('VP64\lua51_x64.dll', 'VP64\lua51_x64.dll'),
        @('VP64\purity.tsv', 'VP64\purity.tsv'))
    foreach ($pair in $pluginFiles) {
        $from = Join-Path $PluginSource $pair[0]
        if (-not (Test-Path -LiteralPath $from)) { Warn ('插件缺件，跳过: ' + $pair[0]); continue }
        $to = Join-Path $modDll $pair[1]
        $parent = Split-Path -Parent $to
        if (-not (Test-Path -LiteralPath $parent)) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
        Copy-Item -LiteralPath $from -Destination $to -Force
        $copied += $to
    }

    # vpproxy.ini：保留来源里的 mode，fallback_dll 指向这次的 32 位产物
    $iniFrom = Join-Path $PluginSource 'vpproxy.ini'
    $iniTo = Join-Path $modDll 'vpproxy.ini'
    $lines = @('mode=off', ('fallback_dll=' + $X86Name), 'x64_dir=VP64', 'loc_db=none', 'dll_logs=1')
    if (Test-Path -LiteralPath $iniFrom) {
        $src = Get-Content -LiteralPath $iniFrom
        $mode = $src | Where-Object { $_ -match '^\s*mode\s*=' } | Select-Object -First 1
        if ($mode) { $lines[0] = $mode.Trim() }
    }
    $lines | Set-Content -LiteralPath $iniTo -Encoding ascii
    $copied += $iniTo

    # composite 与代理必须配对，否则启动即 composite-refused
    $shaFile = Join-Path $modDll 'shell_composite.sha256'
    $compFile = Join-Path $modDll 'shell_composite.dll'
    if ((Test-Path -LiteralPath $shaFile) -and (Test-Path -LiteralPath $compFile)) {
        $want = (Select-String -LiteralPath $shaFile -Pattern '^composite\s+([0-9a-fA-F]{64})' | Select-Object -First 1)
        if ($want) {
            $actual = Hash $compFile
            if ($actual -ne $want.Matches[0].Groups[1].Value.ToLower()) {
                Die ('shell_composite.dll 与 shell_composite.sha256 不配对（proxy/tools/shell_manifest.py write 重写清单）')
            }
        }
        $wantProxy = (Select-String -LiteralPath $shaFile -Pattern '^proxy\s+([0-9a-fA-F]{64})' | Select-Object -First 1)
        $proxyFile = Join-Path $modDll 'CvGameCore_Expansion2.dll'
        if ($wantProxy -and (Test-Path -LiteralPath $proxyFile)) {
            if ((Hash $proxyFile) -ne $wantProxy.Matches[0].Groups[1].Value.ToLower()) {
                Die '代理 DLL 与 shell_composite.sha256 里记录的 proxy 不一致'
            }
        }
        Ok 'composite / proxy 哈希配对'
    }
}

# ---------------------------------------------------------------- 4.5 purity.tsv 跟随新的 x64 DLL
if ((-not $SkipX64) -and (-not $SkipPurity)) {
    $toolchain = $env:VP64_TOOLCHAIN
    if (-not $toolchain) { $toolchain = Join-Path $env:TEMP 'vp64src1' }
    $derive = Join-Path $toolchain '64bit\proxy\tools\derive_purity.py'
    if (Test-Path -LiteralPath $derive) {
        $purityOut = Join-Path $env:TEMP 'mpdll-purity'
        if (Test-Path -LiteralPath $purityOut) { Remove-Item -LiteralPath $purityOut -Recurse -Force }
        New-Item -ItemType Directory -Force -Path $purityOut | Out-Null
        Say '按新的 x64 DLL 推导 purity.tsv ...'
        & python -I $derive --src $repo --dll $x64Out --out $purityOut --commit $hash | Out-Null
        $tsv = Join-Path $purityOut 'purity.tsv'
        if (($LASTEXITCODE -eq 0) -and (Test-Path -LiteralPath $tsv)) {
            $vp64Dir = Join-Path $modDll 'VP64'
            if (-not (Test-Path -LiteralPath $vp64Dir)) { New-Item -ItemType Directory -Force -Path $vp64Dir | Out-Null }
            Copy-Item -LiteralPath $tsv -Destination (Join-Path $vp64Dir 'purity.tsv') -Force
            Ok 'purity.tsv 已重生成'
        }
        else { Warn ('purity 推导失败（退出码 ' + $LASTEXITCODE + '），保留现有 purity.tsv') }
    }
    else { Warn ('没有 derive_purity.py，跳过 purity 重生成: ' + $derive) }
}

# ---------------------------------------------------------------- 5. ABI 校验
if (-not $SkipAbiCheck) {
    if (-not (Test-Path -LiteralPath $Dumpbin)) { Warn ('找不到 dumpbin，跳过 ABI 校验: ' + $Dumpbin) }
    else {
        $targets = @()
        if (-not $SkipX86) { $targets += (Join-Path $modDll $X86Name) }
        if (-not $SkipX64) { $targets += (Join-Path $modDll 'VP64\CvGameCore_Expansion2_x64.dll') }
        foreach ($dll in $targets) {
            if (-not (Test-Path -LiteralPath $dll)) { continue }
            $leaf = Split-Path $dll -Leaf
            $imports = & $Dumpbin /imports $dll 2>&1 | Out-String
            # 32 位必须只依赖 v90 CRT（STL 布局与游戏主程序一致）；x64 用现代 CRT 属正常。
            if ($leaf -eq $X86Name) {
                $bad = @('VCRUNTIME140', 'ucrtbase', 'api-ms-win-crt', 'MSVCP140') | Where-Object { $imports -match $_ }
                if ($bad.Count -gt 0) { Die ($leaf + ' 混进了现代 CRT: ' + ($bad -join ', ')) }
                if ($imports -notmatch 'MSVCR90') { Die ($leaf + ' 没有导入 MSVCR90，STL ABI 不对，不能发布') }
            }
            $exports = & $Dumpbin /exports $dll 2>&1 | Out-String
            if ($exports -notmatch 'DllGetGameContext') { Die ((Split-Path $dll -Leaf) + ' 没有导出 DllGetGameContext') }
            Ok ((Split-Path $dll -Leaf) + ' ABI 通过')
        }
    }
}

# ---------------------------------------------------------------- 6. 打包
if ($Pack) {
    $builder = Join-Path (Split-Path $repo -Parent) 'civ5-mod-builder.exe'
    if (-not (Test-Path -LiteralPath $builder)) { Die ('没有打包工具: ' + $builder) }
    Remove-Item Env:ELECTRON_RUN_AS_NODE -ErrorAction SilentlyContinue

    # 基础工程只含「纯 32 位」内容（CI 只编 32 位并打包，工程里不能引用它不存在的插件文件）；
    # 发布包要带插件，所以这里生成一份发布专用工程再打包。
    $relProj = Join-Path $modRoot '(1) CIV5MPDLL.release.civ5proj'
    $nl = [string][char]10
    $relFiles = @(
        'DLL/CvGameCore_Expansion2_x86.openfires.dll',
        'DLL/shell_composite.dll',
        'DLL/shell_composite.ini',
        'DLL/shell_composite.sha256',
        'DLL/vp64helper.exe',
        'DLL/vpproxy.ini',
        'DLL/VP64/CvGameCore_Expansion2_x64.dll',
        'DLL/VP64/CvGameDatabase_x64.dll',
        'DLL/VP64/CvLocalization_x64.dll',
        'DLL/VP64/lua51_x64.dll',
        'DLL/VP64/purity.tsv',
        'DLL/VP64/server.exe')
    $block = ''
    foreach ($n in $relFiles) {
        $block += '    <Content Include="' + $n + '">' + $nl + '      <SubType>Lua</SubType>' + $nl + '      <ImportIntoVFS>False</ImportIntoVFS>' + $nl + '    </Content>' + $nl
    }
    $base = [IO.File]::ReadAllText($proj)
    $anchor = '    <Content Include="DLL/CvGameCore_Expansion2.dll">'
    $i = $base.IndexOf($anchor)
    if ($i -lt 0) { Die '发布工程：找不到 DLL/CvGameCore_Expansion2.dll 条目' }
    $tail = '    </Content>' + $nl
    $j = $base.IndexOf($tail, $i)
    if ($j -lt 0) { Die '发布工程：条目结构不认识' }
    $base = $base.Insert($j + $tail.Length, $block)
    $base = $base.Replace('    <Folder Include="DLL" />' + $nl, '    <Folder Include="DLL" />' + $nl + '    <Folder Include="DLL/VP64" />' + $nl)
    [IO.File]::WriteAllText($relProj, $base, (New-Object System.Text.UTF8Encoding($false)))
    Say ('发布工程: ' + (Split-Path $relProj -Leaf))

    Say ('打包到 ' + $ModsDir)
    & $builder --from $relProj --to $ModsDir
    if ($LASTEXITCODE -ne 0) { Die ('civ5-mod-builder 退出码 ' + $LASTEXITCODE) }
    $xml = [xml](Get-Content -LiteralPath $proj -Raw)
    # 工程文件带默认命名空间，XPath 里要带前缀才行：直接用元素名取
    $version = ($xml.GetElementsByTagName('ModVersion')[0].InnerText).Trim()
    $packed = Join-Path $ModsDir ('(1) CIV5MPDLL (v ' + $version + ')')
    if ($Stamp -and (Test-Path -LiteralPath $packed)) {
        $stamped = $packed + '-' + $hash
        if (Test-Path -LiteralPath $stamped) { Remove-Item -LiteralPath $stamped -Recurse -Force }
        Rename-Item -LiteralPath $packed -NewName (Split-Path $stamped -Leaf)
        $packed = $stamped
    }
    Ok ('已打包: ' + $packed)
}

# ---------------------------------------------------------------- 7. 汇总
Say ('完成，用时 ' + [int]((Get-Date) - $started).TotalSeconds + ' s')
foreach ($f in ($copied | Select-Object -Unique)) {
    if (Test-Path -LiteralPath $f) {
        $i = Get-Item -LiteralPath $f
        Write-Host ('  {0,10:N0} B  {1}  {2}' -f $i.Length, (Get-Date $i.LastWriteTime -Format 'HH:mm:ss'), $f)
    }
}
if (-not $SkipX86 -and (Test-Path -LiteralPath (Join-Path $modDll $X86Name))) {
    Write-Host ('  32 位 sha256: ' + (Hash (Join-Path $modDll $X86Name)))
}
if (-not $SkipX64 -and (Test-Path -LiteralPath (Join-Path $modDll 'VP64\CvGameCore_Expansion2_x64.dll'))) {
    Write-Host ('  64 位 sha256: ' + (Hash (Join-Path $modDll 'VP64\CvGameCore_Expansion2_x64.dll')))
}
Write-Host '提示：发布前清缓存（civ5-clear-cache 技能），并各跑一次 mode=off / mode=on 冒烟。'
exit 0

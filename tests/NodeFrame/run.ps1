param(
    [Parameter(Mandatory)][string]$BuildRoot,
    [string]$Jom = 'jom.exe',
    [switch]$OpenGL,
    [switch]$Maps,
    [switch]$Plugins,
    [switch]$Quick,
    [string]$QtSoftwareRoot
)

$ErrorActionPreference = 'Stop'
$quickOnly = $Quick -and !$Plugins -and !$Maps -and !$OpenGL
if ($Plugins) { $Maps = $true }
if ($Quick) { $Maps = $true }
if ($Maps) { $OpenGL = $true }
if ($QtSoftwareRoot -and !$OpenGL) { throw '-QtSoftwareRoot 仅用于显式 OpenGL、地图、插件或 Quick 验证' }

function Set-NodeFrameLink([string]$Source, [string]$Link) {
    if (!(Test-Path -LiteralPath $Link) -or
        (Get-FileHash -LiteralPath $Link).Hash -ne (Get-FileHash -LiteralPath $Source).Hash) {
        [void](New-Item -ItemType HardLink -Path $Link -Target $Source -Force)
    }
}

function Set-NodeFrameData([string]$Directory, [string]$Source) {
    $data = Join-Path $Directory 'Data'
    if (!(Test-Path -LiteralPath $data)) {
        [void](New-Item -ItemType Junction -Path $data -Target $Source)
    }
    if ((Get-Item -LiteralPath $data).Target -ne $Source) {
        throw "测试目录 Data 未指向当前项目数据 $Source"
    }
}
$root = (Resolve-Path -LiteralPath "$PSScriptRoot/../..").Path
$build = (Resolve-Path -LiteralPath $BuildRoot).Path
$qmakeLine = Select-String -LiteralPath "$build/Makefile" -Pattern '^QMAKE\s*=\s*(.+)$' | Select-Object -First 1
if (!$qmakeLine) { throw "找不到现有构建目录的 qmake 配置 $build/Makefile" }
$qmake = $qmakeLine.Matches[0].Groups[1].Value.Trim().Trim('"')
$out = New-Item -ItemType Directory -Force -Path "$build/tests/NodeFrame"

Push-Location -LiteralPath $out.FullName
try {
    & $qmake -o Makefile "$PSScriptRoot/NodeFrame.pro" -spec win32-msvc 'CONFIG+=debug'
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    & $Jom -f Makefile.Debug
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}

# 路径来自 qmake 实际解析的 Path.pri。仅调整本次测试的 DLL 搜索顺序。
$gl = (Get-Content -LiteralPath "$out/NodeFrame.sdk" -Raw).Trim()
if (!(Test-Path -LiteralPath "$gl/osgEarthd.dll")) { throw "未找到调试库 $gl/osgEarthd.dll" }
Add-Type -TypeDefinition 'using System.Runtime.InteropServices;
public static class NodeFrameLoader {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)]
    public static extern bool SetDllDirectory(string path);
}'
$originalPath = $env:Path
$originalLib = $env:NODEFRAME_LIB
$originalGLTest = $env:NODEFRAME_OPENGL
$originalMapRoot = $env:NODEFRAME_MAP_RUNTIME
$originalPluginRoot = $env:NODEFRAME_PLUGIN_RUNTIME
$originalProjLib = $env:PROJ_LIB
$originalProjData = $env:PROJ_DATA
$originalGdalData = $env:GDAL_DATA
$originalQtOpenGL = $env:QT_OPENGL
$originalSoftwareGL = $env:NODEFRAME_QT_SOFTWARE_GL
$softwareRun = $null
$softwareParent = $null
$softwareLink = $null
$softwareExe = $null
Push-Location -LiteralPath "$root/../Bin"
try {
    if (![NodeFrameLoader]::SetDllDirectory($gl)) { throw "设置 DLL 目录失败 $gl" }
    $env:NODEFRAME_LIB = Join-Path $root 'Lib'
    $env:NODEFRAME_OPENGL = if ($OpenGL) { '1' } else { '0' }
    $env:NODEFRAME_MAP_RUNTIME = $null
    $env:NODEFRAME_PLUGIN_RUNTIME = $null
    $searchPath = "$PWD;$originalPath"
    if ($Maps) {
        # 只在测试构建目录组合现有本地插件，不改动共享 Bin 内的 DLL 和数据。
        $runtime = Join-Path $out.FullName 'map-runtime'
        $plotPlugins = Join-Path $runtime 'MapPlugin/Plot'
        [void](New-Item -ItemType Directory -Force -Path $plotPlugins)
        $sourceData = (Resolve-Path -LiteralPath './Data').Path
        $env:PROJ_LIB = Split-Path -Parent (Resolve-Path -LiteralPath "$sourceData/ProjData/proj.db").Path
        $env:PROJ_DATA = $env:PROJ_LIB
        $env:GDAL_DATA = (Resolve-Path -LiteralPath "$sourceData/GdalData").Path
        Set-NodeFrameData $runtime $sourceData
        $inputs = @(
            "$root/Lib/Plotd.dll"
            "$root/Lib/Toold.dll"
            "$PWD/MapPlugin/Plot/NodeFactory.dll"
            foreach ($module in 'Map','MapShape','SceneShape','SatelliteShow','SpaceBackGround') {
                "$build/Plot/$module/debug/${module}d.dll"
            }
        )
        foreach ($inputPath in $inputs) {
            $source = Get-Item -LiteralPath $inputPath
            $dest = if ($source.Name -in 'Plotd.dll','Toold.dll') { $runtime } else { $plotPlugins }
            Set-NodeFrameLink $source.FullName (Join-Path $dest $source.Name)
        }
        $env:NODEFRAME_MAP_RUNTIME = $runtime
    }
    if ($Plugins) {
        # 故障样例仅操作测试专用目录。PATH 中保留正常插件，验证找不到指定文件时不会借用它们。
        $fixture = Join-Path $out.FullName 'plugin-runtime'
        $plot = Join-Path $fixture 'MapPlugin/Plot'
        $tools = Join-Path $fixture 'MapPlugin/Tool'
        foreach ($path in $plot,$tools,"$fixture/no-tool","$fixture/bad-tool") {
            [void](New-Item -ItemType Directory -Force -Path $path)
        }
        Set-NodeFrameData $fixture $sourceData
        foreach ($dir in $fixture,"$fixture/no-tool","$fixture/bad-tool") {
            Set-NodeFrameLink "$root/Lib/Plotd.dll" "$dir/Plotd.dll"
        }
        Set-NodeFrameLink "$root/Lib/Toold.dll" "$fixture/Toold.dll"
        Set-NodeFrameLink "$root/Lib/Plotd.dll" "$fixture/bad-tool/Toold.dll"
        foreach ($file in 'NodeFactory.dll','Mapd.dll','SpaceBackGroundd.dll','SatelliteShowd.dll') {
            Set-NodeFrameLink "$plotPlugins/$file" "$plot/$file"
        }
        foreach ($file in 'SceneShaped.dll','MapShaped.dll') {
            if (Test-Path -LiteralPath "$plot/$file") {
                Rename-Item -LiteralPath "$plot/$file" -NewName "$file.pending"
            }
            Set-NodeFrameLink "$plotPlugins/$file" "$plot/$file.pending"
        }
        foreach ($module in 'Pick','Analysis','Measure') {
            Set-NodeFrameLink "$build/Tool/$module/debug/${module}d.dll" "$tools/${module}d.dll"
        }
        Set-NodeFrameLink "$root/Lib/Plotd.dll" "$tools/NotToold.dll"
        # 保留坏行、重复冲突、越目录名称以及没有换行符的末行。
        $manifest = @(
            'IPointPick Pick', 'IntersectionPick Pick', '', 'Malformed',
            'Conflict Pick', 'Conflict Measure', 'BadPath ../Pick',
            'IViewAnalysis Analysis', 'IMeasure Measure',
            'WrongExport NotTool', 'Missing Absent'
        )
        Set-Content -LiteralPath "$tools/ToolFactory.dll" -Value ($manifest -join "`n") -NoNewline -Encoding utf8NoBOM
        # 独立反向故障：MapShape 可加载，SceneShape 尚未安装。使用独立库名，
        # 避免 Windows 复用之前地图回归已加载的同名模块。
        $shapeRuntime = Join-Path $fixture 'mapshape-only'
        $shapePlot = Join-Path $shapeRuntime 'MapPlugin/Plot'
        [void](New-Item -ItemType Directory -Force -Path $shapePlot)
        [void](New-Item -ItemType Directory -Force -Path "$shapeRuntime/MapPlugin/Tool")
        Set-NodeFrameData $shapeRuntime $sourceData
        foreach ($file in 'Plotd.dll','Toold.dll') {
            Set-NodeFrameLink "$root/Lib/$file" "$shapeRuntime/$file"
        }
        Set-NodeFrameLink "$plotPlugins/Mapd.dll" "$shapePlot/Mapd.dll"
        Set-NodeFrameLink "$plotPlugins/MapShaped.dll" "$shapePlot/MapShapeDependencyd.dll"
        if (Test-Path -LiteralPath "$shapePlot/SceneShapeDependencyd.dll") {
            Rename-Item -LiteralPath "$shapePlot/SceneShapeDependencyd.dll" -NewName 'SceneShapeDependencyd.dll.pending'
        }
        Set-NodeFrameLink "$plotPlugins/SceneShaped.dll" "$shapePlot/SceneShapeDependencyd.dll.pending"
        if (Test-Path -LiteralPath "$shapePlot/SceneImageDependencyd.dll") {
            Rename-Item -LiteralPath "$shapePlot/SceneImageDependencyd.dll" -NewName 'SceneImageDependencyd.dll.pending'
        }
        Set-NodeFrameLink "$plotPlugins/SceneShaped.dll" "$shapePlot/SceneImageDependencyd.dll.pending"
        $shapeManifest = @(
            'IMap2D Map', 'IMapUser Map',
            'IMapLocation MapShapeDependency', 'IMapPoint MapShapeDependency',
            'IMapLine MapShapeDependency', 'IMapPolygon MapShapeDependency',
            'IMapPolygon3D MapShapeDependency',
            'IPoint SceneShapeDependency', 'ILine SceneShapeDependency',
            'IPolygon SceneShapeDependency', 'IPolygon3D SceneShapeDependency',
            'ILabel SceneShapeDependency', 'IImage SceneImageDependency'
        )
        Set-Content -LiteralPath "$shapePlot/NodeFactory.dll" -Value ($shapeManifest -join "`n") -Encoding utf8NoBOM
        Set-Content -LiteralPath "$shapeRuntime/MapPlugin/Tool/ToolFactory.dll" -Value '' -Encoding utf8NoBOM
        $env:NODEFRAME_PLUGIN_RUNTIME = $fixture
        $searchPath = "$plotPlugins;$searchPath"
    }
    $env:Path = "$gl;$root/Lib;$(Split-Path -Parent $qmake);$searchPath"
    $testExecutable = Join-Path $out.FullName 'NodeFramed.exe'
    if ($QtSoftwareRoot) {
        $softwareDll = (Get-Item -LiteralPath (Join-Path (Split-Path -Parent $qmake) 'opengl32sw.dll')).FullName
        $parentDirectory = Get-Item -LiteralPath $QtSoftwareRoot
        if (!$parentDirectory.PSIsContainer) { throw '-QtSoftwareRoot 必须是现有可写临时目录' }
        $softwareParent = $parentDirectory.FullName
        if ($softwareParent -ne [IO.Path]::GetPathRoot($softwareParent)) {
            $softwareParent = $softwareParent.TrimEnd([char[]]'\/')
        }
        if ([IO.Path]::GetPathRoot($softwareParent) -ne [IO.Path]::GetPathRoot($softwareDll)) {
            throw '-QtSoftwareRoot 必须与本次 Qt 的 opengl32sw.dll 位于同一卷，以建立硬链接'
        }
        $softwareRun = Join-Path $softwareParent ("NodeFrame-" + [Guid]::NewGuid().ToString('N'))
        [void](New-Item -ItemType Directory -Path $softwareRun)
        $softwareLink = Join-Path $softwareRun 'opengl32.dll'
        $softwareExe = Join-Path $softwareRun 'NodeFramed.exe'
        [void](New-Item -ItemType HardLink -Path $softwareLink -Target $softwareDll)
        Copy-Item -LiteralPath $testExecutable -Destination $softwareExe
        $testExecutable = $softwareExe
        $env:QT_OPENGL = 'desktop'
        $env:NODEFRAME_QT_SOFTWARE_GL = '1'
        Write-Output "NodeFrame software GL executable: $testExecutable"
    }
    $result = 0
    if (!$quickOnly) {
        $testOutput = & $testExecutable 2>&1
        $result = $LASTEXITCODE
        $testOutput | ForEach-Object { Write-Output $_.ToString() }
        if ($Plugins -and $result -eq 0 -and !($testOutput -match '^NodeFrame Plugins: PASS')) {
            throw '未收到插件与多场景回归成功回执'
        }
        if ($Maps -and $result -eq 0 -and !($testOutput -match '^NodeFrame Maps: PASS')) {
            throw '未收到地图切换回归成功回执'
        }
        if ($OpenGL -and $result -eq 0) {
            # OSG 会自行读取 GL 错误并输出警告，进程退出码仍可能为零。
            if (!($testOutput -match '^NodeFrame OpenGL: PASS') -or
                ($testOutput -match 'detected OpenGL error')) {
                throw '未收到有效的离屏渲染成功回执，或 OSG 检测到 OpenGL 错误'
            }
        }
    }
    if (($Plugins -or $Quick) -and $result -eq 0) {
        # CheckPC 会改变 DLL 内的全局数据路径，Quick 在整轮插件→地图回归后用独立进程运行。
        # Data 本身是本地目录；只联接资源子目录，故意不创建 Log，避免共享数据写入。
        $quickRuntime = Join-Path $out.FullName 'quick-runtime'
        $quickData = Join-Path $quickRuntime 'Data'
        [void](New-Item -ItemType Directory -Force -Path $quickData)
        # 当前用例只有用户场景和点几何，仅需实际着色器资源。
        if (!(Test-Path -LiteralPath "$quickData/GLSL")) {
            [void](New-Item -ItemType Junction -Path "$quickData/GLSL" -Target "$sourceData/GLSL")
        }
        if (!(Test-Path -LiteralPath "$quickRuntime/MapPlugin")) {
            [void](New-Item -ItemType Junction -Path "$quickRuntime/MapPlugin" -Target "$runtime/MapPlugin")
        }
        foreach ($file in 'Plotd.dll','Toold.dll') {
            Set-NodeFrameLink "$root/Lib/$file" "$quickRuntime/$file"
        }
        $env:NODEFRAME_MAP_RUNTIME = $quickRuntime
        $quickOutput = & $testExecutable --quick-lifecycle 2>&1
        $result = $LASTEXITCODE
        $quickOutput | ForEach-Object { Write-Output $_.ToString() }
        if ($result -eq 0 -and (!($quickOutput -match '^NodeFrame Quick: PASS') -or
            ($quickOutput -match 'detected OpenGL error'))) {
            throw '未收到有效的 Qt Quick 渲染器重建成功回执，或 OSG 检测到 OpenGL 错误'
        }
    }
} finally {
    [void][NodeFrameLoader]::SetDllDirectory($null)
    $env:NODEFRAME_LIB = $originalLib
    $env:NODEFRAME_OPENGL = $originalGLTest
    $env:NODEFRAME_MAP_RUNTIME = $originalMapRoot
    $env:NODEFRAME_PLUGIN_RUNTIME = $originalPluginRoot
    $env:PROJ_LIB = $originalProjLib
    $env:PROJ_DATA = $originalProjData
    $env:GDAL_DATA = $originalGdalData
    $env:QT_OPENGL = $originalQtOpenGL
    $env:NODEFRAME_QT_SOFTWARE_GL = $originalSoftwareGL
    $env:Path = $originalPath
    Pop-Location
    if ($softwareRun -and (Test-Path -LiteralPath $softwareRun)) {
        $resolvedRun = (Get-Item -LiteralPath $softwareRun).FullName
        if ([IO.Path]::GetDirectoryName($resolvedRun) -ne $softwareParent -or
            [IO.Path]::GetFileName($resolvedRun) -notmatch '^NodeFrame-[0-9a-f]{32}$') {
            throw '拒绝清理：软件 GL 临时目录不属于本轮指定根目录'
        }
        foreach ($temporaryFile in @($softwareExe,$softwareLink)) {
            if ($temporaryFile -and (Test-Path -LiteralPath $temporaryFile)) {
                if ([IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($temporaryFile)) -ne $resolvedRun) {
                    throw '拒绝清理：软件 GL 临时文件超出本轮目录'
                }
                Remove-Item -LiteralPath $temporaryFile -Force
            }
        }
        if (@(Get-ChildItem -LiteralPath $resolvedRun -Force).Count -eq 0) {
            Remove-Item -LiteralPath $resolvedRun -Force
        } else {
            Write-Output "保留包含其他文件的软件 GL 临时目录: $resolvedRun"
        }
    }
}
exit $result

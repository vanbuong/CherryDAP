<#
Creates the e2 studio debug configurations for both cores of an RA8P1 dual-core project.

  powershell -ExecutionPolicy Bypass -File new-dual-launch.ps1 <M85 project folder> <M33 project folder>

It writes four .launch files into the M85 project folder (start only "<name> dual-core") and copies
ra8p1_dual.py and pyocd-dual.yaml into the PyOCD folder.
#>
param(
    [Parameter(Mandatory = $true)] [string] $Cpu0,
    [Parameter(Mandatory = $true)] [string] $Cpu1,
    [string] $PyOcd = 'E:\RT-ThreadStudio\repo\Extract\Debugger_Support_Packages\RealThread\PyOCD\0.3.2',
    [string] $Gdb = 'E:\RT-ThreadStudio\repo\Extract\ToolChain_Support_Packages\ARM\GNU_Tools_for_ARM_Embedded_Processors\10.2.1\bin\arm-none-eabi-gdb.exe',
    [string] $Name
)
$ErrorActionPreference = 'Stop'

function Get-Project([string] $folder) {
    if (-not (Test-Path -LiteralPath (Join-Path $folder '.project'))) { throw "This is not a project folder: $folder" }
    $folder = (Resolve-Path -LiteralPath $folder).ProviderPath
    $project = ([xml](Get-Content -Raw -LiteralPath (Join-Path $folder '.project'))).projectDescription.name
    # the build folder is Debug, unless only another one holds an .elf file
    $elf = Get-ChildItem -LiteralPath $folder -Directory |
        Sort-Object { $_.Name -ne 'Debug' }, Name |
        ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -File | Where-Object { $_.Extension -eq '.elf' } |
            Sort-Object LastWriteTime -Descending } |
        Select-Object -First 1
    if ($elf) {
        $program = $elf.Directory.Name + '/' + $elf.Name
    } else {
        $program = "Debug/$project.elf"
        Write-Warning "$project is not built yet: assuming $program"
    }
    [pscustomobject]@{ Name = $project; Folder = $folder; Program = $program }
}

function Write-Launch([string] $file, [string] $type, $attributes) {
    $lines = @('<?xml version="1.0" encoding="UTF-8" standalone="no"?>', "<launchConfiguration type=`"$type`">")
    foreach ($key in $attributes.Keys) {
        $value = $attributes[$key]
        if ($value -is [array]) {
            $lines += "    <listAttribute key=`"$key`">"
            foreach ($item in $value) {
                $lines += '        <listEntry value="' + [Security.SecurityElement]::Escape($item) + '"/>'
            }
            $lines += '    </listAttribute>'
            continue
        }
        if ($value -is [bool]) { $kind = 'boolean'; $text = $value.ToString().ToLower() }
        elseif ($value -is [int]) { $kind = 'int'; $text = "$value" }
        else { $kind = 'string'; $text = [Security.SecurityElement]::Escape($value).Replace("`n", '&#10;') }
        $lines += "    <${kind}Attribute key=`"$key`" value=`"$text`"/>"
    }
    $lines += '</launchConfiguration>'
    [IO.File]::WriteAllText($file, ($lines -join "`n") + "`n", (New-Object Text.UTF8Encoding $false))
    Write-Host "  $file"
}

function Write-GdbLaunch([string] $file, $project, [int] $port, [bool] $load, [string] $init, [string] $run, [int] $build) {
    $jtag = 'org.eclipse.cdt.debug.gdbjtag.core.'
    Write-Launch $file 'org.eclipse.cdt.debug.gdbjtag.launchConfigurationType' ([ordered]@{
        "${jtag}delay"                    = 0
        "${jtag}doHalt"                   = $false
        "${jtag}doReset"                  = $false
        "${jtag}imageFileName"            = ''
        "${jtag}imageOffset"              = ''
        "${jtag}initCommands"             = $init
        "${jtag}ipAddress"                = 'localhost'
        "${jtag}jtagDevice"               = 'Generic TCP/IP'
        "${jtag}jtagDeviceId"             = 'org.eclipse.cdt.debug.gdbjtag.core.jtagdevice.genericDevice'
        "${jtag}loadImage"                = $load
        "${jtag}loadSymbols"              = $true
        "${jtag}pcRegister"               = ''
        "${jtag}portNumber"               = $port
        "${jtag}runCommands"              = $run
        "${jtag}setPcRegister"            = $false
        "${jtag}setResume"                = $true
        "${jtag}setStopAt"                = $true
        "${jtag}stopAt"                   = 'main'
        "${jtag}symbolsFileName"          = ''
        "${jtag}symbolsOffset"            = ''
        "${jtag}useFileForImage"          = $false
        "${jtag}useFileForSymbols"        = $false
        "${jtag}useProjBinaryForImage"    = $true
        "${jtag}useProjBinaryForSymbols"  = $true
        "${jtag}useRemoteTarget"          = $true
        'org.eclipse.cdt.dsf.gdb.DEBUG_NAME' = $Gdb
        'org.eclipse.cdt.dsf.gdb.UPDATE_THREADLIST_ON_SUSPEND' = $false
        'org.eclipse.cdt.launch.ATTR_BUILD_BEFORE_LAUNCH_ATTR' = $build
        'org.eclipse.cdt.launch.PROGRAM_NAME' = $project.Program
        'org.eclipse.cdt.launch.PROJECT_ATTR' = $project.Name
        'org.eclipse.cdt.launch.PROJECT_BUILD_CONFIG_AUTO_ATTR' = $false
        'org.eclipse.cdt.launch.PROJECT_BUILD_CONFIG_ID_ATTR' = ''
        'org.eclipse.debug.core.MAPPED_RESOURCE_PATHS' = @('/' + $project.Name)
        'org.eclipse.debug.core.MAPPED_RESOURCE_TYPES' = @('4')
        'org.eclipse.dsf.launch.MEMORY_BLOCKS' = "<?xml version=`"1.0`" encoding=`"UTF-8`" standalone=`"no`"?>`n<memoryBlockExpressionList context=`"reserved-for-future-use`"/>`n"
    })
}

$m85 = Get-Project $Cpu0
$m33 = Get-Project $Cpu1
if (-not $Name) { $Name = $m85.Name -replace '_?CPU0$', '' }

$pack = Join-Path (Split-Path -Parent $PyOcd) 'Renesas.RA_DFP.6.4.0'
$server = Join-Path $PyOcd 'pyocd.exe'
foreach ($path in $server, $Gdb, $pack) {
    if (-not (Test-Path -LiteralPath $path)) { throw "Not found: $path" }
}
Write-Host "Copied to ${PyOcd}:"
foreach ($file in 'ra8p1_dual.py', 'pyocd-dual.yaml') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $PyOcd -Force
    Write-Host "  $file"
}

Write-Host "M85: $($m85.Name), $($m85.Program)"
Write-Host "M33: $($m33.Name), $($m33.Program)"
Write-Host 'Created:'
$base = Join-Path $m85.Folder $Name

Write-Launch "$base pyOCD.launch" 'org.eclipse.ui.externaltools.ProgramLaunchConfigurationType' ([ordered]@{
    'org.eclipse.ui.externaltools.ATTR_LAUNCH_CONFIGURATION_BUILD_SCOPE' = '${none}'
    'org.eclipse.ui.externaltools.ATTR_LOCATION' = $server
    'org.eclipse.ui.externaltools.ATTR_TOOL_ARGUMENTS' = 'gdbserver --config=pyocd-dual.yaml -t r7ka8p1kf'
    'org.eclipse.ui.externaltools.ATTR_WORKING_DIRECTORY' = $PyOcd
})

# The M85 session downloads both programs. GDB needs forward slashes in the path.
$other = ($m33.Folder + '/' + $m33.Program).Replace('\', '/')
$access = "set mem inaccessible-by-default off`n"
Write-GdbLaunch "$base M85.launch" $m85 3333 $true "${access}monitor reset halt`n" "load `"$other`"`nmonitor reset halt`n" 2
# The M33 is not built here, because its program has been downloaded already.
Write-GdbLaunch "$base M33.launch" $m33 3334 $false $access '' 0

$group = [ordered]@{}
$index = 0
foreach ($part in @(
        @('pyOCD', 'run', 'OUTPUT_REGEXP', 'Ready to debug'),
        @('M85', 'debug', 'NONE', ''),
        @('M33', 'debug', 'NONE', ''))) {
    $key = "org.eclipse.debug.core.launchGroup.$index"
    $group["$key.action"] = $part[2]
    if ($part[3]) { $group["$key.actionParam"] = $part[3] }
    $group["$key.adoptIfRunning"] = $false
    $group["$key.enabled"] = $true
    $group["$key.mode"] = $part[1]
    $group["$key.name"] = "$Name $($part[0])"
    $index++
}
$group['org.eclipse.debug.ui.favoriteGroups'] = @('org.eclipse.debug.ui.launchGroup.debug')
Write-Launch "$base dual-core.launch" 'org.eclipse.debug.core.groups.GroupLaunchConfigurationType' $group

Write-Host ''
Write-Host "In e2 studio: select $($m85.Name), press F5, then start `"$Name dual-core`" with the debug button."

# Elevated end-to-end test: real bind links through BindLinkExplorer.exe.
# Run as admin:  powershell -ExecutionPolicy Bypass -File tests\e2e.ps1 [-Bin build\Release]
param([string]$Bin = "$PSScriptRoot\..\build\Release")

$env:BL_NO_UI = '1'
$exe  = (Resolve-Path (Join-Path $Bin 'BindLinkExplorer.exe')).Path
$test = (Resolve-Path (Join-Path $Bin 'test_core.exe')).Path
$dll  = (Resolve-Path (Join-Path $Bin 'BindLinkShell.dll')).Path
$name = 'Fot' + [char]0x00F6                       # non-ASCII on purpose
$root = Join-Path $env:TEMP 'bl e2e'
$src  = Join-Path $root "Data Saya\$name"          # spaces on purpose
$tgt  = Join-Path $root 'Target'
$link = Join-Path $tgt $name
$store = 'HKLM:\SOFTWARE\BindLinkExplorer\Links'
$script:fails = 0

function Run([string]$a) { (Start-Process $exe -ArgumentList $a -Wait -PassThru -WindowStyle Hidden).ExitCode }
function Check([string]$what, [bool]$ok) { if ($ok) { "PASS $what" } else { "FAIL $what"; $script:fails++ } }
function Stored { $k = Get-Item $store -ErrorAction SilentlyContinue; [bool]($k -and $null -ne $k.GetValue($link)) }
function SrcOk { (Get-Content -LiteralPath (Join-Path $src 'a.txt')) -eq 'hello' }

# The run ends with `uninstall`, which removes every stored link: never run it on a machine in use.
$existing = Get-Item $store -ErrorAction SilentlyContinue
if ($existing -and $existing.ValueCount -gt 0) {
    "ABORT: BindLinks exist on this machine and the uninstall step would remove them:"
    $existing.GetValueNames()
    exit 1
}

# test_core --system must run as SYSTEM: a throwaway task, output captured to a log.
$sysLog = Join-Path $env:TEMP 'bl_test_system.log'
Remove-Item $sysLog -ErrorAction SilentlyContinue
schtasks /create /tn BLTestSystem /ru SYSTEM /sc once /st 23:59 /f /tr "cmd /c `"`"$test`" --system > `"$sysLog`" 2>&1`"" | Out-Null
schtasks /run /tn BLTestSystem | Out-Null
for ($i = 0; $i -lt 60 -and -not ((Test-Path $sysLog) -and (Select-String -Path $sysLog -Pattern 'failure\(s\)' -Quiet)); $i++) { Start-Sleep 1 }
schtasks /delete /tn BLTestSystem /f | Out-Null
Get-Content $sysLog
Check 'test_core --system' ([bool](Select-String -Path $sysLog -Pattern '--system: 0 failure' -Quiet))
& $test --menu $dll;  Check 'test_core --menu (elevated)' ($LASTEXITCODE -eq 0)
Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $src, $tgt -Force | Out-Null
Set-Content -LiteralPath (Join-Path $src 'a.txt') 'hello'

Check 'create'                 ((Run "create `"$src`" `"$link`"") -eq 0)
Check 'read through link'      ((Get-Content -LiteralPath (Join-Path $link 'a.txt')) -eq 'hello')
Check 'remembered'             (Stored)
Check 'second create refused'  ((Run "create `"$src`" `"$link`"") -eq 1)

# Explorer's delete/move/rename path goes through the registered copy hook (the installed DLL).
$hook = Test-Path 'HKLM:\SOFTWARE\Classes\Directory\shellex\CopyHookHandlers\BindLinkExplorer'
Check 'copy hook registered (install the current build first)' $hook
if ($hook) {   # without the hook these attempts would really delete the test source
    & $test --fileop $link; Check 'Explorer recycle/delete/rename of the link refused' ($LASTEXITCODE -eq 0)
    & $test --fileop $tgt;  Check 'Explorer delete of a folder holding a link refused' ($LASTEXITCODE -eq 0)
}
Check 'source intact after delete attempts' (SrcOk)
Check 'link works after delete attempts' ((Get-Content -LiteralPath (Join-Path $link 'a.txt')) -eq 'hello')

Check 'raw remove (as SYSTEM)' ((Run "sys-remove `"$link`"") -eq 0)
Check 'link gone after raw remove' (-not (Test-Path -LiteralPath $link))
Check 'restore'                ((Run 'restore') -eq 0)
Check 'readable after restore' ((Get-Content -LiteralPath (Join-Path $link 'a.txt')) -eq 'hello')

Run "sys-remove `"$link`"" | Out-Null
Rename-Item -LiteralPath $src "$name.away"
Check 'restore fails without source' ((Run 'restore') -eq 1)
Check 'remove inactive link'   ((Run "remove `"$link`"") -eq 0)
Check 'forgotten'              (-not (Stored))
Rename-Item -LiteralPath "$src.away" $name
Check 'source intact'          (SrcOk)

Check 'create again'           ((Run "create `"$src`" `"$link`"") -eq 0)
Check 'remove active link'     ((Run "remove `"$link`"") -eq 0)
Check 'link path gone'         (-not (Test-Path -LiteralPath $link))
Check 'source intact 2'        (SrcOk)

Check 'install'                ((Run 'install') -eq 0)
$xml = schtasks /query /tn 'BindLinkExplorer Restore' /xml | Out-String
Check 'task runs as SYSTEM'    ($xml -match 'S-1-5-18')
Check 'task has boot trigger'  ($xml -match 'BootTrigger')
Check 'create before uninstall' ((Run "create `"$src`" `"$link`"") -eq 0)
Check 'uninstall'              ((Run 'uninstall') -eq 0)
cmd /c 'schtasks /query /tn "BindLinkExplorer Restore" >nul 2>&1'
Check 'task deleted'           ($LASTEXITCODE -ne 0)
Check 'store deleted'          (-not (Test-Path 'HKLM:\SOFTWARE\BindLinkExplorer'))
Check 'link removed by uninstall' (-not (Test-Path -LiteralPath $link))
Check 'source intact 3'        (SrcOk)

Check 'no one-shot SYSTEM tasks left behind' (-not (schtasks /query /fo csv | Select-String 'BindLinkExplorer Op'))

Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
"DONE failures=$script:fails"
exit $script:fails

# hrun.ps1: starts one headless run without waiting. -name <folder under %TEMP%\cw>, -frames, -envs "K=V;K=V", -more <args>, -world/-usa
param([string]$name, [int]$frames, [string]$envs = '', [string[]]$more = @(), [switch]$usa)
$d = "$env:TEMP\cw\$name"; New-Item -ItemType Directory -Force $d | Out-Null
$set = @{ DEFAULT_NV = '1'; NORASTER = '1'; EXPORT = "$d\dump"; EXPORTVAR = '1' }
foreach ($kv in ($envs -split ';' | Where-Object { $_ })) { $k, $v = $kv -split '=', 2; $set[$k] = $v }
foreach ($k in $set.Keys) { Set-Item "env:$k" $set[$k] }
$a = if ($usa) { @('--rom', 'D:/Mame/roms/crusnusa.zip', '--ver', '4.5') } else { @('--rom', 'D:/Mame/roms/crusnwld.zip', '--ver', 'world-2.4') }
$a += @('--frames', "$frames", '--shot', "$d\last.png") + $more
$p = Start-Process -FilePath F:\cruisin-usa-pc\pc\build\bin\Release\cruisn_headless.exe -ArgumentList $a -NoNewWindow -PassThru -RedirectStandardError "$d\log.txt" -RedirectStandardOutput "$d\out.txt"
foreach ($k in $set.Keys) { Set-Item "env:$k" $null }
$p
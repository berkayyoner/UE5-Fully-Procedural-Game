# Checks the arms of the fight stance with a one-handed sword, through the real mouse path in a game run: in one hand and
# in both, held all the way right and all the way left, each holding arm's elbow must stand out from the line between its
# shoulder and its wrist away from the trunk (never in towards the body) and no nearer the trunk than -MinFromTrunkCm.
# The numbers come from FistInfo's [ArmCheck] line. Exits non-zero when a check fails or the run gives no readings.
# Parameters: -EnginePath (UE install root), -MinFromTrunkCm, -MinOutCm, -Pre (console commands run before the checks).

[CmdletBinding()]
param(
	[string]$EnginePath = "C:\Users\berka\Epic Games\UE_5.8",
	[double]$MinFromTrunkCm = 22,
	[double]$MinOutCm = 2,
	[string]$Pre = "",
	[string]$Name = "ArmPoseChecks",
	[int]$Timeout = 240
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$projectFile = Join-Path $repoRoot "Aedir\Aedir.uproject"
$editorCmd = Join-Path $EnginePath "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$log = Join-Path $repoRoot "Aedir\Saved\Logs\$Name.log"

# The stance let go and taken up again starts the mouse from the middle; 18.3 mouse units take it to the edge of its field.
$mid = "FistButton 1 0;Wait 0.8;FistButton 1 1;Wait 1.2;"
$grip = "FistButton 0 1;Wait 0.1;FistButton 0 0;Wait 1.5;"
# The second hand stays on the grip through the stance taken up again, so it is put there once (a second tap lets go).
$sides = "MouseFlick 1 18.3 0 0.5;Wait 2.0;FistInfo right{0};" + $mid + "MouseFlick 1 -18.3 0 0.5;Wait 2.0;FistInfo left{0};"
$c = ";t.MaxFPS 60;Wait 12;God;KillAll;ClearItems;Wait 1;SetStat Strength 60;$Pre;WarpTo 4 -12 -90;Wait 2;SpawnItem Sword hold;Wait 2;FistButton 1 1;Wait 1.5;"
$c += ($sides -f "1")
$c += $mid + $grip + ($sides -f "2")
$c += "FistButton 1 0;Wait 0.5;quit"

if (Test-Path $log) { Remove-Item $log }
$p = Start-Process $editorCmd -ArgumentList "`"$projectFile`" /Game/Aedir/Maps/Lvl_AedirTest -game -nullrhi -nosound -unattended -ABSLOG=`"$log`" -AedirStartup=`"$c`"" -PassThru -WindowStyle Hidden
$p.WaitForExit($Timeout * 1000) | Out-Null
if (-not $p.HasExited) { $p.Kill() }
if (-not (Test-Path $log)) {
	Write-Host "No log written: $log" -ForegroundColor Red
	exit 1
}

$failed = 0
$read = 0
foreach ($line in (Select-String -Path $log -Pattern "\[ArmCheck\] (right|left)([12]) left elbow (\S+) cm from the trunk, (\S+) out; right elbow (\S+) cm from the trunk, (\S+) out; two hands ([01])")) {
	$m = $line.Matches[0].Groups
	$where = "$($m[1].Value) $($m[2].Value) hand(s)"
	# A reading taken with the hands not as asked (the second hand off the grip, or on it) does not count.
	if (($m[2].Value -eq "2") -ne ($m[7].Value -eq "1")) {
		Write-Host "$where`: the second hand was $(if ($m[7].Value -eq '1') { 'on' } else { 'off' }) the grip" -ForegroundColor Red
		continue
	}
	$arms = @(@{ Name = "right"; From = [double]$m[5].Value; Out = [double]$m[6].Value })
	if ($m[2].Value -eq "2") { $arms += @{ Name = "left"; From = [double]$m[3].Value; Out = [double]$m[4].Value } }
	foreach ($arm in $arms) {
		$read++
		$ok = $arm.From -ge $MinFromTrunkCm -and $arm.Out -ge $MinOutCm
		if (-not $ok) { $failed++ }
		$state = if ($ok) { "ok" } else { "FAIL" }
		"{0,-16} {1,-5} elbow {2,6:N1} cm from the trunk, {3,6:N1} cm out  {4}" -f $where, $arm.Name, $arm.From, $arm.Out, $state
	}
}
if ($read -lt 6) {
	Write-Host "Only $read elbow readings of 6: $log" -ForegroundColor Red
	exit 1
}
if ($failed -gt 0) {
	Write-Host "$failed elbow check(s) failed (at least $MinFromTrunkCm cm from the trunk, $MinOutCm cm out)." -ForegroundColor Red
	exit 1
}
Write-Host "All elbow checks passed." -ForegroundColor Green
exit 0

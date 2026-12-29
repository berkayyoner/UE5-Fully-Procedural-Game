# Checks that no foot is left trailing far behind the body while it moves (16.101), in game runs through the real movement
# path: run starts from standing, from the fist guard and from a walk, a stop and a restart, turns and a sideways run, and an
# NPC with its AI on. Each run counts the trailing-foot faults ([TrailCheck] lines with aedir.TrailCheck 1): a foot more than
# the gait's TrailCheckBehindCm behind the hips for longer than TrailCheckSeconds while moving. A foot that could not be
# stepped through in time is logged too, with the balance it cost the body; those lines are listed, not counted as faults.
# Two more checks count as faults in every run (16.104, 16.105): a body held up with its capture point (where its weight is
# falling to) more than the balance's CaptureCheckOutCm past its feet while its hold is above CaptureCheckHold ([CaptureCheck]),
# and a body held still getting up for longer than GetUpCheckSeconds ([GetUpCheck]). The push case shoves the player each way
# at three strengths; the getup case knocks an NPC down each way and lets it get up by itself. The photo case (16.115) turns
# the photo camera on and off again and again standing, walking, in the fight stance and while a knocked-down NPC gets up:
# The crouchwalk case taps crouch (held, the key lies the body down), walks forward 4 s, then left and right, and fails on any fall.
# The turn60fast case holds the fists up and turns the view 60 degrees over half a second six times, failing on any fall.
# The turn120 case holds the fists up and turns the view 120 degrees at once six times and fails on any fall.
# The lean case draws the trunk slowly over past the feet three ways with no blow and fails if the body neither steps
# nor goes down.
# The runpunch case throws ten punches through the real mouse path while running and fails on any fall.
# The lift case swings a held sword up overhead fast ten times through the real mouse path and fails on any fall.
# it fails if the player goes down before the NPC is spawned (after, the NPC's AI fights it) or the NPC never comes back up.
# Run it after every gait or balance change. Exits non-zero when any run has a fault or gives no reading.
# Parameters: -EnginePath (UE install root), -Pre (console commands run before each case), -Cases (which ones), -Timeout.

[CmdletBinding()]
param(
	[string]$EnginePath = "C:\Users\berka\Epic Games\UE_5.8",
	[string]$Pre = "",
	[string[]]$Cases = @("stand", "guard", "walk", "turn", "npc", "push", "getup", "photo", "lift", "runpunch", "lean", "turn120", "crouchwalk", "turn60fast"),
	[string]$Name = "TrailChecks",
	[int]$Timeout = 150
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$projectFile = Join-Path $repoRoot "Aedir\Aedir.uproject"
$editorCmd = Join-Path $EnginePath "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"

$moves = @{
	stand = "AutoMove 1 0 1 0;Wait 3;AutoMove 0 0 0 0;Wait 1.5;AutoMove 1 0 1 0;Wait 3;AutoMove 0 0 0 0;Wait 1"
	guard = "FistButton 0 1;Wait 2;AutoMove 1 0 1 0;Wait 3;AutoMove 0 0 0 0;Wait 1;FistButton 0 0;Wait 0.5;AutoMove 1 0 1 0;Wait 2"
	walk  = "AutoMove 1 0 0 0;Wait 2;AutoMove 1 0 1 0;Wait 3;AutoMove 1 0 0 0;Wait 1.5;AutoMove 1 0 1 0;Wait 2"
	turn  = "AutoMove 1 0 1 0;Wait 2;AutoMove 1 0 1 90;Wait 2;AutoMove 1 0 1 -120;Wait 2;AutoMove 0 1 1 0;Wait 2;AutoMove -1 0 0 0;Wait 2"
	npc   = "AI 1;SpawnArmedEnemy 1 Sword 900;Wait 12"
	push  = "Push 0.2 forward;Wait 3;Push 0.2 back;Wait 3;Push 0.2 left;Wait 3;Push 0.2 right;Wait 3;Push 0.5 forward;Wait 4;Push 0.5 back;Wait 4;Push 0.5 left;Wait 4;Push 0.5 right;Wait 4;Push 1 forward;Wait 6;Push 1 back;Wait 6;Push 1 left;Wait 6;Push 1 right;Wait 6"
	lift  = "SpawnItem BloodySword hold;Wait 2;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;FistButton 1 1;Wait 1;MouseFlick 1 0 18.3 0.2;Wait 1.5;FistButton 1 0;Wait 1.5;Wait 1"
	# Set back at the start before every punch, the run stays on the open ground it starts on and does not run into walls.
	runpunch = "WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;WarpTo 4 -12 -90;AutoMove 1 0 1 0;Wait 2;FistButton 1 1;Wait 0.8;MouseFlick 1 14 0 0.4;Wait 0.6;MouseFlick 1 -14 0 0.08;Wait 0.7;FistButton 1 0;Wait 0.6;AutoMove 0 0 0 0;Wait 1"
	lean  = "Wait 1;Lean 700 forward 4;Wait 14;Lean 700 left 4;Wait 14;Lean 700 back 4;Wait 10"
	crouchwalk = "CrouchKey 1;Wait 0.05;CrouchKey 0;Wait 1.5;AutoMove 1 0 0 0;Wait 4;AutoMove 0 -1 0 0;Wait 3;AutoMove 0 1 0 0;Wait 3;AutoMove 0 0 0 0;Wait 1.5;CrouchKey 1;Wait 0.05;CrouchKey 0;Wait 1.5"
	turn60fast = "FistButton 1 1;Wait 1.5;MouseDrive 2 0.5 120 0 0.5;Wait 2.5;MouseDrive 2 0.5 -120 0 0.5;Wait 2.5;MouseDrive 2 0.5 120 0 0.5;Wait 2.5;MouseDrive 2 0.5 -120 0 0.5;Wait 2.5;MouseDrive 2 0.5 120 0 0.5;Wait 2.5;MouseDrive 2 0.5 -120 0 0.5;Wait 2.5;FistButton 1 0;Wait 0.5"
	turn120 = "FistButton 1 1;Wait 1.5;AutoMove 0 0 0 120;Wait 3;AutoMove 0 0 0 -120;Wait 3;AutoMove 0 0 0 120;Wait 3;AutoMove 0 0 0 -120;Wait 3;AutoMove 0 0 0 120;Wait 3;AutoMove 0 0 0 -120;Wait 3;FistButton 1 0;Wait 0.5"
	photo = "Wait 1;PhotoToggle 0.4;Wait 1;PhotoToggle 0.4;Wait 1;PhotoToggle 0.4;Wait 1;AutoMove 1 0 0 0;Wait 1;PhotoToggle 0.4;Wait 1;PhotoToggle 0.4;Wait 1;AutoMove 1 0 1 0;Wait 1;PhotoToggle 0.4;Wait 1;AutoMove 0 0 0 0;Wait 1;FistButton 0 1;Wait 1;PhotoToggle 0.4;Wait 1;PhotoToggle 0.4;Wait 1;FistButton 0 0;Wait 1;SpawnArmedEnemy 1 Sword 300;Wait 2;AI 1;Knockdown nearest back;Wait 3;PhotoToggle 0.4;Wait 1.5;PhotoToggle 0.4;Wait 1.5;PhotoToggle 0.4;Wait 1.5;PhotoToggle 0.4;Wait 14"
	getup = "SpawnArmedEnemy 1 Sword 300;Wait 3;AI 1;Knockdown nearest back;Wait 14;Knockdown nearest left;Wait 14;Knockdown nearest forward;Wait 14;Knockdown nearest right;Wait 14"
}

# Two runs side by side at most.
$runs = @()
foreach ($case in $Cases) {
	if (-not $moves.ContainsKey($case)) {
		Write-Host "Unknown case: $case" -ForegroundColor Red
		exit 1
	}
	$log = Join-Path $repoRoot "Aedir\Saved\Logs\$Name`_$case.log"
	if (Test-Path $log) { Remove-Item $log }
	$c = ";t.MaxFPS 60;Wait 10;God;KillAll;ClearItems;Wait 1;$Pre;WarpTo 4 -12 -90;Wait 2;aedir.TrailCheck 1;aedir.MotionLog 1;$($moves[$case]);quit"
	$p = Start-Process $editorCmd -ArgumentList "`"$projectFile`" /Game/Aedir/Maps/Lvl_AedirTest -game -nullrhi -nosound -unattended -ABSLOG=`"$log`" -AedirStartup=`"$c`"" -PassThru -WindowStyle Hidden
	$runs += [pscustomobject]@{ Case = $case; Log = $log; Process = $p }
	if (@($runs | Where-Object { -not $_.Process.HasExited }).Count -ge 2) {
		$runs | Where-Object { -not $_.Process.HasExited } | Select-Object -First 1 | ForEach-Object { $_.Process.WaitForExit($Timeout * 1000) | Out-Null; if (-not $_.Process.HasExited) { $_.Process.Kill() } }
	}
}
foreach ($run in $runs) {
	$run.Process.WaitForExit($Timeout * 1000) | Out-Null
	if (-not $run.Process.HasExited) { $run.Process.Kill() }
}

$faults = 0
$missing = 0
foreach ($run in $runs) {
	if (-not (Test-Path $run.Log) -or -not (Select-String -Path $run.Log -Pattern "\[Motion\]" -Quiet)) {
		$missing++
		Write-Host ("{0,-6} no reading: {1}" -f $run.Case, $run.Log) -ForegroundColor Red
		continue
	}
	$hits = @(Select-String -Path $run.Log -Pattern "\[TrailCheck\] .*for [\d.]+ s at")
	$short = @(Select-String -Path $run.Log -Pattern "\[TrailCheck\] .*cannot get under it")
	$held = @(Select-String -Path $run.Log -Pattern "\[CaptureCheck\]")
	$stuck = @(Select-String -Path $run.Log -Pattern "\[GetUpCheck\]")
	$faults += $hits.Count + $held.Count + $stuck.Count
	$photoBad = 0
	if ($run.Case -eq "lean") {
		# Drawn slowly over past its feet with no blow, the body must step after its weight or go down, never stand frozen.
		$lines = @(Select-String -Path $run.Log -Pattern "\[Lean\] \S*Player|\[Balance\] \S*Player\S* steps to catch|\[Fall\] \S*Player\S* goes down")
		$frozen = 0
		$leans = 0
		for ($i = 0; $i -lt $lines.Count; $i++) {
			if ($lines[$i].Line -notmatch "\[Lean\]") { continue }
			$leans++
			$next = if ($i + 1 -lt $lines.Count) { $lines[$i + 1].Line } else { "" }
			if ($next -notmatch "steps to catch|goes down") { $frozen++ }
		}
		"{0,-6} {1} slow leans past the feet, {2} stood frozen through" -f $run.Case, $leans, $frozen
		$faults += $frozen + $(if ($leans -eq 0) { 1 } else { 0 })
		$photoBad += $frozen + $(if ($leans -eq 0) { 1 } else { 0 })
	}
	if ($run.Case -eq "crouchwalk") {
		# Crouched, walked forward, then left and right; the player never goes down.
		$crouchDown = @(Select-String -Path $run.Log -Pattern "\[Fall\] \S*Player\S* goes down")
		"{0,-6} player falls {1} walking crouched" -f $run.Case, $crouchDown.Count
		$faults += $crouchDown.Count
		$photoBad += $crouchDown.Count
	}
	if ($run.Case -eq "turn60fast") {
		# Fists up and the view turned 60 degrees over half a second, six times; the player never goes down.
		$fastDown = @(Select-String -Path $run.Log -Pattern "\[Fall\] \S*Player\S* goes down")
		"{0,-6} player falls {1} in 6 quick turns of 60 degrees" -f $run.Case, $fastDown.Count
		$faults += $fastDown.Count
		$photoBad += $fastDown.Count
	}
	if ($run.Case -eq "turn120") {
		# Fists up and the view turned 120 degrees at once, six times, the feet step round after it and the player never goes down.
		$turnDown = @(Select-String -Path $run.Log -Pattern "\[Fall\] \S*Player\S* goes down")
		"{0,-6} player falls {1} in 6 sudden turns of 120 degrees" -f $run.Case, $turnDown.Count
		$faults += $turnDown.Count
		$photoBad += $turnDown.Count
	}
	if ($run.Case -eq "runpunch") {
		# Punching while running, ten times through the real mouse path, the player never goes down: the swing it puts its
		# run into is its own move, no blow.
		$punchDown = @(Select-String -Path $run.Log -Pattern "\[Fall\] \S*Player\S* goes down")
		"{0,-6} player falls {1} in 20 running punches" -f $run.Case, $punchDown.Count
		$faults += $punchDown.Count
		$photoBad += $punchDown.Count
	}
	if ($run.Case -eq "lift") {
		# Swinging its own sword up overhead ten times, fast, the player never goes down: its own moves are no blow.
		$liftDown = @(Select-String -Path $run.Log -Pattern "\[Fall\] \S*Player\S* goes down")
		"{0,-6} player falls {1} in 10 fast overhead lifts" -f $run.Case, $liftDown.Count
		$faults += $liftDown.Count
		$photoBad += $liftDown.Count
	}
	if ($run.Case -eq "photo") {
		# The player must never go down, and the NPC knocked down must come back up onto its feet.
		# Only before the NPC comes: once its AI is on it fights the player, and a blow may fairly fell it.
		$spawnLine = @(Select-String -Path $run.Log -Pattern "\[Dev\] Spawned") | Select-Object -First 1
		$until = if ($spawnLine) { $spawnLine.LineNumber } else { [int]::MaxValue }
		$playerDown = @(Select-String -Path $run.Log -Pattern "\[Fall\] \S*Player\S* goes down" | Where-Object { $_.LineNumber -lt $until })
		$npcUp = @(Select-String -Path $run.Log -Pattern "\[GetUp\] .*(is hauled up onto its feet|gets up in)")
		$photoBad = $playerDown.Count + $(if ($npcUp.Count -eq 0) { 1 } else { 0 })
		"{0,-6} player falls {1}, NPC get-ups finished {2}" -f $run.Case, $playerDown.Count, $npcUp.Count
		$playerDown | Select-Object -First 2 | ForEach-Object { "       " + ($_.Line -replace '^.*\[Fall\] ', '') }
		$faults += $photoBad
	}
	$state = if ($hits.Count + $held.Count + $stuck.Count + $photoBad -eq 0) { "ok" } else { "FAIL" }
	"{0,-6} trailing-foot faults {1}, held up past the feet {2}, stuck getting up {3}, steps that could not land in time {4}  {5}" -f $run.Case, $hits.Count, $held.Count, $stuck.Count, $short.Count, $state
	$hits + $held + $stuck + $short | Select-Object -First 6 | ForEach-Object { "       " + ($_.Line -replace '^.*\[(TrailCheck|CaptureCheck|GetUpCheck)\] ', '') }
}
if ($missing -gt 0) {
	Write-Host "$missing run(s) gave no reading." -ForegroundColor Red
	exit 1
}
if ($faults -gt 0) {
	Write-Host "$faults fault(s)." -ForegroundColor Red
	exit 1
}
Write-Host "All trailing-foot, held-up and get-up checks passed." -ForegroundColor Green
exit 0

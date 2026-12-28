#include "Combat/AedirCombatComponent.h"
#include "Combat/AedirSkinPassSubsystem.h"
#include "EngineUtils.h"
#include "Animation/AedirGaitComponent.h"
#include "Player/AedirPlayerCharacter.h"
#include "Fists/AedirFistArms.h"
#include "Audio/AedirSfxSubsystem.h"

#include "Aedir.h"
#include "Components/PrimitiveComponent.h"
#include "HAL/IConsoleManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirGestureComponent.h"
#include "Creature/AedirBodyList.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirGroupSubsystem.h"
#include "Creature/AedirStatsComponent.h"
#include "Components/DecalComponent.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "Engine/HitResult.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Movement/AedirCharacterMovementComponent.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/Controller.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Net/UnrealNetwork.h"
#include "Combat/AedirDustPuff.h"
#include "Combat/AedirKnockBits.h"
#include "Combat/AedirSparkFlash.h"
#include "Effects/AedirStrikeMarks.h"
#include "Npc/AedirNpc.h"
#include "Npc/AedirTrainingDummy.h"
#include "Physics/AedirBalanceComponent.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	constexpr float AedirCombatStatMax = 100.f;
	constexpr float AedirDefaultStat = 10.f;
	constexpr float AedirGuardBlendSpeed = 6.f;
	// How long a weapon must be off a body before touching it again counts as a new blow.
	constexpr float AedirFreshContactSeconds = 0.12f;
	// A blow lands at the fastest it came in at over this long before it touched.
	constexpr double AedirStrikeSpeedMemorySeconds = 0.12;
	// A fighter using the fists as the player does moves its mouse at these speeds, in shares of the whole way a second:
	// slowly about the guard, quicker drawing back (not fast enough to throw), and fast across in the blow. It draws this
	// far to the side and throws this far past the middle, a fist or a blade; it waits this long between blows, pauses at
	// the end of the draw, gives each part its time at most, and now and then raises a blade overhead instead.
	constexpr float AedirAIMouseGuardSpeed = 4.f;
	constexpr float AedirAIMouseWindupSpeed = 5.f;
	// How often a blow goes for the head when the one fought holds a guard up.
	constexpr float AedirAIMouseWindupAcross = 0.9f;
	constexpr float AedirAIMouseBladeThrough = 0.7f;
	constexpr float AedirAIMouseWaitMax = 1.f;
	constexpr float AedirAIMouseHoldSeconds = 0.08f;
	constexpr float AedirAIMouseWindupMaxSeconds = 0.4f;
	constexpr float AedirAIMouseStrikeMaxSeconds = 0.45f;
	// How near the arm has to have come to where the mouse put it before the blow counts as thrown.
	constexpr float AedirAIMouseArrivedShare = 0.08f;
	constexpr float AedirAIMouseRecoverSeconds = 0.15f;
	constexpr float AedirAIMouseOverheadChance = 0.3f;
	TAutoConsoleVariable<int32> CVarAedirFightCrowd(TEXT("aedir.FightCrowd"), 0, TEXT("In a fight of many only a few go at one man at once, the rest wait outside, take his back or another foe, and the pairs drift apart (1), or all go in as they come (0)."));
	TAutoConsoleVariable<int32> CVarAedirNotSeen(TEXT("aedir.NotSeen"), 0, TEXT("The ones nobody plays do not see, hear or turn on anyone played (1): they leave the player alone even when struck."));
	TAutoConsoleVariable<int32> CVarAedirBodyList(TEXT("aedir.BodyList"), 1, TEXT("Sight and blade clashes find the bodies around from the list of bodies (1), or by a sphere query in the physics scene (0)."));
	TAutoConsoleVariable<int32> CVarAedirNpcStill(TEXT("aedir.NpcStill"), 0, TEXT("The ones nobody plays stand still and fight nobody (1)."));
	TAutoConsoleVariable<int32> CVarAedirNpcFists(TEXT("aedir.NpcFists"), 1, TEXT("Others fight bare-handed or with a one-handed blade as the player does, moving a mouse (1), or the older way (0)."));
	// The closed loop between the pose and what is shown: how quickly it learns, how far it may ask beyond the pose, how still
	// the pose must be for it to learn, and how quickly it forgets out of the stance.
	constexpr float AedirServoGainPerSecond = 2.5f;
	constexpr float AedirServoMaxHandCm = 18.f;
	constexpr float AedirServoMaxBladeDegrees = 70.f;
	constexpr float AedirServoSamePoseDegrees = 8.f;
	constexpr float AedirServoStillHandSpeed = 25.f;
	constexpr float AedirServoStillAimSpeed = 40.f;
	constexpr float AedirServoForgetPerSecond = 2.f;
	constexpr float AedirServoFightShare = 0.95f;
	TAutoConsoleVariable<int32> CVarAedirPosedArms(TEXT("aedir.PosedArms"), 0, TEXT("A weapon's arms in the stance move exactly as the pose has them (1), or are left to their muscles (0)."));
	// A surface facing up at least this much is ground to a held blade.
	constexpr double AedirHeldGroundNormalZ = 0.6;
	TAutoConsoleVariable<int32> CVarAedirHeldBlockLog(TEXT("aedir.HeldBlockLog"), 0, TEXT("Log what stops a held blade."));
	TAutoConsoleVariable<int32> CVarAedirHeldBlockWorld(TEXT("aedir.HeldBlockWorld"), 1, TEXT("The ground and the world stop a held blade (1), or only bodies and weapons do (0)."));
	TAutoConsoleVariable<int32> CVarAedirPoseServo(TEXT("aedir.PoseServo"), 1, TEXT("Feed back where the hand and blade really are, so a held pose settles exactly where it is meant to (1)."));
	// The fixed corrections measured once for each key pose were right only for the way they were measured coming to it; with
	// the closed loop the poses are asked exactly as the reference stills have them.
	float AedirFixShare() { return CVarAedirPoseServo.GetValueOnGameThread() != 0 ? 0.f : 1.f; }
	// A bare fist lands a blow from this speed into the body, slower than a weapon: it weighs little but is meant to hit.
	constexpr float AedirFistMinImpactSpeed = 180.f;
	// A blunt weapon longer than this carries its weight in the head: it turns as if this much heavier, and its swing is
	// damped by this share, so it carries on past the end of the arm's movement.
	constexpr float AedirHeadHeavyMinLengthCm = 40.f;
	constexpr float AedirHeadHeavyTurnMass = 1.8f;
	constexpr float AedirHeadHeavyDamping = 0.7f;
	// A blade moving across itself more than this share along its flat strikes with the flat.
	constexpr float AedirFlatStrikeShare = 0.8f;
	// Against the body below this share of the blow speed, a fist or blade is resting there; driven in again from that, it lands anew.
	constexpr float AedirRestingIntoShare = 0.4f;
	TAutoConsoleVariable<int32> CVarAedirAIParry(TEXT("aedir.AIParry"), 1, TEXT("An armed NPC on guard meets a blow swung at it with its blade (1), or only holds its guard (0)."));
	TAutoConsoleVariable<float> CVarAedirClashCam(TEXT("aedir.ClashCam"), 0.f, TEXT("For watching blades meet: a camera this far (cm) from the first place two blades strike each other after it is set (0 off)."));
	TAutoConsoleVariable<float> CVarAedirClashCamSlow(TEXT("aedir.ClashCamSlow"), 0.f, TEXT("For watching blades meet: as aedir.ClashCam takes its place, the game's time is slowed to this share (0 leaves it) and pictures are taken (ClashCam_N.png) while the blades are still at each other, then time goes on as before."));
	TAutoConsoleVariable<int32> CVarAedirBoneBites(TEXT("aedir.BoneBites"), 1, TEXT("An edge that cut to the bone without going through bites into it and stays (1), or drags on through (0)."));
	TAutoConsoleVariable<int32> CVarAedirBladeMeetAhead(TEXT("aedir.BladeMeetAhead"), 1, TEXT("Two held blades closing faster than a physics step can catch are stopped on each other before they pass (1), or left to the physics alone (0)."));
	TAutoConsoleVariable<int32> CVarAedirBladeStopsBlade(TEXT("aedir.BladeStopsBlade"), 1, TEXT("A blade swung into another in a hand springs back off it and is held back pressing along it (1), or only knocked back (0)."));
	TAutoConsoleVariable<int32> CVarAedirHitLog(TEXT("aedir.HitLog"), 0, TEXT("Log every quick touch on a body that did not count as a blow, and why (1)."));
	// How hard each kind of blow pushes the one it lands on, against its own (1 as it is, 2 twice as hard, 0 not at all):
	// its share of the balance it takes, of the knock to the body and of the knockdown.
	TAutoConsoleVariable<float> CVarAedirKnockbackFist(TEXT("aedir.KnockbackFist"), 1.f, TEXT("How hard a bare fist pushes the one it lands on (1 as it is)."));
	TAutoConsoleVariable<float> CVarAedirKnockbackSlash(TEXT("aedir.KnockbackSlash"), 1.f, TEXT("How hard an edge (sword, axe) pushes the one it lands on (1 as it is)."));
	TAutoConsoleVariable<float> CVarAedirKnockbackPierce(TEXT("aedir.KnockbackPierce"), 1.f, TEXT("How hard a point (dagger, spear) pushes the one it lands on (1 as it is)."));
	TAutoConsoleVariable<float> CVarAedirKnockbackBlunt(TEXT("aedir.KnockbackBlunt"), 1.f, TEXT("How hard a blunt weapon (mace, club) pushes the one it lands on (1 as it is)."));
	TAutoConsoleVariable<float> CVarAedirKnockbackKick(TEXT("aedir.KnockbackKick"), 1.f, TEXT("How hard a kick pushes the one it lands on (1 as it is)."));
	FAutoConsoleCommand CmdAedirKnockback(TEXT("aedir.Knockback"), TEXT("Show or set how hard each kind of blow pushes: aedir.Knockback <Fist|Slash|Pierce|Blunt|Kick|All> <scale>, or with nothing to list them."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			TAutoConsoleVariable<float>* const Kinds[] = { &CVarAedirKnockbackFist, &CVarAedirKnockbackSlash, &CVarAedirKnockbackPierce, &CVarAedirKnockbackBlunt, &CVarAedirKnockbackKick };
			const TCHAR* const Names[] = { TEXT("Fist"), TEXT("Slash"), TEXT("Pierce"), TEXT("Blunt"), TEXT("Kick") };
			if (Args.Num() >= 2)
			{
				const float Scale = FMath::Max(FCString::Atof(*Args[1]), 0.f);
				for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
				{
					if (Args[0].Equals(Names[Index], ESearchCase::IgnoreCase) || Args[0].Equals(TEXT("All"), ESearchCase::IgnoreCase))
					{
						(*Kinds[Index])->Set(Scale, ECVF_SetByConsole);
					}
				}
			}
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
			{
				UE_LOG(LogAedir, Display, TEXT("[Knockback] %s %.2f"), Names[Index], (*Kinds[Index])->GetFloat());
			}
		}));

	float CombatKnockbackScale(const AAedirItemActor* Item, bool bKick)
	{
		if (bKick)
		{
			return CVarAedirKnockbackKick.GetValueOnGameThread();
		}
		if (!Item)
		{
			return CVarAedirKnockbackFist.GetValueOnGameThread();
		}
		switch (Item->GetDamageType())
		{
		case EAedirDamageType::Slash: return CVarAedirKnockbackSlash.GetValueOnGameThread();
		case EAedirDamageType::Pierce: return CVarAedirKnockbackPierce.GetValueOnGameThread();
		default: return CVarAedirKnockbackBlunt.GetValueOnGameThread();
		}
	}
	constexpr float AedirArmRampInSeconds = 0.1f;
	constexpr float AedirArmRampOutSeconds = 0.2f;
	constexpr float AedirMinSwingDuration = 0.05f;
	constexpr float AedirWeightSlowdownPerRatio = 0.35f;
	constexpr float AedirArmedSkillExperience = 0.05f;

	constexpr float AedirSwingWindupEnd = 0.3f;
	constexpr float AedirSwingStrikeEnd = 0.65f;
	constexpr float AedirWindupPullBack = 20.f;
	constexpr float AedirArcBulge = 15.f;
	constexpr float AedirShoulderLateral = 22.f;
	constexpr float AedirShoulderHeight = 30.f;
	constexpr float AedirGuardForward = 30.f;
	constexpr float AedirGuardHeight = 20.f;
	constexpr float AedirGuardInward = 8.f;
	constexpr float AedirPunchLateral = 14.f;
	constexpr float AedirHookOutsideLateral = 55.f;
	constexpr float AedirHookAcrossLateral = 30.f;
	constexpr float AedirChestHeight = 10.f;

	constexpr float AedirAIRetargetInterval = 0.2f;
	constexpr float AedirAITurnSpeed = 220.f;
	constexpr float AedirAICloseRange = 90.f;

	constexpr float AedirArmDampingRatio = 0.7f;
	constexpr float AedirArmStrengthBase = 0.6f;
	constexpr float AedirArmStaminaFloor = 0.35f;
	constexpr float AedirArmInjuryStiffnessLoss = 0.7f;
	constexpr float AedirArmDazeStiffnessLoss = 0.6f;
	constexpr float AedirArmMassStrengthScale = 0.6f;
	constexpr float AedirArmSubstepSeconds = 1.f / 120.f;
	constexpr float AedirArmReachMinScale = 0.45f;
	constexpr float AedirArmReachHardLimit = 1.15f;
	constexpr float AedirArmFallbackLength = 12.f;
	constexpr float AedirArmMinSpeed = 50.f;
	// What a held thing strikes with is its blade or haft, as wide as its box across the edge and only a little more: the
	// model's own bounds take in the guard, and a blade that thick would stop a hand's breadth short of what it meets. A haft
	// is widened for the head at its end.
	constexpr float AedirStrikeSkinCm = 0.5f;
	constexpr float AedirStrikeMinRadiusCm = 1.5f;
	constexpr float AedirStrikeMaxRadiusCm = 3.5f;
	constexpr float AedirStrikeHaftRadiusCm = 3.5f;
	constexpr double AedirStrikeHaftBoxY = 0.035;
	// The swept weapon is looked at every so many of its own thicknesses along its way, at most this many times a frame.
	constexpr float AedirStrikeStepRadii = 1.5f;
	constexpr int32 AedirStrikeMaxSteps = 12;
	constexpr float AedirArmReconcileDistance = 40.f;
	constexpr float AedirArmProxyInterpSpeed = 12.f;
	constexpr float AedirArmNetSendInterval = 1.f / 30.f;
	constexpr float AedirArmAimYawLimit = 110.f;
	constexpr float AedirArmOutwardYawLimit = 80.f;
	constexpr float AedirArmAcrossYawLimit = 0.f;
	constexpr float AedirArmConvergeYawDegrees = 4.f;
	constexpr float AedirArmMouseSpeedSmoothing = 10.f;
	constexpr float AedirArmGuardSpeedLow = 250.f;
	constexpr float AedirArmGuardSpeedHigh = 800.f;
	// Bare fists, as in Half Sword: the mouse moved slowly moves the guard, moved quickly throws a punch out, from this speed
	// on to fully at this one (mouse axis units a second; at the project's 0.07 a unit, about 700 to 2600 pixels a second).
	constexpr float AedirFistPunchSpeedLow = 50.f;
	constexpr float AedirFistPunchSpeedHigh = 180.f;
	constexpr float AedirArmPunchRiseSpeed = 30.f;
	constexpr float AedirArmPunchFallSpeed = 8.f;
	// Guard: both fists meet in front of the face, at nose height measured from the capsule centre.
	constexpr float AedirGuardForwardCm = 32.f;
	constexpr float AedirGuardInwardCm = 1.5f;
	constexpr float AedirGuardFaceHeightCm = 62.f;
	// The guard fists are this far below the head bone: before the chin.
	constexpr float AedirGuardBelowHeadCm = 10.f;
	constexpr float AedirArmSideHoldStart = 0.35f;
	constexpr float AedirArmSideHoldGain = 3.f;
	constexpr float AedirArmThrowReachShare = 1.f;
	constexpr float AedirGuardHeightPerDegree = 0.45f;
	constexpr float AedirArmDominanceMargin = 0.1f;
	constexpr float AedirArmGuardKeepShare = 0.15f;
	constexpr float AedirArmHeadHeightPitchDegrees = 2.f;
	constexpr float AedirArmAimPitchMin = -70.f;
	constexpr float AedirArmAimPitchMax = 110.f;
	constexpr float AedirFistAimPitchMax = 85.f;
	// Weapon stance. The hand stays in front of the chest and moves little; the blade sweeps much further around it.
	constexpr float AedirWeaponYawLimit = 100.f;
	constexpr float AedirWeaponPitchMin = -95.f;
	// All the way down the point goes to the ground in front of the feet, for a blow at someone lying there.
	constexpr float AedirWeaponDownPitch = -82.f;
	// The trunk bends into a downward blow and arches back under a raised one.
	constexpr float AedirSwingBendDownDegrees = 34.f;
	constexpr float AedirSwingBendUpDegrees = 9.f;
	// Measured in Half Sword with raw mouse counts, the same input both games read: from one end of a weapon's travel to the
	// other is about 3750 counts across and 3500 up and down, so from the middle about 1875 to the far side (100 degrees here)
	// and 1750 to the top or the bottom. At the project's 0.07 a count and the aim's 0.3 a unit, these shares. They had been
	// set five times higher from cursor moves that were not raw counts, and every small hand movement threw the arms round.
	constexpr float AedirWeaponMouseShare = 2.5f;
	constexpr float AedirWeaponMouseUpShare = 2.4f;
	// Bare fists move round their guard by this share of the same.
	constexpr float AedirFistMouseShare = 4.f;
	// With no button held the point hangs down and across the body.
	constexpr float AedirWeaponGuardPitch = -14.f;
	constexpr float AedirWeaponGuardInwardYaw = 34.f;
	constexpr float AedirWeaponChestHeightCm = 28.f;
	constexpr float AedirWeaponChestSideCm = 10.f;
	constexpr float AedirWeaponHandReachCm = 44.f;
	constexpr float AedirWeaponHandThrowReachCm = 58.f;
	constexpr float AedirWeaponHandPitch = -18.f;
	constexpr float AedirWeaponFightHandPitch = -5.f;
	constexpr float AedirWeaponHandPitchShare = 0.7f;
	constexpr float AedirWeaponTurnRate = 48.f;
	constexpr float AedirWeaponTurnFrequencyShare = 1.8f;
	constexpr float AedirWeaponTurnDampingLight = 0.78f;
	constexpr float AedirWeaponTurnDampingHeavy = 0.65f;
	constexpr float AedirWeaponTurnDampingPerKg = 0.05f;
	constexpr float AedirWeaponTurnSubstep = 1.f / 120.f;
	constexpr float AedirWeaponWeightDroopPerKg = 1.5f;
	// How the arms get to where the mouse wants them: the muscles push with a limited force, so a swing gathers speed, peaks
	// and is reined in again, a heavier weapon running on a little further. Weight slows them, and so does being out of breath.
	constexpr float AedirPoseMaxSpeed = 1500.f;
	constexpr float AedirPoseMaxAccel = 14000.f;
	constexpr float AedirPoseFrequency = 17.f;
	constexpr float AedirPoseDampingLight = 0.85f;
	constexpr float AedirPoseDampingHeavy = 0.6f;
	constexpr float AedirPoseDampingPerKg = 0.06f;
	constexpr float AedirPoseSubstep = 1.f / 120.f;
	constexpr float AedirPoseSpeedMassShare = 0.15f;
	constexpr float AedirPoseStrengthReference = 0.7f;
	constexpr float AedirFatigueSpeedLoss = 0.55f;
	constexpr float AedirFatigueDroopCm = 8.f;
	constexpr float AedirFatigueDroopPitch = 12.f;
	// A swing costs breath and builds the arm, a little per unit of travel. Slow aiming costs nothing.
	constexpr float AedirSwingEffortMinSpeed = 220.f;
	constexpr float AedirSwingStaminaPerTravel = 0.0025f;
	constexpr float AedirSwingStaminaMassShare = 0.2f;
	constexpr float AedirSwingStrengthPerTravel = 0.000015f;
	constexpr float AedirSwingStrengthMassShare = 0.25f;
	// With a button held the blade stands up in front of the body. The first half of the mouse travel takes the hands to the side with the point slowly following them.
	constexpr float AedirWeaponFightPitch = 52.f;
	constexpr float AedirWeaponOpenStart = 0.22f;
	constexpr float AedirWeaponTipOutYaw = 36.f;
	constexpr float AedirWeaponMidPitch = 40.f;
	// The hand travels a wide arc around the body: out to the side first, then back and up beside the shoulder.
	constexpr float AedirSwingMidYaw = 50.f;
	constexpr float AedirSwingEndYaw = 64.f;
	constexpr float AedirSwingMidRadiusCm = 52.f;
	constexpr float AedirSwingMidRadiusTwoHandCm = 44.f;
	constexpr float AedirSwingEndRadiusCm = 36.f;
	constexpr float AedirSwingMidHeightCm = 28.f;
	constexpr float AedirSwingEndHeightCm = 44.f;
	constexpr float AedirSwingAcrossForwardCm = 12.f;
	constexpr float AedirSwingThrowCm = 12.f;
	constexpr float AedirWeaponLowerHandPerDegree = 0.42f;
	// The second half opens the blade outwards and takes it round behind the body, with the hand up beside the shoulder.
	constexpr float AedirWeaponBackYaw = 165.f;
	constexpr float AedirWeaponBackPitch = 18.f;
	// On its way it stands up over the hand. Through the level it would cross the line of the forearm and the wrist would turn over.
	constexpr float AedirWeaponOpenOverPitch = 40.f;
	constexpr float AedirWeaponOpenOverAcrossPitch = 66.f;
	constexpr float AedirWeaponOpenMaxPitch = 86.f;
	constexpr float AedirWeaponMaxTurnDegrees = 2400.f;
	constexpr float AedirWeaponMaxTurnMassShare = 0.08f;
	constexpr float AedirWeaponLowerPitchShare = 0.9f;
	constexpr float AedirWeaponSpineShare = 0.5f;
	constexpr float AedirWeaponSpineMaxDegrees = 40.f;
	// A punch drives the shoulder of its arm forward.
	constexpr float AedirPunchSpineDegrees = 50.f;
	constexpr float AedirPunchSpineAimShare = 0.3f;
	constexpr float AedirPunchSpineMaxDegrees = 62.f;
	constexpr float AedirPunchLeanDegrees = 11.f;
	// Fists aimed further down than this (the view and the arm together) bend the trunk over, all of this much once aimed this
	// much further down.
	// Thrown hard, this share of the mouse's movement no longer moves the fist's aim.
	constexpr float AedirPunchAimHold = 0.85f;
	constexpr float AedirPunchBendFromPitch = 25.f;
	constexpr float AedirPunchBendSpanPitch = 40.f;
	constexpr float AedirPunchBendDownDegrees = 45.f;
	// Raising the mouse takes the hands just over the head with the elbows bent, the blade straight back behind them along the middle of the body.
	constexpr float AedirWeaponRaiseFullDegrees = 80.f;
	// Below this aim up the elbows stay down by the body.
	constexpr float AedirElbowRaiseFromDegrees = 30.f;
	constexpr float AedirWeaponRaisedForwardCm = 20.f;
	constexpr float AedirWeaponRaisedSideCm = 8.f;
	constexpr float AedirWeaponRaisedSideTwoHandCm = 4.f;
	constexpr float AedirWeaponRaisedHeightCm = 88.f;
	constexpr float AedirWeaponRaisedBack = 0.96f;
	constexpr float AedirWeaponRaisedDown = 0.28f;
	constexpr float AedirWeaponRaisedYawShare = 0.3f;
	// A weapon carried in the loose arm hangs from the hand. A long one leans forward so its point stays off the ground.
	constexpr float AedirCarryHangPitch = 30.f;
	// On the move the carried blade leans this much towards the line of the forearm, fading in between these speeds.
	constexpr float AedirCarryForearmShare = 1.5f;
	// Rest poses out of the fight stance: how far below level and how far out to the carrying hand's side the point lies.
	constexpr float AedirRestOneHandPitch = -62.f;
	constexpr float AedirRestOneHandOutYaw = 20.f;
	// In both hands, as in Half Sword, the hands rest before the belly and the blade goes down and forward out to the carrying
	// hand's side. Asked no further round than that: asked round towards the back, the blade lay back along the forearm,
	// where the wrist has to choose a side, and it turned over in the fist.
	// The blade lies low out to the right before the hips, the hands a little to the left of the middle (still 17); further
	// round, or the hands lower or more to the right, and the second hand no longer reaches its place on the grip.
	constexpr float AedirRestTwoHandPitch = -25.f;
	constexpr float AedirRestTwoHandOutYaw = 45.f;
	// Measured in the game: asked this much further, the blade comes to rest at the angles above.
	constexpr float AedirRestTwoHandFixPitch = 0.f;
	constexpr float AedirRestTwoHandFixYaw = 0.f;
	constexpr float AedirRestPolePitch = 72.f;
	constexpr float AedirCarryPoleWalkingPitch = -5.f;
	constexpr float AedirCarryPoleWalkingInYaw = 10.f;
	// From this walking speed the pole is brought down level, all of it at a walk.
	constexpr float AedirCarryPoleWalkFromSpeed = 20.f;
	constexpr float AedirCarryPoleWalkFullSpeed = 100.f;
	constexpr float AedirCarryHaftedMaxCm = 100.f;
	constexpr float AedirCarryHaftedPitch = 0.f;
	constexpr float AedirCarryHaftedInYaw = 80.f;
	constexpr float AedirRestPoleOutYaw = 10.f;
	// The hand at rest is about this high over the ground, which keeps a long blade's point off it.
	constexpr float AedirRestHandHeightCm = 78.f;
	// Where the carrying hand of a weapon held in both hands rests out of the stance, from the middle of the shoulders: low
	// before the hips. A pole is held out to the side and higher, upright.
	constexpr float AedirRestTwoHandForwardCm = 24.f;
	constexpr float AedirRestTwoHandSideCm = -10.f;
	constexpr float AedirRestTwoHandHeightCm = 6.f;
	constexpr float AedirRestPoleSideCm = 14.f;
	constexpr float AedirRestPoleRaiseCm = 8.f;
	constexpr float AedirCarryAimFadeFromSpeed = 60.f;
	constexpr float AedirCarryAimFadeFullSpeed = 250.f;
	constexpr float AedirCarryHandHeightCm = 72.f;
	// A two-handed weapon in one hand: the arm has to bear all of it, far from the hand.
	constexpr float AedirOneHandedStrainMass = 3.4f;
	constexpr float AedirOneHandedDroopCm = 8.f;
	constexpr float AedirOneHandedDroopPitch = 30.f;
	// Held items stop at what they hit. Only what is light enough gives way.
	constexpr float AedirBladeGuardCm = 10.f;
	constexpr float AedirBladeRadiusCm = 2.5f;
	// Found touching another's held weapon or its holder, the two blades' own shapes further apart than this (cm) did not meet.
	constexpr float AedirBladesMeetMostGapCm = 4.f;
	constexpr int32 AedirBladeSweepTries = 4;
	// The middle of the upper fist of a two-handed hold lies this far below the guard.
	constexpr float AedirUpperHandBelowGuardCm = 5.5f;
	// Two fists on a haft: the upper one this far above the lower.
	constexpr float AedirTwoHandHaftSpanCm = 18.f;
	constexpr float AedirPoleHandsApartCm = 32.f;
	// A weapon at least this long is held in both hands by a player whose other hand is free; shorter ones (knives, daggers,
	// tools) in one.
	constexpr float AedirTwoHandMinLengthCm = 50.f;
	// The side of the weapon is read this far along the blade from the hands, and the leading foot changes over once that
	// point is this far across the middle.
	constexpr float AedirLeadFootBladeReachCm = 30.f;
	constexpr float AedirLeadFootSwitchCm = 10.f;
	constexpr float AedirBladeBlockMassKg = 40.f;
	constexpr float AedirBladePushMaxSpeed = 500.f;
	// A clash of weapons: the fastest a blade's tip counts, and how much of the push the struck hand takes.
	constexpr float AedirClashMaxSpeed = 1500.f;
	constexpr float AedirClashHandShare = 0.6f;

	// The mouse moves the hand: around its own shoulder (two hands on one grip around the middle of the chest), the mouse's
	// side to side turning it around the body and its up and down raising it from low to over the head.
	static TAutoConsoleVariable<int32> CVarAedirHandLedSwing(TEXT("aedir.HandLedSwing"), 1, TEXT("The mouse moves the hand and the blade follows it by its weight (1), or swings go through set poses (0)."));
	// The whole of the mouse's travel moves the hand over the room the arm really has, in front of the body: no part of
	// the travel is spent pressing against a limit.
	constexpr float AedirHandLedYawShare = 1.f;
	constexpr float AedirHandLedUpShare = 0.6f;
	constexpr float AedirHandLedDownShare = 0.95f;
	constexpr float AedirHandLedInwardYaw = 12.f;
	constexpr float AedirHandLedRestPitch = 18.f;
	constexpr float AedirHandLedPitchMin = -50.f;
	constexpr float AedirHandLedPitchMax = 82.f;
	constexpr float AedirHandLedNearCm = 32.f;
	constexpr float AedirHandLedFarCm = 50.f;
	constexpr float AedirHandLedBehindShorterCm = 12.f;
	constexpr float AedirHandLedBehindFromYaw = 60.f;
	constexpr float AedirHandLedBehindSpanYaw = 45.f;
	// How far round a hand can be held: out past its own shoulder, and across in front of the body to the far one. The
	// turning chest takes the shoulder along, so the hand ends up beside and behind the head.
	constexpr float AedirHandLedOutwardYaw = 105.f;
	constexpr float AedirHandLedAcrossYaw = 80.f;
	constexpr float AedirHandLedTwoHandSideCm = 6.f;
	constexpr float AedirHandLedTwoHandOutwardYaw = 85.f;
	constexpr float AedirHandLedTwoHandAcrossYaw = 50.f;
	constexpr float AedirHandLedTwoHandLowAcrossYaw = 30.f;
	constexpr float AedirHandLedRaisedAcrossYaw = 45.f;
	constexpr float AedirHandLedRaisedFromPitch = 30.f;
	constexpr float AedirHandLedRaisedFullPitch = 55.f;	// Out to its own side a hand held this low goes round no further than this; from the low to the high height the full way.
	constexpr float AedirHandLedLowOutwardYaw = 55.f;
	constexpr float AedirHandLedLowPitch = -25.f;
	constexpr float AedirHandLedHighPitch = 20.f;
	// The point of a blade held still is kept this far above the ground under the feet.
	constexpr float AedirBladeAboveGroundCm = 12.f;
	// The blade stands out of the fist this far above the line of the arm; weight and tiredness let it sink.
	constexpr float AedirHandLedBladeRaise = 50.f;
	// Drawn back for a blow the wrist cocks and the blade lies back over the shoulder, behind the head when raised, or
	// trailing low behind the hip; brought forward the wrist opens and the blade goes on the line of the arm. The cock grows
	// from these angles of the hand round the body and up.
	constexpr float AedirCockFromYaw = 25.f;
	constexpr float AedirCockFullYaw = 85.f;
	constexpr float AedirCockFromPitch = 35.f;
	constexpr float AedirCockFullPitch = 78.f;
	// How high the cocked blade points behind: low from a low hand, up over the shoulder from one at the shoulder, down
	// behind the head from one over it.
	constexpr float AedirCockLowElevation = -30.f;
	constexpr float AedirCockShoulderElevation = 42.f;
	constexpr float AedirCockOverheadElevation = -32.f;
	constexpr float AedirCockLowPitch = -45.f;
	constexpr float AedirCockShoulderPitch = 10.f;
	constexpr float AedirCockOverheadFromPitch = 40.f;
	// The cocked blade points this much out to the side the hand is on, as well as back.
	constexpr float AedirCockSideShare = 0.45f;	// Within this much of the middle of its travel the mouse keeps the point on the enemy, from that much out it is the
	// swing; the point then stands this far over level and leans this share of the mouse's way.
	constexpr float AedirPointOnEnemyToDeg = 18.f;
	constexpr float AedirPointOnEnemyFromDeg = 42.f;
	constexpr float AedirPointOnEnemyPitch = 22.f;
	constexpr float AedirPointOnEnemyLeanShare = 0.45f;
	static TAutoConsoleVariable<int32> CVarAedirArmLedWithHand(TEXT("aedir.ArmLedWithHand"), 1, TEXT("The arm also turns about the blade when the mouse leads the hand (1)."));
	static TAutoConsoleVariable<int32> CVarAedirPointZone(TEXT("aedir.PointZone"), 1, TEXT("Near the middle of the mouse's travel the point stays on the enemy (1)."));
	static TAutoConsoleVariable<int32> CVarAedirSwingCock(TEXT("aedir.SwingCock"), 1, TEXT("Drawn back, the wrist cocks the blade back over the shoulder (1), or the blade always stands over the arm (0)."));
	// Between these heights of the arm's line, "above the arm" turns from straight up to back over the head.
	constexpr float AedirHandLedUprightFromZ = 0.5f;
	constexpr float AedirHandLedUprightFullZ = 0.95f;
	// Blades only resting on each other are not worth a line in the log.
	constexpr float AedirClashLogSpeed = 200.f;
	constexpr float AedirBladePushShare = 0.15f;
	constexpr float AedirBladeMaxPullBackCm = 30.f;
	constexpr int32 AedirBladeBackOffSteps = 4;
	// A big object in both hands.
	constexpr float AedirObjectChestHeightCm = 34.f;
	constexpr float AedirObjectRestPitch = -15.f;
	constexpr float AedirObjectMaxPitch = 70.f;
	constexpr float AedirObjectBodyGapCm = 8.f;
	constexpr float AedirObjectThrowGapCm = 26.f;
	constexpr float AedirObjectFistAlpha = 0.3f;
	constexpr float AedirObjectMouseShare = 0.8f;
	constexpr float AedirObjectMouseWeightKg = 40.f;
	constexpr float AedirObjectYawLimit = 70.f;
	constexpr float AedirObjectPitchMin = -25.f;
	constexpr float AedirObjectPitchMax = 100.f;
	constexpr float AedirPropMaxSpeedChange = 220.f;
	constexpr float AedirWeaponTurnMassShare = 0.3f;
	// Two hands hold the weapon low in front of the groin.
	const FVector AedirTwoHandRest(31.f, 0.f, 2.f);
	const FVector AedirTwoHandFight(40.f, 0.f, 21.f);
	// A polearm turns around a point between the hands. The lower hand stays beside the waist, the shaft levers around it and the whole chest turns along.
	constexpr float AedirPolearmPivotForwardCm = 26.f;
	constexpr float AedirPolearmPivotSideCm = 17.f;
	constexpr float AedirPolearmPivotHeightCm = 16.f;
	constexpr float AedirPolearmPivotFightHeightCm = 20.f;
	constexpr float AedirPolearmPivotYaw = 62.f;
	constexpr float AedirPolearmPivotSwingCm = 23.f;
	constexpr float AedirPolearmPivotThrowCm = 10.f;
	constexpr float AedirPolearmPivotLowerPerDegree = 0.22f;
	constexpr float AedirPolearmSwingYaw = 135.f;
	constexpr float AedirPolearmGuardPitch = -8.f;
	constexpr float AedirPolearmFightPitch = 22.f;
	constexpr float AedirPolearmSwingPitch = 14.f;
	constexpr float AedirPolearmLowerPitchShare = 0.7f;
	constexpr float AedirPolearmInwardYaw = 14.f;
	constexpr float AedirPolearmSpineDegrees = 30.f;
	constexpr float AedirPolearmSpineShare = 0.6f;
	constexpr float AedirPolearmSpineMaxDegrees = 58.f;
	constexpr float AedirPolearmThrustHandCm = 30.f;
	// Mouse up lifts it over the head: the head of the weapon goes back past the vertical, the upper hand above the forehead and the lower one in front of the chest.
	constexpr float AedirPolearmRaisedPitch = 114.f;
	constexpr float AedirPolearmRaisedYawShare = 0.25f;
	constexpr float AedirPolearmRaisedForwardCm = 17.f;
	constexpr float AedirPolearmRaisedHeightCm = 58.f;
	// Half-swording: the weapon lies across the chest with a hand at each end, and the mouse swings both arms around the middle between them.
	constexpr float AedirHalfSwordCenterForwardCm = 43.f;
	// The middle of the weapon travels a wide flat arc around the body along with the blade, so both arms sweep and the wrists keep still.
	constexpr float AedirHalfSwordArcShare = 0.65f;
	constexpr float AedirHalfSwordArcEndCm = 42.f;
	// However it turns, the hand on the handle stays this clear of the body.
	constexpr float AedirHalfSwordBodyClearCm = 34.f;
	constexpr float AedirHalfSwordBodyClearSoftCm = 8.f;
	constexpr float AedirHalfSwordWristLoose = 0.7f;
	constexpr float AedirHalfSwordRaisedForwardCm = 16.f;
	constexpr float AedirHalfSwordCenterHeightCm = 30.f;
	constexpr float AedirHalfSwordRaisePerDegree = 0.85f;
	constexpr float AedirHalfSwordLowerPerDegree = 0.35f;
	constexpr float AedirHalfSwordRaisedPitch = 70.f;
	constexpr float AedirHalfSwordSwingShare = 1.15f;
	constexpr float AedirHalfSwordSpineShare = 0.55f;
	constexpr float AedirHalfSwordThrustCm = 30.f;
	constexpr float AedirHalfSwordRestForward = 8.f;
	constexpr float AedirHalfSwordForwardPerDownDegree = 0.9f;
	constexpr float AedirHalfSwordMinForward = -105.f;
	constexpr float AedirHalfSwordMaxForward = 118.f;
	constexpr float AedirHalfSwordRestRise = 4.f;
	constexpr float AedirHalfSwordRisePerForward = 0.22f;
	constexpr float AedirHalfSwordRisePerBack = 0.15f;
	constexpr float AedirHalfSwordRaisedRise = 15.f;
	constexpr float AedirHalfSwordYawLimit = 100.f;
	constexpr float AedirHalfSwordPitchMin = -45.f;
	constexpr float AedirHalfSwordPitchMax = 75.f;
	// The hands lie well apart on the weapon, a long one more so, as far as both arms still reach.
	constexpr float AedirHalfSwordHandsApartShare = 0.6f;
	constexpr float AedirHalfSwordHandsApartMinCm = 42.f;
	constexpr float AedirHalfSwordHandsApartMaxCm = 58.f;
	constexpr float AedirHalfSwordMinLengthCm = 45.f;
	constexpr float AedirHalfSwordSlideSeconds = 0.32f;
	constexpr float AedirHalfSwordHopCm = 8.f;
	constexpr float AedirSecondaryGripBlendSeconds = 0.3f;
	constexpr float AedirGripRestInterpSpeed = 3.f;
	// Thrust mode.
	// A thrust goes all the way out for about 400 pixels of the mouse pushed forward.
	constexpr float AedirThrustMouseExtension = 0.035f;
	constexpr float AedirThrustSteerShare = 0.25f;
	constexpr float AedirThrustHandMaxCm = 56.f;
	// A drawn-back thrust waits with the hands up by the shoulder on the weapon's side, the point forward on the enemy.
	constexpr float AedirThrustWaistForwardCm = 24.f;
	constexpr float AedirThrustWaistSideCm = 20.f;
	constexpr float AedirThrustWaistSideTwoHandCm = 14.f;
	constexpr float AedirThrustWaistUpCm = 26.f;
	// It goes out a shoulder's width from the middle with the point converging on the middle ahead, the elbow pointing back;
	// held in both hands, nearly from the middle with the arms straight out.
	constexpr float AedirThrustSideCm = 24.f;
	constexpr float AedirThrustSideTwoHandCm = 8.f;
	// The view looks down on the body, and the weight of the blade takes its point lower still: the thrust is asked this much above where the view looks, so it goes level at a man ahead.
	constexpr float AedirThrustViewPitchOffset = 40.f;
	constexpr float AedirThrustPitchMin = -45.f;
	constexpr float AedirThrustPitchMax = 35.f;
	constexpr float AedirThrustChestHeightCm = 30.f;
	constexpr float AedirThrustInwardYaw = 8.f;
	constexpr float AedirArmGuardRestYaw = 12.f;
	constexpr float AedirArmGuardRestPitch = 15.f;
	constexpr float AedirArmExtensionStep = 0.08f;
	constexpr int32 AedirArmorZoneCount = 4;
	constexpr int32 AedirLimbCount = 4;
	constexpr float AedirArmorMaxProtection = 0.9f;

	// A graze does little of what a weapon can do; the full damage takes a blow with this much energy behind it.
	constexpr float AedirImpactFullFlatJoules = 60.f;
	constexpr float AedirAIRestStaminaShare = 0.15f;
	constexpr float AedirImpactMaxSpeed = 5000.f;
	// The fastest a blow counts: a strong man's sword point at the end of a full swing.
	constexpr float AedirImpactCountedMaxSpeed = 3000.f;
	// Room the own body takes up, which a held blade keeps out of.
	constexpr float AedirOwnTrunkRadiusCm = 17.f;
	constexpr float AedirOwnHeadRadiusCm = 13.f;
	constexpr float AedirOwnThighRadiusCm = 9.f;
	constexpr float AedirOwnBladeGuardCm = 12.f;
	// Where the blade is wanted stays this much further clear of the own body than the body itself.
	constexpr float AedirOwnClearanceCm = 4.f;
	// How a blow that does not get through comes off the body, and how long a clean cut may carry on through.
	constexpr float AedirBluntBounce = 0.2f;
	constexpr double AedirPassThroughSeconds = 0.35;
	// How fast a caught blade has to have been going to tear itself out of the hand.
	constexpr float AedirWrenchSpeedBase = 2600.f;
	constexpr float AedirWrenchSpeedPerStrength = 12.f;
	constexpr float AedirWrenchTwoHandShare = 1.6f;
	// An edge needs this much energy, before armour, to go right through each part of the body. A blow well short of it
	// glances off, one in between bites in and sticks, and anything past it carries on.
	constexpr float AedirCutHeadJoules = 170.f;
	constexpr float AedirCutTorsoJoules = 180.f;
	constexpr float AedirCutArmJoules = 65.f;
	constexpr float AedirCutLegJoules = 100.f;
	constexpr float AedirCutGlanceShare = 0.3f;
	constexpr float AedirCutLuck = 0.2f;
	constexpr float AedirGlanceBounce = 0.35f;
	constexpr float AedirGlanceDamageShare = 0.4f;
	constexpr float AedirCutThroughKeep = 0.7f;
	// A stuck blade stays in until the hand pulls this far from it, more for every cm it went in, or until this long has
	// passed; torn out it opens the wound further.
	constexpr float AedirLodgedHoldSeconds = 4.f;
	constexpr float AedirLodgedTearCm = 14.f;
	constexpr double AedirLodgedTearPerDepth = 0.5;
	constexpr float AedirLodgedTearJoules = 30.f;
	constexpr float AedirLodgedTearJoulesPerCm = 4.f;
	// Pulled on, past a little give, it drags the body it is in and costs it its balance, at most this much each second.
	constexpr double AedirLodgedPullFreeCm = 4.0;
	constexpr float AedirLodgedDragImpulsePerSecond = 9000.f;
	constexpr float AedirLodgedBalancePerSecond = 1.2f;
	// How deep a point goes in: a bite at least, at most this share of the weapon, reached by a thrust this many times
	// what it takes to go through.
	constexpr float AedirLodgeMinDepthCm = 4.f;
	constexpr float AedirLodgeMaxDepthShare = 0.5f;
	constexpr float AedirLodgeDeepShare = 2.f;
	// A point driven in along the blade, or an axe's bit chopped this deep into its cut, stays in; any other edge drags on through.
	constexpr float AedirLodgeThrustAlignment = 0.75f;
	// What a blow to the head takes of the senses: nothing below a tap, then a point for every few joules that get through, so
	// a hard bare-headed blow takes most of them and a second one knocks a man down senseless.
	// A dent shows on plate from a blow this hard; a helmet is knocked off by one harder than this, the more likely the harder,
	// up to this chance, and flies off at this speed and lift.
	// The neck breaks from this many joules getting through, and that is death.
	constexpr float AedirBreakNeckJoules = 300.f;
	constexpr float AedirDentShowJoules = 40.f;
	constexpr float AedirHelmetOffFromJoules = 100.f;
	constexpr float AedirHelmetOffSpreadJoules = 280.f;
	constexpr float AedirHelmetOffMaxChance = 0.6f;
	constexpr float AedirHelmetOffSpeed = 250.f;
	constexpr float AedirHelmetOffLift = 150.f;
	constexpr float AedirDentDepthCm = 4.f;
	constexpr float AedirDentRadiusMinCm = 2.5f;
	constexpr float AedirDentRadiusMaxCm = 6.f;
	constexpr float AedirDentJoulesPerCm = 120.f;
	constexpr float AedirLodgeChopShare = 0.6f;
	constexpr double AedirLodgeHaftedBoxY = 0.035;
	constexpr float AedirCutBiteKeep = 0.4f;
	// Below this many joules a blow does no harm at all.
	constexpr float AedirImpactNoHarmJoules = 6.f;
	// Most of a blow goes into the wound. This share of it is what pushes the body off its feet.
	constexpr float AedirImpactBodyEnergyShare = 0.45f;
	// A weapon no button holds up any more strikes only while it is still really flying.
	constexpr double AedirLooseStrikeMinSpeed = 400.0;
	// A blow this hard is heard at full; a harder edged one also thumps the body it lands on.
	constexpr float AedirSfxFullJoules = 250.f;
	constexpr float AedirSfxHeavyJoules = 300.f;
	// A clash or a knock on the world is heard from this speed on, at full from this one.
	// An edge drawn over bare skin faster than AedirSliceLeastSpeed opens it every AedirSliceStepCm of the way, a cut of
	// AedirSliceSeverityMinMax by its speed up to AedirSliceFullSpeed (cm/s); a touch more than AedirSliceKeepSeconds after
	// the last starts a new line. An edge that glances off bare skin opens it as deep as AedirSliceGlanceSeverityMinMax.
	constexpr float AedirSliceLeastSpeed = 320.f;
	constexpr float AedirSliceFullSpeed = 1200.f;
	constexpr float AedirSliceStepCm = 2.5f;
	constexpr double AedirSliceKeepSeconds = 0.3;
	// An edge let through the skin stays let through this long after it last touched there, so it is not pushed back out of
	// the cut it made as it slows in it.
	constexpr float AedirSkinPassSeconds = 0.15f;
	// The parts a cutting edge will come to within this long, this near its way, are opened to it before it gets there.
	constexpr float AedirSkinPassAheadSeconds = 0.06f;
	constexpr float AedirSkinPassReachCm = 4.f;
	const FVector2f AedirSliceSeverityMinMax(0.02f, 0.2f);
	const FVector2f AedirSliceGlanceSeverityMinMax(0.12f, 0.35f);
	// A glancing edge opens the skin only past AedirGlanceCutLeastJoules, as deep as the glance can at AedirGlanceCutFullJoules.
	constexpr float AedirGlanceCutLeastJoules = 30.f;
	constexpr float AedirGlanceCutFullJoules = 150.f;
	// A blade another holds is watched for going through this one while it lies within AedirBladeWatchCm of it, the other
	// body within AedirBladeWatchReachCm.
	constexpr float AedirBladeWatchCm = 40.f;
	// How far to each side of the other blade's line this one must be seen to count as gone through it.
	constexpr float AedirBladeThroughLeastCm = 0.75f;
	// A held weapon is heard on the world as it first strikes a thing, again once it has been off it AedirWorldTouchGapSeconds,
	// faster across than AedirWorldKnockLeastSpeed cm/s, at most every AedirWorldKnockEverySeconds.
	constexpr double AedirWorldTouchGapSeconds = 0.12;
	constexpr float AedirWorldKnockLeastSpeed = 120.f;
	constexpr double AedirWorldKnockEverySeconds = 0.08;
	constexpr float AedirBladeWatchReachCm = 400.f;
	constexpr float AedirSfxHitMinSpeed = 250.f;
	constexpr float AedirSfxHitFullSpeed = 1500.f;
	// Two blades that stay touching while they slide along each other faster than AedirScrapeLeastSpeed and come into
	// each other slower than AedirScrapeMostIntoSpeed scrape (cm/s), heard every AedirScrapeSoundEverySeconds, its take by
	// the sliding speed up to AedirScrapeFullSpeed; a touch more than AedirScrapeTouchSeconds after the last is a new blow.
	constexpr float AedirScrapeLeastSpeed = 140.f;
	// A scrape is heard only once the blades have slid this far along each other still touching (cm): a touch, or two blades
	// only resting on each other while the hands shake, is not one.
	constexpr float AedirScrapeLeastSlideCm = 6.f;
	constexpr float AedirScrapeFullSpeed = 700.f;
	constexpr float AedirScrapeMostIntoSpeed = 180.f;
	constexpr double AedirScrapeTouchSeconds = 0.08;
	constexpr double AedirScrapeSoundEverySeconds = 0.3;
	// The clash's pitch met at both hilts, as against both tips (1).
	constexpr float AedirClashBasePitch = 0.9f;
	// A blade driven into another faster than AedirClashKnockFromSpeed (cm/s) is thrown back off it this far for each cm/s,
	// at most AedirClashKnockMaxCm, at most once every AedirClashKnockEverySeconds.
	constexpr float AedirClashKnockFromSpeed = 300.f;
	constexpr float AedirClashKnockCmPerSpeed = 0.006f;
	constexpr float AedirClashKnockMaxCm = 6.f;
	// Blades coming into each other slower than this (cm/s) only touch: heard faintly, if at all.
	constexpr float AedirClashLeastIntoSpeed = 60.f;
	// Blades crossed at more than this sine of the angle between them meet square to both.
	constexpr float AedirBladeCrossLeastSine = 0.3f;
	constexpr double AedirClashKnockEverySeconds = 0.2;
	// Steel on steel strikes sparks from AedirSparkFromSpeed, the most at AedirSparkFullSpeed (cm/s).
	constexpr float AedirSparkFromSpeed = 700.f;
	constexpr float AedirSparkFullSpeed = 1600.f;
	// Struck on something hard, a weapon springs back with this share of the speed it came in at, at most this fast (cm/s).
	constexpr float AedirReboundFromSpeed = 250.f;
	constexpr float AedirReboundShare = 0.12f;
	constexpr float AedirReboundMaxSpeed = 160.f;
	// The point of a swing hissing through the air: from this speed, at most once in this long.
	constexpr double AedirSfxWhooshSeconds = 0.3;
	constexpr float AedirImpactInjuryPerDamage = 0.012f;
	constexpr float AedirImpactLimbHealPerSecond = 0.002f;
	constexpr float AedirImpactRecoilScale = 0.35f;
	constexpr float AedirImpactStaminaPerEnergy = 0.01f;
	// However hard the blow, landing it costs no more breath than a few swings.
	constexpr float AedirImpactStaminaMax = 6.f;
	constexpr float AedirImpactPropImpulseScale = 0.6f;

	constexpr float AedirClashCacheInterval = 0.1f;
	constexpr float AedirClashSelfReflection = -0.3f;
	constexpr float AedirClashOtherReflection = 0.1f;
	constexpr float AedirClashBalanceScale = 0.1f;
	constexpr float AedirClashEnergyShare = 0.5f;

	// A slow chamber (knee up to the belly), then a snapping extension.
	constexpr float AedirKickDuration = 1.2f;
	constexpr float AedirKickStrikeStart = 0.56f;
	constexpr float AedirKickStrikeEnd = 0.8f;
	constexpr float AedirKickHitRadius = 8.f;
	constexpr float AedirKickMaxFootSpeed = 1200.f;
	// How long after a kick lands the hit log watches the kicker's body touching the one it kicked.
	constexpr float AedirKickContactWatchSeconds = 1.5f;
	constexpr float AedirKickRecoilBalance = 0.04f;
	constexpr float AedirKickMinBalance = 0.4f;
	constexpr float AedirKickPoseRiseSeconds = 0.3f;
	constexpr float AedirKickPoseFallSeconds = 0.35f;
	constexpr float AedirKickChamberTime = 0.42f;
	constexpr float AedirKickExtendTime = 0.62f;
	constexpr float AedirKickChamberRightCm = 6.f;
	constexpr float AedirKickExtendCm = 85.f;
	constexpr float AedirKickMaxYawDegrees = 70.f;
	constexpr float AedirKickPointStartTime = 0.2f;
	constexpr float AedirKickPointFullTime = 0.55f;
	constexpr float AedirKickPointEndTime = 0.9f;
	constexpr float AedirKickGroundBelowHipCm = 90.f;

	// A fight starts some way off: first the stance, then closing to the length of the arm and the weapon, then the blow.
	constexpr float AedirAIArmReachCm = 62.f;
	constexpr float AedirAIWeaponReachShare = 0.85f;
	constexpr float AedirAIStanceExtraCm = 280.f;
	// Armed, it keeps the length of its weapon: closer than this share of its reach it steps back, before the bodies touch.
	constexpr float AedirAIBackOffInput = 0.85f;
	// Room kept between the bodies, armed and bare-handed, and how wide the band is in which it neither closes nor gives way.
	constexpr float AedirAIArmedRoomCm = 30.f;
	constexpr float AedirAIUnarmedRoomCm = 16.f;
	// Bare-handed, a blow is begun only this far past the arm's reach, and the body steps in with it at this much of a walk
	// while it is drawn back and thrown, as long as it is further off than this.
	constexpr float AedirAIFistStrikeSlackCm = 6.f;
	constexpr float AedirAIFistStepInput = 0.55f;
	// Through a throw it keeps stepping in until this share of AIFistStrikeInCm.
	constexpr float AedirAIFistStepInShare = 1.f;
	// Further than this past where it fights from, it closes in at a run.
	constexpr float AedirAIPressRunCm = 60.f;
	// Walking up to where it means to stand, it comes on no faster than AedirAIArriveRate times the way still to go (per
	// second) and AedirAIArriveLeastSpeed cm/s more.
	constexpr float AedirAIArriveRate = 2.5f;
	constexpr float AedirAIArriveLeastSpeed = 35.f;
	constexpr float AedirAIKeepBandCm = 15.f;
	// A bare fist: how long a hook or an uppercut is drawn, a jab barely; how long the throw lasts and the fist comes back.
	constexpr float AedirAIFistWindupSeconds = 0.22f;
	constexpr float AedirAIJabWindupSeconds = 0.05f;
	constexpr float AedirAIFistThrowSeconds = 0.22f;
	constexpr float AedirAIFistRecoverSeconds = 0.3f;
	// How much of the rise or fall from the shoulder to the part aimed at a weapon blow follows.
	constexpr float AedirAIStrikeRiseShare = 0.8f;
	constexpr float AedirAIRunBeyondCm = 500.f;
	constexpr float AedirAIWindupSeconds = 0.4f;
	constexpr float AedirAIStrikeSeconds = 0.35f;
	constexpr float AedirAIRecoverSeconds = 0.35f;
	// One on the ground is struck down at this steeply, from as close as this, bent over it.
	constexpr float AedirAIGroundStrikePitch = -70.f;
	constexpr float AedirAIStoopCm = 200.f;
	constexpr float AedirAIContactRange = 110.f;
	constexpr float AedirAIHeadbuttAtGripsChance = 0.12f;
	constexpr float AedirAIKickChance = 0.08f;

	const FName AedirKickFootLeftBone(TEXT("foot_l"));
	const FName AedirKickFootRightBone(TEXT("foot_r"));
	const FName AedirKickPelvisBone(TEXT("pelvis"));

	float CombatSmoothStep01(float Alpha)
	{
		const float Clamped = FMath::Clamp(Alpha, 0.f, 1.f);
		return Clamped * Clamped * (3.f - 2.f * Clamped);
	}

	// How far the mouse has raised a weapon. Half of it runs straight, so the arm never stands still on its way up or down.
	float CombatRaiseShare(float AimPitch, float FullDegrees)
	{
		const float Linear = FMath::Clamp(AimPitch / FullDegrees, 0.f, 1.f);
		return (Linear + CombatSmoothStep01(Linear)) * 0.5f;
	}

	// A swing runs through its poses without slowing at any of them. Keys lie a quarter of the mouse travel apart from one end to the other.
	constexpr int32 CombatSwingKeysPerSide = 4;

	template <typename ValueType, typename KeyFunction>
	ValueType CombatSwingSpline(float Travel, const KeyFunction& Key)
	{
		const float Position = (FMath::Clamp(Travel, -1.f, 1.f) + 1.f) * CombatSwingKeysPerSide;
		const int32 Index = FMath::Clamp(FMath::FloorToInt(Position), 0, CombatSwingKeysPerSide * 2 - 1);
		const float T = Position - Index;
		const auto KeyAt = [&Key](int32 At) { return Key(FMath::Clamp(static_cast<float>(At) / CombatSwingKeysPerSide - 1.f, -1.f, 1.f)); };
		const ValueType P0 = KeyAt(Index - 1);
		const ValueType P1 = KeyAt(Index);
		const ValueType P2 = KeyAt(Index + 1);
		const ValueType P3 = KeyAt(Index + 2);
		return ((P1 * 2.f) + (P2 - P0) * T + (P0 * 2.f - P1 * 5.f + P2 * 4.f - P3) * (T * T) + (P1 * 3.f - P0 - P2 * 3.f + P3) * (T * T * T)) * 0.5f;
	}

	FVector QuadraticBezier(const FVector& A, const FVector& Control, const FVector& B, float T)
	{
		const float Inverse = 1.f - T;
		return A * (Inverse * Inverse) + Control * (2.f * Inverse * T) + B * (T * T);
	}

	// A weapon made of wood: a club, a staff. The rest of what is held to strike with is steel.
	bool CombatIsWooden(const AAedirItemActor* Item)
	{
		if (!Item)
		{
			return false;
		}
		const FString Name = Item->ItemName.ToString();
		return Name.Contains(TEXT("Club")) || Name.Contains(TEXT("Staff")) || Name.Contains(TEXT("Cudgel")) || Name.Contains(TEXT("Stick"));
	}

	bool CombatBoneNameContainsAny(const FString& BoneName, const TCHAR* const* Tokens, int32 TokenCount)
	{
		for (int32 Index = 0; Index < TokenCount; ++Index)
		{
			if (BoneName.Contains(Tokens[Index], ESearchCase::IgnoreCase))
			{
				return true;
			}
		}

		return false;
	}
}

UAedirCombatComponent::UAedirCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);

	ArmorProtection.Init(0.f, AedirArmorZoneCount);
	LimbInjury.Init(0.f, AedirLimbCount);
}

void UAedirCombatComponent::BeginPlay()
{
	Super::BeginPlay();

	Creature = Cast<AAedirCreature>(GetOwner());
}

void UAedirCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!Creature)
	{
		return;
	}

	const bool bAuthority = IsAuthoritative();

	FlinchLeft[0] = FMath::Max(FlinchLeft[0] - DeltaTime, 0.f);
	FlinchLeft[1] = FMath::Max(FlinchLeft[1] - DeltaTime, 0.f);

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		GuardAlpha[Index] = FMath::FInterpConstantTo(GuardAlpha[Index], IsGuardActive(Hand) ? 1.f : 0.f, DeltaTime, AedirGuardBlendSpeed);
		SwingCooldownRemaining[Index] = FMath::Max(0.f, SwingCooldownRemaining[Index] - DeltaTime);
	}

	KickCooldownRemaining = FMath::Max(0.f, KickCooldownRemaining - DeltaTime);
	const bool bRising = Creature->Balance && (Creature->Balance->IsGettingUp() || Creature->Balance->IsSettling()) && !Creature->Balance->IsHoisting();
	RisingStrikeCalmLeft = bRising ? StrikeAfterRisingSeconds : FMath::Max(RisingStrikeCalmLeft - DeltaTime, 0.f);

	UpdateSwings(DeltaTime);

	if (bAuthority || IsAutonomousProxy())
	{
		UpdateTwoHandGrip();
	}

	UpdateGrip(DeltaTime);

	UpdateKick(DeltaTime);
	UpdateKickLaunch(DeltaTime);
	UpdateHeadbutt(DeltaTime);

	if (bAuthority && !Creature->IsPlayerControlled())
	{
		bAIWantsStoop = false;
		UpdateAI(DeltaTime);
		// Bent over someone down, it stands up again as soon as it is no longer at that, however it left off: the fight
		// over, the foe gone or up again, or gone after something else.
		if (bAIStooped && !bAIWantsStoop && Creature && Creature->bIsCrouched)
		{
			Creature->UnCrouch();
		}
		bAIStooped &= bAIWantsStoop;
	}

	UpdateArms(DeltaTime);
	UpdateBladeContacts(DeltaTime);
	UpdateLeadFoot();
	UpdateObjectCarry();
	UpdateHeldWeight(DeltaTime);
	UpdateGripJoint(DeltaTime);

	if (bAuthority)
	{
		ClashedThisTick.Reset();
		StruckThisTick.Reset();
		UpdateClashes(DeltaTime);
		HealLimbInjuries(DeltaTime);

		for (int32 Index = 0; Index < 2; ++Index)
		{
			UpdateImpacts(static_cast<EAedirHand>(Index), Arms[Index], DeltaTime);
		}

		for (int32 Index = 0; Index < 2; ++Index)
		{
			PublishArmState(static_cast<EAedirHand>(Index), Arms[Index]);
		}
	}
	else if (IsAutonomousProxy())
	{
		SendArmAimToServer(DeltaTime);
	}

	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAedirArmDynamics& Arm = Arms[Index];
		Arm.PrevHandWorld = Arm.HandWorld;
		Arm.PrevTipWorld = ComputeArmTip(static_cast<EAedirHand>(Index), Arm);
	}
}

void UAedirCombatComponent::TakeWind(AAedirCreature* Victim, EAedirBodyZone Zone, float Stamina)
{
	if (Zone != EAedirBodyZone::Torso || !Victim || !Victim->Stats || !IsAuthoritative() || Stamina <= 0.f || Victim->Stats->bInvulnerable)
	{
		return;
	}
	const float Lost = FMath::Min(Stamina, Victim->Stats->GetStamina());
	Victim->Stats->ConsumeStamina(Lost);
	UE_LOG(LogAedir, Log, TEXT("[Wind] %s loses %.0f stamina to a blow to the body, %.0f left"), *Victim->GetName(), Lost, Victim->Stats->GetStamina());
}

void UAedirCombatComponent::CrushPlace(AAedirCreature* Victim, FName Bone, const FVector& At, const FVector& Normal, float EnergyJoules, float Protection)
{
	if (!Victim || !Victim->Wounds || !IsAuthoritative() || (Victim->Stats && (Victim->Stats->bInvulnerable || Victim->Stats->IsDead())))
	{
		return;
	}
	const EAedirCrush Reached = Victim->Wounds->AddCrush(Bone, At, Normal, EnergyJoules, Protection);
	// Each blow more on a skull or a chest already crushed there, or beaten long all over, hurts as a wound does, past where
	// fists stop.
	if (Reached == EAedirCrush::None && ClassifyBodyZone(Bone) != EAedirBodyZone::Arm && ClassifyBodyZone(Bone) != EAedirBodyZone::Leg
		&& EnergyJoules * (1.f - Protection) >= Victim->Wounds->CrushLeastBlowJoules && (Victim->Wounds->IsBoneCrushedAt(Bone, At) || Victim->Wounds->IsBoneWornThrough(Bone)))
	{
		const float Taken = Victim->ReceiveCreatureDamage(CrushedBoneBlowDamage, EAedirHarm::Blow);
		UE_LOG(LogAedir, Log, TEXT("[Crush] %s is struck again on the crushed bone at %s (worn %.0f J): %.1f damage"), *Victim->GetName(), *Bone.ToString(), Victim->Wounds->GetBluntWear(Bone), Taken);
		return;
	}
	if (Reached < EAedirCrush::FleshCrushed)
	{
		return;
	}
	const EAedirBodyZone Zone = ClassifyBodyZone(Bone);
	EAedirLimb Limb = EAedirLimb::LeftArm;
	const bool bLimb = GetBoneLimb(Bone, Limb);
	const bool bNeck = Bone.ToString().StartsWith(TEXT("neck"));
	if (Reached == EAedirCrush::FleshCrushed)
	{
		// The flesh under the blows is pulped: it hurts and weakens, a limb can do less with it, the head reels, the trunk
		// cannot get its breath.
		const float Taken = Victim->ReceiveCreatureDamage(CrushFleshDamage, Zone == EAedirBodyZone::Head ? EAedirHarm::HeadKnock : EAedirHarm::Knock);
		if (bLimb && Victim->Combat)
		{
			Victim->Combat->ApplyLimbInjury(Limb, CrushFleshInjury);
		}
		if (Zone == EAedirBodyZone::Head && Victim->Stats)
		{
			Victim->Stats->LoseConsciousness(CrushHeadSenses);
		}
		TakeWind(Victim, Zone, CrushTrunkStamina);
		UE_LOG(LogAedir, Log, TEXT("[Crush] %s's flesh at %s is crushed: %.1f damage%s"), *Victim->GetName(), *Bone.ToString(), Taken,
			bLimb ? TEXT(", the limb hurt") : Zone == EAedirBodyZone::Head ? TEXT(", the senses shaken") : TEXT(", the wind taken"));
		return;
	}
	// The bone under the blows gives: a limb's breaks there, the neck's kills, the skull's knocks the body senseless, the ribs
	// cave in.
	UAedirSfxSubsystem::Play(this, EAedirSfx::Bone, At, 1.f);
	const float Taken = Victim->ReceiveCreatureDamage(CrushBoneDamage, EAedirHarm::Blow);
	if (bLimb)
	{
		Victim->Wounds->BreakLimb(Limb, FMath::Max(UAedirWoundComponent::GetBoneBreakLevel(Bone), 1));
		if (Victim->Combat)
		{
			Victim->Combat->ApplyLimbInjury(Limb, 1.f);
		}
	}
	else if (bNeck && Victim->Stats)
	{
		UE_LOG(LogAedir, Log, TEXT("[Bone] %s's neck breaks under the blows on it."), *Victim->GetName());
		Victim->Stats->Die();
	}
	else if (Zone == EAedirBodyZone::Head && Victim->Stats)
	{
		Victim->Stats->LoseConsciousness(100.f);
	}
	else
	{
		TakeWind(Victim, Zone, CrushTrunkStamina * 2.f);
	}
	UE_LOG(LogAedir, Log, TEXT("[Crush] %s's bone at %s is crushed: %.1f damage%s"), *Victim->GetName(), *Bone.ToString(), Taken,
		bLimb ? TEXT(", the limb broken there") : bNeck ? TEXT(", the neck broken") : Zone == EAedirBodyZone::Head ? TEXT(", knocked senseless") : TEXT(", the ribs or the collarbone broken"));
}

void UAedirCombatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UAedirCombatComponent, bLeftGuard);
	DOREPLIFETIME(UAedirCombatComponent, AITarget);
	DOREPLIFETIME(UAedirCombatComponent, bOffHandFree);
	DOREPLIFETIME(UAedirCombatComponent, bHalfSwordToggled);
	DOREPLIFETIME(UAedirCombatComponent, bRightGuard);
	DOREPLIFETIME(UAedirCombatComponent, LeftSwing);
	DOREPLIFETIME(UAedirCombatComponent, RightSwing);
	DOREPLIFETIME(UAedirCombatComponent, LeftArmNet);
	DOREPLIFETIME(UAedirCombatComponent, RightArmNet);
	DOREPLIFETIME(UAedirCombatComponent, bTwoHandGrip);
	DOREPLIFETIME(UAedirCombatComponent, KickNet);
	DOREPLIFETIME_CONDITION(UAedirCombatComponent, HeadbuttCount, COND_SkipOwner);
	DOREPLIFETIME(UAedirCombatComponent, ArmorProtection);
	DOREPLIFETIME(UAedirCombatComponent, LimbInjury);
}

void UAedirCombatComponent::SetGuard(EAedirHand Hand, bool bActive)
{
	if (!Creature)
	{
		return;
	}
	// A broken or lost arm raises no guard.
	if (bActive && Creature->Wounds && Creature->Wounds->HasUselessArm(Hand == EAedirHand::Left))
	{
		return;
	}

	if (IsAuthoritative())
	{
		SetGuardInternal(Hand, bActive);
	}
	else if (Creature->IsLocallyControlled())
	{
		SetGuardInternal(Hand, bActive);
		ServerSetGuard(Hand, bActive);
	}
}

void UAedirCombatComponent::AddSwingInput(EAedirHand Hand, FVector2D MouseDeltaThisFrame, float DeltaTime)
{
	if (!Creature || !Creature->IsLocallyControlled() || DeltaTime <= 0.f || !IsGuardActive(Hand))
	{
		return;
	}

	// The second hand of a two-hand grip is placed by the grip, so its button steers the primary hand unless that has its own.
	if (IsSecondaryGripHand(Hand))
	{
		const EAedirHand PrimaryHand = GetGripHand();
		if (IsGuardActive(PrimaryHand))
		{
			return;
		}
		Hand = PrimaryHand;
	}

	FAedirArmDynamics& Arm = GetArm(Hand);
	if (Arm.bScriptedControl)
	{
		return;
	}

	if (IsObjectGrip())
	{
		const AAedirItemActor* Object = GetHeldItem(Hand);
		const float MouseShare = AedirObjectMouseShare / (1.f + (Object ? Object->Weight : 0.f) / AedirObjectMouseWeightKg);
		const float ObjectThrow = FMath::Clamp((static_cast<float>(MouseDeltaThisFrame.Size()) / DeltaTime - AedirArmGuardSpeedLow) / (AedirArmGuardSpeedHigh - AedirArmGuardSpeedLow), 0.f, 1.f);
		Arm.PunchBlend = FMath::FInterpTo(Arm.PunchBlend, ObjectThrow, DeltaTime, ObjectThrow > Arm.PunchBlend ? AedirArmPunchRiseSpeed : AedirArmPunchFallSpeed);
		Arm.AimOffsetDeg.X = FMath::Clamp(Arm.AimOffsetDeg.X + MouseDeltaThisFrame.X * AimSensitivity * MouseShare, -AedirObjectYawLimit, AedirObjectYawLimit);
		Arm.AimOffsetDeg.Y = FMath::Clamp(Arm.AimOffsetDeg.Y + MouseDeltaThisFrame.Y * AimSensitivity * MouseShare, AedirObjectPitchMin, AedirObjectPitchMax);
		return;
	}

	if (IsWeaponStance(Hand))
	{
		const float WeaponMouseSpeed = static_cast<float>(MouseDeltaThisFrame.Size()) / DeltaTime;
		Arm.MouseSpeed = FMath::Max(WeaponMouseSpeed, FMath::FInterpTo(Arm.MouseSpeed, WeaponMouseSpeed, DeltaTime, AedirArmMouseSpeedSmoothing));
		const float WeaponThrow = FMath::Clamp((Arm.MouseSpeed - AedirArmGuardSpeedLow) / (AedirArmGuardSpeedHigh - AedirArmGuardSpeedLow), 0.f, 1.f);
		Arm.PunchBlend = FMath::FInterpTo(Arm.PunchBlend, WeaponThrow, DeltaTime, WeaponThrow > Arm.PunchBlend ? AedirArmPunchRiseSpeed : AedirArmPunchFallSpeed);

		if (bThrustMode)
		{
			// Forward and back on the mouse drive the blade along its own line; sideways only steers the point.
			Arm.Extension = FMath::Clamp(Arm.Extension + static_cast<float>(MouseDeltaThisFrame.Y) * AedirThrustMouseExtension, 0.f, 1.f);
			Arm.AimOffsetDeg.X = FMath::Clamp(Arm.AimOffsetDeg.X + MouseDeltaThisFrame.X * AimSensitivity * AedirFistMouseShare, -AedirWeaponYawLimit, AedirWeaponYawLimit);
			return;
		}

		Arm.AimOffsetDeg.X = FMath::Clamp(Arm.AimOffsetDeg.X + MouseDeltaThisFrame.X * AimSensitivity * AedirWeaponMouseShare, -AedirWeaponYawLimit, AedirWeaponYawLimit);
		Arm.AimOffsetDeg.Y = FMath::Clamp(Arm.AimOffsetDeg.Y + MouseDeltaThisFrame.Y * AimSensitivity * AedirWeaponMouseUpShare, AedirWeaponPitchMin, AedirWeaponRaiseFullDegrees);
		return;
	}

	// A quick mouse movement throws the arm out along the aim; a slow one pulls it back to the guard in front of the face.
	const float RawSpeed = static_cast<float>(MouseDeltaThisFrame.Size()) / DeltaTime;
	// Attack is instant so a flick counts at once; the speed then decays smoothly.
	Arm.MouseSpeed = FMath::Max(RawSpeed, FMath::FInterpTo(Arm.MouseSpeed, RawSpeed, DeltaTime, AedirArmMouseSpeedSmoothing));
	const float PunchTarget = FMath::Clamp((Arm.MouseSpeed - AedirFistPunchSpeedLow) / (AedirFistPunchSpeedHigh - AedirFistPunchSpeedLow), 0.f, 1.f);
	Arm.PunchBlend = FMath::FInterpTo(Arm.PunchBlend, PunchTarget, DeltaTime, PunchTarget > Arm.PunchBlend ? AedirArmPunchRiseSpeed : AedirArmPunchFallSpeed);

	// Mouse Y input is positive when the mouse moves up, so moving the mouse up raises the arm.
	// Outwards the arm sweeps a 90 degree arc, across the body it only reaches a little past the centre line.
	// A quick throw drives the fist out along where it was aimed: the throw itself moves the aim only a little, or every punch
	// would rise from low to high as the mouse goes up and pass over the guard instead of into it.
	const float AimShare = 1.f - AedirPunchAimHold * PunchTarget;
	const float OutwardSign = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float OutwardYaw = FMath::Clamp(Arm.AimOffsetDeg.X * OutwardSign + MouseDeltaThisFrame.X * OutwardSign * AimSensitivity * AedirFistMouseShare * AimShare, -AedirArmAcrossYawLimit, AedirArmOutwardYawLimit);
	Arm.AimOffsetDeg.X = OutwardYaw * OutwardSign;
	Arm.AimOffsetDeg.Y = FMath::Clamp(Arm.AimOffsetDeg.Y + MouseDeltaThisFrame.Y * AimSensitivity * AedirFistMouseShare * AimShare, AedirArmAimPitchMin, AedirFistAimPitchMax);
}

void UAedirCombatComponent::AddExtensionInput(EAedirHand Hand, float WheelDelta)
{
	FAedirArmDynamics& Arm = GetArm(Hand);
	Arm.Extension = FMath::Clamp(Arm.Extension + WheelDelta * AedirArmExtensionStep, 0.f, 1.f);
}

bool UAedirCombatComponent::StartSwing(EAedirHand Hand, EAedirSwingType Type)
{
	return TryStartSwing(Hand, Type, FVector2D::ZeroVector);
}

void UAedirCombatComponent::SetArmorProtection(EAedirBodyZone Zone, float Protection)
{
	const int32 Index = static_cast<int32>(Zone);
	if (!IsAuthoritative() || !ArmorProtection.IsValidIndex(Index))
	{
		return;
	}

	ArmorProtection[Index] = FMath::Clamp(Protection, 0.f, AedirArmorMaxProtection);
}

float UAedirCombatComponent::GetArmorProtection(EAedirBodyZone Zone) const
{
	const int32 Index = static_cast<int32>(Zone);
	return ArmorProtection.IsValidIndex(Index) ? ArmorProtection[Index] : 0.f;
}

float UAedirCombatComponent::GetLimbInjury(EAedirLimb Limb) const
{
	const int32 Index = static_cast<int32>(Limb);
	return LimbInjury.IsValidIndex(Index) ? LimbInjury[Index] : 0.f;
}

FVector UAedirCombatComponent::GetHandVelocity(EAedirHand Hand) const
{
	return GetArm(Hand).HandVelocity;
}

FVector UAedirCombatComponent::GetTipWorld(EAedirHand Hand) const
{
	if (!Creature)
	{
		return FVector::ZeroVector;
	}

	return ComputeArmTip(Hand, GetArm(Hand));
}

bool UAedirCombatComponent::IsGuardActive(EAedirHand Hand) const
{
	// Lying awake the guard is held as standing; getting up, only by the one hand kept off the ground.
	const bool bDown = Creature && Creature->Balance && Creature->Balance->IsHandOnGround(HandIndex(Hand));
	return (Hand == EAedirHand::Left ? bLeftGuard : bRightGuard) && FlinchLeft[HandIndex(Hand)] <= 0.f && !bDown;
}

bool UAedirCombatComponent::IsInFightStance() const
{
	return bLeftGuard || bRightGuard;
}

void UAedirCombatComponent::Flinch(EAedirHand Hand, float Seconds)
{
	if (!Creature)
	{
		return;
	}
	FlinchLeft[HandIndex(Hand)] = FMath::Max(Seconds, 0.f);
	if (Seconds > 0.f)
	{
		CancelSwing(Hand);
	}
}

bool UAedirCombatComponent::GetGuardPose(EAedirHand Hand, float& OutAlpha) const
{
	OutAlpha = GuardAlpha[HandIndex(Hand)];
	return OutAlpha > 0.001f;
}

bool UAedirCombatComponent::GetSwingPose(EAedirHand Hand, FVector& OutHandTargetWorld, float& OutAlpha) const
{
	const FAedirArmDynamics& Arm = GetArm(Hand);
	if (IsSecondaryGripHand(Hand) && IsGripHeld() && !IsObjectGrip())
	{
		OutAlpha = 1.f;
		OutHandTargetWorld = GetGripPointWorld();
		return true;
	}

	OutAlpha = Arm.ActiveAlpha;
	if (OutAlpha <= 0.001f)
	{
		return false;
	}

	OutHandTargetWorld = Arm.HandWorld;
	return true;
}

float UAedirCombatComponent::GetFistAlpha(EAedirHand Hand) const
{
	// A hand around a handle is closed. A hand on a big object lies open on its surface.
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	if (HeldItem)
	{
		return HeldItem->ItemClass == EAedirItemClass::Object ? AedirObjectFistAlpha : HeldItem->GetHoldCurl();
	}
	if (Creature && Creature->Interaction && Creature->Interaction->IsGrabbingBody(Hand))
	{
		return 1.f;
	}
	// The second hand of a two-handed hold closes on the grip as it comes onto it, whether or not the weapon counts as held
	// by it (a sword that is only one hand's but held in both).
	if (IsSecondaryGripHand(Hand) && !IsObjectGrip())
	{
		return FMath::Max(CombatSmoothStep01(SecondaryGripBlend), GuardAlpha[HandIndex(Hand)]);
	}

	return GuardAlpha[HandIndex(Hand)];
}

FString UAedirCombatComponent::DevDescribeArm(EAedirHand Hand) const
{
	const FAedirArmDynamics& Arm = GetArm(Hand);
	const FTransform& Body = Creature->GetActorTransform();
	const FVector Target = IsWeaponStance(Hand) ? ComputeWeaponTargetDir(Hand, Arm) : ComputeCarriedDir(Hand);
	const FRotator Want = Body.InverseTransformVectorNoScale(Target).Rotation();
	const FRotator Has = Body.InverseTransformVectorNoScale(Arm.WeaponDir).Rotation();
	const FVector HandLocal = Body.InverseTransformPosition(Arm.HandWorld);
	const FVector Wanted = Body.InverseTransformPosition(ComputeArmTarget(Hand, Arm));
	return FString::Printf(TEXT("fist aim %.0f %.0f punch %.2f, aim %.0f %.0f stance %d grip %d blade want p%.0f y%.0f has p%.0f y%.0f hand %.0f %.0f %.0f wants %.0f %.0f %.0f, held %d blend %.2f active %.2f gripper %d item len %.0f hafted %d pole %d"), Arm.AimOffsetDeg.X, Arm.AimOffsetDeg.Y, Arm.PunchBlend, Arm.PoseAimDeg.X, Arm.PoseAimDeg.Y, IsWeaponStance(Hand) ? 1 : 0, bTwoHandGrip ? 1 : 0,
		Want.Pitch, Want.Yaw, Has.Pitch, Has.Yaw, HandLocal.X, HandLocal.Y, HandLocal.Z, Wanted.X, Wanted.Y, Wanted.Z, IsGripHeld() ? 1 : 0, SecondaryGripBlend, Arm.ActiveAlpha, Hand == GetGripHand() ? 1 : 0, GetHeldItem(Hand) ? GetHeldItem(Hand)->GetWeaponLength() : 0.f, GetHeldItem(Hand) && GetHeldItem(Hand)->IsHafted() ? 1 : 0, IsPolearm(GetHeldItem(Hand)) ? 1 : 0);
}

bool UAedirCombatComponent::WantsPosedArm(EAedirHand Hand) const
{
	if (CVarAedirPosedArms.GetValueOnGameThread() == 0 || !Creature)
	{
		return false;
	}
	const EAedirHand Holding = IsSecondaryGripHand(Hand) ? GetGripHand() : Hand;
	const FAedirArmDynamics& Arm = GetArm(Holding);
	const AAedirItemActor* Item = GetHeldItem(Holding);
	// Up in the stance, or a weapon carried at rest: both are poses read off the stills, shown as they are.
	const bool bWeapon = Item && (IsWeaponStance(Holding) || Item->ItemClass == EAedirItemClass::Weapon);
	const UAedirInteractionComponent* Interaction = Creature->Interaction.Get();
	FVector HolsterDir;
	float HolsterShare = 0.f;
	const bool bStowing = Interaction && (Interaction->GetHolsterAim(Holding, HolsterDir, HolsterShare) || Interaction->GetHandState(Holding) == EAedirHandState::Reaching);
	return bWeapon && !bStowing && !Arm.bScriptedControl && !Arm.LodgedIn.IsValid();
}

FString UAedirCombatComponent::DevMeasurePose(EAedirHand Hand) const
{
	// What the pose asks of the hand and the blade, and where the hand and the held weapon really are: in the body's own frame
	// (forward, right, up from the middle of the capsule; pitch up, yaw right).
	const FAedirArmDynamics& Arm = GetArm(Hand);
	const FTransform& Body = Creature->GetActorTransform();
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const FRotator Want = Body.InverseTransformVectorNoScale(ComputeWeaponModelDir(Hand, Arm)).Rotation();
	const FVector WantHand = ComputeStanceHandLocal(Hand, Arm) * static_cast<float>(Creature->GetActorScale3D().X);
	const FRotator Has = Item ? Body.InverseTransformVectorNoScale(Item->GetActorForwardVector()).Rotation() : FRotator::ZeroRotator;
	const USkeletalMeshComponent* Mesh = Creature->GetMesh();
	const FVector HasHand = Mesh ? Body.InverseTransformPositionNoScale(Mesh->GetBoneLocation(Hand == EAedirHand::Right ? TEXT("hand_r") : TEXT("hand_l"))) : FVector::ZeroVector;
	const float BladeOff = Item ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Want.Vector(), Has.Vector())), -1.f, 1.f))) : 0.f;
	return FString::Printf(TEXT("aim %.0f %.0f want blade p%.0f y%.0f hand %.0f %.0f %.0f | has blade p%.0f y%.0f hand %.0f %.0f %.0f | blade off %.0f deg, hand off %.0f cm | servo %.0f deg %.0f cm"),
		Arm.PoseAimDeg.X, Arm.PoseAimDeg.Y, Want.Pitch, Want.Yaw, WantHand.X, WantHand.Y, WantHand.Z, Has.Pitch, Has.Yaw, HasHand.X, HasHand.Y, HasHand.Z, BladeOff, FVector::Dist(WantHand, HasHand),
		FMath::RadiansToDegrees(static_cast<float>(Arm.ServoBladeLocal.GetAngle())), Arm.ServoHandLocal.Size());
}

void UAedirCombatComponent::DevSetArmAim(EAedirHand Hand, FVector2D AimDegrees, float Extension)
{
	FAedirArmDynamics& Arm = GetArm(Hand);
	Arm.AimOffsetDeg = AimDegrees;
	Arm.PoseAimDeg = AimDegrees;
	Arm.PoseAimSpeed = FVector2D::ZeroVector;
	Arm.Extension = FMath::Clamp(Extension, 0.f, 1.f);
}

void UAedirCombatComponent::DevHoldKick(float Share)
{
	DevKickHoldShare = Share;
}

void UAedirCombatComponent::SetThrustMode(bool bActive)
{
	bThrustMode = bActive;
	UE_LOG(LogAedir, Log, TEXT("[Thrust] %s %s"), *GetNameSafe(Creature), bActive ? TEXT("on") : TEXT("off"));
	if (Creature && !IsAuthoritative() && Creature->IsLocallyControlled())
	{
		ServerSetThrustMode(bActive);
	}
}

void UAedirCombatComponent::ServerSetThrustMode_Implementation(bool bActive)
{
	bThrustMode = bActive;
}

bool UAedirCombatComponent::IsWeaponStance(EAedirHand Hand) const
{
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	// The carrying hand of a two-handed hold keeps its place while the other hand lets go for a moment, so that hand can take
	// hold again where it let go; dropped to the side, the grip would be out of the other arm's reach for good.
	return HeldItem && HeldItem->ItemClass == EAedirItemClass::Weapon && (IsArmActive(Hand) || (bTwoHandGrip && Hand == GetGripHand()));
}

bool UAedirCombatComponent::IsGripHeld() const
{
	return bTwoHandGrip && GripLostSeconds <= 0.f && !(Creature && Creature->Interaction && Creature->Interaction->IsHolsterMoving());
}

bool UAedirCombatComponent::IsHalfSwording() const
{
	return HalfSwordAlpha > 0.f;
}

bool UAedirCombatComponent::IsObjectGrip() const
{
	const AAedirItemActor* Item = GetHeldItem(EAedirHand::Left);
	return bTwoHandGrip && Item && Item->ItemClass == EAedirItemClass::Object && Item == GetHeldItem(EAedirHand::Right);
}

bool UAedirCombatComponent::IsHangingWeapon(EAedirHand Hand) const
{
	const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
	FVector HolsterDir;
	float HolsterShare = 0.f;
	// An empty hand on its way to the belt turns as the belt wants it.
	const AAedirItemActor* Item = GetHeldItem(Hand);
	return Item && Item->ItemClass == EAedirItemClass::Weapon && !IsWeaponStance(Hand) && Interaction && !Interaction->GetHolsterAim(Hand, HolsterDir, HolsterShare) && !Interaction->IsPassingHeld(Hand);
}

float UAedirCombatComponent::GetHalfSwordShare() const
{
	return CombatSmoothStep01(HalfSwordAlpha);
}

bool UAedirCombatComponent::CanHalfSword(const AAedirItemActor* Item)
{
	return Item && Item->ItemClass == EAedirItemClass::Weapon && Item->GetWeaponLength() >= AedirHalfSwordMinLengthCm;
}

void UAedirCombatComponent::UpdateObjectCarry()
{
	const bool bObjectGrip = IsObjectGrip();
	AAedirItemActor* Item = bObjectGrip ? GetHeldItem(EAedirHand::Left) : nullptr;
	if (!Item)
	{
		return;
	}

	// The middle of the object is the hand of the arm dynamics, so its weight slows the swing. What it runs into stops it.
	FAedirArmDynamics& Arm = GetArm(GetGripHand());
	const FVector From = Item->GetBoundsCenterWorld();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCarriedObject), false);
	Params.AddIgnoredActor(Creature);
	Params.AddIgnoredActor(Item);
	FHitResult Hit;
	if (GetWorld() && !Arm.bScriptedControl && GetWorld()->SweepSingleByObjectType(Hit, From, Arm.HandWorld, FQuat::Identity, GetHeldBlockObjects(), FCollisionShape::MakeSphere(Item->GetHoldRadiusCm()), Params) && !Hit.bStartPenetrating)
	{
		UPrimitiveComponent* Other = Hit.GetComponent();
		if (Other && Other->IsSimulatingPhysics() && Other->GetMass() <= AedirBladeBlockMassKg)
		{
			if (IsAuthoritative())
			{
				Other->AddImpulseAtLocation(Arm.HandVelocity.GetClampedToMaxSize(AedirBladePushMaxSpeed) * (Other->GetMass() * AedirBladePushShare), Hit.ImpactPoint);
			}
		}
		else
		{
			Arm.HandWorld = Hit.Location;
			Arm.HandVelocity = FVector::ZeroVector;
		}
	}

	Item->SetActorLocation(Item->GetActorLocation() + (Arm.HandWorld - From));
}

FCollisionObjectQueryParams UAedirCombatComponent::GetHeldBlockObjects()
{
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	// Weapons in a hand are of their own kind, so they meet each other and not their holders' bodies.
	Objects.AddObjectTypesToQuery(AAedirItemActor::HeldWeaponChannel);
	return Objects;
}

bool UAedirCombatComponent::SweepHeldBlade(const AAedirItemActor* Item, const FVector& HandWorld, const FVector& Direction, float LengthCm, FHitResult& OutHit) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirHeldBlade), false);
	Params.AddIgnoredActor(Creature);
	Params.AddIgnoredActor(Item);
	// What hangs on the belt or lies in the other hand does not stop a swing.
	TArray<AActor*> Carried;
	Creature->GetAttachedActors(Carried);
	Params.AddIgnoredActors(Carried);
	if (!GetWorld())
	{
		return false;
	}
	// Another body does not stop the blade here short of it: the blade goes on to meet it, and the blow decides whether it
	// stops on it, bites or goes through. Steel and the world still stop it.
	for (int32 Try = 0; Try < AedirBladeSweepTries; ++Try)
	{
		if (!GetWorld()->SweepSingleByObjectType(OutHit, HandWorld + Direction * AedirBladeGuardCm, HandWorld + Direction * LengthCm, FQuat::Identity, GetHeldBlockObjects(), FCollisionShape::MakeSphere(AedirBladeRadiusCm), Params))
		{
			return false;
		}
		AAedirCreature* Body = Cast<AAedirCreature>(OutHit.GetActor());
		if (!Body || OutHit.GetComponent() != Body->GetMesh())
		{
			return true;
		}
		Params.AddIgnoredActor(Body);
	}
	return false;
}

void UAedirCombatComponent::ResolveHeldCollision(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& PrevHand, const FVector& PrevDir, float DeltaTime)
{
	// Every blade meets what is in its way, an attack an NPC plays out as much as one the player swings.
	const AAedirItemActor* Item = GetHeldItem(Hand);
	if (!Item || Item->ItemClass != EAedirItemClass::Weapon || !(IsWeaponStance(Hand) || Arm.bScriptedControl) || PrevDir.IsNearlyZero())
	{
		return;
	}

	const float Length = Item->GetWeaponLength() * static_cast<float>(Creature->GetActorScale3D().X);
	FHitResult Hit;
	if (!SweepHeldBlade(Item, Arm.HandWorld, Arm.WeaponDir, Length, Hit))
	{
		return;
	}
	if (CVarAedirHeldBlockLog.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogAedir, Display, TEXT("[HeldBlock] %s blade stopped by %s (%s)"), *GetNameSafe(Creature), *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()));
	}
	// The ground does not hold a held blade: the stance keeps it off the ground already, and stopped there the arm stayed
	// caught where it last was clear, wherever the mouse went next (3,600 stops in one run of the stance grid). Walls,
	// bodies and weapons still stop it.
	const bool bGround = Hit.ImpactNormal.Z > AedirHeldGroundNormalZ && !Cast<AAedirCreature>(Hit.GetActor()) && !Cast<AAedirItemActor>(Hit.GetActor());
	if (bGround || (CVarAedirHeldBlockWorld.GetValueOnGameThread() == 0 && !Cast<AAedirCreature>(Hit.GetActor()) && !Cast<AAedirItemActor>(Hit.GetActor())))
	{
		// Not held by it, the blade is still heard knocking on the ground, a stone or a wall.
		if (DeltaTime > KINDA_SMALL_NUMBER)
		{
			KnockOnWorld(Item, Hit, static_cast<float>(((Arm.HandWorld + Arm.WeaponDir * Length) - (PrevHand + PrevDir * Length)).Size() / DeltaTime));
		}
		return;
	}

	// Steel on steel: the other weapon is knocked aside by what this one carried into it, as the two arms stand behind them.
	if (DeltaTime > KINDA_SMALL_NUMBER)
	{
		AAedirCreature* Holder = Cast<AAedirCreature>(Hit.GetActor());
		if (!Holder && Hit.GetActor())
		{
			Holder = Cast<AAedirCreature>(Hit.GetActor()->GetAttachParentActor());
		}
		UAedirCombatComponent* OtherCombat = Holder && Holder != Creature ? Holder->Combat.Get() : nullptr;
		const EAedirHand OtherHand = OtherCombat && OtherCombat->GetHeldItem(EAedirHand::Left) == Hit.GetActor() ? EAedirHand::Left : EAedirHand::Right;
		const AAedirItemActor* OtherItem = OtherCombat ? OtherCombat->GetHeldItem(OtherHand) : nullptr;
		const bool bOnWeapon = OtherItem && Hit.GetActor() == OtherItem;
		if (bOnWeapon)
		{
			const FVector TipMotion = ((Arm.HandWorld + Arm.WeaponDir * Length) - (PrevHand + PrevDir * Length)) / DeltaTime;
			// How the two blades meet where they touch: this one's place there moves between its hand's speed and its tip's,
			// the other's with its hand. Into each other they clash; along each other, touching still, they scrape.
			// Where they meet is where the two blades as they are now come nearest each other (GetBladesMeetPoint).
			const float TheirLength = FMath::Max(OtherItem->GetWeaponLength() * static_cast<float>(Holder->GetActorScale3D().X), 1.f);
			float Gap = 0.f;
			const FVector Met = GetBladesMeetPoint(Item, Arm.HandWorld, Arm.WeaponDir, Length, OtherItem, TheirLength, Hit.ImpactPoint, Gap);
			const FVector MyGrip = Arm.HandWorld;
			const FVector TheirGrip = OtherItem->GetGripWorld();
			const float MyAlong = FMath::Clamp(static_cast<float>(FVector::Dist(Met, MyGrip)) / FMath::Max(Length, 1.f), 0.f, 1.f);
			const FVector MyAt = FMath::Lerp(Arm.HandVelocity, TipMotion, MyAlong);
			const FVector Relative = MyAt - OtherCombat->GetHandVelocity(OtherHand);
			const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
			const float Into = FMath::Max(-static_cast<float>(FVector::DotProduct(Relative, Normal)), 0.f);
			const float TheirAlong = FMath::Clamp(static_cast<float>(FVector::Dist(Met, TheirGrip)) / TheirLength, 0.f, 1.f);
			if (!HearBladesMeet(Hand, Item, OtherItem, Holder, Met, Normal, Relative, MyAlong, TheirAlong, FMath::Max(static_cast<float>(TipMotion.Size()), Into)))
			{
				const float MyMass = Item->Weight + ForearmMass;
				const float TheirMass = OtherItem->Weight + ForearmMass;
				OtherCombat->ReceiveClash(OtherHand, TipMotion.GetClampedToMaxSize(AedirClashMaxSpeed) * (MyMass / (MyMass + TheirMass)));
				// Struck, this blade too springs a little back off the other, the way it came from.
				Rebound(Hand, Arm, Normal, Into, Length);
			}
			UE_CLOG(TipMotion.Size() > AedirClashLogSpeed, LogAedir, Log, TEXT("[Clash] %s's %s met %s's %s at %.0f cm/s"), *Creature->GetName(), *Item->GetName(), *Holder->GetName(), *OtherItem->GetName(), TipMotion.Size());
		}
	}

	// Something loose gets pushed along by the blade.
	UPrimitiveComponent* Other = Hit.GetComponent();
	if (Other && Other->IsSimulatingPhysics() && Other->GetMass() <= AedirBladeBlockMassKg)
	{
		if (IsAuthoritative() && DeltaTime > KINDA_SMALL_NUMBER)
		{
			const FVector TipMotion = (Arm.HandWorld + Arm.WeaponDir * Length) - (PrevHand + PrevDir * Length);
			Other->AddImpulseAtLocation((TipMotion / DeltaTime).GetClampedToMaxSize(AedirBladePushMaxSpeed) * (Other->GetMass() * AedirBladePushShare), Hit.ImpactPoint);
		}
		return;
	}

	// Steel or wood knocking on the world: a wall, a tree, the ground, a table. The blade springs a little back off it.
	if (DeltaTime > KINDA_SMALL_NUMBER && !Cast<AAedirCreature>(Hit.GetActor()) && !Cast<AAedirItemActor>(Hit.GetActor()))
	{
		const FVector TipMotion = ((Arm.HandWorld + Arm.WeaponDir * Length) - (PrevHand + PrevDir * Length)) / DeltaTime;
		KnockOnWorld(Item, Hit, static_cast<float>(TipMotion.Size()));
		Rebound(Hand, Arm, Hit.ImpactNormal.GetSafeNormal(), FMath::Max(-static_cast<float>(FVector::DotProduct(TipMotion, Hit.ImpactNormal.GetSafeNormal())), 0.f), Length);
	}

	// The body walked the blade into it: the hand gives way along the blade and the elbow bends.
	FHitResult PrevHit;
	if (SweepHeldBlade(Item, PrevHand, PrevDir, Length, PrevHit))
	{
		const float Over = Length - AedirBladeGuardCm - Hit.Distance;
		Arm.HandWorld -= Arm.WeaponDir * FMath::Min(Over, AedirBladeMaxPullBackCm);
		Arm.HandVelocity = FVector::ZeroVector;
		Arm.WeaponDirSpeed = FVector::ZeroVector;
		return;
	}

	// Caught fast, one's own swing stings: the blade springs back off what stopped it and shakes the arm. The hand stays
	// closed on it, for it is the arm's own going that was stopped.
	const float CaughtSpeed = static_cast<float>((Arm.HandVelocity + (Arm.WeaponDir - PrevDir) * (Length / FMath::Max(DeltaTime, KINDA_SMALL_NUMBER))).Size());
	const float Strength = Creature->Stats ? Creature->Stats->Strength : AedirDefaultStat;
	const float WrenchSpeed = (AedirWrenchSpeedBase + Strength * AedirWrenchSpeedPerStrength) * (IsGripHeld() ? AedirWrenchTwoHandShare : 1.f);
	if (CaughtSpeed > WrenchSpeed)
	{
		UE_LOG(LogAedir, Log, TEXT("%s's %s is stopped at %.0f cm/s: it springs back and shakes the arm"), *Creature->GetName(), *Item->GetName(), CaughtSpeed);
		if (UAedirFistArms* Stung = Creature->FindComponentByClass<UAedirFistArms>())
		{
			Stung->ResistBlade(Hand, -Stung->BladeReboundShare, 0.f, ComputeImpactEnergy(Item->Weight + ForearmMass, CaughtSpeed), Hit.ImpactNormal);
		}
	}

	// The swing stops at the last pose that was still clear.
	float Clear = 0.f;
	float Step = 0.5f;
	for (int32 Index = 0; Index < AedirBladeBackOffSteps; ++Index, Step *= 0.5f)
	{
		const float Try = Clear + Step;
		FHitResult TryHit;
		if (!SweepHeldBlade(Item, FMath::Lerp(PrevHand, Arm.HandWorld, Try), FMath::Lerp(PrevDir, Arm.WeaponDir, Try).GetSafeNormal(), Length, TryHit))
		{
			Clear = Try;
		}
	}
	Arm.HandWorld = FMath::Lerp(PrevHand, Arm.HandWorld, Clear);
	Arm.WeaponDir = FMath::Lerp(PrevDir, Arm.WeaponDir, Clear).GetSafeNormal();
	Arm.HandVelocity = FVector::ZeroVector;
	Arm.WeaponDirSpeed = FVector::ZeroVector;
}

bool UAedirCombatComponent::HasHeldTouchedWithin(EAedirHand Hand, double Seconds) const
{
	const UWorld* World = GetWorld();
	const AAedirItemActor* Item = GetHeldItem(Hand);
	if (!World || !Item)
	{
		return false;
	}
	const double Now = World->GetTimeSeconds();
	const int32 Index = Hand == EAedirHand::Left ? 0 : 1;
	// The second hand on the same weapon reads it where the first one keeps it.
	const FAedirBladeSeen& Seen = BladeSeen[Index].Item.Get() == Item ? BladeSeen[Index] : BladeSeen[1 - Index];
	return (Seen.Item.Get() == Item && Now - Seen.WorldTouchTime < Seconds) || Now - LastBladeTouchTime < Seconds;
}

FVector UAedirCombatComponent::GetHeldPointVelocity(const AAedirItemActor* Item, const FVector& Point) const
{
	// How fast a place on a held weapon moves now: between its grip's speed and its tip's, by how far out along it it lies.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		if (BladeSeen[Index].Item.Get() == Item && Item)
		{
			const FAedirBladeSeen& Seen = BladeSeen[Index];
			const float Along = FMath::Clamp(static_cast<float>(FVector::DotProduct(Point - Seen.Grip, (Seen.Tip - Seen.Grip).GetSafeNormal())) / FMath::Max(static_cast<float>(FVector::Dist(Seen.Grip, Seen.Tip)), 1.f), 0.f, 1.f);
			return FMath::Lerp(Seen.GripVelocity, Seen.TipVelocity, Along);
		}
	}
	return FVector::ZeroVector;
}

FVector UAedirCombatComponent::GetBladesMeetPoint(const AAedirItemActor* Item, const FVector& MyGrip, const FVector& MyWay, float Length, const AAedirItemActor* OtherItem, float OtherLength, const FVector& Touch, float& OutGap) const
{
	// Where two blades meet is where they, as they are now, come nearest each other: halfway between the nearest places on
	// the two, from the grip to the point. A swept touch lies on the sweep's own shape: started inside the other, at the
	// sweep's start by the guard, tens of cm back from the other's steel. This blade lies where it was swept, from its
	// grip along its way.
	const FVector TheirGrip = OtherItem->GetGripWorld();
	const FVector TheirWay = OtherItem->GetActorForwardVector();
	FVector OnMine;
	FVector OnTheirs;
	FMath::SegmentDistToSegmentSafe(MyGrip, MyGrip + MyWay * Length, TheirGrip, TheirGrip + TheirWay * OtherLength, OnMine, OnTheirs);
	FVector Met = (OnMine + OnTheirs) * 0.5f;
	// The blades are as wide and as thick as they are: from the nearest places on their lines, the nearest place on each
	// one's flat towards the other, and halfway between them.
	// This blade turned as it was swept: its flat's ways go with it.
	const FQuat MyTurn = FQuat::FindBetweenNormals(Item->GetActorForwardVector(), MyWay.GetSafeNormal());
	const auto OntoBlade = [&MyTurn, Item](const AAedirItemActor* Blade, const FVector& OnLine, const FVector& Toward)
	{
		const FVector Half = Blade->BodyScale * 50.0;
		const FVector Wide = Blade == Item ? MyTurn.RotateVector(Blade->GetActorRightVector()) : Blade->GetActorRightVector();
		const FVector Thick = Blade == Item ? MyTurn.RotateVector(Blade->GetActorUpVector()) : Blade->GetActorUpVector();
		const FVector Off = Toward - OnLine;
		return OnLine + Wide * FMath::Clamp(FVector::DotProduct(Off, Wide), -Half.Y, Half.Y) + Thick * FMath::Clamp(FVector::DotProduct(Off, Thick), -Half.Z, Half.Z);
	};
	const auto OffBlade = [&MyTurn, Item](const AAedirItemActor* Blade, const FVector& OnLine, const FVector& Point)
	{
		const FVector Half = Blade->BodyScale * 50.0;
		const FQuat Turn = Blade == Item ? MyTurn : FQuat::Identity;
		const FVector Off = FVector::VectorPlaneProject(Point - OnLine, Turn.RotateVector(Blade->GetActorForwardVector()));
		const float Wide = FMath::Max(FMath::Abs(static_cast<float>(FVector::DotProduct(Off, Turn.RotateVector(Blade->GetActorRightVector())))) - static_cast<float>(Half.Y), 0.f);
		const float Thick = FMath::Max(FMath::Abs(static_cast<float>(FVector::DotProduct(Off, Turn.RotateVector(Blade->GetActorUpVector())))) - static_cast<float>(Half.Z), 0.f);
		return FMath::Sqrt(Wide * Wide + Thick * Thick);
	};
	const FVector OnMyFlat = OntoBlade(Item, OnMine, OnTheirs);
	const FVector OnTheirFlat = OntoBlade(OtherItem, OnTheirs, OnMine);
	Met = (OnMyFlat + OnTheirFlat) * 0.5f;
	OutGap = static_cast<float>(FVector::Dist(OnMyFlat, OnTheirFlat));
	float OffMine = OffBlade(Item, OnMine, Met);
	float OffTheirs = OffBlade(OtherItem, OnTheirs, Met);
	// The blades' lines well apart, it was not blade on blade but on a guard or a hilt: there the touch itself lies on the
	// steel, if it does lie on both.
	if (OutGap > AedirBladesMeetMostGapCm)
	{
		const UPrimitiveComponent* MyShape = Cast<UPrimitiveComponent>(Item->GetRootComponent());
		const UPrimitiveComponent* TheirShape = Cast<UPrimitiveComponent>(OtherItem->GetRootComponent());
		FVector Nearest;
		const float TouchOffMine = MyShape ? MyShape->GetDistanceToCollision(Touch, Nearest) : -1.f;
		const float TouchOffTheirs = TheirShape ? TheirShape->GetDistanceToCollision(Touch, Nearest) : -1.f;
		// Off both, the touch was on the other's hand or body, not its steel: the blades did not meet (the gap says so).
		Met = Touch;
		OffMine = TouchOffMine;
		OffTheirs = TouchOffTheirs;
		if (TouchOffMine >= 0.f && TouchOffTheirs >= 0.f && TouchOffMine < AedirBladesMeetMostGapCm && TouchOffTheirs < AedirBladesMeetMostGapCm)
		{
			OutGap = TouchOffMine + TouchOffTheirs;
		}
	}
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[ClashPoint] %s's %s on %s's %s: %s %.1f cm along this blade, %.1f along that one, %.2f cm off this one and %.2f off that one, their lines %.1f cm apart (the sweep's touch was %.1f cm from it)"),
		*Creature->GetName(), *Item->GetName(), *GetNameSafe(OtherItem->Holder.Get()), *OtherItem->GetName(), OutGap > AedirBladesMeetMostGapCm ? TEXT("did not meet, nearest") : TEXT("met"),
		FVector::DotProduct(OnMine - MyGrip, MyWay), FVector::DotProduct(OnTheirs - TheirGrip, TheirWay), OffMine, OffTheirs, FVector::Dist(OnMine, OnTheirs), FVector::Dist(Met, Touch));
	return Met;
}

void UAedirCombatComponent::UpdateBladeContacts(float DeltaTime)
{
	// Every weapon held is solid to every other one and is heard on the world, wherever and however the hand holds it: its
	// blade is swept each frame where it really is, from the grip to the point, against the other held weapons and the world.
	UWorld* World = GetWorld();
	if (!World || !Creature || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		AAedirItemActor* Item = GetHeldItem(Hand);
		FAedirBladeSeen& Seen = BladeSeen[Index];
		// The second hand on the same weapon sees it already.
		if (!Item || Item->ItemClass != EAedirItemClass::Weapon || (Index == 1 && GetHeldItem(EAedirHand::Left) == Item))
		{
			Seen = FAedirBladeSeen();
			continue;
		}
		// Solid in the hand: part of the hand's body, or another's blade would go through it.
		Item->KeepWeldedToHand();
		const float Length = Item->GetWeaponLength() * static_cast<float>(Creature->GetActorScale3D().X);
		const FVector Grip = Item->GetGripWorld();
		const FVector Tip = Grip + Item->GetActorForwardVector() * Length;
		if (Seen.Item.Get() != Item)
		{
			Seen.Item = Item;
			Seen.Grip = Grip;
			Seen.Tip = Tip;
			Seen.GripVelocity = FVector::ZeroVector;
			Seen.TipVelocity = FVector::ZeroVector;
			continue;
		}
		Seen.CameGripVelocity = Seen.GripVelocity;
		Seen.CameTipVelocity = Seen.TipVelocity;
		Seen.GripVelocity = (Grip - Seen.Grip) / DeltaTime;
		Seen.TipVelocity = (Tip - Seen.Tip) / DeltaTime;
		Seen.Grip = Grip;
		Seen.Tip = Tip;
		WatchBladeThrough(Seen, Item, Grip, Tip, DeltaTime);

		FCollisionObjectQueryParams Objects;
		Objects.AddObjectTypesToQuery(AAedirItemActor::HeldWeaponChannel);
		Objects.AddObjectTypesToQuery(ECC_WorldStatic);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirBladeContacts), false);
		Params.AddIgnoredActor(Creature);
		Params.AddIgnoredActor(Item);
		TArray<AActor*> Carried;
		Creature->GetAttachedActors(Carried);
		Params.AddIgnoredActors(Carried);
		TArray<FHitResult> Hits;
		World->SweepMultiByObjectType(Hits, Grip + Item->GetActorForwardVector() * AedirBladeGuardCm, Tip, FQuat::Identity, Objects, FCollisionShape::MakeSphere(AedirBladeRadiusCm), Params);
		for (const FHitResult& Hit : Hits)
		{
			AActor* Thing = Hit.GetActor();
			const FVector Point = Hit.bStartPenetrating || Hit.ImpactPoint.IsZero() ? FVector(Hit.Location) : FVector(Hit.ImpactPoint);
			const FVector Mine = GetHeldPointVelocity(Item, Point);
			// Another's weapon: in a hand of its own, or made part of that hand's body.
			const AAedirItemActor* OtherItem = Cast<AAedirItemActor>(Thing);
			AAedirCreature* OtherHolder = OtherItem ? OtherItem->Holder.Get() : Cast<AAedirCreature>(Thing);
			if (!OtherItem && OtherHolder && OtherHolder->Interaction)
			{
				const AAedirItemActor* Left = OtherHolder->Interaction->GetHeldItem(EAedirHand::Left);
				const AAedirItemActor* Right = OtherHolder->Interaction->GetHeldItem(EAedirHand::Right);
				OtherItem = !Left ? Right : !Right ? Left : (FVector::DistSquared(Left->GetGripWorld(), Point) < FVector::DistSquared(Right->GetGripWorld(), Point) ? Left : Right);
			}
			if (OtherItem && OtherHolder && OtherHolder != Creature && OtherItem->IsHeld())
			{
				const FVector Theirs = OtherHolder->Combat ? OtherHolder->Combat->GetHeldPointVelocity(OtherItem, Point) : FVector::ZeroVector;
				const FVector Relative = Mine - Theirs;
				// Two blades crossing meet across both of them: the way one comes into the other is square to the two, not
				// whatever way the swept sphere touched it. Lying along each other, the touch itself says.
				const FVector Across = FVector::CrossProduct(Item->GetActorForwardVector(), OtherItem->GetActorForwardVector());
				FVector Normal = Hit.ImpactNormal.IsNearlyZero() ? (Mine - Theirs).GetSafeNormal() * -1.f : FVector(Hit.ImpactNormal);
				if (Across.Size() > AedirBladeCrossLeastSine)
				{
					Normal = Across.GetSafeNormal() * (FVector::DotProduct(Across, Relative) > 0.0 ? -1.f : 1.f);
				}
				const float TheirLength = FMath::Max(OtherItem->GetWeaponLength() * static_cast<float>(OtherHolder->GetActorScale3D().X), 1.f);
				float Gap = 0.f;
				const FVector Met = GetBladesMeetPoint(Item, Grip, Item->GetActorForwardVector(), Length, OtherItem, TheirLength, Point, Gap);
				// The sweep touched the other's body or hand, the blade itself well away: the blades did not meet.
				if (Gap > AedirBladesMeetMostGapCm)
				{
					continue;
				}
				const float MyAlong = FMath::Clamp(static_cast<float>(FVector::Dist(Met, Grip)) / FMath::Max(Length, 1.f), 0.f, 1.f);
				const float TheirAlong = FMath::Clamp(static_cast<float>(FVector::Dist(Met, OtherItem->GetGripWorld())) / TheirLength, 0.f, 1.f);
				HearBladesMeet(Hand, Item, OtherItem, OtherHolder, Met, Normal, Relative, MyAlong, TheirAlong, static_cast<float>(Relative.Size()));
				break;
			}
			// The world, or a thing lying loose in it: heard as it is first struck, by how fast the blade came across into
			// it there. The blade is swept along itself, so the touch's own normal mostly lies along the blade and says
			// nothing of how it came in.
			if (!OtherHolder && Thing && (!OtherItem || !OtherItem->GetAttachParentActor()))
			{
				const double Now = World->GetTimeSeconds();
				const bool bNewTouch = Seen.WorldThing.Get() != Thing || Now - Seen.WorldTouchTime > AedirWorldTouchGapSeconds;
				Seen.WorldThing = Thing;
				Seen.WorldTouchTime = Now;
				// Stopped on it already this frame by the physics, the blade struck it as fast as it came the frame before.
				const float Along = FMath::Clamp(static_cast<float>(FVector::Dist(Point, Grip)) / FMath::Max(Length, 1.f), 0.f, 1.f);
				const FVector Came = FMath::Lerp(Seen.CameGripVelocity, Seen.CameTipVelocity, Along);
				const float Across = static_cast<float>(FMath::Max(FVector::VectorPlaneProject(Mine, Item->GetActorForwardVector()).Size(), FVector::VectorPlaneProject(Came, Item->GetActorForwardVector()).Size()));
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() > 1, LogAedir, Log, TEXT("[Knock] %s's %s touches %s at %.0f cm/s across%s"), *Creature->GetName(), *Item->GetName(), *Thing->GetName(), Across, bNewTouch ? TEXT(", newly") : TEXT(""));
				if (bNewTouch)
				{
					KnockOnWorld(Item, Hit, Across);
				}
				break;
			}
		}
	}
}

void UAedirCombatComponent::WatchBladeThrough(FAedirBladeSeen& Seen, const AAedirItemActor* Item, const FVector& Grip, const FVector& Tip, float DeltaTime)
{
	// The nearest blade held by another close by, crossing this one: which side of it this one is on, square to both.
	const FVector Mine = (Tip - Grip).GetSafeNormal();
	const AAedirItemActor* Nearest = nullptr;
	float NearestSide = 0.f;
	FVector NearestAcross = FVector::ZeroVector;
	FVector NearestOnMine = FVector::ZeroVector;
	FVector NearestOnTheirs = FVector::ZeroVector;
	float NearestCm = AedirBladeWatchCm;
	for (AAedirCreature* Other : UAedirBodyList::Of(GetWorld()))
	{
		if (Other == Creature || !Other->Interaction || FVector::DistSquared(Other->GetActorLocation(), Creature->GetActorLocation()) > FMath::Square(AedirBladeWatchReachCm))
		{
			continue;
		}
		for (const EAedirHand OtherHand : { EAedirHand::Left, EAedirHand::Right })
		{
			const AAedirItemActor* OtherItem = Other->Interaction->GetHeldItem(OtherHand);
			if (!OtherItem || OtherItem->ItemClass != EAedirItemClass::Weapon)
			{
				continue;
			}
			const FVector OtherGrip = OtherItem->GetGripWorld();
			const FVector OtherTip = OtherGrip + OtherItem->GetActorForwardVector() * (OtherItem->GetWeaponLength() * static_cast<float>(Other->GetActorScale3D().X));
			const FVector Across = FVector::CrossProduct(Mine, (OtherTip - OtherGrip).GetSafeNormal());
			if (Across.Size() < AedirBladeCrossLeastSine)
			{
				continue;
			}
			FVector OnMine, OnTheirs;
			FMath::SegmentDistToSegmentSafe(Grip, Tip, OtherGrip, OtherTip, OnMine, OnTheirs);
			// Only where both blades go on past the place they are nearest: round a point, a blade only goes by.
			// The hilts are not steel the other meets: only blade on blade, past the guard on both.
			const bool bInside = FVector::Dist(OnMine, Grip) > AedirBladeGuardCm && FVector::Dist(OnMine, Tip) > 1.f && FVector::Dist(OnTheirs, OtherGrip) > AedirBladeGuardCm && FVector::Dist(OnTheirs, OtherTip) > 1.f;
			const float Cm = static_cast<float>(FVector::Dist(OnMine, OnTheirs));
			if (bInside && Cm < NearestCm)
			{
				NearestCm = Cm;
				Nearest = OtherItem;
				NearestAcross = Across.GetSafeNormal();
				// Measured along the way kept from last frame: the cross of the two lines turns over when one blade swings past
				// lying along the other, and a side taken along it would turn over with it though neither went through.
				if (Seen.Watched.Get() == OtherItem && FVector::DotProduct(NearestAcross, Seen.WatchedAcross) < 0.f)
				{
					NearestAcross = -NearestAcross;
				}
				NearestSide = static_cast<float>(FVector::DotProduct(OnTheirs - OnMine, NearestAcross));
				NearestOnMine = OnMine;
				NearestOnTheirs = OnTheirs;
			}
		}
	}
	// Closing on it fast enough to pass it in the next step: stopped on it first.
	if (Nearest && CVarAedirBladeMeetAhead.GetValueOnGameThread() != 0 && (Seen.Watched.Get() != Nearest || NearestSide * Seen.WatchedSide >= 0.f))
	{
		MeetBladeAhead(Item, Nearest, NearestOnMine, NearestOnTheirs, NearestAcross * (NearestSide >= 0.f ? 1.f : -1.f), DeltaTime);
	}
	// Through it only from clear of it on one side to clear of it on the other: two blades resting flat on each other sit
	// about a thickness apart and their lines wander across each other by less than that.
	if (Nearest && Seen.Watched.Get() == Nearest && NearestSide * Seen.WatchedSide < 0.f && FMath::Abs(NearestSide) > AedirBladeThroughLeastCm && FMath::Abs(Seen.WatchedSide) > AedirBladeThroughLeastCm)
	{
		++BladesThroughCount;
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[BladeThrough] %s's %s went through %s (%.1f cm one side, %.1f the other) %.0f cm out along it, %.0f along the other; %d so far; welded %d/%d, solid %d/%d"), *Creature->GetName(), *Item->GetName(), *Nearest->GetName(), Seen.WatchedSide, NearestSide, FVector::Dist(NearestOnMine, Grip), FVector::Dist(NearestOnTheirs, Nearest->GetGripWorld()), BladesThroughCount,
			Item->Mesh && Item->Mesh->IsWelded() ? 1 : 0, Nearest->Mesh && Nearest->Mesh->IsWelded() ? 1 : 0, Item->Mesh ? static_cast<int32>(Item->Mesh->GetCollisionEnabled()) : -1, Nearest->Mesh ? static_cast<int32>(Nearest->Mesh->GetCollisionEnabled()) : -1);
	}
	Seen.Watched = Nearest;
	Seen.WatchedSide = NearestSide;
	Seen.WatchedAcross = NearestAcross;
}

namespace
{
	// How hard a body is to move at a place along a way: one over its mass there, from its whole mass and from how its turning
	// about its middle carries that place along.
	float AedirInverseMassAt(const FBodyInstance* Body, const FVector& Point, const FVector& Way)
	{
		if (!Body || !Body->IsInstanceSimulatingPhysics())
		{
			return 0.f;
		}
		const float Mass = FMath::Max(Body->GetBodyMass(), 0.01f);
		const FTransform MassFrame = Body->GetMassSpaceToWorldSpace();
		const FVector Inertia = Body->GetBodyInertiaTensor();
		const FVector Arm = FVector::CrossProduct(Point - MassFrame.GetLocation(), Way);
		const FVector Local = MassFrame.InverseTransformVectorNoScale(Arm);
		const double Turning = FMath::Square(Local.X) / FMath::Max(Inertia.X, 0.01) + FMath::Square(Local.Y) / FMath::Max(Inertia.Y, 0.01) + FMath::Square(Local.Z) / FMath::Max(Inertia.Z, 0.01);
		return 1.f / Mass + static_cast<float>(Turning);
	}

	// The body a held weapon moves with: the hand it is made part of, or its own.
	FBodyInstance* AedirHeldBody(const AAedirItemActor* Item)
	{
		UPrimitiveComponent* Root = Item ? Cast<UPrimitiveComponent>(Item->GetRootComponent()) : nullptr;
		return Root ? Root->GetBodyInstance(NAME_None, true) : nullptr;
	}
}

bool UAedirCombatComponent::MeetBladeAhead(const AAedirItemActor* Item, const AAedirItemActor* Other, const FVector& OnMine, const FVector& OnTheirs, const FVector& Across, float DeltaTime)
{
	const AAedirCreature* OtherHolder = Other ? Other->Holder.Get() : nullptr;
	// Each pair is pushed apart once: by the one of the two holders that comes first.
	if (!Item || !OtherHolder || OtherHolder == Creature || (OtherHolder->Combat && OtherHolder->GetUniqueID() < Creature->GetUniqueID()) || DeltaTime <= 0.f)
	{
		return false;
	}
	FBodyInstance* Mine = AedirHeldBody(Item);
	FBodyInstance* Theirs = AedirHeldBody(Other);
	if (!Mine || !Theirs || Mine == Theirs)
	{
		return false;
	}
	// Closing along the way from this blade to the other, at the places they are nearest.
	const float Closing = static_cast<float>(FVector::DotProduct(Mine->GetUnrealWorldVelocityAtPoint(OnMine) - Theirs->GetUnrealWorldVelocityAtPoint(OnTheirs), Across));
	// How far the two lines can come before the steel of the two meets: half of each blade's breadth across the way between
	// them, flat on (its thickness) or edge on (its width), as each lies turned.
	const auto HalfAcross = [&Across](const AAedirItemActor* Blade)
	{
		const FVector Half = Blade->BodyScale * 50.0;
		return static_cast<float>(FMath::Abs(FVector::DotProduct(Across, Blade->GetActorRightVector())) * Half.Y + FMath::Abs(FVector::DotProduct(Across, Blade->GetActorUpVector())) * Half.Z);
	};
	const float Gap = static_cast<float>(FVector::DotProduct(OnTheirs - OnMine, Across)) - FMath::Max(HalfAcross(Item) + HalfAcross(Other), BladeMeetThicknessCm);
	// How much stronger this side's arm is than the other's (-1..1), each as hard as it can turn its blade.
	const auto PressOf = [this](const AAedirItemActor* Blade)
	{
		const AAedirCreature* Holder = Blade ? Blade->Holder.Get() : nullptr;
		const UAedirFistArms* Fists = Holder ? Holder->FindComponentByClass<UAedirFistArms>() : nullptr;
		const float Press = Fists ? FMath::Max(Fists->GetBladePress(EAedirHand::Left), Fists->GetBladePress(EAedirHand::Right)) : 0.f;
		return Press > 0.f ? Press : BladeBindDefaultPressNm;
	};
	const float MyPress = PressOf(Item);
	const float TheirPress = PressOf(Other);
	const float Stronger = MyPress + TheirPress > KINDA_SMALL_NUMBER ? (MyPress - TheirPress) / (MyPress + TheirPress) : 0.f;
	FBodyInstance* Weaker = Stronger >= 0.f ? Theirs : Mine;
	const FVector WeakerAt = Stronger >= 0.f ? OnTheirs : OnMine;
	const FVector AwayFromStronger = Stronger >= 0.f ? Across : -Across;
	// Resting on each other, the stronger arm presses the weaker blade aside.
	if (Gap <= 0.f && Closing <= 0.f && !FMath::IsNearlyZero(Stronger))
	{
		const float WeakerInverse = AedirInverseMassAt(Weaker, WeakerAt, AwayFromStronger);
		if (WeakerInverse > 0.f)
		{
			Weaker->AddImpulseAtPosition(AwayFromStronger * (FMath::Abs(Stronger) * BladeBindPressCmPerSec2 * DeltaTime / WeakerInverse), WeakerAt);
		}
		return false;
	}
	if (Closing <= 0.f || Gap > Closing * DeltaTime * BladeMeetAheadSteps)
	{
		return false;
	}
	// Only as much is taken as would carry it past touching in the next step; already touching, it springs back a little.
	const float Kept = Gap > 0.f ? Gap / (DeltaTime * BladeMeetAheadSteps) : -BladeMeetRestitution * Closing;
	const float Both = AedirInverseMassAt(Mine, OnMine, Across) + AedirInverseMassAt(Theirs, OnTheirs, Across);
	if (Both <= 0.f || Closing <= Kept)
	{
		return false;
	}
	const FVector Push = Across * ((Closing - Kept) / Both);
	Mine->AddImpulseAtPosition(-Push, OnMine);
	Theirs->AddImpulseAtPosition(Push, OnTheirs);
	// The stronger arm drives on: the weaker blade is knocked aside by that much more.
	if (!FMath::IsNearlyZero(Stronger) && BladeBindStrengthShare > 0.f)
	{
		Weaker->AddImpulseAtPosition(AwayFromStronger * (static_cast<float>(Push.Size()) * BladeBindStrengthShare * FMath::Abs(Stronger)), WeakerAt);
	}
	++BladesMetAheadCount;
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[BladeAhead] %s's %s closing on %s at %.0f cm/s, %.2f cm apart: held to %.0f cm/s by %.0f kg cm/s; %d so far"),
		*Creature->GetName(), *Item->GetName(), *Other->GetName(), Closing, Gap, Kept, Push.Size(), BladesMetAheadCount);
	return true;
}

bool UAedirCombatComponent::HearBladesMeet(EAedirHand Hand, const AAedirItemActor* Item, const AAedirItemActor* OtherItem, const AActor* Holder, const FVector& Point, const FVector& Normal, const FVector& Relative, float MyAlong, float TheirAlong, float ClashSpeed)
{
	// Two blades meeting: into each other they clash, heard by how hard, a little lower the nearer their middles they met,
	// with sparks off steel struck hard; still touching and sliding along each other, they scrape. True for a scrape.
	if (!Item || !OtherItem || !GetWorld())
	{
		return false;
	}
	const FVector Way = Normal.GetSafeNormal();
	const float Into = FMath::Max(-static_cast<float>(FVector::DotProduct(Relative, Way)), 0.f);
	const float Sliding = static_cast<float>(FVector::VectorPlaneProject(Relative, Way).Size());
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bStillTouching = LastBladeTouch.Get() == OtherItem && Now - LastBladeTouchTime < AedirScrapeTouchSeconds;
	const float SinceTouch = static_cast<float>(Now - LastBladeTouchTime);
	UAedirFistArms* BladeArms = CVarAedirBladeStopsBlade.GetValueOnGameThread() != 0 ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr;
	// Still on the other blade, the arms pressing on along it lose their going to it: it holds the blade back.
	if (BladeArms && bStillTouching)
	{
		BladeArms->ResistBlade(Hand, FMath::Exp(-FMath::Max(SinceTouch, 0.f) / FMath::Max(BladeBindSlowSeconds, 0.01f)), 0.f, 0.f, Way);
		BladeArms->HoldBladeOn(Hand, BladeBindHoldSeconds);
	}
	// Struck into it, the swing stops there and springs back off it: it does not go on through or past it.
	else if (BladeArms && Into > BladeOnBladeStopIntoSpeed)
	{
		BladeArms->ResistBlade(Hand, -BladeOnBladeBounce, BladeOnBladeHoldSeconds, ComputeImpactEnergy(Item->Weight + ForearmMass, Into), Way);
		BladeArms->HoldBladeOn(Hand, BladeBindHoldSeconds);
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Clash] %s's %s is stopped by %s's %s at %.0f cm/s into it and springs back"), *Creature->GetName(), *Item->GetName(), *GetNameSafe(Holder), *OtherItem->GetName(), Into);
	}
	ScrapeSlidCm = bStillTouching && Sliding > AedirScrapeLeastSpeed ? ScrapeSlidCm + Sliding * static_cast<float>(Now - LastBladeTouchTime) : 0.f;
	LastBladeTouch = OtherItem;
	LastBladeTouchTime = Now;
	const bool bScrape = bStillTouching && Into < AedirScrapeMostIntoSpeed && Sliding > AedirScrapeLeastSpeed;
	const bool bWood = CombatIsWooden(Item) || CombatIsWooden(OtherItem);
	if (bScrape)
	{
		// Steel drawn along steel: heard at its sliding speed, a take every so often while it goes on.
		if (!bWood && ScrapeSlidCm > AedirScrapeLeastSlideCm && Now - LastScrapeSoundTime > AedirScrapeSoundEverySeconds)
		{
			LastScrapeSoundTime = Now;
			ScrapeSlidCm = 0.f;
			const float SlideShare = FMath::Clamp(FMath::GetRangePct(AedirScrapeLeastSpeed, AedirScrapeFullSpeed, Sliding), 0.f, 1.f);
			UAedirSfxSubsystem::Play(this, EAedirSfx::MetalScrape, Point, FMath::Lerp(0.4f, 1.f, SlideShare), FMath::Lerp(0.1f, 0.6f, SlideShare));
			UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Clash] %s's %s scrapes along %s's %s at %.0f cm/s (%.0f into it)"), *Creature->GetName(), *Item->GetName(), *GetNameSafe(Holder), *OtherItem->GetName(), Sliding, Into);
		}
		return true;
	}
	// Struck into the other, the swing's force goes into it, not into whoever is behind it.
	if (!bStillTouching && Into > StrokeBladeMeetSpeed)
	{
		SpendStroke(Hand, Holder, NAME_None, TEXT("weapon"));
	}
	// How hard they met is how fast they came into each other, not how fast they slid on: a touch is heard as a touch.
	if (!bStillTouching && Into > AedirClashLeastIntoSpeed && Now - LastClashSoundTime > 0.12)
	{
		LastClashSoundTime = Now;
		const float Pitch = FMath::Lerp(AedirClashBasePitch, 1.f, (MyAlong + TheirAlong) * 0.5f);
		const float Hard = FMath::Clamp(FMath::GetRangePct(AedirClashLeastIntoSpeed, AedirSfxHitFullSpeed, Into), 0.f, 1.f);
		UAedirSfxSubsystem::Play(this, bWood ? EAedirSfx::WoodHit : EAedirSfx::Clash, Point, FMath::Lerp(0.12f, 1.f, Hard), -1.f, bWood ? 1.f : Pitch);
		WatchClashFromBeside(Item, OtherItem, Point);
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Clash] %s's %s strikes %s's %s at %.0f cm/s, %.0f%% and %.0f%% along them, pitch %.2f"), *Creature->GetName(), *Item->GetName(), *GetNameSafe(Holder), *OtherItem->GetName(), ClashSpeed, MyAlong * 100.f, TheirAlong * 100.f, Pitch);
	}
	// Only steel struck hard into steel throws sparks.
	if (!bWood && !bStillTouching && Into > AedirSparkFromSpeed && Now - LastSparkTime > 0.1)
	{
		LastSparkTime = Now;
		AAedirSparkFlash::Spawn(GetWorld(), Point, Way, FMath::GetRangePct(AedirSparkFromSpeed, AedirSparkFullSpeed, Into));
		UAedirStrikeMarks::BladesMeet(Item, OtherItem, Point, Way, ComputeImpactEnergy(Item->Weight + ForearmMass, Into));
	}
	// Struck into the other, the hand is thrown back off it the way it came by as much as it came in faster than a touch,
	// and comes on again: the blade stops on the other instead of going through it. A touch only stops it there.
	if (!bStillTouching && Into > AedirClashKnockFromSpeed && Now - LastClashKnockTime > AedirClashKnockEverySeconds)
	{
		if (UAedirFistArms* Fists = Creature->FindComponentByClass<UAedirFistArms>())
		{
			LastClashKnockTime = Now;
			Fists->KnockBack(Hand, Way * FMath::Min((Into - AedirClashKnockFromSpeed) * AedirClashKnockCmPerSpeed, AedirClashKnockMaxCm));
		}
	}
	return false;
}

void UAedirCombatComponent::WatchClashFromBeside(const AAedirItemActor* Item, const AAedirItemActor* OtherItem, const FVector& Point) const
{
	// aedir.ClashCam: for watching blades meet, the first time two strike each other after it is set a camera is put this
	// far from the place, square to both blades and a little above, and the view is taken there; set to 0 it is let go.
	static bool bPlaced = false;
	const float Away = CVarAedirClashCam.GetValueOnGameThread();
	APlayerController* Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (Away <= 0.f || !Controller)
	{
		bPlaced = false;
		return;
	}
	if (bPlaced)
	{
		return;
	}
	bPlaced = true;
	FVector Square = FVector::CrossProduct(Item->GetActorForwardVector(), OtherItem->GetActorForwardVector()).GetSafeNormal();
	if (Square.IsNearlyZero())
	{
		Square = Item->GetFlatNormalWorld();
	}
	// From the side the player is on, so the player's blade is in front.
	if (const APawn* Pawn = Controller->GetPawn(); Pawn && FVector::DotProduct(Square, Pawn->GetActorLocation() - Point) < 0.f)
	{
		Square = -Square;
	}
	const FVector From = Point + (Square + FVector(0.f, 0.f, 0.25f)).GetSafeNormal() * Away;
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), From, (Point - From).Rotation(), Parameters))
	{
		Controller->SetViewTarget(Camera);
		const float Slow = CVarAedirClashCamSlow.GetValueOnGameThread();
		if (Slow > 0.f)
		{
			// Slowed near to a stop, a picture now as the camera takes its place, two more a little apart in the game's slowed
			// time, then time goes on.
			UWorld* World = GetWorld();
			UGameplayStatics::SetGlobalTimeDilation(World, Slow);
			static int32 Shot = 0;
			const auto Picture = []()
			{
				FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("ClashCam_%d.png"), Shot++), false, false);
			};
			Picture();
			for (int32 Later = 1; Later <= 2; ++Later)
			{
				FTimerHandle Timer;
				World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateLambda(Picture), Slow * 0.6f * Later, false);
			}
			FTimerHandle Back;
			TWeakObjectPtr<UWorld> WeakWorld(World);
			World->GetTimerManager().SetTimer(Back, FTimerDelegate::CreateLambda([WeakWorld]()
			{
				if (WeakWorld.IsValid())
				{
					UGameplayStatics::SetGlobalTimeDilation(WeakWorld.Get(), 1.f);
				}
			}), Slow * 2.f, false);
		}
		UE_LOG(LogAedir, Display, TEXT("[Dev] ClashCam: watching blades meet at %s from %.0f cm, %s's %s on %s's %s"), *Point.ToString(), Away, *GetNameSafe(Item->Holder.Get()), *Item->GetName(), *GetNameSafe(OtherItem->Holder.Get()), *OtherItem->GetName());
	}
}

void UAedirCombatComponent::OnHeldPhysicalContact(EAedirHand Hand, const FHitResult& Hit, const AAedirItemActor* OtherItem, const AActor* OtherHolder, const FVector& Relative)
{
	// The physics stopped this hand's weapon against another or against the world: heard and seen as the sweep would have it.
	const AAedirItemActor* Item = GetHeldItem(Hand);
	if (!Item || Item->ItemClass != EAedirItemClass::Weapon)
	{
		return;
	}
	const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
	const float Speed = static_cast<float>(Relative.Size());
	const float MyLength = FMath::Max(Item->GetWeaponLength() * static_cast<float>(Creature->GetActorScale3D().X), 1.f);
	const float MyAlong = FMath::Clamp(static_cast<float>(FVector::Dist(FVector(Hit.ImpactPoint), Item->GetGripWorld())) / MyLength, 0.f, 1.f);
	if (OtherItem)
	{
		const float TheirLength = FMath::Max(OtherItem->GetWeaponLength() * static_cast<float>(OtherHolder ? OtherHolder->GetActorScale3D().X : 1.0), 1.f);
		const float TheirAlong = FMath::Clamp(static_cast<float>(FVector::Dist(FVector(Hit.ImpactPoint), OtherItem->GetGripWorld())) / TheirLength, 0.f, 1.f);
		HearBladesMeet(Hand, Item, OtherItem, OtherHolder, Hit.ImpactPoint, Normal, Relative, MyAlong, TheirAlong, FMath::Max(-static_cast<float>(FVector::DotProduct(Relative, Normal)), 0.f));
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() > 1, LogAedir, Log, TEXT("[Clash] the physics stops %s's %s on %s's %s at %.0f cm/s"), *Creature->GetName(), *Item->GetName(), *GetNameSafe(OtherHolder), *OtherItem->GetName(), Speed);
		return;
	}
	const float KnockSpeed = FMath::Max(-static_cast<float>(FVector::DotProduct(Relative, Normal)), 0.f);
	// The ground or a wall struck takes the swing's force too.
	if (KnockSpeed > StrokeBladeMeetSpeed && !Cast<APawn>(Hit.GetActor()))
	{
		SpendStroke(Hand, Hit.GetActor(), NAME_None, TEXT("world"));
	}
	KnockOnWorld(Item, Hit, KnockSpeed);
}

void UAedirCombatComponent::SpendStroke(EAedirHand Hand, const AActor* On, FName Part, const TCHAR* What)
{
	const int32 Index = HandIndex(Hand);
	const UWorld* World = GetWorld();
	// Only a swing going as fast as a blow has force to spend: a weapon resting on another, or only drifting, is still to
	// swing.
	if (!World)
	{
		return;
	}
	// Met by another weapon, even a blade held still is only knocked about by it: that is no blow of its own either.
	const bool bWeapon = FCString::Strcmp(What, TEXT("weapon")) == 0 || FCString::Strcmp(What, TEXT("clash")) == 0;
	if (!bWeapon && (bStrokeSpent[Index] || StrokeVelocity[Index].Size() < MinImpactSpeed))
	{
		return;
	}
	// Stopped on it already, the weapon shows slow: the way it came is the fastest it went the moment before.
	FVector Came = StrokeVelocity[Index];
	for (const TPair<double, FVector>& Entry : RecentStrikeVelocity[Index])
	{
		const FVector Own = Entry.Value - Creature->GetVelocity();
		Came = Own.SizeSquared() > Came.SizeSquared() ? Own : Came;
	}
	bStrokeSpent[Index] = true;
	bStrokeMetWeapon[Index] = bWeapon;
	bStrokeRested[Index] = false;
	StrokeStillSeconds[Index] = 0.f;
	StrokeAnchor[Index] = StrikePrevTo[Index] - Creature->GetActorLocation();
	StrokeSpentTime[Index] = World->GetTimeSeconds();
	StrokeSpentWay[Index] = (bWeapon ? Came : StrokeVelocity[Index]).Size() < StrokeRestSpeed ? FVector::ZeroVector : (bWeapon ? Came : StrokeVelocity[Index]).GetSafeNormal();
	StrokeSpentOn[Index] = On;
	StrokeSpentPart[Index] = Part;
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Stroke] %s's %s swing spends its force on %s %s (%s) at %.0f cm/s"),
		*Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), *GetNameSafe(On), *Part.ToString(), What, StrokeVelocity[Index].Size());
}

void UAedirCombatComponent::UpdateStroke(EAedirHand Hand, const FVector& TipVelocity)
{
	const int32 Index = HandIndex(Hand);
	StrokeVelocity[Index] = TipVelocity;
	const UWorld* World = GetWorld();
	if (!bStrokeSpent[Index] || !World || World->GetTimeSeconds() - StrokeSpentTime[Index] < StrokeSpentLeastSeconds)
	{
		return;
	}
	const float Speed = static_cast<float>(TipVelocity.Size());
	if (bStrokeMetWeapon[Index])
	{
		const FVector At = StrikePrevTo[Index] - Creature->GetActorLocation();
		const bool bTouching = LastBladeTouch.IsValid() && World->GetTimeSeconds() - LastBladeTouchTime < World->GetDeltaSeconds() * 2.f;
		StrokeStillSeconds[Index] = Speed < StrokeRestSpeed ? StrokeStillSeconds[Index] + World->GetDeltaSeconds() : 0.f;
		if (!bStrokeRested[Index] && StrokeStillSeconds[Index] >= StrokeRestSeconds)
		{
			bStrokeRested[Index] = true;
			StrokeAnchor[Index] = At;
		}
		// Still on the other blade, or going on the way it was going, it is the same swing: the new one is measured from as far
		// as this one got.
		if (bTouching || (!bStrokeRested[Index] && !StrokeSpentWay[Index].IsNearlyZero() && FVector::DotProduct(At - StrokeAnchor[Index], StrokeSpentWay[Index]) > 0.0))
		{
			StrokeAnchor[Index] = At;
		}
		const float Gone = static_cast<float>(FVector::Dist(At, StrokeAnchor[Index]));
		if (Gone >= StrokeNewSwingCm)
		{
			bStrokeSpent[Index] = bStrokeMetWeapon[Index] = false;
			UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Stroke] %s's %s hand swings anew, %.0f cm from where the weapons met"), *Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), Gone);
		}
		return;
	}
	const bool bTurned = !StrokeSpentWay[Index].IsNearlyZero() && FVector::DotProduct(TipVelocity / FMath::Max(Speed, 1.f), StrokeSpentWay[Index]) < FMath::Cos(FMath::DegreesToRadians(StrokeTurnDegrees));
	if (Speed < StrokeRestSpeed || bTurned)
	{
		bStrokeSpent[Index] = false;
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Stroke] %s's %s swing is over (%s, %.0f cm/s)"),
			*Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), bTurned ? TEXT("turned") : TEXT("slowed"), Speed);
	}
}

void UAedirCombatComponent::KnockOnWorld(const AAedirItemActor* Item, const FHitResult& Hit, float KnockSpeed)
{
	// Steel on wood, stone, the ground or anything fixed is heard by how hard it struck, the take made for that speed; a
	// wooden weapon knocks as wood, a blade on a wooden thing chops into it.
	if (!Item || KnockSpeed <= AedirWorldKnockLeastSpeed || GetWorld()->GetTimeSeconds() - LastWorldKnockTime <= AedirWorldKnockEverySeconds)
	{
		return;
	}
	LastWorldKnockTime = GetWorld()->GetTimeSeconds();
	// The ground or the thing struck gives dust by what the weapon brought into it: its own weight and the forearm behind it.
	const FVector Into = Hit.ImpactNormal.IsNearlyZero() ? FVector::UpVector : FVector(Hit.ImpactNormal);
	KnockDustOnWorld(Hit, Into, ComputeImpactEnergy(Item->Weight + ForearmMass, FMath::Min(KnockSpeed, AedirImpactCountedMaxSpeed)), true, TEXT("weapon on the world"));
	UAedirStrikeMarks::WorldStrike(Item, Hit, KnockSpeed, ComputeImpactEnergy(Item->Weight + ForearmMass, FMath::Min(KnockSpeed, AedirImpactCountedMaxSpeed)));
	const bool bWoodenThing = Hit.GetActor() && (Hit.GetActor()->GetName().Contains(TEXT("Wood")) || Hit.GetActor()->GetName().Contains(TEXT("Log")) || Hit.GetActor()->GetName().Contains(TEXT("Tree")));
	const float Hard = FMath::Clamp(FMath::GetRangePct(AedirWorldKnockLeastSpeed, AedirSfxHitFullSpeed, KnockSpeed), 0.f, 1.f);
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Knock] %s's %s knocks on %s at %.0f cm/s"), *Creature->GetName(), *Item->GetName(), *GetNameSafe(Hit.GetActor()), KnockSpeed);
	if (CombatIsWooden(Item))
	{
		UAedirSfxSubsystem::Play(this, EAedirSfx::WoodHit, Hit.ImpactPoint, Hard);
	}
	else if (bWoodenThing && Item->GetDamageType() == EAedirDamageType::Slash)
	{
		UAedirSfxSubsystem::Play(this, EAedirSfx::WoodCut, Hit.ImpactPoint, Hard);
	}
	else
	{
		UAedirSfxSubsystem::Play(this, EAedirSfx::MetalHit, Hit.ImpactPoint, Hard, FMath::Lerp(0.2f, 0.8f, Hard));
	}
}

void UAedirCombatComponent::Rebound(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& Normal, float IntoSpeed, float Length)
{
	// Struck on something hard, the weapon springs a little back the way it came: the hand and the blade both.
	if (IntoSpeed <= 0.f || Normal.IsNearlyZero())
	{
		return;
	}
	// A touch springs nothing back; only what struck harder than one does, by how much harder.
	const float Back = FMath::Min(FMath::Max(IntoSpeed - AedirReboundFromSpeed, 0.f) * AedirReboundShare, AedirReboundMaxSpeed);
	if (Back <= 0.f)
	{
		return;
	}
	Arm.HandVelocity += Normal * (Back * 0.5f);
	Arm.WeaponDirSpeed += FVector::VectorPlaneProject(Normal * Back, Arm.WeaponDir) / FMath::Max(Length, 1.f);
}

void UAedirCombatComponent::ReceiveClash(EAedirHand Hand, const FVector& Push)
{
	// Struck on the weapon, the hand is driven along with the blow and the blade turns away with it; the arm then pulls it back.
	FAedirArmDynamics& Arm = GetArm(Hand);
	Arm.HandVelocity += Push * AedirClashHandShare;
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const float Length = Item ? FMath::Max(Item->GetWeaponLength(), 1.f) : 1.f;
	Arm.WeaponDirSpeed += FVector::VectorPlaneProject(Push, Arm.WeaponDir) / Length;
}

void UAedirCombatComponent::SetWeaponDirNow(EAedirHand Hand, const FVector& DirectionWorld)
{
	GetArm(Hand).WeaponDir = DirectionWorld;
	GetArm(Hand).WeaponDirSpeed = FVector::ZeroVector;
}

float UAedirCombatComponent::GetSwingBendDegrees() const
{
	// Forward is positive: the trunk follows the weapon arm down, and leans back a little as it goes up overhead.
	float Bend = 0.f;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		if (!GetHeldItem(Hand) && IsGuardActive(Hand))
		{
			// A fist thrown down at one on the ground bends the trunk over it: standing straight the arm stops well above him.
			const float WorldPitch = static_cast<float>(FRotator::NormalizeAxis(Creature->GetControlRotation().Pitch) + GetArm(Hand).AimOffsetDeg.Y);
			const float FistDown = FMath::Clamp((-WorldPitch - AedirPunchBendFromPitch) / AedirPunchBendSpanPitch, 0.f, 1.f);
			Bend = FMath::Max(Bend, FistDown * AedirPunchBendDownDegrees);
			continue;
		}
		if (!IsWeaponStance(Hand) || IsSecondaryGripHand(Hand))
		{
			continue;
		}
		const float AimY = static_cast<float>(GetArm(Hand).PoseAimDeg.Y);
		const float Down = FMath::Clamp(-AimY / -AedirWeaponPitchMin, 0.f, 1.f);
		const float Up = CombatRaiseShare(AimY, AedirWeaponRaiseFullDegrees);
		Bend = FMath::Max(Bend, Down * AedirSwingBendDownDegrees - Up * AedirSwingBendUpDegrees);
		if (Bend <= 0.f)
		{
			Bend = FMath::Min(Bend, Down * AedirSwingBendDownDegrees - Up * AedirSwingBendUpDegrees);
		}
	}
	const bool bFists = !GetHeldItem(EAedirHand::Left) && !GetHeldItem(EAedirHand::Right);
	return bFists ? Bend : Bend * GetFightShare();
}

float UAedirCombatComponent::GetSwingTwistDegrees() const
{
	// The spine turns with a swing, as far as the weapon is pulled to the side, and with a punch, as hard as it is thrown.
	float Twist = 0.f;
	float PunchTwist = 0.f;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		const FAedirArmDynamics& Arm = GetArm(Hand);
		if (IsWeaponStance(Hand))
		{
			if (!IsSecondaryGripHand(Hand) && FMath::Abs(Arm.PoseAimDeg.X) > FMath::Abs(Twist))
			{
				Twist = static_cast<float>(Arm.PoseAimDeg.X);
			}
		}
		else if (!GetHeldItem(Hand) && IsGuardActive(Hand))
		{
			PunchTwist += (Hand == EAedirHand::Right ? -1.f : 1.f) * Arm.PunchBlend * AedirPunchSpineDegrees + static_cast<float>(Arm.AimOffsetDeg.X) * AedirPunchSpineAimShare;
		}
	}
	const EAedirHand GripHand = GetGripHand();
	const bool bPolearmGrip = IsGripHeld() && IsPolearm(GetHeldItem(GripHand));
	const float SpineShare = bPolearmGrip ? AedirPolearmSpineShare : FMath::Lerp(AedirWeaponSpineShare, AedirHalfSwordSpineShare, HalfSwordAlpha);
	const float SpineMax = bPolearmGrip ? AedirPolearmSpineMaxDegrees : AedirWeaponSpineMaxDegrees;
	const float SwingTwist = FMath::Clamp(Twist * SpineShare, -SpineMax, SpineMax) * GetFightShare();
	const float PolearmTwist = bPolearmGrip ? (GripHand == EAedirHand::Right ? AedirPolearmSpineDegrees : -AedirPolearmSpineDegrees) * (1.f - FMath::Min(FMath::Abs(Twist) / AedirWeaponYawLimit, 1.f)) : 0.f;
	// A two-handed blade is held the same way, the body turned to its side, as long as the fight stance is taken.
	const float BladeTwist = !bPolearmGrip && IsGripHeld() && IsInFightStance() && IsWeaponStance(GripHand)
		? (GripHand == EAedirHand::Right ? TwoHandedGuardTurnDegrees : -TwoHandedGuardTurnDegrees) * (1.f - FMath::Min(FMath::Abs(Twist) / AedirWeaponYawLimit, 1.f)) : 0.f;
	return SwingTwist + PolearmTwist + BladeTwist + FMath::Clamp(PunchTwist, -AedirPunchSpineMaxDegrees, AedirPunchSpineMaxDegrees);
}

float UAedirCombatComponent::GetPunchLeanDegrees() const
{
	// A thrown fist takes the chest forward along with it.
	float Lean = 0.f;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		if (!GetHeldItem(Hand) && IsGuardActive(Hand))
		{
			Lean = FMath::Max(Lean, GetArm(Hand).PunchBlend * AedirPunchLeanDegrees);
		}
	}
	return Lean;
}

float UAedirCombatComponent::GetFightShare() const
{
	return CombatSmoothStep01(FMath::Max(GuardAlpha[0], GuardAlpha[1]));
}

bool UAedirCombatComponent::GetObjectCarry(FVector& OutCenterWorld, float& OutRadiusCm, float& OutAlpha) const
{
	const AAedirItemActor* Item = GetHeldItem(EAedirHand::Left);
	if (!IsObjectGrip() || SecondaryGripBlend <= 0.f)
	{
		return false;
	}

	OutCenterWorld = GetArm(GetGripHand()).HandWorld;
	OutRadiusCm = Item->GetHoldRadiusCm();
	OutAlpha = CombatSmoothStep01(SecondaryGripBlend);
	return true;
}

void UAedirCombatComponent::UpdateGrip(float DeltaTime)
{
	const EAedirHand PrimaryHand = GetGripHand();
	const EAedirHand OtherHand = PrimaryHand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left;
	AAedirItemActor* Item = GetHeldItem(PrimaryHand);
	const bool bBothOnItem = bTwoHandGrip && Item && GetHeldItem(OtherHand) == Item;
	const bool bRagdoll = Creature->Balance && Creature->Balance->IsRagdoll();

	SecondaryGripBlend = FMath::FInterpConstantTo(SecondaryGripBlend, IsGripHeld() && !bRagdoll ? 1.f : 0.f, DeltaTime, 1.f / AedirSecondaryGripBlendSeconds);

	// A weapon that is in one hand only gets the second one on its handle first; the hand moves up the blade from a proper two-handed hold.
	// A player slides the hand up the blade with a click of the right button and back with another; others while they hold it.
	const bool bHalfSwordAsked = Creature->IsPlayerControlled() ? bHalfSwordToggled : bLeftGuard;
	const bool bHalfSwordWanted = bTwoHandGrip && bHalfSwordAsked && CanHalfSword(Item) && IsGripHeld() && bBothOnItem;
	HalfSwordAlpha = FMath::FInterpConstantTo(HalfSwordAlpha, bHalfSwordWanted ? 1.f : 0.f, DeltaTime, 1.f / AedirHalfSwordSlideSeconds);

	// The mouse means something else in this hold, so it starts from the middle.
	if (bHalfSwordWanted != bHalfSwordWantedLast)
	{
		GetArm(PrimaryHand).AimOffsetDeg = FVector2D::ZeroVector;
		bHalfSwordWantedLast = bHalfSwordWanted;
	}

	// The object comes from where the first hand holds it.
	const bool bObjectGrip = IsObjectGrip();
	if (bObjectGrip && !bObjectGripLast)
	{
		FAedirArmDynamics& CarryArm = GetArm(PrimaryHand);
		CarryArm.HandWorld = Item->GetBoundsCenterWorld();
		CarryArm.PrevHandWorld = CarryArm.HandWorld;
		CarryArm.HandVelocity = FVector::ZeroVector;
		CarryArm.AimOffsetDeg = FVector2D::ZeroVector;
		CarryArm.PoseAimDeg = FVector2D::ZeroVector;
	}
	bObjectGripLast = bObjectGrip;

	// The blade stays where it was when the other hand becomes the carrying one.
	const EAedirHand NewPrimary = GetGripHand();
	if (NewPrimary != LastGripHand && bTwoHandGrip && !bObjectGrip)
	{
		FAedirArmDynamics& NewArm = GetArm(NewPrimary);
		const FAedirArmDynamics& OldArm = GetArm(LastGripHand);
		NewArm.AimOffsetDeg = OldArm.AimOffsetDeg;
		NewArm.PoseAimDeg = OldArm.PoseAimDeg;
		NewArm.PoseAimSpeed = OldArm.PoseAimSpeed;
		NewArm.Extension = OldArm.Extension;
		NewArm.PunchBlend = OldArm.PunchBlend;
		NewArm.WeaponDir = OldArm.WeaponDir;
		NewArm.WeaponDirSpeed = OldArm.WeaponDirSpeed;
		if (const USkeletalMeshComponent* BodyMesh = Creature->GetMesh())
		{
			NewArm.HandWorld = BodyMesh->GetBoneLocation(NewPrimary == EAedirHand::Left ? Creature->Interaction->LeftHandBone : Creature->Interaction->RightHandBone);
			NewArm.PrevHandWorld = NewArm.HandWorld;
			NewArm.HandVelocity = FVector::ZeroVector;
		}
	}
	LastGripHand = NewPrimary;

	if (bTwoHandGrip)
	{
		FAedirArmDynamics& Arm = GetArm(NewPrimary);
		if (!IsInFightStance())
		{
			// With no button held the weapon settles back into the low guard.
			Arm.AimOffsetDeg = FMath::Vector2DInterpTo(Arm.AimOffsetDeg, FVector2D::ZeroVector, DeltaTime, AedirGripRestInterpSpeed);
			Arm.PunchBlend = FMath::FInterpTo(Arm.PunchBlend, 0.f, DeltaTime, AedirArmPunchFallSpeed);
		}
		else if (HalfSwordAlpha > 0.f && !bObjectGrip)
		{
			Arm.AimOffsetDeg.X = FMath::Clamp(Arm.AimOffsetDeg.X, -AedirHalfSwordYawLimit, AedirHalfSwordYawLimit);
			Arm.AimOffsetDeg.Y = FMath::Clamp(Arm.AimOffsetDeg.Y, AedirHalfSwordPitchMin, AedirHalfSwordPitchMax);
		}
	}
}

float UAedirCombatComponent::GetUpperHandleCm(const AAedirItemActor* Item)
{
	// On a hilted weapon the handle ends at the guard, where the body's box begins: the upper hand closes below it, on the
	// handle, however short the handle is.
	float HandleCm = Item->GripLocalCm + Item->GripSpanCm;
	// On the haft of an axe or a hammer the two fists close near each other low on it, as one swings it, not spread up to
	// the head as if carrying a banner.
	if (Item->BodyScale.Y <= AedirLodgeHaftedBoxY && !Item->bPolearm)
	{
		HandleCm = Item->GripLocalCm + FMath::Min(Item->GripSpanCm, AedirTwoHandHaftSpanCm);
	}
	// On a pole the hands are about a forearm apart, the upper one before the chest when the pole stands up (stills
	// 34, 35, 38), not reaching up the shaft past the head.
	if (Item->bPolearm)
	{
		HandleCm = Item->GripLocalCm + FMath::Min(Item->GripSpanCm, AedirPoleHandsApartCm);
	}
	const float GuardCm = static_cast<float>(-Item->BodyScale.X * 50.0);
	if (Item->GripLocalCm < GuardCm)
	{
		HandleCm = FMath::Min(HandleCm, GuardCm - AedirUpperHandBelowGuardCm);
	}
	return HandleCm;
}

float UAedirCombatComponent::GetSecondaryGripLocalCm(const AAedirItemActor* Item) const
{
	// The upper hand slides from the handle up onto the blade; the carrying hand stays on the handle.
	const float BladeCm = Item->GripLocalCm + FMath::Clamp(Item->GetWeaponLength() * AedirHalfSwordHandsApartShare, AedirHalfSwordHandsApartMinCm, AedirHalfSwordHandsApartMaxCm);
	return FMath::Lerp(GetUpperHandleCm(Item), BladeCm, CombatSmoothStep01(HalfSwordAlpha));
}

bool UAedirCombatComponent::GetSecondaryGrip(EAedirHand& OutHand, FVector& OutPointInPrimaryHand, FVector& OutBladeInPrimaryHand, float& OutAlpha) const
{
	const EAedirHand PrimaryHand = GetGripHand();
	const AAedirItemActor* Item = GetHeldItem(PrimaryHand);
	if (!bTwoHandGrip || SecondaryGripBlend <= 0.f || !Item || !Item->GetRootComponent() || IsObjectGrip())
	{
		return false;
	}

	OutHand = PrimaryHand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left;
	OutAlpha = CombatSmoothStep01(SecondaryGripBlend);

	const FTransform ItemInHand = Item->GetRootComponent()->GetRelativeTransform();
	OutBladeInPrimaryHand = ItemInHand.GetRotation().GetAxisX();
	OutPointInPrimaryHand = ItemInHand.GetLocation() + OutBladeInPrimaryHand * GetSecondaryGripLocalCm(Item);

	// On its way along the weapon the hand lifts off and passes the guard on its own side.
	if (HalfSwordAlpha > 0.f && HalfSwordAlpha < 1.f)
	{
		const FVector HopAxis = ItemInHand.GetRotation().GetAxisZ();
		const FVector HopWorld = Item->GetActorRotation().Quaternion().GetAxisZ();
		const float OwnSide = OutHand == EAedirHand::Right ? 1.f : -1.f;
		const float HopSign = FVector::DotProduct(HopWorld, Creature->GetActorRightVector()) * OwnSide >= 0.f ? 1.f : -1.f;
		OutPointInPrimaryHand += HopAxis * (HopSign * AedirHalfSwordHopCm * FMath::Sin(HalfSwordAlpha * UE_PI));
	}
	return true;
}

bool UAedirCombatComponent::GetWeaponAim(EAedirHand Hand, FVector& OutDirectionWorld, float& OutAlpha) const
{
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	if (HeldItem && Creature && Creature->Interaction && Creature->Interaction->GetConsumableAim(Hand, OutDirectionWorld, OutAlpha))
	{
		return true;
	}
	if (HeldItem && HeldItem->IsShield())
	{
		// A shield brought up on guard has its grip bar stood upright, so the fist points ahead along the forearm and the face
		// of the shield is turned to what comes, not to the sky.
		OutAlpha = GuardAlpha[HandIndex(Hand)];
		OutDirectionWorld = Creature ? Creature->GetActorUpVector() : FVector::UpVector;
		return OutAlpha > 0.001f;
	}
	if (!HeldItem || HeldItem->ItemClass != EAedirItemClass::Weapon)
	{
		// On its way to the belt the hand already turns to how the handle hangs there.
		return !HeldItem && Creature && Creature->Interaction && Creature->Interaction->GetDrawAim(Hand, OutDirectionWorld, OutAlpha);
	}

	// The second hand follows the blade of the primary one.
	const EAedirHand AimHand = IsSecondaryGripHand(Hand) ? GetGripHand() : Hand;
	const FAedirArmDynamics& Arm = GetArm(AimHand);
	// A weapon points ahead also when it is only carried, every kind of weapon at the same angle.
	OutAlpha = 1.f;
	OutDirectionWorld = Arm.WeaponDir;
	return OutAlpha > 0.001f && !OutDirectionWorld.IsNearlyZero();
}

FVector UAedirCombatComponent::ComputeWeaponTargetDir(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	// The pose's blade, asked as much further round as the closed loop has learned it falls short.
	const FVector Model = ComputeWeaponModelDir(Hand, Arm);
	if (Arm.ServoBladeLocal.Equals(FQuat::Identity, 1e-4))
	{
		return Model;
	}
	const FQuat Facing = FRotator(0.0, Creature->GetActorRotation().Yaw, 0.0).Quaternion();
	return Facing.RotateVector(Arm.ServoBladeLocal.RotateVector(Facing.UnrotateVector(Model))).GetSafeNormal();
}

FVector UAedirCombatComponent::ComputeWeaponModelDir(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	const double ActorYaw = Creature->GetActorRotation().Yaw;
	const FVector2D Aim = Arm.PoseAimDeg;
	const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	if (bThrustMode && !UsesHandLedSwing(Hand) && !(bTwoHandGrip && IsPolearm(GetHeldItem(Hand))))
	{
		const double CameraPitch = FMath::Clamp(FRotator::NormalizeAxis(Creature->GetControlRotation().Pitch) + AedirThrustViewPitchOffset, AedirThrustPitchMin, AedirThrustPitchMax);
		return FRotator(CameraPitch,ActorYaw - HandSide * AedirThrustInwardYaw + Aim.X * AedirThrustSteerShare, 0.0).Vector();
	}

	const AAedirItemActor* Item = GetHeldItem(Hand);
	FVector StanceDir;
	if (bTwoHandGrip && IsPolearm(Item))
	{
		FVector PolearmHand;
		FVector PolearmDir;
		ComputePolearmPose(Hand, Arm, Item, PolearmHand, PolearmDir);
		StanceDir = Creature->GetActorTransform().TransformVectorNoScale(PolearmDir);
	}
	else if (UsesHandLedSwing(Hand))
	{
		StanceDir = ComputeHandLedBladeDir(Hand, Arm, Item);
	}
	else
	{
		// One smooth curve through the poses of the swing, from behind the body on one side to behind it on the other.
		const FVector2D Angles = CombatSwingSpline<FVector2D>(FMath::Clamp(static_cast<float>(Aim.X) / AedirWeaponYawLimit, -1.f, 1.f), [this, Hand, Item](float Travel) { return ComputeSwingBladeKey(Hand, Item, Travel); });
		const float Droop = (Item && Item->bTwoHanded && !bTwoHandGrip ? AedirOneHandedDroopPitch : 0.f) + (Creature->Stats ? Creature->Stats->GetFatigue() * AedirFatigueDroopPitch : 0.f) + (Item ? Item->Weight * (bTwoHandGrip ? 0.5f : 1.f) * AedirWeaponWeightDroopPerKg : 0.f);
		const float DownShare = FMath::Clamp(-FMath::Min(static_cast<float>(Aim.Y), 0.f) / -AedirWeaponPitchMin, 0.f, 1.f);
		const float Pitch = FMath::Lerp(static_cast<float>(Angles.X), AedirWeaponDownPitch, FMath::Pow(DownShare, 0.8f)) - Droop;
		const FVector SwingDir = FRotator(Pitch, ActorYaw + Angles.Y, 0.0).Vector();

		// Mouse up goes through the upright blade to one lying straight back behind the raised hands.
		const float RaiseShare = CombatRaiseShare(static_cast<float>(Aim.Y), AedirWeaponRaiseFullDegrees);
		const FVector RaisedLocal = FVector(-AedirWeaponRaisedBack, 0.f, -AedirWeaponRaisedDown).GetSafeNormal();
		const FVector RaisedDir = FRotator(0.0, ActorYaw + Aim.X * AedirWeaponRaisedYawShare, 0.0).RotateVector(RaisedLocal);
		StanceDir = FMath::Lerp(SwingDir, RaisedDir, RaiseShare).GetSafeNormal();
	}
	// Held in both hands but not raised, the weapon rests as it is carried: not pointed at anyone.
	const float RestShare = bTwoHandGrip && !bThrustMode ? 1.f - GetFightShare() : 0.f;
	if (RestShare > 0.f && HalfSwordAlpha <= 0.f)
	{
		StanceDir = FMath::Lerp(StanceDir, ComputeCarriedDir(Hand), RestShare).GetSafeNormal();
	}
	return HalfSwordAlpha > 0.f ? FMath::Lerp(StanceDir, ComputeHalfSwordDir(Hand, Arm), CombatSmoothStep01(HalfSwordAlpha)).GetSafeNormal() : StanceDir;
}

bool UAedirCombatComponent::UsesHandLedSwing(EAedirHand Hand) const
{
	const AAedirItemActor* Item = GetHeldItem(Hand);
	return CVarAedirHandLedSwing.GetValueOnGameThread() != 0 && !(bTwoHandGrip && IsPolearm(Item)) && !GetArm(Hand).bScriptedControl;
}

FVector UAedirCombatComponent::ComputeHandLedPivotLocal(EAedirHand Hand) const
{
	const float Side = Hand == EAedirHand::Right ? 1.f : -1.f;
	return FVector(0.f, Side * (bTwoHandGrip ? AedirHandLedTwoHandSideCm : AedirShoulderLateral), AedirShoulderHeight);
}

namespace
{
	// The poses of a fighter holding a sword, read off the reference stills: where the mouse is (right +, up +), where the
	// carrying hand is in the body's frame (forward, right, up, in cm from the middle of the hips) and which way the blade
	// points (pitch up +, yaw right +, in degrees from the body's forward). Written for the right hand; the left mirrors it.
	struct FAedirKeyPose
	{
		float AimX;
		float AimY;
		FVector Hand;
		float BladePitch;
		float BladeYaw;
	};
	const FAedirKeyPose AedirKeyPoses[] =
	{
		// Near the middle the point is on the enemy.
		{ 0.f, 0.f, FVector(32.f, 4.f, 10.f), 40.f, 0.f },
		{ 0.f, 20.f, FVector(32.f, 2.f, 8.f), 85.f, 0.f },
		{ 0.f, -28.f, FVector(36.f, 2.f, 4.f), 12.f, 0.f },
		{ 22.f, 0.f, FVector(30.f, 10.f, 10.f), 45.f, 12.f },
		{ -22.f, 0.f, FVector(32.f, 0.f, 10.f), 42.f, -12.f },
		// Out to the right the hands stay before the chest and down by the right hip, and the wrists stand the blade up, its
		// point forward (stills 21-25).
		{ 40.f, 40.f, FVector(26.f, 12.f, 16.f), 72.f, 10.f },
		{ 60.f, 30.f, FVector(24.f, 20.f, 18.f), 72.f, 25.f },
		{ 85.f, 15.f, FVector(24.f, 26.f, 12.f), 75.f, 25.f },
		{ 60.f, 0.f, FVector(28.f, 22.f, 8.f), 70.f, 15.f },
		{ 100.f, 0.f, FVector(30.f, 26.f, 6.f), 55.f, 20.f },
		// High on the right and over the head.
		{ 55.f, 60.f, FVector(12.f, 24.f, 62.f), 60.f, -20.f },
		{ 70.f, 75.f, FVector(10.f, 18.f, 74.f), 12.f, -150.f },
		{ 25.f, 80.f, FVector(12.f, 8.f, 78.f), 5.f, 90.f },
		{ -5.f, 80.f, FVector(14.f, 2.f, 78.f), 25.f, 180.f },
		// Low on the right: the hands by the hip, the point raised back over the right side (still 19).
		{ 60.f, -40.f, FVector(22.f, 22.f, -2.f), 35.f, 100.f },
		{ 100.f, -40.f, FVector(36.f, 44.f, 0.f), -30.f, 40.f },
		{ 0.f, -60.f, FVector(36.f, 0.f, -10.f), -34.f, 0.f },
		// The left: low, the arms out forward to the right and the point hanging down behind the hands (still 26); level, the blade rising out to the left; up by the left
		// shoulder, the point up and forward; further round, upright, and high, lying back over the head.
		{ -60.f, -35.f, FVector(44.f, 26.f, 18.f), -70.f, 180.f },
		{ -45.f, 0.f, FVector(30.f, 8.f, 6.f), 42.f, -70.f },
		{ -55.f, 45.f, FVector(14.f, -20.f, 52.f), 45.f, 30.f },
		{ -85.f, 30.f, FVector(22.f, -24.f, 14.f), 80.f, -20.f },
		{ -90.f, 75.f, FVector(10.f, -20.f, 70.f), 15.f, 150.f },
		{ -100.f, -40.f, FVector(38.f, -30.f, 6.f), -35.f, -60.f },
	};
	// The arms, the wrists and the second hand on the grip do not bring the blade quite to where a pose asks: each pose asks
	// this much further (pitch, yaw in degrees), measured in the game, so the blade comes to rest where the pose has it.
	const FVector2D AedirKeyPoseFix[] =
	{
		FVector2D(3, -1), FVector2D(0, 0), FVector2D(5, -3), FVector2D(8, -3), FVector2D(4, 0),
		FVector2D(-1, 12), FVector2D(-2, 20), FVector2D(2, -8), FVector2D(4, -4), FVector2D(1, -7),
		FVector2D(22, -90), FVector2D(-45, -13), FVector2D(-2, -27), FVector2D(1, -1), FVector2D(-5, 0),
		FVector2D(-11, -7), FVector2D(-27, 0), FVector2D(0, 0), FVector2D(3, -6), FVector2D(-5, 29),
		FVector2D(5, 2), FVector2D(-30, -17), FVector2D(10, -26),
	};
	static_assert(UE_ARRAY_COUNT(AedirKeyPoseFix) == UE_ARRAY_COUNT(AedirKeyPoses), "One correction for each key pose.");
	FVector AedirKeyPoseBlade(int32 Index)
	{
		const FAedirKeyPose& Key = AedirKeyPoses[Index];
		return FRotator(Key.BladePitch + AedirFixShare() * AedirKeyPoseFix[Index].X, Key.BladeYaw + AedirFixShare() * AedirKeyPoseFix[Index].Y, 0.f).Vector();
	}
	// A thrust, as in the reference stills 48-50: drawn back the hands wait before the belly, a little to the weapon's side, the
	// blade forward and out over the right side, its point raised (from behind it stands over the right shoulder, from the
	// front it goes up to the right); out, the arms are straight ahead from the middle and
	// the blade goes on level from them.
	const FAedirKeyPose AedirThrustKeyBack = { 0.f, 0.f, FVector(30.f, 6.f, 14.f), 35.f, 30.f };
	const FAedirKeyPose AedirThrustKeyOut = { 0.f, 0.f, FVector(52.f, 4.f, 30.f), 0.f, -2.f };
	// Measured in the game as for the other poses: drawn back (0) and out (1).
	const FVector2D AedirThrustFix[] = { FVector2D(2, -6), FVector2D(6, -6) };
	// The view at this pitch looks level at a man ahead; looking higher or lower takes the thrust along by this share.
	constexpr float AedirThrustLevelViewPitch = -15.f;
	constexpr float AedirThrustViewShare = 0.5f;
	constexpr float AedirThrustViewRangeDegrees = 40.f;
	constexpr float AedirThrustSteerHandCmPerDegree = 0.1f;
	// The poses blend by inverse distance in the mouse's travel, this sharply.
	constexpr float AedirKeyPosePower = 2.5f;
	// Pushed out with the wheel or a quick throw, the hands go this much further forward along the blade's way.
	constexpr float AedirKeyPoseReachCm = 18.f;
	// From this far out the blade comes down towards this pitch, all the way there fully out.
	constexpr float AedirKeyPoseLevelFrom = 0.6f;
	constexpr float AedirKeyPoseLevelPitch = -5.f;
	constexpr float AedirKeyPoseMinArmBladeDegrees = 28.f;
	static TAutoConsoleVariable<int32> CVarAedirKeyPoses(TEXT("aedir.KeyPoses"), 1, TEXT("Blade poses come from the reference key poses (1), or from the hand's angle round the shoulder (0)."));
	static TAutoConsoleVariable<int32> CVarAedirSteerBlade(TEXT("aedir.SteerBlade"), 3, TEXT("The mouse turns the blade round smoothly, as in Half Sword, for swords (1), pole weapons (2) or both (3); otherwise the blade blends between the key poses."));

	// As in Half Sword the mouse turns the blade round smoothly: to the side it swings round the body, up it stands and then
	// lies back over the head, down the point drops. The way never passes between two poses pointing opposite ways, so the
	// blade cannot flip over from one frame to the next. Raised high or held low it turns less to the side, so over the head
	// it lies back behind it rather than out over a shoulder.
	struct FAedirBladeSteer
	{
		float RestPitch;
		float YawPerDegree;
		float UpPerDegree;
		float DownPerDegree;
		float HighYawKeep;
		float LowYawKeep;
	};
	// Set by hand from the reference stills (0), or fitted so the key poses lie as near the smooth turn as they can (1): the
	// furthest is then 98 degrees off it for a sword, 58 for a pole weapon.
	const FAedirBladeSteer AedirSwordSteers[] = { { 40.f, 1.1f, 1.4f, 1.f, 0.2f, 0.6f }, { 56.7f, 0.61f, 0.87f, 2.06f, -0.62f, 0.45f } };
	const FAedirBladeSteer AedirPoleSteers[] = { { 35.f, 0.8f, 0.8f, 0.9f, 0.25f, 0.7f }, { 55.f, 1.35f, 1.1f, 1.71f, -0.63f, 1.72f } };
	static TAutoConsoleVariable<int32> CVarAedirSteerFit(TEXT("aedir.SteerFit"), 0, TEXT("The smooth turn of the blade as set by hand (0) or fitted to the key poses (1)."));
	static TAutoConsoleVariable<int32> CVarAedirSteerBend(TEXT("aedir.SteerBend"), 2, TEXT("The blade lies exactly as each key pose has it: its angles blended between them (2), bent off the smooth turn between them (1), or the smooth turn alone (0)."));
	// The angles of the key poses blend by distance this sharply: measured over the whole mouse travel, the blade then turns at
	// most 7 degrees for each degree the mouse moves, where the softer and sharper blends turn it faster.
	constexpr float AedirKeyAnglePower = 2.f;
	const FAedirBladeSteer& AedirSwordSteer() { return AedirSwordSteers[FMath::Clamp(CVarAedirSteerFit.GetValueOnGameThread(), 0, 1)]; }
	const FAedirBladeSteer& AedirPoleSteer() { return AedirPoleSteers[FMath::Clamp(CVarAedirSteerFit.GetValueOnGameThread(), 0, 1)]; }
	constexpr float AedirSteerHighAim = 80.f;
	constexpr float AedirSteerLowAim = -60.f;
	// The smooth turn as pitch and yaw: the pitch goes on past upright, so a blade lying back over the head has a pitch over 90.
	FVector2D AedirSteerBladeAngles(const FAedirBladeSteer& Steer, const FVector2D& Aim)
	{
		const float AimY = static_cast<float>(Aim.Y);
		const float Keep = FMath::Lerp(FMath::Lerp(1.f, Steer.HighYawKeep, FMath::SmoothStep(0.f, AedirSteerHighAim, AimY)), Steer.LowYawKeep, FMath::SmoothStep(0.f, -AedirSteerLowAim, -AimY));
		const float Pitch = Steer.RestPitch + AimY * (AimY > 0.f ? Steer.UpPerDegree : Steer.DownPerDegree);
		return FVector2D(Pitch, static_cast<float>(Aim.X) * Steer.YawPerDegree * Keep);
	}
	FVector AedirSteerBladeDir(const FAedirBladeSteer& Steer, const FVector2D& Aim)
	{
		const FVector2D Angles = AedirSteerBladeAngles(Steer, Aim);
		return FRotator(Angles.X, Angles.Y, 0.0).Vector();
	}
	// A way of pointing written as the pitch and yaw nearest to the given ones: the same way can be written as (p, y) or as
	// (180 - p, y + 180), each with any whole turn added to the yaw.
	FVector2D AedirNearestAngles(const FVector& Dir, const FVector2D& Near)
	{
		const FRotator Plain = Dir.Rotation();
		FVector2D Best(Plain.Pitch, Plain.Yaw);
		double BestCost = TNumericLimits<double>::Max();
		for (const FVector2D& Form : { FVector2D(Plain.Pitch, Plain.Yaw), FVector2D(180.0 - Plain.Pitch, Plain.Yaw + 180.0), FVector2D(-180.0 - Plain.Pitch, Plain.Yaw + 180.0) })
		{
			FVector2D Turned = Form;
			Turned.Y += 360.0 * FMath::RoundToDouble((Near.Y - Turned.Y) / 360.0);
			const double Cost = FMath::Square(Turned.X - Near.X) + FMath::Square(Turned.Y - Near.Y);
			if (Cost < BestCost)
			{
				BestCost = Cost;
				Best = Turned;
			}
		}
		return Best;
	}

	// Each key pose is a reference still: there the blade lies exactly as the pose has it. Between them the blade follows the
	// smooth turn, bent by a blend of how far each key pose lies off it. Each bend is under half a turn, so the blend of them
	// never cancels out to nothing and the blade cannot flip over between two poses pointing opposite ways.
	FVector AedirBendBlade(const FAedirBladeSteer& Steer, const FVector2D& Aim, int32 KeyCount, TFunctionRef<FVector2D(int32)> KeyAim, TFunctionRef<FVector(int32)> KeyDir)
	{
		const int32 Mode = CVarAedirSteerBend.GetValueOnGameThread();
		if (Mode == 0)
		{
			return AedirSteerBladeDir(Steer, Aim);
		}
		if (Mode == 2)
		{
			// Each key pose's pitch and yaw, written the way nearest the smooth turn there, blended by distance: the blade lies
			// exactly as the pose has it at each, and the angles change smoothly between them, so it cannot flip over.
			FVector2D AngleSum = FVector2D::ZeroVector;
			double AngleWeight = 0.0;
			for (int32 Index = 0; Index < KeyCount; ++Index)
			{
				const FVector2D At = KeyAim(Index);
				const FVector2D Angles = AedirNearestAngles(KeyDir(Index), AedirSteerBladeAngles(Steer, At));
				const double Distance = FVector2D::Distance(Aim, At);
				if (Distance < 0.5)
				{
					AngleSum = Angles;
					AngleWeight = 1.0;
					break;
				}
				const double Weight = 1.0 / FMath::Pow(Distance, static_cast<double>(AedirKeyAnglePower));
				AngleSum += Angles * Weight;
				AngleWeight += Weight;
			}
			const FVector2D Angles = AngleSum / AngleWeight;
			return FRotator(Angles.X, Angles.Y, 0.0).Vector();
		}
		FQuat Sum(0.0, 0.0, 0.0, 0.0);
		for (int32 Index = 0; Index < KeyCount; ++Index)
		{
			const FVector2D At = KeyAim(Index);
			const FQuat Bend = FQuat::FindBetweenNormals(AedirSteerBladeDir(Steer, At), KeyDir(Index));
			const double Distance = FVector2D::Distance(Aim, At);
			if (Distance < 0.5)
			{
				Sum = Bend;
				break;
			}
			const double Weight = 1.0 / FMath::Pow(Distance, static_cast<double>(AedirKeyPosePower));
			Sum.X += Bend.X * Weight;
			Sum.Y += Bend.Y * Weight;
			Sum.Z += Bend.Z * Weight;
			Sum.W += Bend.W * Weight;
		}
		Sum.Normalize();
		return Sum.RotateVector(AedirSteerBladeDir(Steer, Aim));
	}
}

namespace
{
	// The sword stance read off Half Sword, the mouse taken to each point of a 5 x 5 grid with the same raw mouse counts in
	// both games and each point filmed from behind and from the side (Saved/Measure). For each point: where the carrying
	// hand is in the body's frame (forward, right, up, cm from the middle of the hips) and which way the blade points
	// (pitch up +, yaw right +). The mouse runs 1875 counts from the middle to either side (100 degrees here) and 1750 up or
	// down; the grid points are 750 and 1500 counts from where the button was pressed, the arm then before the chest with the
	// blade straight at the enemy.
	TAutoConsoleVariable<int32> CVarAedirClearOwnBody(TEXT("aedir.ClearOwnBody"), 0, TEXT("A blade wanted through its own holder's body in the stance is turned off it (1), or held where it is wanted (0)."));
	TAutoConsoleVariable<int32> CVarAedirStanceTable(TEXT("aedir.StanceTable"), 1, TEXT("The sword stance comes from the table measured in Half Sword (1), or from the older key poses (0)."));
	constexpr float AedirStanceGridX[5] = { -80.f, -40.f, 0.f, 40.f, 80.f };
	constexpr float AedirStanceGridY[5] = { -76.f, -38.f, 0.f, 38.f, 76.f };
	struct FAedirStanceCell
	{
		FVector Hand;
		float BladePitch;
		float BladeYaw;
	};
	// Rows from the bottom of the mouse field to the top, columns from left to right.
	FAedirStanceCell AedirStanceTable[5][5] =
	{
		// Fitted by measurement: our fighter rendered at each grid point and its wrists and elbows found by a pose detector
		// were brought as close as they would go to Half Sword's at the same mouse point (mean error 1.21 -> 0.73 shoulder
		// widths). Rows from the bottom of the mouse field to the top, columns from left to right. The middle one is our own:
		// the guard, the point on the foe ahead.
		{ { FVector(15.0f, -20.0f, -2.0f), -20.0f, -110.0f }, { FVector(25.0f, 0.0f, 10.0f), -10.0f, -90.0f }, { FVector(19.0f, 6.0f, -6.0f), -40.0f, 20.0f }, { FVector(8.0f, 26.0f, -4.0f), 30.0f, -60.0f }, { FVector(26.0f, 31.0f, -10.0f), 50.0f, -50.0f } },
		{ { FVector(18.0f, -25.0f, 20.0f), -5.0f, -115.0f }, { FVector(25.0f, 4.0f, 16.0f), 0.0f, -88.0f }, { FVector(21.0f, 4.0f, 6.0f), -30.0f, 5.0f }, { FVector(18.0f, 19.0f, 8.0f), 48.0f, -70.0f }, { FVector(22.0f, 23.0f, 12.0f), 52.0f, -30.0f } },
		{ { FVector(15.0f, -9.0f, 30.0f), 35.0f, -140.0f }, { FVector(26.0f, -3.0f, 35.0f), -8.0f, -135.0f }, { FVector(30.0f, 8.0f, 4.0f), 24.0f, 0.0f }, { FVector(34.0f, 30.0f, 20.0f), 25.0f, -90.0f }, { FVector(13.0f, 28.0f, 15.0f), 40.0f, -70.0f } },
		{ { FVector(20.0f, -17.0f, 52.0f), 10.0f, -125.0f }, { FVector(24.0f, 2.0f, 50.0f), 8.0f, -115.0f }, { FVector(26.0f, 9.0f, 48.0f), 8.0f, -105.0f }, { FVector(28.0f, 22.0f, 56.0f), 10.0f, -95.0f }, { FVector(16.0f, 22.0f, 38.0f), 12.0f, -75.0f } },
		{ { FVector(12.0f, -18.0f, 58.0f), 5.0f, -130.0f }, { FVector(15.0f, -5.0f, 66.0f), -15.0f, -95.0f }, { FVector(9.0f, 5.0f, 68.0f), 5.0f, -95.0f }, { FVector(12.0f, 21.0f, 64.0f), 28.0f, -125.0f }, { FVector(18.0f, 22.0f, 54.0f), -15.0f, -120.0f } },
	};
	void AedirGridSpan(const float (&Nodes)[5], float Value, int32& OutIndex, float& OutShare)
	{
		const float Clamped = FMath::Clamp(Value, Nodes[0], Nodes[4]);
		OutIndex = 0;
		while (OutIndex < 3 && Clamped > Nodes[OutIndex + 1])
		{
			++OutIndex;
		}
		OutShare = (Clamped - Nodes[OutIndex]) / (Nodes[OutIndex + 1] - Nodes[OutIndex]);
	}
	// Bilinear between the four grid points around the mouse.
	void AedirStanceAt(const FVector2D& Aim, FVector& OutHand, FVector& OutBlade)
	{
		int32 Col, Row;
		float U, V;
		AedirGridSpan(AedirStanceGridX, static_cast<float>(Aim.X), Col, U);
		AedirGridSpan(AedirStanceGridY, static_cast<float>(Aim.Y), Row, V);
		const auto Blade = [](const FAedirStanceCell& Cell) { return FRotator(Cell.BladePitch, Cell.BladeYaw, 0.f).Vector(); };
		const FAedirStanceCell& A = AedirStanceTable[Row][Col];
		const FAedirStanceCell& B = AedirStanceTable[Row][Col + 1];
		const FAedirStanceCell& C = AedirStanceTable[Row + 1][Col];
		const FAedirStanceCell& D = AedirStanceTable[Row + 1][Col + 1];
		OutHand = FMath::Lerp(FMath::Lerp(A.Hand, B.Hand, U), FMath::Lerp(C.Hand, D.Hand, U), V);
		OutBlade = FMath::Lerp(FMath::Lerp(Blade(A), Blade(B), U), FMath::Lerp(Blade(C), Blade(D), U), V).GetSafeNormal();
		if (OutBlade.IsNearlyZero())
		{
			OutBlade = FVector::UpVector;
		}
	}
}

void UAedirCombatComponent::DevSetStanceCell(int32 Row, int32 Col, const FVector& Hand, float BladePitch, float BladeYaw)
{
	if (Row >= 0 && Row < 5 && Col >= 0 && Col < 5)
	{
		AedirStanceTable[Row][Col] = { Hand, BladePitch, BladeYaw };
	}
}

bool UAedirCombatComponent::ComputeKeyPose(EAedirHand Hand, const FAedirArmDynamics& Arm, FVector& OutHandLocal, FVector& OutBladeLocal) const
{
	if (CVarAedirKeyPoses.GetValueOnGameThread() == 0)
	{
		return false;
	}
	const float Side = Hand == EAedirHand::Right ? 1.f : -1.f;
	// The left hand leads a mirror of the right's poses.
	const FVector2D Aim(Arm.PoseAimDeg.X * Side, Arm.PoseAimDeg.Y);
	FVector HandSum = FVector::ZeroVector;
	FVector BladeSum = FVector::ZeroVector;
	double WeightSum = 0.0;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(AedirKeyPoses); ++Index)
	{
		const FAedirKeyPose& Key = AedirKeyPoses[Index];
		const double Distance = FVector2D::Distance(Aim, FVector2D(Key.AimX, Key.AimY));
		if (Distance < 0.5)
		{
			HandSum = Key.Hand;
			BladeSum = AedirKeyPoseBlade(Index);
			WeightSum = 1.0;
			break;
		}
		const double Weight = 1.0 / FMath::Pow(Distance, static_cast<double>(AedirKeyPosePower));
		HandSum += Key.Hand * Weight;
		BladeSum += AedirKeyPoseBlade(Index) * Weight;
		WeightSum += Weight;
	}
	OutHandLocal = HandSum / WeightSum;
	OutBladeLocal = (CVarAedirSteerBlade.GetValueOnGameThread() & 1) != 0
		? AedirBendBlade(AedirSwordSteer(), Aim, UE_ARRAY_COUNT(AedirKeyPoses), [](int32 Index) { return FVector2D(AedirKeyPoses[Index].AimX, AedirKeyPoses[Index].AimY); }, [](int32 Index) { return AedirKeyPoseBlade(Index); })
		: BladeSum.GetSafeNormal();
	if (OutBladeLocal.IsNearlyZero())
	{
		OutBladeLocal = FVector::UpVector;
	}
	const bool bTable = CVarAedirStanceTable.GetValueOnGameThread() != 0;
	if (bTable)
	{
		AedirStanceAt(Aim, OutHandLocal, OutBladeLocal);
	}
	// A thrust has its own two poses, drawn back and out, and goes between them as far as it is pushed; the mouse to the side
	// steers it, and the view up or down raises or lowers it.
	if (bThrustMode)
	{
		const float Out = FMath::Clamp(Arm.Extension, 0.f, 1.f);
		const FVector2D Pitches(AedirThrustKeyBack.BladePitch + AedirFixShare() * AedirThrustFix[0].X, AedirThrustKeyOut.BladePitch + AedirFixShare() * AedirThrustFix[1].X);
		const FVector2D Yaws(AedirThrustKeyBack.BladeYaw + AedirFixShare() * AedirThrustFix[0].Y, AedirThrustKeyOut.BladeYaw + AedirFixShare() * AedirThrustFix[1].Y);
		const double ViewPitch = FMath::Clamp(FRotator::NormalizeAxis(Creature->GetControlRotation().Pitch) - AedirThrustLevelViewPitch, -AedirThrustViewRangeDegrees, AedirThrustViewRangeDegrees);
		OutHandLocal = FMath::Lerp(AedirThrustKeyBack.Hand, AedirThrustKeyOut.Hand, Out) + FVector(0.f, Aim.X * AedirThrustSteerHandCmPerDegree, 0.f);
		OutBladeLocal = FRotator(FMath::Lerp(Pitches.X, Pitches.Y, Out) + ViewPitch * AedirThrustViewShare, FMath::Lerp(Yaws.X, Yaws.Y, Out) + Aim.X * AedirThrustSteerShare, 0.f).Vector();
		if (!bTwoHandGrip)
		{
			OutHandLocal.Y += AedirHandLedTwoHandSideCm;
		}
		if (Side < 0.f)
		{
			OutHandLocal.Y = -OutHandLocal.Y;
			OutBladeLocal.Y = -OutBladeLocal.Y;
		}
		return true;
	}
	// A blade can only be held at a good angle across the forearm: pointing along the arm the wrist cannot bend that far. Where
	// a pose asks for that, the hands move round about the shoulder until the arm lies at least this far off the blade.
	if (!bTable)
	{
		const FVector Pivot = ComputeHandLedPivotLocal(EAedirHand::Right);
		const FVector Reach = OutHandLocal - Pivot;
		const double Length = Reach.Size();
		const FVector Along = Length > KINDA_SMALL_NUMBER ? Reach / Length : FVector::ForwardVector;
		const double MinCos = FMath::Cos(FMath::DegreesToRadians(AedirKeyPoseMinArmBladeDegrees));
		const double Dot = FVector::DotProduct(Along, OutBladeLocal);
		if (Dot > MinCos)
		{
			FVector Across = Along - OutBladeLocal * Dot;
			if (!Across.Normalize())
			{
				Across = FVector::ForwardVector;
			}
			const FVector Turned = OutBladeLocal * MinCos + Across * FMath::Sqrt(1.0 - MinCos * MinCos);
			OutHandLocal = Pivot + Turned * Length;
		}
	}
	// Held out, the hands follow the blade forward, and the blade comes down level with the arms (reference 30): pushed
	// all the way out, the point goes on straight from the hands.
	const float Out = FMath::Lerp(FMath::Clamp(Arm.Extension, 0.f, 1.f), 1.f, Arm.PunchBlend);
	const float Level = FMath::Clamp((Out - AedirKeyPoseLevelFrom) / (1.f - AedirKeyPoseLevelFrom), 0.f, 1.f);
	if (Level > 0.f)
	{
		const FRotator Was = OutBladeLocal.Rotation();
		OutBladeLocal = FRotator(FMath::Lerp(static_cast<float>(Was.Pitch), AedirKeyPoseLevelPitch, Level), Was.Yaw, 0.f).Vector();
	}
	OutHandLocal += FVector(OutBladeLocal.X, OutBladeLocal.Y, 0.f).GetSafeNormal() * (AedirKeyPoseReachCm * FMath::Max(Out - 0.5f, 0.f) * 2.f);
	// One hand alone keeps to its own side of the body a little more.
	if (!bTwoHandGrip)
	{
		OutHandLocal.Y += AedirHandLedTwoHandSideCm;
	}
	if (Side < 0.f)
	{
		OutHandLocal.Y = -OutHandLocal.Y;
		OutBladeLocal.Y = -OutBladeLocal.Y;
	}
	return true;
}

FVector UAedirCombatComponent::ComputeHandLedHandLocal(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	FVector KeyHand;
	FVector KeyBlade;
	if (ComputeKeyPose(Hand, Arm, KeyHand, KeyBlade))
	{
		KeyHand.Z -= Creature->Stats ? Creature->Stats->GetFatigue() * AedirFatigueDroopCm : 0.f;
		return KeyHand;
	}
	const float Side = Hand == EAedirHand::Right ? 1.f : -1.f;
	const FVector2D Aim = Arm.PoseAimDeg;
	// Round to the far side the arm runs out of shoulder before the mouse runs out: the hand stops there, elbow down, rather
	// than the elbow turning over to reach further.
	const float RawYaw = static_cast<float>(Aim.X) * AedirHandLedYawShare - Side * AedirHandLedInwardYaw;
	// Both hands on one grip go round only as far as the second arm still reaches it.
	const float AimPitch = static_cast<float>(Aim.Y);
	const float Pitch = FMath::Clamp(AedirHandLedRestPitch + AimPitch * (AimPitch > 0.f ? AedirHandLedUpShare : AedirHandLedDownShare), AedirHandLedPitchMin, AedirHandLedPitchMax);
	// A shoulder takes the hand round behind the body only up at its own height or over it; down by the hip the arm cannot
	// go back that far, and asked to it would strain against its own joint and shake there.
	const float HighShare = FMath::SmoothStep(AedirHandLedLowPitch, AedirHandLedHighPitch, Pitch);
	const float Outward = FMath::Lerp(AedirHandLedLowOutwardYaw, bTwoHandGrip ? AedirHandLedTwoHandOutwardYaw : AedirHandLedOutwardYaw, HighShare);
	// Both hands low across the body cross the arms over each other: they go less far that way down there.
	// One arm raised and across comes over the face and would rub against the own head: up there it goes less far across.
	const float RaisedShare = FMath::SmoothStep(AedirHandLedRaisedFromPitch, AedirHandLedRaisedFullPitch, Pitch);
	const float Across = bTwoHandGrip ? FMath::Lerp(AedirHandLedTwoHandLowAcrossYaw, AedirHandLedTwoHandAcrossYaw, HighShare) : FMath::Lerp(AedirHandLedAcrossYaw, AedirHandLedRaisedAcrossYaw, RaisedShare);
	const float Yaw = Side > 0.f ? FMath::Clamp(RawYaw, -Across, Outward) : FMath::Clamp(RawYaw, -Outward, Across);
	// The wheel sets how far out the hand is held, a quick throw takes it all the way, and round behind the body the arm
	// cannot reach as far.
	const float Out = FMath::Lerp(FMath::Clamp(Arm.Extension, 0.f, 1.f), 1.f, Arm.PunchBlend);
	const float Behind = FMath::Clamp((FMath::Abs(Yaw) - AedirHandLedBehindFromYaw) / AedirHandLedBehindSpanYaw, 0.f, 1.f);
	const float Reach = FMath::Lerp(AedirHandLedNearCm, AedirHandLedFarCm, Out) - Behind * AedirHandLedBehindShorterCm;
	FVector Hand3 = ComputeHandLedPivotLocal(Hand) + FRotator(Pitch, Yaw, 0.f).Vector() * Reach;
	Hand3.Z -= Creature->Stats ? Creature->Stats->GetFatigue() * AedirFatigueDroopCm : 0.f;
	return Hand3;
}

FVector UAedirCombatComponent::ComputeHandLedBladeDir(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item) const
{
	FVector KeyHand;
	FVector KeyBlade;
	if (ComputeKeyPose(Hand, Arm, KeyHand, KeyBlade))
	{
		// A heavy or tired blade sinks a little from where the pose holds it.
		const float Sink = (Creature->Stats ? Creature->Stats->GetFatigue() * AedirFatigueDroopPitch : 0.f) + (Item ? Item->Weight * (bTwoHandGrip ? 0.5f : 1.f) * AedirWeaponWeightDroopPerKg : 0.f);
		FRotator Turn = KeyBlade.Rotation();
		Turn.Pitch -= Sink;
		return FRotator(0.0, Creature->GetActorRotation().Yaw, 0.0).RotateVector(Turn.Vector()).GetSafeNormal();
	}
	// The blade comes out of the fist at an angle above the line of the arm: up from a hand held low or to the side, back
	// over the head from a hand raised overhead. Swinging the hand round, its weight trails and swings on through the wrist.
	const FVector ArmLine = (ComputeHandLedHandLocal(Hand, Arm) - ComputeHandLedPivotLocal(Hand)).GetSafeNormal();
	// "Above the arm" is straight up for an arm held out, and back over the head for one raised: the two are blended as the
	// arm rises, so the blade never has to find a new side to stand on from one frame to the next.
	const float Upright = FMath::SmoothStep(AedirHandLedUprightFromZ, AedirHandLedUprightFullZ, static_cast<float>(ArmLine.Z));
	FVector Up = FVector::VectorPlaneProject(FVector::UpVector * (1.f - Upright) - FVector::ForwardVector * Upright, ArmLine).GetSafeNormal();
	if (Up.IsNearlyZero())
	{
		Up = -FVector::ForwardVector;
	}
	const float Droop = (Item && Item->bTwoHanded && !bTwoHandGrip ? AedirOneHandedDroopPitch : 0.f) + (Creature->Stats ? Creature->Stats->GetFatigue() * AedirFatigueDroopPitch : 0.f)
		+ (Item ? Item->Weight * (bTwoHandGrip ? 0.5f : 1.f) * AedirWeaponWeightDroopPerKg : 0.f);
	const float Raise = FMath::DegreesToRadians(FMath::Max(AedirHandLedBladeRaise - Droop, 0.f));
	const FVector Extended = ArmLine * FMath::Cos(Raise) + Up * FMath::Sin(Raise);

	// Drawn back round the body or up over the head, the wrist cocks and the blade lies back behind the shoulder: a blow
	// from there turns it through a wide arc about the hand, not just along with it.
	const FVector HandLocal = ComputeHandLedHandLocal(Hand, Arm);
	const float HandYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(ArmLine.Y), static_cast<float>(ArmLine.X)));
	const float HandPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(ArmLine.Z), -1.f, 1.f)));
	// Only out to its own side does the wrist cock the blade back: brought across the body the blade would cock back into the
	// own head and neck, so there it stays over the arm.
	const float OutwardYaw = HandYaw * (Hand == EAedirHand::Right ? 1.f : -1.f);
	// Raised, it cocks back behind the head however far across the hand is: that keeps it clear of the head.
	const float RaisedCock = FMath::SmoothStep(AedirCockFromPitch, AedirCockFullPitch, HandPitch);
	const float Cock = CVarAedirSwingCock.GetValueOnGameThread() == 0 ? 0.f : FMath::Max(FMath::SmoothStep(AedirCockFromYaw, AedirCockFullYaw, OutwardYaw), RaisedCock);
	float Elevation = FMath::Lerp(AedirCockLowElevation, AedirCockShoulderElevation, FMath::SmoothStep(AedirCockLowPitch, AedirCockShoulderPitch, HandPitch));
	Elevation = FMath::Lerp(Elevation, AedirCockOverheadElevation, FMath::SmoothStep(AedirCockOverheadFromPitch, AedirCockFullPitch, HandPitch)) - Droop * 0.5f;
	const float HandSideShare = static_cast<float>(HandLocal.Y / (FMath::Abs(HandLocal.Y) + 15.0));
	const FVector Back = FVector(-1.f, HandSideShare * AedirCockSideShare, 0.f).GetSafeNormal();
	const float ElevationRadians = FMath::DegreesToRadians(Elevation);
	const FVector Cocked = Back * FMath::Cos(ElevationRadians) + FVector::UpVector * FMath::Sin(ElevationRadians);
	FVector Local = Extended * (1.f - Cock) + Cocked * Cock;
	if (!Local.Normalize())
	{
		Local = FVector::UpVector;
	}

	// Near the middle of the mouse's travel the point is kept on the enemy, only leaning the way the mouse goes; past a ring
	// around it the blade turns out and back into the wide swings. The ring is the same for every direction.
	const float Travel = static_cast<float>(Arm.PoseAimDeg.Size());
	const float Inner = 1.f - FMath::SmoothStep(AedirPointOnEnemyToDeg, AedirPointOnEnemyFromDeg, Travel);
	if (Inner > 0.f && CVarAedirPointZone.GetValueOnGameThread() != 0)
	{
		const FVector OnEnemy = FRotator(AedirPointOnEnemyPitch + Arm.PoseAimDeg.Y * AedirPointOnEnemyLeanShare - Droop * 0.5f, Arm.PoseAimDeg.X * AedirPointOnEnemyLeanShare, 0.0).Vector();
		Local = FMath::Lerp(Local, OnEnemy, Inner).GetSafeNormal();
	}
	return FRotator(0.0, Creature->GetActorRotation().Yaw, 0.0).RotateVector(Local).GetSafeNormal();
}

FVector2D UAedirCombatComponent::ComputeSwingBladeKey(EAedirHand Hand, const AAedirItemActor* Item, float Travel) const
{
	// The first half of a move to the side mostly takes the hands along, then the blade opens outwards and at the end of the mouse travel it lies behind the body.
	const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float SwingTravel = FMath::Abs(Travel);
	const float SwingSign = FMath::Sign(Travel);
	const float MidShare = CombatSmoothStep01(SwingTravel / AedirWeaponOpenStart);
	const float Open = CombatSmoothStep01((SwingTravel - AedirWeaponOpenStart) / (1.f - AedirWeaponOpenStart));
	const bool bLong = IsPolearm(Item);
	const float FightShare = GetFightShare();
	const float Upright = FMath::Lerp(bLong ? AedirPolearmGuardPitch : AedirWeaponGuardPitch, bLong ? AedirPolearmFightPitch : AedirWeaponFightPitch, FightShare);
	const float BeforeOpen = FMath::Lerp(Upright, bLong ? AedirPolearmSwingPitch : AedirWeaponMidPitch, MidShare);
	// An arm going across the body lies along the way of the blade, so there it has to stand up further.
	const float OverPitch = SwingSign * HandSide < 0.f ? AedirWeaponOpenOverAcrossPitch : AedirWeaponOpenOverPitch;
	const float Pitch = FMath::Min(FMath::Lerp(BeforeOpen, AedirWeaponBackPitch, Open) + FMath::Sin(Open * UE_PI) * OverPitch, AedirWeaponOpenMaxPitch);
	const float RestInward = bLong ? AedirPolearmInwardYaw : AedirWeaponGuardInwardYaw * (1.f - FightShare);
	const float SwingYaw = SwingSign * FMath::Lerp(AedirWeaponTipOutYaw * MidShare, AedirWeaponBackYaw, Open) - HandSide * RestInward * (1.f - Open);
	return FVector2D(Pitch, SwingYaw);
}

namespace
{
	// The poses of a fighter holding a pole weapon in both hands, read off the reference stills: where the mouse is, where the
	// middle between the hands is in the body's frame (forward, right, up in cm) and which way the head of the weapon points
	// (pitch, yaw in degrees from the body's forward). Written for the right hand leading; the left mirrors it.
	struct FAedirPolearmKey
	{
		float AimX;
		float AimY;
		FVector Middle;
		float HeadPitch;
		float HeadYaw;
	};
	const FAedirPolearmKey AedirPolearmKeys[] =
	{
		// Before the body the head is up and on the enemy; raised it stands upright before the right side, the rear hand by
		// the hip and the upper before the chest (stills 34, 35).
		{ 0.f, 0.f, FVector(32.f, 4.f, 8.f), 35.f, 0.f },
		{ 0.f, 40.f, FVector(26.f, 4.f, 18.f), 75.f, 0.f },
		{ 20.f, 40.f, FVector(24.f, 10.f, 20.f), 75.f, 20.f },
		{ 80.f, 0.f, FVector(28.f, 16.f, 10.f), 20.f, 60.f },
		{ -80.f, 0.f, FVector(28.f, -10.f, 10.f), 20.f, -60.f },
		// Up on the right the pole rises from the right hand at the chest forward across to the left (still 36); up over the
		// left shoulder the head reaches forward and out to the left (still 37); up to the left it stands out aslant.
		{ 50.f, 60.f, FVector(20.f, 10.f, 22.f), 35.f, -35.f },
		{ -50.f, 60.f, FVector(12.f, -10.f, 38.f), 25.f, -35.f },
		{ -20.f, 80.f, FVector(18.f, 0.f, 38.f), 45.f, -90.f },
		// Over the head: upright, or reaching forward from the raised hands, steeply or flat (stills 39-41).
		{ 0.f, 95.f, FVector(14.f, 2.f, 48.f), 80.f, 180.f },
		{ 30.f, 90.f, FVector(26.f, 2.f, 32.f), 55.f, 0.f },
		{ 60.f, 85.f, FVector(16.f, 4.f, 46.f), 20.f, 10.f },
		// Both hands up over the head, the pole lying across it with the head out to the left (still 42).
		{ -70.f, 75.f, FVector(10.f, 0.f, 60.f), 20.f, -80.f },
		// Low: drawn back by the hip on either side, or brought down on the ground ahead.
		{ 80.f, -30.f, FVector(20.f, 20.f, 0.f), -15.f, 150.f },
		{ -80.f, -30.f, FVector(20.f, -16.f, 0.f), -15.f, -150.f },
		{ 0.f, -60.f, FVector(40.f, 2.f, 0.f), -45.f, 0.f },
	};
	// As for the sword: what each pose asks further (pitch, yaw), measured in the game, so the head comes to rest where the pose has it.
	const FVector2D AedirPolearmKeyFix[] =
	{
		FVector2D(0, 13), FVector2D(2, 30), FVector2D(-3, 30), FVector2D(-15, 16), FVector2D(15, 4),
		FVector2D(-15, 11), FVector2D(-14, -3), FVector2D(-11, 0), FVector2D(-10, -15), FVector2D(10, -19),
		FVector2D(-8, -9), FVector2D(-15, 29), FVector2D(-15, 28), FVector2D(11, 1), FVector2D(15, -30),
	};
	static_assert(UE_ARRAY_COUNT(AedirPolearmKeyFix) == UE_ARRAY_COUNT(AedirPolearmKeys), "One correction for each pole key pose.");
	// A pole thrust, as in Half Sword: drawn back the rear hand is behind the hip and the front one at the chest, the pole level
	// at the waist pointing ahead; out, both arms are straight ahead at shoulder height and the pole level from them (asked a
	// little higher than level: the weight of the head takes it down that far).
	// Where the rear hand of a pole weapon is (forward, right, up from the middle of the hips), and how far it moves raised,
	// right up, low, across to the left and out to the right.
	const FVector AedirPoleRearHandRest(18.f, 10.f, -2.f);
	constexpr float AedirPoleRearHandUpFrom = 30.f;
	constexpr float AedirPoleRearHandUpFull = 70.f;
	const FVector AedirPoleRearHandUp(2.f, -2.f, 24.f);
	const FVector AedirPoleRearHandHigh(-6.f, -4.f, 36.f);
	const FVector AedirPoleRearHandLow(4.f, 0.f, -4.f);
	const FVector AedirPoleRearHandAcross(8.f, -10.f, 12.f);
	const FVector AedirPoleRearHandOut(-10.f, 6.f, 0.f);
	static TAutoConsoleVariable<int32> CVarAedirPoleRearHand(TEXT("aedir.PoleRearHand"), 1, TEXT("A pole weapon turns about its rear hand held by the body (1), or both hands go where the key poses have them (0)."));
	const FAedirPolearmKey AedirPolearmThrustBack = { 0.f, 0.f, FVector(14.f, 16.f, 8.f), 30.f, -4.f };
	const FAedirPolearmKey AedirPolearmThrustOut = { 0.f, 0.f, FVector(50.f, 4.f, 34.f), 14.f, 4.f };
}

void UAedirCombatComponent::ComputePolearmPose(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item, FVector& OutHandLocal, FVector& OutDirLocal) const
{
	const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	if (CVarAedirKeyPoses.GetValueOnGameThread() != 0 && bThrustMode)
	{
		// A thrust with a pole: from level by the hip straight out ahead at the shoulders.
		const float Out = FMath::Clamp(Arm.Extension, 0.f, 1.f);
		FVector Middle = FMath::Lerp(AedirPolearmThrustBack.Middle, AedirPolearmThrustOut.Middle, Out);
		FVector Head = FRotator(FMath::Lerp(AedirPolearmThrustBack.HeadPitch, AedirPolearmThrustOut.HeadPitch, Out), FMath::Lerp(AedirPolearmThrustBack.HeadYaw, AedirPolearmThrustOut.HeadYaw, Out) + Arm.PoseAimDeg.X * HandSide * AedirThrustSteerShare, 0.f).Vector();
		if (HandSide < 0.f)
		{
			Middle.Y = -Middle.Y;
			Head.Y = -Head.Y;
		}
		OutDirLocal = Head;
		OutHandLocal = Middle - OutDirLocal * ((GetSecondaryGripLocalCm(Item) - Item->GripLocalCm) * 0.5f);
		return;
	}
	if (CVarAedirKeyPoses.GetValueOnGameThread() != 0 && GetFightShare() > 0.f)
	{
		// The same blend as the sword's poses, by inverse distance in the mouse's travel.
		const FVector2D Aim(Arm.PoseAimDeg.X * HandSide, Arm.PoseAimDeg.Y);
		FVector MiddleSum = FVector::ZeroVector;
		FVector HeadSum = FVector::ZeroVector;
		double WeightSum = 0.0;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(AedirPolearmKeys); ++Index)
		{
			const FAedirPolearmKey& Key = AedirPolearmKeys[Index];
			const double Distance = FVector2D::Distance(Aim, FVector2D(Key.AimX, Key.AimY));
			const FVector Head = FRotator(Key.HeadPitch + AedirFixShare() * AedirPolearmKeyFix[Index].X, Key.HeadYaw + AedirFixShare() * AedirPolearmKeyFix[Index].Y, 0.f).Vector();
			if (Distance < 0.5)
			{
				MiddleSum = Key.Middle;
				HeadSum = Head;
				WeightSum = 1.0;
				break;
			}
			const double Weight = 1.0 / FMath::Pow(Distance, static_cast<double>(AedirKeyPosePower));
			MiddleSum += Key.Middle * Weight;
			HeadSum += Head * Weight;
			WeightSum += Weight;
		}
		FVector Middle = MiddleSum / WeightSum;
		FVector Head = (CVarAedirSteerBlade.GetValueOnGameThread() & 2) != 0
			? AedirBendBlade(AedirPoleSteer(), Aim, UE_ARRAY_COUNT(AedirPolearmKeys), [](int32 Index) { return FVector2D(AedirPolearmKeys[Index].AimX, AedirPolearmKeys[Index].AimY); },
				[](int32 Index) { return FRotator(AedirPolearmKeys[Index].HeadPitch + AedirFixShare() * AedirPolearmKeyFix[Index].X, AedirPolearmKeys[Index].HeadYaw + AedirFixShare() * AedirPolearmKeyFix[Index].Y, 0.f).Vector(); })
			: HeadSum.GetSafeNormal();
		if (Head.IsNearlyZero())
		{
			Head = FVector::UpVector;
		}
		if (CVarAedirPoleRearHand.GetValueOnGameThread() != 0)
		{
			// As in Half Sword the rear hand stays by the body and the pole turns about it: by the hip at rest, low and stood up, up to the
			// chest raised and over the head at the top, across to the other side of the chest when the head goes over there.
			// The hands then always lie along the pole wherever it points, so neither arm is asked for a place it cannot reach.
			const float AimX = static_cast<float>(Aim.X);
			const float AimY = static_cast<float>(Aim.Y);
			// Stood up before the body the rear hand is still by the hip (stills 34, 35); it comes up to the chest only higher.
			const float Up = FMath::SmoothStep(AedirPoleRearHandUpFrom, AedirPoleRearHandUpFull, AimY);
			const float High = FMath::SmoothStep(40.f, 90.f, AimY);
			const float Low = FMath::SmoothStep(0.f, 60.f, -AimY);
			const float Across = FMath::SmoothStep(0.f, 80.f, -AimX);
			const float Out = FMath::SmoothStep(0.f, 80.f, AimX);
			const FVector Rear = AedirPoleRearHandRest + AedirPoleRearHandUp * Up + AedirPoleRearHandHigh * High + AedirPoleRearHandAcross * Across + AedirPoleRearHandOut * Out + AedirPoleRearHandLow * Low;
			Middle = Rear + Head * ((GetSecondaryGripLocalCm(Item) - Item->GripLocalCm) * 0.5f);
		}
		const float Fatigue = Creature->Stats ? Creature->Stats->GetFatigue() : 0.f;
		Middle.Z -= Fatigue * AedirFatigueDroopCm;
		Middle += FVector(Head.X, Head.Y, 0.f).GetSafeNormal() * (AedirKeyPoseReachCm * FMath::Max(FMath::Lerp(FMath::Clamp(Arm.Extension, 0.f, 1.f), 1.f, Arm.PunchBlend) - 0.5f, 0.f) * 2.f);
		if (HandSide < 0.f)
		{
			Middle.Y = -Middle.Y;
			Head.Y = -Head.Y;
		}
		// Out of the fight the pole rests as before; in it the key pose takes over as the stance comes up.
		FVector RestHand;
		FVector RestDir;
		ComputePolearmPoseFromAngles(Hand, Arm, Item, RestHand, RestDir);
		const float Share = CombatSmoothStep01(GetFightShare());
		OutDirLocal = FMath::Lerp(RestDir, Head, Share).GetSafeNormal();
		OutHandLocal = FMath::Lerp(RestHand, Middle - OutDirLocal * ((GetSecondaryGripLocalCm(Item) - Item->GripLocalCm) * 0.5f), Share);
		return;
	}
	ComputePolearmPoseFromAngles(Hand, Arm, Item, OutHandLocal, OutDirLocal);
}

void UAedirCombatComponent::ComputePolearmPoseFromAngles(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item, FVector& OutHandLocal, FVector& OutDirLocal) const
{
	const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float AimY = static_cast<float>(Arm.PoseAimDeg.Y);
	const float Travel = FMath::Clamp(static_cast<float>(Arm.PoseAimDeg.X) / AedirWeaponYawLimit, -1.f, 1.f);
	const float SwingShare = FMath::Abs(Travel);
	const float FightShare = GetFightShare();
	const float RaiseShare = CombatRaiseShare(AimY, AedirWeaponRaiseFullDegrees);
	const float Fatigue = Creature->Stats ? Creature->Stats->GetFatigue() : 0.f;
	const float Droop = Fatigue * AedirFatigueDroopPitch + Item->Weight * 0.5f * AedirWeaponWeightDroopPerKg;

	// The shaft swings around the body from over one shoulder to over the other, flattening as it goes out.
	const float RestPitch = FMath::Lerp(AedirPolearmGuardPitch, AedirPolearmFightPitch, FightShare);
	const float SwingPitch = FMath::Lerp(RestPitch, AedirPolearmSwingPitch, SwingShare) + FMath::Min(AimY, 0.f) * AedirPolearmLowerPitchShare - Droop;
	const float Pitch = FMath::Lerp(SwingPitch, AedirPolearmRaisedPitch, RaiseShare);
	const float SwingYaw = Travel * AedirPolearmSwingYaw - HandSide * AedirPolearmInwardYaw * (1.f - SwingShare);
	const float Yaw = SwingYaw * FMath::Lerp(1.f, AedirPolearmRaisedYawShare, RaiseShare);
	OutDirLocal = FRotator(Pitch, Yaw, 0.0).Vector();

	// The point between the hands goes along around the body on a much shorter way, and the lower hand comes from there, opposite the head of the weapon.
	const float PivotRadians = FMath::DegreesToRadians(Travel * AedirPolearmPivotYaw);
	const float Forward = FMath::Lerp(AedirPolearmPivotForwardCm, AedirPolearmPivotSwingCm, SwingShare) + Arm.PunchBlend * AedirPolearmPivotThrowCm;
	const FVector Swing(
		Forward * FMath::Cos(PivotRadians),
		Forward * FMath::Sin(PivotRadians) + HandSide * AedirPolearmPivotSideCm * (1.f - SwingShare),
		FMath::Lerp(AedirPolearmPivotHeightCm, AedirPolearmPivotFightHeightCm, FightShare) + FMath::Min(AimY, 0.f) * AedirPolearmPivotLowerPerDegree - Fatigue * AedirFatigueDroopCm);
	const FVector Raised(AedirPolearmRaisedForwardCm, HandSide * AedirWeaponRaisedSideTwoHandCm, AedirPolearmRaisedHeightCm);
	OutHandLocal = FMath::Lerp(Swing, Raised, RaiseShare) - OutDirLocal * ((GetSecondaryGripLocalCm(Item) - Item->GripLocalCm) * 0.5f);
}

FVector UAedirCombatComponent::ComputeCarriedDir(EAedirHand Hand) const
{
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const float Length = Item ? Item->GetWeaponLength() : 0.f;
	// Out of the fight stance a weapon is not pointed at anyone. A pole stands upright beside the body, head up; a blade in
	// both hands lies aslant before the hips, point low and out to the side of the carrying hand; one in a single hand hangs
	// point down and a little out. A long one is kept just off the ground.
	const float Side = Hand == EAedirHand::Right ? 1.f : -1.f;
	float RestPitch = bTwoHandGrip ? AedirRestTwoHandPitch : AedirRestOneHandPitch;
	float RestYaw = Side * (bTwoHandGrip ? AedirRestTwoHandOutYaw : AedirRestOneHandOutYaw);
	if (bTwoHandGrip)
	{
		// The arms and the second hand turn the blade back towards the front: the pose asks this much further round.
		RestYaw += Side * AedirRestTwoHandFixYaw;
	}
	if (IsPolearm(Item))
	{
		RestPitch = AedirRestPolePitch;
		RestYaw = Side * AedirRestPoleOutYaw;
		// Walking, a pole is carried low and level, the head ahead (still 33); standing it is set upright (still 31).
		const float Walking = FMath::SmoothStep(AedirCarryPoleWalkFromSpeed, AedirCarryPoleWalkFullSpeed, static_cast<float>(Creature->GetVelocity().Size2D()));
		RestPitch = FMath::Lerp(RestPitch, AedirCarryPoleWalkingPitch, Walking);
		RestYaw = FMath::Lerp(RestYaw, -Side * AedirCarryPoleWalkingInYaw, Walking);
	}
	else if (Item && Item->IsHafted() && Length < AedirCarryHaftedMaxCm)
	{
		// An axe or a mace rests level by the hip, its head across before the body (still 32).
		RestPitch = AedirCarryHaftedPitch;
		RestYaw = -Side * AedirCarryHaftedInYaw;
	}
	else if (Length > KINDA_SMALL_NUMBER)
	{
		const float GroundPitch = -FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(AedirRestHandHeightCm / Length, 0.f, 1.f)));
		RestPitch = FMath::Max(RestPitch, GroundPitch);
		// The ground is kept from where the blade comes to rest, not from how far round the pose asks.
		RestPitch += bTwoHandGrip ? AedirRestTwoHandFixPitch : 0.f;
	}
	const FVector Carried = FRotator(RestPitch, Creature->GetActorRotation().Yaw + RestYaw, 0.0).Vector();
	// Walking and running the carrying arm swings, and a blade held at one angle to the world would bend the wrist over at
	// each end of the swing: on the move the blade goes partly along with the forearm, so the wrist stays near straight.
	const USkeletalMeshComponent* Body = Creature->GetMesh();
	const float Moving = FMath::SmoothStep(AedirCarryAimFadeFromSpeed, AedirCarryAimFadeFullSpeed, static_cast<float>(Creature->GetVelocity().Size2D()));
	// A pole is carried level and does not go along with the forearm.
	if (Body && Moving > 0.f && !IsPolearm(Item))
	{
		const TCHAR* Suffix = Hand == EAedirHand::Left ? TEXT("_l") : TEXT("_r");
		const FVector Forearm = (Body->GetBoneLocation(FName(*FString::Printf(TEXT("hand%s"), Suffix))) - Body->GetBoneLocation(FName(*FString::Printf(TEXT("lowerarm%s"), Suffix)))).GetSafeNormal();
		const FVector Along = (Carried + Forearm * (Moving * AedirCarryForearmShare)).GetSafeNormal();
		if (!Along.IsNearlyZero())
		{
			return Along;
		}
	}
	return Carried;
}

float UAedirCombatComponent::GetHalfSwordForwardDegrees(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	// The mouse towards the side of the carrying hand swings the point round to the enemy; the other way it goes back past the far shoulder. Mouse down also brings it forward.
	const float SwingDegrees = static_cast<float>(Arm.PoseAimDeg.X) * (Hand == EAedirHand::Right ? AedirHalfSwordSwingShare : -AedirHalfSwordSwingShare);
	const float DownDegrees = FMath::Max(-static_cast<float>(Arm.PoseAimDeg.Y), 0.f);
	return FMath::Clamp(AedirHalfSwordRestForward + SwingDegrees + DownDegrees * AedirHalfSwordForwardPerDownDegree, AedirHalfSwordMinForward, AedirHalfSwordMaxForward);
}

FVector UAedirCombatComponent::ComputeHalfSwordDir(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	// The blade lies across the chest towards the second hand and turns around the body like a door.
	const float SecondSide = Hand == EAedirHand::Right ? -1.f : 1.f;
	const float ForwardDegrees = GetHalfSwordForwardDegrees(Hand, Arm);
	const float ForwardRadians = FMath::DegreesToRadians(ForwardDegrees);
	const float RaisedShare = FMath::Clamp(static_cast<float>(Arm.PoseAimDeg.Y) / AedirHalfSwordRaisedPitch, 0.f, 1.f);
	const float RiseRadians = FMath::DegreesToRadians(AedirHalfSwordRestRise + FMath::Max(ForwardDegrees - AedirHalfSwordRestForward, 0.f) * AedirHalfSwordRisePerForward + FMath::Max(AedirHalfSwordRestForward - ForwardDegrees, 0.f) * AedirHalfSwordRisePerBack + RaisedShare * AedirHalfSwordRaisedRise);
	const FVector Level = Creature->GetActorRightVector() * (SecondSide * FMath::Cos(ForwardRadians)) + Creature->GetActorForwardVector() * FMath::Sin(ForwardRadians);
	return Level * FMath::Cos(RiseRadians) + FVector::UpVector * FMath::Sin(RiseRadians);
}

FVector UAedirCombatComponent::ComputeHalfSwordHand(EAedirHand Hand, const FAedirArmDynamics& Arm, const AAedirItemActor* Item) const
{
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const float AimY = static_cast<float>(Arm.PoseAimDeg.Y);
	const float RaisedShare = FMath::Clamp(AimY / AedirHalfSwordRaisedPitch, 0.f, 1.f);
	const float Height = AedirHalfSwordCenterHeightCm + AimY * (AimY > 0.f ? AedirHalfSwordRaisePerDegree : AedirHalfSwordLowerPerDegree);
	// The middle of the weapon turns around the body with the blade, a little less far so the far arm still reaches it.
	const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float ArcRadians = FMath::DegreesToRadians((GetHalfSwordForwardDegrees(Hand, Arm) - AedirHalfSwordRestForward) * AedirHalfSwordArcShare);
	float Radius = FMath::Lerp(FMath::Lerp(AedirHalfSwordCenterForwardCm, AedirHalfSwordArcEndCm, FMath::Abs(FMath::Sin(ArcRadians))), AedirHalfSwordRaisedForwardCm, RaisedShare);
	if (bThrustMode)
	{
		Radius += (FMath::Clamp(Arm.Extension, 0.f, 1.f) - 0.5f) * AedirHalfSwordThrustCm;
	}
	const FTransform& Body = Creature->GetActorTransform();
	const FVector CenterLocal = FVector(Radius * FMath::Cos(ArcRadians), HandSide * Radius * FMath::Sin(ArcRadians), Height) * Scale;

	// The carrying hand is half the distance between the hands below the middle, the other one the same distance above it.
	const float HandsApartCm = GetSecondaryGripLocalCm(Item) - (Item->GripLocalCm + Item->HeldGripShiftCm);
	FVector HandLocal = CenterLocal - Body.InverseTransformVectorNoScale(ComputeWeaponTargetDir(Hand, Arm)) * (HandsApartCm * 0.5f * Scale);

	// It would come in against the ribs as the point goes forward, and hold the whole turn back, so it eases out to a distance from the body.
	const float FromBody = static_cast<float>(HandLocal.Size2D());
	const float Clear = AedirHalfSwordBodyClearCm * Scale;
	const float Soft = AedirHalfSwordBodyClearSoftCm * Scale;
	const float Kept = (FromBody + Clear + FMath::Sqrt(FMath::Square(FromBody - Clear) + Soft * Soft)) * 0.5f;
	const FVector2D Outward = FVector2D(HandLocal.X, HandLocal.Y).GetSafeNormal();
	HandLocal.X = Outward.IsNearlyZero() ? Kept : Outward.X * Kept;
	HandLocal.Y = Outward.Y * Kept;
	return Body.TransformPositionNoScale(HandLocal);
}

FVector UAedirCombatComponent::ComputeStanceHandLocal(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	const FVector2D Aim = Arm.PoseAimDeg;
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float FightShare = GetFightShare();

	// Held in both hands but not raised to fight, the weapon is carried low before the hips, the hands together there; it
	// comes up into the stance as the guard is raised.
	const float RestShare = bTwoHandGrip ? 1.f - FightShare : 0.f;
	const FVector Resting(AedirRestTwoHandForwardCm, HandSide * AedirRestTwoHandSideCm, AedirRestTwoHandHeightCm);

	if (bTwoHandGrip && IsPolearm(Item))
	{
		FVector PolearmHand;
		FVector PolearmDir;
		ComputePolearmPose(Hand, Arm, Item, PolearmHand, PolearmDir);
		return FMath::Lerp(PolearmHand, Resting + FVector(0.f, HandSide * AedirRestPoleSideCm, AedirRestPoleRaiseCm), RestShare);
	}

	if (UsesHandLedSwing(Hand))
	{
		return FMath::Lerp(ComputeHandLedHandLocal(Hand, Arm), Resting, RestShare);
	}

	// Where the hand is with the mouse in the middle.
	FVector Rest;
	if (bTwoHandGrip)
	{
		Rest = FMath::Lerp(AedirTwoHandRest, AedirTwoHandFight, FightShare);
	}
	else
	{
		const float RestPitch = FMath::DegreesToRadians(FMath::Lerp(AedirWeaponHandPitch, AedirWeaponFightHandPitch, FightShare));
		const float ChestHeight = AedirWeaponChestHeightCm - (Item && Item->bTwoHanded ? AedirOneHandedDroopCm : 0.f);
		Rest = FVector(AedirWeaponHandReachCm * FMath::Cos(RestPitch), HandSide * AedirWeaponChestSideCm, ChestHeight + AedirWeaponHandReachCm * FMath::Sin(RestPitch));
	}
	Rest.X += Arm.PunchBlend * AedirSwingThrowCm;
	Rest.Z += FMath::Min(static_cast<float>(Aim.Y), 0.f) * AedirWeaponLowerHandPerDegree - (Creature->Stats ? Creature->Stats->GetFatigue() * AedirFatigueDroopCm : 0.f);

	// One smooth curve through the poses of the swing, so the hand keeps moving as long as the arm does.
	const FVector SwingHand = CombatSwingSpline<FVector>(FMath::Clamp(static_cast<float>(Aim.X) / AedirWeaponYawLimit, -1.f, 1.f), [this, Hand, &Rest](float Travel) { return ComputeSwingHandKey(Hand, Rest, Travel); });

	const float RaiseShare = CombatRaiseShare(static_cast<float>(Aim.Y), AedirWeaponRaiseFullDegrees);
	const FVector Raised = FRotator(0.0, Aim.X * AedirWeaponRaisedYawShare, 0.0).RotateVector(FVector(AedirWeaponRaisedForwardCm, HandSide * (bTwoHandGrip ? AedirWeaponRaisedSideTwoHandCm : AedirWeaponRaisedSideCm), AedirWeaponRaisedHeightCm));
	return FMath::Lerp(SwingHand, Raised, RaiseShare);
}

FVector UAedirCombatComponent::ComputeSwingHandKey(EAedirHand Hand, const FVector& Rest, float Travel) const
{
	// The hand goes out around the body on a wide arc to the side, then back and up beside the shoulder.
	const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float SwingSign = FMath::Sign(Travel);
	const float SwingTravel = FMath::Abs(Travel);
	const float MidShare = CombatSmoothStep01(SwingTravel / AedirWeaponOpenStart);
	const float EndShare = CombatSmoothStep01((SwingTravel - AedirWeaponOpenStart) / (1.f - AedirWeaponOpenStart));
	const bool bAcrossBody = !bTwoHandGrip && SwingSign * HandSide < 0.f;
	const float MidRadius = bTwoHandGrip || bAcrossBody ? AedirSwingMidRadiusTwoHandCm : AedirSwingMidRadiusCm;
	const float Radius = FMath::Lerp(FMath::Lerp(static_cast<float>(Rest.X), MidRadius, MidShare), AedirSwingEndRadiusCm, EndShare);
	const float YawRadians = FMath::DegreesToRadians(FMath::Lerp(AedirSwingMidYaw * MidShare, AedirSwingEndYaw, EndShare));
	return FVector(
		Radius * FMath::Cos(YawRadians) + (bAcrossBody ? AedirSwingAcrossForwardCm * EndShare : 0.f),
		SwingSign * Radius * FMath::Sin(YawRadians) + Rest.Y * (1.f - MidShare),
		FMath::Lerp(FMath::Lerp(static_cast<float>(Rest.Z), AedirSwingMidHeightCm, MidShare), AedirSwingEndHeightCm, EndShare));
}

bool UAedirCombatComponent::IsPolearm(const AAedirItemActor* Item)
{
	return Item && Item->bPolearm;
}

bool UAedirCombatComponent::GetElbowHint(EAedirHand Hand, FVector& OutLocal, float& OutAlpha) const
{
	const EAedirHand AimHand = IsSecondaryGripHand(Hand) && IsGripHeld() ? GetGripHand() : Hand;
	const FAedirArmDynamics& Arm = GetArm(AimHand);
	const float Side = Hand == EAedirHand::Right ? 1.f : -1.f;

	// A fist comes up along the ribs with the elbow low, out only for a hook.
	if (!GetHeldItem(Hand) && IsGuardActive(Hand) && !Arm.bScriptedControl)
	{
		const float Outward = FMath::Clamp(static_cast<float>(Arm.AimOffsetDeg.X) * Side / AedirArmOutwardYawLimit, 0.f, 1.f);
		OutLocal = FMath::Lerp(FVector(-0.2f, Side * 0.35f, -0.95f), FVector(-0.4f, Side * 0.8f, -0.45f), Outward).GetSafeNormal();
		OutAlpha = 1.f;
		return true;
	}

	if (!IsWeaponStance(AimHand) || Arm.bScriptedControl)
	{
		return false;
	}

	// On a long shaft both elbows stay low and close, the lower one drawn back past the waist.
	if (bTwoHandGrip && IsPolearm(GetHeldItem(AimHand)) && !bThrustMode)
	{
		const FVector Low = Hand == AimHand ? FVector(-0.75f, Side * 0.5f, -0.45f) : FVector(-0.1f, Side * 0.65f, -0.75f);
		OutLocal = FMath::Lerp(Low, FVector(0.25f, Side * 0.85f, -0.1f), CombatRaiseShare(static_cast<float>(Arm.PoseAimDeg.Y), AedirWeaponRaiseFullDegrees)).GetSafeNormal();
		OutAlpha = 1.f;
		return true;
	}

	const float WindShare = CombatSmoothStep01((FMath::Abs(static_cast<float>(Arm.PoseAimDeg.X)) / AedirWeaponYawLimit - AedirWeaponOpenStart) / (1.f - AedirWeaponOpenStart));
	// Wound up to the far side across the body, the elbow comes forward and down in front of the chest: pointing it out to its
	// own side there would wring the arm round at the shoulder.
	const bool bAcrossBody = !bTwoHandGrip && static_cast<float>(Arm.PoseAimDeg.X) * Side < 0.f;
	// As filmed in Half Sword: in the guard the carrying arm's elbow stands out to its side about as high as the shoulder,
	// the forearm up before it, so the blade can lie back over the other shoulder; it drops only with the hands low.
	const FVector WoundUp = bAcrossBody ? FVector(0.6f, Side * 0.15f, -0.6f) : FVector(0.1f, Side * 0.6f, -0.75f);
	const FVector Guard = FMath::Lerp(FVector(-0.3f, Side * 0.45f, -0.85f), FVector(-0.1f, Side * 0.95f, -0.15f), FMath::SmoothStep(-60.f, -10.f, static_cast<float>(Arm.PoseAimDeg.Y)));
	FVector Hint = FMath::Lerp(Guard, WoundUp, WindShare);
	Hint = FMath::Lerp(Hint, FVector(0.35f, Side * 0.8f, 0.f), CombatRaiseShare(static_cast<float>(Arm.PoseAimDeg.Y) - AedirElbowRaiseFromDegrees, AedirWeaponRaiseFullDegrees - AedirElbowRaiseFromDegrees));
	Hint = FMath::Lerp(Hint, FVector(-0.25f, Side * 0.6f, -0.75f), CombatSmoothStep01(HalfSwordAlpha));
	if (bThrustMode)
	{
		Hint = FVector(-0.85f, Side * 0.25f, -0.45f);
	}
	OutLocal = Hint.GetSafeNormal();
	OutAlpha = 1.f;
	return true;
}

float UAedirCombatComponent::GetWristFirmShare(EAedirHand Hand) const
{
	// In the half-sword the blade lies further along the forearm of the carrying hand as it comes round to the front.
	return IsWeaponStance(Hand) && !bThrustMode && !(bTwoHandGrip && IsPolearm(GetHeldItem(Hand))) ? GetFightShare() * (1.f - AedirHalfSwordWristLoose * GetHalfSwordShare()) : 0.f;
}

bool UAedirCombatComponent::IsSteeringWeapon() const
{
	// Only a held button steers the weapon; carried in both hands with no button down, the mouse turns the view as ever.
	return (IsGuardActive(EAedirHand::Left) && GetHeldItem(EAedirHand::Left)) || (IsGuardActive(EAedirHand::Right) && GetHeldItem(EAedirHand::Right));
}

float UAedirCombatComponent::GetHeldOutShare(EAedirHand Hand) const
{
	const EAedirHand AimHand = IsSecondaryGripHand(Hand) && IsGripHeld() ? GetGripHand() : Hand;
	if (!GetHeldItem(AimHand) || !IsWeaponStance(AimHand))
	{
		return 0.f;
	}
	const FAedirArmDynamics& Arm = GetArm(AimHand);
	const float Out = FMath::Lerp(FMath::Clamp(Arm.Extension, 0.f, 1.f), 1.f, Arm.PunchBlend);
	return FMath::Clamp((Out - AedirKeyPoseLevelFrom) / (1.f - AedirKeyPoseLevelFrom), 0.f, 1.f);
}

float UAedirCombatComponent::GetArmLedShare(EAedirHand Hand) const
{
	// A blade swung in one hand, or by the carrying hand of two, is pointed by the arm. A thrust lays it along the forearm
	// and a long shaft is steered by both hands, so those keep their own wrists.
	const AAedirItemActor* Item = GetHeldItem(Hand);
	if (!Item || !IsWeaponStance(Hand) || IsSecondaryGripHand(Hand) || (bThrustMode && !UsesHandLedSwing(Hand)) || (bTwoHandGrip && IsPolearm(Item)) || GetArm(Hand).bScriptedControl)
	{
		return 0.f;
	}
	// Where the mouse leads the hand, the hand is already where it should be and the wrist points the blade: turning the
	// arm about the blade as well would move the hand off its place and point the blade somewhere else.
	if (UsesHandLedSwing(Hand) && CVarAedirArmLedWithHand.GetValueOnGameThread() == 0)
	{
		return 0.f;
	}
	return GetFightShare() * (1.f - GetHalfSwordShare());
}

float UAedirCombatComponent::GetHangWristDegrees(EAedirHand Hand) const
{
	const FVector Carried = ComputeCarriedDir(Hand);
	return 90.f - FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(-Carried.Z), -1.f, 1.f)));
}

void UAedirCombatComponent::UpdatePoseAim(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime, float StrengthFactor, float WeaponWeight)
{
	const UAedirStatsComponent* Stats = Creature->Stats.Get();
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const float Load = WeaponWeight * (Item && Item->bTwoHanded && !bTwoHandGrip ? AedirOneHandedStrainMass : 1.f) * (bTwoHandGrip ? 0.5f : 1.f);
	const float Tired = 1.f - (Stats ? Stats->GetFatigue() : 0.f) * AedirFatigueSpeedLoss;
	const float Power = (StrengthFactor / AedirPoseStrengthReference) * Tired / (1.f + Load * AedirPoseSpeedMassShare);
	const float MaxSpeed = AedirPoseMaxSpeed * Power;
	const float MaxAccel = AedirPoseMaxAccel * Power;
	const float Frequency = AedirPoseFrequency / FMath::Sqrt(1.f + Load * AedirPoseSpeedMassShare);
	const float DampingRatio = FMath::Clamp(AedirPoseDampingLight - Load * AedirPoseDampingPerKg, AedirPoseDampingHeavy, AedirPoseDampingLight);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(DeltaTime / AedirPoseSubstep));
	const float StepSeconds = DeltaTime / Steps;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		FVector2D Push = (Arm.AimOffsetDeg - Arm.PoseAimDeg) * (Frequency * Frequency) - Arm.PoseAimSpeed * (2.f * DampingRatio * Frequency);
		const double PushSize = Push.Size();
		if (PushSize > MaxAccel)
		{
			Push *= MaxAccel / PushSize;
		}
		Arm.PoseAimSpeed += Push * StepSeconds;
		const double Speed = Arm.PoseAimSpeed.Size();
		if (Speed > MaxSpeed)
		{
			Arm.PoseAimSpeed *= MaxSpeed / Speed;
		}
		Arm.PoseAimDeg += Arm.PoseAimSpeed * StepSeconds;
	}

	// Throwing a weight around tires the arm and builds it.
	const bool bSwinging = Item && !IsSecondaryGripHand(Hand) && (IsWeaponStance(Hand) || (IsObjectGrip() && Hand == GetGripHand()));
	const float Speed = static_cast<float>(Arm.PoseAimSpeed.Size());
	if (IsAuthoritative() && Creature->Stats && bSwinging && Speed > AedirSwingEffortMinSpeed)
	{
		const float Travel = Speed * DeltaTime;
		Creature->Stats->ConsumeStaminaEffort(FMath::Min((Travel - AedirSwingEffortMinSpeed * DeltaTime) * AedirSwingStaminaPerTravel * (1.f + Load * AedirSwingStaminaMassShare), Creature->Stats->GetStamina()), false);
		Creature->Stats->AddStrengthExperience(Travel * AedirSwingStrengthPerTravel * (1.f + Load * AedirSwingStrengthMassShare));
	}
}

FVector UAedirCombatComponent::ComputeObjectCenter(const FAedirArmDynamics& Arm, const AAedirItemActor* Item) const
{
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const float Distance = Item->GetHoldRadiusCm() + FMath::Lerp(AedirObjectBodyGapCm, AedirObjectThrowGapCm, Arm.PunchBlend) * Scale;
	const FVector Direction = FRotator(FMath::Min(AedirObjectRestPitch + Arm.AimOffsetDeg.Y, AedirObjectMaxPitch), Creature->GetActorRotation().Yaw + Arm.AimOffsetDeg.X, 0.0).Vector();
	return Creature->GetActorTransform().TransformPositionNoScale(FVector(0.f, 0.f, AedirObjectChestHeightCm * Scale)) + Direction * Distance;
}

void UAedirCombatComponent::UpdateWeaponDir(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime, float StrengthFactor, float WeaponWeight)
{
	FVector Target = IsWeaponStance(Hand) ? ComputeWeaponTargetDir(Hand, Arm) : ComputeCarriedDir(Hand);
	// Where the blade is wanted is already outside the own body: wanted inside it, the blade would be pulled in by its
	// weight and pushed back out every frame, and shake between the two.
	Target = ClearDirOfOwnBody(Hand, Arm.HandWorld, Target);
	// Nor is it wanted in the ground: lowered there it would be stopped by the ground and drop again, frame after frame.
	if (const UCapsuleComponent* Capsule = Creature->GetCapsuleComponent(); Capsule && IsWeaponStance(Hand))
	{
		const double GroundZ = Creature->GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight() + AedirBladeAboveGroundCm;
		const double Length = GetEffectiveWeaponLength(Hand) * Creature->GetActorScale3D().X;
		const double Drop = Arm.HandWorld.Z - GroundZ;
		if (Length > KINDA_SMALL_NUMBER && Arm.HandWorld.Z + Target.Z * Length < GroundZ)
		{
			const double MinZ = FMath::Clamp(-Drop / Length, -1.0, 1.0);
			const FVector Flat = FVector(Target.X, Target.Y, 0.0).GetSafeNormal();
			if (!Flat.IsNearlyZero())
			{
				Target = Flat * FMath::Sqrt(FMath::Max(1.0 - MinZ * MinZ, 0.0)) + FVector::UpVector * MinZ;
			}
		}
	}
	if (const UAedirInteractionComponent* Interaction = Creature->Interaction.Get())
	{
		// The wrist turns the item towards how it hangs on the belt, and up for the other hand to take it.
		FVector HolsterDir;
		float HolsterShare = 0.f;
		if (Interaction->GetHolsterAim(Hand, HolsterDir, HolsterShare))
		{
			Target = FMath::Lerp(Target, HolsterDir, HolsterShare).GetSafeNormal();
		}
		else if (Interaction->IsPassingHeld(Hand))
		{
			Target = FRotator(AedirWeaponFightPitch, Creature->GetActorRotation().Yaw, 0.0).Vector();
		}
	}

	// In a fight the arm points the blade and the wrist does not give: the weight of the weapon is already in how slowly
	// the arm comes round, so the blade goes where the arm takes it and nowhere else.
	// The mouse moving the hand, the blade's own weight carries it: it trails a quick move and swings on past the end of it.
	if (Arm.WeaponDir.IsNearlyZero() || (GetArmLedShare(Hand) > 0.f && !(IsWeaponStance(Hand) && UsesHandLedSwing(Hand))))
	{
		Arm.WeaponDir = Target;
		Arm.WeaponDirSpeed = FVector::ZeroVector;
		return;
	}

	// A heavy blade takes its time to come around, and far more so in one hand if it was made for two.
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const float Strain = Item && Item->bTwoHanded && !bTwoHandGrip ? AedirOneHandedStrainMass : 1.f;
	// A mace or a hammer carries its weight in the head, far out from the hand: it comes round slower than a blade of the same
	// weight, and once going it swings on further past where the arm stops.
	const bool bHeadHeavy = Item && Item->GetDamageType() == EAedirDamageType::Blunt && !IsPolearm(Item) && Item->GetWeaponLength() > AedirHeadHeavyMinLengthCm;
	const float CarriedKg = WeaponWeight * Strain * (bTwoHandGrip ? 0.5f : 1.f) * (bHeadHeavy ? AedirHeadHeavyTurnMass : 1.f);
	const float Rate = AedirWeaponTurnRate * StrengthFactor / (1.f + CarriedKg * AedirWeaponTurnMassShare);
	const float Frequency = Rate * AedirWeaponTurnFrequencyShare;
	const float DampingRatio = FMath::Clamp(AedirWeaponTurnDampingLight - CarriedKg * AedirWeaponTurnDampingPerKg, AedirWeaponTurnDampingHeavy, AedirWeaponTurnDampingLight) * (bHeadHeavy ? AedirHeadHeavyDamping : 1.f);
	const float MaxTurn = FMath::DegreesToRadians(AedirWeaponMaxTurnDegrees) * StrengthFactor / AedirPoseStrengthReference / (1.f + WeaponWeight * AedirWeaponMaxTurnMassShare);

	// The arm brings the handle round and the weight of the head follows through the wrist: it falls behind on the way and swings on a little past the end.
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(DeltaTime / AedirWeaponTurnSubstep));
	const float StepSeconds = DeltaTime / Steps;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		const FVector Pull = Target - Arm.WeaponDir;
		Arm.WeaponDirSpeed += (Pull * (Frequency * Frequency) - Arm.WeaponDirSpeed * (2.f * DampingRatio * Frequency)) * StepSeconds;
		Arm.WeaponDirSpeed = FVector::VectorPlaneProject(Arm.WeaponDirSpeed, Arm.WeaponDir).GetClampedToMaxSize(MaxTurn);
		const FVector Next = (Arm.WeaponDir + Arm.WeaponDirSpeed * StepSeconds).GetSafeNormal();
		if (!Next.IsNearlyZero())
		{
			Arm.WeaponDir = Next;
		}
	}
}

bool UAedirCombatComponent::IsLeadFootRight() const
{
	return bLeadFootRight;
}

void UAedirCombatComponent::UpdateLeadFoot()
{
	// The foot opposite the weapon leads: with the blade on the right the left foot is forward, with it on the left the
	// right one. Which side the blade is on is where the hands carrying it are; it changes over only once the hands are
	// clearly across, so the feet do not shuffle while the weapon passes the middle.
	// With the fists (or a blade swung as one) up, the foot on the other side from where the mouse is drawn goes forward.
	if (const UAedirFistArms* Fists = Creature->FindComponentByClass<UAedirFistArms>(); Fists && FMath::Max(Fists->GetRaised(EAedirHand::Left), Fists->GetRaised(EAedirHand::Right)) > 0.f)
	{
		const float Across = static_cast<float>(Fists->GetMouseAim().X);
		int32 Side = Across > Fists->LeadFootSwitchAcross ? 1 : Across < -Fists->LeadFootSwitchAcross ? -1 : 0;
		// The body turned to a side draws that side's foot back, wherever the mouse is.
		const float Turned = Fists->GetWaistYaw();
		if (FMath::Abs(Turned) > Fists->LeadFootWaistDegrees)
		{
			Side = Turned > 0.f ? 1 : -1;
		}
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (Side != LeadSwitchSide)
		{
			LeadSwitchSide = Side;
			LeadSwitchSince = Now;
		}
		if (Side != 0 && Now - LeadSwitchSince >= Fists->LeadFootSwitchHoldSeconds)
		{
			bLeadFootRight = Side < 0;
		}
		return;
	}
	const EAedirHand Carrying = GetGripHand();
	if (!GetHeldItem(Carrying))
	{
		const EAedirHand Other = Carrying == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left;
		if (!GetHeldItem(Other))
		{
			return;
		}
		bLeadFootRight = Other == EAedirHand::Left;
		return;
	}
	const FAedirArmDynamics& Arm = GetArm(Carrying);
	const FVector Local = Creature->GetActorTransform().InverseTransformPosition(Arm.HandWorld + Arm.WeaponDir * AedirLeadFootBladeReachCm);
	// The body turned to a side draws that side's foot back, wherever the blade is.
	if (const float Turned = GetSwingTwistDegrees(); FMath::Abs(Turned) > LeadFootTurnDegrees)
	{
		bLeadFootRight = Turned < 0.f;
		return;
	}
	if (Local.Y > AedirLeadFootSwitchCm)
	{
		bLeadFootRight = false;
	}
	else if (Local.Y < -AedirLeadFootSwitchCm)
	{
		bLeadFootRight = true;
	}
}

float UAedirCombatComponent::GetStrengthBlowScale() const
{
	const UAedirStatsComponent* Stats = Creature ? Creature->Stats.Get() : nullptr;
	if (!Stats)
	{
		return 1.f;
	}
	const float Range = FMath::Max(Stats->StrengthMax - Stats->StrengthMin, 1.f);
	const float Usual = FMath::Clamp((10.f - Stats->StrengthMin) / Range, 0.f, 1.f);
	// Never below a share of the usual weight, however weak.
	return FMath::Max(1.f + StrengthBlowGain * (Stats->GetStrengthShare() - Usual) / FMath::Max(1.f - Usual, 0.01f), 0.4f);
}

float UAedirCombatComponent::ComputeImpactEnergy(float MassKg, float SpeedCmPerSec)
{
	const float SpeedMetersPerSecond = FMath::Max(SpeedCmPerSec, 0.f) / 100.f;
	return 0.5f * FMath::Max(MassKg, 0.f) * SpeedMetersPerSecond * SpeedMetersPerSecond;
}

EAedirBodyZone UAedirCombatComponent::ClassifyBodyZone(FName BoneName)
{
	static const TCHAR* const HeadTokens[] = { TEXT("head"), TEXT("neck") };
	static const TCHAR* const TorsoTokens[] = { TEXT("spine"), TEXT("pelvis"), TEXT("clavicle") };
	static const TCHAR* const ArmTokens[] = { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand"), TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
	static const TCHAR* const LegTokens[] = { TEXT("thigh"), TEXT("calf"), TEXT("foot"), TEXT("ball") };

	const FString Bone = BoneName.ToString();
	if (CombatBoneNameContainsAny(Bone, HeadTokens, UE_ARRAY_COUNT(HeadTokens)))
	{
		return EAedirBodyZone::Head;
	}

	if (CombatBoneNameContainsAny(Bone, TorsoTokens, UE_ARRAY_COUNT(TorsoTokens)))
	{
		return EAedirBodyZone::Torso;
	}

	if (CombatBoneNameContainsAny(Bone, ArmTokens, UE_ARRAY_COUNT(ArmTokens)))
	{
		return EAedirBodyZone::Arm;
	}

	if (CombatBoneNameContainsAny(Bone, LegTokens, UE_ARRAY_COUNT(LegTokens)))
	{
		return EAedirBodyZone::Leg;
	}

	return EAedirBodyZone::Torso;
}

float UAedirCombatComponent::GetZoneDamageMultiplier(EAedirBodyZone Zone)
{
	switch (Zone)
	{
	case EAedirBodyZone::Head:
		return 2.f;
	case EAedirBodyZone::Arm:
		return 0.6f;
	case EAedirBodyZone::Leg:
		return 0.7f;
	case EAedirBodyZone::Torso:
	default:
		return 1.f;
	}
}

float UAedirCombatComponent::ComputeDamageTypeFactor(EAedirDamageType Type, float AxialAlignment)
{
	switch (Type)
	{
	case EAedirDamageType::Slash:
		return 1.2f;
	case EAedirDamageType::Pierce:
		return AxialAlignment >= 0.7f ? 1.5f : 0.25f;
	case EAedirDamageType::Blunt:
	default:
		return 0.9f;
	}
}

bool UAedirCombatComponent::GetBoneLimb(FName BoneName, EAedirLimb& OutLimb)
{
	const EAedirBodyZone Zone = ClassifyBodyZone(BoneName);
	if (Zone != EAedirBodyZone::Arm && Zone != EAedirBodyZone::Leg)
	{
		return false;
	}

	const FString Bone = BoneName.ToString();
	const bool bLeft = Bone.EndsWith(TEXT("_l"), ESearchCase::IgnoreCase);
	const bool bRight = Bone.EndsWith(TEXT("_r"), ESearchCase::IgnoreCase);
	if (!bLeft && !bRight)
	{
		return false;
	}

	if (Zone == EAedirBodyZone::Arm)
	{
		OutLimb = bLeft ? EAedirLimb::LeftArm : EAedirLimb::RightArm;
	}
	else
	{
		OutLimb = bLeft ? EAedirLimb::LeftLeg : EAedirLimb::RightLeg;
	}

	return true;
}

bool UAedirCombatComponent::IsAuthoritative() const
{
	return Creature && Creature->HasAuthority();
}

bool UAedirCombatComponent::IsAutonomousProxy() const
{
	return Creature && !Creature->HasAuthority() && Creature->IsLocallyControlled();
}

bool UAedirCombatComponent::IsSimulatedProxy() const
{
	return Creature && !Creature->HasAuthority() && !Creature->IsLocallyControlled();
}

int32 UAedirCombatComponent::HandIndex(EAedirHand Hand)
{
	return static_cast<int32>(Hand);
}

FAedirSwingState& UAedirCombatComponent::GetSwingState(EAedirHand Hand)
{
	return Hand == EAedirHand::Left ? LeftSwing : RightSwing;
}

const FAedirSwingState& UAedirCombatComponent::GetSwingState(EAedirHand Hand) const
{
	return Hand == EAedirHand::Left ? LeftSwing : RightSwing;
}

FAedirArmDynamics& UAedirCombatComponent::GetArm(EAedirHand Hand)
{
	return Arms[HandIndex(Hand)];
}

const FAedirArmDynamics& UAedirCombatComponent::GetArm(EAedirHand Hand) const
{
	return Arms[HandIndex(Hand)];
}

FAedirArmNetState& UAedirCombatComponent::GetArmNet(EAedirHand Hand)
{
	return Hand == EAedirHand::Left ? LeftArmNet : RightArmNet;
}

const FAedirArmNetState& UAedirCombatComponent::GetArmNet(EAedirHand Hand) const
{
	return Hand == EAedirHand::Left ? LeftArmNet : RightArmNet;
}

AAedirItemActor* UAedirCombatComponent::GetHeldItem(EAedirHand Hand) const
{
	return Creature && Creature->Interaction ? Creature->Interaction->GetHeldItem(Hand) : nullptr;
}

EAedirLimb UAedirCombatComponent::GetArmLimb(EAedirHand Hand) const
{
	return Hand == EAedirHand::Left ? EAedirLimb::LeftArm : EAedirLimb::RightArm;
}

void UAedirCombatComponent::SetGuardInternal(EAedirHand Hand, bool bActive)
{
	if (!Creature)
	{
		return;
	}

	bool& GuardFlag = Hand == EAedirHand::Left ? bLeftGuard : bRightGuard;
	const bool bWasActive = GuardFlag;
	GuardFlag = bActive;

	if (bActive && !bWasActive)
	{
		SetGuardRestAim(Hand);
	}

	// Keeps the movement fight stance flag in step on the server and on the owning client for prediction.
	Creature->SetWantsFightStance(IsInFightStance());
}

void UAedirCombatComponent::SetGuardRestAim(EAedirHand Hand)
{
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	if (HeldItem && HeldItem->ItemClass == EAedirItemClass::Object && IsObjectGrip())
	{
		return;
	}

	if (HeldItem && HeldItem->ItemClass == EAedirItemClass::Weapon)
	{
		// A second button on a weapon already up does not bring the blade back.
		const EAedirHand OtherHand = Hand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left;
		if (GetHeldItem(OtherHand) == HeldItem && IsGuardActive(OtherHand))
		{
			return;
		}

		// A weapon in both hands is aimed by the hand that carries it.
		FAedirArmDynamics& AimArm = GetArm(IsSecondaryGripHand(Hand) ? GetGripHand() : Hand);
		AimArm.AimOffsetDeg = FVector2D::ZeroVector;
		AimArm.Extension = 0.5f;
		return;
	}

	const float InwardYaw = Hand == EAedirHand::Left ? AedirArmGuardRestYaw : -AedirArmGuardRestYaw;
	GetArm(Hand).AimOffsetDeg = FVector2D(InwardYaw, AedirArmGuardRestPitch);
}

bool UAedirCombatComponent::CanStartSwing(EAedirHand Hand) const
{
	return IsGuardActive(Hand)
		&& !GetSwingState(Hand).bActive
		&& SwingCooldownRemaining[HandIndex(Hand)] <= 0.f
		&& !IsSecondaryGripHand(Hand);
}

bool UAedirCombatComponent::IsArmActive(EAedirHand Hand) const
{
	// A weapon in both hands comes up with either button.
	const bool bGripGuard = bTwoHandGrip && Hand == GetGripHand() && IsInFightStance();
	return IsGuardActive(Hand) || bGripGuard || GetSwingState(Hand).bActive;
}

bool UAedirCombatComponent::IsArmPosed(EAedirHand Hand) const
{
	return IsArmActive(Hand) || (IsGripHeld() && IsSecondaryGripHand(Hand)) || (bTwoHandGrip && Hand == GetGripHand() && GetHeldItem(Hand));
}

bool UAedirCombatComponent::IsSecondaryGripHand(EAedirHand Hand) const
{
	return bTwoHandGrip && Hand != GetGripHand();
}

float UAedirCombatComponent::ComputeWeightFactor(EAedirHand Hand) const
{
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	const float Weight = (HeldItem ? HeldItem->Weight : 0.f) * (HeldItem && HeldItem->bTwoHanded && !bTwoHandGrip ? AedirOneHandedStrainMass : 1.f);
	const float Strength = Creature && Creature->Stats ? Creature->Stats->Strength : AedirDefaultStat;

	return 1.f + Weight / FMath::Max(Strength, 1.f) * AedirWeightSlowdownPerRatio;
}

float UAedirCombatComponent::ComputeSwingDuration(EAedirHand Hand) const
{
	const float Athletism = Creature && Creature->Stats ? Creature->Stats->Athletism : AedirDefaultStat;
	const float AthletismAlpha = FMath::Clamp(Athletism / AedirCombatStatMax, 0.f, 1.f);

	return SwingDurationBase * ComputeWeightFactor(Hand) * FMath::Lerp(1.15f, 0.85f, AthletismAlpha);
}

float UAedirCombatComponent::GetEffectiveWeaponLength(EAedirHand Hand) const
{
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	const float Length = HeldItem ? HeldItem->GetWeaponLength() : 0.f;
	return Length > 0.f ? Length : AedirArmFallbackLength;
}

float UAedirCombatComponent::GetArmTotalMass(EAedirHand Hand) const
{
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	return (HeldItem ? HeldItem->Weight : 0.f) + ForearmMass;
}

bool UAedirCombatComponent::TryStartSwing(EAedirHand Hand, EAedirSwingType Type, const FVector2D& Direction)
{
	if (!IsAuthoritative() || !CanStartSwing(Hand))
	{
		return false;
	}

	const float Cost = SwingStaminaCost * ComputeWeightFactor(Hand);
	if (!Creature->Stats || Creature->Stats->GetStamina() < Cost)
	{
		return false;
	}

	// A two-handed grip splits the swing cost, each arm pays half.
	if (bTwoHandGrip)
	{
		Creature->Stats->ConsumeStamina(Cost * 0.5f);
		Creature->Stats->ConsumeStamina(Cost * 0.5f);
	}
	else
	{
		Creature->Stats->ConsumeStamina(Cost);
	}

	StartSwingInternal(Hand, Type, Direction);
	return true;
}

void UAedirCombatComponent::StartSwingInternal(EAedirHand Hand, EAedirSwingType Type, const FVector2D& Direction)
{
	FAedirSwingState& State = GetSwingState(Hand);

	State.bActive = true;
	State.Type = Type;
	State.Elapsed = 0.f;
	State.Duration = FMath::Max(ComputeSwingDuration(Hand), AedirMinSwingDuration);
	State.Direction = Direction;

	// The scripted trajectory drives the arm target; the arm dynamics then follow it with weapon inertia.
	FAedirArmDynamics& Arm = GetArm(Hand);
	Arm.bScriptedControl = true;
	Arm.ScriptedTargetWorld = GetSwingWorldTarget(Hand, Type, 0.f);
}

void UAedirCombatComponent::CancelSwing(EAedirHand Hand)
{
	FAedirSwingState& State = GetSwingState(Hand);
	if (!State.bActive)
	{
		return;
	}

	State.bActive = false;
	State.Elapsed = State.Duration;
	SwingCooldownRemaining[HandIndex(Hand)] = SwingCooldown;
	GetArm(Hand).bScriptedControl = false;
}

void UAedirCombatComponent::UpdateSwings(float DeltaTime)
{
	if (!IsAuthoritative())
	{
		return;
	}

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		FAedirSwingState& State = GetSwingState(Hand);
		FAedirArmDynamics& Arm = Arms[Index];

		if (!State.bActive)
		{
			Arm.bScriptedControl = false;
			continue;
		}

		State.Elapsed += DeltaTime;
		const float Alpha = FMath::Clamp(State.Elapsed / State.Duration, 0.f, 1.f);
		Arm.bScriptedControl = true;
		Arm.ScriptedTargetWorld = GetSwingWorldTarget(Hand, State.Type, Alpha);

		if (State.Elapsed >= State.Duration)
		{
			State.bActive = false;
			State.Elapsed = State.Duration;
			SwingCooldownRemaining[Index] = SwingCooldown;
			Arm.bScriptedControl = false;
		}
	}
}

FVector UAedirCombatComponent::GetSwingWorldTarget(EAedirHand Hand, EAedirSwingType Type, float Alpha) const
{
	if (!Creature)
	{
		return FVector::ZeroVector;
	}

	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	return Creature->GetActorTransform().TransformPositionNoScale(GetSwingLocalTarget(Hand, Type, Alpha) * Scale);
}

FVector UAedirCombatComponent::GetSwingLocalTarget(EAedirHand Hand, EAedirSwingType Type, float Alpha) const
{
	// Local space: X is forward, Y is the owner's right, Z is up. Scaled by the owner actor scale by the caller.
	const float Side = Hand == EAedirHand::Left ? -1.f : 1.f;
	const FVector Pivot(0.f, AedirShoulderLateral * Side, AedirShoulderHeight);
	const FVector Guard = Pivot + FVector(AedirGuardForward, -AedirGuardInward * Side, AedirGuardHeight);

	FVector ArcStart = Guard;
	FVector ArcEnd = Pivot + FVector(SwingReach, 0.f, -5.f);

	switch (Type)
	{
	case EAedirSwingType::Hook:
		ArcStart = FVector(20.f, AedirHookOutsideLateral * Side, AedirChestHeight);
		ArcEnd = FVector(60.f, -AedirHookAcrossLateral * Side, AedirChestHeight);
		break;
	case EAedirSwingType::Uppercut:
		ArcStart = FVector(30.f, AedirPunchLateral * Side, -25.f);
		ArcEnd = FVector(55.f, AedirPunchLateral * Side, 30.f);
		break;
	case EAedirSwingType::Overhand:
		ArcStart = FVector(0.f, AedirPunchLateral * Side, 60.f);
		ArcEnd = FVector(60.f, AedirPunchLateral * Side, -10.f);
		break;
	case EAedirSwingType::Jab:
	default:
		break;
	}

	// A quadratic bezier with its control point at the midpoint is a straight line, so jabs stay straight.
	const FVector Control = (ArcStart + ArcEnd) * 0.5f
		+ FVector(Type == EAedirSwingType::Jab ? 0.f : AedirArcBulge, 0.f, 0.f);

	const float Clamped = FMath::Clamp(Alpha, 0.f, 1.f);

	if (Clamped < AedirSwingWindupEnd)
	{
		const float Eased = CombatSmoothStep01(Clamped / AedirSwingWindupEnd);
		return FMath::Lerp(Guard, ArcStart, Eased)
			+ FVector(-AedirWindupPullBack * FMath::Sin(Eased * UE_PI), 0.f, 0.f);
	}

	if (Clamped <= AedirSwingStrikeEnd)
	{
		const float Eased = CombatSmoothStep01((Clamped - AedirSwingWindupEnd) / (AedirSwingStrikeEnd - AedirSwingWindupEnd));
		return QuadraticBezier(ArcStart, Control, ArcEnd, Eased);
	}

	const float Eased = CombatSmoothStep01((Clamped - AedirSwingStrikeEnd) / (1.f - AedirSwingStrikeEnd));
	return FMath::Lerp(ArcEnd, Guard, Eased);
}

void UAedirCombatComponent::UpdateArms(float DeltaTime)
{
	const bool bProxy = IsSimulatedProxy();

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		FAedirArmDynamics& Arm = Arms[Index];

		Arm.ShoulderWorld = ComputeArmShoulder(Hand);

		if (!Arm.bInitialized)
		{
			Arm.HandWorld = ComputeArmTarget(Hand, Arm);
			Arm.PrevHandWorld = Arm.HandWorld;
			Arm.PrevTipWorld = ComputeArmTip(Hand, Arm);
			Arm.bInitialized = true;
		}

		UpdateArmActivity(Hand, Arm, DeltaTime);

		if (bProxy)
		{
			ApplyRemoteArmState(Hand, Arm, DeltaTime);
			continue;
		}

		IntegrateArm(Hand, Arm, DeltaTime);

		if (IsAutonomousProxy())
		{
			const FVector ServerHand = GetArmNet(Hand).HandWorld;
			if (!ServerHand.IsNearlyZero() && FVector::Dist(ServerHand, Arm.HandWorld) > AedirArmReconcileDistance)
			{
				Arm.HandWorld = ServerHand;
				Arm.HandVelocity = GetArmNet(Hand).HandVelocity;
			}
		}
	}
}

FVector UAedirCombatComponent::ComputeArmShoulder(EAedirHand Hand) const
{
	const float Side = Hand == EAedirHand::Left ? -1.f : 1.f;
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const FVector Local(0.f, AedirShoulderLateral * Side * Scale, AedirShoulderHeight * Scale);
	return Creature->GetActorTransform().TransformPositionNoScale(Local);
}

FVector UAedirCombatComponent::ComputeArmTarget(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	if (Arm.bScriptedControl)
	{
		return Arm.ScriptedTargetWorld;
	}

	if (IsObjectGrip())
	{
		return Hand == GetGripHand() ? ComputeObjectCenter(Arm, GetHeldItem(Hand)) : Arm.HandWorld;
	}

	if (IsSecondaryGripHand(Hand))
	{
		return GetGripPointWorld();
	}

	if (IsWeaponStance(Hand))
	{
		const float WeaponScale = static_cast<float>(Creature->GetActorScale3D().X);
		const float HalfSwordShare = CombatSmoothStep01(HalfSwordAlpha);
		const FTransform& Body = Creature->GetActorTransform();
		FVector HandTarget;
		if (bThrustMode && !UsesHandLedSwing(Hand) && !(bTwoHandGrip && IsPolearm(GetHeldItem(Hand))))
		{
			const float HandSide = Hand == EAedirHand::Right ? 1.f : -1.f;
			const FVector Waist = Body.TransformPositionNoScale(FVector(AedirThrustWaistForwardCm, HandSide * (bTwoHandGrip ? AedirThrustWaistSideTwoHandCm : AedirThrustWaistSideCm), AedirThrustWaistUpCm) * WeaponScale);
			const FVector Chest = Body.TransformPositionNoScale(FVector(0.f, HandSide * (bTwoHandGrip ? AedirThrustSideTwoHandCm : AedirThrustSideCm), AedirThrustChestHeightCm) * WeaponScale);
			HandTarget = FMath::Lerp(Waist, Chest + ComputeWeaponTargetDir(Hand, Arm) * ((IsPolearm(GetHeldItem(Hand)) && bTwoHandGrip ? AedirPolearmThrustHandCm : AedirThrustHandMaxCm) * WeaponScale), FMath::Clamp(Arm.Extension, 0.f, 1.f));
		}
		else
		{
			HandTarget = Body.TransformPositionNoScale((ComputeStanceHandLocal(Hand, Arm) + Arm.ServoHandLocal) * WeaponScale);
		}
		return HalfSwordShare > 0.f ? FMath::Lerp(HandTarget, ComputeHalfSwordHand(Hand, Arm, GetHeldItem(Hand)), HalfSwordShare) : HandTarget;
	}

	// Centred fists converge slightly inwards and up to head height, so they meet the target instead of running parallel past it.
	const float OutwardSignForAim = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float CentreShare = 1.f - FMath::Clamp(Arm.AimOffsetDeg.X * OutwardSignForAim / AedirArmOutwardYawLimit, 0.f, 1.f);
	const double Yaw = Creature->GetActorRotation().Yaw + Arm.AimOffsetDeg.X - OutwardSignForAim * AedirArmConvergeYawDegrees * CentreShare;
	// Height is relative to where the camera looks, so a punch aimed at the screen centre hits what the crosshair shows.
	const double CameraPitch = FRotator::NormalizeAxis(Creature->GetControlRotation().Pitch);
	const FVector AimDirection = FRotator(CameraPitch + Arm.AimOffsetDeg.Y + AedirArmHeadHeightPitchDegrees * CentreShare, Yaw, 0.0).Vector();
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	// A quick throw reaches all the way out whatever the wheel set; the slower the mouse the more the wheel setting counts.
	const float Extension = FMath::Lerp(FMath::Clamp(Arm.Extension, 0.f, 1.f), 1.f, Arm.PunchBlend * AedirArmThrowReachShare);
	// Pulled outwards the elbow breaks and the hand travels an arc beside the body; centred the arm reaches straight ahead.
	const float OutwardSign = Hand == EAedirHand::Right ? 1.f : -1.f;
	const float OutwardAlpha = FMath::Clamp(Arm.AimOffsetDeg.X * OutwardSign / AedirArmOutwardYawLimit, 0.f, 1.f);
	const float ElbowBendScale = FMath::Lerp(1.f, 0.5f, OutwardAlpha);
	const float Reach = ElbowBendScale * FMath::Lerp(AedirArmReachMinScale, 1.f, Extension) * (SwingReach + GetEffectiveWeaponLength(Hand)) * Scale;

	const FVector AimTarget = Arm.ShoulderWorld + AimDirection * Reach;
	if (!Creature->IsLocallyControlled() || !Creature->IsPlayerControlled())
	{
		return AimTarget;
	}

	// An arm that is held out to the side stays there; only a centred arm falls back to the guard.
	// Only a clearly outward arm (past about a third of the arc) is held there by the side-hold.
	const float SideHold = FMath::Clamp((OutwardAlpha - AedirArmSideHoldStart) * AedirArmSideHoldGain, 0.f, 1.f);
	float PunchShare = FMath::Clamp(Arm.PunchBlend + SideHold, 0.f, 1.f);
	const EAedirHand OtherHand = Hand == EAedirHand::Right ? EAedirHand::Left : EAedirHand::Right;
	if (IsGuardActive(OtherHand))
	{
		const FAedirArmDynamics& Other = GetArm(OtherHand);
		const float OtherSign = OtherHand == EAedirHand::Right ? 1.f : -1.f;
		const float OtherOutward = FMath::Clamp(Other.AimOffsetDeg.X * OtherSign / AedirArmOutwardYawLimit, 0.f, 1.f);
		if (OtherOutward > OutwardAlpha + AedirArmDominanceMargin)
		{
			PunchShare *= AedirArmGuardKeepShare;
		}
	}

	// The guard fist sits in front of the chin, a little inside its own shoulder, as in Half Sword: wherever the head is, so
	// the crouch of the fight stance takes the fists down with it rather than leaving them up over the head.
	const float GuardSide = Hand == EAedirHand::Right ? 1.f : -1.f;
	const USkeletalMeshComponent* Body = Creature->GetMesh();
	const float HeadCm = Body && Body->GetBoneIndex(TEXT("head")) != INDEX_NONE
		? static_cast<float>(Creature->GetActorTransform().InverseTransformPositionNoScale(Body->GetBoneLocation(TEXT("head"))).Z) / Scale
		: AedirGuardFaceHeightCm + AedirGuardBelowHeadCm;
	// The mouse still moves the guard up and down around the face.
	const float GuardHeightCm = HeadCm - AedirGuardBelowHeadCm + (Arm.AimOffsetDeg.Y - AedirArmGuardRestPitch) * AedirGuardHeightPerDegree;
	const FVector GuardLocal(AedirGuardForwardCm * Scale, GuardSide * AedirGuardInwardCm * Scale, GuardHeightCm * Scale);
	const FVector GuardTarget = Creature->GetActorTransform().TransformPositionNoScale(GuardLocal);
	return FMath::Lerp(GuardTarget, AimTarget, PunchShare);
}

FVector UAedirCombatComponent::ComputeArmTip(EAedirHand Hand, const FAedirArmDynamics& Arm) const
{
	FVector Direction = (IsWeaponStance(Hand) && !Arm.WeaponDir.IsNearlyZero()) ? Arm.WeaponDir : (Arm.HandWorld - Arm.ShoulderWorld).GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		Direction = Creature ? Creature->GetActorForwardVector() : FVector::ForwardVector;
	}

	const float Scale = Creature ? static_cast<float>(Creature->GetActorScale3D().X) : 1.f;
	return Arm.HandWorld + Direction * (GetEffectiveWeaponLength(Hand) * Scale);
}

void UAedirCombatComponent::IntegrateArm(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime)
{
	const float Strength = Creature->Stats ? Creature->Stats->Strength : AedirDefaultStat;
	const float StaminaFraction = Creature->Stats ? Creature->Stats->GetStaminaFraction() : 1.f;
	const float ArmInjury = GetLimbInjury(GetArmLimb(Hand));
	// A two-handed grip shares the weapon load between both arms, so the stiffness sees only part of the weapon mass.
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	const float WeaponWeight = HeldItem ? HeldItem->Weight : 0.f;
	const float OneHandedStrain = HeldItem && HeldItem->bTwoHanded && !bTwoHandGrip ? AedirOneHandedStrainMass : 1.f;
	const float StiffnessMass = WeaponWeight * OneHandedStrain * (bTwoHandGrip ? 1.f - GripWeaponMassShare : 1.f) + ForearmMass;
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);

	const float StrengthFactor = AedirArmStrengthBase + Strength / AedirCombatStatMax;
	const float StaminaFactor = FMath::Lerp(AedirArmStaminaFloor, 1.f, FMath::Clamp(StaminaFraction, 0.f, 1.f));
	const float InjuryFactor = 1.f - AedirArmInjuryStiffnessLoss * ArmInjury;
	const float DazeFactor = Creature->Balance ? Creature->Balance->GetDazeFactor() : 0.f;
	const float DazeFactorStiffness = 1.f - AedirArmDazeStiffnessLoss * DazeFactor;
	const float MassRatio = StiffnessMass / FMath::Max(Strength * AedirArmMassStrengthScale, 1.f);
	const float GripScale = (bTwoHandGrip && !IsSecondaryGripHand(Hand)) ? GripPrimaryStiffnessScale : 1.f;
	const float Stiffness = ArmStiffnessBase * StrengthFactor * StaminaFactor * InjuryFactor * DazeFactorStiffness * GripScale / (1.f + MassRatio);
	const float Damping = 2.f * FMath::Sqrt(Stiffness) * AedirArmDampingRatio;
	const float MaxAcceleration = MaxArmAcceleration * StrengthFactor * StaminaFactor * InjuryFactor;
	const float MaxRadius = AedirArmReachHardLimit * (SwingReach + GetEffectiveWeaponLength(Hand)) * Scale;

	UpdatePoseAim(Hand, Arm, DeltaTime, StrengthFactor, WeaponWeight);

	const FVector PrevHand = Arm.HandWorld;
	const FVector PrevDir = Arm.WeaponDir;
	const FVector Target = ComputeArmTarget(Hand, Arm);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(DeltaTime / AedirArmSubstepSeconds));
	const float StepSeconds = DeltaTime / Steps;

	for (int32 Step = 0; Step < Steps; ++Step)
	{
		FVector Acceleration = Stiffness * (Target - Arm.HandWorld) - Damping * Arm.HandVelocity;
		const float AccelerationSize = static_cast<float>(Acceleration.Size());
		if (AccelerationSize > MaxAcceleration)
		{
			Acceleration *= MaxAcceleration / AccelerationSize;
		}

		Arm.HandVelocity += Acceleration * StepSeconds;
		Arm.HandWorld += Arm.HandVelocity * StepSeconds;

		const FVector FromShoulder = Arm.HandWorld - Arm.ShoulderWorld;
		const float Distance = static_cast<float>(FromShoulder.Size());
		if (Distance > MaxRadius && Distance > KINDA_SMALL_NUMBER)
		{
			const FVector Outward = FromShoulder / Distance;
			Arm.HandWorld = Arm.ShoulderWorld + Outward * MaxRadius;

			const float OutwardSpeed = static_cast<float>(FVector::DotProduct(Arm.HandVelocity, Outward));
			if (OutwardSpeed > 0.f)
			{
				Arm.HandVelocity -= Outward * OutwardSpeed;
			}
		}
	}

	UpdateWeaponDir(Hand, Arm, DeltaTime, StrengthFactor, WeaponWeight);
	UpdatePoseServo(Hand, Arm, DeltaTime);
	ResolveHeldCollision(Hand, Arm, PrevHand, PrevDir, DeltaTime);
	KeepOutOfOwnBody(Hand, Arm);
	UpdateLodged(Hand, Arm, DeltaTime);
}

void UAedirCombatComponent::UpdatePoseServo(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime)
{
	// What is shown is what the pose asks, whichever way the arm came to it: the physical arm stops short of a pose by an amount
	// that depends on the way it came, so the difference between where the hand and the blade really are and where the pose
	// has them is fed back, and the arm is asked that much further. Only while the pose holds still: in the middle of a quick
	// movement the arm lags the pose on purpose, by its weight.
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const USkeletalMeshComponent* Mesh = Creature->GetMesh();
	const bool bServo = CVarAedirPoseServo.GetValueOnGameThread() != 0 && Item && Mesh && IsWeaponStance(Hand) && !IsSecondaryGripHand(Hand)
		&& !Arm.bScriptedControl && !Arm.LodgedIn.IsValid() && HalfSwordAlpha <= 0.f && GetFightShare() >= AedirServoFightShare;
	if (!bServo)
	{
		// Out of the stance it is forgotten, slowly, so a stance taken up again starts from about where it was.
		const float Fade = FMath::Clamp(DeltaTime * AedirServoForgetPerSecond, 0.f, 1.f);
		Arm.ServoHandLocal *= 1.f - Fade;
		Arm.ServoBladeLocal = FQuat::Slerp(Arm.ServoBladeLocal, FQuat::Identity, Fade).GetNormalized();
		return;
	}
	// Learned for one pose, it is no use for another: moved on to a pose well away from where it learned, it starts again.
	if (FVector2D::Distance(Arm.PoseAimDeg, Arm.ServoAimDeg) > AedirServoSamePoseDegrees)
	{
		Arm.ServoHandLocal = FVector::ZeroVector;
		Arm.ServoBladeLocal = FQuat::Identity;
		Arm.ServoAimDeg = Arm.PoseAimDeg;
	}
	const FName HandBone = Hand == EAedirHand::Right ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
	// It learns only from an arm that has settled: one still moving is behind the pose for its weight, not off it.
	if (Arm.PoseAimSpeed.Size() > AedirServoStillAimSpeed || Mesh->GetPhysicsLinearVelocity(HandBone).Size() > AedirServoStillHandSpeed)
	{
		return;
	}
	const FTransform& Body = Creature->GetActorTransform();
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const float Gain = FMath::Clamp(DeltaTime * AedirServoGainPerSecond, 0.f, 1.f);

	const FVector ModelHand = ComputeStanceHandLocal(Hand, Arm);
	const FVector RealHand = Body.InverseTransformPositionNoScale(Mesh->GetBoneLocation(HandBone)) / Scale;
	Arm.ServoHandLocal = (Arm.ServoHandLocal + (ModelHand - RealHand) * Gain).GetClampedToMaxSize(AedirServoMaxHandCm);

	const FQuat Facing = FRotator(0.0, Creature->GetActorRotation().Yaw, 0.0).Quaternion();
	const FVector ModelBlade = Facing.UnrotateVector(ComputeWeaponModelDir(Hand, Arm)).GetSafeNormal();
	const FVector RealBlade = Facing.UnrotateVector(Item->GetActorForwardVector()).GetSafeNormal();
	if (!ModelBlade.IsNearlyZero() && !RealBlade.IsNearlyZero())
	{
		const FQuat Short = FQuat::FindBetweenNormals(RealBlade, ModelBlade);
		FQuat Next = (FQuat::Slerp(FQuat::Identity, Short, Gain) * Arm.ServoBladeLocal).GetNormalized();
		const float Angle = FMath::RadiansToDegrees(static_cast<float>(Next.GetAngle()));
		if (Angle > AedirServoMaxBladeDegrees)
		{
			Next = FQuat::Slerp(FQuat::Identity, Next, AedirServoMaxBladeDegrees / Angle).GetNormalized();
		}
		Arm.ServoBladeLocal = Next;
	}
}

void UAedirCombatComponent::BlockAgainstBody(FAedirArmDynamics& Arm, float Bounce)
{
	Arm.HandWorld = Arm.PrevHandWorld;
	const FVector Before = (Arm.PrevTipWorld - Arm.PrevHandWorld).GetSafeNormal();
	if (!Before.IsNearlyZero())
	{
		Arm.WeaponDir = Before;
	}
	Arm.HandVelocity *= -Bounce;
	Arm.WeaponDirSpeed *= -Bounce;
	Arm.PoseAimSpeed *= -Bounce;
}

void UAedirCombatComponent::KeepOutOfOwnBody(EAedirHand Hand, FAedirArmDynamics& Arm)
{
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const USkeletalMeshComponent* Body = Creature->GetMesh();
	if (!Item || !Body || Item->ItemClass != EAedirItemClass::Weapon || IsSecondaryGripHand(Hand) || Arm.WeaponDir.IsNearlyZero() || Arm.LodgedIn.IsValid())
	{
		return;
	}

	struct FBodyPart { const TCHAR* From; const TCHAR* To; float RadiusCm; };
	static const FBodyPart Parts[] =
	{
		{ TEXT("pelvis"), TEXT("spine_05"), AedirOwnTrunkRadiusCm },
		{ TEXT("neck_01"), TEXT("head"), AedirOwnHeadRadiusCm },
		{ TEXT("thigh_l"), TEXT("calf_l"), AedirOwnThighRadiusCm },
		{ TEXT("thigh_r"), TEXT("calf_r"), AedirOwnThighRadiusCm },
	};
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const float Length = GetEffectiveWeaponLength(Hand) * Scale;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (const FBodyPart& Part : Parts)
		{
			const FVector BladeFrom = Arm.HandWorld + Arm.WeaponDir * (AedirOwnBladeGuardCm * Scale);
			const FVector BladeTo = Arm.HandWorld + Arm.WeaponDir * Length;
			FVector OnBlade;
			FVector OnBody;
			FMath::SegmentDistToSegmentSafe(BladeFrom, BladeTo, Body->GetBoneLocation(Part.From), Body->GetBoneLocation(Part.To), OnBlade, OnBody);
			const FVector Apart = OnBlade - OnBody;
			const double Gap = Apart.Size();
			const double Radius = Part.RadiusCm * Scale;
			if (Gap >= Radius)
			{
				continue;
			}
			// The blade turns about the hand until the part it touched lies outside the body.
			const FVector Out = Gap > KINDA_SMALL_NUMBER ? Apart / Gap : FVector::CrossProduct(Arm.WeaponDir, FVector::UpVector).GetSafeNormal();
			const double Reach = FMath::Max(FVector::Dist(OnBlade, Arm.HandWorld), 5.0);
			const FVector Tip = BladeTo + Out * ((Radius - Gap) * (Length / Reach));
			const FVector NewDir = (Tip - Arm.HandWorld).GetSafeNormal();
			if (!NewDir.IsNearlyZero())
			{
				Arm.WeaponDir = NewDir;
				const double Into = FVector::DotProduct(Arm.WeaponDirSpeed, -Out);
				if (Into > 0.0)
				{
					Arm.WeaponDirSpeed += Out * Into;
				}
			}
		}
	}
}

void UAedirCombatComponent::LodgeIn(FAedirArmDynamics& Arm, USkeletalMeshComponent* VictimBody, FName Bone, const FHitResult& Hit, const FVector& Way, float DepthCm)
{
	const FTransform BoneWorld = VictimBody->GetSocketTransform(Bone, RTS_World);
	const FVector Dir = Arm.WeaponDir.GetSafeNormal();
	const FVector In = Way.GetSafeNormal().IsNearlyZero() ? Dir : Way.GetSafeNormal();
	Arm.LodgedIn = VictimBody;
	Arm.LodgedBone = Bone;
	Arm.LodgedTipLocal = BoneWorld.InverseTransformPosition(FVector(Hit.ImpactPoint) + In * DepthCm);
	Arm.LodgedDirLocal = BoneWorld.InverseTransformVectorNoScale(Dir);
	Arm.LodgedSeconds = AedirLodgedHoldSeconds;
	Arm.LodgedDepthCm = DepthCm;
	UE_LOG(LogAedir, Log, TEXT("[Lodge] %s's blade is stuck %.0f cm deep in %s's %s"), *Creature->GetName(), DepthCm, *GetNameSafe(VictimBody->GetOwner()), *Bone.ToString());
}

FVector UAedirCombatComponent::ClearDirOfOwnBody(EAedirHand Hand, const FVector& HandWorld, const FVector& Dir) const
{
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	// A weapon held in the stance passes through its own holder's body, and Half Sword lays the blade close over the head and
	// the shoulders: the stance is taken as it is wanted there.
	if (!Item || !Body || Item->ItemClass != EAedirItemClass::Weapon || IsSecondaryGripHand(Hand) || Dir.IsNearlyZero() || (IsWeaponStance(Hand) && CVarAedirClearOwnBody.GetValueOnGameThread() == 0))
	{
		return Dir;
	}
	struct FBodyPart { const TCHAR* From; const TCHAR* To; float RadiusCm; };
	static const FBodyPart Parts[] =
	{
		{ TEXT("pelvis"), TEXT("spine_05"), AedirOwnTrunkRadiusCm },
		{ TEXT("neck_01"), TEXT("head"), AedirOwnHeadRadiusCm },
		{ TEXT("thigh_l"), TEXT("calf_l"), AedirOwnThighRadiusCm },
		{ TEXT("thigh_r"), TEXT("calf_r"), AedirOwnThighRadiusCm },
	};
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const float Length = GetEffectiveWeaponLength(Hand) * Scale;
	FVector PartFrom[UE_ARRAY_COUNT(Parts)];
	FVector PartTo[UE_ARRAY_COUNT(Parts)];
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Parts); ++Index)
	{
		PartFrom[Index] = Body->GetBoneLocation(Parts[Index].From);
		PartTo[Index] = Body->GetBoneLocation(Parts[Index].To);
	}
	FVector Out = Dir.GetSafeNormal();
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Parts); ++Index)
		{
			const FBodyPart& Part = Parts[Index];
			const FVector BladeFrom = HandWorld + Out * (AedirOwnBladeGuardCm * Scale);
			const FVector BladeTo = HandWorld + Out * Length;
			FVector OnBlade;
			FVector OnBody;
			FMath::SegmentDistToSegmentSafe(BladeFrom, BladeTo, PartFrom[Index], PartTo[Index], OnBlade, OnBody);
			const FVector Apart = OnBlade - OnBody;
			const double Gap = Apart.Size();
			// A little clear of the body, so the blade held there does not graze it from frame to frame.
			const double Radius = (Part.RadiusCm + AedirOwnClearanceCm) * Scale;
			if (Gap >= Radius)
			{
				continue;
			}
			const FVector Away = Gap > KINDA_SMALL_NUMBER ? Apart / Gap : FVector::CrossProduct(Out, FVector::UpVector).GetSafeNormal();
			const double Reach = FMath::Max(FVector::Dist(OnBlade, HandWorld), 5.0);
			const FVector NewDir = (BladeTo + Away * ((Radius - Gap) * (Length / Reach)) - HandWorld).GetSafeNormal();
			if (!NewDir.IsNearlyZero())
			{
				Out = NewDir;
			}
		}
	}
	return Out;
}

void UAedirCombatComponent::UpdateLodged(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime)
{
	USkeletalMeshComponent* Body = Arm.LodgedIn.Get();
	if (!Body)
	{
		Arm.LodgedSeconds = 0.f;
		return;
	}

	const FTransform BoneWorld = Body->GetSocketTransform(Arm.LodgedBone, RTS_World);
	const FVector Tip = BoneWorld.TransformPosition(Arm.LodgedTipLocal);
	const FVector Dir = BoneWorld.TransformVectorNoScale(Arm.LodgedDirLocal).GetSafeNormal();
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const FVector Held = Tip - Dir * (GetEffectiveWeaponLength(Hand) * Scale);
	AAedirCreature* Victim = Cast<AAedirCreature>(Body->GetOwner());

	// It stays in until it is pulled out, the harder the deeper it went; let go of, or held long past any struggle, it comes
	// away of itself.
	Arm.LodgedSeconds -= DeltaTime;
	const FVector Pull = ComputeArmTarget(Hand, Arm) - Held;
	const double PullCm = Pull.Size();
	const double TearCm = (AedirLodgedTearCm + Arm.LodgedDepthCm * AedirLodgedTearPerDepth) * Scale;
	const bool bTorn = PullCm > TearCm;
	if (Arm.LodgedSeconds <= 0.f || bTorn || Dir.IsNearlyZero() || !GetHeldItem(Hand))
	{
		if (Victim && Victim->Wounds && bTorn && IsAuthoritative())
		{
			Victim->Wounds->SetCutWay(Pull, Dir);
			Victim->Wounds->AddWound(Arm.LodgedBone, Tip, -Dir, EAedirDamageType::Slash, AedirLodgedTearJoules + Arm.LodgedDepthCm * AedirLodgedTearJoulesPerCm, 0.f, Dir * 10.f);
			UE_LOG(LogAedir, Log, TEXT("[Lodge] %s tore the blade out of %s"), *Creature->GetName(), *Victim->GetName());
		}
		Arm.LodgedIn.Reset();
		Arm.LodgedSeconds = 0.f;
		Arm.LodgedDepthCm = 0.f;
		if (AAedirItemActor* Item = GetHeldItem(Hand))
		{
			Item->SetLodged(false);
		}
		return;
	}

	// Pulling on the stuck blade drags the body it is in by that part and throws it off balance; it reels with the steel in it.
	if (Victim && IsAuthoritative() && PullCm > AedirLodgedPullFreeCm * Scale)
	{
		const FVector Way = Pull / PullCm;
		const float Share = static_cast<float>(FMath::Clamp((PullCm - AedirLodgedPullFreeCm * Scale) / TearCm, 0.0, 1.0));
		if (const FBodyInstance* Part = Body->GetBodyInstance(Arm.LodgedBone); Part && Part->IsInstanceSimulatingPhysics())
		{
			Body->AddImpulseAtLocation(Way * (AedirLodgedDragImpulsePerSecond * Share * DeltaTime), Tip, Arm.LodgedBone);
		}
		if (Victim->Balance)
		{
			Victim->Balance->ApplyBalanceImpact(Way, AedirLodgedBalancePerSecond * Share * DeltaTime);
		}
	}

	Arm.HandWorld = Held;
	Arm.HandVelocity = FVector::ZeroVector;
	Arm.WeaponDir = Dir;
	Arm.WeaponDirSpeed = FVector::ZeroVector;
	Arm.PoseAimSpeed = FVector2D::ZeroVector;
}

void UAedirCombatComponent::ApplyRemoteArmState(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime)
{
	const FAedirArmNetState& NetState = GetArmNet(Hand);
	const FVector ServerHand = NetState.HandWorld;
	if (ServerHand.IsNearlyZero())
	{
		return;
	}

	Arm.HandWorld = FMath::VInterpTo(Arm.HandWorld, ServerHand, DeltaTime, AedirArmProxyInterpSpeed);
	Arm.HandVelocity = NetState.HandVelocity;
}

void UAedirCombatComponent::PublishArmState(EAedirHand Hand, const FAedirArmDynamics& Arm)
{
	FAedirArmNetState& NetState = GetArmNet(Hand);
	NetState.HandWorld = Arm.HandWorld;
	NetState.HandVelocity = Arm.HandVelocity;
	NetState.Active = IsArmPosed(Hand) ? 1 : 0;
}

void UAedirCombatComponent::SendArmAimToServer(float DeltaTime)
{
	ArmAimSendTimer -= DeltaTime;
	if (ArmAimSendTimer > 0.f)
	{
		return;
	}

	ArmAimSendTimer = AedirArmNetSendInterval;

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		if (!IsGuardActive(Hand))
		{
			continue;
		}

		const FAedirArmDynamics& Arm = Arms[Index];
		ServerUpdateArmAim(Hand, Arm.AimOffsetDeg, Arm.Extension);
	}
}

void UAedirCombatComponent::UpdateArmActivity(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime)
{
	const bool bActive = IsSimulatedProxy() ? GetArmNet(Hand).Active != 0 : IsArmPosed(Hand);
	Arm.ActiveAlpha = FMath::FInterpConstantTo(Arm.ActiveAlpha, bActive ? 1.f : 0.f, DeltaTime, bActive ? 1.f / AedirArmRampInSeconds : 1.f / AedirArmRampOutSeconds);
}

void UAedirCombatComponent::UpdateClashes(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	ClashCandidateTimer -= DeltaTime;
	if (ClashCandidateTimer <= 0.f)
	{
		ClashCandidateTimer = AedirClashCacheInterval;
		RefreshClashCandidates();
	}

	const double Now = World->GetTimeSeconds();

	for (int32 Index = 0; Index < 2; ++Index)
	{
		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		if (!IsArmActive(Hand))
		{
			continue;
		}

		FAedirArmDynamics& Arm = Arms[Index];
		const FVector Start = Arm.HandWorld;
		const FVector End = ComputeArmTip(Hand, Arm);

		for (const TWeakObjectPtr<AAedirCreature>& Candidate : ClashCandidates)
		{
			AAedirCreature* Other = Candidate.Get();
			if (!Other || !Other->Combat || (Other->Stats && Other->Stats->IsDead()))
			{
				continue;
			}

			UAedirCombatComponent* OtherCombat = Other->Combat;
			for (int32 OtherIndex = 0; OtherIndex < 2; ++OtherIndex)
			{
				const EAedirHand OtherHand = static_cast<EAedirHand>(OtherIndex);
				if (!OtherCombat->IsArmActive(OtherHand))
				{
					continue;
				}

				const FAedirArmDynamics& OtherArm = OtherCombat->Arms[OtherIndex];

				FVector ClosestSelf = FVector::ZeroVector;
				FVector ClosestOther = FVector::ZeroVector;
				FMath::SegmentDistToSegment(Start, End, OtherArm.HandWorld, OtherCombat->ComputeArmTip(OtherHand, OtherArm), ClosestSelf, ClosestOther);

				const FVector Offset = ClosestSelf - ClosestOther;
				const float CombinedSpeed = static_cast<float>(Arm.HandVelocity.Size() + OtherArm.HandVelocity.Size());
				if (Offset.Size() >= ClashRadius || CombinedSpeed <= ClashMinCombinedSpeed)
				{
					continue;
				}

				ClashedThisTick.AddUnique(TWeakObjectPtr<AActor>(Other));

				if (IsClashCooldownElapsed(Other, Now))
				{
					FVector Normal = Offset.GetSafeNormal();
					if (Normal.IsNearlyZero())
					{
						Normal = FVector::UpVector;
					}

					ResolveClash(Hand, Arm, Other, OtherArm.HandVelocity, Normal, CombinedSpeed, Now);
				}
			}
		}
	}
}

void UAedirCombatComponent::RefreshClashCandidates()
{
	ClashCandidates.Reset();

	UWorld* World = GetWorld();
	if (!World || !Creature)
	{
		return;
	}

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCombatClash), false);
	Params.AddIgnoredActor(Creature);

	if (CVarAedirBodyList.GetValueOnGameThread() != 0)
	{
		const FVector Center = Creature->GetActorLocation();
		for (AAedirCreature* Other : UAedirBodyList::Of(World))
		{
			if (Other != Creature && ReachesBody(Center, ClashSearchRadius, Other))
			{
				ClashCandidates.Add(Other);
			}
		}
		return;
	}

	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Creature->GetActorLocation(), FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(ClashSearchRadius), Params);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AAedirCreature* Candidate = Cast<AAedirCreature>(Overlap.GetActor());
		if (Candidate && Candidate != Creature)
		{
			ClashCandidates.Add(Candidate);
		}
	}
}

bool UAedirCombatComponent::ReachesBody(const FVector& Center, float Radius, const AAedirCreature* Other) const
{
	const UCapsuleComponent* Capsule = Other ? Other->GetCapsuleComponent() : nullptr;
	if (!Capsule)
	{
		return false;
	}
	const double Capsule2 = FMath::Square(Radius + Capsule->GetScaledCapsuleHalfHeight());
	const double Lying2 = FMath::Square(Radius + BodySearchLimbSlackCm * Other->GetActorScale3D().X);
	return FVector::DistSquared(Center, Other->GetActorLocation()) <= Capsule2 || FVector::DistSquared(Center, GetBodyLocation(Other)) <= Lying2;
}

bool UAedirCombatComponent::IsClashCooldownElapsed(const AAedirCreature* Other, double Now) const
{
	for (const FAedirTimedContact& Record : ClashRecords)
	{
		if (Record.Target.Get() == Other && Now - Record.Time < ClashCooldown)
		{
			return false;
		}
	}

	return true;
}

void UAedirCombatComponent::ResolveClash(EAedirHand Hand, FAedirArmDynamics& Arm, AAedirCreature* Other, const FVector& OtherVelocity, const FVector& Normal, float CombinedSpeed, double Now)
{
	const float MassEff = GetArmTotalMass(Hand);
	if (GetHeldItem(Hand))
	{
		SpendStroke(Hand, Other, NAME_None, TEXT("clash"));
	}

	Arm.HandVelocity = Arm.HandVelocity * AedirClashSelfReflection + OtherVelocity * AedirClashOtherReflection;

	const float ReducedEnergy = ComputeImpactEnergy(MassEff, CombinedSpeed);
	if (Creature->Stats)
	{
		Creature->Stats->ConsumeStamina(FMath::Min(AedirClashEnergyShare * ReducedEnergy * AedirImpactStaminaPerEnergy, AedirImpactStaminaMax));
	}

	if (Creature->Balance)
	{
		Creature->Balance->ApplyImpulseImpact(Normal * (MassEff * CombinedSpeed * AedirClashBalanceScale));
	}

	ClashRecords.RemoveAll([this, Now](const FAedirTimedContact& Record)
	{
		return !Record.Target.IsValid() || Now - Record.Time >= ClashCooldown;
	});

	FAedirTimedContact* Record = ClashRecords.FindByPredicate([Other](const FAedirTimedContact& Existing)
	{
		return Existing.Target.Get() == Other;
	});

	if (Record)
	{
		Record->Time = Now;
	}
	else
	{
		FAedirTimedContact NewRecord;
		NewRecord.Target = Other;
		NewRecord.Time = Now;
		ClashRecords.Add(NewRecord);
	}

	OnClash.Broadcast(Other);
}

bool UAedirCombatComponent::GetStrikingSegment(EAedirHand Hand, FVector& OutFrom, FVector& OutTo, float& OutRadiusCm) const
{
	const AAedirItemActor* Item = GetHeldItem(Hand);
	if (Item)
	{
		const UStaticMeshComponent* ItemMesh = Item->Mesh.Get();
		const UStaticMesh* Shape = ItemMesh ? ItemMesh->GetStaticMesh() : nullptr;
		if (!Shape)
		{
			return false;
		}
		// The item's own body, end to end along its length, where the hand that holds it has it now.
		const FBox Box = Shape->GetBoundingBox();
		const FTransform Placed = ItemMesh->GetComponentTransform();
		const FVector Middle = Box.GetCenter();
		OutFrom = Placed.TransformPosition(FVector(Box.Min.X, Middle.Y, Middle.Z));
		OutTo = Placed.TransformPosition(FVector(Box.Max.X, Middle.Y, Middle.Z));
		const float Scale = static_cast<float>(Creature ? Creature->GetActorScale3D().X : 1.f);
		const float BladeHalfCm = static_cast<float>(FMath::Max(Item->BodyScale.Y, Item->BodyScale.Z) * 50.0);
		OutRadiusCm = (Item->BodyScale.Y <= AedirStrikeHaftBoxY ? AedirStrikeHaftRadiusCm : FMath::Clamp(BladeHalfCm + AedirStrikeSkinCm, AedirStrikeMinRadiusCm, AedirStrikeMaxRadiusCm)) * Scale;
		return true;
	}

	const USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
	if (!Body || !Interaction)
	{
		return false;
	}
	// A bare hand strikes with the knuckles: from the wrist out over the back of the hand.
	const FName HandBone = Hand == EAedirHand::Left ? Interaction->LeftHandBone : Interaction->RightHandBone;
	const FName Knuckle = Hand == EAedirHand::Left ? FName(TEXT("middle_01_l")) : FName(TEXT("middle_01_r"));
	if (Body->GetBoneIndex(HandBone) == INDEX_NONE || Body->GetBoneIndex(Knuckle) == INDEX_NONE)
	{
		return false;
	}
	OutFrom = Body->GetBoneLocation(HandBone);
	OutTo = Body->GetBoneLocation(Knuckle);
	OutTo += (OutTo - OutFrom).GetSafeNormal() * (FistFrontCm * static_cast<float>(Creature->GetActorScale3D().X));
	OutRadiusCm = FistRadius * static_cast<float>(Creature->GetActorScale3D().X);
	return true;
}

void UAedirCombatComponent::UpdateImpacts(EAedirHand Hand, FAedirArmDynamics& Arm, float DeltaTime)
{
	UWorld* World = GetWorld();
	const int32 Index = HandIndex(Hand);
	FVector From;
	FVector To;
	float Radius = 0.f;
	const AActor* Item = GetHeldItem(Hand);
	if (!World || DeltaTime <= KINDA_SMALL_NUMBER || !GetStrikingSegment(Hand, From, To, Radius))
	{
		bStrikePrevValid[Index] = false;
		StrikeTrail[Index].Reset();
		bStrokeSpent[Index] = false;
		return;
	}
	if (!bStrikePrevValid[Index] || StrikePrevItem[Index].Get() != Item)
	{
		StrikeTrail[Index].Reset();
	}

	// Only the path the real weapon took this frame strikes: it lands where it is seen to land, and nowhere short of it.
	const bool bHadPath = bStrikePrevValid[Index] && StrikePrevItem[Index].Get() == Item;
	const FVector PrevFrom = StrikePrevFrom[Index];
	const FVector PrevTo = StrikePrevTo[Index];
	StrikePrevFrom[Index] = From;
	StrikePrevTo[Index] = To;
	StrikePrevItem[Index] = Item;
	bStrikePrevValid[Index] = true;
	// A weapon still flying on after its button was let go strikes all the same: a blow is the steel arriving, not a key
	// held. A loose fist, or the second hand on a weapon the first one already strikes with, does not.
	// A fist, or a blade the fists swing, is up while its button is held.
	const UAedirFistArms* Fists = Creature->FindComponentByClass<UAedirFistArms>();
	const bool bFistUp = Fists && Fists->IsHeld(Hand) && (!Item || Fists->IsArmed(Hand));
	const bool bLoose = !IsArmActive(Hand) && !bFistUp;
	if (!bHadPath || (bLoose && (!Item || IsSecondaryGripHand(Hand))))
	{
		return;
	}
	// A hand holding somebody does not punch with what it does.
	if (Creature->Interaction && Creature->Interaction->IsHoldingBody(Hand))
	{
		return;
	}
	// Only a living, awake body strikes: a weapon in a dead or senseless hand only lies or tumbles about. Fallen, it strikes
	// with the hand it swings on purpose, its button held; one it lies on or leans on to get up only tumbles about.
	const bool bHolderDown = (Creature->Stats && (Creature->Stats->IsDead() || Creature->Stats->IsDying() || Creature->Stats->IsKnockedOut()))
		|| (Creature->Balance && Creature->Balance->IsRagdoll() && !Creature->Balance->IsGettingUp() && !bFistUp)
		|| (Creature->Balance && Creature->Balance->IsHoisting() && Creature->Balance->GetHoistFreeHand() != HandIndex(Hand))
		// Just up from the ground, finding its feet and a moment after, the arms going over to the standing pose are no blow
		// either, its button held or not.
		|| RisingStrikeCalmLeft > 0.f;
	if (bHolderDown)
	{
		// What the arm did meanwhile is not the speed of a blow that comes after.
		StrikeTrail[Index].Reset();
		RecentStrikeVelocity[Index].Reset();
		return;
	}

	// The speed of each end over at least StrikeSpeedSpanSeconds: a real blow keeps its speed that long, while a part jumping
	// in one frame, from a turn of the body or the physics putting it right, does not, and is not taken for a punch.
	FVector FromVelocity = (From - PrevFrom) / DeltaTime;
	FVector ToVelocity = (To - PrevTo) / DeltaTime;
	{
		const double Time = World->GetTimeSeconds();
		TArray<FAedirStrikeTrace>& Trail = StrikeTrail[Index];
		Trail.Add({ Time, From, To });
		while (Trail.Num() > 2 && Time - Trail[1].Time >= StrikeSpeedSpanSeconds)
		{
			Trail.RemoveAt(0);
		}
		const double Span = Time - Trail[0].Time;
		if (Trail.Num() > 1 && Span > KINDA_SMALL_NUMBER)
		{
			FromVelocity = (From - Trail[0].From) / Span;
			ToVelocity = (To - Trail[0].To) / Span;
		}
	}
	{
		const double Time = World->GetTimeSeconds();
		TArray<TPair<double, FVector>>& Recent = RecentStrikeVelocity[Index];
		Recent.Add(TPair<double, FVector>(Time, ToVelocity));
		// A bare fist's own speed now, as the physics has it: at a low frame rate a punch is over in a frame or two, and the
		// way the knuckles went over a whole frame (stopped part of it against what they met) shows it slower than it came.
		if (!Item)
		{
			if (const FBodyInstance* HandBody = Creature->GetMesh() ? Creature->GetMesh()->GetBodyInstance(Hand == EAedirHand::Left ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"))) : nullptr)
			{
				Recent.Add(TPair<double, FVector>(Time, HandBody->GetUnrealWorldVelocityAtPoint(To)));
			}
		}
		Recent.RemoveAll([Time](const TPair<double, FVector>& Entry) { return Time - Entry.Key > AedirStrikeSpeedMemorySeconds; });
	}
	UpdateStroke(Hand, ToVelocity - Creature->GetVelocity());
	const double FastestEnd = FMath::Max(FromVelocity.Size(), ToVelocity.Size());
	// A fast swing is heard cutting the air, the faster the louder: the tip's own speed against the body, held over a moment,
	// so a small move of the mouse, a step or a turn of the body is not heard.
	{
		const double Time = World->GetTimeSeconds();
		const FVector BodyVelocity = Creature->GetVelocity();
		FVector Sum = FVector::ZeroVector;
		int32 Count = 0;
		for (const TPair<double, FVector>& Entry : RecentStrikeVelocity[Index])
		{
			if (Time - Entry.Key <= WhooshAverageSeconds)
			{
				Sum += Entry.Value - BodyVelocity;
				++Count;
			}
		}
		const float Swing = Count > 0 ? static_cast<float>((Sum / Count).Size()) : 0.f;
		if (Swing > WhooshMinSpeed && Time - LastWhooshTime[Index] > AedirSfxWhooshSeconds)
		{
			LastWhooshTime[Index] = Time;
			UAedirSfxSubsystem::Play(this, EAedirSfx::Whoosh, To, FMath::GetRangePct(WhooshMinSpeed, WhooshFullSpeed, Swing));
		}
	}
	if (!Item && bFistUp)
	{
		StrikeFixedThing(Hand, Arm, From, To, PrevTo, Radius);
	}
	if (FastestEnd <= AedirArmMinSpeed || (bLoose && FastestEnd < AedirLooseStrikeMinSpeed))
	{
		return;
	}

	LetEdgeThroughSkin(Hand, From, To, FromVelocity, ToVelocity);

	const float MassEff = GetArmTotalMass(Hand);
	const double Now = World->GetTimeSeconds();
	// The weapon's length is swept at close steps along its way, so nothing it passed through slips between two of them.
	const double Travel = FMath::Max(FVector::Dist(From, PrevFrom), FVector::Dist(To, PrevTo));
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Travel / FMath::Max(Radius * AedirStrikeStepRadii, 1.f)), 1, AedirStrikeMaxSteps);
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		const double T = static_cast<double>(Step) / Steps;
		ProcessImpactSweep(Hand, Arm, FMath::Lerp(PrevFrom, From, T), FMath::Lerp(PrevTo, To, T), FromVelocity, ToVelocity, Radius, MassEff, Now);
	}
}

void UAedirCombatComponent::StrikeFixedThing(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& From, const FVector& To, const FVector& PrevTo, float RadiusCm)
{
	UWorld* World = GetWorld();
	if (!World || !Creature->Balance || !IsAuthoritative() || Creature->Balance->IsRagdoll())
	{
		return;
	}
	// The hand's own body is stopped by what it meets before the knuckle's bone gets to it: felt for a little further out and
	// a little wider than a blow on a body is.
	const FVector Along = (To - From).GetSafeNormal();
	const float Wide = RadiusCm + FistFixedMarginCm;
	FCollisionObjectQueryParams Types(ECC_WorldStatic);
	Types.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirFistFixed), false, Creature);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, FMath::Lerp(From, PrevTo, 0.5), To + Along * FistFixedReachCm, FQuat::Identity, Types, FCollisionShape::MakeSphere(Wide), Params);
	const double Now = World->GetTimeSeconds();
	const FVector Own = Creature->GetVelocity();
	for (const FHitResult& Hit : Hits)
	{
		UPrimitiveComponent* Part = Hit.GetComponent();
		AActor* Thing = Hit.GetActor();
		if (!Part || !Thing || Part->IsSimulatingPhysics() || Part->GetCollisionResponseToChannel(ECC_PhysicsBody) != ECR_Block || Cast<AAedirCreature>(Thing) || Cast<AAedirCreature>(Thing->GetOwner())
			|| Cast<AAedirTrainingDummy>(Thing) || Cast<AAedirItemActor>(Thing) || IsImpactOnCooldown(Hand, Thing, Now))
		{
			continue;
		}
		const FVector Into = Hit.bStartPenetrating || Hit.ImpactNormal.IsNearlyZero() ? Along : -FVector(Hit.ImpactNormal);
		// Stopped against it the hand shows slow in the frame it touches: what counts is the speed it came in at a moment
		// before, on top of the body's own moving.
		double Came = 0.0;
		for (const TPair<double, FVector>& Entry : RecentStrikeVelocity[HandIndex(Hand)])
		{
			Came = FMath::Max(Came, FVector::DotProduct(Entry.Value - Own, Into));
		}
		if (Came < Creature->Balance->FistWorldSoundMinSpeed || Came >= AedirImpactMaxSpeed)
		{
			continue;
		}
		{
			const double Reached = FVector::Dist(FMath::Lerp(From, PrevTo, 0.5), To);
			const FBodyInstance* HandBody = Creature->GetMesh() ? Creature->GetMesh()->GetBodyInstance(Hand == EAedirHand::Left ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"))) : nullptr;
			const double Going = HandBody ? FVector::DotProduct(HandBody->GetUnrealWorldVelocityAtPoint(To) - Own, Into) : 0.0;
			if (!Hit.bStartPenetrating && Hit.Distance > Reached && Going > Came * FistFixedStillComingShare)
			{
				continue;
			}
		}
		RegisterImpact(Hand, Thing, Now);
		FHitResult Knock = Hit;
		Knock.ImpactNormal = -Into;
		Knock.ImpactPoint = Hit.bStartPenetrating ? To : FVector(Hit.ImpactPoint);
		const FName HandBone = Hand == EAedirHand::Left ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
		const float Harm = Creature->Balance->KnockFist(HandBone, FMath::Min(static_cast<float>(Came), AedirImpactCountedMaxSpeed), Knock);
		ApplyLimbInjury(GetArmLimb(Hand), Harm * AedirImpactInjuryPerDamage);
		if (!GetHeldItem(Hand))
		{
			KnockOffFixedThing(Knock, -Into, ComputeImpactEnergy(GetArmTotalMass(Hand), FMath::Min(static_cast<float>(Came), AedirImpactCountedMaxSpeed)), TEXT("fist on something fixed"));
		}
		if (UAedirFistArms* Fists = Creature->FindComponentByClass<UAedirFistArms>())
		{
			Fists->KnockBack(Hand, -Into * (static_cast<float>(Came) * Fists->KnockOffCmPerSpeed));
		}
		BlockAgainstBody(Arm, AedirBluntBounce);
		return;
	}
}

bool UAedirCombatComponent::IsCaughtOnCross(const AAedirCreature* Victim, FName Bone, const FVector& At, double Now) const
{
	// The blade this one last lay on, the victim's own, touched within BladeCrossCatchSeconds and with a cross to it; the blow
	// comes onto the hand or forearm holding it, in the cross's shadow: behind it within BladeCrossCatchCm, and no further
	// to the side of the blade than the cross reaches and a hand is thick. A blade without a cross lets it slide on down.
	const AAedirItemActor* Theirs = Cast<AAedirItemActor>(LastBladeTouch.Get());
	FVector Center, Along, Across, Half;
	if (!Victim || !Theirs || Theirs->Holder.Get() != Victim || Now - LastBladeTouchTime > BladeCrossCatchSeconds || !Theirs->GetGuardWorld(Center, Along, Across, Half))
	{
		return false;
	}
	const FString Name = Bone.ToString();
	const bool bHandOrArm = Name.StartsWith(TEXT("hand_")) || Name.StartsWith(TEXT("lowerarm_")) || Name.StartsWith(TEXT("index_")) || Name.StartsWith(TEXT("middle_")) || Name.StartsWith(TEXT("ring_")) || Name.StartsWith(TEXT("pinky_")) || Name.StartsWith(TEXT("thumb_"));
	const FVector Rel = At - Center;
	const float Behind = -static_cast<float>(FVector::DotProduct(Rel, Along));
	const float Side = FMath::Abs(static_cast<float>(FVector::DotProduct(Rel, Across)));
	return bHandOrArm && Behind > -Half.X && Behind < BladeCrossCatchCm && Side < Half.Y + BladeCrossHandCm;
}

bool UAedirCombatComponent::IsOnArmedHandFront(FName Bone, const FVector& At) const
{
	const USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	if (!bArmedHandFrontGuards || !Body || (Creature->Stats && (Creature->Stats->IsDead() || Creature->Stats->IsKnockedOut())))
	{
		return false;
	}
	const FString Name = Bone.ToString();
	const bool bFinger = Name.StartsWith(TEXT("index_")) || Name.StartsWith(TEXT("middle_")) || Name.StartsWith(TEXT("ring_")) || Name.StartsWith(TEXT("pinky_")) || Name.StartsWith(TEXT("thumb_"));
	if (!bFinger && !Name.StartsWith(TEXT("hand_")))
	{
		return false;
	}
	const bool bLeft = Name.EndsWith(TEXT("_l"));
	const EAedirHand Hand = bLeft ? EAedirHand::Left : EAedirHand::Right;
	const UAedirFistArms* Fists = Creature->FindComponentByClass<UAedirFistArms>();
	const AAedirItemActor* Item = GetHeldItem(Hand);
	const bool bOnGrip = (Item && Item->ItemClass == EAedirItemClass::Weapon) || IsSecondaryGripHand(Hand) || (bLeft && Fists && GetHeldItem(EAedirHand::Right) && Fists->GetGripAlpha() > 0.5f);
	const FName Wrist(bLeft ? TEXT("hand_l") : TEXT("hand_r"));
	const FName Root(bLeft ? TEXT("middle_01_l") : TEXT("middle_01_r"));
	const FName Next(bLeft ? TEXT("middle_02_l") : TEXT("middle_02_r"));
	if (!bOnGrip || Body->GetBoneIndex(Wrist) == INDEX_NONE || Body->GetBoneIndex(Root) == INDEX_NONE || Body->GetBoneIndex(Next) == INDEX_NONE)
	{
		return false;
	}
	// The closed fingers go from their roots round to the palm: the back of the hand is the side away from them.
	const FVector Knuckle = Body->GetBoneLocation(Root);
	const FVector Middle = FMath::Lerp(Body->GetBoneLocation(Wrist), Knuckle, 0.5);
	const FVector Front = (Knuckle - Middle).GetSafeNormal();
	const FVector Back = -FVector::VectorPlaneProject(Body->GetBoneLocation(Next) - Knuckle, Front).GetSafeNormal();
	const FVector From = At - Middle;
	const double Ahead = FVector::DotProduct(From, Front);
	return Ahead > HandGuardFromCm && Ahead >= FVector::DotProduct(From, Back);
}

FName UAedirCombatComponent::GetStruckPart(FName Bone)
{
	EAedirLimb Limb = EAedirLimb::LeftArm;
	if (GetBoneLimb(Bone, Limb))
	{
		return FName(TEXT("Limb"), static_cast<int32>(Limb) + 1);
	}
	return ClassifyBodyZone(Bone) == EAedirBodyZone::Head ? FName(TEXT("Head")) : FName(TEXT("Trunk"));
}

bool UAedirCombatComponent::IsImpactOnCooldown(EAedirHand Hand, const AActor* Victim, double Now, FName Part) const
{
	for (const FAedirTimedContact& Record : ImpactRecords[HandIndex(Hand)])
	{
		if (Record.Target.Get() == Victim && Record.Part == Part && Now - Record.Time < ImpactCooldown)
		{
			return true;
		}
	}

	return false;
}

void UAedirCombatComponent::RegisterImpact(EAedirHand Hand, AActor* Victim, double Now, FName Part)
{
	TArray<FAedirTimedContact>& Records = ImpactRecords[HandIndex(Hand)];
	Records.RemoveAll([this, Now](const FAedirTimedContact& Record)
	{
		return !Record.Target.IsValid() || Now - Record.Time >= ImpactCooldown;
	});

	FAedirTimedContact* Existing = Records.FindByPredicate([Victim, Part](const FAedirTimedContact& Record)
	{
		return Record.Target.Get() == Victim && Record.Part == Part;
	});

	if (Existing)
	{
		Existing->Time = Now;
		return;
	}

	FAedirTimedContact NewRecord;
	NewRecord.Target = Victim;
	NewRecord.Part = Part;
	NewRecord.Time = Now;
	Records.Add(NewRecord);
}

namespace
{
	// Moving the way its flat faces, a blade slaps rather than cuts.
	bool CombatSlaps(const AAedirItemActor* Blade, const FVector& Motion, const FVector& BladeDir)
	{
		const FVector Across = FVector::VectorPlaneProject(Motion, BladeDir);
		const FVector FlatNormal = Blade->GetFlatNormalWorld();
		const float AlongShare = static_cast<float>(FMath::Abs(FVector::DotProduct(Motion.GetSafeNormal(), BladeDir)));
		return !FlatNormal.IsNearlyZero() && !Across.IsNearlyZero() && FMath::Abs(FVector::DotProduct(Across.GetSafeNormal(), FlatNormal)) > AedirFlatStrikeShare && AlongShare < 0.7f;
	}
}

void UAedirCombatComponent::LetEdgeThroughSkin(EAedirHand Hand, const FVector& From, const FVector& To, const FVector& FromVelocity, const FVector& ToVelocity)
{
	// Fast enough to cut, the edge goes through the skin and is stopped by the muscle under it; slower it stops at the skin.
	// The physics has to know before the two meet, so the parts the blade will reach within AedirSkinPassAheadSeconds are told
	// of now.
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	const UPrimitiveComponent* ItemBody = HeldItem ? Cast<UPrimitiveComponent>(HeldItem->GetRootComponent()) : nullptr;
	UAedirSkinPassSubsystem* Skin = GetWorld()->GetSubsystem<UAedirSkinPassSubsystem>();
	const float Fastest = static_cast<float>(FMath::Max(FromVelocity.Size(), ToVelocity.Size()));
	if (!Skin || !ItemBody || HeldItem->GetDamageType() != EAedirDamageType::Slash || Fastest < AedirSliceLeastSpeed)
	{
		return;
	}
	const FVector Along = To - From;
	const FVector BladeDir = Along.GetSafeNormal();
	const FVector Ahead = (FromVelocity + ToVelocity) * 0.5 * AedirSkinPassAheadSeconds;
	const FVector Middle = (From + To) * 0.5;
	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirSkinPass), false);
	Params.AddIgnoredActor(Creature);
	Params.AddIgnoredActor(HeldItem);
	TArray<FHitResult> Hits;
	GetWorld()->SweepMultiByObjectType(Hits, Middle, Middle + Ahead, FRotationMatrix::MakeFromZ(BladeDir).ToQuat(), ObjectParams,
		FCollisionShape::MakeCapsule(AedirSkinPassReachCm, static_cast<float>(Along.Size() * 0.5) + AedirSkinPassReachCm), Params);
	for (const FHitResult& Hit : Hits)
	{
		const AAedirCreature* Victim = Cast<AAedirCreature>(Hit.GetActor());
		if (!Victim || !Victim->Wounds || Hit.GetComponent() != Victim->GetMesh() || Creature->IsFriendOf(Victim) || (Victim->Stats && Victim->Stats->bInvulnerable))
		{
			continue;
		}
		const FVector At = Hit.bStartPenetrating ? FMath::ClosestPointOnSegment(Victim->GetMesh()->GetBoneLocation(Hit.BoneName), From, To) : FVector(Hit.ImpactPoint);
		const double Share = FMath::Clamp(FVector::DotProduct(At - From, BladeDir) / FMath::Max(Along.Size(), 1.0), 0.0, 1.0);
		const FVector Motion = FMath::Lerp(FromVelocity, ToVelocity, Share) - Victim->GetVelocity();
		const float Speed = static_cast<float>(Motion.Size());
		if (Victim->Wounds->GetCutLevel(Speed) < 1 || CombatSlaps(HeldItem, Motion, BladeDir))
		{
			continue;
		}
		const FAedirArmorHit Armour = Victim->Interaction ? Victim->Interaction->GetArmorAt(Hit.BoneName, At, EAedirDamageType::Slash) : FAedirArmorHit();
		if (!Armour.bCovered || Armour.Material == EAedirArmorMaterial::Soft)
		{
			// Through the skin to the muscle, or faster through both to the bone. In it already, it was told how deep.
			const FBodyInstance* Edge = ItemBody->GetBodyInstance(NAME_None, false);
			const FBodyInstance* Part = Victim->GetMesh()->GetBodyInstance(Hit.BoneName);
			const int32 Level = Victim->Wounds->GetCutLevel(Speed, Armour.Protection);
			const float Depth = Hit.bStartPenetrating && Skin->GetDepth(Edge, Part) > 0.f ? Skin->GetDepth(Edge, Part) : Victim->Wounds->GetCutDepthCm(Level, Hit.BoneName, At, Speed * (1.f - Armour.Protection));
			Skin->LetIn(Edge, Part, Depth, AedirSkinPassSeconds);
		}
	}
}

void UAedirCombatComponent::SliceAlong(EAedirHand Hand, AAedirCreature* Victim, const FHitResult& Hit, const FVector& TipVelocity, const FVector& BladeDir, double Now, float CameInSpeed, float MassEff, bool bInCut)
{
	// The edge of a blade cuts the skin wherever it is drawn over it: in a cut going on through the body, in one dragged
	// across it, or in a blade drawn along the skin hard enough. Each new place it reaches along the way is opened, a shallow
	// cut beside the last, so the cut is as long as the way the edge touched. Its flat only presses; steel or mail over the
	// place is not cut through. An edge that only brushes the skin, with less than EdgeCutLeastJoules pressed into it or
	// drawn along it and no cut of its own to draw on, opens nothing.
	const AAedirItemActor* HeldItem = GetHeldItem(Hand);
	if (!IsAuthoritative() || !HeldItem || HeldItem->GetDamageType() != EAedirDamageType::Slash || !Victim || !Victim->Wounds || Creature->IsFriendOf(Victim) || (Victim->Stats && Victim->Stats->bInvulnerable))
	{
		return;
	}
	const FVector Motion = TipVelocity - Victim->GetVelocity();
	const float Speed = static_cast<float>(Motion.Size());
	if (Speed < FMath::Max(AedirSliceLeastSpeed, EdgeCutLeastSpeed))
	{
		return;
	}
	if (CombatSlaps(HeldItem, Motion, BladeDir))
	{
		return;
	}
	const int32 Index = HandIndex(Hand);
	const FVector At = Hit.ImpactPoint;
	const FName Bone = Hit.BoneName;
	const FAedirArmorHit Armour = Victim->Interaction ? Victim->Interaction->GetArmorAt(Bone, At, EAedirDamageType::Slash) : FAedirArmorHit();
	if (Armour.bCovered && Armour.Material != EAedirArmorMaterial::Soft)
	{
		return;
	}
	const bool bDrawingOn = LastSliceVictim[Index].Get() == Victim && Now - LastSliceTime[Index] < AedirSliceKeepSeconds;
	if (bDrawingOn && FVector::Dist(At, LastSlicePoint[Index]) < AedirSliceStepCm)
	{
		return;
	}
	// What is behind the edge: the arm pressing it in, or the blade's own weight drawn along the skin at the speed it goes.
	const float Pressed = ComputeImpactEnergy(MassEff * GetStrengthBlowScale(), CameInSpeed) * (1.f - Armour.Protection);
	const float Drawn = ComputeImpactEnergy(HeldItem->Weight * GetStrengthBlowScale(), Speed) * (1.f - Armour.Protection);
	if (!bInCut && !bDrawingOn && Pressed < EdgeCutLeastJoules && Drawn < EdgeCutLeastJoules)
	{
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Slice] %s's edge brushes %s's %s at %.0f cm/s (%.0f into it, %.1f J pressed, %.1f J drawn): too light to cut"), *Creature->GetName(), *Victim->GetName(), *Bone.ToString(), Speed, CameInSpeed, Pressed, Drawn);
		return;
	}
	// A cut of its own drawn on costs the blow what the way since its last place takes; a new one drawn along the skin has
	// what the edge presses or draws with, less what the skin takes. Spent, the edge goes on over the skin without cutting.
	if (bDrawingOn)
	{
		SliceJoulesLeft[Index] -= FVector::Dist(At, LastSlicePoint[Index]) * CutJoulesPerCm;
	}
	else if (!bInCut)
	{
		SliceJoulesLeft[Index] = FMath::Max(Pressed, Drawn) - BladeSkinJoules;
	}
	if (SliceJoulesLeft[Index] <= 0.f && (bDrawingOn || !bInCut))
	{
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Slice] %s's edge on %s's %s has nothing left of the blow to cut on with"), *Creature->GetName(), *Victim->GetName(), *Bone.ToString());
		LastSliceVictim[Index].Reset();
		return;
	}
	const float Severity = FMath::Lerp(AedirSliceSeverityMinMax.X, AedirSliceSeverityMinMax.Y, FMath::SmoothStep(AedirSliceLeastSpeed, AedirSliceFullSpeed, Speed)) * (1.f - Armour.Protection);
	Victim->Wounds->SetStriker(HeldItem->GetRootComponent());
	// What is worn over the place slows the edge for the muscle under it.
	Victim->Wounds->SetCutWay(Motion * (1.f - Armour.Protection), BladeDir, Victim->Wounds->GetCutLevel(Speed, Armour.Protection));
	const bool bOpened = Victim->Wounds->AddSlice(Bone, At, Hit.ImpactNormal, Severity, Motion, Speed);
	Victim->Wounds->SetStriker(nullptr);
	Victim->Wounds->SetCutWay(FVector::ZeroVector, FVector::ZeroVector);
	if (bOpened)
	{
		LastSliceVictim[Index] = Victim;
		LastSlicePoint[Index] = At;
		LastSliceTime[Index] = Now;
		UAedirSfxSubsystem::Play(this, EAedirSfx::Cut, At, FMath::Lerp(0.2f, 0.7f, FMath::SmoothStep(AedirSliceLeastSpeed, AedirSliceFullSpeed, Speed)));
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Slice] %s's edge opens %s's %s at %.0f cm/s, %.2f deep"), *Creature->GetName(), *Victim->GetName(), *Bone.ToString(), Speed, Severity);
	}
}

bool UAedirCombatComponent::TakeTickStrike(EAedirHand Hand, const AActor* HeldItem, const AActor* Victim, FName Part, bool bSlice)
{
	const int32 FistHand = HeldItem ? -1 : HandIndex(Hand);
	for (const FAedirTickStrike& Strike : StruckThisTick)
	{
		if (Strike.Striker.Get() == HeldItem && Strike.FistHand == FistHand && Strike.Victim.Get() == Victim && Strike.Part == Part && Strike.bSlice == bSlice)
		{
			return false;
		}
	}
	FAedirTickStrike& Strike = StruckThisTick.AddDefaulted_GetRef();
	Strike.Striker = HeldItem;
	Strike.FistHand = FistHand;
	Strike.Victim = Victim;
	Strike.Part = Part;
	Strike.bSlice = bSlice;
	return true;
}

void UAedirCombatComponent::ProcessImpactSweep(EAedirHand Hand, FAedirArmDynamics& Arm, const FVector& From, const FVector& To, const FVector& FromVelocity, const FVector& ToVelocity, float RadiusCm, float MassEff, double Now)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AAedirItemActor* HeldItem = GetHeldItem(Hand);

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjectParams.AddObjectTypesToQuery(AAedirItemActor::HeldWeaponChannel);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCombatImpact), false);
	Params.AddIgnoredActor(Creature);
	if (HeldItem)
	{
		Params.AddIgnoredActor(HeldItem);
	}

	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, From, To, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(RadiusCm), Params);
	const FVector Along = To - From;
	const double AlongSquared = FMath::Max(Along.SizeSquared(), 1.0);
	const FVector BladeDir = Along.GetSafeNormal();

	for (const FHitResult& Hit : Hits)
	{
		AActor* HitActor = Hit.GetActor();
		if (!HitActor || HitActor == Creature || HitActor == HeldItem)
		{
			continue;
		}
		// Each part of the weapon moves at its own speed: the far end of a long blade fastest, near the hand slowest.
		const double Share = FMath::Clamp(FVector::DotProduct(FVector(Hit.ImpactPoint) - From, Along) / AlongSquared, 0.0, 1.0);
		const FVector TipVelocity = FMath::Lerp(FromVelocity, ToVelocity, Share);
		const float AxialAlignment = static_cast<float>(FMath::Abs(FVector::DotProduct(TipVelocity.GetSafeNormal(), BladeDir)));

		if (AAedirCreature* Victim = Cast<AAedirCreature>(HitActor))
		{
			// Only the body itself is struck. The capsule the body walks in reaches well past its flesh: a blow that stopped on it
			// would stop in the air short of the body and hurt it without touching it.
			if (Hit.GetComponent() != Victim->GetMesh())
			{
				continue;
			}
			if (ClashedThisTick.Contains(TWeakObjectPtr<AActor>(Victim)))
			{
				continue;
			}
			// A blade bitten into this body's bone stays where it is: it does not strike it again.
			if (const UAedirFistArms* Lodging = HeldItem ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr; Lodging && Lodging->GetLodgedInBody() == Victim)
			{
				continue;
			}
			// A body is solid: whatever does not cut through it stops against it, also between blows and when merely pushed.
			const int32 Index = HandIndex(Hand);
			const bool bPassing = PassVictim[Index].Get() == Victim && Now < PassUntil[Index];
			// The swing spent its force on something else already (a guard in its way, another part): it only stops here.
			const FName Part = GetStruckPart(Hit.BoneName);
			if (HeldItem && bStrokeSpent[Index] && !(StrokeSpentOn[Index].Get() == Victim && StrokeSpentPart[Index] == Part))
			{
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 && TipVelocity.Size() > MinImpactSpeed, LogAedir, Log, TEXT("[Hit] %s's %s touched %s on %s at %.0f cm/s and did not count: the swing spent its force on %s %s"),
					*Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), *Victim->GetName(), *Part.ToString(), TipVelocity.Size(), *GetNameSafe(StrokeSpentOn[Index].Get()), *StrokeSpentPart[Index].ToString());
				if (!bPassing && !Arm.LodgedIn.IsValid())
				{
					BlockAgainstBody(Arm, 0.f);
				}
				continue;
			}

			// The knuckles of a hand closed on a weapon, turned to the blow, stop it as the weapon itself would.
			if (Victim->Combat && Victim->Combat->IsOnArmedHandFront(Hit.BoneName, Hit.ImpactPoint))
			{
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 && TipVelocity.Size() > MinImpactSpeed, LogAedir, Log, TEXT("[Hit] %s's %s is stopped on the front of %s's %s at %.0f cm/s, no harm done"),
					*Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), *Victim->GetName(), *Hit.BoneName.ToString(), TipVelocity.Size());
				if (HeldItem)
				{
					SpendStroke(Hand, Victim, NAME_None, TEXT("weapon"));
				}
				if (!bPassing && !Arm.LodgedIn.IsValid())
				{
					BlockAgainstBody(Arm, 0.f);
				}
				continue;
			}

			// Come down along the other's blade just now onto the hand that holds it, the blade is caught on its cross.
			if (HeldItem && IsCaughtOnCross(Victim, Hit.BoneName, Hit.ImpactPoint, Now))
			{
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Hit] %s's %s slides down %s's blade onto its cross and is caught there, short of its %s, at %.0f cm/s"),
					*Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), *Victim->GetName(), *Hit.BoneName.ToString(), TipVelocity.Size());
				SpendStroke(Hand, Victim, NAME_None, TEXT("weapon"));
				if (!bPassing && !Arm.LodgedIn.IsValid())
				{
					BlockAgainstBody(Arm, 0.f);
				}
				continue;
			}

			// Still in a cut it has made, the edge is not pushed back out of it however slow it has become.
			if (HeldItem)
			{
				const UPrimitiveComponent* ItemBody = Cast<UPrimitiveComponent>(HeldItem->GetRootComponent());
				if (UAedirSkinPassSubsystem* Skin = World->GetSubsystem<UAedirSkinPassSubsystem>(); Skin && ItemBody)
				{
					Skin->KeepIn(ItemBody->GetBodyInstance(NAME_None, false), Victim->GetMesh()->GetBodyInstance(Hit.BoneName), AedirSkinPassSeconds);
				}
			}
			const float RelativeSpeed = FMath::Max(0.f, static_cast<float>(FVector::DotProduct(TipVelocity - Victim->GetVelocity(), -Hit.ImpactNormal)));
			// The speed it came in at: stopped against the body (by the physics, or by the arm holding it there), the frame it
			// touches shows it slow, though it arrived fast a moment before.
			float CameInSpeed = RelativeSpeed;
			for (const TPair<double, FVector>& Entry : RecentStrikeVelocity[HandIndex(Hand)])
			{
				CameInSpeed = FMath::Max(CameInSpeed, static_cast<float>(FVector::DotProduct(Entry.Value - Victim->GetVelocity(), -Hit.ImpactNormal)));
			}
			// A bare fist strikes too with a share of how fast it slides over the skin now (FistSlideStrikeShare), only while it
			// is not drawn back off it. The fist's own going counts, against the body as a whole: a limb of the other's flung
			// past it fast is no blow of the fist's.
			const UAedirFistArms* Punching = HeldItem ? nullptr : Creature->FindComponentByClass<UAedirFistArms>();
			const bool bPunchingHand = Punching && Punching->GetPunch() >= FistSlideMinPunch && Punching->GetPunchSlot() == (Hand == EAedirHand::Right ? 1 : 0);
			if (bPunchingHand && FistSlideStrikeShare > 0.f)
			{
				const FVector OnPart = TipVelocity - Victim->GetVelocity();
				const float IntoPart = static_cast<float>(FVector::DotProduct(OnPart, -Hit.ImpactNormal));
				if (IntoPart > -0.2f * static_cast<float>(OnPart.Size()))
				{
					const float Slide = FMath::Clamp(FistSlideStrikeShare, 0.f, 1.f) * static_cast<float>(FVector::VectorPlaneProject(OnPart, Hit.ImpactNormal).Size());
					CameInSpeed = FMath::Max(CameInSpeed, FMath::Max(IntoPart, 0.f) + Slide);
				}
			}
			// A blade that has stayed against the body since it last struck presses or grinds; only one that comes off
			// and strikes again lands a new blow.
			// A cut that goes on from one part of the body into another lands on each: only the same part waits out the
			// cooldown, and only it counts as the blade still resting where it was.
			// A fist or blade resting against the body that is driven in again from rest (it had all but stopped against it and
			// now comes in fast) lands a new blow too: a punch thrown from against a guard arm still hits.
			const float MinSpeed = HeldItem ? MinImpactSpeed : FMath::Min(MinImpactSpeed, AedirFistMinImpactSpeed);
			const bool bDrivenAgain = TouchSpeed[Index] < MinSpeed * AedirRestingIntoShare && CameInSpeed >= MinSpeed;
			UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() > 1 && !HeldItem, LogAedir, Log, TEXT("[FistTouch] t %.3f %s's %s on %s's %s: going %.0f cm/s, %.0f into it now, came in %.0f (with the slide), %.0f into it the touch before, %.3f s ago%s"),
				Now, *Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), *Victim->GetName(), *Hit.BoneName.ToString(), TipVelocity.Size(), RelativeSpeed, CameInSpeed, TouchSpeed[Index],
				TouchVictim[Index].Get() == Victim ? Now - TouchTime[Index] : -1.0, bDrivenAgain ? TEXT(", driven in again") : TEXT(""));
			const bool bFreshContact = TouchVictim[Index].Get() != Victim || TouchPart[Index] != Part || Now - TouchTime[Index] > AedirFreshContactSeconds || bDrivenAgain;
			// An edge that touches the skin hard enough, or one going on through a cut, cuts it where it goes, whether the blow
			// counts again or not; swept again by the other hand on the same weapon, or in a later step of this tick, it cuts
			// there only once. When the blow itself lands there now, the edge waits for it: a blow that opens a wound there is
			// the cut, and the edge only goes on from it; one that glances or opens nothing leaves the edge to cut as it slides.
			const bool bBlowLands = !IsImpactOnCooldown(Hand, HitActor, Now, Part) && CameInSpeed >= MinSpeed && bFreshContact && CameInSpeed <= AedirImpactMaxSpeed;
			const bool bInCut = bPassing || Arm.LodgedIn.IsValid();
			if (!bBlowLands && TakeTickStrike(Hand, HeldItem, Victim, Part, true))
			{
				SliceAlong(Hand, Victim, Hit, TipVelocity, BladeDir, Now, CameInSpeed, MassEff, bInCut);
			}
			TouchVictim[Index] = Victim;
			TouchPart[Index] = Part;
			TouchTime[Index] = Now;
			TouchSpeed[Index] = RelativeSpeed;
			if (IsImpactOnCooldown(Hand, HitActor, Now, Part) || CameInSpeed < MinSpeed || !bFreshContact)
			{
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 && TipVelocity.Size() > MinImpactSpeed, LogAedir, Log, TEXT("[Hit] %s's %s touched %s on %s at %.0f cm/s (%.0f into it) and did not count: %s"),
					*Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), *Victim->GetName(), *Part.ToString(), TipVelocity.Size(), CameInSpeed,
					IsImpactOnCooldown(Hand, HitActor, Now, Part) ? TEXT("struck there just before") : !bFreshContact ? TEXT("still resting against it") : TEXT("too slow into it"));
				if (!bPassing && !Arm.LodgedIn.IsValid())
				{
					BlockAgainstBody(Arm, 0.f);
				}
				continue;
			}
			// Faster than any arm can move is a body that was just put somewhere else, not a blow.
			if (CameInSpeed > AedirImpactMaxSpeed)
			{
				continue;
			}

			RegisterImpact(Hand, Victim, Now, Part);
			// The same blow already landed this tick from the other hand on this weapon: this hand takes it as its own (it waits
			// out the cooldown and its stroke is spent), but the body is not struck by it twice.
			if (!TakeTickStrike(Hand, HeldItem, Victim, Part, false))
			{
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Hit] %s's %s reached %s on %s at %.0f cm/s, the same blow already landed this tick"),
					*Creature->GetName(), Hand == EAedirHand::Right ? TEXT("right") : TEXT("left"), *Victim->GetName(), *Part.ToString(), CameInSpeed);
				if (HeldItem)
				{
					SpendStroke(Hand, Victim, Part, TEXT("body"));
				}
				continue;
			}
			// What lands is the weapon at the speed of the part that struck, and the arm only at the speed of the hand behind
			// it: the forearm does not fly at the speed of a sword's point. Faster than any arm can really swing counts as that.
			const float HandSpeed = static_cast<float>(FromVelocity.Size());
			const float PointSpeed = FMath::Max(static_cast<float>(TipVelocity.Size()), 1.f);
			const float WeaponKg = HeldItem ? HeldItem->Weight : 0.f;
			// The steel that lands at the point struck: the weapon turning about its middle of weight gives way there.
			float SteelKg = WeaponKg;
			if (HeldItem && HeldItem->GetWeaponLength() > 0.f)
			{
				const bool bHeadHeavy = HeldItem->GetDamageType() == EAedirDamageType::Blunt && !IsPolearm(HeldItem);
				const float Pommel = HeldItem->GetPommelBelowGripCm();
				const float Whole = HeldItem->GetWeaponLength() + Pommel;
				const float Middle = -Pommel + Whole * (bHeadHeavy ? HeadHeavyBalanceShare : WeaponBalanceShare);
				const float UpWeapon = static_cast<float>(FVector::DotProduct(Hit.ImpactPoint - HeldItem->GetGripWorld(), HeldItem->GetActorForwardVector()));
				const float Turning = FMath::Max(Whole * static_cast<float>(bHeadHeavy ? WeaponTurnRadiusShare.Y : WeaponTurnRadiusShare.X), 1.f);
				SteelKg = WeaponKg * FMath::Lerp(1.f, 1.f / (1.f + FMath::Square((UpWeapon - Middle) / Turning)), WeaponPointMassShare);
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Hit] struck %.0f cm up the weapon from its grip (weight's middle at %.0f), %.2f of its %.2f kg lands there"), UpWeapon, Middle, SteelKg, WeaponKg);
			}
			const float MassAtPoint = FMath::Min(SteelKg + (MassEff - WeaponKg) * WeaponArmMassShare * FMath::Square(FMath::Min(HandSpeed / PointSpeed, 1.f)), MassEff);
			const float StruckSpeed = FMath::Min(CameInSpeed, AedirImpactCountedMaxSpeed);
			ApplyCreatureImpact(Hand, Arm, Victim, Hit, TipVelocity, StruckSpeed, HeldItem ? MassAtPoint : MassEff, AxialAlignment);
			if (TakeTickStrike(Hand, HeldItem, Victim, Part, true) && !bBlowOpenedWound)
			{
				SliceAlong(Hand, Victim, Hit, TipVelocity, BladeDir, Now, CameInSpeed, MassEff, bInCut);
			}
			if (HeldItem)
			{
				SpendStroke(Hand, Victim, Part, TEXT("body"));
			}
			continue;
		}

		if (IsImpactOnCooldown(Hand, HitActor, Now))
		{
			continue;
		}

		UPrimitiveComponent* HitComponent = Hit.GetComponent();
		if (AAedirTrainingDummy* Dummy = Cast<AAedirTrainingDummy>(HitActor))
		{
			const float DummySpeed = static_cast<float>(TipVelocity.Size());
			if (DummySpeed >= MinImpactSpeed)
			{
				RegisterImpact(Hand, Dummy, Now);
				if (HeldItem)
				{
					SpendStroke(Hand, Dummy, NAME_None, TEXT("dummy"));
				}
				Dummy->ReceiveStrike(HitComponent, Hit.ImpactPoint, TipVelocity, Arm.WeaponDir, ComputeImpactEnergy(MassEff, DummySpeed), HeldItem && HeldItem->GetDamageType() == EAedirDamageType::Slash);
				Arm.HandVelocity *= AedirImpactRecoilScale;
			}
			continue;
		}

		if (!HitComponent || !HitComponent->IsSimulatingPhysics())
		{
			continue;
		}

		const float RelativeSpeed = FMath::Max(0.f, static_cast<float>(FVector::DotProduct(TipVelocity - HitComponent->GetComponentVelocity(), -Hit.ImpactNormal)));
		if (RelativeSpeed < MinImpactSpeed)
		{
			continue;
		}

		RegisterImpact(Hand, HitActor, Now);
		ApplyPhysicsImpact(Arm, Hit, HitComponent, RelativeSpeed, MassEff);
		KnockDustOnWorld(Hit, -TipVelocity.GetSafeNormal(), ComputeImpactEnergy(MassEff, RelativeSpeed), HeldItem != nullptr, HeldItem ? TEXT("weapon on a loose thing") : TEXT("fist on a loose thing"));
		if (HeldItem)
		{
			SpendStroke(Hand, HitActor, NAME_None, TEXT("thing"));
		}
	}
}

void UAedirCombatComponent::DevFistBlow(AAedirCreature* Victim, FName Bone, float SpeedCmPerSec)
{
	if (!Victim || !Victim->GetMesh() || !IsAuthoritative() || GetHeldItem(EAedirHand::Right))
	{
		return;
	}
	const FVector Out = Victim->GetActorForwardVector();
	FHitResult Hit;
	Hit.BoneName = Bone;
	Hit.ImpactPoint = Victim->GetMesh()->GetBoneLocation(Bone) + Out * 10.f;
	Hit.ImpactNormal = Out;
	ApplyCreatureImpact(EAedirHand::Right, GetArm(EAedirHand::Right), Victim, Hit, -Out * SpeedCmPerSec, SpeedCmPerSec, GetArmTotalMass(EAedirHand::Right), 0.f);
}

void UAedirCombatComponent::PushFriend(AAedirCreature* Victim, FName Bone, EAedirBodyZone Zone, const FVector& Location, const FVector& Motion, float Energy, float MassKg, float Speed) const
{
	if (Victim->Balance)
	{
		FAedirImpactInfo Impact;
		Impact.Bone = Bone;
		Impact.Zone = Zone;
		Impact.EnergyJoules = Energy * AedirImpactBodyEnergyShare;
		Impact.Direction = Motion.GetSafeNormal();
		Impact.Location = Location;
		Impact.MassKg = MassKg;
		Impact.RelativeSpeed = Speed;
		Victim->Balance->ApplyHitReaction(Impact);
	}
	UE_LOG(LogAedir, Log, TEXT("Impact: %s pushed %s, a friend, on %s: no harm"), *Creature->GetName(), *Victim->GetName(), *Bone.ToString());
}

void UAedirCombatComponent::ApplyCreatureImpact(EAedirHand Hand, FAedirArmDynamics& Arm, AAedirCreature* Victim, const FHitResult& Hit, const FVector& TipVelocity, float RelativeSpeed, float MassEff, float AxialAlignment)
{
	bBlowOpenedWound = false;
	AAedirItemActor* HeldItem = GetHeldItem(Hand);
	// The way the weapon itself lies, as it is held now: the arm's own model of it lags behind a blade the fists swing.
	const FVector BladeAxis = HeldItem ? HeldItem->GetActorForwardVector() : Arm.WeaponDir;
	// A blow that met the body's capsule still lands on whatever part of the body is closest to where it struck.
	const FName Bone = !Hit.BoneName.IsNone() || !Victim->GetMesh() ? Hit.BoneName : Victim->GetMesh()->FindClosestBone(Hit.ImpactPoint);
	const EAedirBodyZone Zone = ClassifyBodyZone(Bone);
	// A friend struck is only pushed: no harm, no wound, and no quarrel.
	if (Creature->IsFriendOf(Victim))
	{
		PushFriend(Victim, Bone, Zone, Hit.ImpactPoint, TipVelocity, ComputeImpactEnergy(MassEff, RelativeSpeed), MassEff, RelativeSpeed);
		return;
	}
	const EAedirDamageType DamageType = HeldItem ? HeldItem->GetDamageType() : EAedirDamageType::Blunt;
	// The stronger the arm, the more weight behind the blow.
	MassEff *= GetStrengthBlowScale();
	const float Energy = ComputeImpactEnergy(MassEff, RelativeSpeed);
	// The armour where it landed, for the way it landed: an edge, a point driven in along the blade, or a blunt blow. Bare
	// places (the face under an open helmet, the neck, under the arms, the hands) take it all.
	const bool bPointFirst = HeldItem && DamageType != EAedirDamageType::Blunt && AxialAlignment >= AedirLodgeThrustAlignment;
	// A blade or an axe that meets the body with its flat strikes like a club: it bruises and can break bones, but cuts nothing.
	bool bFlat = false;
	if (HeldItem && DamageType != EAedirDamageType::Blunt && !bPointFirst)
	{
		const FVector FlatNormal = HeldItem->GetFlatNormalWorld();
		const FVector Across = FVector::VectorPlaneProject(TipVelocity, BladeAxis).GetSafeNormal();
		bFlat = !FlatNormal.IsNearlyZero() && !Across.IsNearlyZero() && FMath::Abs(FVector::DotProduct(Across, FlatNormal)) > AedirFlatStrikeShare;
	}
	EAedirDamageType Landed = bFlat ? EAedirDamageType::Blunt : DamageType;
	const EAedirDamageType StruckAs = bPointFirst ? EAedirDamageType::Pierce : Landed;
	const FAedirArmorHit Armour = Victim->Interaction ? Victim->Interaction->GetArmorAt(Bone, Hit.ImpactPoint, StruckAs) : FAedirArmorHit();
	float VictimZoneProtection = Armour.Protection;
	// An edge on mail or plate does not cut it, short of a blow past what the metal takes (BladeMailJoules, BladePlateJoules):
	// it lands as a blunt blow through it, bruising and breaking what is under it by what the metal lets through of a blunt
	// blow.
	const bool bMetalWorn = Armour.bCovered && Armour.Material != EAedirArmorMaterial::Soft;
	const bool bMetalStopsEdge = HeldItem && bMetalWorn && StruckAs == EAedirDamageType::Slash && Energy < (Armour.Material == EAedirArmorMaterial::Plate ? BladePlateJoules : BladeMailJoules);
	if (bMetalStopsEdge)
	{
		Landed = EAedirDamageType::Blunt;
		VictimZoneProtection = Victim->Interaction->GetArmorAt(Bone, Hit.ImpactPoint, EAedirDamageType::Blunt).Protection;
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Armour] %s's %s does not cut through %s's %s at %.0f J: %.0f%% of it lands through it blunt"), *Creature->GetName(), *HeldItem->GetName(), *Victim->GetName(),
			Armour.Material == EAedirArmorMaterial::Plate ? TEXT("plate") : TEXT("mail"), Energy, (1.f - VictimZoneProtection) * 100.f);
	}
	const float ArmorFactor = 1.f - VictimZoneProtection;
	UE_CLOG(Victim->Interaction && Victim->Interaction->HasWornArmor(), LogAedir, Log, TEXT("Armour: %s on %s took %.0f%% (%s)"),
		StruckAs == EAedirDamageType::Slash ? TEXT("edge") : StruckAs == EAedirDamageType::Pierce ? TEXT("point") : TEXT("blunt"), *Bone.ToString(), VictimZoneProtection * 100.f,
		!Armour.bCovered ? TEXT("bare") : Armour.Material == EAedirArmorMaterial::Plate ? TEXT("plate") : Armour.Material == EAedirArmorMaterial::Mail ? TEXT("mail") : TEXT("padding"));
	// Metal takes the blow and bends: the piece is battered for the next one, plate shows the dent where it landed, and a
	// helmet struck hard enough is knocked off the head.
	if (AAedirItemActor* Piece = Cast<AAedirItemActor>(Armour.PieceActor.Get()); Piece && Armour.bCovered && IsAuthoritative())
	{
		Piece->TakeArmorBlow(Energy);
		if (Armour.Material == EAedirArmorMaterial::Plate && Energy > AedirDentShowJoules)
		{
			MulticastArmourDent(Victim, Bone, Hit.ImpactPoint, Hit.ImpactNormal, Energy);
		}
		if (Piece->ArmorZone == EAedirBodyZone::Head && Victim->Interaction && FMath::FRand() < FMath::Clamp((Energy - AedirHelmetOffFromJoules) / AedirHelmetOffSpreadJoules, 0.f, AedirHelmetOffMaxChance))
		{
			Victim->Interaction->KnockOffWorn(Piece, TipVelocity.GetSafeNormal() * AedirHelmetOffSpeed + FVector(0.f, 0.f, AedirHelmetOffLift));
		}
	}
	// A blow to the head shakes the senses by what of it gets through: a helmet turns an edge, but the jolt of the blow
	// reaches the head under it all the same, half through plate.
	if (Zone == EAedirBodyZone::Head && Victim->Stats)
	{
		const float Jolt = Victim->Interaction ? Victim->Interaction->GetArmorAt(Bone, Hit.ImpactPoint, EAedirDamageType::Blunt).Protection : 0.f;
		const float Lost = FMath::Max(Energy * (1.f - Jolt) - SensesFreeJoules, 0.f) * SensesPerJoule;
		Victim->Stats->LoseConsciousness(Lost);
		UE_CLOG(Lost > 1.f, LogAedir, Log, TEXT("[Senses] %s took %.0f to the head, senses %.0f"), *Victim->GetName(), Lost, Victim->Stats->Consciousness);
	}
	// Only a real blow hurts: a touch, blades resting on each other or bodies rubbing shake the balance and do no harm; from
	// there the harm grows smoothly to the full of a hard blow.
	const float Harm = HeldItem ? FMath::SmoothStep(WeaponNoHarmJoules, FMath::Max(WeaponFullHarmJoules, WeaponNoHarmJoules + 1.f), Energy * ArmorFactor)
		: FMath::SmoothStep(FistNoHarmJoules, FMath::Max(FistFullHarmJoules, FistNoHarmJoules + 1.f), Energy * ArmorFactor);
	// A fist hurts the head; on the body it takes the wind more than the life.
	float FistShare = 1.f;
	if (!HeldItem)
	{
		FistShare = Zone == EAedirBodyZone::Head ? FistHeadShare : Zone == EAedirBodyZone::Arm ? FistArmShare : Zone == EAedirBodyZone::Leg ? FistLegShare : FistTrunkShare;
	}
	// A blow to the chest or the belly takes the wind, a fist's more than a weapon's.
	TakeWind(Victim, Zone, Energy * ArmorFactor * (HeldItem ? WeaponBodyStaminaPerJoule : FistBodyStaminaPerJoule));
	const float FlatDamage = (HeldItem ? HeldItem->GetDamage() : FistDamage) * Harm * FistShare;

	// One blow to the body or a limb leaves the victim alive however hard it was; only the head can be finished at once.
	// The weapon's own share has already been weighed by how hard the blow was; weighing it again would leave a solid blow
	// short of full strength next to nothing.
	const float RawDamage = (Energy * (HeldItem ? WeaponEnergyDamageScale : ImpactDamageScale) * ComputeDamageTypeFactor(Landed, AxialAlignment) * GetZoneDamageMultiplier(Zone) * ArmorFactor * Harm * FistShare + FlatDamage)
		* (HeldItem ? WeaponDamageShare : 1.f);
	// How far an edge or a point gets depends on how fast it came: short of enough it glances off, between it bites and
	// sticks, past it it goes on through.
	float CutJoules = AedirCutTorsoJoules;
	switch (Zone)
	{
	case EAedirBodyZone::Head: CutJoules = AedirCutHeadJoules; break;
	case EAedirBodyZone::Arm: CutJoules = AedirCutArmJoules; break;
	case EAedirBodyZone::Leg: CutJoules = AedirCutLegJoules; break;
	default: break;
	}
	const bool bEdged = HeldItem && (Landed == EAedirDamageType::Slash || Landed == EAedirDamageType::Pierce);
	const float CutShare = Energy * ArmorFactor / CutJoules * FMath::FRandRange(1.f - AedirCutLuck, 1.f + AedirCutLuck);
	// An edge fast enough to go through the muscle to the bone does not glance off.
	const float EdgeSpeed = FMath::Max(RelativeSpeed, static_cast<float>((TipVelocity - Victim->GetVelocity()).Size()));
	// What was worn over it takes its share of the blow first, then each layer the edge gets through: it reaches only as deep
	// as the blow pays for.
	const float Worn = !Armour.bCovered ? 0.f : Armour.Material == EAedirArmorMaterial::Plate ? BladePlateJoules : Armour.Material == EAedirArmorMaterial::Mail ? BladeMailJoules : BladePaddingJoules;
	const float Behind = Energy - Worn;
	const int32 PaidLevel = Behind > BladeSkinJoules + BladeMuscleJoules ? 2 : Behind > BladeSkinJoules ? 1 : 0;
	const int32 CutLevel = Victim->Wounds && Landed == EAedirDamageType::Slash && HeldItem && !bPointFirst
		? FMath::Min(Victim->Wounds->GetCutLevel(EdgeSpeed, VictimZoneProtection), PaidLevel) : 0;
	const bool bGlance = bEdged && CutLevel < 2 && CutShare < AedirCutGlanceShare;
	const float DamageShare = bGlance ? AedirGlanceDamageShare : 1.f;
	// No one blow takes more than a share of a body's health, the head a larger one.
	const float MaxShare = Zone == EAedirBodyZone::Head ? HeadBlowMaxHealthShare : BlowMaxHealthShare;
	const float Damage = DamageShare * (!Victim->Stats ? RawDamage : FMath::Min(RawDamage, Victim->Stats->GetMaxHealth() * MaxShare));
	const float AppliedDamage = Victim->ReceiveCreatureDamage(Damage, HeldItem ? EAedirHarm::Blow : Zone == EAedirBodyZone::Head ? EAedirHarm::HeadKnock : EAedirHarm::Knock);
	// A heavy enough blow to the head knocks out a body that lives through it.
	if (Zone == EAedirBodyZone::Head && Victim->Stats)
	{
		Victim->Stats->TakeHeadBlow(AppliedDamage);
	}
	// Landing it, the one who plays the striker feels the weight of the hit.
	if (AAedirPlayerCharacter* Striker = Cast<AAedirPlayerCharacter>(Creature))
	{
		Striker->ShakeViewFromStrike(AppliedDamage);
	}

	EAedirLimb Limb = EAedirLimb::LeftArm;
	if (Victim->Combat && GetBoneLimb(Bone, Limb))
	{
		Victim->Combat->ApplyLimbInjury(Limb, Damage * AedirImpactInjuryPerDamage);
		// A blow that gets through to the long bones of a limb hard enough breaks them; one on the hand or the collarbone
		// spends half of itself on the small bones there. A strong body's bones take more.
		// Only a blunt blow breaks: a mace, a fist, the back of an axe or a blade that struck flat or glanced. An edge that
		// bites cuts instead.
		// Only what is blunt itself breaks: a fist, a mace, a club. A blade, on its edge, its flat or glancing, does not.
		const bool bCrushing = !HeldItem || HeldItem->GetDamageType() == EAedirDamageType::Blunt;
		if (bCrushing && Victim->Wounds && IsAuthoritative() && !(Victim->Stats && Victim->Stats->bInvulnerable))
		{
			const bool bLeg = Limb == EAedirLimb::LeftLeg || Limb == EAedirLimb::RightLeg;
			const FString BoneName = Bone.ToString();
			const float Reach = BoneName.StartsWith(TEXT("hand")) || BoneName.StartsWith(TEXT("clavicle")) || BoneName.StartsWith(TEXT("foot")) ? BlowBreakEndShare : 1.f;
			const float Through = Energy * Reach * (1.f - (Victim->Interaction ? Victim->Interaction->GetArmorAt(Bone, Hit.ImpactPoint, EAedirDamageType::Blunt).Protection : 0.f));
			// Which long bone takes it, and how much it takes for a body that strong.
			const FVector2D& Holds = BoneName.StartsWith(TEXT("upperarm")) ? BlowBreakUpperArmJoulesMinMax
				: BoneName.StartsWith(TEXT("thigh")) || BoneName.StartsWith(TEXT("pelvis")) ? BlowBreakThighJoulesMinMax
				: bLeg ? BlowBreakShinJoulesMinMax : BlowBreakForearmJoulesMinMax;
			const float Breaks = FMath::GetMappedRangeValueClamped(BlowBreakStrengthMinMax, Holds, Victim->Stats ? Victim->Stats->Strength : 10.f);
			// Broken where it struck, and only from there out: a hand, a forearm, or the arm from the upper arm.
			if (Through > Breaks && Victim->Wounds->BreakLimb(Limb, FMath::Max(UAedirWoundComponent::GetBoneBreakLevel(Bone), 1)))
			{
				UAedirSfxSubsystem::Play(this, EAedirSfx::Bone, Hit.ImpactPoint, 1.f);
			}
		}
	}
	// A blunt blow that gets through to the neck hard enough breaks it, and the body dies of it at once.
	if (Bone.ToString().StartsWith(TEXT("neck")) && (!HeldItem || HeldItem->GetDamageType() == EAedirDamageType::Blunt) && IsAuthoritative() && Victim->Stats
		&& !Victim->Stats->bInvulnerable && !Victim->Stats->IsDead())
	{
		const float Through = Energy * (1.f - (Victim->Interaction ? Victim->Interaction->GetArmorAt(Bone, Hit.ImpactPoint, EAedirDamageType::Blunt).Protection : 0.f));
		const float Sturdy = FMath::Clamp(Victim->Stats->Strength / 10.f, 0.8f, 1.3f);
		if (Through > AedirBreakNeckJoules * Sturdy)
		{
			UE_LOG(LogAedir, Log, TEXT("[Bone] %s's neck breaks under %.0f J."), *Victim->GetName(), Through);
			UAedirSfxSubsystem::Play(this, EAedirSfx::Bone, Hit.ImpactPoint, 1.f);
			Victim->Stats->Die();
		}
	}

	if (Victim->Balance)
	{
		// How hard this kind of blow pushes, as set at the console.
		const float Knock = CombatKnockbackScale(HeldItem, false) * (HeldItem ? WeaponPushShare : FistPushShare);
		FAedirImpactInfo Impact;
		Impact.Bone = Bone;
		Impact.Zone = Zone;
		Impact.EnergyJoules = Energy * AedirImpactBodyEnergyShare * Knock;
		Impact.Direction = TipVelocity.GetSafeNormal();
		Impact.Location = Hit.ImpactPoint;
		Impact.MassKg = MassEff;
		Impact.RelativeSpeed = RelativeSpeed * Knock;
		Impact.bCannotFell = !HeldItem && Zone == EAedirBodyZone::Torso;
		Victim->Balance->ApplyHitReaction(Impact);
	}
	// A solid fist knocks a little dust off the body, back the way it came; a weapon's blow, edge or blunt, less of it.
	if (!HeldItem)
	{
		KnockDust(Hit.ImpactPoint, -TipVelocity.GetSafeNormal(), Energy, TEXT("fist on a body"));
	}
	else
	{
		KnockDustBetween(Hit.ImpactPoint, -TipVelocity.GetSafeNormal(), Energy * AAedirDustPuff::GroundShare(EAedirDustGround::Body), WeaponDustJoulesMinMax, TEXT("weapon on a body"));
	}
	if (AAedirNpc* VictimNpc = Cast<AAedirNpc>(Victim))
	{
		VictimNpc->OnAttackedBy(Creature);
	}
	else
	{
		// Nobody's mind of its own to tell, but those about see it: its followers and close friends come to its help.
		AAedirNpc::TellWitnesses(Victim, Creature);
	}
	UE_LOG(LogAedir, Log, TEXT("Impact: %s hit %s on %s%s, %.0f cm/s, %.1f kg, %.0f J, %.1f damage, balance %.2f, down %d"), *Creature->GetName(), *Victim->GetName(), *Bone.ToString(), bFlat ? TEXT(" with the flat") : TEXT(""), RelativeSpeed, MassEff, Energy, AppliedDamage,
		Victim->Balance ? Victim->Balance->GetBalance() : 1.f, Victim->Balance && Victim->Balance->IsRagdoll() ? 1 : 0);

	// Too little behind the edge to open the skin: it neither cuts nor is heard cutting.
	// Counted on what went into the skin, not on how fast the edge passed over it: a brush along it is too light however fast,
	// and an edge slower than EdgeCutLeastSpeed only presses.
	const bool bEdgeTooLight = Energy * ArmorFactor < EdgeCutLeastJoules || EdgeSpeed < EdgeCutLeastSpeed;
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 && Landed == EAedirDamageType::Slash, LogAedir, Log, TEXT("[EdgeGate] %s on %s: %.1f J into it, %.0f cm/s into it, edge %.0f cm/s, %.2f kg, armour %.2f, glance %d, too light %d, paid to %d"), *Victim->GetName(), *Bone.ToString(), Energy * ArmorFactor, RelativeSpeed, EdgeSpeed, MassEff, ArmorFactor, bGlance ? 1 : 0, bEdgeTooLight ? 1 : 0, PaidLevel);
	bool bCutOpened = false;
	bool bSevered = false;
	if (Victim->Wounds && Landed == EAedirDamageType::Slash && !bGlance && !bEdgeTooLight)
	{
		const FVector CutNormal = FVector::CrossProduct(TipVelocity.GetSafeNormal(), BladeAxis).GetSafeNormal();
		// Only the edge chops: a blade drawn along its own length, or pushed in point first, opens a wound but takes nothing off.
		const float EdgeShare = FMath::Clamp(1.f - FMath::Abs(AxialAlignment), 0.f, 1.f);
		bSevered = Victim->Wounds->TrySever(Bone, Hit.ImpactPoint, CutNormal, TipVelocity, Energy * EdgeShare, VictimZoneProtection);
	}

	if (Victim->Wounds)
	{
		// The blood goes the way the weapon went through the hit, as the swept blade really moved there (the arm's own model
		// of its tip lags behind a blade swung by the fists, and pointed it astray).
		// An edge that glances off bare skin still opens it, shallow; off steel or mail it only bruises what is under it.
		Victim->Wounds->SetStriker(HeldItem ? HeldItem->GetRootComponent() : Creature->GetMesh(), HeldItem ? NAME_None : FName(Hand == EAedirHand::Left ? TEXT("hand_l") : TEXT("hand_r")));
		const bool bMetalOver = Armour.bCovered && Armour.Material != EAedirArmorMaterial::Soft;
		// The edge goes as deep as it came fast along its way through the skin, not only as fast as it came straight in: drawn
		// fast across the skin it cuts as deep as one driven straight in.
		const FVector EdgeMotion = (TipVelocity - Victim->GetVelocity()).GetSafeNormal() * EdgeSpeed * ArmorFactor;
		Victim->Wounds->SetCutWay(EdgeMotion, BladeAxis, CutLevel);
		const float WoundSpeed = CutLevel >= 1 ? EdgeSpeed : RelativeSpeed;
		if (bGlance && Landed == EAedirDamageType::Slash && !bMetalOver)
		{
			// As deep as the blow was hard: a light touch of the edge only marks the skin, or not at all.
			const float Hard = bEdgeTooLight ? 0.f : FMath::SmoothStep(AedirGlanceCutLeastJoules, AedirGlanceCutFullJoules, Energy);
			if (Hard > 0.f)
			{
				bCutOpened = Victim->Wounds->AddSlice(Bone, Hit.ImpactPoint, Hit.ImpactNormal, FMath::Lerp(AedirSliceGlanceSeverityMinMax.X, AedirSliceGlanceSeverityMinMax.Y, FMath::Clamp(CutShare / AedirCutGlanceShare, 0.f, 1.f)) * Hard * ArmorFactor, TipVelocity, WoundSpeed);
				// The glancing edge opened its own shallow cut: that is the edge's cut here this tick.
				bBlowOpenedWound = bCutOpened;
			}
		}
		else
		{
			// An edge too light to cut presses on the skin as a blunt thing would.
			const EAedirDamageType WoundType = bGlance || (bEdgeTooLight && Landed == EAedirDamageType::Slash) ? EAedirDamageType::Blunt : Landed;
			const bool bWounded = Victim->Wounds->AddWound(Bone, Hit.ImpactPoint, Hit.ImpactNormal, WoundType, Energy * DamageShare, VictimZoneProtection, TipVelocity, WoundSpeed);
			bBlowOpenedWound = bWounded;
			bCutOpened = bWounded && WoundType != EAedirDamageType::Blunt && (WoundType != EAedirDamageType::Slash || WoundSpeed >= Victim->Wounds->EdgeCutLeastSpeed);
		}
		Victim->Wounds->SetStriker(nullptr);
		Victim->Wounds->SetCutWay(FVector::ZeroVector, FVector::ZeroVector);
		// A fist or a club landing on a place struck again and again crushes it, and so does an edge stopped on metal.
		if (!HeldItem || HeldItem->GetDamageType() == EAedirDamageType::Blunt || bMetalStopsEdge)
		{
			CrushPlace(Victim, Bone, Hit.ImpactPoint, Hit.ImpactNormal, Energy, VictimZoneProtection);
		}
		// The edge draws on from a cut it opened; a touch that opened none leaves it nothing to draw on.
		if (bCutOpened)
		{
			// What the layers it reached did not take draws the cut on.
			SliceJoulesLeft[HandIndex(Hand)] = Behind - BladeSkinJoules - (CutLevel >= 1 ? BladeMuscleJoules : 0.f) - (CutLevel >= 2 ? BladeBoneJoules : 0.f);
			LastSlicePoint[HandIndex(Hand)] = Hit.ImpactPoint;
			LastSliceVictim[HandIndex(Hand)] = Victim;
			LastSliceTime[HandIndex(Hand)] = GetWorld()->GetTimeSeconds();
		}
	}

	USkeletalMeshComponent* VictimBody = Victim->GetMesh();
	const TCHAR* Outcome = TEXT("stuck");
	// A blade held in the stance is held in what it bit by the stance's own arms (LodgeBladeInBody), not here as well: two
	// holds on their own timers had one turn the blade solid again while the other still held it in the bone.
	const UAedirFistArms* StanceArms = HeldItem ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr;
	const bool bStanceLodges = StanceArms && StanceArms->IsArmed(Hand);
	if (!bEdged)
	{
		// A fist, a haft or a hammer head lands and stops on what it hit.
		BlockAgainstBody(Arm, AedirBluntBounce);
		Outcome = TEXT("blunt");
	}
	else if (bGlance)
	{
		Outcome = TEXT("glanced off");
		// Not enough behind it: the edge skips off and the arm is thrown back.
		BlockAgainstBody(Arm, AedirGlanceBounce);
	}
	else if (bPointFirst && !bSevered && VictimBody && !Bone.IsNone())
	{
		// A point driven in stays in: a hard thrust runs deep, up to half the blade, and has to be pulled back out.
		Outcome = CutShare >= 1.f ? TEXT("ran in deep") : TEXT("stuck");
		const float Depth = FMath::Lerp(AedirLodgeMinDepthCm, FMath::Max(GetEffectiveWeaponLength(Hand) * AedirLodgeMaxDepthShare, AedirLodgeMinDepthCm), FMath::Clamp(CutShare / AedirLodgeDeepShare, 0.f, 1.f));
		if (!bStanceLodges)
		{
			LodgeIn(Arm, VictimBody, Bone, Hit, Arm.WeaponDir, Depth);
		}
	}
	// An edge never goes on through a body: the muscle or the bone stops it, whatever is behind it.
	else if (bSevered || (CutShare >= 1.f && Landed != EAedirDamageType::Slash) || !VictimBody || Bone.IsNone())
	{
		// Clean through: it slows, but the swing carries on through the body.
		Outcome = TEXT("went through");
		Arm.HandVelocity *= AedirCutThroughKeep;
		Arm.PoseAimSpeed *= AedirCutThroughKeep;
		PassVictim[HandIndex(Hand)] = Victim;
		PassUntil[HandIndex(Hand)] = GetWorld()->GetTimeSeconds() + AedirPassThroughSeconds;
	}
	else if (AxialAlignment < AedirLodgeThrustAlignment && !(HeldItem && HeldItem->BodyScale.Y <= AedirLodgeHaftedBoxY && CutShare >= AedirLodgeChopShare))
	{
		// An edge that bit in without going through drags on through the cut, slowed by it, and is not held there: only a point
		// driven in or an axe chopped deep stays in what it struck.
		Outcome = TEXT("dragged through");
		Arm.HandVelocity *= AedirCutBiteKeep;
		Arm.PoseAimSpeed *= AedirCutBiteKeep;
		Arm.WeaponDirSpeed *= AedirCutBiteKeep;
		PassVictim[HandIndex(Hand)] = Victim;
		PassUntil[HandIndex(Hand)] = GetWorld()->GetTimeSeconds() + AedirPassThroughSeconds;
	}
	else
	{
		// An axe's bit chopped in and is held there by what it cut.
		if (!bStanceLodges)
		{
			LodgeIn(Arm, VictimBody, Bone, Hit, TipVelocity, FMath::Lerp(2.f, 9.f, FMath::Clamp(CutShare, 0.f, 1.f)));
		}
	}
	if (HeldItem && Arm.LodgedIn.IsValid())
	{
		HeldItem->SetLodged(true);
	}
	// A blade swung in the stance shows its going: what it went into takes from it. Cut on through skin, muscle or bone it
	// goes on with what each layer left of the blow, catching a moment on the bone; off steel, a blunt blow or the flat it
	// springs back and shudders; a point or a bit stuck in stays.
	if (UAedirFistArms* Fists = HeldItem ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr; Fists && Fists->IsArmed(Hand))
	{
		const bool bMetal = Armour.bCovered && Armour.Material != EAedirArmorMaterial::Soft;
		const bool bCutOn = bSevered || FCString::Strcmp(Outcome, TEXT("went through")) == 0 || FCString::Strcmp(Outcome, TEXT("dragged through")) == 0;
		float Keep = 0.f;
		float Hold = 0.f;
		if (bMetal && (bGlance || !bCutOn))
		{
			Keep = -(Armour.Material == EAedirArmorMaterial::Plate ? BladePlateBounce : BladeMailBounce);
		}
		else if (!bEdged)
		{
			Keep = -BladeBluntBounce;
		}
		else if (bGlance)
		{
			Keep = BladeGlanceKeep;
		}
		else if (bCutOn)
		{
			// Less behind it than the layers it reached take, it stops in the body; cut clean through, it goes on with what is left.
			const float Taken = Worn + BladeSkinJoules + (CutLevel >= 1 || bSevered ? BladeMuscleJoules : 0.f) + (CutLevel >= 2 || bSevered ? BladeBoneJoules : 0.f);
			const float Left = FMath::Sqrt(FMath::Max(1.f - Taken / FMath::Max(Energy, 1.f), 0.f));
			Keep = bSevered ? FMath::Max(Left, BladeFleshLeastKeep) : Left;
			Hold = CutLevel >= 2 || bSevered ? BladeBoneCatchSeconds : 0.f;
		}
		Fists->ResistBlade(Hand, Keep, Hold, bMetal || !bEdged || bGlance ? Energy : Energy * 0.25f, FVector::CrossProduct(BladeAxis, TipVelocity).GetSafeNormal());
		// An edge that cut to the bone without the blow to go through it bites into the bone and stays, as deep as what was
		// left of the blow at the bone and the weight of the blade: an axe or a heavy blade deepest, a light sword least. A
		// point run into the trunk stays between the ribs.
		if (CVarAedirBoneBites.GetValueOnGameThread() != 0 && !bSevered && VictimBody && !Bone.IsNone() && !bMetalStopsEdge)
		{
			float BiteCm = 0.f;
			FVector In = FVector::ZeroVector;
			const float Heavy = HeldItem->IsHafted() ? 1.f : FMath::GetMappedRangeValueClamped(BoneBiteBladeKgMinMax, BoneBiteBladeShareMinMax, HeldItem->Weight);
			// The blow reached the bone if what it had left past the skin and the muscle is more than nothing; how deep the
			// cut is shown (the wound's cut level, by the edge's speed) is the wound's own.
			if (Landed == EAedirDamageType::Slash && !bPointFirst && !bGlance && !bEdgeTooLight && CutLevel >= 1 && PaidLevel >= 2)
			{
				const float AtBone = Behind - BladeSkinJoules - BladeMuscleJoules;
				BiteCm = FMath::Lerp(static_cast<float>(BoneBiteDepthCmMinMax.X), static_cast<float>(BoneBiteDepthCmMinMax.Y), FMath::Clamp(AtBone / FMath::Max(BladeBoneJoules, 1.f), 0.f, 1.f)) * Heavy;
				In = FVector::VectorPlaneProject(TipVelocity - Victim->GetVelocity(), BladeAxis).GetSafeNormal();
			}
			else if (bPointFirst && Zone == EAedirBodyZone::Torso && !bGlance && Behind > BladeSkinJoules + BladeMuscleJoules)
			{
				BiteCm = FMath::Lerp(static_cast<float>(BoneBiteThrustCmMinMax.X), static_cast<float>(BoneBiteThrustCmMinMax.Y), FMath::Clamp(CutShare, 0.f, 1.f));
				In = BladeAxis.GetSafeNormal();
			}
			UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 && BiteCm > 0.f, LogAedir, Log, TEXT("[Lodged] %s's %s on %s's %s: %.0f J left at the bone, bite %.1f cm (blade share %.2f)%s"), *Creature->GetName(), *HeldItem->GetName(), *Victim->GetName(), *Bone.ToString(),
				Behind - BladeSkinJoules - BladeMuscleJoules, BiteCm, Heavy, BiteCm < BoneBiteLeastCm ? TEXT(", too shallow to hold") : TEXT(""));
			if (BiteCm >= BoneBiteLeastCm && !In.IsNearlyZero())
			{
				Fists->LodgeBladeInBody(Hand, VictimBody, Bone, Hit.ImpactPoint, -In, BiteCm);
			}
		}
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[HitFeel] the blade goes on with %.2f of its going%s"), Keep, Hold > 0.f ? TEXT(", caught on the bone a moment") : TEXT(""));
	}
	UE_LOG(LogAedir, Log, TEXT("Cut: %s, share %.2f, at %.0f cm/s %s (%.0f cm/s into it, %.0f%% worn over it%s%s, on %s)"), Outcome, CutShare, EdgeSpeed, CutLevel >= 2 ? TEXT("to the bone") : CutLevel == 1 ? TEXT("to the muscle") : TEXT("no deeper than the skin"),
		RelativeSpeed, VictimZoneProtection * 100.f, bFlat ? TEXT(", the flat") : TEXT(""), bPointFirst ? TEXT(", point first") : TEXT(""), *Bone.ToString());
	// For aedir.HitLog: what the blow met, how fast it came, and how the body struck goes along the blow then and a moment after.
	if (CVarAedirHitLog.GetValueOnGameThread() != 0 && VictimBody && GetWorld())
	{
		const FVector Way = TipVelocity.GetSafeNormal();
		const float GoingThen = static_cast<float>(FVector::DotProduct(VictimBody->GetPhysicsLinearVelocity(TEXT("pelvis")), Way));
		const bool bMetal = Armour.bCovered && Armour.Material != EAedirArmorMaterial::Soft;
		const TCHAR* Met = bMetal ? (Armour.Material == EAedirArmorMaterial::Plate ? TEXT("plate") : TEXT("mail")) : Armour.bCovered ? TEXT("padding") : CutLevel >= 2 ? TEXT("bone") : CutLevel == 1 ? TEXT("muscle") : TEXT("skin");
		const double Then = GetWorld()->GetTimeSeconds();
		UE_LOG(LogAedir, Log, TEXT("[HitFeel] t %.3f %s on %s met %s, %s, point %.0f cm/s, edge %.0f cm/s, %.0f J, body going %.0f cm/s along the blow"), Then, *Victim->GetName(), *Bone.ToString(), Met, Outcome,
			TipVelocity.Size(), EdgeSpeed, Energy, GoingThen);
		const TWeakObjectPtr<USkeletalMeshComponent> Struck = VictimBody;
		FTimerHandle After;
		GetWorld()->GetTimerManager().SetTimer(After, FTimerDelegate::CreateWeakLambda(this, [Struck, Way, GoingThen, Then, this]()
		{
			if (Struck.IsValid())
			{
				const float GoingNow = static_cast<float>(FVector::DotProduct(Struck->GetPhysicsLinearVelocity(TEXT("pelvis")), Way));
				UE_LOG(LogAedir, Log, TEXT("[HitFeel] t %.3f after %.2f s the body goes %.0f cm/s along the blow (%+.0f)"), GetWorld()->GetTimeSeconds(), GetWorld()->GetTimeSeconds() - Then, GoingNow, GoingNow - GoingThen);
			}
		}), 0.1f, false);
	}

	// What the blow sounds like: steel on plate, a point going in, an edge opening skin, or a dull blow on flesh; a hard one
	// is heard in the whole body as well.
	{
		const float Loud = FMath::Clamp(Energy / AedirSfxFullJoules, 0.f, 1.f);
		const FVector At = Hit.ImpactPoint;
		if (Armour.bCovered && Armour.Material != EAedirArmorMaterial::Soft)
		{
			UAedirSfxSubsystem::Play(this, EAedirSfx::Armour, At, Loud);
		}
		// A fist sounds by where it landed, the face, a forearm (wrist and hand with it) or the rest of the body, and by how fast
		// it came in.
		const EAedirSfx FistSound = FistSoundAt(Bone, Zone);
		const float FistSpeedShare = FMath::Clamp((RelativeSpeed - PunchSoundSpeedMin) / FMath::Max(PunchSoundSpeedMax - PunchSoundSpeedMin, 1.f), 0.f, 1.f);
		// A punch is as loud as it is fast, not as the weight behind it: even a light one is clearly heard.
		const float FistLoud = FMath::Lerp(PunchSoundLoudMin, PunchSoundLoudMax, FistSpeedShare);
		if (!bEdged)
		{
			if (HeldItem)
			{
				UAedirSfxSubsystem::Play(this, EAedirSfx::BodyImpact, At, Loud);
			}
			else
			{
				UAedirSfxSubsystem::Play(this, FistSound, At, FistLoud, FistSpeedShare);
			}
		}
		else if (bPointFirst && !bGlance)
		{
			UAedirSfxSubsystem::Play(this, EAedirSfx::Stab, At, Loud);
		}
		else if (bCutOpened || bSevered)
		{
			// An edge is heard slicing only where it opened the skin; glancing off it slices quietly.
			UAedirSfxSubsystem::Play(this, EAedirSfx::Cut, At, bGlance ? FMath::Max(Loud * 0.6f, 0.25f) : Loud);
		}
		else if (!bEdgeTooLight && !(Armour.bCovered && Armour.Material != EAedirArmorMaterial::Soft))
		{
			// Hard enough to be a blow but opening nothing, the edge lands dully on the flesh, as its flat would.
			UAedirSfxSubsystem::Play(this, EAedirSfx::BodyImpact, At, Loud);
		}
		// A heavy point driven in is heard in the whole body as well; an edge is heard only as it cuts.
		if (Energy > AedirSfxHeavyJoules && bEdged && bPointFirst && !bGlance)
		{
			UAedirSfxSubsystem::Play(this, EAedirSfx::BodyImpact, At + FVector(0.f, 0.f, 1.f), Loud * 0.4f);
		}
	}

	if (Creature->Stats)
	{
		Creature->Stats->ConsumeStamina(FMath::Min(Energy * AedirImpactStaminaPerEnergy, AedirImpactStaminaMax));
		if (HeldItem)
		{
			Creature->Stats->AddSkillExperience(EAedirSkill::SingleHandWeapon, AedirArmedSkillExperience);
		}
	}

	OnImpact.Broadcast(Victim, Bone, Energy, AppliedDamage);
	OnHitDealt.Broadcast(Victim, AppliedDamage);
}

void UAedirCombatComponent::ApplyPhysicsImpact(FAedirArmDynamics& Arm, const FHitResult& Hit, UPrimitiveComponent* HitComponent, float RelativeSpeed, float MassEff)
{
	const float Energy = ComputeImpactEnergy(MassEff, RelativeSpeed);
	// However hard the blow, a light prop gets knocked aside and does not fly away.
	const float PropImpulse = FMath::Min(MassEff * RelativeSpeed * AedirImpactPropImpulseScale, HitComponent->GetMass() * AedirPropMaxSpeedChange);
	HitComponent->AddImpulseAtLocation(-Hit.ImpactNormal * PropImpulse, Hit.ImpactPoint);

	Arm.HandVelocity *= AedirImpactRecoilScale;

	if (Creature->Stats)
	{
		Creature->Stats->ConsumeStamina(FMath::Min(Energy * AedirImpactStaminaPerEnergy, AedirImpactStaminaMax));
	}

	OnImpact.Broadcast(Hit.GetActor(), Hit.BoneName, Energy, 0.f);
}

void UAedirCombatComponent::ApplyLimbInjury(EAedirLimb Limb, float Amount)
{
	const int32 Index = static_cast<int32>(Limb);
	if (!IsAuthoritative() || !LimbInjury.IsValidIndex(Index))
	{
		return;
	}

	LimbInjury[Index] = FMath::Clamp(LimbInjury[Index] + Amount, 0.f, 1.f);
}

void UAedirCombatComponent::ClearLimbInjuries()
{
	for (float& Injury : LimbInjury)
	{
		Injury = 0.f;
	}
}

void UAedirCombatComponent::HealLimbInjuries(float DeltaTime)
{
	for (float& Injury : LimbInjury)
	{
		Injury = FMath::Max(0.f, Injury - AedirImpactLimbHealPerSecond * DeltaTime);
	}
}

void UAedirCombatComponent::UpdateAI(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	static const IConsoleVariable* Still = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.NpcStill"));
	// Nor does one that has given up fight.
	if ((Still && Still->GetInt() != 0) || (Creature->Gesture && Creature->Gesture->AreHandsUp()))
	{
		AITarget = nullptr;
		if (bDevGuardWatch)
		{
			WatchForDevGuard(DeltaTime);
		}
		ReleaseAIFistArms();
		ReleaseAIGrab();
		SetGuardInternal(EAedirHand::Left, false);
		SetGuardInternal(EAedirHand::Right, false);
		if (!(Still && Still->GetInt() != 0))
		{
			KeepAwayGivenUp(DeltaTime);
		}
		return;
	}
	// The player gone unseen is let go of on the spot, down or standing, whatever blow was on its way.
	if (CVarAedirNotSeen.GetValueOnGameThread() != 0)
	{
		if (AITarget && AITarget->IsPlayerControlled())
		{
			UE_LOG(LogAedir, Log, TEXT("[Npc] %s lets %s be: the player is not seen"), *Creature->GetName(), *AITarget->GetName());
			AITarget = nullptr;
		}
		if (AIGrudge && AIGrudge->IsPlayerControlled())
		{
			AIGrudge = nullptr;
		}
	}
	AIRetargetTimer -= DeltaTime;
	if (AIRetargetTimer <= 0.f)
	{
		AIRetargetTimer = bAILookShifted ? AedirAIRetargetInterval : AedirAIRetargetInterval * FMath::FRandRange(0.2f, 1.f);
		bAILookShifted = true;
		UpdateAITarget(World->GetTimeSeconds());
	}

	if (AITarget && IsValid(AITarget) && AITarget->Gesture && AITarget->Gesture->HasGivenUp())
	{
		UE_LOG(LogAedir, Log, TEXT("[Gesture] %s leaves %s be: it has given up"), *Creature->GetName(), *AITarget->GetName());
		AITarget = nullptr;
	}
	if (AITarget && (!IsValid(AITarget) || (AITarget->Stats && AITarget->Stats->IsDead())))
	{
		AITarget = nullptr;
	}

	if (!AITarget)
	{
		SetAIFleeing(false);
		ReleaseAIFistArms();
		CancelSwing(EAedirHand::Left);
		CancelSwing(EAedirHand::Right);

		if (IsGuardActive(EAedirHand::Left))
		{
			SetGuardInternal(EAedirHand::Left, false);
		}

		if (IsGuardActive(EAedirHand::Right))
		{
			SetGuardInternal(EAedirHand::Right, false);
		}

		bAIApproaching = false;
		AIAttackTimer = 0.f;
		bAIHadWeapon = false;
		AITactic = EAedirAITactic::Press;
		AIBlowsLeft = FMath::Max(AIFlurryBlowsMin, 1);
		AIComboLeft = 0;
		ReleaseAIGrab();
		return;
	}
	// With bare hands nobody goes on beating one who lies senseless.
	if (AITarget->Stats && (AITarget->Stats->IsKnockedOut() || AITarget->Stats->IsDying()) && !GetHeldItem(EAedirHand::Left) && !GetHeldItem(EAedirHand::Right))
	{
		ReleaseAIFistArms();
		ReleaseAIGrab();
		SetGuardInternal(EAedirHand::Left, false);
		SetGuardInternal(EAedirHand::Right, false);
		return;
	}
	// Getting up nobody strikes; walking after its fall it does not turn to the foe or go after it until it stands again.
	const bool bLowered = Creature->Balance && (Creature->Balance->IsGettingUp() || Creature->Balance->IsRagdoll() || Creature->Balance->IsSettling() || RisingStrikeCalmLeft > 0.f);
	if (!bLowered && bAIGuardWhileReeling && Creature->Balance && Creature->Balance->IsStumbling())
	{
		// Reeling from a blow on its feet: no blow of its own, no step, but the hands keep their guard.
		if (CVarAedirHitLog.GetValueOnGameThread() != 0 && GFrameCounter % 20 == 0)
		{
			UE_LOG(LogAedir, Log, TEXT("[NpcWait] %s reels and holds off, its guard kept up"), *Creature->GetName());
		}
		return;
	}
	if (bLowered || (Creature->Balance && Creature->Balance->IsStumbling()))
	{
		if (CVarAedirHitLog.GetValueOnGameThread() != 0 && GFrameCounter % 20 == 0)
		{
			UE_LOG(LogAedir, Log, TEXT("[NpcWait] %s holds off: getting up %d, down %d, stumbling %d"), *Creature->GetName(), Creature->Balance->IsGettingUp() ? 1 : 0, Creature->Balance->IsRagdoll() ? 1 : 0, Creature->Balance->IsStumbling() ? 1 : 0);
		}
		ReleaseAIFistArms();
		ReleaseAIGrab();
		SetGuardInternal(EAedirHand::Left, false);
		SetGuardInternal(EAedirHand::Right, false);
		return;
	}
	// Gone for something on the ground: the fight waits.
	if (bAIStandAside)
	{
		ReleaseAIFistArms();
		ReleaseAIGrab();
		SetGuardInternal(EAedirHand::Left, false);
		SetGuardInternal(EAedirHand::Right, false);
		return;
	}

	const FVector OwnerLocation = Creature->GetActorLocation();
	// One who is down lies where its body is, not where it stood; it is closed on and struck at down there, bent over it, by
	// the upper body: the chest and the head, not the hips and the legs.
	bAITargetDown = AITarget->Balance && (AITarget->Balance->IsRagdoll() || AITarget->Balance->IsGettingUp());
	const USkeletalMeshComponent* DownBody = bAITargetDown ? AITarget->GetMesh() : nullptr;
	const FVector TargetLocation = DownBody
		? FMath::Lerp(DownBody->GetBoneLocation(TEXT("spine_03")), DownBody->GetBoneLocation(TEXT("head")), AIDownAimHeadShare)
		: AITarget->GetActorLocation();
	const float Distance = static_cast<float>(FVector::Dist2D(OwnerLocation, TargetLocation));
	const bool bStoop = bAITargetDown && Distance < AedirAIStoopCm * static_cast<float>(Creature->GetActorScale3D().X);
	bAIWantsStoop = bStoop;
	if (bStoop && !Creature->bIsCrouched && Creature->CanCrouch())
	{
		// Crouched down over it (as a player holds Ctrl) to reach it with fists or blade.
		bAIStooped = true;
		Creature->Crouch();
		UE_LOG(LogAedir, Log, TEXT("[NpcStoop] %s crouches over %s, down %.0f cm off"), *Creature->GetName(), *GetNameSafe(AITarget.Get()), Distance);
	}
	else if (!bStoop && Creature->bIsCrouched)
	{
		Creature->UnCrouch();
	}

	const float FacingYaw = static_cast<float>((TargetLocation - OwnerLocation).Rotation().Yaw);

	const EAedirHand WeaponHand = GetAIWeaponHand();
	const AAedirItemActor* Weapon = GetHeldItem(WeaponHand);
	const bool bArmed = Weapon && Weapon->ItemClass == EAedirItemClass::Weapon;
	bAIHadWeapon |= bArmed;
	const bool bLeftGone = Creature->Wounds && Creature->Wounds->HasUselessArm(true);
	const bool bRightGone = Creature->Wounds && Creature->Wounds->HasUselessArm(false);
	const bool bCanRearm = Creature->Interaction && Creature->Interaction->FindWaistWeaponSlot() != INDEX_NONE;
	// Its own weapon lying near is gone back for first (AAedirNpc::UpdateFightLoot), the fists kept up meanwhile.
	const AAedirNpc* Npc = Cast<AAedirNpc>(Creature);
	const bool bGoesForOwn = Npc && Npc->MayRearm();
	if ((bLeftGone && bRightGone) || (bAIHadWeapon && !bArmed && !bCanRearm && !bGoesForOwn) || ((bLeftGone || bRightGone) && !bArmed && !bCanRearm))
	{
		// Disarmed or maimed: it turns and runs from the one it was fighting and every friend of that one it can see, running
		// on as long as any of them is in sight; afraid, it runs further on its breath than it would otherwise.
		ReleaseAIFistArms();
		CancelSwing(EAedirHand::Left);
		CancelSwing(EAedirHand::Right);
		SetGuardInternal(EAedirHand::Left, false);
		SetGuardInternal(EAedirHand::Right, false);
		SetAIFleeing(true);
		Creature->SetWantsToRun(true);
		Creature->WalkTowards(OwnerLocation + GetFleeWay(TargetLocation) * AIFleeCm, DeltaTime, AedirAITurnSpeed);
		return;
	}
	SetAIFleeing(false);
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const float Reach = (AedirAIArmReachCm + (bArmed ? Weapon->GetWeaponLength() * AedirAIWeaponReachShare : 0.f)) * Scale;

	UpdateAIWait();
	// Too far off for a fight yet: just get there, hands down.
	if (Distance > FMath::Max(Reach + AedirAIStanceExtraCm * Scale, bAIWaits ? (AIWaitRingCm + AIStandOffBandCm) * Scale : 0.f))
	{
		ReleaseAIFistArms();
		CancelSwing(EAedirHand::Left);
		CancelSwing(EAedirHand::Right);
		SetGuardInternal(EAedirHand::Left, false);
		SetGuardInternal(EAedirHand::Right, false);
		AIStrikePhase = 0;
		AIAttackTimer = 0.f;
		Creature->SetWantsToRun(Distance > AedirAIRunBeyondCm);
		Creature->WalkTowards(TargetLocation, DeltaTime, AedirAITurnSpeed);
		return;
	}

	// Bare fists and a weapon swung on the mouse in the right hand are fought with the player's own fists, the rest the older way.
	// Bare fists and a one-handed blade in the right hand are fought with the player's own fists, the rest the older way.
	UAedirFistArms* Fists = Creature->FindComponentByClass<UAedirFistArms>();
	const bool bFistArms = Fists && CVarAedirNpcFists.GetValueOnGameThread() != 0 && !Creature->IsPlayerControlled()
		&& (!bArmed || (UAedirFistArms::IsFistWeapon(Weapon) && WeaponHand == EAedirHand::Right && (!GetHeldItem(EAedirHand::Left) || GetHeldItem(EAedirHand::Left) == Weapon)));
	if (bFistArms)
	{
		SetGuardInternal(EAedirHand::Left, false);
		SetGuardInternal(EAedirHand::Right, false);
		// A one-handed blade with the other hand free is taken in both hands, as the player can.
		const bool bOtherHandGood = !(Creature->Wounds && Creature->Wounds->HasUselessHand(true));
		if (bArmed && bAITwoHandOneHanders && bOtherHandGood && !Fists->IsTwoHand() && Fists->CanTakeBothHands())
		{
			Fists->SetTwoHand(true);
			UE_LOG(LogAedir, Log, TEXT("[NpcFists] %s takes %s in both hands"), *Creature->GetName(), *GetNameSafe(Weapon));
		}
	}
	else
	{
		ReleaseAIFistArms();
		// A weapon in the stance takes one button, the second would change the hold. Fists both come up.
		if (!IsGuardActive(WeaponHand))
		{
			SetGuardInternal(WeaponHand, true);
		}
		const EAedirHand OtherHand = WeaponHand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left;
		if (IsGuardActive(OtherHand) == bArmed)
		{
			SetGuardInternal(OtherHand, !bArmed);
		}
	}

	// The bodies never come closer than their own width and a little room, the weapon's length when there is one.
	const float BodiesApart = (Creature->GetCapsuleComponent()->GetScaledCapsuleRadius() + (AITarget->GetCapsuleComponent() ? AITarget->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f))
		+ (bArmed ? AedirAIArmedRoomCm : AedirAIUnarmedRoomCm) * Scale;
	// It keeps at a fist's reach bare-handed, at its weapon's reach armed; out of breath it backs off further to rest.
	AIBodiesApartCm = BodiesApart;
	const float FightAt = FMath::Max(bArmed ? Reach * AIWeaponStandOffShare : AIFistStandOffCm * Scale, BodiesApart);
	if (Creature->Stats)
	{
		const float Breath = Creature->Stats->GetStaminaFraction();
		if (!bAIResting && Breath < AIRestBelowStamina)
		{
			bAIResting = true;
			UE_LOG(LogAedir, Log, TEXT("[NpcRest] %s is out of breath (%.0f%%) and backs off, %.0f cm from the foe"), *Creature->GetName(), Breath * 100.f, Distance);
		}
		else if (bAIResting && Breath >= AIRestUntilStamina)
		{
			bAIResting = false;
			UE_LOG(LogAedir, Log, TEXT("[NpcRest] %s has its breath back (%.0f%%), %.0f cm from the foe"), *Creature->GetName(), Breath * 100.f, Distance);
		}
	}
	UpdateAITactic(DeltaTime, Distance, bArmed);
	const bool bPressing = AITactic == EAedirAITactic::Press && !bAIWaits;
	// Bare-handed and done waiting for the next blow, it steps right in to where the fist is thrown from instead of waiting
	// to drift there; armed it comes in to strike only then, and waits out beyond the foe's reach the rest of the time.
	const bool bReadyToThrow = bFistArms && !bAIResting && bPressing && AIMousePhase == 0 && AIMouseTimer >= AIMouseWait;
	float KeepAt = FightAt + (bAIResting ? AIRestBackOffCm * Scale : 0.f) + (bPressing ? 0.f : AITacticOffCm * Scale);
	if (bArmed && !bReadyToThrow && AIMousePhase == 0)
	{
		KeepAt = FMath::Max(KeepAt, Reach * AIArmedWaitShare);
	}
	if (bAIWaits)
	{
		KeepAt = FMath::Max(KeepAt, AIWaitRingCm * Scale);
	}
	if (CVarAedirHitLog.GetValueOnGameThread() != 0 && GetWorld() && GetWorld()->GetTimeSeconds() >= NextAIKeepLogTime)
	{
		NextAIKeepLogTime = GetWorld()->GetTimeSeconds() + 0.5;
		const UAedirFistArms* GuardFists = Creature->FindComponentByClass<UAedirFistArms>();
		UE_LOG(LogAedir, Log, TEXT("[NpcKeep] %s is %.0f cm from %s, keeps %.0f (bodies %.0f), %s, stamina %.0f%%%s, guard %d%d, crouched %d"), *Creature->GetName(), Distance, *AITarget->GetName(), KeepAt, BodiesApart, bArmed ? *GetNameSafe(Weapon) : TEXT("bare-handed"),
			Creature->Stats ? Creature->Stats->GetStaminaFraction() * 100.f : 0.f, bAIResting ? TEXT(", resting") : TEXT(""),
			GuardFists && GuardFists->IsButtonHeld(EAedirHand::Left) ? 1 : IsGuardActive(EAedirHand::Left) ? 1 : 0, GuardFists && GuardFists->IsButtonHeld(EAedirHand::Right) ? 1 : IsGuardActive(EAedirHand::Right) ? 1 : 0, Creature->bIsCrouched ? 1 : 0);
	}
	const float Band = AIStandOffBandCm * Scale;
	// Never into the foe's own body to throw it: the fist goes from where the two bodies only just keep apart.
	const float CloseInPast = bReadyToThrow ? (bArmed ? Reach : FMath::Max((FMath::Max(AIFistThrowFromCm, AIFistStrikeInCm + AedirAIFistStrikeSlackCm) - 2.f) * Scale, BodiesApart)) : KeepAt + Band;
	AIOutOfReachSeconds = Distance > KeepAt + Band + AedirAIPressRunCm * Scale ? AIOutOfReachSeconds + DeltaTime : 0.f;
	if (Distance > CloseInPast)
	{
		// Far off it runs to the foe; near, it walks in, wary of the blow it is walking into. A foe who keeps giving ground out
		// of its reach is gone after at a run.
		const bool bFar = Distance > AICautiousRangeCm * Scale;
		const bool bFoeKeepsOff = AIOutOfReachSeconds >= AIRunAfterOutOfReachSeconds;
		Creature->SetWantsToRun(!bAIResting && Distance > CloseInPast + AedirAIPressRunCm * Scale && (bFar || bFoeKeepsOff));
		Creature->WalkTowards(TargetLocation, DeltaTime, AedirAITurnSpeed);
		// Coming up to where it means to stand it slows, so it arrives there instead of walking on past it into the foe.
		BrakeAIClosing(TargetLocation, (Distance - CloseInPast) * AedirAIArriveRate + AedirAIArriveLeastSpeed * Scale);
	}
	else
	{
		Creature->TurnBodyTo(FacingYaw, DeltaTime, AedirAITurnSpeed);
		// Where it means to stand, it stands: not drifting on into the foe between its blows.
		if (!bReadyToThrow && AIMousePhase == 0)
		{
			BrakeAIClosing(TargetLocation, 0.f);
		}
		if (Distance < KeepAt - Band * 0.6f && !bAITargetDown && !bReadyToThrow && (AIMousePhase == 0 || bArmed))
		{
			Creature->AddMovementInput(Creature->GetActorForwardVector(), -AedirAIBackOffInput * FMath::Clamp((KeepAt - Distance) / Band + 0.4f, 0.f, 1.f));
		}
		// Waiting its moment it goes round the foe, not standing before it.
		if ((AITactic == EAedirAITactic::Circle || bAIWaits) && AIMousePhase == 0)
		{
			Creature->AddMovementInput(Creature->GetActorRightVector(), AICircleInput * AICircleSide);
		}
	}
	// Closer than the two bodies keep apart it gives ground whatever else it is doing, and its feet no longer carry it on
	// into the other: it walks up to a foe, not onto one.
	if (Distance < BodiesApart && !bAITargetDown && Distance > KINDA_SMALL_NUMBER)
	{
		Creature->AddMovementInput(-(TargetLocation - OwnerLocation).GetSafeNormal2D(), FMath::Clamp((BodiesApart - Distance) / FMath::Max(Band, 1.f) + 0.5f, 0.f, 1.f));
		BrakeAIClosing(TargetLocation, 0.f);
	}
	KeepFromFriends(Reach, bArmed);
	// Resting it keeps its guard up and lays hold of no one; it strikes only a foe who has come within reach, and only once
	// it has the breath for it.
	if (bAIResting)
	{
		ReleaseAIGrab();
		if (!bFistArms && !CanAIStrikeWhileResting())
		{
			return;
		}
	}

	if (bFistArms)
	{
		UpdateAIFistArms(Fists, bArmed, Distance, Reach, DeltaTime);
	}
	else if (bArmed)
	{
		if (UpdateAIWeaponStrike(WeaponHand, Distance, Reach, DeltaTime))
		{
			return;
		}
	}
	else
	{
		UpdateAIFistStrike(Distance, Reach, DeltaTime);
	}
}

void UAedirCombatComponent::BrakeAIClosing(const FVector& Toward, float MostSpeed)
{
	// Its feet carry it toward the foe no faster than this; what they carry it aside or away is left as it is.
	UCharacterMovementComponent* Movement = Creature ? Creature->GetCharacterMovement() : nullptr;
	if (!Movement || !Movement->IsMovingOnGround())
	{
		return;
	}
	const FVector Way = (Toward - Creature->GetActorLocation()).GetSafeNormal2D();
	const float Closing = static_cast<float>(FVector::DotProduct(Movement->Velocity, Way));
	const float Most = FMath::Max(MostSpeed, 0.f);
	if (Closing > Most)
	{
		Movement->Velocity -= Way * (Closing - Most);
	}
}

void UAedirCombatComponent::KeepFromFriends(float Reach, bool bArmed)
{
	bAIFriendInWay = false;
	UWorld* World = GetWorld();
	if (!World || !Creature)
	{
		return;
	}
	const float Scale = static_cast<float>(Creature->GetActorScale3D().X);
	const FVector Self = Creature->GetActorLocation();
	const FVector Facing = Creature->GetActorForwardVector().GetSafeNormal2D();
	const float Room = (AIFriendRoomCm + Reach * AIFriendRoomReachShare) * Scale;
	const float ArcCos = FMath::Cos(FMath::DegreesToRadians(bArmed ? AIWeaponArcDegrees : AIFistArcDegrees));
	FVector Away = FVector::ZeroVector;
	const AAedirCreature* InWay = nullptr;
	const bool bDrift = CVarAedirFightCrowd.GetValueOnGameThread() != 0 && AITarget;
	const float OtherRoom = AIOtherFightRoomCm * Scale;
	FVector Drift = FVector::ZeroVector;
	for (const AAedirCreature* Friend : UAedirBodyList::Of(World))
	{
		// People of another fight: neither its foe, nor one going at it, nor one going at the same foe.
		if (bDrift && Friend != Creature && Friend != AITarget && Friend->Combat)
		{
			const AAedirCreature* His = Friend->Combat->GetAITarget();
			const FVector From = (Self - Friend->GetActorLocation()) * FVector(1.0, 1.0, 0.0);
			const float Cm = static_cast<float>(From.Size());
			if (His && His != Creature && His != AITarget && Cm < OtherRoom && Cm > KINDA_SMALL_NUMBER && !(Friend->Stats && (Friend->Stats->IsDead() || Friend->Stats->IsDying() || Friend->Stats->IsKnockedOut())))
			{
				Drift += From / Cm * (1.f - Cm / OtherRoom);
			}
		}
		// One too far off to crowd it or stand in its blow is passed over before anything else is asked of it.
		const FVector To = (Friend->GetActorLocation() - Self) * FVector(1.0, 1.0, 0.0);
		const float Apart = static_cast<float>(To.Size());
		const float Bodies = Friend->GetCapsuleComponent() ? Friend->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
		if (Apart >= Room && Apart >= Reach + Bodies + AIFriendSwingSlackCm * Scale && UAedirBodyList::IsShared())
		{
			continue;
		}
		if (Friend == AITarget || !Creature->IsFriendOf(Friend) || (Friend->Stats && (Friend->Stats->IsDead() || Friend->Stats->IsDying())) || (Friend->Balance && Friend->Balance->IsRagdoll()))
		{
			continue;
		}
		if (Apart < Room && Apart > KINDA_SMALL_NUMBER)
		{
			Away -= To / Apart * (1.f - Apart / Room);
		}
		// A friend beyond the foe, where it stands behind it from here, is not in the way: the blow stops on the foe first.
		bool bBehindFoe = false;
		if (AITarget)
		{
			const FVector ToFoe = (AITarget->GetActorLocation() - Self) * FVector(1.0, 1.0, 0.0);
			const float FoeApart = static_cast<float>(ToFoe.Size());
			bBehindFoe = FoeApart > KINDA_SMALL_NUMBER && Apart > FoeApart + Bodies * 0.5f
				&& FVector::DotProduct(To / FMath::Max(Apart, KINDA_SMALL_NUMBER), ToFoe / FoeApart) > FMath::Cos(FMath::DegreesToRadians(AIFriendBehindFoeDegrees));
		}
		if (!InWay && !bBehindFoe && Apart < Reach + Bodies + AIFriendSwingSlackCm * Scale && Apart > KINDA_SMALL_NUMBER && FVector::DotProduct(To / Apart, Facing) > ArcCos)
		{
			InWay = Friend;
		}
	}
	if (!Away.IsNearlyZero())
	{
		Creature->AddMovementInput(Away.GetClampedToMaxSize(1.0), AIFriendRoomInput);
	}
	if (!Drift.IsNearlyZero())
	{
		Creature->AddMovementInput(Drift.GetClampedToMaxSize(1.0), AIOtherFightInput);
	}
	bAIFriendInWay = InWay != nullptr;
	UE_CLOG(bAIFriendInWay && CVarAedirHitLog.GetValueOnGameThread() != 0 && GFrameCounter % 20 == 0, LogAedir, Log, TEXT("[NpcFriend] %s holds its blow: %s stands where it would go"), *Creature->GetName(), *InWay->GetName());
}

float UAedirCombatComponent::GetAIAggression() const
{
	const AAedirNpc* Npc = Cast<AAedirNpc>(Creature);
	return Npc ? FMath::Clamp(Npc->Aggression, 0.f, 1.f) : 0.5f;
}

void UAedirCombatComponent::SetAITactic(EAedirAITactic Tactic, const TCHAR* Why)
{
	const float Aggression = GetAIAggression();
	AITactic = Tactic;
	AITacticTimer = 0.f;
	if (Tactic == EAedirAITactic::Press)
	{
		AIBlowsLeft = FMath::Clamp(FMath::RoundToInt(FMath::Lerp(static_cast<float>(AIFlurryBlowsMin), static_cast<float>(AIFlurryBlowsMax), Aggression) + FMath::FRandRange(-0.6f, 0.6f)), FMath::Min(AIFlurryBlowsMin, AIFlurryBlowsMax), FMath::Max(AIFlurryBlowsMin, AIFlurryBlowsMax));
	}
	else if (Tactic == EAedirAITactic::Withdraw)
	{
		AITacticOffCm = FMath::FRandRange(AIWithdrawCmMin, AIWithdrawCmMax);
	}
	else
	{
		// Round the side away from a friend that fights the same foe, so the two come at it from both sides.
		AICircleSide = FMath::RandBool() ? 1.f : -1.f;
		const AAedirCreature* Foe = AITarget.Get();
		for (const AAedirCreature* Friend : UAedirBodyList::Of(Foe ? GetWorld() : nullptr))
		{
			if (Friend != Creature && Friend->Combat && Friend->Combat->GetAITarget() == Foe && Friend->IsA<AAedirNpc>() && FVector::Dist2D(Friend->GetActorLocation(), Foe->GetActorLocation()) < 400.f)
			{
				const FVector ToFoe = Foe->GetActorLocation() - Creature->GetActorLocation();
				const FVector ToFriend = Friend->GetActorLocation() - Creature->GetActorLocation();
				AICircleSide = FVector::CrossProduct(ToFoe, ToFriend).Z > 0.0 ? -1.f : 1.f;
				break;
			}
		}
		AITacticTimer = -FMath::Lerp(AICircleSecondsMax, AICircleSecondsMin, Aggression) * FMath::FRandRange(0.7f, 1.3f);
	}
	UE_LOG(LogAedir, Log, TEXT("[NpcTactic] %s %s (%s)%s"), *Creature->GetName(), Tactic == EAedirAITactic::Press ? *FString::Printf(TEXT("goes in for %d blows"), AIBlowsLeft)
		: Tactic == EAedirAITactic::Withdraw ? *FString::Printf(TEXT("draws back %.0f cm"), AITacticOffCm) : *FString::Printf(TEXT("circles to its %s for %.1f s"), AICircleSide > 0.f ? TEXT("right") : TEXT("left"), -AITacticTimer), Why, TEXT(""));
}

void UAedirCombatComponent::NoteAIBlow()
{
	if (AITactic == EAedirAITactic::Press)
	{
		--AIBlowsLeft;
	}
}

void UAedirCombatComponent::PlanAICombo()
{
	// A person plans its run of blows as it starts one.
	const AAedirNpc* Npc = Cast<AAedirNpc>(Creature);
	if (!Npc || AIComboLeft > 0)
	{
		return;
	}
	const FAedirNpcCombo Combo = Npc->PlanCombination(AITarget.Get());
	AIComboBlows = Combo.Blows;
	AIComboLeft = Combo.Blows;
	AIComboThrown = 0;
	AIComboRestShare = Combo.RestShare;
	if (AITactic == EAedirAITactic::Press)
	{
		AIBlowsLeft = Combo.Blows;
	}
}

bool UAedirCombatComponent::ContinueAICombo(float Distance, float Reach)
{
	// A blow of the run has gone: the next follows straight on unless the run is thrown, the foe is out of reach or down, a
	// friend has come into the way or the breath is spent; then the guard is taken again.
	const AAedirNpc* Npc = Cast<AAedirNpc>(Creature);
	if (!Npc || AIComboLeft <= 0)
	{
		return false;
	}
	++AIComboThrown;
	--AIComboLeft;
	const bool bSpent = Creature->Stats && Creature->Stats->GetStamina() < Creature->Stats->GetMaxStamina() * AedirAIRestStaminaShare;
	const TCHAR* Stop = AIComboLeft <= 0 ? TEXT("the run thrown") : bAIFriendInWay ? TEXT("a friend in the way") : bSpent ? TEXT("out of breath")
		: Distance > Reach + Npc->ComboReachSlackCm * static_cast<float>(Creature->GetActorScale3D().X) ? TEXT("the foe out of reach") : AITarget && AITarget->Stats && (AITarget->Stats->IsKnockedOut() || AITarget->Stats->IsDying()) ? TEXT("the foe senseless") : nullptr;
	if (!Stop)
	{
		return true;
	}
	AIComboLeft = 0;
	Npc->LogComboGuard(AIComboThrown, AIComboBlows, Stop, Distance);
	return false;
}

void UAedirCombatComponent::UpdateAITactic(float DeltaTime, float Distance, bool bArmed)
{
	AITacticTimer += DeltaTime;
	const bool bArmFree = AIMousePhase == 0 && (AIStrikePhase == 0 || AIStrikePhase >= 3);
	const AAedirCreature* Foe = AITarget.Get();
	const bool bFoeSpent = Foe && Foe->Stats && Foe->Stats->GetStaminaFraction() < AIFoeSpentStamina;
	const bool bOpening = !bArmed && AIFoeOpenSide != 0 && bAISeizeOpening;
	switch (AITactic)
	{
	case EAedirAITactic::Press:
		if (Creature->Balance && Creature->Balance->GetBalance() < AIWithdrawBelowBalance && bArmFree)
		{
			SetAITactic(EAedirAITactic::Withdraw, TEXT("driven off its balance"));
		}
		else if (AIBlowsLeft <= 0 && bArmFree && !bAITargetDown && !bFoeSpent)
		{
			SetAITactic(EAedirAITactic::Withdraw, TEXT("its blows thrown"));
		}
		break;
	case EAedirAITactic::Withdraw:
		if (bAITargetDown || bOpening)
		{
			SetAITactic(EAedirAITactic::Press, bAITargetDown ? TEXT("the foe is down") : TEXT("an opening"));
		}
		else if (AITacticTimer >= AIWithdrawSecondsMax || Distance >= (bArmed ? 0.f : AIFistStandOffCm) + AITacticOffCm * 0.8f)
		{
			SetAITactic(EAedirAITactic::Circle, TEXT("out of reach"));
		}
		break;
	default:
		if (bAITargetDown || bOpening || bFoeSpent)
		{
			SetAITactic(EAedirAITactic::Press, bAITargetDown ? TEXT("the foe is down") : bOpening ? TEXT("an opening") : TEXT("the foe is spent"));
		}
		else if (AITacticTimer >= 0.f)
		{
			SetAITactic(EAedirAITactic::Press, TEXT("its moment"));
		}
		break;
	}
}

bool UAedirCombatComponent::CanAIStrikeWhileResting() const
{
	return Creature && Creature->Stats && Creature->Stats->GetStaminaFraction() > AIRestStrikeAboveStamina;
}

void UAedirCombatComponent::ReleaseAIFistArms()
{
	UAedirFistArms* Fists = Creature && !Creature->IsPlayerControlled() ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr;
	// A pose held still from the dev tools stays held.
	if (Fists && Fists->IsSteering() && !Fists->IsDevFrozen())
	{
		Fists->SetHeld(EAedirHand::Left, false);
		Fists->SetHeld(EAedirHand::Right, false);
	}
	AIMousePhase = 0;
	AIMouseTimer = 0.f;
}

void UAedirCombatComponent::ReleaseAIGrab()
{
	if (AIGrabSlot != INDEX_NONE && Creature && Creature->Interaction)
	{
		Creature->Interaction->ReleaseBodyGrab(AIGrabSlot == 0 ? EAedirHand::Left : EAedirHand::Right);
	}
	AIGrabSlot = INDEX_NONE;
	AIGrabTimer = 0.f;
}

void UAedirCombatComponent::UpdateAIGrab(bool bArmed, float Distance, float DeltaTime)
{
	UAedirInteractionComponent* Hands = Creature ? Creature->Interaction.Get() : nullptr;
	AAedirCreature* Foe = AITarget.Get();
	if (!Hands || !Foe || !Foe->GetMesh())
	{
		ReleaseAIGrab();
		return;
	}
	AIGrabTimer += DeltaTime;
	if (AIGrabSlot != INDEX_NONE)
	{
		// Held long enough, torn loose, or the two come apart: let go.
		const EAedirHand Hand = AIGrabSlot == 0 ? EAedirHand::Left : EAedirHand::Right;
		if (!Hands->IsGrabbingBody(Hand) || AIGrabTimer > AIGrabHoldSeconds || Distance > AedirAIContactRange * 1.6f || bAITargetDown)
		{
			UE_LOG(LogAedir, Log, TEXT("[NpcGrab] %s lets go of %s after %.1f s"), *Creature->GetName(), *Foe->GetName(), AIGrabTimer);
			ReleaseAIGrab();
		}
		return;
	}
	if (AIGrabTimer < AIGrabEverySeconds || Distance > AedirAIContactRange || bAITargetDown)
	{
		return;
	}
	AIGrabTimer = 0.f;
	if (FMath::FRand() >= AIGrabChance)
	{
		return;
	}
	// Bare-handed either hand; with a small blade the free one; with anything bigger not at all.
	int32 Slot = FMath::RandBool() ? 0 : 1;
	if (bArmed)
	{
		const AAedirItemActor* Blade = GetHeldItem(EAedirHand::Right);
		if (!Blade || Blade->GetWeaponLength() > AIGrabMaxWeaponCm || GetHeldItem(EAedirHand::Left))
		{
			return;
		}
		Slot = 0;
	}
	const EAedirHand Hand = Slot == 0 ? EAedirHand::Left : EAedirHand::Right;
	if (Hands->GetHeldItem(Hand))
	{
		return;
	}
	// The foe's arm nearest that hand.
	const FVector Own = Creature->GetMesh() ? Creature->GetMesh()->GetBoneLocation(Slot == 0 ? TEXT("hand_l") : TEXT("hand_r")) : Creature->GetActorLocation();
	const FVector Left = Foe->GetMesh()->GetBoneLocation(TEXT("lowerarm_l"));
	const FVector Right = Foe->GetMesh()->GetBoneLocation(TEXT("lowerarm_r"));
	const FVector Point = FVector::DistSquared(Own, Left) < FVector::DistSquared(Own, Right) ? Left : Right;
	if (Hands->TryGrabBody(Hand, &Point))
	{
		AIGrabSlot = Slot;
		UE_LOG(LogAedir, Log, TEXT("[NpcGrab] %s takes hold of %s with the %s hand"), *Creature->GetName(), *Foe->GetName(), Slot == 0 ? TEXT("left") : TEXT("right"));
	}
	else
	{
		UE_LOG(LogAedir, Log, TEXT("[NpcGrab] %s reaches for %s's arm %.0f cm off and misses"), *Creature->GetName(), *Foe->GetName(), FVector::Dist(Own, Point));
	}
}

void UAedirCombatComponent::UpdateAIFistArms(UAedirFistArms* Fists, bool bArmed, float Distance, float Reach, float DeltaTime)
{
	// The eyes look at the chest of the one fought: their pitch tips a blade's arc, as the player's view does.
	const USkeletalMeshComponent* Body = Creature->GetMesh();
	const FVector Eyes = Body ? Body->GetBoneLocation(TEXT("head")) : Creature->GetActorLocation();
	const FRotator Look = (GetAITargetPoint(1) - Eyes).Rotation();
	const float LookPitch = FMath::Clamp(FRotator::NormalizeAxis(static_cast<float>(Look.Pitch)), -Fists->BladeLookTiltDownMaxDegrees, Fists->BladeLookTiltUpMaxDegrees);
	if (AController* Mind = Creature->GetController())
	{
		Mind->SetControlRotation(FRotator(LookPitch, Creature->GetActorRotation().Yaw, 0.f));
	}
	// Now and then a hand takes hold of the one fought; the other goes on striking. Not while it rests.
	if (!bAIResting)
	{
		UpdateAIGrab(bArmed, Distance, DeltaTime);
	}
	// The buttons: a blade's hand alone, bare fists both, but not a hand that holds on to the foe.
	const bool bRightUp = AIGrabSlot != 1;
	const bool bLeftUp = !bArmed && AIGrabSlot != 0;
	if (Fists->IsButtonHeld(EAedirHand::Right) != bRightUp)
	{
		Fists->SetHeld(EAedirHand::Right, bRightUp, LookPitch);
	}
	if (Fists->IsButtonHeld(EAedirHand::Left) != bLeftUp)
	{
		Fists->SetHeld(EAedirHand::Left, bLeftUp, LookPitch);
	}

	// How high to strike, as a share of the mouse's way up or down: for a fist from the chest to the part aimed at, for a
	// blade from where the eyes already look. One lying down is struck as low as it goes.
	const auto HeightFor = [&](int32 Part)
	{
		if (bAITargetDown)
		{
			return -1.f;
		}
		const FVector Chest = Body ? (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5 : Eyes;
		const float Pitch = FRotator::NormalizeAxis(static_cast<float>((GetAITargetPoint(Part) - Chest).Rotation().Pitch)) - (bArmed ? LookPitch : 0.f);
		const float Range = Pitch > 0.f ? (bArmed ? Fists->BladeArcUpDegrees : Fists->ArcUpDegrees) : (bArmed ? Fists->BladeArcDownDegrees : Fists->ArcDownDegrees);
		return FMath::Clamp(Pitch / FMath::Max(Range, 1.f), -1.f, 1.f);
	};
	// The hand on the mouse moves it towards a place at a speed, in shares of its whole way a second; the arms follow it
	// with their weight, as the player's do.
	const FVector2D Aim = Fists->GetMouseAim();
	const auto MoveTo = [&](const FVector2D& Goal, float Speed)
	{
		const FVector2D Way = Goal - Aim;
		const float Step = Speed * DeltaTime;
		const FVector2D Move = Way.Size() <= Step ? Way : Way.GetSafeNormal() * Step;
		Fists->AddMouse(FVector2D(Move.X * Fists->MouseFieldAcross, Move.Y * Fists->MouseFieldUpDown));
		return Way.Size() <= Step;
	};
	AIMouseTimer += DeltaTime;
	// For the hit log: how the blade lies against the one fought, a few times a second.
	if (CVarAedirHitLog.GetValueOnGameThread() != 0 && bArmed && GFrameCounter % 15 == 0)
	{
		if (const AAedirItemActor* Blade = GetHeldItem(EAedirHand::Right))
		{
			const FVector Toward = (GetAITargetPoint(1) - Blade->GetActorLocation()).GetSafeNormal();
			UE_LOG(LogAedir, Log, TEXT("[NpcReady] %s phase %d, %.0f cm off, mouse %s, blade toward the foe %.2f, up %.2f"), *Creature->GetName(), AIMousePhase, Distance,
				*Fists->GetMouseAim().ToString(), FVector::DotProduct(Blade->GetActorForwardVector(), Toward), Blade->GetActorForwardVector().Z);
		}
	}
	// A fist is thrown stepping in to it.
	const float StepInTo = FMath::Max(AIFistStrikeInCm * AedirAIFistStepInShare * static_cast<float>(Creature->GetActorScale3D().X), AIBodiesApartCm);
	if (!bArmed && AIMousePhase >= 1 && AIMousePhase <= 3 && Distance > StepInTo)
	{
		Creature->AddMovementInput(Creature->GetActorForwardVector(), AedirAIFistStepInput);
	}
	// On guard the mouse is held in the middle, high: bare fists up before the face so the head is covered, a blade at the
	// height of the chest as before.
	const float GuardHeight = bArmed ? HeightFor(1) * 0.5f : FMath::Clamp(FMath::Lerp(HeightFor(1) * 0.5f, HeightFor(0), AIFistGuardHeadShare) + AIFistGuardLift, -1.f, 1.f);
	if (CVarAedirHitLog.GetValueOnGameThread() != 0 && !bArmed && AIMousePhase == 0 && GFrameCounter % 30 == 0 && Body)
	{
		// For the hit log: how high the fists stand against the chin of the one holding them.
		FVector LeftFist, RightFist, Elbow;
		float Up = 0.f;
		Fists->GetArm(EAedirHand::Left, LeftFist, Elbow, Up);
		Fists->GetArm(EAedirHand::Right, RightFist, Elbow, Up);
		const float Chin = static_cast<float>(Body->GetBoneLocation(TEXT("head")).Z);
		// And where the hands really are, against the middle of the skull.
		const FBodyInstance* Skull = Body->GetBodyInstance(TEXT("head"));
		const float SkullZ = Skull ? static_cast<float>(Skull->GetBodyBounds().GetCenter().Z) : Chin;
		const FVector Ahead = Creature->GetActorForwardVector();
		const FVector LeftHand = Body->GetBoneLocation(TEXT("hand_l")) - Creature->GetActorLocation();
		const FVector RightHand = Body->GetBoneLocation(TEXT("hand_r")) - Creature->GetActorLocation();
		UE_LOG(LogAedir, Log, TEXT("[NpcGuard] %s mouse %.2f (wanted %.2f, lift %.2f), fists %.0f and %.0f cm from the chin; hands %.0f and %.0f cm from the skull's middle, %.0f and %.0f cm ahead"), *Creature->GetName(), Fists->GetMouseAim().Y, GuardHeight, AIFistGuardLift,
			LeftFist.Z - Chin, RightFist.Z - Chin, Body->GetBoneLocation(TEXT("hand_l")).Z - SkullZ, Body->GetBoneLocation(TEXT("hand_r")).Z - SkullZ, FVector::DotProduct(LeftHand, Ahead), FVector::DotProduct(RightHand, Ahead));
	}
	// Bare-handed it watches the foe's guard for an opening, and for a foe out of breath: an arm let down or drawn back
	// leaves that side open (1 its right, -1 its left), fists held low the head (2).
	const UAedirFistArms* FoeFists = !bArmed && AITarget != nullptr ? AITarget->FindComponentByClass<UAedirFistArms>() : nullptr;
	const bool bFoeOnGuard = FoeFists && FoeFists->IsSteering();
	const float FoeAcross = bFoeOnGuard ? static_cast<float>(FoeFists->GetAim().X) : 0.f;
	int32 OpenSide = 0;
	if (bFoeOnGuard)
	{
		const bool bFoeLeftUp = FoeFists->IsButtonHeld(EAedirHand::Left);
		const bool bFoeRightUp = FoeFists->IsButtonHeld(EAedirHand::Right);
		OpenSide = bFoeLeftUp != bFoeRightUp ? (bFoeRightUp ? -1 : 1)
			: FMath::Abs(FoeAcross) > AIOpeningAcross ? (FoeAcross > 0.f ? 1 : -1)
			: FoeFists->GetAim().Y < AIOpeningLowAim ? 2 : 0;
	}
	AIOpeningRecheck -= DeltaTime;
	if (OpenSide != AIFoeOpenSide || (OpenSide != 0 && !bAISeizeOpening && AIOpeningRecheck <= 0.f))
	{
		const bool bNew = OpenSide != AIFoeOpenSide;
		AIFoeOpenSide = OpenSide;
		AIOpeningRecheck = AIOpeningRecheckSeconds;
		bAISeizeOpening = OpenSide != 0 && FMath::FRand() < AIOpeningChance;
		UE_CLOG(OpenSide != 0 && (bNew || bAISeizeOpening), LogAedir, Log, TEXT("[NpcOpening] %s sees %s's %s open (arm across %.2f, fists at %.2f): %s"), *Creature->GetName(), *GetNameSafe(AITarget.Get()),
			OpenSide == 2 ? TEXT("head") : OpenSide > 0 ? TEXT("right side") : TEXT("left side"), FoeAcross, FoeFists ? FoeFists->GetAim().Y : 0.f, bAISeizeOpening ? TEXT("goes for it") : TEXT("lets it pass"));
	}
	const bool bGoForOpening = !bArmed && AIFoeOpenSide != 0 && bAISeizeOpening && !bAITargetDown;
	const bool bFoeSpent = !bArmed && AITarget != nullptr && AITarget->Stats && AITarget->Stats->GetStaminaFraction() < AIFoeSpentStamina;
	const float Wait = AIMouseWait * (bGoForOpening ? AIOpeningWaitShare : bFoeSpent ? AIFoeSpentWaitShare : 1.f);
	// Armed and not in a blow of its own, a blow swung at it is met with the blade across its way.
	if (bArmed && Body && AITarget && AITarget->Combat && AITarget->Interaction && (AIMousePhase == 0 || AIMousePhase == 4) && CVarAedirAIParry.GetValueOnGameThread() != 0)
	{
		const FVector Chest = (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
		bool bComing = false;
		for (const EAedirHand FoeHand : { EAedirHand::Right, EAedirHand::Left })
		{
			const AAedirItemActor* FoeBlade = AITarget->Interaction->GetHeldItem(FoeHand);
			if (bComing || !FoeBlade || FoeBlade->ItemClass != EAedirItemClass::Weapon)
			{
				continue;
			}
			const FVector Tip = FoeBlade->GetGripWorld() + FoeBlade->GetActorForwardVector() * (FoeBlade->GetWeaponLength() * static_cast<float>(AITarget->GetActorScale3D().X));
			const FVector TipVelocity = AITarget->Combat->GetHeldPointVelocity(FoeBlade, Tip) - Creature->GetVelocity();
			const FVector Ahead = Tip + TipVelocity * AIParryLeadSeconds;
			const float Now = static_cast<float>(FVector::Dist(Tip, Chest));
			if (Now > AIParryWatchCm || TipVelocity.Size() < AIParryLeastSpeed || FVector::Dist(Ahead, Chest) >= Now)
			{
				continue;
			}
			bComing = true;
			if (!bAIParryRolled)
			{
				bAIParryRolled = true;
				bAIParryGo = FMath::FRand() < AIParryChance;
			}
			if (!bAIParryGo)
			{
				continue;
			}
			const FVector2D Was = AIParryAim;
			AIParryAim = GetParryAim(Fists, Chest, Tip, Ahead, LookPitch);
			if (AIParryLeft <= 0.f)
			{
				++AIParries;
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[NpcParry] %s meets %s's blow (%.0f cm/s, %.0f cm off) with its blade at %s; %d so far"),
					*Creature->GetName(), *AITarget->GetName(), TipVelocity.Size(), Now, *AIParryAim.ToString(), AIParries);
			}
			else if (FVector2D::Distance(Was, AIParryAim) > 0.3f)
			{
				UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[NpcParry] %s follows the blow to %s"), *Creature->GetName(), *AIParryAim.ToString());
			}
			AIParryLeft = AIParryHoldSeconds;
		}
		if (!bComing && AIParryLeft <= 0.f)
		{
			bAIParryRolled = false;
		}
		if (AIParryLeft > 0.f)
		{
			AIParryLeft -= DeltaTime;
			MoveTo(AIParryAim, AIParrySpeed);
			// Out of the parry it gathers back to its guard, ready again.
			if (AIParryLeft <= 0.f)
			{
				AIMousePhase = 0;
				AIMouseTimer = 0.f;
			}
			return;
		}
	}
	else if (AIParryLeft > 0.f || bAIParryRolled)
	{
		// The foe or the blade lost, a parry under way is dropped, not taken up again later against a blow long gone.
		AIParryLeft = 0.f;
		bAIParryRolled = false;
	}
	switch (AIMousePhase)
	{
	case 0:
	{
		MoveTo(FVector2D(0.f, GuardHeight), AedirAIMouseGuardSpeed);
		const bool bTired = (Creature->Stats && Creature->Stats->GetStamina() < Creature->Stats->GetMaxStamina() * AedirAIRestStaminaShare) || (bAIResting && !CanAIStrikeWhileResting()) || bAIFriendInWay;
		if (CVarAedirHitLog.GetValueOnGameThread() != 0 && AIMouseTimer >= Wait && GFrameCounter % 20 == 0)
		{
			UE_LOG(LogAedir, Log, TEXT("[NpcWait] %s is ready but holds: tired %d, a friend in the way %d, %.0f cm off"), *Creature->GetName(), bTired ? 1 : 0, bAIFriendInWay ? 1 : 0, Distance);
		}
		const float StrikeFrom = bArmed ? Reach + AedirAIContactRange * 0.25f : FMath::Max(AIFistThrowFromCm, AIFistStrikeInCm + AedirAIFistStrikeSlackCm) * static_cast<float>(Creature->GetActorScale3D().X);
		// A foe running in is met as it comes: the fist thrown so it lands as the foe arrives, not after it has struck first.
		bool bCounter = false;
		if (AITarget && !bAITargetDown && !bTired && Distance > StrikeFrom * 0.6f)
		{
			const FVector Toward = (Creature->GetActorLocation() - AITarget->GetActorLocation()).GetSafeNormal2D();
			const float Closing = static_cast<float>(FVector::DotProduct(AITarget->GetVelocity() - Creature->GetVelocity(), Toward));
			bCounter = Closing > AICounterClosingSpeed && (Distance - StrikeFrom) / Closing <= AICounterLeadSeconds;
			UE_CLOG(bCounter, LogAedir, Log, TEXT("[NpcCounter] %s meets %s coming in at %.0f cm/s, %.0f cm off"), *Creature->GetName(), *GetNameSafe(AITarget.Get()), Closing, Distance);
		}
		if (!bTired && ((Distance <= StrikeFrom && AIMouseTimer >= Wait) || bCounter))
		{
			// Close in, now and then the head instead of a fist.
			if (!bArmed && !bAITargetDown && Distance <= AIHeadbuttInCm * static_cast<float>(Creature->GetActorScale3D().X) && FMath::FRand() < AIHeadbuttChance && StartHeadbutt())
			{
				AIMouseTimer = 0.f;
				AIMouseWait = FMath::Clamp(AISwingWaitSeconds * FMath::FRandRange(0.8f, 1.2f), 0.1f, AedirAIMouseWaitMax);
				NoteAIBlow();
				break;
			}
			PlanAICombo();
			const AAedirNpc* ComboNpc = Cast<AAedirNpc>(Creature);
			// Mostly at the head; now and then into the body. An open side is gone for at the head, and a spent foe more often.
			const float HeadChance = bGoForOpening ? (AIFoeOpenSide == 2 ? 1.f : AIOpeningHeadChance) : bFoeSpent ? FMath::Max(AIHeadChance, AIFoeSpentHeadChance) : AIHeadChance;
			AIMousePart = bAITargetDown ? 1 : (FMath::FRand() < HeadChance ? 0 : 1);
			const float Height = FMath::Min(HeightFor(AIMousePart) + (AIMousePart == 0 && !bArmed ? AIHeadAimLift : 0.f), 1.f);
			// Drawn back to one side and thrown across, or for a blade now and then raised and brought down. Into an opening
			// it is the hand across from it, the foe's right being on its own left: drawn back on that side, it comes round
			// into the open side.
			const float BladeAt = static_cast<float>(Fists->GetAim().X);
			const float Side = bArmed ? (FMath::Abs(BladeAt) >= AIBladeKeepSideFrom ? FMath::Sign(BladeAt) : (FMath::RandBool() ? 1.f : -1.f)) : bGoForOpening && AIFoeOpenSide != 2 ? -static_cast<float>(AIFoeOpenSide) : (bAINextLeft ? -1.f : 1.f);
			bAINextLeft = Side > 0.f;
			if (bGoForOpening)
			{
				bAISeizeOpening = false;
				UE_LOG(LogAedir, Log, TEXT("[NpcOpening] %s throws its %s fist into %s's open %s"), *Creature->GetName(), Side > 0.f ? TEXT("right") : TEXT("left"), *GetNameSafe(AITarget.Get()), AIFoeOpenSide == 2 ? TEXT("head") : AIFoeOpenSide > 0 ? TEXT("right side") : TEXT("left side"));
			}
			if (bArmed && !bAITargetDown && FMath::FRand() < AedirAIMouseOverheadChance)
			{
				AIMouseWindup = FVector2D(Side * 0.2f, 1.f);
				AIMouseStrike = FVector2D(0.f, FMath::Min(Height, 0.f) - 0.3f);
			}
			else
			{
				// A fist is drawn back only a little and below where it goes, so it is thrown out at the face straight ahead,
				// not swung round from over the head; a blade is drawn back wide for its swing.
				AIMouseWindup = bArmed ? FVector2D(Side * AedirAIMouseWindupAcross, Height) : FVector2D(Side * AIFistWindupAcross, FMath::Lerp(GuardHeight, Height, AIFistWindupHeightShare));
				// In a person's run a fist sweeps on over to the far side, where the other is then drawn back for the next blow.
				const float FistThrough = ComboNpc ? (AIComboLeft > 1 ? ComboNpc->ComboSweepAcross : ComboNpc->ComboLastSweepAcross) : AIFistThrough;
				AIMouseStrike = FVector2D(-Side * (bArmed ? AedirAIMouseBladeThrough : FistThrough), Height);
				// A fist comes up across from low, or down across from high, now and then, not always level.
				const float Angle = FMath::FRand();
				if (!bArmed && !bAITargetDown && Angle < AIFistRisingChance + AIFistFallingChance)
				{
					const bool bRising = Angle < AIFistRisingChance;
					AIMouseWindup.Y = FMath::Clamp(Height + (bRising ? -AIFistDiagonalDrop : AIFistDiagonalDrop), -1.f, 1.f);
					UE_LOG(LogAedir, Log, TEXT("[NpcFists] %s throws it %s across"), *Creature->GetName(), bRising ? TEXT("rising") : TEXT("falling"));
				}
			}
			AIMousePhase = 1;
			AIMouseTimer = 0.f;
			AINearestFistCm = UE_BIG_NUMBER;
			if (ComboNpc)
			{
				ComboNpc->LogComboSweep(AIComboThrown + 1, AIComboBlows, AIMouseWindup, AIMouseStrike, bArmed);
			}
			Fists->TakePeakStraight(EAedirHand::Left);
			Fists->TakePeakStraight(EAedirHand::Right);
			Fists->TakePeakAhead(EAedirHand::Left);
			Fists->TakePeakAhead(EAedirHand::Right);
			UE_LOG(LogAedir, Log, TEXT("[NpcFists] %s draws back to %s to throw to %s, %.0f cm from %s (reach %.0f), stamina %.0f%%%s%s"), *Creature->GetName(), *AIMouseWindup.ToString(), *AIMouseStrike.ToString(), Distance, *GetNameSafe(AITarget), Reach,
				Creature->Stats ? Creature->Stats->GetStaminaFraction() * 100.f : 0.f, bAIResting ? TEXT(", resting") : TEXT(""), bFoeSpent ? TEXT(", the foe is spent") : TEXT(""));
		}
		break;
	}
	case 1:
	case 2:
		// A friend come into the way while it draws back: the blow is not thrown, the arm goes back to its guard.
		if (bAIFriendInWay)
		{
			UE_LOG(LogAedir, Log, TEXT("[NpcFriend] %s takes back its blow: a friend has come into its way"), *Creature->GetName());
			if (const AAedirNpc* ComboNpc = Cast<AAedirNpc>(Creature); ComboNpc && AIComboLeft > 0)
			{
				ComboNpc->LogComboGuard(AIComboThrown, AIComboBlows, TEXT("a friend in the way"), Distance);
			}
			AIComboLeft = 0;
			AIMousePhase = 0;
			AIMouseTimer = 0.f;
			break;
		}
		if (AIMousePhase == 2)
		{
			// A moment's pause at the end of the draw, then thrown.
			if (AIMouseTimer >= (bArmed ? AIBladeHoldSeconds : AedirAIMouseHoldSeconds))
			{
				AIMousePhase = 3;
				AIMouseTimer = 0.f;
			}
			break;
		}
		// Drawn back, not so fast as to throw it yet.
		if (MoveTo(AIMouseWindup, bArmed ? AIBladeWindupSpeed : AedirAIMouseWindupSpeed) || AIMouseTimer > (bArmed ? AedirAIMouseWindupMaxSeconds * 2.5f : AedirAIMouseWindupMaxSeconds))
		{
			AIMousePhase = 2;
			AIMouseTimer = 0.f;
		}
		break;
	case 3:
		if (CVarAedirHitLog.GetValueOnGameThread() >= 2 && Body)
		{
			const FVector ChestAt = (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
			const bool bTraceRight = AIMouseStrike.X > 0.f;
			UE_LOG(LogAedir, Log, TEXT("[NpcTrace] %s t %.3f mouse %s aim %s punch %.2f slot %d hand ahead %.0f cm"), *Creature->GetName(), AIMouseTimer, *Fists->GetMouseAim().ToString(), *Fists->GetAim().ToString(), Fists->GetPunch(), Fists->GetPunchSlot(),
				FVector::DotProduct(Body->GetBoneLocation(bTraceRight ? TEXT("hand_r") : TEXT("hand_l")) - ChestAt, Creature->GetActorForwardVector()));
		}
		// For the hit log: the nearest the thrown fist's real hand comes to what it goes for.
		if (Body)
		{
			const bool bRight = AIMouseStrike.X > 0.f;
			const FVector Hand = Body->GetBoneLocation(bRight ? TEXT("hand_r") : TEXT("hand_l"));
			const float Near = static_cast<float>(FVector::Dist(Hand, GetAITargetPoint(AIMousePart)));
			if (Near < AINearestFistCm)
			{
				AINearestFistCm = Near;
				// Then: how far the hand is from where the fists put it, and how far that is from the shoulder against how long
				// the arm is.
				FVector Fist, Elbow;
				float Up = 0.f;
				Fists->GetArm(bRight ? EAedirHand::Right : EAedirHand::Left, Fist, Elbow, Up);
				const FVector Shoulder = Body->GetBoneLocation(bRight ? TEXT("upperarm_r") : TEXT("upperarm_l"));
				const FVector ElbowBone = Body->GetBoneLocation(bRight ? TEXT("lowerarm_r") : TEXT("lowerarm_l"));
				AINearestLag = static_cast<float>(FVector::Dist(Hand, Fist));
				AINearestReach = static_cast<float>(FVector::Dist(Shoulder, Fist));
				AIArmLength = static_cast<float>(FVector::Dist(Shoulder, ElbowBone) + FVector::Dist(ElbowBone, Hand));
			}
		}
		// Thrown, and followed through until the arm itself, with its weight, has got there.
		if ((MoveTo(AIMouseStrike, bArmed ? AIBladeStrikeSpeed : AIFistStrikeSpeed) && FVector2D::Distance(Fists->GetAim(), Fists->GetMouseAim()) < AedirAIMouseArrivedShare) || AIMouseTimer > AedirAIMouseStrikeMaxSeconds)
		{
			FVector2D Then;
			UE_LOG(LogAedir, Log, TEXT("[NpcFists] %s threw: the punch went out %.2f, the aim now %s"), *Creature->GetName(), Fists->TakePeakPunch(Then), *Fists->GetAim().ToString());
			NoteAIBlow();
			if (CVarAedirHitLog.GetValueOnGameThread() != 0)
			{
				// Where the fist came to against what it went for: how far off, and how much above it (negative below).
				FVector Fist, Elbow;
				float Up = 0.f;
				const EAedirHand Thrown = AIMouseStrike.X > 0.f ? EAedirHand::Right : EAedirHand::Left;
				Fists->GetArm(Thrown, Fist, Elbow, Up);
				const FVector Aimed = GetAITargetPoint(AIMousePart);
				UE_LOG(LogAedir, Log, TEXT("[NpcAim] %s went for the %s: the fist came %.0f cm from it, %.0f cm above it, %.0f cm short; the hand came nearest %.0f cm, then %.0f cm off the fist's mark, which was %.0f cm from the shoulder of an arm %.0f long"), *Creature->GetName(), AIMousePart == 0 ? TEXT("head") : TEXT("body"),
					FVector::Dist(Fist, Aimed), Fist.Z - Aimed.Z, FVector::DotProduct(Aimed - Fist, (Aimed - Creature->GetActorLocation()).GetSafeNormal2D()), AINearestFistCm, AINearestLag, AINearestReach, AIArmLength);
			}
			AIMousePhase = 4;
			AIMouseTimer = 0.f;
			const AAedirNpc* ComboNpc = Cast<AAedirNpc>(Creature);
			if (ComboNpc && ContinueAICombo(Distance, Reach))
			{
				// The next blow of the run from where this sweep ended: the fist drawn back over there is thrown back across at
				// once, after the moment's pause at the end of a draw. Ended near the middle, it is drawn back to a side first.
				const float From = static_cast<float>(AIMouseStrike.X);
				const bool bFromSide = FMath::Abs(From) >= 0.5f;
				const float NextSide = bFromSide ? FMath::Sign(From) : -FMath::Sign(static_cast<float>(AIMouseWindup.X));
				AIMousePart = bAITargetDown ? 1 : (FMath::FRand() < AIHeadChance ? 0 : 1);
				const float Height = FMath::Min(HeightFor(AIMousePart) + (AIMousePart == 0 && !bArmed ? AIHeadAimLift : 0.f), 1.f);
				const float Through = bArmed ? AedirAIMouseBladeThrough : (AIComboLeft > 1 ? ComboNpc->ComboSweepAcross : ComboNpc->ComboLastSweepAcross);
				AIMouseWindup = bFromSide ? AIMouseStrike : FVector2D(NextSide * (bArmed ? AedirAIMouseWindupAcross : AIFistWindupAcross), Height);
				AIMouseStrike = FVector2D(-NextSide * Through, Height);
				bAINextLeft = NextSide > 0.f;
				AIMousePhase = bFromSide ? 2 : 1;
				AINearestFistCm = UE_BIG_NUMBER;
				ComboNpc->LogComboSweep(AIComboThrown + 1, AIComboBlows, AIMouseWindup, AIMouseStrike, bArmed);
			}
		}
		break;
	default:
		// Back to the guard, and a breath before the next.
		// Armed, the blade is gathered back up only partway to the middle: it stays on the side it was swung to, to come back
		// from there.
		MoveTo(FVector2D(bArmed ? AIMouseStrike.X * 0.5f : 0.f, GuardHeight), bArmed ? AIBladeWindupSpeed : AedirAIMouseGuardSpeed);
		if (AIMouseTimer >= (bArmed ? AIBladeRecoverSeconds : AedirAIMouseRecoverSeconds))
		{
			// How far the thrown arm went out, from the draw back to now: straight from the shoulder (1 = all the way), and
			// ahead of the chest.
			const EAedirHand Thrown = AIMouseStrike.X > 0.f ? EAedirHand::Right : EAedirHand::Left;
			UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[NpcReach] %s threw at %s, now %.0f cm off: the arm went %.3f straight, %.0f cm ahead of the chest"), *Creature->GetName(), *GetNameSafe(AITarget),
				AITarget ? FVector::Dist2D(Creature->GetActorLocation(), AITarget->GetActorLocation()) : 0.f, Fists->TakePeakStraight(Thrown), Fists->TakePeakAhead(Thrown));
			AIMousePhase = 0;
			AIMouseTimer = 0.f;
			// After a run, tired, the guard is kept longer.
			AIMouseWait = FMath::Clamp(AISwingWaitSeconds * FMath::FRandRange(0.8f, 1.2f), 0.1f, AedirAIMouseWaitMax) * AIComboRestShare;
			AIComboRestShare = 1.f;
		}
		break;
	}
}

FVector2D UAedirCombatComponent::GetParryAim(const UAedirFistArms* Fists, const FVector& Chest, const FVector& ComesFrom, const FVector& GoesTo, float LookPitch) const
{
	// The side it comes from is the side it is on now, the blade put out the wider the wider it comes; the height, where it
	// will be.
	const FVector Local = Creature->GetActorTransform().InverseTransformVectorNoScale(ComesFrom - Chest);
	const float Wide = FMath::Clamp(static_cast<float>(FMath::Abs(Local.Y)) / AIParryWideCm, 0.f, 1.f);
	const float Across = FMath::Sign(static_cast<float>(Local.Y)) * FMath::Lerp(AIParryAcrossMinMax.X, AIParryAcrossMinMax.Y, Wide);
	const float Pitch = FRotator::NormalizeAxis(static_cast<float>((GoesTo - Chest).Rotation().Pitch)) - LookPitch;
	const float Range = Pitch > 0.f ? Fists->BladeArcUpDegrees : Fists->BladeArcDownDegrees;
	return FVector2D(Across, FMath::Clamp(Pitch / FMath::Max(Range, 1.f), -1.f, 1.f));
}

void UAedirCombatComponent::WatchForDevGuard(float DeltaTime)
{
	// Held still for a test, the body watches the next fast blow of the nearest armed one, and once it has gone by takes the
	// parry that would have met it: on the side it came from, at the height it passed nearest the chest.
	UAedirFistArms* Fists = Creature ? Creature->FindComponentByClass<UAedirFistArms>() : nullptr;
	USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	if (!Fists || !Body || !GetWorld())
	{
		bDevGuardWatch = false;
		return;
	}
	const FVector Chest = (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
	const AAedirItemActor* Blade = nullptr;
	const AAedirCreature* Foe = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		const AAedirItemActor* Held = *It != Creature && It->Interaction ? It->Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
		if (Held && Held->ItemClass == EAedirItemClass::Weapon && (!Foe || FVector::DistSquared(It->GetActorLocation(), Chest) < FVector::DistSquared(Foe->GetActorLocation(), Chest)))
		{
			Foe = *It;
			Blade = Held;
		}
	}
	if (!Blade || !Foe->Combat)
	{
		return;
	}
	const FVector Tip = Blade->GetGripWorld() + Blade->GetActorForwardVector() * (Blade->GetWeaponLength() * static_cast<float>(Foe->GetActorScale3D().X));
	const float Speed = static_cast<float>(Foe->Combat->GetHeldPointVelocity(Blade, Tip).Size());
	const float Near = static_cast<float>(FVector::Dist(Tip, Chest));
	if (Speed >= AIParryLeastSpeed && Near <= AIParryWatchCm)
	{
		if (!bDevGuardSeen)
		{
			bDevGuardSeen = true;
			DevGuardFrom = Tip;
			DevGuardNearest = Tip;
		}
		if (Near < FVector::Dist(DevGuardNearest, Chest))
		{
			DevGuardNearest = Tip;
		}
		DevGuardQuiet = 0.f;
		return;
	}
	if (!bDevGuardSeen)
	{
		return;
	}
	DevGuardQuiet += DeltaTime;
	if (DevGuardQuiet < 0.3f)
	{
		return;
	}
	// Gone by: the guard set where it would have met it, and held there.
	const FVector2D At = GetParryAim(Fists, Chest, DevGuardFrom, DevGuardNearest, 0.f);
	Fists->SetHeld(EAedirHand::Right, true);
	Fists->DevSetPose(At, 0.f, true);
	bDevGuardWatch = false;
	bDevGuardSeen = false;
	UE_LOG(LogAedir, Display, TEXT("[Dev] NpcGuard %s takes the guard on the blow's line at %.2f %.2f (it came from %.0f cm to the side, passed %.0f cm from the chest)"), *Creature->GetName(), At.X, At.Y,
		Creature->GetActorTransform().InverseTransformVectorNoScale(DevGuardFrom - Chest).Y, FVector::Dist(DevGuardNearest, Chest));
}

FVector UAedirCombatComponent::GetAITargetPoint(int32 Part) const
{
	const AAedirCreature* Target = AITarget.Get();
	const USkeletalMeshComponent* Body = Target ? Target->GetMesh() : nullptr;
	if (!Body)
	{
		return Target ? Target->GetActorLocation() : FVector::ZeroVector;
	}
	// The head is aimed at the skull itself, the middle of its body, not the bone at the top of the neck.
	if (Part == 0)
	{
		if (const FBodyInstance* Skull = Body->GetBodyInstance(TEXT("head")))
		{
			return Skull->GetBodyBounds().GetCenter();
		}
	}
	const TCHAR* Bone = Part == 0 ? TEXT("head") : Part == 1 ? TEXT("spine_03") : (FMath::RandBool() ? TEXT("thigh_l") : TEXT("thigh_r"));
	return Body->GetBoneLocation(FName(Bone));
}

FVector2D UAedirCombatComponent::ComputeFistAimAt(EAedirHand Hand, const FVector& PointWorld) const
{
	// The inverse of how a fist's target is made from its aim: the turn from the body and the rise from where the eyes look,
	// with the small pull to the middle the guard gives it.
	const float Out = Hand == EAedirHand::Right ? 1.f : -1.f;
	const FRotator Toward = (PointWorld - ComputeArmShoulder(Hand)).Rotation();
	const float Yaw = FRotator::NormalizeAxis(static_cast<float>(Toward.Yaw - Creature->GetActorRotation().Yaw));
	const float Centre = 1.f - FMath::Clamp(Yaw * Out / AedirArmOutwardYawLimit, 0.f, 1.f);
	const float CameraPitch = FRotator::NormalizeAxis(static_cast<float>(Creature->GetControlRotation().Pitch));
	const float AimX = FMath::Clamp((Yaw + Out * AedirArmConvergeYawDegrees * Centre) * Out, -AedirArmAcrossYawLimit - 25.f, AedirArmOutwardYawLimit) * Out;
	const float AimY = FMath::Clamp(static_cast<float>(Toward.Pitch) - CameraPitch - AedirArmHeadHeightPitchDegrees * Centre, AedirArmAimPitchMin, AedirFistAimPitchMax);
	return FVector2D(AimX, AimY);
}

void UAedirCombatComponent::UpdateAIFistStrike(float Distance, float Reach, float DeltaTime)
{
	// Bare fists go the way the player's do: both up in a guard, then one drawn back or out and thrown at the head or the body.
	FAedirArmDynamics& Arm = GetArm(AIFistHand);
	AIStrikeTimer += DeltaTime;
	switch (AIStrikePhase)
	{
	case 0:
	{
		for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
		{
			FAedirArmDynamics& Guard = GetArm(Hand);
			Guard.PunchBlend = 0.f;
			Guard.AimOffsetDeg = ComputeFistAimAt(Hand, GetAITargetPoint(0)) * FVector2D(0.5f, 1.f) + FVector2D(0.f, -10.f);
		}
		const bool bTired = (Creature->Stats && Creature->Stats->GetStamina() < Creature->Stats->GetMaxStamina() * AedirAIRestStaminaShare) || (bAIResting && !CanAIStrikeWhileResting());
		if (!bTired && !bAIFriendInWay && Distance <= Reach + AedirAIContactRange * 0.25f && AIStrikeTimer >= AIAttackInterval)
		{
			// At grips a headbutt or a kick now and then.
			if (Distance <= AedirAIContactRange)
			{
				if (FMath::FRand() < AedirAIHeadbuttAtGripsChance)
				{
					StartHeadbutt();
				}
				else if (FMath::FRand() < AedirAIKickChance)
				{
					StartKick();
				}
			}
			AIFistHand = bAINextLeft ? EAedirHand::Left : EAedirHand::Right;
			bAINextLeft = !bAINextLeft;
			AIFistPart = FMath::FRand() < 0.55f ? 0 : 1;
			const float Out = AIFistHand == EAedirHand::Right ? 1.f : -1.f;
			const FVector2D Aim = ComputeFistAimAt(AIFistHand, GetAITargetPoint(AIFistPart));
			// A jab straight from the guard, a hook drawn out to the side, an uppercut dropped low first.
			const int32 Kind = Distance < AedirAICloseRange ? FMath::RandRange(1, 2) : FMath::RandRange(0, 2);
			AIFistWindup = Kind == 0 ? Aim : Kind == 1 ? FVector2D(Out * AedirArmOutwardYawLimit * 0.75f, Aim.Y) : FVector2D(Aim.X, AedirArmAimPitchMin * 0.6f);
			AIStrikeEnd = FVector2D(Kind == 0 ? 0.f : AedirAIFistWindupSeconds - AedirAIJabWindupSeconds, 0.f);
			AIStrikePhase = 1;
			AIStrikeTimer = 0.f;
		}
		break;
	}
	case 1:
		Arm.AimOffsetDeg = AIFistWindup;
		Arm.PunchBlend = 0.f;
		if (AIStrikeTimer >= AedirAIJabWindupSeconds + static_cast<float>(AIStrikeEnd.X))
		{
			AIStrikePhase = 2;
			AIStrikeTimer = 0.f;
		}
		break;
	case 2:
		// Thrown, it keeps going for the part it was meant for, wherever that has moved.
		Arm.AimOffsetDeg = ComputeFistAimAt(AIFistHand, GetAITargetPoint(AIFistPart));
		Arm.PunchBlend = 1.f;
		if (AIStrikeTimer >= AedirAIFistThrowSeconds)
		{
			NoteAIBlow();
			Arm.PunchBlend = 0.f;
			AIStrikePhase = 3;
			AIStrikeTimer = 0.f;
		}
		break;
	default:
		if (AIStrikeTimer >= AedirAIFistRecoverSeconds)
		{
			AIStrikePhase = 0;
			AIStrikeTimer = 0.f;
		}
		break;
	}
}

EAedirHand UAedirCombatComponent::GetAIWeaponHand() const
{
	const AAedirItemActor* Left = GetHeldItem(EAedirHand::Left);
	const AAedirItemActor* Right = GetHeldItem(EAedirHand::Right);
	if (Right && Right->ItemClass == EAedirItemClass::Weapon)
	{
		return EAedirHand::Right;
	}
	return Left && Left->ItemClass == EAedirItemClass::Weapon ? EAedirHand::Left : EAedirHand::Right;
}

bool UAedirCombatComponent::UpdateAIWeaponStrike(EAedirHand Hand, float Distance, float Reach, float DeltaTime)
{
	// A blow is the same arm the player moves: drawn back to one side or overhead, then thrown across to the other.
	FAedirArmDynamics& Arm = GetArm(Hand);
	AIStrikeTimer += DeltaTime;
	switch (AIStrikePhase)
	{
	case 0:
		Arm.PunchBlend = 0.f;
		// Out of breath it keeps its guard up and gives ground until it has the wind for another blow.
		if (Creature->Stats && Creature->Stats->GetStamina() < FMath::Max(SwingStaminaCost * ComputeWeightFactor(Hand), Creature->Stats->GetMaxStamina() * AedirAIRestStaminaShare))
		{
			Arm.AimOffsetDeg = FVector2D(0.f, 10.f);
			if (Distance < Reach)
			{
				Creature->AddMovementInput(Creature->GetActorForwardVector(), -0.5f);
			}
		}
		else if (Distance <= Reach && AIStrikeTimer >= AIAttackInterval && !bAIFriendInWay)
		{
			PlanAICombo();
			// Blows come from every side and height: across at the body or low at the legs, down on a slant, rising from below,
			// straight down from overhead. One lying on the ground is struck down at from over it.
			const float Side = FMath::RandBool() ? 1.f : -1.f;
			const int32 Style = bAITargetDown ? -1 : FMath::RandRange(0, 5);
			switch (Style)
			{
			case -1:
				Arm.AimOffsetDeg = FVector2D(Side * 15.f, AedirWeaponRaiseFullDegrees);
				AIStrikeEnd = FVector2D(0.f, AedirAIGroundStrikePitch);
				break;
			case 0:
				Arm.AimOffsetDeg = FVector2D(Side * 85.f, 15.f);
				AIStrikeEnd = FVector2D(-Side * 70.f, 0.f);
				break;
			case 1:
				Arm.AimOffsetDeg = FVector2D(Side * 80.f, -15.f);
				AIStrikeEnd = FVector2D(-Side * 60.f, -30.f);
				break;
			case 2:
				Arm.AimOffsetDeg = FVector2D(Side * 70.f, 50.f);
				AIStrikeEnd = FVector2D(-Side * 50.f, -35.f);
				break;
			case 3:
				Arm.AimOffsetDeg = FVector2D(Side * 65.f, -30.f);
				AIStrikeEnd = FVector2D(-Side * 45.f, 45.f);
				break;
			default:
				Arm.AimOffsetDeg = FVector2D(Side * 10.f, AedirWeaponRaiseFullDegrees);
				AIStrikeEnd = FVector2D(-Side * 5.f, -25.f);
				break;
			}
			// The blow is laid on the part of the enemy it is meant for: the way it stands from here and how high that part is,
			// a low blow at the legs, one from overhead at the head, the rest at the body.
			if (Style >= 0)
			{
				const int32 Part = Style == 1 ? 2 : (Style == 2 || Style >= 4) ? 0 : 1;
				const FRotator Toward = (GetAITargetPoint(Part) - ComputeArmShoulder(Hand)).Rotation();
				const float Bearing = FMath::Clamp(FRotator::NormalizeAxis(static_cast<float>(Toward.Yaw - Creature->GetActorRotation().Yaw)), -40.f, 40.f);
				const float Rise = FRotator::NormalizeAxis(static_cast<float>(Toward.Pitch)) * AedirAIStrikeRiseShare;
				const auto Laid = [Bearing, Rise](const FVector2D& Aim)
				{
					return FVector2D(FMath::Clamp(static_cast<float>(Aim.X) + Bearing, -AedirWeaponYawLimit, AedirWeaponYawLimit),
						FMath::Clamp(static_cast<float>(Aim.Y) + Rise, AedirWeaponPitchMin, AedirWeaponRaiseFullDegrees));
				};
				Arm.AimOffsetDeg = Laid(Arm.AimOffsetDeg);
				AIStrikeEnd = Laid(AIStrikeEnd);
			}
			AIStrikePhase = 1;
			AIStrikeTimer = 0.f;
		}
		else if (Distance > Reach)
		{
			Arm.AimOffsetDeg = FVector2D(0.f, 10.f);
		}
		break;

	case 1:
		// A friend come into the way while it draws back: the blow is not swung.
		if (bAIFriendInWay)
		{
			UE_LOG(LogAedir, Log, TEXT("[NpcFriend] %s takes back its swing: a friend has come into its way"), *Creature->GetName());
			Arm.AimOffsetDeg = FVector2D(0.f, 10.f);
			Arm.PunchBlend = 0.f;
			AIStrikePhase = 3;
			AIStrikeTimer = 0.f;
			break;
		}
		if (AIStrikeTimer >= AedirAIWindupSeconds)
		{
			Arm.AimOffsetDeg = AIStrikeEnd;
			Arm.PunchBlend = 1.f;
			AIStrikePhase = 2;
			AIStrikeTimer = 0.f;
		}
		break;

	case 2:
		if (AIStrikeTimer >= AedirAIStrikeSeconds)
		{
			NoteAIBlow();
			Arm.AimOffsetDeg = FVector2D(0.f, 10.f);
			Arm.PunchBlend = 0.f;
			AIStrikePhase = 3;
			AIStrikeTimer = 0.f;
			// In a run the next blow is drawn back at once from where this one ended, without going back to the guard.
			if (ContinueAICombo(Distance, Reach))
			{
				AIStrikePhase = 0;
				AIStrikeTimer = AIAttackInterval;
			}
		}
		break;

	default:
		if (AIStrikeTimer >= AedirAIRecoverSeconds)
		{
			AIStrikePhase = 0;
			AIStrikeTimer = 0.f;
		}
		break;
	}
	return true;
}

void UAedirCombatComponent::SetAIGrudge(AAedirCreature* Attacker)
{
	if (Attacker && Attacker != Creature && !Creature->IsPlayerControlled() && (Attacker == AIGrudge || !IsDefending(GetWorld()->GetTimeSeconds())) && !(CVarAedirNotSeen.GetValueOnGameThread() != 0 && Attacker->IsPlayerControlled()))
	{
		bAIDefends = bAIDefends && Attacker == AIGrudge;
		AIGrudge = Attacker;
		AIGrudgeUntil = GetWorld()->GetTimeSeconds() + AIGrudgeSeconds;
		// It turns on whoever struck it at once only with no one else to fight, or when that one is about as near as the
		// one it fights; otherwise the next look round weighs them.
		const bool bNearAsTarget = AITarget && FVector::Dist(Creature->GetActorLocation(), Attacker->GetActorLocation()) <= FVector::Dist(Creature->GetActorLocation(), AITarget->GetActorLocation()) + AITargetNearSlackCm;
		if (!AITarget || bNearAsTarget)
		{
			AITarget = Attacker;
			AILastSeenTime = GetWorld()->GetTimeSeconds();
		}
	}
}

bool UAedirCombatComponent::IsDefending(double Now) const
{
	return bAIDefends && IsValid(AIGrudge) && Now < AIGrudgeUntil && !(AIGrudge->Gesture && AIGrudge->Gesture->HasGivenUp())
		&& !(AIGrudge->Stats && (AIGrudge->Stats->IsDead() || AIGrudge->Stats->IsDying() || AIGrudge->Stats->IsKnockedOut()));
}

void UAedirCombatComponent::DefendAgainst(AAedirCreature* Attacker, const AAedirCreature* Defended)
{
	// One of several at its leader is enough: it does not run from one to the next with every blow, only once the first has
	// left its leader alone.
	if (IsDefending(GetWorld()->GetTimeSeconds()) && AIGrudge != Attacker && AIGrudge->Combat && AIGrudge->Combat->GetAITarget() == Defended)
	{
		return;
	}
	bAIDefends = false;
	SetAIGrudge(Attacker);
	if (AIGrudge != Attacker || !Attacker)
	{
		return;
	}
	bAIDefends = true;
	if (AITarget != Attacker)
	{
		UE_LOG(LogAedir, Log, TEXT("[NpcFoe] %s turns to %s, who struck its leader"), *Creature->GetName(), *Attacker->GetName());
		AITarget = Attacker;
		AILastSeenTime = GetWorld()->GetTimeSeconds();
	}
}

void UAedirCombatComponent::UpdateAITarget(double Now)
{
	UWorld* World = GetWorld();
	UAedirGroupSubsystem* Groups = World ? World->GetSubsystem<UAedirGroupSubsystem>() : nullptr;
	if (!Groups)
	{
		return;
	}

	const FVector OwnerLocation = Creature->GetActorLocation();

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCombatSight), false);
	Params.AddIgnoredActor(Creature);

	// The bodies around within sight range, from the list of bodies (gone through once below for friends too) or the scene.
	const bool bBodyList = CVarAedirBodyList.GetValueOnGameThread() != 0;
	TArray<AAedirCreature*, TInlineAllocator<32>> Around;
	if (!bBodyList)
	{
		TArray<FOverlapResult> Overlaps;
		World->OverlapMultiByObjectType(Overlaps, OwnerLocation, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(AISightRange), Params);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			if (AAedirCreature* Candidate = Cast<AAedirCreature>(Overlap.GetActor()))
			{
				Around.Add(Candidate);
			}
		}
	}

	// Which foes friends of its own already fight, and by how many.
	TMap<const AAedirCreature*, int32> FoughtByFriends;
	// And how many of those stand nearer to that foe than it does.
	const bool bCrowd = CVarAedirFightCrowd.GetValueOnGameThread() != 0;
	TMap<const AAedirCreature*, int32> NearerFriends;
	for (AAedirCreature* Friend : UAedirBodyList::Of(World))
	{
		if (bBodyList && Friend != Creature && ReachesBody(OwnerLocation, AISightRange, Friend))
		{
			Around.Add(Friend);
		}
		if (Friend == Creature || !Friend->Combat || (Friend->Stats && Friend->Stats->IsDead()) || (Friend->GroupId != Creature->GroupId && Groups->GetRelation(Creature->GroupId, Friend->GroupId) != EAedirRelation::Ally))
		{
			continue;
		}
		if (const AAedirCreature* Fought = Friend->Combat->GetAITarget())
		{
			FoughtByFriends.FindOrAdd(Fought)++;
			if (bCrowd)
			{
				const double Keep = Fought == AITarget && !bAIWaits ? AIPlaceKeepCm : 0.0;
				NearerFriends.FindOrAdd(Fought) += FVector::Dist2D(Friend->GetActorLocation(), Fought->GetActorLocation()) < FVector::Dist2D(OwnerLocation, Fought->GetActorLocation()) - Keep ? 1 : 0;
			}
		}
	}

	// The nearest, one on its feet before one down; of several near it, the last to strike it.
	AAedirCreature* BestTarget = nullptr;
	double BestDistance = 0.0;
	AAedirCreature* Striker = nullptr;
	double StrikerDistance = 0.0;

	struct FAedirFoe
	{
		AAedirCreature* Body = nullptr;
		double Raw = 0.0;
		double Weighed = 0.0;
		bool bGrudge = false;
	};
	TArray<FAedirFoe, TInlineAllocator<32>> Foes;
	const double Scale = Creature->GetActorScale3D().X;
	AAedirNpc* Person = Cast<AAedirNpc>(Creature);
	for (AAedirCreature* Candidate : Around)
	{
		// Nobody goes on at one who has given up.
		if (!Candidate || (Candidate->Stats && Candidate->Stats->IsDead()) || (Candidate->Gesture && Candidate->Gesture->HasGivenUp())
			|| (CVarAedirNotSeen.GetValueOnGameThread() != 0 && Candidate->IsPlayerControlled()))
		{
			continue;
		}
		const bool bGrudge = Candidate == AIGrudge && Now < AIGrudgeUntil;
		if (Groups->GetRelation(Creature->GroupId, Candidate->GroupId) != EAedirRelation::Enemy && !bGrudge)
		{
			continue;
		}
		if (!bGrudge && Candidate != AITarget && Person && Person->LeavesFightAlone(Candidate))
		{
			continue;
		}
		const double Raw = FVector::Dist(OwnerLocation, Candidate->GetActorLocation());
		const bool bDown = Candidate->Balance && (Candidate->Balance->IsRagdoll() || Candidate->Balance->IsGettingUp());
		const bool bOut = Candidate->Stats && (Candidate->Stats->IsKnockedOut() || Candidate->Stats->IsDying());
		double Distance = Raw + (bDown ? AITargetDownExtraCm : 0.f) + (bOut ? AISenselessFoeExtraCm : 0.f);
		// Each pairs off with a foe of its own and keeps to it; one striking it is not set aside for that, nor one come within
		// striking reach: that one is fought whoever else fights it, the pairing counting less the nearer it is.
		if (!bGrudge)
		{
			const double Near = FMath::Clamp((Raw - AICloseFoeCm * Scale) / FMath::Max(AICloseFoeCm * Scale, 1.0), 0.0, 1.0);
			Distance += FoughtByFriends.FindRef(Candidate) * AIPairUpExtraCm * Near;
		}
		// Enough on him already, nearer than it: any other foe comes first, but one coming at it is fought all the same.
		const bool bFull = bCrowd && !bGrudge && NearerFriends.FindRef(Candidate) >= GetMostOn(Candidate)
			&& !(Candidate->Combat && Candidate->Combat->GetAITarget() == Creature);
		Distance += bFull ? AICrowdedFoeCm : 0.f;
		if (Candidate == AITarget && !bOut && !bFull)
		{
			Distance -= AIFocusKeepCm;
		}
		Foes.Add({ Candidate, Raw, Distance, bGrudge });
	}
	// The best first: once one of them is seen, the rest cannot be better and are not looked for, but for the last to strike it.
	Foes.StableSort([](const FAedirFoe& A, const FAedirFoe& B) { return A.Weighed < B.Weighed; });
	for (const FAedirFoe& Foe : Foes)
	{
		if (BestTarget && !Foe.bGrudge && UAedirBodyList::IsShared())
		{
			continue;
		}
		AAedirCreature* Candidate = Foe.Body;
		// The foe it fights, lying awake on the ground, is not lost sight of for having been turned from: it knows where it lies.
		const bool bKeptDown = Candidate == AITarget && IsKeptDown(Candidate) && FVector::Dist(OwnerLocation, GetBodyLocation(Candidate)) <= AIKeepDownFoeCm;
		// A foe right at hand is felt there, seen or not: one stepping in from the side or behind is not left to strike freely.
		const bool bAtHand = Foe.Raw <= AIFeelFoeCm * Scale;
		// Running off, it looks back over its shoulder: a foe in the open behind it within AIFleeWatchCm is still seen.
		const bool bLookedBack = !bKeptDown && !bAtHand && bAIFleeing && Foe.Raw <= AIFleeWatchCm * Scale && HasClearLineTo(Candidate);
		// One striking at its leader is not lost for a glance away, for AIMemorySeconds after its last blow.
		const bool bDefendedFrom = Foe.bGrudge && IsDefending(Now) && AIGrudgeUntil - Now > AIGrudgeSeconds - AIMemorySeconds;
		if (!bKeptDown && !bAtHand && !bLookedBack && !bDefendedFrom && !CanSeeTarget(Candidate) && !CanHearTarget(Candidate))
		{
			continue;
		}
		if (!BestTarget)
		{
			BestTarget = Candidate;
			BestDistance = Foe.Weighed;
		}
		if (Foe.bGrudge)
		{
			Striker = Candidate;
			StrikerDistance = Foe.Weighed;
		}
	}
	if (Striker && (IsDefending(Now) || StrikerDistance <= BestDistance + AITargetNearSlackCm))
	{
		BestTarget = Striker;
	}

	if (BestTarget)
	{
		UE_CLOG(BestTarget != AITarget, LogAedir, Log, TEXT("[NpcFoe] %s turns to %s (%d of its friends on it)%s"), *Creature->GetName(), *BestTarget->GetName(), FoughtByFriends.FindRef(BestTarget), BestTarget == Striker ? TEXT(", struck by it") : TEXT(""));
		AITarget = BestTarget;
		AILastSeenTime = Now;
		AIAheadOfMe = NearerFriends.FindRef(BestTarget);
		return;
	}

	// Lying down, the foe's capsule is not looked for among those standing about; it is still there, where its body lies.
	if (AITarget && IsKeptDown(AITarget) && FVector::Dist(OwnerLocation, GetBodyLocation(AITarget)) <= AIKeepDownFoeCm)
	{
		AILastSeenTime = Now;
		return;
	}
	const double Memory = AITarget == AIGrudge && Now < AIGrudgeUntil ? static_cast<double>(AIGrudgeSeconds) : static_cast<double>(AIMemorySeconds);
	if (AITarget && (!IsValid(AITarget) || (AITarget->Stats && AITarget->Stats->IsDead()) || Now - AILastSeenTime > Memory))
	{
		UE_LOG(LogAedir, Log, TEXT("[Npc] %s loses %s: %s"), *Creature->GetName(), *GetNameSafe(AITarget), !IsValid(AITarget) ? TEXT("gone") : AITarget->Stats && AITarget->Stats->IsDead() ? TEXT("dead") : TEXT("out of sight too long"));
		AITarget = nullptr;
	}
}

int32 UAedirCombatComponent::GetMostOn(const AAedirCreature* Foe) const
{
	const float Own = Creature && Creature->Stats ? Creature->Stats->GetStrengthGrowth() : 1.f;
	const float His = Foe && Foe->Stats ? Foe->Stats->GetStrengthGrowth() : 1.f;
	return FMath::Clamp(FMath::RoundToInt32(AIMostOnOne * His / FMath::Max(Own, 0.1f)), FMath::Max(AIMostOnOne, 1), FMath::Max(AIMostOnOneStrong, AIMostOnOne));
}

void UAedirCombatComponent::UpdateAIWait()
{
	const bool bWas = bAIWaits;
	const UWorld* World = GetWorld();
	const AAedirCreature* Foe = AITarget.Get();
	const int32 Most = GetMostOn(Foe);
	bAIWaits = CVarAedirFightCrowd.GetValueOnGameThread() != 0 && World && Foe && AIAheadOfMe >= Most && !(Foe->Combat && Foe->Combat->GetAITarget() == Creature);
	if (!bAIWaits)
	{
		UE_CLOG(bWas, LogAedir, Log, TEXT("[NpcCrowd] %s goes in at %s: there is room"), *Creature->GetName(), *GetNameSafe(Foe));
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (Now >= AINextChance && Now >= AIChanceUntil && AIAheadOfMe == Most)
	{
		const FVector ToMe = (Creature->GetActorLocation() - Foe->GetActorLocation()).GetSafeNormal2D();
		const bool bBehind = FVector::DotProduct(Foe->GetActorForwardVector(), ToMe) < FMath::Cos(FMath::DegreesToRadians(AIChanceBehindDegrees));
		const bool bReels = Foe->Balance && (Foe->Balance->IsStumbling() || Foe->Balance->GetBalance() < AIChanceBelowBalance);
		if (bBehind || bReels)
		{
			AIChanceUntil = Now + FMath::FRandRange(AIChanceSecondsMinMax.X, AIChanceSecondsMinMax.Y);
			AINextChance = AIChanceUntil + FMath::FRandRange(AIChancePauseSecondsMinMax.X, AIChancePauseSecondsMinMax.Y);
			SetAITactic(EAedirAITactic::Press, bBehind ? TEXT("the foe's back is turned") : TEXT("the foe reels"));
		}
	}
	bAIWaits = Now >= AIChanceUntil;
	if (bAIWaits)
	{
		// Round to his back by the shorter way.
		AICircleSide = FVector::CrossProduct(Foe->GetActorForwardVector(), Creature->GetActorLocation() - Foe->GetActorLocation()).Z > 0.0 ? -1.f : 1.f;
	}
	UE_CLOG(bAIWaits != bWas, LogAedir, Log, TEXT("[NpcCrowd] %s %s %s, %d of its side nearer to him"), *Creature->GetName(), bAIWaits ? TEXT("waits outside about") : TEXT("takes a chance at"), *Foe->GetName(), AIAheadOfMe);
}

bool UAedirCombatComponent::HasClearLineTo(const AAedirCreature* Target) const
{
	UWorld* World = GetWorld();
	if (!World || !Creature || !Target)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCombatLookBack), false);
	Params.AddIgnoredActor(Creature);
	Params.AddIgnoredActor(Target);
	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, Creature->GetPawnViewLocation(), Target->GetPawnViewLocation(), ECC_Visibility, Params);
}

FVector UAedirCombatComponent::GetFleeWay(const FVector& From) const
{
	// Away from the one it runs from and from every friend of that one near enough to see, the nearer the more.
	const FVector Here = Creature->GetActorLocation();
	FVector Away = (Here - From).GetSafeNormal2D();
	UWorld* World = GetWorld();
	if (World && AITarget)
	{
		const double Watch = AIFleeWatchCm * Creature->GetActorScale3D().X;
		for (const AAedirCreature* Other : UAedirBodyList::Of(World))
		{
			if (Other == Creature || Other == AITarget || !AITarget->IsFriendOf(Other) || (Other->Stats && (Other->Stats->IsDead() || Other->Stats->IsKnockedOut())))
			{
				continue;
			}
			const FVector To = (Here - Other->GetActorLocation()) * FVector(1.0, 1.0, 0.0);
			const double Apart = To.Size();
			if (Apart > KINDA_SMALL_NUMBER && Apart < Watch && HasClearLineTo(Other))
			{
				Away += To / Apart * (1.0 - Apart / Watch);
			}
		}
	}
	return Away.IsNearlyZero() ? Creature->GetActorForwardVector() : Away.GetSafeNormal2D();
}

void UAedirCombatComponent::SetAIFleeing(bool bFleeing)
{
	if (bAIFleeing == bFleeing)
	{
		return;
	}
	bAIFleeing = bFleeing;
	if (UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(Creature->GetCharacterMovement()))
	{
		Movement->SetRunStaminaShare(bFleeing ? AIFleeRunStaminaShare : 1.f);
	}
	UE_LOG(LogAedir, Log, TEXT("[NpcFlee] %s %s"), *Creature->GetName(), bFleeing ? TEXT("runs for it") : TEXT("stops running away"));
}

void UAedirCombatComponent::KeepAwayGivenUp(float DeltaTime)
{
	UWorld* World = GetWorld();
	UAedirGroupSubsystem* Groups = World ? World->GetSubsystem<UAedirGroupSubsystem>() : nullptr;
	if (!Groups || (Creature->Balance && (Creature->Balance->IsRagdoll() || Creature->Balance->IsGettingUp() || Creature->Balance->IsSettling())))
	{
		return;
	}
	const FVector Here = Creature->GetActorLocation();
	// Running off it runs away from where its foes are, its back to them.
	if (Creature->Gesture && Creature->Gesture->IsFleeing())
	{
		const FVector Away = (Here - Creature->Gesture->GetFleeFrom()).GetSafeNormal2D();
		SetAIFleeing(true);
		Creature->SetWantsToRun(true);
		Creature->TurnBodyTo(static_cast<float>(Away.Rotation().Yaw), DeltaTime, AedirAITurnSpeed);
		Creature->AddMovementInput(Away, 1.f);
		AIKeepingAway = nullptr;
		return;
	}
	SetAIFleeing(false);
	// Once on its knees it stays there, however near anybody comes.
	if (Creature->Gesture && Creature->Gesture->StaysKneeling())
	{
		AIKeepingAway = nullptr;
		return;
	}
	// Hands up, it keeps its distance: a foe on its feet coming too near, it backs away from, facing it.
	const AAedirCreature* Nearest = nullptr;
	double NearestCm = AISurrenderKeepAwayCm * Creature->GetActorScale3D().X;
	for (const AAedirCreature* Other : UAedirBodyList::Of(World))
	{
		if (Other == Creature || (Other->Stats && (Other->Stats->IsDead() || Other->Stats->IsDying() || Other->Stats->IsKnockedOut()))
			|| (Other->Balance && (Other->Balance->IsRagdoll() || Other->Balance->IsGettingUp())) || (Other->Gesture && Other->Gesture->AreHandsUp())
			|| Groups->GetRelation(Creature->GroupId, Other->GroupId) != EAedirRelation::Enemy)
		{
			continue;
		}
		const double Cm = FVector::Dist2D(Here, Other->GetActorLocation());
		if (Cm < NearestCm)
		{
			Nearest = Other;
			NearestCm = Cm;
		}
	}
	if (!Nearest)
	{
		AIKeepingAway = nullptr;
		return;
	}
	if (AIKeepingAway != Nearest)
	{
		AIKeepingAway = Nearest;
		UE_LOG(LogAedir, Log, TEXT("[Gesture] %s, given up, backs away from %s, %.0f cm off"), *Creature->GetName(), *Nearest->GetName(), NearestCm);
	}
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 && GFrameCounter % 30 == 0, LogAedir, Log, TEXT("[Gesture] %s keeps away from %s: %.0f cm"), *Creature->GetName(), *Nearest->GetName(), NearestCm);
	const FVector Toward = (Nearest->GetActorLocation() - Here).GetSafeNormal2D();
	Creature->SetWantsToRun(false);
	Creature->TurnBodyTo(static_cast<float>(Toward.Rotation().Yaw), DeltaTime, AedirAITurnSpeed);
	const float Near = static_cast<float>(1.0 - NearestCm / FMath::Max(AISurrenderKeepAwayCm * Creature->GetActorScale3D().X, 1.0));
	Creature->AddMovementInput(-Toward, FMath::Clamp(AISurrenderBackInput * (0.6f + Near), 0.f, 1.f));
}

bool UAedirCombatComponent::IsDownAwake(const AAedirCreature* Target)
{
	return Target && IsValid(Target) && Target->Balance && (Target->Balance->IsRagdoll() || Target->Balance->IsGettingUp())
		&& !(Target->Stats && (Target->Stats->IsDead() || Target->Stats->IsDying() || Target->Stats->IsKnockedOut()))
		&& !(Target->Gesture && Target->Gesture->HasGivenUp());
}

bool UAedirCombatComponent::IsKeptDown(const AAedirCreature* Target) const
{
	if (IsDownAwake(Target))
	{
		return true;
	}
	return bAIKeepsSenselessFoe && Target && IsValid(Target) && Target->Balance && (Target->Balance->IsRagdoll() || Target->Balance->IsGettingUp())
		&& Target->Stats && !Target->Stats->IsDead() && (Target->Stats->IsKnockedOut() || Target->Stats->IsDying())
		&& !(Target->Gesture && Target->Gesture->HasGivenUp());
}

FVector UAedirCombatComponent::GetBodyLocation(const AAedirCreature* Target)
{
	const USkeletalMeshComponent* Body = Target ? Target->GetMesh() : nullptr;
	return Body && Body->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE ? Body->GetBoneLocation(TEXT("pelvis")) : (Target ? Target->GetActorLocation() : FVector::ZeroVector);
}

bool UAedirCombatComponent::CanSeeTarget(const AAedirCreature* Target) const
{
	UWorld* World = GetWorld();
	if (!World || !Creature || !Target)
	{
		return false;
	}

	const FVector EyeLocation = Creature->GetPawnViewLocation();
	const FVector TargetLocation = Target->GetPawnViewLocation();
	const FVector ToTarget = (TargetLocation - EyeLocation).GetSafeNormal();

	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(AISightHalfAngleDeg));
	if (FVector::DotProduct(Creature->GetActorForwardVector(), ToTarget) < CosHalfAngle)
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCombatVisibility), false);
	Params.AddIgnoredActor(Creature);
	Params.AddIgnoredActor(Target);

	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, EyeLocation, TargetLocation, ECC_Visibility, Params);
}

bool UAedirCombatComponent::CanHearTarget(const AAedirCreature* Target) const
{
	UWorld* World = GetWorld();
	if (!World || !Creature || !Target)
	{
		return false;
	}

	// A body makes noise as it moves: breathing and the creak of gear close by, footsteps further out, a run or a fight far
	// off. Crouching keeps it quiet, and a wall or a hill between muffles what gets through.
	const float Speed = static_cast<float>(Target->GetVelocity().Size2D());
	float Radius = AIHearBaseCm + Speed * AIHearPerSpeed;
	if (Target->bIsCrouched)
	{
		Radius *= AIHearCrouchShare;
	}
	if (Target->Combat && (Target->Combat->IsInFightStance() || Target->Combat->IsKicking()))
	{
		Radius += AIHearFightCm;
	}
	const FVector Ears = Creature->GetPawnViewLocation();
	const FVector Source = Target->GetActorLocation();
	const double DistanceSquared = FVector::DistSquared(Ears, Source);
	if (DistanceSquared > FMath::Square(Radius))
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCombatHearing), false);
	Params.AddIgnoredActor(Creature);
	Params.AddIgnoredActor(Target);
	FHitResult Hit;
	const bool bMuffled = World->LineTraceSingleByChannel(Hit, Ears, Source, ECC_Visibility, Params);
	return !bMuffled || DistanceSquared <= FMath::Square(Radius * AIHearMuffledShare);
}

bool UAedirCombatComponent::IsTwoHandGrip() const
{
	return bTwoHandGrip;
}

EAedirHand UAedirCombatComponent::GetGripHand() const
{
	const bool bLeftHeld = GetHeldItem(EAedirHand::Left) != nullptr;
	const bool bRightHeld = GetHeldItem(EAedirHand::Right) != nullptr;
	if (bLeftHeld && bRightHeld)
	{
		// A two-handed item occupies both hands. Its own held hand is the primary one.
		const AAedirItemActor* SharedItem = GetHeldItem(EAedirHand::Left);
		return SharedItem ? SharedItem->HeldHand : EAedirHand::Left;
	}

	return bLeftHeld ? EAedirHand::Left : EAedirHand::Right;
}

bool UAedirCombatComponent::EvaluateTwoHandGrip() const
{
	const AAedirItemActor* LeftItem = GetHeldItem(EAedirHand::Left);
	const AAedirItemActor* RightItem = GetHeldItem(EAedirHand::Right);
	if (!LeftItem && !RightItem)
	{
		return false;
	}

	// A two-handed item is held by both hands as the same item, which does not count as holding a second item.
	if (LeftItem && RightItem && LeftItem != RightItem)
	{
		return false;
	}
	// A hand cut off or broken past holding takes no part in a grip.
	static const IConsoleVariable* Guard = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.LostArmGuard"));
	if ((!Guard || Guard->GetInt() != 0) && Creature && Creature->Wounds && (Creature->Wounds->HasUselessHand(true) || Creature->Wounds->HasUselessHand(false)))
	{
		return false;
	}

	// A big object is a grip only with both hands on it; alone it hangs from one hand.
	if ((LeftItem ? LeftItem : RightItem)->ItemClass == EAedirItemClass::Object)
	{
		return LeftItem && RightItem;
	}

	// A player holds every weapon but a knife or a tool in both hands, while the other hand is empty and not let go of it on
	// purpose (right button held down). Others still bring the free hand on with the right button, or both guards.
	const AAedirItemActor* Single = LeftItem ? LeftItem : RightItem;
	// A blade, an axe or a polearm is the fists' to hold, in one hand or in both (UAedirFistArms).
	if (Creature && Creature->FindComponentByClass<UAedirFistArms>() && UAedirFistArms::IsFistWeapon(Single) && (Creature->IsPlayerControlled() || CVarAedirNpcFists.GetValueOnGameThread() != 0))
	{
		return false;
	}
	if (Creature && Creature->IsPlayerControlled() && !(LeftItem && RightItem))
	{
		return !bOffHandFree && Single->ItemClass == EAedirItemClass::Weapon && Single->GetWeaponLength() >= AedirTwoHandMinLengthCm;
	}
	return (LeftItem && RightItem) || (bLeftGuard && RightItem && RightItem->ItemClass == EAedirItemClass::Weapon) || (bLeftGuard && bRightGuard);
}

void UAedirCombatComponent::UpdateTwoHandGrip()
{
	bTwoHandGrip = EvaluateTwoHandGrip();
	// Let go of with one hand, the weapon is no longer held by its blade either.
	if (!bTwoHandGrip)
	{
		bHalfSwordToggled = false;
	}
}

FVector UAedirCombatComponent::GetGripPointWorld() const
{
	// The second hand sits on the real weapon: from the real primary hand along the real blade, towards the tip.
	const EAedirHand PrimaryHand = GetGripHand();
	const AAedirItemActor* HeldItem = GetHeldItem(PrimaryHand);
	const USkeletalMeshComponent* BodyMesh = Creature ? Creature->GetMesh() : nullptr;
	const FAedirArmDynamics& PrimaryArm = GetArm(PrimaryHand);
	if (!HeldItem || !BodyMesh || !Creature->Interaction)
	{
		return PrimaryArm.HandWorld;
	}

	return HeldItem->GetActorLocation() + HeldItem->GetActorForwardVector() * GetSecondaryGripLocalCm(HeldItem);
}

FVector UAedirCombatComponent::EvaluateKickArc(const FVector& Start, const FVector& Hip, const FVector& Forward, float T01, float LiftCm, float WindUpBackCm, float WindUpBelowHipCm, float ExtendHeightCm)
{
	FVector Ahead = Forward.GetSafeNormal2D();
	if (Ahead.IsNearlyZero())
	{
		Ahead = FVector::ForwardVector;
	}

	const FVector Right = FVector::CrossProduct(FVector::UpVector, Ahead);
	// The wind-up: the foot drawn back and off the ground, the knee bent, under and a little behind the hip.
	const FVector WindUp = Hip - Ahead * WindUpBackCm + Right * AedirKickChamberRightCm - FVector(0.f, 0.f, WindUpBelowHipCm);
	const FVector Extension = Hip + Ahead * AedirKickExtendCm + FVector(0.f, 0.f, ExtendHeightCm - AedirKickGroundBelowHipCm + LiftCm);
	const float T = FMath::Clamp(T01, 0.f, 1.f);

	if (T < AedirKickChamberTime)
	{
		return FMath::Lerp(Start, WindUp, CombatSmoothStep01(T / AedirKickChamberTime));
	}

	if (T < AedirKickExtendTime)
	{
		// The leg swings round the hip, the foot rising through the front on the way to the mark, not pushed out straight.
		const float Swing = CombatSmoothStep01((T - AedirKickChamberTime) / (AedirKickExtendTime - AedirKickChamberTime));
		const FVector From = WindUp - Hip;
		const FVector To = Extension - Hip;
		const FQuat Turn = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenVectors(From, To), Swing);
		return Hip + Turn.RotateVector(From.GetSafeNormal()) * FMath::Lerp(From.Size(), To.Size(), Swing);
	}

	return FMath::Lerp(Extension, Start, CombatSmoothStep01((T - AedirKickExtendTime) / (1.f - AedirKickExtendTime)));
}

bool UAedirCombatComponent::IsKicking() const
{
	return KickNet.bActive;
}

bool UAedirCombatComponent::GetKickPose(bool& bOutLeftLeg, FVector& OutFootTargetWorld, float& OutAlpha) const
{
	bOutLeftLeg = KickNet.bLeftLeg;
	OutAlpha = FMath::Clamp(KickPoseAlpha, 0.f, 1.f);
	OutFootTargetWorld = FVector::ZeroVector;
	if (!Creature || OutAlpha <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const float T01 = FMath::Clamp(KickNet.Elapsed / AedirKickDuration, 0.f, 1.f);
	if (KickNet.bLanded)
	{
		// Stopped by what it struck, it springs back from there, as a fist does.
		const float Back = FMath::Clamp((KickNet.Elapsed - KickNet.LandedElapsed) / FMath::Max(KickNet.bOffFixed ? KickFixedRecoilSeconds : KickRecoilSeconds, 0.05f), 0.f, 1.f);
		// Off something that does not give it comes back at once, fastest at first.
		OutFootTargetWorld = FMath::Lerp(FVector(KickNet.LandedWorld), FVector(KickNet.StartWorld), KickNet.bOffFixed ? 1.f - FMath::Square(1.f - Back) : CombatSmoothStep01(Back));
		return true;
	}
	OutFootTargetWorld = EvaluateKickArc(KickNet.StartWorld, GetPelvisWorld(), KickNet.Direction, T01, KickNet.LiftCm, KickWindUpBackCm, KickWindUpBelowHipCm, KickExtendHeightCm);
	return true;
}

float UAedirCombatComponent::GetKickToePoint() const
{
	if (!Creature || KickPoseAlpha <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}

	// The foot stretches as the leg swings out, and loosens again on the way back.
	const float T01 = FMath::Clamp(KickNet.Elapsed / AedirKickDuration, 0.f, 1.f);
	const float Rise = CombatSmoothStep01((T01 - AedirKickPointStartTime) / (AedirKickPointFullTime - AedirKickPointStartTime));
	const float Fall = 1.f - CombatSmoothStep01((T01 - AedirKickExtendTime) / (AedirKickPointEndTime - AedirKickExtendTime));
	return FMath::Min(Rise, Fall) * FMath::Clamp(KickPoseAlpha, 0.f, 1.f) * KickToePointShare;
}

bool UAedirCombatComponent::StartKick()
{
	if (!Creature)
	{
		return false;
	}

	if (IsAuthoritative())
	{
		return TryStartKick();
	}

	if (!Creature->IsLocallyControlled() || !CanStartKick())
	{
		return false;
	}

	BeginKick();
	ServerStartKick();
	return true;
}

bool UAedirCombatComponent::CanStartKick() const
{
	if (!Creature || !Creature->Stats || KickNet.bActive || KickCooldownRemaining > 0.f)
	{
		return false;
	}

	if (Creature->Stats->GetStamina() < KickStaminaCost)
	{
		return false;
	}

	// On the ground or in a jump: a kick while moving has to be jumped into, or it throws the body over.
	const UCharacterMovementComponent* Movement = Creature->GetCharacterMovement();
	if (!Movement || !(Movement->IsMovingOnGround() || Movement->IsFalling()))
	{
		return false;
	}

	if (Creature->Balance && (Creature->Balance->IsRagdoll() || Creature->Balance->GetBalance() < AedirKickMinBalance))
	{
		return false;
	}

	return true;
}

bool UAedirCombatComponent::TryStartKick()
{
	if (!IsAuthoritative() || !CanStartKick() || !Creature->Stats->ConsumeStamina(KickStaminaCost))
	{
		return false;
	}

	BeginKick();

	// Standing on one leg costs balance.
	if (Creature->Balance)
	{
		Creature->Balance->ApplyBalanceImpact(-Creature->GetActorForwardVector(), AedirKickRecoilBalance);
	}

	return true;
}

void UAedirCombatComponent::BeginKick()
{
	// The leg goes where the camera looks, as far as a leg can turn from the body.
	const FRotator View = Creature->Controller ? Creature->GetControlRotation() : Creature->GetActorRotation();
	const double YawFromBody = FMath::Clamp(FRotator::NormalizeAxis(View.Yaw - Creature->GetActorRotation().Yaw), -AedirKickMaxYawDegrees, AedirKickMaxYawDegrees);
	// The foot further back from where the kick goes swings through and kicks, as a kicker does with the rear leg; the
	// other stands. Feet level with each other, the one on the far side from the kick swings across.
	const FVector KickWay = FRotator(0.0, Creature->GetActorRotation().Yaw + YawFromBody, 0.0).Vector();
	const double LeftAhead = FVector::DotProduct(GetFootBoneWorld(true) - Creature->GetActorLocation(), KickWay);
	const double RightAhead = FVector::DotProduct(GetFootBoneWorld(false) - Creature->GetActorLocation(), KickWay);
	const bool bLeftLeg = FMath::Abs(LeftAhead - RightAhead) > KickRearFootLevelCm ? LeftAhead < RightAhead : YawFromBody > 0.0;
	KickNet.bActive = true;
	KickNet.bLeftLeg = bLeftLeg;
	KickNet.Elapsed = 0.f;
	KickNet.bLanded = false;
	KickNet.bOffFixed = false;
	KickNet.StartWorld = GetFootBoneWorld(bLeftLeg);
	KickNet.Direction = KickWay;
	UE_LOG(LogAedir, Log, TEXT("[Kick] %s kicks with the %s leg %.0f degrees from straight ahead: the left foot %.0f cm towards it, the right %.0f"), *Creature->GetName(), bLeftLeg ? TEXT("left") : TEXT("right"), YawFromBody, LeftAhead, RightAhead);
	KickNet.LiftCm = FMath::Clamp(AedirKickExtendCm * FMath::Sin(FMath::DegreesToRadians(static_cast<float>(FRotator::NormalizeAxis(View.Pitch)))), -KickMaxDropCm, KickMaxLiftCm);
	// At somebody lying before it the kick goes down to them.
	{
		const FVector Hip = GetPelvisWorld();
		float Nearest = KickDownReachCm;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			const USkeletalMeshComponent* Lying = It->GetMesh();
			const bool bLying = *It != Creature && Lying && ((It->Stats && It->Stats->IsDead()) || (It->Balance && It->Balance->IsRagdoll() && !It->Balance->IsHoisting()));
			for (const TCHAR* Part : { TEXT("pelvis"), TEXT("spine_03"), TEXT("spine_05"), TEXT("head"), TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r") })
			{
				if (!bLying || Lying->GetBoneIndex(Part) == INDEX_NONE)
				{
					break;
				}
				const FVector At = Lying->GetBoneLocation(Part);
				const FVector Off = FVector(At.X - Hip.X, At.Y - Hip.Y, 0.0);
				const double Ahead = FVector::DotProduct(Off, KickWay);
				if (Ahead > 10.0 && Off.Size() < Nearest && (Off - KickWay * Ahead).Size() < KickDownSideCm)
				{
					Nearest = static_cast<float>(Off.Size());
					KickNet.LiftCm = FMath::Clamp(static_cast<float>(At.Z - Hip.Z) + AedirKickGroundBelowHipCm - KickExtendHeightCm, -KickMaxDropCm, KickMaxLiftCm);
				}
			}
		}
	}
	KickPrevFootWorld = KickNet.StartWorld;
	bKickStruck = false;
	bKickPrevShin = false;
	KickCooldownRemaining = KickCooldown;
	// Crouched to spring, the body is already jumping: a kick out of the jump does not stand on a leg.
	const UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(Creature->GetCharacterMovement());
	const bool bJumping = !Movement || !Movement->IsMovingOnGround() || Movement->GetJumpWindupAlpha() > 0.f;
	KickLoggedLag = 0.f;
	UE_LOG(LogAedir, Log, TEXT("[Kick] %s kicks %s at %.0f cm/s over the ground"), *Creature->GetName(), bJumping ? TEXT("out of a jump") : TEXT("standing"), Creature->GetVelocity().Size2D());
}

void UAedirCombatComponent::UpdateKick(float DeltaTime)
{
	KickPoseAlpha = FMath::FInterpConstantTo(KickPoseAlpha, KickNet.bActive ? 1.f : 0.f, DeltaTime,
		KickNet.bActive ? 1.f / AedirKickPoseRiseSeconds : 1.f / AedirKickPoseFallSeconds);

	// A knockdown ends the kick at once.
	if (IsAuthoritative() && KickNet.bActive && Creature->Balance && Creature->Balance->IsRagdoll())
	{
		KickNet.bActive = false;
	}

	if (!KickNet.bActive || !Creature)
	{
		return;
	}
	if (CVarAedirHitLog.GetValueOnGameThread() != 0 && Creature->GetMesh())
	{
		// For the hit log: to which side of the leg the knee is (below 0 it bends the wrong way), and how far the thigh and the
		// shin turned since the last frame.
		const USkeletalMeshComponent* Mesh = Creature->GetMesh();
		const FName Names[3] = { KickNet.bLeftLeg ? FName(TEXT("thigh_l")) : FName(TEXT("thigh_r")), KickNet.bLeftLeg ? FName(TEXT("calf_l")) : FName(TEXT("calf_r")), KickNet.bLeftLeg ? FName(TEXT("foot_l")) : FName(TEXT("foot_r")) };
		const FVector Hip = Mesh->GetBoneLocation(Names[0]);
		const FVector Knee = Mesh->GetBoneLocation(Names[1]);
		const FVector Ankle = Mesh->GetBoneLocation(Names[2]);
		const FVector Along = (Ankle - Hip).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(Along, FVector::CrossProduct(FVector::UpVector, FVector(KickNet.Direction))).GetSafeNormal();
		const FQuat Thigh = Mesh->GetBoneQuaternion(Names[0]);
		const FQuat Shin = Mesh->GetBoneQuaternion(Names[1]);
		UE_LOG(LogAedir, Log, TEXT("[KickLeg] %.2f s: knee %.1f cm to the front of the leg, leg %.0f deg up, thigh turned %.0f, shin %.0f deg"), KickNet.Elapsed, FVector::DotProduct(Knee - Hip, Side), FMath::RadiansToDegrees(FMath::Asin(Along.Z)),
			FMath::RadiansToDegrees(Thigh.AngularDistance(KickLogThigh)), FMath::RadiansToDegrees(Shin.AngularDistance(KickLogShin)));
		KickLogThigh = Thigh;
		KickLogShin = Shin;
	}

	KickNet.Elapsed = DevKickHoldShare >= 0.f ? DevKickHoldShare * AedirKickDuration : FMath::Min(KickNet.Elapsed + DeltaTime, AedirKickDuration);

	if (IsAuthoritative())
	{
		const FVector FootWorld = GetFootBoneWorld(KickNet.bLeftLeg);
		if (!bKickStruck && KickNet.Elapsed >= AedirKickStrikeStart && KickNet.Elapsed <= AedirKickStrikeEnd)
		{
			// The foot first; nearer than that, the shin.
			const FName Calf = KickNet.bLeftLeg ? FName(TEXT("calf_l")) : FName(TEXT("calf_r"));
			const FVector ShinWorld = Creature->GetMesh() ? FMath::Lerp(Creature->GetMesh()->GetBoneLocation(Calf), FootWorld, 0.5) : FootWorld;
			ResolveKickSweep(KickPrevFootWorld, FootWorld, DeltaTime);
			if (!bKickStruck && bKickPrevShin)
			{
				ResolveKickSweep(KickPrevShinWorld, ShinWorld, DeltaTime);
			}
			KickPrevShinWorld = ShinWorld;
			bKickPrevShin = true;
			KickNet.bOffFixed = !bKickStruck && KickFixedThing(KickPrevFootWorld, FootWorld, DeltaTime);
			if (bKickStruck || KickNet.bOffFixed)
			{
				bKickStruck = true;
				KickNet.bLanded = true;
				KickNet.LandedWorld = FootWorld;
				KickNet.LandedElapsed = KickNet.Elapsed;
			}
		}

		KickPrevFootWorld = FootWorld;

		// On one leg the body stands only while it is over the foot it stands on: gone on from it (walking or running into
		// the kick), the hips sink as the leg reaches back and the balance goes the way the body went, the further the faster.
		const float Lag = Creature->Gait ? Creature->Gait->GetKickStanceLagCm() : 0.f;
		if (Lag > KickOffFootLeastCm && Creature->Balance)
		{
			const float Share = FMath::Clamp((Lag - KickOffFootLeastCm) / FMath::Max(KickOffFootMostCm - KickOffFootLeastCm, 1.f), 0.f, 1.f);
			Creature->Balance->ApplyBalanceImpact(Creature->Gait->GetKickStanceLagWay(), KickOffFootBalancePerSecond * Share * DeltaTime);
			if (Lag > KickLoggedLag + 5.f)
			{
				KickLoggedLag = Lag;
				UE_LOG(LogAedir, Log, TEXT("[Kick] %s is %.0f cm on from the foot it stands on: losing %.2f balance a second, balance %.2f"), *Creature->GetName(), Lag, KickOffFootBalancePerSecond * Share, Creature->Balance->GetBalance());
			}
		}

		if (KickNet.Elapsed >= AedirKickDuration || (KickNet.bLanded && KickNet.Elapsed >= KickNet.LandedElapsed + (KickNet.bOffFixed ? KickFixedRecoilSeconds : KickRecoilSeconds)))
		{
			KickNet.bActive = false;
		}
	}
}

void UAedirCombatComponent::ResolveKickSweep(const FVector& From, const FVector& To, float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !Creature || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirCombatKick), false);
	Params.AddIgnoredActor(Creature);

	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, From, To, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(AedirKickHitRadius), Params);

	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Kick] %s's leg at %.2f s: %.0f cm ahead, %.0f cm over the feet, going %.0f cm/s, %d met"), *Creature->GetName(), KickNet.Elapsed,
		FVector::DotProduct(To - Creature->GetActorLocation(), FVector(KickNet.Direction)), To.Z - Creature->GetActorLocation().Z + Creature->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), FVector::Dist(From, To) / DeltaTime, Hits.Num());
	const FVector FootMotion = To - From;
	const float FootSpeed = FMath::Min(static_cast<float>(FootMotion.Size() / DeltaTime), AedirKickMaxFootSpeed);

	for (const FHitResult& Hit : Hits)
	{
		AAedirCreature* Victim = Cast<AAedirCreature>(Hit.GetActor());
		// A loose thing in the way is knocked along.
		if (!Victim && Hit.GetComponent() && Hit.GetComponent()->IsSimulatingPhysics() && !Cast<AAedirCreature>(Hit.GetActor() ? Hit.GetActor()->GetOwner() : nullptr))
		{
			const float Push = FMath::Min(KickBlowMassKg * GetStrengthBlowScale() * FootSpeed * AedirImpactPropImpulseScale, Hit.GetComponent()->GetMass() * AedirPropMaxSpeedChange);
			Hit.GetComponent()->AddImpulseAtLocation(FootMotion.GetSafeNormal() * Push, Hit.ImpactPoint);
			if (FootSpeed >= KickSoundMinSpeed)
			{
				const float SpeedShare = FMath::Clamp((FootSpeed - PunchSoundSpeedMin) / FMath::Max(PunchSoundSpeedMax - PunchSoundSpeedMin, 1.f), 0.f, 1.f);
				UAedirSfxSubsystem::Play(this, EAedirSfx::PunchBody, Hit.ImpactPoint, FMath::Lerp(PunchSoundLoudMin, PunchSoundLoudMax, SpeedShare), SpeedShare);
			}
			UE_LOG(LogAedir, Log, TEXT("[Kick] %s kicks %s along at %.0f cm/s"), *Creature->GetName(), *GetNameSafe(Hit.GetActor()), FootSpeed);
			bKickStruck = true;
			return;
		}
		if (!Victim || Victim == Creature || Hit.GetComponent() != Victim->GetMesh())
		{
			continue;
		}

		ApplyKickImpact(Victim, Hit, FootMotion, FootSpeed);
		bKickStruck = true;
		return;
	}
}

bool UAedirCombatComponent::KickFixedThing(const FVector& From, const FVector& To, float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !Creature || !Creature->Balance || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return false;
	}
	// The toes go before the foot's bone: felt for a little further out.
	const FVector Motion = To - From;
	const FVector Own = Creature->GetVelocity() * DeltaTime;
	const float Speed = FMath::Min(static_cast<float>((Motion - Own).Size() / DeltaTime), AedirKickMaxFootSpeed);
	const FVector Along = Motion.GetSafeNormal();
	if (Speed < KickFixedMinSpeed)
	{
		return false;
	}
	FCollisionObjectQueryParams Types(ECC_WorldStatic);
	Types.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirKickFixed), false, Creature);
	TArray<FHitResult> Hits;
	World->SweepMultiByObjectType(Hits, From, To + Along * KickFixedReachCm, FQuat::Identity, Types, FCollisionShape::MakeSphere(AedirKickHitRadius), Params);
	for (const FHitResult& Hit : Hits)
	{
		UPrimitiveComponent* Part = Hit.GetComponent();
		AActor* Thing = Hit.GetActor();
		const FVector Into = Hit.bStartPenetrating || Hit.ImpactNormal.IsNearlyZero() ? Along : -FVector(Hit.ImpactNormal);
		// The ground a foot swings over is no wall.
		const bool bGround = Hit.bStartPenetrating && Creature->GetCharacterMovement() && Creature->GetCharacterMovement()->CurrentFloor.HitResult.GetComponent() && Creature->GetCharacterMovement()->CurrentFloor.HitResult.GetActor() == Thing;
		if (bGround || !Part || !Thing || Part->IsSimulatingPhysics() || Part->GetCollisionResponseToChannel(ECC_PhysicsBody) != ECR_Block || Cast<AAedirCreature>(Thing) || Cast<AAedirCreature>(Thing->GetOwner())
			|| Cast<AAedirItemActor>(Thing) || FMath::Abs(Into.Z) > KickFixedGroundNormal)
		{
			continue;
		}
		const float Came = Speed * FMath::Max(static_cast<float>(FVector::DotProduct(Along, Into)), 0.f);
		if (Came < KickFixedMinSpeed)
		{
			continue;
		}
		FHitResult Knock = Hit;
		Knock.ImpactNormal = -Into;
		Knock.ImpactPoint = Hit.bStartPenetrating ? To + Along * KickFixedReachCm : FVector(Hit.ImpactPoint);
		const float Harm = Creature->Balance->KnockFoot(KickNet.bLeftLeg ? AedirKickFootLeftBone : AedirKickFootRightBone, Came, Knock);
		KnockOffFixedThing(Knock, -Into, ComputeImpactEnergy(KickBlowMassKg * GetStrengthBlowScale(), Came), TEXT("kick on something fixed"));
		ApplyLimbInjury(KickNet.bLeftLeg ? EAedirLimb::LeftLeg : EAedirLimb::RightLeg, Harm * AedirImpactInjuryPerDamage);
		Creature->Balance->ApplyBalanceImpact(-Into, KickFixedRecoilBalance);
		return true;
	}
	return false;
}

void UAedirCombatComponent::ApplyKickImpact(AAedirCreature* Victim, const FHitResult& Hit, const FVector& FootMotion, float FootSpeed)
{
	// A kick lands as a punch does: by how fast the foot comes into the body where it meets it, with the weight of a blow
	// (KickBlowMassKg, grown with strength), harming only where it lands and pushing the body no harder than a fist would.
	const FVector FootVelocity = FootMotion.GetSafeNormal() * FootSpeed;
	const float RelativeSpeed = FMath::Min(FMath::Max(0.f, static_cast<float>(FVector::DotProduct(FootVelocity - Victim->GetVelocity(), -Hit.ImpactNormal))), AedirKickMaxFootSpeed);
	// Heard by how fast the foot went, even met glancing.
	const float Heard = FMath::Max(RelativeSpeed, static_cast<float>((FootVelocity - Victim->GetVelocity()).Size()) * 0.6f);
	float VictimKg = 0.f;
	const FVector Before = BodyLaunchVelocity(Victim, &VictimKg);
	const float Knock = CombatKnockbackScale(nullptr, true) * FistPushShare * KickPushShare;
	const float MassEff = KickBlowMassKg * GetStrengthBlowScale();
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[KickLaunch] %s kicks %s on %s: foot %.0f cm/s, %.0f cm/s into the body, %.0f J; pushed with %.0f J at %.0f cm/s of %.1f kg (bone push %.0f kg cm/s); the body %.1f kg, going %.0f cm/s, down %d"),
		*Creature->GetName(), *Victim->GetName(), *Hit.BoneName.ToString(), FootSpeed, RelativeSpeed, ComputeImpactEnergy(MassEff, RelativeSpeed), ComputeImpactEnergy(MassEff, RelativeSpeed) * AedirImpactBodyEnergyShare * Knock,
		RelativeSpeed * Knock, MassEff, MassEff * RelativeSpeed * Knock * 0.1f, VictimKg, Before.Size(), Victim->Balance && Victim->Balance->IsRagdoll() ? 1 : 0);
	ApplyBodyPartBlow(Victim, Hit, FootMotion, RelativeSpeed, Heard, KickBlowMassKg, KickPushShare, EAedirSfx::PunchBody, -1.f, TEXT("Kick"));
	KickLaunchVictim = Victim;
	KickLaunchLeft = KickLaunchWatchSeconds;
	KickLaunchBefore = Before;
	// Watched for touches of the kicker's own body on it, only while the hit log is on.
	StopKickContactWatch();
	if (CVarAedirHitLog.GetValueOnGameThread() != 0 && Victim->GetMesh())
	{
		USkeletalMeshComponent* Body = Victim->GetMesh();
		KickContactBody = Body;
		bKickContactNotifyWas = Body->BodyInstance.bNotifyRigidBodyCollision;
		Body->SetNotifyRigidBodyCollision(true);
		Body->OnComponentHit.AddDynamic(this, &UAedirCombatComponent::OnKickVictimTouched);
		KickContactLeft = AedirKickContactWatchSeconds;
		KickContacts = 0;
		KickContactMost = 0.f;
		KickContactTotal = 0.f;
	}
	KickLaunchWay = FootMotion.GetSafeNormal();
	KickLaunchPeak = 0.f;
	KickLaunchPeakAt = 0.f;
	KickLaunchTaken = 0.f;
	OnKick.Broadcast(Victim);
}

FVector UAedirCombatComponent::BodyLaunchVelocity(const AAedirCreature* Body, float* OutMassKg)
{
	FVector Momentum = FVector::ZeroVector;
	float Kg = 0.f;
	if (const USkeletalMeshComponent* Mesh = Body ? Body->GetMesh() : nullptr)
	{
		for (const FBodyInstance* Part : Mesh->Bodies)
		{
			if (Part && Part->IsInstanceSimulatingPhysics())
			{
				const float PartKg = Part->GetBodyMass();
				Momentum += Part->GetUnrealWorldVelocity() * PartKg;
				Kg += PartKg;
			}
		}
	}
	if (OutMassKg)
	{
		*OutMassKg = Body && Body->GetMesh() ? Body->GetMesh()->CalculateMass() : Kg;
	}
	// Only a few parts in physics (an arm hanging loose) do not tell how the whole goes: then it goes as it walks.
	const float WholeKg = OutMassKg ? *OutMassKg : (Body && Body->GetMesh() ? Body->GetMesh()->CalculateMass() : Kg);
	if (Kg > 0.5f * WholeKg && Kg > KINDA_SMALL_NUMBER)
	{
		return Momentum / Kg;
	}
	return Body ? Body->GetVelocity() : FVector::ZeroVector;
}

void UAedirCombatComponent::OnKickVictimTouched(UPrimitiveComponent* Touched, AActor* OtherActor, UPrimitiveComponent* OtherPart, FVector NormalImpulse, const FHitResult& Hit)
{
	if (OtherActor != Creature)
	{
		return;
	}
	const float Push = static_cast<float>(NormalImpulse.Size());
	++KickContacts;
	KickContactMost = FMath::Max(KickContactMost, Push);
	KickContactTotal += Push;
	UE_LOG(LogAedir, Log, TEXT("[KickContact] %s's %s touches %s's %s: push %.0f kg cm/s (%.0f cm/s on a 60 kg body)"), *GetNameSafe(Creature), *Hit.MyBoneName.ToString(),
		*GetNameSafe(Touched ? Touched->GetOwner() : nullptr), *Hit.BoneName.ToString(), Push, Push / 60.f);
}

void UAedirCombatComponent::StopKickContactWatch()
{
	if (UPrimitiveComponent* Body = KickContactBody.Get())
	{
		Body->OnComponentHit.RemoveDynamic(this, &UAedirCombatComponent::OnKickVictimTouched);
		Body->SetNotifyRigidBodyCollision(bKickContactNotifyWas);
		UE_LOG(LogAedir, Log, TEXT("[KickContact] %s: %d touches of the kicker's body, the hardest %.0f, %.0f kg cm/s in all"), *GetNameSafe(Body->GetOwner()), KickContacts, KickContactMost, KickContactTotal);
	}
	KickContactBody.Reset();
	KickContactLeft = 0.f;
}

void UAedirCombatComponent::UpdateKickLaunch(float DeltaTime)
{
	if (KickContactLeft > 0.f)
	{
		KickContactLeft -= DeltaTime;
		if (KickContactLeft <= 0.f)
		{
			StopKickContactWatch();
		}
	}
	if (KickLaunchLeft <= 0.f)
	{
		return;
	}
	AAedirCreature* Victim = KickLaunchVictim.Get();
	KickLaunchLeft -= DeltaTime;
	if (!Victim || !IsAuthoritative())
	{
		KickLaunchLeft = 0.f;
		return;
	}
	const float Watched = KickLaunchWatchSeconds - KickLaunchLeft;
	// Only what the kick gave, the way it went: its own running, and its falling, are left to it.
	const FVector Going = BodyLaunchVelocity(Victim);
	const float Gain = static_cast<float>(FVector::DotProduct(Going - KickLaunchBefore, KickLaunchWay));
	if (Gain > KickLaunchPeak)
	{
		KickLaunchPeak = Gain;
		KickLaunchPeakAt = Watched;
	}
	if (Gain > KickMostLaunchSpeed)
	{
		// What goes over is taken off every part alike, and off its walking too.
		const FVector Over = KickLaunchWay * (Gain - KickMostLaunchSpeed);
		if (USkeletalMeshComponent* Mesh = Victim->GetMesh())
		{
			for (FBodyInstance* Part : Mesh->Bodies)
			{
				if (Part && Part->IsInstanceSimulatingPhysics())
				{
					Part->SetLinearVelocity(Part->GetUnrealWorldVelocity() - Over, false);
				}
			}
		}
		if (UCharacterMovementComponent* Movement = Victim->GetCharacterMovement())
		{
			const float Walked = static_cast<float>(FVector::DotProduct(Movement->Velocity - KickLaunchBefore, KickLaunchWay));
			if (Walked > KickMostLaunchSpeed)
			{
				Movement->Velocity -= KickLaunchWay * (Walked - KickMostLaunchSpeed);
			}
		}
		KickLaunchTaken = FMath::Max(KickLaunchTaken, static_cast<float>(Over.Size()));
	}
	if (KickLaunchLeft <= 0.f)
	{
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[KickLaunch] %s was sent off by the kick at most %.0f cm/s faster the way it went, %.2f s after it; %.0f cm/s taken off it (most %.0f), down %d"),
			*Victim->GetName(), KickLaunchPeak, KickLaunchPeakAt, KickLaunchTaken, KickMostLaunchSpeed, Victim->Balance && Victim->Balance->IsRagdoll() ? 1 : 0);
	}
}

EAedirSfx UAedirCombatComponent::FistSoundAt(FName Bone, EAedirBodyZone Zone)
{
	const FString StruckBone = Bone.ToString();
	const bool bForearm = StruckBone.Contains(TEXT("lowerarm")) || StruckBone.StartsWith(TEXT("hand_")) || StruckBone.StartsWith(TEXT("thumb_"))
		|| StruckBone.StartsWith(TEXT("index_")) || StruckBone.StartsWith(TEXT("middle_")) || StruckBone.StartsWith(TEXT("ring_")) || StruckBone.StartsWith(TEXT("pinky_"));
	return Zone == EAedirBodyZone::Head ? EAedirSfx::PunchFace : bForearm ? EAedirSfx::PunchForearm : EAedirSfx::PunchBody;
}

void UAedirCombatComponent::ApplyBodyPartBlow(AAedirCreature* Victim, const FHitResult& Hit, const FVector& Motion, float RelativeSpeed, float SoundSpeed, float MassKg, float PushShare, EAedirSfx Sound, float SoundTake, const TCHAR* Label)
{
	const FName Bone = Hit.BoneName;
	const EAedirBodyZone Zone = ClassifyBodyZone(Bone);
	const FVector& FootMotion = Motion;
	const float MassEff = MassKg * GetStrengthBlowScale();
	const float Energy = ComputeImpactEnergy(MassEff, RelativeSpeed);
	// Whatever it does, a blow that comes in fast enough is heard.
	if (SoundSpeed >= KickSoundMinSpeed)
	{
		const float SpeedShare = FMath::Clamp((SoundSpeed - PunchSoundSpeedMin) / FMath::Max(PunchSoundSpeedMax - PunchSoundSpeedMin, 1.f), 0.f, 1.f);
		// With no take of its own (a kick) it sounds as a fist landing there would: on the face, on a forearm or hand, or on the
		// rest of the body, the take the one of its speed.
		const EAedirSfx Heard = SoundTake >= 0.f ? Sound : FistSoundAt(Bone, Zone);
		UAedirSfxSubsystem::Play(this, Heard, Hit.ImpactPoint, FMath::Lerp(PunchSoundLoudMin, PunchSoundLoudMax, SpeedShare), SoundTake >= 0.f ? SoundTake : SpeedShare);
	}
	if (Creature->IsFriendOf(Victim))
	{
		PushFriend(Victim, Bone, Zone, Hit.ImpactPoint, FootMotion, Energy, MassEff, RelativeSpeed);
		return;
	}
	if (RelativeSpeed < FMath::Min(MinImpactSpeed, AedirFistMinImpactSpeed))
	{
		UE_LOG(LogAedir, Log, TEXT("[%s] %s touched %s on %s at %.0f cm/s: too slow to count"), Label, *Creature->GetName(), *Victim->GetName(), *Bone.ToString(), RelativeSpeed);
		return;
	}
	// A hard kick or headbutt knocks a little dust off the body, as a fist does.
	KnockDust(Hit.ImpactPoint, -FootMotion.GetSafeNormal(), Energy, Label);
	const float ArmorFactor = 1.f - (Victim->Interaction ? Victim->Interaction->GetArmorAt(Bone, Hit.ImpactPoint, EAedirDamageType::Blunt).Protection : 0.f);
	if (Zone == EAedirBodyZone::Head && Victim->Stats)
	{
		Victim->Stats->LoseConsciousness(FMath::Max(Energy * ArmorFactor - SensesFreeJoules, 0.f) * SensesPerJoule);
	}
	const float Harm = FMath::SmoothStep(FistNoHarmJoules, FMath::Max(FistFullHarmJoules, FistNoHarmJoules + 1.f), Energy * ArmorFactor);
	const float FistShare = Zone == EAedirBodyZone::Head ? FistHeadShare : Zone == EAedirBodyZone::Arm ? FistArmShare : Zone == EAedirBodyZone::Leg ? FistLegShare : FistTrunkShare;
	TakeWind(Victim, Zone, Energy * ArmorFactor * FistBodyStaminaPerJoule);
	const float RawDamage = Energy * ImpactDamageScale * ComputeDamageTypeFactor(EAedirDamageType::Blunt, 0.f) * GetZoneDamageMultiplier(Zone) * ArmorFactor * Harm * FistShare + FistDamage * Harm * FistShare;
	const float MaxShare = Zone == EAedirBodyZone::Head ? HeadBlowMaxHealthShare : BlowMaxHealthShare;
	const float Damage = !Victim->Stats ? RawDamage : FMath::Min(RawDamage, Victim->Stats->GetMaxHealth() * MaxShare);
	const float KickDamage = Victim->ReceiveCreatureDamage(Damage, Zone == EAedirBodyZone::Head ? EAedirHarm::HeadKnock : EAedirHarm::Knock);
	if (Zone == EAedirBodyZone::Head && Victim->Stats)
	{
		Victim->Stats->TakeHeadBlow(KickDamage);
	}
	if (AAedirPlayerCharacter* Kicker = Cast<AAedirPlayerCharacter>(Creature))
	{
		Kicker->ShakeViewFromStrike(KickDamage);
	}

	EAedirLimb Limb = EAedirLimb::LeftArm;
	if (Victim->Combat && GetBoneLimb(Bone, Limb))
	{
		Victim->Combat->ApplyLimbInjury(Limb, Damage * AedirImpactInjuryPerDamage);
	}

	if (Victim->Balance)
	{
		FAedirImpactInfo Impact;
		Impact.Bone = Bone;
		Impact.Zone = Zone;
		const float Knock = CombatKnockbackScale(nullptr, true) * FistPushShare * PushShare;
		Impact.EnergyJoules = Energy * AedirImpactBodyEnergyShare * Knock;
		Impact.Direction = FootMotion.GetSafeNormal();
		Impact.Location = Hit.ImpactPoint;
		Impact.MassKg = MassEff;
		Impact.RelativeSpeed = RelativeSpeed * Knock;
		Victim->Balance->ApplyHitReaction(Impact);
	}

	if (Victim->Wounds)
	{
		Victim->Wounds->AddWound(Bone, Hit.ImpactPoint, Hit.ImpactNormal, EAedirDamageType::Blunt, Energy, 1.f - ArmorFactor, FootMotion, RelativeSpeed);
		CrushPlace(Victim, Bone, Hit.ImpactPoint, Hit.ImpactNormal, Energy, 1.f - ArmorFactor);
	}
	if (AAedirNpc* VictimNpc = Cast<AAedirNpc>(Victim))
	{
		VictimNpc->OnAttackedBy(Creature);
	}
	else
	{
		// Nobody's mind of its own to tell, but those about see it: its followers and close friends come to its help.
		AAedirNpc::TellWitnesses(Victim, Creature);
	}
	UE_LOG(LogAedir, Log, TEXT("[%s] %s struck %s on %s, %.0f cm/s, %.1f kg, %.0f J, %.1f damage, balance %.2f, down %d"), Label, *Creature->GetName(), *Victim->GetName(), *Bone.ToString(), RelativeSpeed, MassEff, Energy, KickDamage,
		Victim->Balance ? Victim->Balance->GetBalance() : 1.f, Victim->Balance && Victim->Balance->IsRagdoll() ? 1 : 0);
}

FVector UAedirCombatComponent::GetFootBoneWorld(bool bLeftLeg) const
{
	if (!Creature)
	{
		return FVector::ZeroVector;
	}

	const USkeletalMeshComponent* Mesh = Creature->GetMesh();
	if (!Mesh)
	{
		return Creature->GetActorLocation();
	}

	return Mesh->GetBoneLocation(bLeftLeg ? AedirKickFootLeftBone : AedirKickFootRightBone);
}

FVector UAedirCombatComponent::GetPelvisWorld() const
{
	if (!Creature)
	{
		return FVector::ZeroVector;
	}

	const USkeletalMeshComponent* Mesh = Creature->GetMesh();
	return Mesh ? Mesh->GetBoneLocation(AedirKickPelvisBone) : Creature->GetActorLocation();
}

void UAedirCombatComponent::ServerStartKick_Implementation()
{
	TryStartKick();
}

void UAedirCombatComponent::ServerSetGuard_Implementation(EAedirHand Hand, bool bActive)
{
	SetGuardInternal(Hand, bActive);
}

void UAedirCombatComponent::ServerSetHandModes_Implementation(bool bNewOffHandFree, bool bNewHalfSword)
{
	bOffHandFree = bNewOffHandFree;
	bHalfSwordToggled = bNewHalfSword;
}

void UAedirCombatComponent::SetOffHandFree(bool bFree)
{
	bOffHandFree = bFree;
	if (!IsAuthoritative())
	{
		ServerSetHandModes(bOffHandFree, bHalfSwordToggled);
	}
}

void UAedirCombatComponent::ToggleHalfSword()
{
	bHalfSwordToggled = !bHalfSwordToggled;
	if (!IsAuthoritative())
	{
		ServerSetHandModes(bOffHandFree, bHalfSwordToggled);
	}
}

void UAedirCombatComponent::ServerUpdateArmAim_Implementation(EAedirHand Hand, FVector2D Aim, float Extension)
{
	if (!IsGuardActive(Hand) || IsSecondaryGripHand(Hand))
	{
		return;
	}

	FAedirArmDynamics& Arm = GetArm(Hand);
	Arm.AimOffsetDeg = FVector2D(
		FMath::Clamp(Aim.X, -AedirArmAimYawLimit, AedirArmAimYawLimit),
		FMath::Clamp(Aim.Y, AedirArmAimPitchMin, AedirArmAimPitchMax));
	Arm.Extension = FMath::Clamp(Extension, 0.f, 1.f);
}

void UAedirCombatComponent::KnockDust(const FVector& Point, const FVector& Normal, float EnergyJoules, const TCHAR* What)
{
	KnockDustBetween(Point, Normal, EnergyJoules, FVector2D(FistDustFromJoules, FistDustFullJoules), What);
}

void UAedirCombatComponent::KnockDustBetween(const FVector& Point, const FVector& Normal, float EnergyJoules, const FVector2D& JoulesMinMax, const TCHAR* What)
{
	// Decided once where the blow is, then thrown on every machine; one body puffs at most once in the dust's cooldown.
	float Strength = 0.f;
	if (!IsAuthoritative() || !AAedirDustPuff::StrengthFromJoules(EnergyJoules, JoulesMinMax, Strength) || !AAedirDustPuff::ClaimSource(GetWorld(), this))
	{
		return;
	}
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 || AAedirDustPuff::IsLogging(), LogAedir, Log, TEXT("[Dust] %s's %s knocks dust off at %.0f J, strength %.2f"), *Creature->GetName(), What, EnergyJoules, Strength);
	MulticastFistDust(Point, Normal.GetSafeNormal(), Strength);
}

void UAedirCombatComponent::KnockDustOnWorld(const FHitResult& Hit, const FVector& Normal, float EnergyJoules, bool bWeapon, const TCHAR* What)
{
	// Dry ground gives the most, wood less, stone a little; a weapon's blow is weighed on its own scale, a fist's on the fist's.
	const float Share = AAedirDustPuff::GroundShare(AAedirDustPuff::GroundOf(Hit));
	KnockDustBetween(Hit.ImpactPoint, Normal, EnergyJoules * Share, bWeapon ? WeaponDustJoulesMinMax : FVector2D(FistDustFromJoules, FistDustFullJoules), What);
}

void UAedirCombatComponent::KnockOffFixedThing(const FHitResult& Hit, const FVector& Normal, float EnergyJoules, const TCHAR* What)
{
	// Decided once where the blow is, then thrown on every machine; one body throws at most once in the dust's cooldown.
	const EAedirDustGround Ground = AAedirDustPuff::GroundOf(Hit);
	float Strength = 0.f;
	if (!IsAuthoritative() || !AAedirDustPuff::StrengthFromJoules(EnergyJoules, FixedKnockOffJoulesMinMax, Strength) || !AAedirDustPuff::ClaimSource(GetWorld(), this))
	{
		UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 || AAedirDustPuff::IsLogging(), LogAedir, Log, TEXT("[Dust] %s's %s on %s at %.0f J throws nothing off (from %.0f J)"), *Creature->GetName(), What,
			*GetNameSafe(Hit.GetActor()), EnergyJoules, FixedKnockOffJoulesMinMax.X);
		return;
	}
	UE_CLOG(CVarAedirHitLog.GetValueOnGameThread() != 0 || AAedirDustPuff::IsLogging(), LogAedir, Log, TEXT("[Dust] %s's %s knocks %s off %s at %.0f J, strength %.2f"), *Creature->GetName(), What,
		*StaticEnum<EAedirDustGround>()->GetNameStringByValue(static_cast<int64>(Ground)), *GetNameSafe(Hit.GetActor()), EnergyJoules, Strength);
	MulticastKnockOff(Hit.ImpactPoint, Normal.GetSafeNormal(), Strength, static_cast<uint8>(Ground));
}

void UAedirCombatComponent::MulticastKnockOff_Implementation(FVector_NetQuantize Point, FVector_NetQuantizeNormal Normal, float Strength, uint8 Ground)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const EAedirDustGround Kind = static_cast<EAedirDustGround>(Ground);
	AAedirDustPuff::Spawn(GetWorld(), Point, Normal, Strength, AAedirDustPuff::LookOf(Kind));
	AAedirKnockBits::Spawn(GetWorld(), Point, Normal, Strength, Kind);
}

void UAedirCombatComponent::MulticastFistDust_Implementation(FVector_NetQuantize Point, FVector_NetQuantizeNormal Normal, float Strength)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	AAedirDustPuff::Spawn(GetWorld(), Point, Normal, Strength);
}

void UAedirCombatComponent::MulticastArmourDent_Implementation(AAedirCreature* Victim, FName Bone, FVector_NetQuantize Point, FVector_NetQuantizeNormal Normal, float EnergyJoules)
{
	USkeletalMeshComponent* Body = Victim ? Victim->GetMesh() : nullptr;
	static TWeakObjectPtr<UMaterialInterface> DentMaterial;
	if (!DentMaterial.IsValid())
	{
		DentMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/M_ArmourDent.M_ArmourDent"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	if (!Body || !DentMaterial.IsValid() || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// The dent is pressed into whatever lies outermost at the place: the plate over the body.
	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(DentMaterial.Get(), Victim);
	Material->SetScalarParameterValue(TEXT("Depth"), FMath::Clamp(EnergyJoules / 300.f, 0.4f, 1.2f));
	Material->SetScalarParameterValue(TEXT("Seed"), FMath::FRandRange(0.f, 10.f));
	const float Radius = FMath::Clamp(AedirDentRadiusMinCm + EnergyJoules / AedirDentJoulesPerCm, AedirDentRadiusMinCm, AedirDentRadiusMaxCm);
	FRotator Rotation = FRotationMatrix::MakeFromX(-FVector(Normal)).Rotator();
	Rotation.Roll = FMath::FRandRange(0.f, 360.f);
	if (UDecalComponent* Dent = UGameplayStatics::SpawnDecalAttached(Material, FVector(AedirDentDepthCm, Radius, Radius), Body, Bone, FVector(Point), Rotation, EAttachLocation::KeepWorldPosition, 0.f))
	{
		Dent->SetFadeScreenSize(0.f);
	}
}

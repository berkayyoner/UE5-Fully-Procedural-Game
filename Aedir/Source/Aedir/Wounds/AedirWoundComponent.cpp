#include "Wounds/AedirWoundComponent.h"

#include "Creature/AedirCreature.h"
#include "Combat/AedirCombatComponent.h"
#include "Items/AedirInteractionComponent.h"
#include "Physics/AedirBalanceComponent.h"
#include "Wounds/AedirSever.h"
#include "Wounds/AedirEyeComponent.h"

#include "Aedir.h"
#include "Components/DecalComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "RenderUtils.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "ReferenceSkeleton.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "Net/UnrealNetwork.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectIterator.h"
#include "HAL/IConsoleManager.h"
#include "Wounds/AedirBloodSubsystem.h"
#include "Wounds/AedirHitchLog.h"
#include "Weather/AedirWeatherManager.h"
#include "Items/AedirItemActor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "Camera/PlayerCameraManager.h"
#include "Containers/Ticker.h"
#include "GameFramework/PlayerController.h"
#include "ProceduralMeshComponent.h"
#include "TimerManager.h"
#include "Misc/ScopeExit.h"

namespace
{
	// How much more than its cutting energy a single blow needs to take off a limb that has not been hurt yet.
	// A cut counts towards taking a limb off from this share of what parts it; the limb gives once its cuts add up to this
	// share, or at once to a single blow of this share; an injured limb needs this share of it.
	constexpr float AedirSeverGoodCutShare = 0.85f;
	constexpr float AedirSeverInjuredShare = 0.7f;
	// A game day passes in 72 real minutes; a bruise is gone in a week of them.
	constexpr float AedirGameDaySeconds = 72.f * 60.f;
	constexpr float AedirBruiseHealDays = 7.f;
	constexpr double AedirWoundBandageSeconds = 60.0;
	constexpr float WoundTickIntervalSeconds = 0.25f;
	// Wound ids are one byte, so no more than this can be told apart.
	constexpr int32 WoundMaxCount = 250;
	constexpr float WoundMergeDistance = 8.f;
	constexpr float WoundArmorSeverityFactor = 0.7f;
	constexpr float WoundBluntReferenceEnergy = 90.f;
	constexpr float WoundSlashReferenceEnergy = 150.f;
	constexpr float WoundPierceReferenceEnergy = 130.f;
	constexpr float WoundBluntMinEnergy = 6.f;
	constexpr float WoundBluntMaxArmor = 0.85f;
	constexpr float WoundSlashMinEnergy = 20.f;
	constexpr float WoundSlashMaxArmor = 0.6f;
	constexpr float WoundPierceMinEnergy = 18.f;
	constexpr float WoundPierceMaxArmor = 0.7f;
	constexpr float WoundDecalDepth = 6.f;
	constexpr float WoundDripMinInterval = 0.15f;
	constexpr float WoundDripMaxInterval = 0.6f;
	// The most drops let go from one wound at one look at it.
	constexpr int32 WoundDripsMostAtOnce = 8;
	// A drip off a body lying down that would fall on more of the body moves out this far at a time, at most this many times.
	constexpr double WoundDripRunOverStepCm = 4.0;
	constexpr int32 WoundDripRunOverSteps = 12;
	constexpr double WoundDripPastShapesCm = 5.0;
	// How far down the ground under a drip is looked for, and how far above it a drop that is due already let go starts (cm).
	constexpr double WoundDripGroundSearchCm = 400.0;
	constexpr double WoundDripAboveGroundCm = 1.0;
	constexpr float WoundDripMinRate = 0.2f;
	constexpr float WoundDripMaxRate = 2.5f;
	constexpr float WoundDripGravityVelocity = -20.f;
	constexpr float WoundDripCarryScale = 0.3f;

	struct FWoundMaterialSlot
	{
		explicit FWoundMaterialSlot(const TCHAR* Path)
			: Soft(FSoftObjectPath(FString(Path)))
		{
		}

		TSoftObjectPtr<UMaterialInterface> Soft;
		TWeakObjectPtr<UMaterialInterface> Material;
		bool bMissing = false;
	};

	// Loads the material once; a missing asset is logged a single time and the decal is skipped from then on.
	UMaterialInterface* WoundResolveMaterial(FWoundMaterialSlot& Slot)
	{
		if (UMaterialInterface* Loaded = Slot.Material.Get())
		{
			return Loaded;
		}

		if (Slot.bMissing)
		{
			return nullptr;
		}

		if (UMaterialInterface* Loaded = Slot.Soft.LoadSynchronous())
		{
			Slot.Material = Loaded;
			return Loaded;
		}

		Slot.bMissing = true;
		UE_LOG(LogAedir, Warning, TEXT("Wound material %s is missing, wound decals are skipped"), *Slot.Soft.ToSoftObjectPath().ToString());
		return nullptr;
	}

	FWoundMaterialSlot& WoundBruiseSlot()
	{
		static FWoundMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_Wound_Bruise.M_Wound_Bruise"));
		return Slot;
	}

	FWoundMaterialSlot& WoundRunSlot()
	{
		static FWoundMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_BloodRun.M_BloodRun"));
		return Slot;
	}

	// Blood runs from an open wound down the skin: this wide, this long for the worst wound, at this share of its length a
	// second for a wound bleeding at a point of health a second, and it dries over a minute once the wound has closed.
	constexpr float WoundRunHalfWidthCm = 3.2f;
	constexpr float WoundRunHalfLengthMinCm = 7.f;
	constexpr float WoundRunHalfLengthPerSeverityCm = 11.f;
	constexpr float WoundRunShareBase = 0.03f;
	constexpr float WoundRunSharePerBleed = 0.05f;
	constexpr float WoundRunDrySeconds = 60.f;
	constexpr float WoundRunDepthCm = 10.f;
	constexpr float WoundRunOpenShare = 0.15f;
	constexpr float WoundRunOpenPerSeverity = 0.35f;
	// The material that draws blood on the skin, and how many wounds it holds at once.
	const TCHAR* const WoundSkinBloodPath = TEXT("/Game/Aedir/Materials/M_AedirBloodSkin.M_AedirBloodSkin");
	// The skin material's data texture is this wide: one texel for each wound it can draw.
	constexpr int32 WoundSkinBloodSlots = 256;
	TAutoConsoleVariable<int32> CVarAedirSkinBloodLog(TEXT("aedir.SkinBloodLog"), 0, TEXT("Log where each wound's blood is drawn on the skin (1); and where it drips off a body lying down (2)."));
	TAutoConsoleVariable<int32> CVarAedirCutWall(TEXT("aedir.CutWall"), 0, TEXT("Draw the walls of the open cuts, the skin's thickness down to the muscle and the muscle down to the bone (1), or leave the layers' own faces alone to show in them (0); 2 draws the walls where they are laid, in the engine's plain grid, without their own material moving them onto the cuts' edges."));
	TAutoConsoleVariable<int32> CVarAedirHideWoundLayers(TEXT("aedir.HideWoundLayers"), 0, TEXT("Hide layers under the skin to see what a cut shows: 1 the bones, 2 the muscle, 3 both; 4 takes the whole skin away and draws all the muscle model (adds to the others)."));
	TAutoConsoleVariable<int32> CVarAedirWoundLayerView(TEXT("aedir.WoundLayerView"), 0, TEXT("Draw what a cut shows by kind: 1 the muscle's faces seen from the front green, from behind red, the skin's inside blue; 2 how deep under the skin each point of the muscle lies, in bands."));
	TAutoConsoleVariable<float> CVarAedirMusclePush(TEXT("aedir.MusclePush"), -1.f, TEXT("How far the muscle under a cut is pushed out towards the skin (cm); below 0 the material's own."));
	TAutoConsoleVariable<float> CVarAedirMusclePushFall(TEXT("aedir.MusclePushFall"), -1.f, TEXT("Over how far past a cut's opening the muscle's push fades out (cm); below 0 the material's own."));
	TAutoConsoleVariable<float> CVarAedirMuscleRemap(TEXT("aedir.MuscleRemap"), -1.f, TEXT("How far the muscle's picture is carried over to wet muscle's colours (0 its own colours, 1 all the way); below 0 the material's own."));
	TAutoConsoleVariable<float> CVarAedirBloodFilm(TEXT("aedir.BloodFilm"), -1.f, TEXT("How thick the blood lies on the skin where it lies full (cm), for every body; below 0 each body's own SkinBloodFilmCm."));
	TAutoConsoleVariable<FString> CVarAedirMuscleMid(TEXT("aedir.MuscleMid"), TEXT(""), TEXT("The wet muscle's middle colour the muscle's picture is carried to, as \"R G B\" (linear); empty the material's own."));
	TAutoConsoleVariable<FString> CVarAedirMusclePale(TEXT("aedir.MusclePale"), TEXT(""), TEXT("The colour the brightest of the muscle's picture (its tendons and sheaths) is carried to, as \"R G B\" (linear); empty or off the material's own."));
	TAutoConsoleVariable<float> CVarAedirMusclePaleCurve(TEXT("aedir.MusclePaleCurve"), -1.f, TEXT("By what power the muscle's picture past its middle brightness goes to its pale colour (higher: only its brightest goes pale); below 0 the material's own."));
	TAutoConsoleVariable<float> CVarAedirCutBottomSky(TEXT("aedir.CutBottomSky"), -1.f, TEXT("The light at the bottom of a cut (the muscle's and the skin's insides), as so many times the sky light a face open to the sky takes; below 0 the materials' own."));
	TAutoConsoleVariable<float> CVarAedirMuscleMidAt(TEXT("aedir.MuscleMidAt"), -1.f, TEXT("At what brightness of the muscle's picture its middle colour lies (0..1); below 0 the material's own."));
	// aedir.SkinBloodShown 0/1: takes the blood and bruises laid on the skin off every body and puts them back, to see and
	// time what they cost.
	FAutoConsoleCommandWithWorldAndArgs AedirSkinBloodShown(TEXT("aedir.SkinBloodShown"), TEXT("aedir.SkinBloodShown <0/1>: take the blood and bruises drawn on the skin off every body (0) or put them back (1)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			static TMap<TWeakObjectPtr<USkeletalMeshComponent>, TWeakObjectPtr<UMaterialInterface>> Taken;
			const bool bShown = !Args.IsValidIndex(0) || FCString::Atoi(*Args[0]) != 0;
			if (bShown)
			{
				for (const TPair<TWeakObjectPtr<USkeletalMeshComponent>, TWeakObjectPtr<UMaterialInterface>>& Pair : Taken)
				{
					if (Pair.Key.IsValid() && Pair.Value.IsValid())
					{
						Pair.Key->SetOverlayMaterial(Pair.Value.Get());
					}
				}
				Taken.Reset();
				return;
			}
			for (TObjectIterator<USkeletalMeshComponent> It; It; ++It)
			{
				const UMaterialInstanceDynamic* Overlay = Cast<UMaterialInstanceDynamic>(It->GetOverlayMaterial());
				if (It->GetWorld() == World && Overlay && Overlay->Parent && Overlay->Parent->GetName() == TEXT("M_AedirBloodSkin"))
				{
					Taken.Add(*It, It->GetOverlayMaterial());
					It->SetOverlayMaterial(nullptr);
				}
			}
			UE_LOG(LogAedir, Display, TEXT("[Wounds] skin blood taken off %d meshes"), Taken.Num());
		}));
	constexpr float RollBodySideToleranceDegrees = 25.f;
	// How fast a held body is turned back towards its side: this share of how far off it lies, a second.
	constexpr float RollBodyHoldTurnPerSecond = 6.f;

	// How far round its length (degrees) the body must turn to lie with that side up: the right shoulder straight under the
	// left for the left up, the other way for the right.
	float RollBodyToSide(const USkeletalMeshComponent& Mesh, bool bLeftUp, FVector& Axis)
	{
		const FVector Length = Mesh.GetBoneLocation(TEXT("head")) - Mesh.GetBoneLocation(TEXT("pelvis"));
		Axis = FVector(Length.X, Length.Y, 0.0).GetSafeNormal();
		const FVector Across = Mesh.GetBoneLocation(TEXT("clavicle_r")) - Mesh.GetBoneLocation(TEXT("clavicle_l"));
		const FVector Now = FVector::VectorPlaneProject(Across, Axis).GetSafeNormal();
		const FVector Wanted(0.0, 0.0, bLeftUp ? -1.0 : 1.0);
		return FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(Axis, FVector::CrossProduct(Now, Wanted))), static_cast<float>(FVector::DotProduct(Now, Wanted))));
	}
	// aedir.RollBody <degrees>: drops the player's body limp if it stands, and turns a fallen one about its length as one
	// (every part moved round the hips, a little above the ground to fall back onto it), to lay it on its side and see the
	// blood run there; 0 tells how it lies; left or right turns it as far as it takes to lie on that side up (none if it
	// already lies within RollBodySideToleranceDegrees of it), so a script can ask again after it settles; left or right
	// followed by hold and a number of seconds keeps it on that side so long, the trunk turned back each frame as far as it
	// rolls off (a hand holding it there, for looking at how the blood runs on a body lying on its side).
	FAutoConsoleCommandWithWorldAndArgs AedirRollBody(TEXT("aedir.RollBody"), TEXT("aedir.RollBody <degrees, below 0 the other way | left | right>: drop the player's body limp if it stands, or turn the fallen body about its length, to lay it on its side (left or right: that side up; 0: tell how it lies)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const AAedirCreature* Body = Cast<AAedirCreature>(UGameplayStatics::GetPlayerPawn(World, 0));
			USkeletalMeshComponent* Mesh = Body ? Body->GetMesh() : nullptr;
			if (!Mesh)
			{
				return;
			}
			const FVector Length = Mesh->GetBoneLocation(TEXT("head")) - Mesh->GetBoneLocation(TEXT("pelvis"));
			if (FMath::Abs(Length.GetSafeNormal().Z) > 0.7f)
			{
				if (Body->Balance)
				{
					Body->Balance->BuckleLeg();
				}
				UE_LOG(LogAedir, Display, TEXT("[Wounds] RollBody: the player's body stands, dropped limp; turn it once it lies"));
				return;
			}
			// How the shoulders lie: level on the back or the front, one over the other on a side.
			const FVector Across = Mesh->GetBoneLocation(TEXT("clavicle_r")) - Mesh->GetBoneLocation(TEXT("clavicle_l"));
			const float Shoulders = static_cast<float>(Across.GetSafeNormal().Z);
			float Degrees = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 0.f;
			const bool bSide = Args.IsValidIndex(0) && (Args[0] == TEXT("left") || Args[0] == TEXT("right"));
			const bool bLeftUp = bSide && Args[0] == TEXT("left");
			// Held on that side: each frame the trunk turned back about its length as far as it has rolled off.
			if (bSide && Args.IsValidIndex(2) && Args[1] == TEXT("hold"))
			{
				const double Until = FPlatformTime::Seconds() + FMath::Max(FCString::Atof(*Args[2]), 0.f);
				TWeakObjectPtr<USkeletalMeshComponent> Held(Mesh);
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Held, Until, bLeftUp](float)
				{
					USkeletalMeshComponent* Body = Held.Get();
					if (!Body || FPlatformTime::Seconds() > Until)
					{
						return false;
					}
					FVector Along;
					const float Off = FMath::DegreesToRadians(RollBodyToSide(*Body, bLeftUp, Along));
					for (FBodyInstance* Part : Body->Bodies)
					{
						const FString Bone = Part && Part->BodySetup.IsValid() ? Part->BodySetup->BoneName.ToString() : FString();
						if (Part && Part->IsInstanceSimulatingPhysics() && (Bone.StartsWith(TEXT("spine")) || Bone == TEXT("pelvis")))
						{
							const FVector Spin = Part->GetUnrealWorldAngularVelocityInRadians();
							Part->SetAngularVelocityInRadians(Spin - Along * FVector::DotProduct(Spin, Along) + Along * (Off * RollBodyHoldTurnPerSecond), false);
						}
					}
					return true;
				}));
				UE_LOG(LogAedir, Display, TEXT("[Wounds] RollBody: held on its side, the %s up, for %s s"), *Args[0], *Args[2]);
			}
			FVector Axis = FVector(Length.X, Length.Y, 0.0).GetSafeNormal();
			if (bSide)
			{
				Degrees = RollBodyToSide(*Mesh, bLeftUp, Axis);
				if (FMath::Abs(Degrees) < RollBodySideToleranceDegrees)
				{
					UE_LOG(LogAedir, Display, TEXT("[Wounds] RollBody: the body already lies on its side, the %s up (%.0f degrees off)"), *Args[0], Degrees);
					return;
				}
			}
			if (FMath::IsNearlyZero(Degrees))
			{
				UE_LOG(LogAedir, Display, TEXT("[Wounds] RollBody: the body lies %s (the right shoulder %.2f up from the left)"), FMath::Abs(Shoulders) > 0.6f ? TEXT("on its side") : TEXT("on its back or front"), Shoulders);
				return;
			}
			const FVector Middle = Mesh->GetBoneLocation(TEXT("pelvis"));
			const FQuat Turn(FVector(Length.X, Length.Y, 0.0).GetSafeNormal(), FMath::DegreesToRadians(Degrees));
			for (FBodyInstance* Part : Mesh->Bodies)
			{
				if (Part && Part->IsInstanceSimulatingPhysics())
				{
					const FTransform Was = Part->GetUnrealWorldTransform();
					Part->SetBodyTransform(FTransform(Turn * Was.GetRotation(), Middle + Turn.RotateVector(Was.GetLocation() - Middle) + FVector(0.0, 0.0, 12.0)), ETeleportType::TeleportPhysics);
					Part->SetLinearVelocity(FVector::ZeroVector, false);
					Part->SetAngularVelocityInRadians(FVector::ZeroVector, false);
					Part->WakeInstance();
				}
			}
			UE_LOG(LogAedir, Display, TEXT("[Wounds] RollBody: turned %.0f degrees about %s"), Degrees, *FVector(Length.X, Length.Y, 0.0).GetSafeNormal().ToCompactString());
		}));
	TAutoConsoleVariable<float> CVarAedirBruiseAgeHours(TEXT("aedir.BruiseAgeHours"), 0.f, TEXT("Show every bruise this many game hours older than it is, to see how it turns (0: as old as it is)."));

	FWoundMaterialSlot& WoundCutSlot()
	{
		static FWoundMaterialSlot Slot(TEXT("/Game/Aedir/Materials/M_Wound_Cut.M_Wound_Cut"));
		return Slot;
	}

	FWoundMaterialSlot& WoundSlotForType(EAedirWoundType Type)
	{
		return Type == EAedirWoundType::Bruise ? WoundBruiseSlot() : WoundCutSlot();
	}

	float WoundReferenceEnergy(EAedirDamageType DamageType)
	{
		switch (DamageType)
		{
		case EAedirDamageType::Slash:
			return WoundSlashReferenceEnergy;
		case EAedirDamageType::Pierce:
			return WoundPierceReferenceEnergy;
		case EAedirDamageType::Blunt:
		default:
			return WoundBluntReferenceEnergy;
		}
	}

	float WoundDecalRadius(EAedirWoundType Type, float Severity, uint8 BruiseMm, const FVector2D& CutMinMaxCm, float PunctureCm)
	{
		const float Alpha = FMath::Clamp(Severity, 0.f, 1.f);
		switch (Type)
		{
		case EAedirWoundType::Bruise:
			return FMath::Max(static_cast<float>(BruiseMm), 3.f) * 0.1f;
		case EAedirWoundType::Cut:
			return FMath::Lerp(static_cast<float>(CutMinMaxCm.X), static_cast<float>(CutMinMaxCm.Y), Alpha);
		case EAedirWoundType::Split:
			return FMath::Lerp(static_cast<float>(CutMinMaxCm.X), static_cast<float>(CutMinMaxCm.Y), Alpha) * 0.7f;
		case EAedirWoundType::Puncture:
		default:
			return PunctureCm;
		}
	}

	// Bone that a wound is attached to; NAME_None or an unknown bone falls back to the mesh root.
	FName WoundResolveBone(const USkeletalMeshComponent* Mesh, FName Bone)
	{
		return (!Bone.IsNone() && Mesh->DoesSocketExist(Bone)) ? Bone : NAME_None;
	}

	// The head and the face's own bones, where the eyes are.
	bool WoundIsFace(FName Bone)
	{
		const FString Name = Bone.ToString();
		return Name.StartsWith(TEXT("head")) || Name.StartsWith(TEXT("FACIAL"));
	}

	FTransform WoundBoneTransform(const USkeletalMeshComponent* Mesh, FName Bone)
	{
		const FName ResolvedBone = WoundResolveBone(Mesh, Bone);
		return ResolvedBone.IsNone() ? Mesh->GetComponentTransform() : Mesh->GetSocketTransform(ResolvedBone, RTS_World);
	}

	// Where a bone stands in the bind pose, the body's own frame in which the skin is drawn before it moves.
	FTransform WoundBindPose(const FReferenceSkeleton& Skeleton, FName Bone)
	{
		FTransform Pose = FTransform::Identity;
		for (int32 Index = Skeleton.FindBoneIndex(Bone); Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			Pose = Pose * Skeleton.GetRefBonePose()[Index];
		}
		return Pose;
	}

	// The skin's blood data: two rows (where, how) and the streams' rows under them: the wound's normal and how many
	// streams, then a row for each of at most four streams; last, the way a cut runs and half its length (none for a
	// bruise), along which its blood wells out and from whose lips it runs.
	constexpr int32 WoundSkinBloodStreamRow = 2;
	constexpr int32 WoundSkinBloodCutRow = 3 + 4;
	// Under a deep cut: how long the sheet of blood under it is (cm), and how many more runs it splits into.
	constexpr int32 WoundSkinBloodSheetRow = WoundSkinBloodCutRow + 1;
	// How heavily it bleeds: how much wider its runs are (0 as they were), how far past the cut's ends the sheet reaches and
	// how far the skin round it is smeared (cm), and for blood from elsewhere the whole of its radius shown (1).
	constexpr int32 WoundSkinBloodHeavyRow = WoundSkinBloodSheetRow + 1;
	constexpr int32 WoundSkinBloodRows = WoundSkinBloodHeavyRow + 1;

	// The open cuts' own data (see AedirEditor/Scripts/anatomy.py): at most this many at once, three rows.
	constexpr int32 WoundCutSlots = 64;
	constexpr int32 WoundCutRows = 3;
	// An edge's way along the skin shorter than this (of 1) says nothing of how the cut runs.
	constexpr double WoundCutWayLeast = 0.3;
	// A wound opened this short a time ago (s) is this same blow's own, not one it lands on.
	constexpr float WoundSameBlowSeconds = 0.15f;
	const TCHAR* const WoundAnatomyPath = TEXT("/Game/Aedir/Characters/Anatomy/");

	// A mesh's surface in the bind pose as points this close together (cm), read once, and sorted into boxes this wide
	// (cm) so the nearest of them is looked for only round the place asked about.
	constexpr double WoundSurfaceStepCm = 1.0;
	constexpr float WoundSurfaceBoxCm = 4.f;

	struct FWoundSurface
	{
		TArray<FVector3f> Points;
		FVector3f Low = FVector3f::ZeroVector;
		FIntVector Boxes = FIntVector::ZeroValue;
		// For each box, where its points start in Sorted (one more at the end); Sorted holds the points' indices box by box,
		// each box's in the order of the points.
		TArray<int32> BoxStart;
		TArray<int32> Sorted;

		FIntVector BoxOf(const FVector3f& Point) const
		{
			const FVector3f In = (Point - Low) / WoundSurfaceBoxCm;
			return FIntVector(FMath::Clamp(FMath::FloorToInt(In.X), 0, Boxes.X - 1), FMath::Clamp(FMath::FloorToInt(In.Y), 0, Boxes.Y - 1), FMath::Clamp(FMath::FloorToInt(In.Z), 0, Boxes.Z - 1));
		}

		int32 IndexOf(const FIntVector& Box) const
		{
			return (Box.Z * Boxes.Y + Box.Y) * Boxes.X + Box.X;
		}

		void Sort()
		{
			if (Points.IsEmpty())
			{
				return;
			}
			FBox3f Bounds(Points);
			Low = Bounds.Min;
			const FVector3f Size = Bounds.GetSize() / WoundSurfaceBoxCm;
			Boxes = FIntVector(FMath::Max(FMath::CeilToInt(Size.X), 1), FMath::Max(FMath::CeilToInt(Size.Y), 1), FMath::Max(FMath::CeilToInt(Size.Z), 1));
			BoxStart.SetNumZeroed(Boxes.X * Boxes.Y * Boxes.Z + 1);
			TArray<int32> Of;
			Of.SetNumUninitialized(Points.Num());
			for (int32 Index = 0; Index < Points.Num(); ++Index)
			{
				Of[Index] = IndexOf(BoxOf(Points[Index]));
				++BoxStart[Of[Index] + 1];
			}
			for (int32 Box = 1; Box < BoxStart.Num(); ++Box)
			{
				BoxStart[Box] += BoxStart[Box - 1];
			}
			TArray<int32> Next(BoxStart);
			Sorted.SetNumUninitialized(Points.Num());
			for (int32 Index = 0; Index < Points.Num(); ++Index)
			{
				Sorted[Next[Of[Index]]++] = Index;
			}
		}
	};

	const FWoundSurface& WoundSurface(const USkeletalMesh* Mesh)
	{
		static TMap<FName, FWoundSurface> Known;
		const FName Name = Mesh ? FName(*Mesh->GetPathName()) : NAME_None;
		if (const FWoundSurface* Have = Known.Find(Name))
		{
			return *Have;
		}
		FWoundSurface& Surface = Known.Add(Name);
		TArray<FVector3f>& Points = Surface.Points;
		AEDIR_HITCH_SCOPE("SurfaceBuild");
		const FSkeletalMeshRenderData* Render = Mesh ? Mesh->GetResourceForRendering() : nullptr;
		const FSkeletalMeshLODRenderData* Lod = Render && !Render->LODRenderData.IsEmpty() ? &Render->LODRenderData[0] : nullptr;
		const FPositionVertexBuffer* At = Lod ? &Lod->StaticVertexBuffers.PositionVertexBuffer : nullptr;
		const FRawStaticIndexBuffer16or32Interface* Indices = Lod ? Lod->MultiSizeIndexContainer.GetIndexBuffer() : nullptr;
		if (!At || !At->GetVertexData() || !Indices)
		{
			return Surface;
		}
		for (const FSkelMeshRenderSection& Section : Lod->RenderSections)
		{
			for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
			{
				const uint32 First = Section.BaseIndex + Triangle * 3;
				const FVector3f A = At->VertexPosition(Indices->Get(First));
				const FVector3f B = At->VertexPosition(Indices->Get(First + 1));
				const FVector3f C = At->VertexPosition(Indices->Get(First + 2));
				const int32 Steps = FMath::Clamp(FMath::CeilToInt(FMath::Max3(FVector3f::Dist(A, B), FVector3f::Dist(B, C), FVector3f::Dist(C, A)) / WoundSurfaceStepCm), 1, 24);
				for (int32 U = 0; U <= Steps; ++U)
				{
					// The corners of small triangles come again with their neighbours: the middle alone stands for those.
					for (int32 V = 0; V <= Steps - U; ++V)
					{
						Points.Add(Steps == 1 ? (A + B + C) / 3.f : A + (B - A) * (static_cast<float>(U) / Steps) + (C - A) * (static_cast<float>(V) / Steps));
						if (Steps == 1)
						{
							U = V = 2;
						}
					}
				}
			}
		}
		Surface.Sort();
		return Surface;
	}

	// How far down a line (from From along the unit Down, between Least and Most cm) the shallowest point of a surface lies
	// within Reach of it; below 0 where none does.
	float WoundDepthUnder(const FWoundSurface& Surface, const FVector& From, const FVector& Down, float Reach, float Least, float Most)
	{
		if (Surface.Points.IsEmpty())
		{
			return -1.f;
		}
		const FVector3f Start(From);
		const FVector3f Way(Down);
		FBox3f Span(ForceInit);
		Span += Start + Way * Least;
		Span += Start + Way * Most;
		Span = Span.ExpandBy(Reach);
		const FIntVector Low = Surface.BoxOf(Span.Min);
		const FIntVector High = Surface.BoxOf(Span.Max);
		float Best = -1.f;
		for (int32 Z = Low.Z; Z <= High.Z; ++Z)
		{
			for (int32 Y = Low.Y; Y <= High.Y; ++Y)
			{
				for (int32 X = Low.X; X <= High.X; ++X)
				{
					const int32 Box = Surface.IndexOf(FIntVector(X, Y, Z));
					for (int32 At = Surface.BoxStart[Box]; At < Surface.BoxStart[Box + 1]; ++At)
					{
						const FVector3f Off = Surface.Points[Surface.Sorted[At]] - Start;
						const float Down3 = FVector3f::DotProduct(Off, Way);
						if (Down3 < Least || Down3 > Most || (Best >= 0.f && Down3 >= Best) || (Off - Way * Down3).SizeSquared() > Reach * Reach)
						{
							continue;
						}
						Best = Down3;
					}
				}
			}
		}
		return Best;
	}

	// The point of the surface nearest a place, the first of them in their order where two are as near. The boxes are gone
	// through shell by shell outwards from the place's own, until every point not yet seen lies further than the nearest.
	const FVector3f* WoundNearest(const FWoundSurface& Surface, const FVector& To)
	{
		AEDIR_HITCH_SCOPE("Nearest");
		if (Surface.Points.IsEmpty())
		{
			return nullptr;
		}
		const FVector3f Where(To);
		const FIntVector From = Surface.BoxOf(Where);
		int32 Best = INDEX_NONE;
		float BestSquared = TNumericLimits<float>::Max();
		const int32 Widest = FMath::Max3(Surface.Boxes.X, Surface.Boxes.Y, Surface.Boxes.Z);
		for (int32 Shell = 0; Shell <= Widest; ++Shell)
		{
			for (int32 Z = FMath::Max(From.Z - Shell, 0); Z <= FMath::Min(From.Z + Shell, Surface.Boxes.Z - 1); ++Z)
			{
				for (int32 Y = FMath::Max(From.Y - Shell, 0); Y <= FMath::Min(From.Y + Shell, Surface.Boxes.Y - 1); ++Y)
				{
					const bool bSide = FMath::Abs(Z - From.Z) == Shell || FMath::Abs(Y - From.Y) == Shell;
					for (int32 X = FMath::Max(From.X - Shell, 0); X <= FMath::Min(From.X + Shell, Surface.Boxes.X - 1); ++X)
					{
						// Only the boxes on this shell's skin: those inside it were gone through before.
						if (!bSide && FMath::Abs(X - From.X) != Shell)
						{
							continue;
						}
						const int32 Box = Surface.IndexOf(FIntVector(X, Y, Z));
						for (int32 At = Surface.BoxStart[Box]; At < Surface.BoxStart[Box + 1]; ++At)
						{
							const int32 Index = Surface.Sorted[At];
							const float Squared = FVector3f::DistSquared(Surface.Points[Index], Where);
							if (Squared < BestSquared || (Squared == BestSquared && Index < Best))
							{
								BestSquared = Squared;
								Best = Index;
							}
						}
					}
				}
			}
			// What lies beyond this shell is at least this far off.
			if (Best != INDEX_NONE && BestSquared < FMath::Square(Shell * WoundSurfaceBoxCm))
			{
				break;
			}
		}
		return Best == INDEX_NONE ? nullptr : &Surface.Points[Best];
	}

	UTexture2D* WoundMakeCutData(const TArray<FLinearColor>& Texels)
	{
		UTexture2D* Data = UTexture2D::CreateTransient(WoundCutSlots, WoundCutRows, PF_A32B32G32R32F);
		if (Data)
		{
			Data->SRGB = false;
			Data->Filter = TF_Nearest;
			Data->CompressionSettings = TC_HDR;
			Data->NeverStream = true;
			FTexture2DMipMap& Mip = Data->GetPlatformData()->Mips[0];
			void* Out = Mip.BulkData.Lock(LOCK_READ_WRITE);
			FMemory::Memcpy(Out, Texels.GetData(), FMath::Min<int64>(Texels.Num() * sizeof(FLinearColor), Mip.BulkData.GetBulkDataSize()));
			Mip.BulkData.Unlock();
			Data->UpdateResource();
		}
		return Data;
	}
}

UAedirWoundComponent::UAedirWoundComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickInterval = WoundTickIntervalSeconds;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetIsReplicatedByDefault(true);

	const auto Artery = [this](const TCHAR* Name, const TCHAR* From, const TCHAR* To, const FVector2D& Along, const FVector2D& StartCm, const FVector2D& EndCm, float ReachCm, float Flow)
	{
		FAedirArtery& New = Arteries.AddDefaulted_GetRef();
		New.Name = Name;
		New.From = From;
		New.To = To;
		New.Along = Along;
		New.StartCm = StartCm;
		New.EndCm = EndCm;
		New.ReachCm = ReachCm;
		New.Flow = Flow;
	};
	Artery(TEXT("carotid"), TEXT("neck_01"), TEXT("head"), FVector2D(-0.1f, 1.f), FVector2D(2.5f, 2.f), FVector2D(3.f, 2.f), 6.f, 1.5f);
	Artery(TEXT("subclavian"), TEXT("clavicle"), TEXT("upperarm"), FVector2D(0.2f, 1.1f), FVector2D(0.f, 1.f), FVector2D(0.f, 0.f), 6.5f, 1.2f);
	Artery(TEXT("brachial"), TEXT("upperarm"), TEXT("lowerarm"), FVector2D(0.05f, 0.95f), FVector2D(-3.f, 0.f), FVector2D(-1.f, 2.f), 5.5f, 1.f);
	Artery(TEXT("wrist"), TEXT("lowerarm"), TEXT("hand"), FVector2D(0.7f, 1.05f), FVector2D(-1.5f, 1.f), FVector2D(-1.f, 1.f), 4.f, 0.6f);
	Artery(TEXT("groin"), TEXT("thigh"), TEXT("calf"), FVector2D(-0.1f, 0.2f), FVector2D(-1.f, 6.f), FVector2D(-2.5f, 5.f), 6.5f, 1.1f);
	Artery(TEXT("femoral"), TEXT("thigh"), TEXT("calf"), FVector2D(0.2f, 0.75f), FVector2D(-2.5f, 5.f), FVector2D(-3.f, 0.f), 8.f, 1.1f);
	Artery(TEXT("popliteal"), TEXT("thigh"), TEXT("calf"), FVector2D(0.8f, 1.15f), FVector2D(-1.f, -3.f), FVector2D(0.f, -3.f), 6.5f, 0.9f);
}

void UAedirWoundComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	AEDIR_HITCH_SCOPE("WoundTick");
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (IsAuthoritative())
	{
		UpdateBleeding(DeltaTime);
	}

	UpdateArterialBleeding(DeltaTime);

	if (!IsDedicatedServer())
	{
		UpdatePrewarm(DeltaTime);
		EnsureWoundVisuals();
		UpdateWoundVisuals(DeltaTime);
		if (!ActiveWounds.IsEmpty() || !BloodMarks.IsEmpty() || SkinBlood)
		{
			UpdateSkinBlood();
			UpdateOpenCuts();
		}
	}
}

void UAedirWoundComponent::PassTime(float Seconds)
{
	if (Seconds <= 0.f || !IsAuthoritative())
	{
		return;
	}
	// In steps, so the blood lost follows each wound's rate as it falls with its age, not the last rate for the whole time.
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Seconds / FMath::Max(PassTimeStepSeconds, 1.f)), 1, 1000);
	const float Step = Seconds / Steps;
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		for (FAedirWound& Wound : ActiveWounds)
		{
			Wound.StartServerTime -= Step;
		}
		UpdateBleeding(Step);
	}
	const AActor* Owner = GetOwner();
	UAedirStatsComponent* Stats = Owner ? Owner->FindComponentByClass<UAedirStatsComponent>() : nullptr;
	if (Stats && !Stats->IsDead() && SeverBleedPerSecond > 0.f)
	{
		Stats->LoseBlood(SeverBleedPerSecond * Seconds);
	}
}

void UAedirWoundComponent::UpdatePrewarm(float DeltaTime)
{
	if (PrewarmStage >= 2)
	{
		return;
	}
	// Wounded before it came to it, or not wanted: the first cut does it all.
	if (!bPrewarmLayers || (PrewarmStage == 0 && !ActiveWounds.IsEmpty()))
	{
		UE_LOG(LogAedir, Log, TEXT("[Layers] %s's layers are not made ready early (%s)"), *GetNameSafe(GetOwner()), bPrewarmLayers ? TEXT("wounded already") : TEXT("not wanted"));
		PrewarmStage = 2;
		return;
	}
	if (PrewarmLeft < 0.f)
	{
		PrewarmLeft = FMath::FRandRange(FMath::Min(PrewarmAfterSecondsMinMax.X, PrewarmAfterSecondsMinMax.Y), PrewarmAfterSecondsMinMax.Y);
	}
	PrewarmLeft -= DeltaTime;
	if (PrewarmLeft > 0.f)
	{
		return;
	}
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (PrewarmStage == 0)
	{
		AEDIR_HITCH_SCOPE("Prewarm");
		UE_LOG(LogAedir, Log, TEXT("[Layers] %s's layers are made ready early"), *GetNameSafe(GetOwner()));
		if (Mesh && Mesh->GetSkeletalMeshAsset())
		{
			WoundSurface(Mesh->GetSkeletalMeshAsset());
			const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
			if (Creature && Creature->Face && Creature->Face->GetSkeletalMeshAsset())
			{
				WoundSurface(Creature->Face->GetSkeletalMeshAsset());
			}
			OpenSkin(true);
			// The muscle's and the bones' shapes too, for the cuts' walls.
			if (Muscle && Muscle->GetSkeletalMeshAsset())
			{
				WoundSurface(Muscle->GetSkeletalMeshAsset());
			}
			if (BoneLayer && BoneLayer->GetSkeletalMeshAsset())
			{
				WoundSurface(BoneLayer->GetSkeletalMeshAsset());
			}
		}
		PrewarmStage = 1;
		PrewarmLeft = PrewarmOpenSeconds;
		return;
	}
	// Closed again unless a cut came in the meantime and keeps it open.
	if (ActiveWounds.IsEmpty())
	{
		OpenSkin(false);
	}
	PrewarmStage = 2;
}

void UAedirWoundComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UAedirWoundComponent, ActiveWounds);
	DOREPLIFETIME(UAedirWoundComponent, BrokenLimbs);
}

EAedirWoundType UAedirWoundComponent::ClassifyWound(EAedirDamageType DamageType)
{
	switch (DamageType)
	{
	case EAedirDamageType::Slash:
		return EAedirWoundType::Cut;
	case EAedirDamageType::Pierce:
		return EAedirWoundType::Puncture;
	case EAedirDamageType::Blunt:
	default:
		return EAedirWoundType::Bruise;
	}
}

bool UAedirWoundComponent::ShouldCreateWound(EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection)
{
	switch (DamageType)
	{
	case EAedirDamageType::Slash:
		return EnergyJoules >= WoundSlashMinEnergy && ArmorProtection < WoundSlashMaxArmor;
	case EAedirDamageType::Pierce:
		return EnergyJoules >= WoundPierceMinEnergy && ArmorProtection < WoundPierceMaxArmor;
	case EAedirDamageType::Blunt:
	default:
		return EnergyJoules >= WoundBluntMinEnergy && ArmorProtection < WoundBluntMaxArmor;
	}
}

float UAedirWoundComponent::ComputeSeverity(EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection)
{
	const float EnergyAlpha = FMath::Clamp(EnergyJoules / WoundReferenceEnergy(DamageType), 0.f, 1.f);
	const float Armor = FMath::Clamp(ArmorProtection, 0.f, 1.f);

	return FMath::Clamp(EnergyAlpha * (1.f - WoundArmorSeverityFactor * Armor), 0.f, 1.f);
}

float UAedirWoundComponent::GetClotSeconds(EAedirWoundType Type, float Severity)
{
	const float Alpha = FMath::Clamp(Severity, 0.f, 1.f);
	switch (Type)
	{
	case EAedirWoundType::Cut:
	{
		const FVector2D& Clot = GetDefault<UAedirWoundComponent>()->CutClotSecondsMinMax;
		return FMath::Lerp(static_cast<float>(Clot.X), static_cast<float>(Clot.Y), Alpha);
	}
	case EAedirWoundType::Split:
	{
		const FVector2D& Clot = GetDefault<UAedirWoundComponent>()->SplitClotSecondsMinMax;
		return FMath::Lerp(static_cast<float>(Clot.X), static_cast<float>(Clot.Y), Alpha);
	}
	case EAedirWoundType::Puncture:
		return FMath::Lerp(35.f, 120.f, Alpha);
	case EAedirWoundType::Bruise:
	default:
		return 0.f;
	}
}

float UAedirWoundComponent::GetHealSeconds(EAedirWoundType Type, float Severity)
{
	const float Alpha = FMath::Clamp(Severity, 0.f, 1.f);
	switch (Type)
	{
	case EAedirWoundType::Cut:
		return FMath::Lerp(240.f, 720.f, Alpha);
	case EAedirWoundType::Split:
		return FMath::Lerp(300.f, 900.f, Alpha);
	case EAedirWoundType::Puncture:
		return FMath::Lerp(300.f, 840.f, Alpha);
	case EAedirWoundType::Bruise:
	default:
		return AedirBruiseHealDays * AedirGameDaySeconds;
	}
}

float UAedirWoundComponent::ComputeBleedRate(EAedirWoundType Type, float Severity, float AgeSeconds, float Scale)
{
	if (Type == EAedirWoundType::Bruise)
	{
		return 0.f;
	}

	const float ClotSeconds = GetClotSeconds(Type, Severity);
	const float Age = FMath::Max(AgeSeconds, 0.f);
	if (ClotSeconds <= 0.f || Age >= ClotSeconds)
	{
		return 0.f;
	}

	const float Alpha = FMath::Clamp(Severity, 0.f, 1.f);
	const FVector2D& SplitRate = GetDefault<UAedirWoundComponent>()->SplitBleedPerSecondMinMax;
	const FVector2D& CutRate = GetDefault<UAedirWoundComponent>()->CutBleedPerSecondMinMax;
	const float BaseRate = Type == EAedirWoundType::Split ? FMath::Lerp(static_cast<float>(SplitRate.X), static_cast<float>(SplitRate.Y), Alpha)
		: Type == EAedirWoundType::Cut ? FMath::Lerp(static_cast<float>(CutRate.X), static_cast<float>(CutRate.Y), Alpha) : 1.1f * Alpha;
	return BaseRate * FMath::Max(Scale, 0.f) * (1.f - Age / ClotSeconds);
}

bool UAedirWoundComponent::IsGrave(EAedirWoundType Type, FName Bone, float Severity, float DeepShare, bool bToBone, float AgeSeconds) const
{
	const bool bVital = GraveVitalBones.Contains(Bone);
	if (Type == EAedirWoundType::Cut)
	{
		if (!bToBone && DeepShare < (bVital ? GraveVitalCutDeepShare : GraveCutDeepShare))
		{
			return false;
		}
	}
	else if (Type != EAedirWoundType::Puncture || Severity < (bVital ? GraveStabSeverity.Y : GraveStabSeverity.X))
	{
		return false;
	}
	return AgeSeconds < FMath::Max(GetClotSeconds(Type, Severity), GraveLeastSeconds);
}

bool UAedirWoundComponent::IsGraveWound(const FAedirWound& Wound) const
{
	const AActor* Owner = GetOwner();
	const UAedirBalanceComponent* Balance = Owner ? Owner->FindComponentByClass<UAedirBalanceComponent>() : nullptr;
	if (Balance && Balance->IsMortallyWounded() && Balance->GetMortalWoundId() == Wound.Id)
	{
		return true;
	}
	return IsGrave(Wound.Type, Wound.Bone, Wound.GetSeverity(), Wound.GetDeepShare(), Wound.bToBone, static_cast<float>(FMath::Max(GetWoundServerTime() - Wound.StartServerTime, 0.0)));
}

float UAedirWoundComponent::GetBleedScale(const FAedirWound& Wound) const
{
	if (Wound.Type != EAedirWoundType::Cut)
	{
		return 1.f;
	}
	const float Deep = FMath::Lerp(1.f, FMath::Max(CutBleedDeepScale, 1.f), Wound.bToBone ? 1.f : Wound.GetDeepShare());
	return Deep * (CutBleedVesselBones.Contains(Wound.Bone) ? FMath::Max(CutBleedVesselScale, 1.f) : 1.f);
}

float UAedirWoundComponent::GetCutFlowMlPerSecond(const FAedirWound& Wound, float AgeSeconds) const
{
	if (Wound.Type != EAedirWoundType::Cut)
	{
		return 0.f;
	}
	const float Severity = FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f);
	const float ClotSeconds = GetClotSeconds(Wound.Type, Severity) * FMath::Max(CutFlowLastsScale, 1.f);
	const float Age = FMath::Max(AgeSeconds, 0.f);
	if (ClotSeconds <= 0.f || Age >= ClotSeconds)
	{
		return 0.f;
	}
	// Through the skin alone the capillaries, into the muscle its vessels, to the bone the deep ones beside it.
	const float Deep = Wound.bToBone ? 1.f : Wound.GetDeepShare();
	const FVector& Flow = CutFlowSkinMuscleBoneMlPerMinute;
	const float PerMinute = Deep <= 0.f ? static_cast<float>(Flow.X) : FMath::Lerp(static_cast<float>(Flow.Y), static_cast<float>(Flow.Z), Deep);
	const float Share = FMath::Lerp(FMath::Clamp(CutFlowLeastShare, 0.f, 1.f), 1.f, Severity);
	const float Vessels = CutBleedVesselBones.Contains(Wound.Bone) ? FMath::Max(CutBleedVesselScale, 1.f) : 1.f;
	return FMath::Max(PerMinute, 0.f) / 60.f * Share * Vessels * (1.f - Age / ClotSeconds) * GetPressKept(Wound);
}

float UAedirWoundComponent::GetHeavy(const FAedirWound& Wound) const
{
	const float Severity = FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f);
	if (Wound.Type == EAedirWoundType::Bruise)
	{
		return 0.f;
	}
	const float OfSkin = BloodHeavySkinShare * FMath::Clamp((Severity - BloodHeavyFromSeverity) / FMath::Max(1.f - BloodHeavyFromSeverity, 0.01f), 0.f, 1.f);
	const float Deep = Wound.Type != EAedirWoundType::Cut ? 0.f : FMath::Clamp(((Wound.bToBone ? 1.f : Wound.GetDeepShare()) - CutSheetLeastDeep) / FMath::Max(1.f - CutSheetLeastDeep, 0.01f), 0.f, 1.f);
	return FMath::Max(OfSkin, Deep > 0.f ? FMath::Lerp(BloodHeavySkinShare, 1.f, Deep) : 0.f);
}

float UAedirWoundComponent::GetShedMl(const FAedirWound& Wound, float AgeSeconds) const
{
	const bool bCut = Wound.Type == EAedirWoundType::Cut;
	const float Lasts = GetClotSeconds(Wound.Type, FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f)) * (bCut ? FMath::Max(CutFlowLastsScale, 1.f) : 1.f);
	const float Opened = bCut ? GetCutFlowMlPerSecond(Wound, 0.f) : ComputeBleedRate(Wound.Type, Wound.GetSeverity(), 0.f) * ClothMlPerBleedPoint;
	// It slows evenly to nothing.
	const float Age = FMath::Clamp(AgeSeconds, 0.f, FMath::Max(Lasts, 0.f));
	return Lasts > 0.f ? Opened * (Age - Age * Age / (2.f * Lasts)) : 0.f;
}

float UAedirWoundComponent::GetSmearCm(const FAedirWound& Wound, float AgeSeconds) const
{
	const float Heavy = GetHeavy(Wound);
	const float Grown = FMath::Sqrt(FMath::Clamp(AgeSeconds / FMath::Max(BloodSmearGrowSeconds, 0.1f), 0.f, 1.f));
	const float Pressed = 1.f + BloodSmearPressedShare * (1.f - GetPressKept(Wound));
	return Heavy <= 0.f ? 0.f : FMath::Lerp(static_cast<float>(BloodSmearCmMinMax.X), static_cast<float>(BloodSmearCmMinMax.Y), Heavy) * FMath::Lerp(0.3f, 1.f, Grown) * Pressed;
}

float UAedirWoundComponent::GetFullRunCm(const FAedirWound& Wound) const
{
	const float RunMostCm = 2.f * (WoundRunHalfLengthMinCm + WoundRunHalfLengthPerSeverityCm * FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f));
	return Wound.Type == EAedirWoundType::Cut ? RunMostCm * FMath::Max(CutRunLengthScale, 0.1f) : FMath::Min(RunMostCm, StabRunLongestCm);
}

float UAedirWoundComponent::ComputeAge01(EAedirWoundType Type, float Severity, float AgeSeconds)
{
	const float HealSeconds = GetHealSeconds(Type, Severity);
	if (HealSeconds <= KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}

	return FMath::Clamp(FMath::Max(AgeSeconds, 0.f) / HealSeconds, 0.f, 1.f);
}

float UAedirWoundComponent::GetBruiseLifeSeconds() const
{
	return (FMath::Max(BruiseDarkenGameHours, 0.01f) + FMath::Max(BruiseFadeGameDays, 0.01f) * 24.f) * AAedirWeatherManager::GetDayRealSeconds() / 24.f;
}

float UAedirWoundComponent::GetBruiseStage(float AgeSeconds, float& Left) const
{
	const float Hours = FMath::Max(AgeSeconds, 0.f) / (AAedirWeatherManager::GetDayRealSeconds() / 24.f) + FMath::Max(CVarAedirBruiseAgeHours.GetValueOnGameThread(), 0.f);
	const float Darken = FMath::Max(BruiseDarkenGameHours, 0.01f);
	const float Fade = FMath::Max(BruiseFadeGameDays, 0.01f) * 24.f;
	if (Hours <= Darken)
	{
		Left = 1.f;
		return Hours / Darken;
	}
	// Past its darkest it turns yellow over the first half of its fading and fades out over all of it.
	const float Past = FMath::Clamp((Hours - Darken) / Fade, 0.f, 1.f);
	Left = 1.f - FMath::SmoothStep(0.2f, 1.f, Past);
	return 1.f + FMath::Clamp(Past * 2.f, 0.f, 1.f);
}

bool UAedirWoundComponent::AddWound(FName Bone, const FVector& WorldLocation, const FVector& WorldNormal, EAedirDamageType DamageType, float EnergyJoules, float ArmorProtection, const FVector& SprayDirection, float SpeedCmPerSec)
{
	AEDIR_HITCH_SCOPE("AddWound");
	// An edge laid on slower than EdgeCutLeastSpeed does not open the skin: it presses on it as a blunt thing would.
	if (DamageType == EAedirDamageType::Slash && SpeedCmPerSec >= 0.f && SpeedCmPerSec < EdgeCutLeastSpeed)
	{
		return AddWound(Bone, WorldLocation, WorldNormal, EAedirDamageType::Blunt, EnergyJoules, ArmorProtection, SprayDirection, SpeedCmPerSec);
	}
	if (!IsAuthoritative() || !ShouldCreateWound(DamageType, EnergyJoules, ArmorProtection))
	{
		return false;
	}

	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh)
	{
		return false;
	}

	const FName ResolvedBone = WoundResolveBone(Mesh, Bone);
	SprayForce = SpeedCmPerSec < 0.f ? 1.f : FMath::SmoothStep(static_cast<float>(WoundSpraySpeedMinMax.X), FMath::Max(static_cast<float>(WoundSpraySpeedMinMax.Y), static_cast<float>(WoundSpraySpeedMinMax.X) + 1.f), SpeedCmPerSec);
	SprayBladeSpeed = SpeedCmPerSec;
	if (BlowFrame == GFrameCounter)
	{
		BlowSpeed = SpeedCmPerSec;
	}
	// The way this frame's blow went, for a split its crushing bursts: whatever struck it, a fist, a foot or a head.
	BlowWay = SprayDirection.GetSafeNormal();
	BlowWayFrame = GFrameCounter;
	if (DamageType != EAedirDamageType::Blunt)
	{
		OpenWound(ResolvedBone, WorldLocation, WorldNormal, ClassifyWound(DamageType), ComputeSeverity(DamageType, EnergyJoules, ArmorProtection), true, SprayDirection);
		return true;
	}

	// A blunt blow wears the place, by how fast it came; the face wears soonest. A bruise comes up once it has taken enough,
	// darker with more; it never opens the skin.
	const float Fast = SpeedCmPerSec < 0.f ? 1.f : FMath::SmoothStep(BluntSlowSpeed, FMath::Max(BluntFastSpeed, BluntSlowSpeed + 1.f), SpeedCmPerSec);
	const bool bFace = ResolvedBone.ToString().StartsWith(TEXT("head"));
	const float Added = EnergyJoules * Fast * (1.f - WoundArmorSeverityFactor * FMath::Clamp(ArmorProtection, 0.f, 1.f)) * (bFace ? FaceBluntShare : 1.f);
	const double Now = GetWoundServerTime();
	FAedirBluntWear& Wear = BluntWear.FindOrAdd(ResolvedBone);
	if (Wear.Time > 0.0 && BluntWearHalfLifeSeconds > KINDA_SMALL_NUMBER)
	{
		const float Wane = FMath::Pow(0.5f, static_cast<float>(Now - Wear.Time) / BluntWearHalfLifeSeconds);
		Wear.Joules *= Wane;
		Wear.SplitAt *= Wane;
	}
	Wear.Time = Now;
	Wear.Joules += Added;
	UE_LOG(LogAedir, Log, TEXT("%s: %s takes %.0f J of a blunt blow at %.0f cm/s (%.0f counted), worn %.0f, bruises at %.0f, darkest at %.0f"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(),
		EnergyJoules, SpeedCmPerSec, Added, Wear.Joules, BluntBruiseJoules, BluntDarkestJoules);
	if (Added <= 0.f || Wear.Joules < BluntBruiseJoules)
	{
		return false;
	}
	// Each blow darkens the bruise where it landed by its own share; blows on the same place darken it together.
	OpenWound(ResolvedBone, WorldLocation, WorldNormal, EAedirWoundType::Bruise, FMath::Clamp(Added / FMath::Max(BluntDarkestJoules, 1.f), 0.f, 1.f), true, SprayDirection);
	return true;
}

EAedirCrush UAedirWoundComponent::AddCrush(FName Bone, const FVector& WorldLocation, const FVector& WorldNormal, float EnergyJoules, float ArmorProtection)
{
	AEDIR_HITCH_SCOPE("AddCrush");
	// The blow crushing the place is the one taken this frame: what struck it, and how fast, throws the blood of a split.
	const bool bBorrowed = !SprayStriker.IsValid() && BlowFrame == GFrameCounter && BlowStriker.IsValid();
	if (bBorrowed)
	{
		SprayStriker = BlowStriker;
		SprayStrikerBone = BlowStrikerBone;
		SprayBladeSpeed = BlowSpeed;
		SprayForce = BlowSpeed < 0.f ? 1.f : FMath::SmoothStep(static_cast<float>(WoundSpraySpeedMinMax.X), FMath::Max(static_cast<float>(WoundSpraySpeedMinMax.Y), static_cast<float>(WoundSpraySpeedMinMax.X) + 1.f), BlowSpeed);
	}
	ON_SCOPE_EXIT
	{
		if (bBorrowed)
		{
			SprayStriker = nullptr;
			SprayStrikerBone = NAME_None;
			SprayBladeSpeed = -1.f;
			SprayForce = 1.f;
		}
	};
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	const float Added = EnergyJoules * (1.f - FMath::Clamp(ArmorProtection, 0.f, 1.f));
	if (!IsAuthoritative() || !Mesh || Added < CrushLeastBlowJoules)
	{
		return EAedirCrush::None;
	}
	const FName ResolvedBone = WoundResolveBone(Mesh, Bone);
	const FVector Offset = WoundBoneTransform(Mesh, ResolvedBone).InverseTransformPosition(WorldLocation);
	const double Now = GetWoundServerTime();
	const float Near = (WoundIsFace(ResolvedBone) ? CrushSameSpotFaceCm : CrushSameSpotCm) / FMath::Max(static_cast<float>(Mesh->GetComponentScale().X), 0.01f);
	// Places left alone too long are whole again as far as the next blows go.
	CrushSpots.RemoveAll([this, Now](const FAedirCrushSpot& Spot) { return Now - Spot.Time > CrushKeepSeconds; });
	// Blows at one eye and at the other are not on the same place, near as the eyes are.
	const FTransform Reference = WoundBoneTransform(Mesh, ResolvedBone);
	const bool bFace = WoundIsFace(ResolvedBone);
	const int32 Eye = bFace ? UAedirEyeComponent::FindEyeAt(GetOwner(), WorldLocation) : INDEX_NONE;
	FAedirCrushSpot* Spot = CrushSpots.FindByPredicate([&](const FAedirCrushSpot& Each)
	{
		return Each.Bone == ResolvedBone && FVector::Dist(Each.Offset, Offset) <= Near && (!bFace || UAedirEyeComponent::FindEyeAt(GetOwner(), Reference.TransformPosition(Each.Offset)) == Eye);
	});
	if (!Spot)
	{
		float Nearest = -1.f;
		for (const FAedirCrushSpot& Each : CrushSpots)
		{
			Nearest = Each.Bone == ResolvedBone && (Nearest < 0.f || FVector::Dist(Each.Offset, Offset) < Nearest) ? static_cast<float>(FVector::Dist(Each.Offset, Offset)) : Nearest;
		}
		UE_CLOG(Nearest >= 0.f, LogAedir, Log, TEXT("[Crush] %s's %s: a new place, %.1f cm from the nearest one blows have landed on lately (the same within %.1f)"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(), Nearest, Near);
		Spot = &CrushSpots.AddDefaulted_GetRef();
		Spot->Bone = ResolvedBone;
		Spot->Offset = Offset;
	}
	// The place moves on with the blows, a little towards each new one.
	Spot->Offset = Spot->Blows > 0 ? FMath::Lerp(Spot->Offset, Offset, 1.f / static_cast<float>(Spot->Blows + 1)) : Offset;
	Spot->Joules += Added;
	++Spot->Blows;
	Spot->Time = Now;
	EAedirCrush Stage = EAedirCrush::None;
	if (Spot->Joules >= CrushBoneJoulesBlows.X && Spot->Blows >= FMath::RoundToInt(CrushBoneJoulesBlows.Y))
	{
		Stage = EAedirCrush::BoneCrushed;
	}
	else if (Spot->Joules >= CrushFleshJoulesBlows.X && Spot->Blows >= FMath::RoundToInt(CrushFleshJoulesBlows.Y))
	{
		Stage = EAedirCrush::FleshCrushed;
	}
	else if (Spot->Joules >= CrushDeepBruiseJoules && Spot->Blows >= 2)
	{
		Stage = EAedirCrush::DeepBruise;
	}
	// One hard blow breaks the bone under it outright, sometimes from the least joules of its pair, always from the most.
	const FString BoneName = ResolvedBone.ToString();
	const FVector2D* Break = BoneName.StartsWith(TEXT("clavicle")) ? &BreakCollarboneJoulesMinMax
		: BoneName.StartsWith(TEXT("lowerarm")) ? &BreakForearmJoulesMinMax
		: BoneName.StartsWith(TEXT("upperarm")) ? &BreakUpperArmJoulesMinMax
		: BoneName.StartsWith(TEXT("thigh")) ? &BreakThighJoulesMinMax
		: BoneName.StartsWith(TEXT("calf")) ? &BreakShinJoulesMinMax
		: BoneName.StartsWith(TEXT("spine_03")) || BoneName.StartsWith(TEXT("spine_04")) || BoneName.StartsWith(TEXT("spine_05")) ? &BreakRibsJoulesMinMax
		: UAedirWoundComponent::GetBoneBreakLevel(ResolvedBone) == 1 ? &BreakHandFootJoulesMinMax : nullptr;
	if (Break && Stage < EAedirCrush::BoneCrushed && Added >= Break->X)
	{
		const float Chance = FMath::Clamp(static_cast<float>((Added - Break->X) / FMath::Max(Break->Y - Break->X, 1.0)), 0.f, 1.f);
		const float Roll = FMath::FRand();
		UE_LOG(LogAedir, Log, TEXT("[Crush] %s's %s: one blow of %.0f J through, the bone breaks at %.0f-%.0f J: chance %.2f, rolled %.2f, %s"), *GetNameSafe(GetOwner()), *BoneName,
			Added, Break->X, Break->Y, Chance, Roll, Roll < Chance ? TEXT("broken") : TEXT("holds"));
		if (Roll < Chance)
		{
			Stage = EAedirCrush::BoneCrushed;
		}
	}
	UE_LOG(LogAedir, Log, TEXT("[Crush] %s's %s: blow %d on the same place, %.0f J of it counted, %.0f J together (deep bruise at %.0f, flesh crushed at %.0f in %d blows, bone at %.0f in %d)"),
		*GetNameSafe(GetOwner()), *ResolvedBone.ToString(), Spot->Blows, Added, Spot->Joules, CrushDeepBruiseJoules, CrushFleshJoulesBlows.X, FMath::RoundToInt(CrushFleshJoulesBlows.Y),
		CrushBoneJoulesBlows.X, FMath::RoundToInt(CrushBoneJoulesBlows.Y));
	// The blows together bruise the place as deep as they went, darkest once its flesh is crushed.
	if (Stage != EAedirCrush::None)
	{
		const float Deep = FMath::Clamp(Spot->Joules / FMath::Max(CrushFleshJoulesBlows.X, 1.f), 0.f, 1.f);
		OpenWound(ResolvedBone, WorldLocation, WorldNormal, EAedirWoundType::Bruise, FMath::Clamp(FMath::Max(Deep, GetBluntWear(ResolvedBone) / FMath::Max(BluntDarkestJoules, 1.f)), 0.f, 1.f), false, -WorldNormal);
	}
	// Over the bruise the skin bursts, sooner where it lies thin over the bone of the face; burst, every blow on it tears it
	// worse and it bleeds anew.
	const float SplitJoules = CrushSplitJoulesBlows.X * (bFace ? CrushSplitFaceShare : 1.f);
	// Its blood flies on the way the blow went (the normal faces back at what struck), or the way asked for the knock that
	// burst it; off the skin only when neither is known.
	const FVector SplitWay = !CrushSprayWay.IsNearlyZero() ? CrushSprayWay : BlowWayFrame == GFrameCounter && !BlowWay.IsNearlyZero() ? BlowWay : WorldNormal;
	FAedirBluntWear* Worn = bFace && !Spot->bSplit ? BluntWear.Find(ResolvedBone) : nullptr;
	if (Worn && Worn->Joules >= FMath::Max(FaceSplitWearJoules, Worn->SplitAt + FaceSplitStepJoules))
	{
		const float Severity = FMath::Lerp(static_cast<float>(SplitSeverityMinMax.X), static_cast<float>(SplitSeverityMinMax.Y),
			FMath::Clamp(FMath::GetRangePct(FaceSplitWearJoules, FMath::Max(BluntDarkestJoules * 2.f, FaceSplitWearJoules + 1.f), Worn->Joules), 0.f, 1.f));
		UE_LOG(LogAedir, Log, TEXT("[Crush] %s's %s: the skin of the face bursts open, worn %.0f J by the blows on it (splits at %.0f, again %.0f more), split %.2f bad"),
			*GetNameSafe(GetOwner()), *ResolvedBone.ToString(), Worn->Joules, FaceSplitWearJoules, FaceSplitStepJoules, Severity);
		Worn->SplitAt = Worn->Joules;
		Spot->bSplit = true;
		OpenWound(ResolvedBone, WorldLocation, WorldNormal, EAedirWoundType::Split, Severity, false, SplitWay, CrushSameSpotCm);
	}
	else if (Spot->bSplit || (Spot->Joules >= SplitJoules && Spot->Blows >= FMath::RoundToInt(CrushSplitJoulesBlows.Y)))
	{
		const float Worse = FMath::GetRangePct(SplitJoules, FMath::Max(static_cast<float>(CrushBoneJoulesBlows.X), SplitJoules + 1.f), Spot->Joules);
		const float Severity = FMath::Lerp(static_cast<float>(SplitSeverityMinMax.X), static_cast<float>(SplitSeverityMinMax.Y), FMath::Clamp(Worse, 0.f, 1.f));
		UE_LOG(LogAedir, Log, TEXT("[Crush] %s's %s: the skin %s under %d blows, %.0f J together, split %.2f bad"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(),
			Spot->bSplit ? TEXT("tears further") : TEXT("bursts open"), Spot->Blows, Spot->Joules, Severity);
		Spot->bSplit = true;
		OpenWound(ResolvedBone, Reference.TransformPosition(Spot->Offset), WorldNormal, EAedirWoundType::Split, Severity, false, SplitWay, CrushSameSpotCm);
	}
	if (Stage <= Spot->Reached)
	{
		return EAedirCrush::None;
	}
	Spot->Reached = Stage;
	OnCrushReached.Broadcast(ResolvedBone, Reference.TransformPosition(Spot->Offset), Stage);
	static const TCHAR* const Told[] = { TEXT(""), TEXT("is bruised deep"), TEXT("has its flesh crushed"), TEXT("has its bone crushed") };
	UE_LOG(LogAedir, Log, TEXT("[Crush] %s's %s %s under %d blows on the same place, %.0f J together"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(), Told[static_cast<int32>(Stage)], Spot->Blows, Spot->Joules);
	return Stage;
}

bool UAedirWoundComponent::IsBoneCrushedAt(FName Bone, const FVector& WorldLocation) const
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh)
	{
		return false;
	}
	const FName ResolvedBone = WoundResolveBone(Mesh, Bone);
	const FVector Offset = WoundBoneTransform(Mesh, ResolvedBone).InverseTransformPosition(WorldLocation);
	const float Near = (WoundIsFace(ResolvedBone) ? CrushSameSpotFaceCm : CrushSameSpotCm) / FMath::Max(static_cast<float>(Mesh->GetComponentScale().X), 0.01f);
	return CrushSpots.ContainsByPredicate([&](const FAedirCrushSpot& Spot)
	{
		return Spot.Reached == EAedirCrush::BoneCrushed && Spot.Bone == ResolvedBone && FVector::Dist(Spot.Offset, Offset) <= Near;
	});
}

bool UAedirWoundComponent::IsBoneWornThrough(FName Bone) const
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh)
	{
		return false;
	}
	const FName ResolvedBone = WoundResolveBone(Mesh, Bone);
	return GetBluntWear(ResolvedBone) >= (WoundIsFace(ResolvedBone) ? BoneGivesWearJoules.X : BoneGivesWearJoules.Y);
}

float UAedirWoundComponent::GetBluntWear(FName Bone) const
{
	const FAedirBluntWear* Wear = BluntWear.Find(Bone);
	if (!Wear)
	{
		return 0.f;
	}
	return BluntWearHalfLifeSeconds > KINDA_SMALL_NUMBER ? Wear->Joules * FMath::Pow(0.5f, static_cast<float>(GetWoundServerTime() - Wear->Time) / BluntWearHalfLifeSeconds) : Wear->Joules;
}

bool UAedirWoundComponent::AddSlice(FName Bone, const FVector& WorldLocation, const FVector& WorldNormal, float Severity, const FVector& SprayDirection, float SpeedCmPerSec)
{
	AEDIR_HITCH_SCOPE("AddSlice");
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!IsAuthoritative() || !Mesh || Severity <= 0.f || (SpeedCmPerSec >= 0.f && SpeedCmPerSec < EdgeCutLeastSpeed))
	{
		return false;
	}
	SprayForce = SpeedCmPerSec < 0.f ? 1.f : FMath::SmoothStep(static_cast<float>(WoundSpraySpeedMinMax.X), FMath::Max(static_cast<float>(WoundSpraySpeedMinMax.Y), static_cast<float>(WoundSpraySpeedMinMax.X) + 1.f), SpeedCmPerSec);
	SprayBladeSpeed = SpeedCmPerSec;

	OpenWound(WoundResolveBone(Mesh, Bone), WorldLocation, WorldNormal, EAedirWoundType::Cut, FMath::Clamp(Severity, 0.f, 1.f), false, SprayDirection, SliceMergeCm);
	return true;
}

void UAedirWoundComponent::OpenWound(FName ResolvedBone, const FVector& WorldLocation, const FVector& WorldNormal, EAedirWoundType Type, float Severity, bool bAdd, const FVector& SprayDirection, float MergeCm)
{
	AEDIR_HITCH_SCOPE("OpenWound");
	AedirHitch::Mark(Type == EAedirWoundType::Bruise ? TEXT("bruise") : Type == EAedirWoundType::Cut ? TEXT("cut") : Type == EAedirWoundType::Split ? TEXT("split") : TEXT("stab"));
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh)
	{
		return;
	}
	const FTransform Reference = WoundBoneTransform(Mesh, ResolvedBone);
	const FVector LocalOffset = Reference.InverseTransformPosition(WorldLocation);
	FVector LocalNormal = Reference.InverseTransformVectorNoScale(WorldNormal).GetSafeNormal();
	if (LocalNormal.IsNearlyZero())
	{
		LocalNormal = FVector::UpVector;
	}

	// The cut runs where the plane the edge sweeps meets the skin; swept flat along the skin, it runs the way the edge went.
	const FVector Skin = WorldNormal.GetSafeNormal();
	const FVector Sweep = FVector::CrossProduct(CutMotion.GetSafeNormal(), CutBlade.GetSafeNormal());
	FVector Way = FVector::CrossProduct(Sweep, Skin);
	if (Way.SizeSquared() < FMath::Square(WoundCutWayLeast))
	{
		Way = FVector::VectorPlaneProject(CutMotion.GetSafeNormal(), Skin);
	}
	if (Way.SizeSquared() < FMath::Square(WoundCutWayLeast))
	{
		Way = FVector::CrossProduct(Skin, Reference.GetUnitAxis(EAxis::X));
	}
	const bool bToBone = Type == EAedirWoundType::Cut && CutLevel >= 2;
	// Past the skin an edge cuts on into the muscle, the further the faster it came, and through it to the bone.
	// Burst open by blows, the flesh under the skin is torn a little way in.
	const float Deep = Type == EAedirWoundType::Cut ? GetCutDeepShare(CutLevel, CutMotion.IsNearlyZero() ? -1.f : static_cast<float>(CutMotion.Size()))
		: Type == EAedirWoundType::Split ? SplitDeepShare : 0.f;
	const uint8 Deep255 = static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Deep, 0.f, 1.f) * 255.f));
	SetCutWay(FVector::ZeroVector, FVector::ZeroVector);
	if (bToBone)
	{
		Severity = FMath::Max(Severity, BoneCutLeastSeverity);
	}
	const FVector LocalAlong = FVector::VectorPlaneProject(Reference.InverseTransformVectorNoScale(Way), LocalNormal).GetSafeNormal();

	const uint8 AddedSeverity255 = static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Severity, 0.f, 1.f) * 255.f));
	const float ServerTime = static_cast<float>(GetWoundServerTime());

	// A bruise is as wide as what struck touched the skin, and another blow lands on it only within its own width.
	uint8 BruiseMm = 0;
	float SameSpot = BruiseSameSpotShare;
	if (Type == EAedirWoundType::Bruise)
	{
		float Contact = BruiseBodyRadiusCm;
		if (USceneComponent* Striker = SprayStriker.Get())
		{
			UPrimitiveComponent* Weapon = Cast<UPrimitiveComponent>(Striker);
			if (Striker->IsA<USkeletalMeshComponent>() && !SprayStrikerBone.IsNone())
			{
				const bool bByForce = BruiseFistRadiusMinMaxCm.Y > 0.0;
				Contact = bByForce ? FMath::Lerp(static_cast<float>(BruiseFistRadiusMinMaxCm.X), static_cast<float>(BruiseFistRadiusMinMaxCm.Y), FMath::Clamp(Severity, 0.f, 1.f)) : BruiseFistRadiusCm;
				SameSpot = bByForce ? BruiseFistSameSpotShare : SameSpot;
			}
			else if (Weapon)
			{
				const float Heavy = FMath::GetRangePct(static_cast<float>(BruiseWeaponMassMinMaxKg.X), FMath::Max(static_cast<float>(BruiseWeaponMassMinMaxKg.Y), static_cast<float>(BruiseWeaponMassMinMaxKg.X) + 0.01f), Weapon->CalculateMass());
				Contact = FMath::Lerp(static_cast<float>(BruiseWeaponRadiusMinMaxCm.X), static_cast<float>(BruiseWeaponRadiusMinMaxCm.Y), FMath::Clamp(Heavy, 0.f, 1.f));
			}
		}
		BruiseMm = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Contact * 10.f), 3, 255));
		UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Wounds] bruise on %s from %s: %.1f cm across"), *ResolvedBone.ToString(), *GetNameSafe(SprayStriker.Get()), Contact * 2.f);
	}
	const float Scale = FMath::Max(static_cast<float>(Mesh->GetComponentScale().X), 0.01f);
	const float Merge = Type == EAedirWoundType::Bruise ? SameSpot * static_cast<float>(BruiseMm) * 0.1f / Scale : MergeCm > 0.f ? MergeCm : WoundMergeDistance;
	// On the face, a wound at one eye merges only with one at the same eye, and one at neither with one at neither: the
	// eyes lie nearer each other than wounds merge.
	const bool bFace = WoundIsFace(ResolvedBone);
	const int32 Eye = bFace ? UAedirEyeComponent::FindEyeAt(GetOwner(), WorldLocation) : INDEX_NONE;
	FAedirWound* Existing = ActiveWounds.FindByPredicate([&](const FAedirWound& Wound)
	{
		return Wound.Bone == ResolvedBone && Wound.Type == Type && FVector::Dist(Wound.Offset, LocalOffset) <= (Type == EAedirWoundType::Bruise ? FMath::Max(Merge, SameSpot * Wound.BruiseMm * 0.1f / Scale) : Merge)
			&& (!bFace || UAedirEyeComponent::FindEyeAt(GetOwner(), Reference.TransformPosition(Wound.Offset)) == Eye);
	});

	// The worst wound already open where this lands, before this blow: 0 for whole skin.
	float OpenHere = 0.f;
	const double OpenNow = GetWoundServerTime();
	for (const FAedirWound& Other : ActiveWounds)
	{
		const float Open = static_cast<float>(OpenNow - Other.StartServerTime);
		if (Other.Type != EAedirWoundType::Bruise && Other.Bone == ResolvedBone && Open > WoundSameBlowSeconds && ComputeAge01(Other.Type, Other.GetSeverity(), Open) < OpenWoundClosedShare
			&& FVector::Dist(Reference.TransformPosition(Other.Offset), WorldLocation) <= OpenWoundRadiusCm)
		{
			OpenHere = FMath::Max(OpenHere, FMath::Max(FMath::Max(Other.GetSeverity(), Other.Deep255 / 255.f), Other.bToBone ? 1.f : 0.f));
		}
	}

	const bool bMerged = Existing != nullptr;
	if (Existing)
	{
		Existing->Severity255 = bAdd ? static_cast<uint8>(FMath::Min(255, static_cast<int32>(Existing->Severity255) + static_cast<int32>(AddedSeverity255))) : FMath::Max(Existing->Severity255, AddedSeverity255);
		if (Type == EAedirWoundType::Bruise && ServerTime - Existing->StartServerTime > WoundSameBlowSeconds && Existing->BruiseMm * 0.1f < BruiseMostRadiusCm)
		{
			Existing->BruiseMm = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(FMath::Min(Existing->BruiseMm * 0.1f + BruiseGrowCm, BruiseMostRadiusCm) * 10.f), 3, 255));
		}
		Existing->StartServerTime = ServerTime;
		if (bToBone && !Existing->bToBone)
		{
			Existing->bToBone = true;
			Existing->BaredTime = GetWoundServerTime();
		}
		Existing->Deep255 = FMath::Max(Existing->Deep255, Deep255);
		Existing->BruiseMm = FMath::Max(Existing->BruiseMm, BruiseMm);
	}
	else
	{
		const uint8 NewId = AllocateWoundId();
		while (ActiveWounds.Num() >= FMath::Clamp(MaxWounds, 1, WoundMaxCount))
		{
			ActiveWounds.RemoveAt(0);
		}

		FAedirWound& NewWound = ActiveWounds.AddDefaulted_GetRef();
		NewWound.Id = NewId;
		NewWound.Bone = ResolvedBone;
		NewWound.Offset = LocalOffset;
		NewWound.Normal = LocalNormal;
		NewWound.Along = LocalAlong.IsNearlyZero() ? FVector(FVector::ForwardVector) : LocalAlong;
		NewWound.Type = Type;
		NewWound.Severity255 = AddedSeverity255;
		NewWound.StartServerTime = ServerTime;
		NewWound.bToBone = bToBone;
		NewWound.Deep255 = Deep255;
		NewWound.BruiseMm = BruiseMm;
		NewWound.BaredTime = GetWoundServerTime();
	}

	if (!IsDedicatedServer())
	{
		EnsureWoundVisuals();
	}

	FVector Direction = SprayDirection.GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		Direction = WorldNormal.GetSafeNormal();
	}

	// It lets some out at once.
	if (Type != EAedirWoundType::Bruise)
	{
		if (UAedirStatsComponent* Stats = GetOwner() ? GetOwner()->FindComponentByClass<UAedirStatsComponent>() : nullptr)
		{
			Stats->LoseBlood(FMath::Clamp(Severity, 0.f, 1.f) * (Type == EAedirWoundType::Split ? SplitBloodAtOnce : WoundBloodAtOnce));
		}
	}

	OnWounded.Broadcast(Type, ResolvedBone, Severity);
	// It flies on the way the blow went, a little off the skin where it opened: a blow from the right throws it to the
	// left. When that way goes into the body, it comes out of the skin on the far side of it.
	FVector At = WorldLocation;
	FVector Outward = FindWoundOutward(ResolvedBone, WorldNormal, Direction, At);
	// Burst by a blow (or flicked off a bleeding wound), it goes on past the place the way the blow went, thrown off across
	// it: never back at what struck. Off a straight blow it scatters every way round that line, a little upward.
	FVector Spray = (Direction * WoundSprayBlowShare + Outward * (1.f - WoundSprayBlowShare)).GetSafeNormal();
	if (Type == EAedirWoundType::Split || Type == EAedirWoundType::Bruise)
	{
		FVector Across = FVector::VectorPlaneProject(Direction, Outward);
		if (Across.SizeSquared() < FMath::Square(0.2f))
		{
			Across = FVector::VectorPlaneProject(FMath::VRand() + FVector(0.f, 0.f, 0.5f), Direction);
		}
		Spray = (Direction * SplitSprayAlongShare + Across.GetSafeNormal() * (1.f - SplitSprayAlongShare)).GetSafeNormal();
	}
	if (FVector::DotProduct(Spray, Outward) < 0.f)
	{
		// Back through the part that was struck alone, from beyond it: where the way leaves its skin.
		const USkeletalMeshComponent* ThroughMesh = GetBodyMesh();
		const FBodyInstance* Part = ThroughMesh ? ThroughMesh->GetBodyInstance(ResolvedBone) : nullptr;
		FHitResult Through;
		if (Part && Part->IsValidBodyInstance() && Part->LineTrace(Through, At + Spray * WoundSprayThroughCm, At, false))
		{
			At = Through.ImpactPoint;
		}
		Outward = Spray;
	}
	UE_CLOG(bToBone, LogAedir, Log, TEXT("[Layers] %s's %s is cut to the bone"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString());
	UE_CLOG(!bToBone && Deep > 0.f, LogAedir, Log, TEXT("[Layers] %s's %s is cut through the skin into the muscle, %.0f%% of the way to the bone"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(), Deep * 100.f);
	const UAedirStatsComponent* BloodLeft = GetOwner() ? GetOwner()->FindComponentByClass<UAedirStatsComponent>() : nullptr;
	UE_LOG(LogAedir, Log, TEXT("[Wound] %s's %s %s a %s, %.2f bad (blood %.0f%%)"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(), bMerged ? TEXT("worsens") : TEXT("takes"),
		Type == EAedirWoundType::Bruise ? TEXT("bruise") : Type == EAedirWoundType::Cut ? TEXT("cut") : Type == EAedirWoundType::Split ? TEXT("split") : TEXT("stab"), Severity,
		BloodLeft ? BloodLeft->GetBloodFraction() * 100.f : 100.f);
	UE_LOG(LogAedir, Log, TEXT("[Wound] spray of %s at %s: %.1f cm from where the blow was found, towards %s, the blow going %s"), *ResolvedBone.ToString(), *At.ToCompactString(), FVector::Dist(At, WorldLocation), *Spray.ToCompactString(), *Direction.ToCompactString());
	// How much it throws, as a share of the full spray (aedir's BloodTest is that spray): a cut by how bad it is, a blunt blow
	// a gush off a wound already open there, a little where it only now bursts the skin, nothing off whole skin.
	EAedirWoundType SprayType = Type;
	float SpraySeverity = Severity;
	float Force = FMath::Lerp(WoundSpraySlowShare, 1.f, SprayForce);
	const TCHAR* Kind = TEXT("a stab");
	if (Type == EAedirWoundType::Cut)
	{
		const float Depth = bToBone ? 1.f : FMath::Clamp(Deep, 0.f, 1.f);
		const float Bad = FMath::Max(FMath::Clamp(Severity / FMath::Max(CutSprayFullSeverity, 0.05f), 0.f, 1.f), Depth);
		Force = FMath::Lerp(static_cast<float>(CutSprayForceMinMax.X), static_cast<float>(CutSprayForceMinMax.Y), Bad) * FMath::Lerp(CutSpraySlowShare, 1.f, SprayForce);
		SpraySeverity = FMath::Max(Severity, Bad);
		Kind = TEXT("a cut");
	}
	else if (Type == EAedirWoundType::Split || Type == EAedirWoundType::Bruise)
	{
		const float Fast = SprayBladeSpeed < 0.f ? 1.f : FMath::Clamp(FMath::GetRangePct(OpenWoundBlowSpeedMinMax, static_cast<double>(SprayBladeSpeed)), 0.0, 1.0);
		const float Gush = FMath::Lerp(WoundSpraySlowShare, 1.f, Fast);
		const bool bOwnKnock = !CrushSprayWay.IsNearlyZero();
		if (OpenHere > 0.f)
		{
			// Off an open wound the blood is thrown as a cut's is.
			SprayType = EAedirWoundType::Cut;
			SpraySeverity = FMath::Lerp(static_cast<float>(OpenWoundDepthShareMinMax.X), static_cast<float>(OpenWoundDepthShareMinMax.Y), FMath::Clamp(OpenHere, 0.f, 1.f));
			Force = Gush * SpraySeverity * (bOwnKnock ? OwnKnockSprayShare : 1.f);
			Kind = bOwnKnock ? TEXT("its own knock on an open wound") : TEXT("a blow on an open wound");
		}
		else if (Type == EAedirWoundType::Split)
		{
			Force = Gush * (bOwnKnock ? OwnKnockSprayShare : FreshSplitSprayShare);
			Kind = bOwnKnock ? TEXT("its own knock splitting the skin") : TEXT("a fresh split");
		}
		else
		{
			Force = 0.f;
			Kind = TEXT("a bruise on whole skin");
		}
	}
	UE_LOG(LogAedir, Log, TEXT("[Spray] %s's %s: %s, %.2f bad, %.2f deep, open there before %.2f, struck at %.0f cm/s: %.2f of a full spray"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(), Kind,
		Severity, Deep, OpenHere, SprayBladeSpeed, Force);
	// One stroke of an edge throws one spray however many places it opens along its way.
	if (Type == EAedirWoundType::Cut && SprayStriker.IsValid())
	{
		if (CutStroke.Striker == SprayStriker && OpenNow - CutStroke.Last <= CutStrokeSeconds && FVector::Dist(CutStroke.From, WorldLocation) <= CutStrokeCm)
		{
			CutStroke.Last = OpenNow;
			++CutStroke.Joined;
			Force -= CutStroke.Thrown;
			if (Force < CutStrokeLeastForce)
			{
				UE_LOG(LogAedir, Log, TEXT("[Spray] joined to the stroke's own, %d places so far, %.2f thrown"), CutStroke.Joined, CutStroke.Thrown);
				SprayForce = 1.f;
				SprayBladeSpeed = -1.f;
				return;
			}
			CutStroke.Thrown += Force;
		}
		else
		{
			CutStroke.Striker = SprayStriker;
			CutStroke.From = WorldLocation;
			CutStroke.Last = OpenNow;
			CutStroke.Thrown = Force;
			CutStroke.Joined = 1;
		}
	}
	FHeldSpray Held;
	Held.Frame = GFrameCounter;
	Held.Location = At;
	Held.Direction = Spray;
	Held.Outward = Outward;
	Held.Severity = SpraySeverity;
	Held.Force = Force;
	Held.BladeSpeed = SprayBladeSpeed;
	Held.Type = SprayType;
	Held.Bone = ResolvedBone;
	Held.Striker = SprayStriker;
	Held.StrikerBone = SprayStrikerBone;
	HoldSpray(Held);
	SprayForce = 1.f;
	SprayBladeSpeed = -1.f;
}

void UAedirWoundComponent::FindSeepWay(FAedirWoundVisual& Visual, const FVector& Contact, const FVector& Out, const FCollisionObjectQueryParams& Ground, const FCollisionQueryParams& GroundQuery) const
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	const UWorld* World = GetWorld();
	Visual.SeepWay = Out.IsNearlyZero() ? FVector::XAxisVector : Out;
	Visual.SeepOutlineCm = FMath::Max(SeepOutlineMostCm, 1.f);
	if (!Mesh || !World)
	{
		return;
	}
	const int32 Ways = FMath::Clamp(SeepWays, 1, 32);
	const float Step = FMath::Max(SeepOutlineStepCm, 0.5f);
	const float Most = FMath::Max(SeepOutlineMostCm, Step);
	const FVector From = Visual.SeepWay;
	float Best = TNumericLimits<float>::Max();
	for (int32 Way = 0; Way < Ways; ++Way)
	{
		const FVector Dir = From.RotateAngleAxis(360.f * static_cast<float>(Way) / static_cast<float>(Ways), FVector::UpVector);
		for (float Cm = Step; Cm <= Most; Cm += Step)
		{
			// Out from under the body where looking straight down there finds no body over the ground.
			const FVector Point = Contact + Dir * Cm;
			FHitResult OnBody;
			if (const_cast<USkeletalMeshComponent*>(Mesh)->LineTraceComponent(OnBody, Point + FVector(0.0, 0.0, 120.0), Point - FVector(0.0, 0.0, 5.0),
				FCollisionQueryParams(SCENE_QUERY_STAT(AedirSeepOutline), false)))
			{
				continue;
			}
			FHitResult Floor;
			const float Fall = World->LineTraceSingleByObjectType(Floor, Point + FVector(0.0, 0.0, 60.0), Point - FVector(0.0, 0.0, 60.0), Ground, GroundQuery)
				? static_cast<float>(Contact.Z - Floor.ImpactPoint.Z) : 0.f;
			const float Score = Cm * FMath::Max(1.f - SeepDownhillShare * Fall / Cm, 0.2f);
			if (Score < Best)
			{
				Best = Score;
				Visual.SeepWay = Dir;
				Visual.SeepOutlineCm = Cm;
			}
			break;
		}
	}
	UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Blood] %s's blood under it finds its way out towards %s, the body's outline %.0f cm off%s"),
		*GetNameSafe(GetOwner()), *Visual.SeepWay.ToCompactString(), Visual.SeepOutlineCm, Best == TNumericLimits<float>::Max() ? TEXT(" (covered every way)") : TEXT(""));
}

void UAedirWoundComponent::HoldSpray(const FHeldSpray& Spray)
{
	for (FHeldSpray& Other : HeldSprays)
	{
		if (Other.Frame == Spray.Frame && Other.Bone == Spray.Bone && FVector::Dist(Other.Location, Spray.Location) <= SprayMergeCm)
		{
			const int32 Joined = Other.Joined + 1;
			const float Force = FMath::Max(Other.Force, Spray.Force);
			const float BladeSpeed = FMath::Max(Other.BladeSpeed, Spray.BladeSpeed);
			// The worse of the two is thrown; a bruise throws nothing, so a wound that bleeds of the same blow is thrown before it
			// however dark the bruise.
			const bool bSprayBleeds = Spray.Type != EAedirWoundType::Bruise;
			const bool bOtherBleeds = Other.Type != EAedirWoundType::Bruise;
			if (bSprayBleeds != bOtherBleeds ? bSprayBleeds : Spray.Force * Spray.Severity >= Other.Force * Other.Severity)
			{
				Other = Spray;
			}
			Other.Joined = Joined;
			Other.Force = Force;
			Other.BladeSpeed = BladeSpeed;
			return;
		}
	}
	if (HeldSprays.IsEmpty())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimerForNextTick(this, &UAedirWoundComponent::SendHeldSprays);
		}
	}
	HeldSprays.Add(Spray);
	if (!GetWorld())
	{
		SendHeldSprays();
	}
}

void UAedirWoundComponent::SendHeldSprays()
{
	TArray<FHeldSpray> Sending = MoveTemp(HeldSprays);
	HeldSprays.Reset();
	for (const FHeldSpray& Spray : Sending)
	{
		UE_CLOG(Spray.Joined > 1, LogAedir, Log, TEXT("[Blood] %s's %s: %d sprays of one blow thrown as one, %.2f bad"), *GetNameSafe(GetOwner()), *Spray.Bone.ToString(), Spray.Joined, Spray.Severity);
		MulticastWoundSpray(Spray.Location, Spray.Direction, Spray.Severity, Spray.Type, Spray.Outward, Spray.Force, Spray.Bone, Spray.Striker.Get(), Spray.StrikerBone, Spray.BladeSpeed);
	}
}

int32 UAedirWoundComponent::GetWoundCount() const
{
	return ActiveWounds.Num();
}

float UAedirWoundComponent::GetTotalBleedRate() const
{
	return ComputeTotalBleedRate(GetWoundServerTime());
}

bool UAedirWoundComponent::TrySever(FName HitBone, const FVector& PlanePoint, const FVector& PlaneNormal, const FVector& Push, float EnergyJoules, float ArmorProtection, bool bAtOnce)
{
	const FName Bone = AedirSever::FindSeverBone(HitBone);
	if (Bone.IsNone() || SeveredBones.Contains(Bone) || !IsAuthoritative())
	{
		return false;
	}

	// A bone is not cut through skin and muscle: an earlier cut has to have laid it bare, and this blow has to land on it
	// there, with a fair share of what parts that joint. An injured limb gives sooner; armour turns most of an edge.
	if (!bAtOnce)
	{
		const USkeletalMeshComponent* Mesh = GetBodyMesh();
		const double Now = GetWoundServerTime();
		const bool bBare = Mesh && ActiveWounds.ContainsByPredicate([&](const FAedirWound& Wound)
		{
			return Wound.bToBone && AedirSever::FindSeverBone(Wound.Bone) == Bone && Now - Wound.BaredTime >= BareBoneAfterSeconds
				&& ComputeAge01(Wound.Type, Wound.GetSeverity(), static_cast<float>(Now - Wound.StartServerTime)) < BareBoneHealedShare
				&& FVector::Dist(WoundBoneTransform(Mesh, Wound.Bone).TransformPosition(Wound.Offset), PlanePoint) <= BareBoneReachCm * Mesh->GetComponentScale().X;
		});
		if (!bBare)
		{
			return false;
		}
	}
	const AAedirCreature* Owner = Cast<AAedirCreature>(GetOwner());
	EAedirLimb Limb;
	const float Injury = Owner && Owner->Combat && UAedirCombatComponent::GetBoneLimb(Bone, Limb) ? Owner->Combat->GetLimbInjury(Limb) : 0.f;
	const float Through = FMath::Max(1.f - ArmorProtection, 0.1f);
	const float Needed = AedirSever::GetSeverJoules(Bone) * FMath::Lerp(1.f, AedirSeverInjuredShare, FMath::Clamp(Injury, 0.f, 1.f)) / Through;
	UE_LOG(LogAedir, Log, TEXT("[Sever] %s: the bare bone at %s struck with %.0f J, parts at %.0f"), *GetNameSafe(GetOwner()), *Bone.ToString(), EnergyJoules, Needed * AedirSeverGoodCutShare);
	if (EnergyJoules < Needed * AedirSeverGoodCutShare)
	{
		return false;
	}

	SeveredBones.Add(Bone);
	OnSevered.Broadcast(Bone, PlanePoint, PlaneNormal);
	MulticastSever(Bone, PlanePoint, PlaneNormal, Push);

	AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (!Creature)
	{
		return true;
	}

	const FString Name = Bone.ToString();
	SeverBleedPerSecond += Name.StartsWith(TEXT("neck")) ? 100.f : (Name.StartsWith(TEXT("thigh")) || Name.StartsWith(TEXT("upperarm")) ? 5.f : 2.5f);
	if (Name.StartsWith(TEXT("neck")) && Creature->Stats)
	{
		Creature->Stats->Die();
	}
	else if (Name.Contains(TEXT("arm")) || Name.StartsWith(TEXT("hand")))
	{
		// What that hand held falls with it.
		if (Creature->Interaction)
		{
			Creature->Interaction->DropHeld(Name.EndsWith(TEXT("_l")) ? EAedirHand::Left : EAedirHand::Right);
		}
	}
	else if (Creature->Balance)
	{
		// Nobody stands on what is no longer there.
		Creature->Balance->ApplyBalanceImpact(Push.GetSafeNormal(), 2.f);
		Creature->Balance->SetLegLost();
	}
	UE_LOG(LogAedir, Log, TEXT("%s lost %s to a %.0f J cut"), *Creature->GetName(), *Bone.ToString(), EnergyJoules);
	return true;
}

int32 UAedirWoundComponent::GetBoneBreakLevel(FName Bone)
{
	const FString Name = Bone.ToString();
	if (Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("thigh")))
	{
		return 3;
	}
	if (Name.StartsWith(TEXT("lowerarm")) || Name.StartsWith(TEXT("calf")))
	{
		return 2;
	}
	if (Name.StartsWith(TEXT("hand")) || Name.StartsWith(TEXT("foot")) || Name.StartsWith(TEXT("ball")) || Name.StartsWith(TEXT("thumb")) || Name.StartsWith(TEXT("index"))
		|| Name.StartsWith(TEXT("middle")) || Name.StartsWith(TEXT("ring")) || Name.StartsWith(TEXT("pinky")))
	{
		return 1;
	}
	return 0;
}

bool UAedirWoundComponent::BreakLimb(EAedirLimb Limb, int32 Level)
{
	AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	Level = FMath::Clamp(Level, 1, 3);
	if (!IsAuthoritative() || !Creature || GetBreakLevel(Limb) >= Level)
	{
		return false;
	}
	const int32 Was = GetBreakLevel(Limb);
	const int32 Shift = 2 * static_cast<int32>(Limb);
	BrokenLimbs = static_cast<uint8>((BrokenLimbs & ~(3 << Shift)) | (Level << Shift));
	const bool bArm = Limb == EAedirLimb::LeftArm || Limb == EAedirLimb::RightArm;
	if (bArm && Creature->Interaction && Was == 0)
	{
		// A broken hand, or one that hangs from a broken arm, cannot hold anything.
		Creature->Interaction->DropHeld(Limb == EAedirLimb::LeftArm ? EAedirHand::Left : EAedirHand::Right);
	}
	else if (!bArm && Creature->Balance && Level >= 2 && Was < 2)
	{
		// A leg broken above the ankle buckles under the body, which goes down, but it can still get up on it: only a leg
		// cut off is gone. A broken foot only makes it limp.
		Creature->Balance->BuckleLeg();
	}
	static const TCHAR* const Names[] = { TEXT("left arm"), TEXT("right arm"), TEXT("left leg"), TEXT("right leg") };
	static const TCHAR* const Where[] = { TEXT(""), TEXT("at the hand or foot"), TEXT("at the forearm or shin"), TEXT("at the upper arm or thigh") };
	UE_LOG(LogAedir, Log, TEXT("[Bone] %s's %s breaks %s."), *Creature->GetName(), Names[static_cast<int32>(Limb)], Where[Level]);
	return true;
}

void UAedirWoundComponent::MulticastSever_Implementation(FName Bone, FVector PlanePoint, FVector PlaneNormal, FVector Push)
{
	AEDIR_HITCH_SCOPE("Sever");
	AedirHitch::Mark(TEXT("sever"));
	SeveredBones.Add(Bone);
	SetComponentTickInterval(FMath::Min(PrimaryComponentTick.TickInterval, StumpTickSeconds));
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	if (Character && Character->GetNetMode() != NM_DedicatedServer)
	{
		USkeletalMeshComponent* Body = Character->GetMesh();
		const FVector Joint = Body->GetBoneLocation(Bone);
		const FVector TowardBody = (Body->GetBoneLocation(Body->GetParentBone(Bone)) - Joint).GetSafeNormal();
		FAedirSeverZone Zone;
		if (AActor* Piece = AedirSever::CutLimb(Body, Bone, PlanePoint, PlaneNormal, Push, BoneProudCm, &Zone, &CutSection))
		{
			// The skin round the joint is hidden on the body, where the stump's own copy of it lies: the skin opens for it.
			if (Zone.Radius > 0.f)
			{
				SeverZones.Add(Zone);
				while (SeverZones.Num() > 4)
				{
					SeverZones.RemoveAt(0);
				}
				if (OpenSkins.IsEmpty())
				{
					OpenSkin(true);
				}
				TellSeverZones();
			}
			KeepCutsOnPiece(Piece, Bone);
			ShowSkinOnPiece(Piece, Bone);
			// The piece runs from its cut end, which faces back where the body was.
			FAedirCutPiece& Cut = CutPieces.AddDefaulted_GetRef();
			Cut.Piece = Piece;
			Cut.LocalEnd = Piece->GetActorTransform().InverseTransformPosition(Joint);
			Cut.LocalOut = Piece->GetActorTransform().InverseTransformVectorNoScale(TowardBody);
			// The wounds and marks it already had go with it: their blood, bruises and runs stay where they were on the skin.
			int32 Carried = 0;
			for (const FAedirWound& Wound : ActiveWounds)
			{
				if (Wound.Bone != Bone && !Body->BoneIsChildOf(Wound.Bone, Bone))
				{
					continue;
				}
				if (FAedirWoundVisual* Visual = FindVisual(Wound.Id))
				{
					for (UDecalComponent* Mark : { Visual->Decal.Get(), Visual->Run.Get() })
					{
						if (Mark && Piece->GetRootComponent())
						{
							Mark->AttachToComponent(Piece->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
							++Carried;
						}
					}
				}
			}
			UE_CLOG(Carried > 0, LogAedir, Log, TEXT("[Sever] %s's cut-off %s takes %d of its marks with it"), *GetNameSafe(GetOwner()), *Bone.ToString(), Carried);
		}
	}
}

int32 UAedirWoundComponent::RestoreSevered()
{
	if (!IsAuthoritative() || SeveredBones.IsEmpty())
	{
		return 0;
	}
	const TArray<FName> Bones = SeveredBones.Array();
	SeveredBones.Reset();
	SeverBleedPerSecond = 0.f;
	MulticastRestoreSevered(Bones);
	return Bones.Num();
}

void UAedirWoundComponent::MulticastRestoreSevered_Implementation(const TArray<FName>& Bones)
{
	SeveredBones.Reset();
	SeverZones.Reset();
	TellSeverZones();
	if (CutCount == 0 && !OpenSkins.IsEmpty())
	{
		OpenSkin(false);
	}
	AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (!Creature)
	{
		return;
	}
	for (const FName& Bone : Bones)
	{
		AedirSever::RestoreLimb(Creature->GetMesh(), Bone);
	}
	for (const FAedirCutPiece& Cut : CutPieces)
	{
		if (AActor* Piece = Cut.Piece.Get())
		{
			Piece->Destroy();
		}
	}
	CutPieces.Reset();
	// The bodies of the limb were taken off with it: made again, and the muscles on them.
	if (Creature->Balance)
	{
		Creature->Balance->RegrowLimbs();
	}
	UE_LOG(LogAedir, Log, TEXT("[Sever] %s has %d cut-off limbs whole again"), *Creature->GetName(), Bones.Num());
}

void UAedirWoundComponent::UpdateArterialBleeding(float DeltaTime)
{
	AEDIR_HITCH_SCOPE("ArterialBleeding");
	const AActor* Owner = GetOwner();
	UAedirStatsComponent* Stats = Owner ? Owner->FindComponentByClass<UAedirStatsComponent>() : nullptr;
	const bool bDead = Stats && Stats->IsDead();
	if (Stats && !bDead && SeverBleedPerSecond > 0.f && IsAuthoritative())
	{
		Stats->LoseBlood(SeverBleedPerSecond * DeltaTime);
	}

	const ACharacter* Character = Cast<ACharacter>(Owner);
	UWorld* World = GetWorld();
	UAedirBloodSubsystem* Blood = World ? World->GetSubsystem<UAedirBloodSubsystem>() : nullptr;
	if (!Character || !Blood || IsDedicatedServer())
	{
		return;
	}
	DeadSeconds = bDead ? DeadSeconds + DeltaTime : 0.f;
	const auto Running = [this, Blood](const FVector& From, const FVector& Out, float Count)
	{
		for (int32 Drop = 0; Drop < static_cast<int32>(Count); ++Drop)
		{
			Blood->SpawnDrop(From + FMath::VRand() * 1.5f, Out * FMath::FRandRange(FMath::Min(StumpDropSpeedMin, StumpDropSpeedMax), FMath::Max(StumpDropSpeedMin, StumpDropSpeedMax)) + FMath::VRand() * StumpDropScatter);
		}
	};
	// Every stump runs all the time, thinning out once the heart has stopped.
	const float StumpShare = bDead ? FMath::Clamp(1.f - DeadSeconds / FMath::Max(StumpDeadBleedSeconds, KINDA_SMALL_NUMBER), 0.f, 1.f) : 1.f;
	if (!SeveredBones.IsEmpty() && StumpShare > 0.f)
	{
		StumpDebt += StumpDropsPerSecond * StumpShare * DeltaTime;
		const float Whole = FMath::FloorToFloat(StumpDebt);
		StumpDebt -= Whole;
		for (const FName& Bone : SeveredBones)
		{
			const FVector From = Character->GetMesh()->GetBoneLocation(Bone);
			Running(From, (From - Character->GetMesh()->GetBoneLocation(Character->GetMesh()->GetParentBone(Bone))).GetSafeNormal(), Whole);
		}
	}
	// And so does every piece cut off, from its cut end.
	for (int32 Index = CutPieces.Num() - 1; Index >= 0; --Index)
	{
		FAedirCutPiece& Cut = CutPieces[Index];
		const AActor* Piece = Cut.Piece.Get();
		Cut.Seconds += DeltaTime;
		if (!Piece || Cut.Seconds > PieceBleedSeconds)
		{
			CutPieces.RemoveAt(Index);
			continue;
		}
		Cut.Debt += PieceDropsPerSecond * (1.f - Cut.Seconds / FMath::Max(PieceBleedSeconds, KINDA_SMALL_NUMBER)) * DeltaTime;
		const float Whole = FMath::FloorToFloat(Cut.Debt);
		Cut.Debt -= Whole;
		Running(Piece->GetActorTransform().TransformPosition(Cut.LocalEnd), Piece->GetActorTransform().TransformVectorNoScale(Cut.LocalOut), Whole);
	}
	for (const FAedirWound& Wound : ActiveWounds)
	{
		if (FAedirWoundVisual* Visual = FindVisual(Wound.Id))
		{
			JudgeJet(Wound, *Visual, Stats ? Stats->GetBloodFraction() : 1.f, bDead);
		}
	}
	// A heart still beating throws it out in beats from each opened artery and every deep wound.
	if (!bDead)
	{
		RunHeart(World->GetTimeSeconds() + GetComponentTickInterval() + DeltaTime);
		if (!ActiveWounds.IsEmpty() || SeverBleedPerSecond > 0.f)
		{
			UpdateJets(DeltaTime, Stats, *Blood);
		}
	}
}

bool UAedirWoundComponent::GetStumpEnd(FName Bone, FVector& OutAt, FVector& OutWay) const
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	const USkinnedAsset* Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
	const int32 Index = Asset ? Asset->GetRefSkeleton().FindBoneIndex(Bone) : INDEX_NONE;
	const int32 Parent = Index != INDEX_NONE ? Asset->GetRefSkeleton().GetParentIndex(Index) : INDEX_NONE;
	const int32 ParentInBody = Parent != INDEX_NONE ? Mesh->GetBoneIndex(Asset->GetRefSkeleton().GetBoneName(Parent)) : INDEX_NONE;
	if (ParentInBody == INDEX_NONE)
	{
		return false;
	}
	const FTransform Frame = Mesh->GetBoneTransform(ParentInBody);
	OutAt = Frame.TransformPosition(Asset->GetRefSkeleton().GetRefBonePose()[Index].GetLocation());
	OutWay = (OutAt - Frame.GetLocation()).GetSafeNormal();
	return true;
}

bool UAedirWoundComponent::GetLastCutEnd(bool bPiece, FVector& OutAt, FVector& OutWay) const
{
	if (bPiece)
	{
		const AActor* Piece = CutPieces.IsEmpty() ? nullptr : CutPieces.Last().Piece.Get();
		if (!Piece)
		{
			return false;
		}
		OutAt = Piece->GetActorTransform().TransformPosition(CutPieces.Last().LocalEnd);
		OutWay = Piece->GetActorTransform().TransformVectorNoScale(CutPieces.Last().LocalOut).GetSafeNormal();
		return true;
	}
	FName Newest;
	for (const FName& Bone : SeveredBones)
	{
		Newest = Bone;
	}
	return GetStumpEnd(Newest, OutAt, OutWay);
}

float UAedirWoundComponent::GetHeartBpm() const
{
	const UAedirStatsComponent* Stats = GetOwner() ? GetOwner()->FindComponentByClass<UAedirStatsComponent>() : nullptr;
	if (!Stats)
	{
		return static_cast<float>(HeartBpmMinMax.X);
	}
	const float From = FMath::Max(HeartHurtFromHealthShare, 0.01f);
	const float Hurt = FMath::Clamp((From - Stats->GetHealth() / FMath::Max(Stats->GetMaxHealth(), 1.f)) / From, 0.f, 1.f);
	const float Tired = FMath::Clamp(1.f - Stats->GetStamina() / FMath::Max(Stats->GetMaxStamina(), 1.f), 0.f, 1.f) * HeartTiredShare;
	return FMath::Max(FMath::Lerp(static_cast<float>(HeartBpmMinMax.X), static_cast<float>(HeartBpmMinMax.Y), FMath::Max(Hurt, Tired)), 20.f);
}

double UAedirWoundComponent::GetLastHeartBeat() const
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	for (int32 Index = HeartBeats.Num() - 1; Index >= 0; --Index)
	{
		if (HeartBeats[Index] <= Now)
		{
			return HeartBeats[Index];
		}
	}
	return -1.0;
}

float UAedirWoundComponent::GetBeatPressure(float Phase, float RiseShare, float FallPower)
{
	const float At = FMath::Frac(FMath::Max(Phase, 0.f));
	const float Rise = FMath::Clamp(RiseShare, 0.01f, 0.9f);
	return At < Rise ? FMath::SmoothStep(0.f, 1.f, At / Rise) : FMath::Pow(1.f - (At - Rise) / (1.f - Rise), FMath::Max(FallPower, 0.5f));
}

void UAedirWoundComponent::RunHeart(double To)
{
	// Begun anew after a long time not looked at: nobody saw the beats between.
	if (HeartNextBeat < 0.0 || To - HeartNextBeat > 5.0)
	{
		HeartNextBeat = To;
	}
	while (HeartNextBeat <= To)
	{
		if (HeartBeats.Num() >= 8)
		{
			HeartBeats.RemoveAt(0, EAllowShrinking::No);
		}
		HeartBeats.Add(HeartNextBeat);
		++HeartBeatCount;
		HeartNextBeat += 60.0 / GetHeartBpm();
	}
}

float UAedirWoundComponent::FindArteryFlow(const FAedirWound& Wound, FString* OutNearest) const
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	const USkinnedAsset* Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
	if (!Asset)
	{
		return 0.f;
	}
	const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
	// In the bind pose, as the body stands: up, and out to its left side by its shoulders; the front is square to both.
	if (Skeleton.FindBoneIndex(TEXT("upperarm_l")) == INDEX_NONE || Skeleton.FindBoneIndex(TEXT("upperarm_r")) == INDEX_NONE)
	{
		return 0.f;
	}
	const FVector LeftWay = (WoundBindPose(Skeleton, TEXT("upperarm_l")).GetLocation() - WoundBindPose(Skeleton, TEXT("upperarm_r")).GetLocation()).GetSafeNormal();
	const FVector Front = FVector::CrossProduct(FVector::UpVector, LeftWay).GetSafeNormal();
	const FVector At = WoundBindPose(Skeleton, WoundResolveBone(Mesh, Wound.Bone)).TransformPosition(Wound.Offset);
	float Best = 0.f;
	float NearestCm = MAX_flt;
	for (const FAedirArtery& Artery : Arteries)
	{
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const auto BoneOf = [&](FName Bone)
			{
				const FName Sided(Bone.ToString() + (Side == 0 ? TEXT("_l") : TEXT("_r")));
				return Skeleton.FindBoneIndex(Sided) != INDEX_NONE ? Sided : Bone;
			};
			const FName From = BoneOf(Artery.From);
			const FName To = BoneOf(Artery.To);
			if (Skeleton.FindBoneIndex(From) == INDEX_NONE || Skeleton.FindBoneIndex(To) == INDEX_NONE)
			{
				continue;
			}
			const FVector Start = WoundBindPose(Skeleton, From).GetLocation();
			const FVector End = WoundBindPose(Skeleton, To).GetLocation();
			const FVector Way = (End - Start).GetSafeNormal();
			const FVector Out = FVector::VectorPlaneProject(LeftWay * (Side == 0 ? 1.0 : -1.0), Way).GetSafeNormal();
			const FVector Ahead = FVector::VectorPlaneProject(Front, Way).GetSafeNormal();
			const FVector A = FMath::Lerp(Start, End, Artery.Along.X) + Out * Artery.StartCm.X + Ahead * Artery.StartCm.Y;
			const FVector B = FMath::Lerp(Start, End, Artery.Along.Y) + Out * Artery.EndCm.X + Ahead * Artery.EndCm.Y;
			const float Cm = static_cast<float>(FMath::PointDistToSegment(At, A, B));
			UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Artery] the wound on %s lies %.1f cm from the %s %s (reach %.1f)"), *Wound.Bone.ToString(), Cm, Side == 0 ? TEXT("left") : TEXT("right"), *Artery.Name.ToString(), Artery.ReachCm);
			if (OutNearest && Cm < NearestCm)
			{
				NearestCm = Cm;
				*OutNearest = FString::Printf(TEXT("the %s %s artery %.1f cm off, its reach %.1f"), Side == 0 ? TEXT("left") : TEXT("right"), *Artery.Name.ToString(), Cm, Artery.ReachCm);
			}
			if (Cm <= Artery.ReachCm && Artery.Flow > Best)
			{
				Best = Artery.Flow;
				UE_LOG(LogAedir, Log, TEXT("[Artery] %s's wound on %s (severity %.2f, %.2f deep%s) lies over the %s artery, %.1f cm off"), *GetNameSafe(GetOwner()), *Wound.Bone.ToString(), Wound.GetSeverity(), Wound.GetDeepShare(),
					Wound.bToBone ? TEXT(", to the bone") : TEXT(""), *Artery.Name.ToString(), Cm);
			}
		}
	}
	return Best;
}

void UAedirWoundComponent::JudgeJet(const FAedirWound& Wound, FAedirWoundVisual& Visual, float BloodShare, bool bDead) const
{
	const bool bStab = Wound.Type == EAedirWoundType::Puncture;
	if (!bStab && Wound.Type != EAedirWoundType::Cut)
	{
		Visual.ArteryFlow = 0.f;
		return;
	}
	const float Severity = FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f);
	const float Deep = Wound.bToBone ? 1.f : Wound.GetDeepShare();
	if (Visual.ArteryFlow >= 0.f && Severity <= Visual.JetSeverity + 0.01f && Deep <= Visual.JetDeep + 0.01f)
	{
		return;
	}
	Visual.JetSeverity = Severity;
	Visual.JetDeep = Deep;
	FString Nearest = TEXT("no artery known");
	const float Under = FindArteryFlow(Wound, &Nearest);
	const bool bReaches = bStab ? Severity >= ArteryStabLeastSeverity : Severity >= ArteryLeastSeverity && Deep >= ArteryLeastDeepShare;
	const float Artery = bReaches ? Under : 0.f;
	// Away from the arteries, by how far in it goes: a stab's depth is not told apart, so by its badness.
	const float Least = FMath::Min(bStab ? static_cast<float>(GraveStabSeverity.X) : GraveSpurtLeastDeepShare, 0.99f);
	const float In = bStab ? Severity : Deep;
	const float Grave = In < Least ? 0.f : FMath::Lerp(static_cast<float>(GraveSpurtFlowMinMax.X), static_cast<float>(GraveSpurtFlowMinMax.Y), (In - Least) / (1.f - Least))
		* FMath::Lerp(FMath::Clamp(GraveSpurtLeastSeverityShare, 0.f, 1.f), 1.f, Severity);
	Visual.ArteryFlow = FMath::Max(Artery, Grave);
	if (Severity < ArteryLeastSeverity && Grave <= 0.f)
	{
		return;
	}
	const FString Why = bDead ? FString(TEXT("no jet, the heart has stopped"))
		: Visual.ArteryFlow <= 0.f ? FString::Printf(TEXT("no jet, too shallow (%.2f needed)"), Least)
		: BloodShare <= ArteryBloodShareMinMax.X ? FString(TEXT("no jet, hardly any blood left"))
		: FString::Printf(TEXT("a jet of %.2f, %s"), Visual.ArteryFlow, Artery >= Grave ? TEXT("from the artery") : TEXT("as every deep wound"));
	UE_LOG(LogAedir, Log, TEXT("[Jet] %s's %s: a %s %.2f bad, %.2f deep, %s, blood %.2f, %.2f of it free of the hands: %s"), *GetNameSafe(GetOwner()), *Wound.Bone.ToString(), bStab ? TEXT("stab") : TEXT("cut"),
		Severity, Deep, *Nearest, BloodShare, GetPressKept(Wound), *Why);
}

void UAedirWoundComponent::UpdateJets(float DeltaTime, const UAedirStatsComponent* Stats, UAedirBloodSubsystem& Blood)
{
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	const UWorld* World = GetWorld();
	if (!Mesh || !World)
	{
		return;
	}
	// The wounds are looked at only so often: the drops of the time until the next look are sent now, each to leave when it is due.
	const double Now = World->GetTimeSeconds();
	const double Begin = FMath::Max(JetSentTo, Now);
	const double End = Now + GetComponentTickInterval() + FMath::Min(DeltaTime, 0.1f) + 0.05;
	JetSentTo = End;
	if (End <= Begin)
	{
		return;
	}
	const float BloodShare = Stats ? Stats->GetBloodFraction() : 1.f;
	const float Left = FMath::Clamp((BloodShare - static_cast<float>(ArteryBloodShareMinMax.X)) / FMath::Max(static_cast<float>(ArteryBloodShareMinMax.Y - ArteryBloodShareMinMax.X), 0.01f), 0.f, 1.f);
	// Fewer drops where nobody could tell them apart.
	const APlayerController* Eyes = World->GetFirstPlayerController();
	const float Away = Eyes && Eyes->PlayerCameraManager ? static_cast<float>(FVector::Dist(Eyes->PlayerCameraManager->GetCameraLocation(), Mesh->Bounds.Origin)) : 0.f;
	const float Seen = FMath::Lerp(1.f, FMath::Clamp(ArteryFarDropsShare, 0.f, 1.f), FMath::Clamp((Away - static_cast<float>(ArteryFarCmMinMax.X)) / FMath::Max(static_cast<float>(ArteryFarCmMinMax.Y - ArteryFarCmMinMax.X), 1.f), 0.f, 1.f));
	const auto Jet = [&](FName Bone, const FVector& Local, const FVector& LocalOut, float Strength, float Kept, float& Debt)
	{
		if (Strength <= 0.01f)
		{
			return;
		}
		const float Pressed = FMath::Clamp((1.f - Kept) / FMath::Max(ArteryPressedShare, 0.01f), 0.f, 1.f);
		const float Open = 1.f - Pressed * (1.f - FMath::Clamp(ArteryPressedLeastOpen, 0.f, 1.f));
		constexpr double Step = 0.0025;
		// The string leaving now: from when to when, when the next begins, its way, its speed and where in its winding it starts.
		struct FJetString
		{
			double From = 0.0;
			double Till = 0.0;
			double Next = 0.0;
			FVector Aim = FVector::UpVector;
			FVector Across = FVector::ForwardVector;
			float Speed = 1.f;
			float Phase = 0.f;
		};
		FJetString Cord;
		double CordBeat = -1.0;
		FRandomStream Cords;
		const bool bCords = ArteryStringSecondsMinMax.Y > 0.0;
		for (double At = Begin; At < End; At += Step)
		{
			RunHeart(At);
			int32 Beat = HeartBeats.Num() - 1;
			while (Beat > 0 && HeartBeats[Beat] > At)
			{
				--Beat;
			}
			const double Began = HeartBeats[Beat];
			const double Ends = HeartBeats.IsValidIndex(Beat + 1) ? HeartBeats[Beat + 1] : HeartNextBeat;
			const float Pressure = GetBeatPressure(static_cast<float>(FMath::Clamp((At - Began) / FMath::Max(Ends - Began, 0.1), 0.0, 0.999)), ArteryRiseShare, ArteryFallPower);
			const float PerSecond = FMath::Lerp(static_cast<float>(ArteryDropsPerSecondMinMax.X), static_cast<float>(ArteryDropsPerSecondMinMax.Y), Pressure) * Strength * Open
				+ ArterySeepDropsPerSecond * Strength * (1.f - Open) * (0.4f + 1.2f * Pressure);
			Debt += Seen * PerSecond * static_cast<float>(FMath::Min(Step, End - At));
			// Each beat's jet goes its own way a little: the same all through the beat.
			FRandomStream Way(static_cast<int32>(FMath::Fmod(Began * 1000.0, 1.0e6)) + GetTypeHash(Bone));
			const FVector Aim = Way.VRandCone(LocalOut, FMath::DegreesToRadians(ArteryJetWaverDegrees * Open));
			// Under a hand it finds its way out sideways, between the fingers: through three gaps, others with each beat.
			FVector Gaps[3] = { Aim, Aim, Aim };
			if (Pressed > 0.01f)
			{
				const FVector Side = FVector::VectorPlaneProject(FMath::Abs(LocalOut.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector, LocalOut).GetSafeNormal();
				for (FVector& Gap : Gaps)
				{
					const FVector Round = Side.RotateAngleAxis(Way.FRandRange(0.f, 360.f), LocalOut);
					Gap = Aim.RotateAngleAxis(ArteryPressedSideDegrees * Pressed, FVector::CrossProduct(LocalOut, Round).GetSafeNormal());
				}
			}
			if (bCords)
			{
				// Told off from the beat's own beginning, so they are the same however the time is cut into looks.
				if (CordBeat != Began)
				{
					CordBeat = Began;
					Cords.Initialize(static_cast<int32>(FMath::Fmod(Began * 1000.0, 1.0e6)) * 31 + GetTypeHash(Bone));
					Cord.Next = Began;
				}
				while (Cord.Next <= At)
				{
					Cord.From = Cord.Next;
					Cord.Till = Cord.From + FMath::Max(Cords.FRandRange(ArteryStringSecondsMinMax.X, ArteryStringSecondsMinMax.Y), 0.002);
					Cord.Next = Cord.Till + FMath::Max(Cords.FRandRange(ArteryStringGapSecondsMinMax.X, ArteryStringGapSecondsMinMax.Y), 0.0);
					Cord.Aim = Cords.VRandCone(Gaps[Cords.RandRange(0, 2)], FMath::DegreesToRadians(FMath::Lerp(ArteryJetSpreadDegrees, ArteryPressedSpreadDegrees, Pressed)));
					Cord.Across = FVector::CrossProduct(Cord.Aim, Cords.VRand()).GetSafeNormal();
					Cord.Speed = 1.f + Cords.FRandRange(-ArteryStringSpeedShare, ArteryStringSpeedShare);
					Cord.Phase = Cords.FRandRange(0.f, UE_TWO_PI);
				}
			}
			for (; Debt >= 1.f; Debt -= 1.f)
			{
				const bool bSeeps = FMath::FRand() > Open;
				if (bCords && !bSeeps && FMath::FRand() >= ArteryLooseShare)
				{
					// In a gap none leave: what would have is in the strings before and after.
					const double When = At + FMath::FRandRange(0.0, Step);
					if (When > Cord.Till)
					{
						continue;
					}
					const float Along = static_cast<float>((When - Cord.From) / (Cord.Till - Cord.From));
					// It winds once in some 25 ms, a hand's width of it.
					const float Wound = FMath::DegreesToRadians(ArteryStringWaveDegrees) * FMath::Sin(Cord.Phase + static_cast<float>(When - Cord.From) * 250.f);
					const FVector Out = FMath::VRandCone((Cord.Aim + Cord.Across * Wound).GetSafeNormal(), FMath::DegreesToRadians(FMath::Lerp(ArteryStringSpreadDegrees, ArteryPressedSpreadDegrees * 0.5f, Pressed)));
					const float Speed = FMath::Lerp(static_cast<float>(ArteryJetSpeedMinMax.X), static_cast<float>(ArteryJetSpeedMinMax.Y), FMath::Sqrt(Pressure * Strength)) * Cord.Speed * FMath::FRandRange(0.985f, 1.015f) * FMath::Lerp(1.f, ArteryPressedSpeedShare, Pressed);
					const float Thick = FMath::Sin(UE_PI * FMath::Clamp(Along, 0.05f, 0.95f));
					Blood.SpawnJetDrop(Mesh, Bone, Local, Out * Speed, When, FMath::Lerp(static_cast<float>(ArteryDropSizeMinMax.X), static_cast<float>(FMath::Max(ArteryDropSizeMinMax.X, ArteryDropSizeMinMax.Y)), Thick * FMath::FRandRange(0.6f, 1.f)));
					continue;
				}
				// As the square root of the pressure behind it, as a liquid leaves a hole.
				const float Speed = bSeeps ? ArterySeepSpeed * FMath::FRandRange(0.4f, 1.f)
					: FMath::Lerp(static_cast<float>(ArteryJetSpeedMinMax.X), static_cast<float>(ArteryJetSpeedMinMax.Y), FMath::Sqrt(Pressure * Strength)) * (bCords ? FMath::FRandRange(0.7f, 1.05f) : FMath::FRandRange(0.9f, 1.05f)) * FMath::Lerp(1.f, ArteryPressedSpeedShare, Pressed);
				const FVector Out = FMath::VRandCone(bSeeps ? LocalOut : Gaps[FMath::RandRange(0, 2)], FMath::DegreesToRadians(bSeeps ? ArterySeepSpreadDegrees : FMath::Lerp(ArteryJetSpreadDegrees * (bCords ? 2.f : 1.f), ArteryPressedSpreadDegrees, Pressed)));
				const float Size = static_cast<float>(FMath::FRandRange(ArteryDropSizeMinMax.X, FMath::Max(ArteryDropSizeMinMax.X, ArteryDropSizeMinMax.Y))) * (bSeeps ? 0.5f : 1.f);
				Blood.SpawnJetDrop(Mesh, Bone, Local, Out * Speed, At + FMath::FRandRange(0.0, Step), Size);
			}
		}
	};
	const double WoundNow = GetWoundServerTime();
	bool bJets = false;
	for (const FAedirWound& Wound : ActiveWounds)
	{
		FAedirWoundVisual* Visual = FindVisual(Wound.Id);
		if (!Visual || Mesh->GetBoneIndex(Wound.Bone) == INDEX_NONE)
		{
			continue;
		}
		const float Age = static_cast<float>(FMath::Max(WoundNow - Wound.StartServerTime, 0.0));
		if (Visual->ArteryFlow <= 0.f || ComputeBleedRate(Wound.Type, Wound.GetSeverity(), Age) <= 0.f)
		{
			continue;
		}
		const float Lasts = FMath::Max(FMath::Min(ArterySpurtSeconds, GetClotSeconds(Wound.Type, Wound.GetSeverity())), 1.f);
		const float Fade = FMath::Clamp((1.f - Age / Lasts) / FMath::Clamp(ArteryFadeShare, 0.01f, 1.f), 0.f, 1.f);
		const float Kept = GetPressKept(Wound);
		const float Strength = Visual->ArteryFlow * Left * Fade;
		Jet(Wound.Bone, Wound.Offset, FVector(Wound.Normal).GetSafeNormal(), Strength, Kept, Visual->JetDebt);
		bJets |= Strength > 0.01f;
		UE_CLOG(JetBeatLogged != HeartBeatCount && Strength > 0.01f, LogAedir, Log, TEXT("[Artery] %s's %s: beat %lld, %.0f a minute, jet strength %.2f (blood %.2f, time %.2f), %.2f of it left by the hands"), *GetNameSafe(GetOwner()), *Wound.Bone.ToString(), HeartBeatCount,
			GetHeartBpm(), Strength, BloodShare, Fade, Kept);
	}
	if (bJets)
	{
		JetBeatLogged = HeartBeatCount;
	}
	if (SeverBleedPerSecond > 0.f)
	{
		for (const FName& Bone : SeveredBones)
		{
			const FName Parent = Mesh->GetParentBone(Bone);
			FVector From;
			FVector Out;
			if (Parent.IsNone() || !GetStumpEnd(Bone, From, Out))
			{
				continue;
			}
			const FString Name = Bone.ToString();
			const bool bGreat = Name.StartsWith(TEXT("thigh")) || Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("neck"));
			// Bandaged, it bleeds no more than a share of what it did: the jet goes with it.
			const float Bleeds = FMath::Clamp(SeverBleedPerSecond / ((bGreat ? 5.f : 2.5f) * SeveredBones.Num()), 0.f, 1.f);
			const FTransform Frame = Mesh->GetBoneTransform(Parent);
			Jet(Parent, Frame.InverseTransformPosition(From), Frame.InverseTransformVectorNoScale(Out), static_cast<float>(bGreat ? StumpJetFlow.X : StumpJetFlow.Y) * Left * (Bleeds < 0.5f ? Bleeds : 1.f), 1.f, StumpJetDebt.FindOrAdd(Bone));
		}
	}
}

void UAedirWoundComponent::StopBleedingSome()
{
	SeverBleedPerSecond *= 0.25f;
	// As far along as a wound that has had a minute to clot.
	for (FAedirWound& Wound : ActiveWounds)
	{
		Wound.StartServerTime -= AedirWoundBandageSeconds;
	}
}

void UAedirWoundComponent::HealAll()
{
	if (!IsAuthoritative())
	{
		return;
	}
	ActiveWounds.Reset();
	BrokenLimbs = 0;
	SeverBleedPerSecond = 0.f;
	BluntWear.Reset();
	OnRep_Wounds();
}

bool UAedirWoundComponent::IsBleeding() const
{
	return GetTotalBleedRate() > 0.f;
}

bool UAedirWoundComponent::IsAuthoritative() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

bool UAedirWoundComponent::IsDedicatedServer() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() == NM_DedicatedServer;
}

USkeletalMeshComponent* UAedirWoundComponent::GetBodyMesh() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character ? Character->GetMesh() : nullptr;
}

double UAedirWoundComponent::GetWoundServerTime() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}

	if (const AGameStateBase* GameState = World->GetGameState())
	{
		const double ServerTime = GameState->GetServerWorldTimeSeconds();
		if (ServerTime > 0.0)
		{
			return ServerTime;
		}
	}

	return World->GetTimeSeconds();
}

float UAedirWoundComponent::ComputeTotalBleedRate(double Now) const
{
	float Total = 0.f;
	for (const FAedirWound& Wound : ActiveWounds)
	{
		const float Age = static_cast<float>(Now - Wound.StartServerTime);
		// Before the hands are there less of it counts as lost: they come a moment late, and nobody dies sooner for it.
		const float First = Age < BleedFirstSeconds ? FMath::Clamp(BleedFirstShare, 0.f, 1.f) : 1.f;
		Total += ComputeBleedRate(Wound.Type, Wound.GetSeverity(), Age, GetBleedScale(Wound)) * GetPressKept(Wound) * First;
	}

	return Total;
}

float UAedirWoundComponent::GetPressKept(const FAedirWound& Wound) const
{
	// Looked for once: the body's balance, whose hands press on the wounds.
	if (!PressBalance.IsValid())
	{
		const AActor* Owner = GetOwner();
		PressBalance = Owner ? Owner->FindComponentByClass<UAedirBalanceComponent>() : nullptr;
	}
	const UAedirBalanceComponent* Balance = PressBalance.Get();
	return Balance ? 1.f - FMath::Clamp(Balance->GetWoundPressShare(Wound.Id), 0.f, 1.f) : 1.f;
}

float UAedirWoundComponent::ComputeBloodRoomLost(double Now) const
{
	float Lost = 0.f;
	for (const FAedirWound& Wound : ActiveWounds)
	{
		if (Wound.Type == EAedirWoundType::Bruise)
		{
			continue;
		}
		// All of it while it bleeds, less and less as it closes.
		const float Age = static_cast<float>(FMath::Max(0.0, Now - Wound.StartServerTime));
		const float Open = ComputeBleedRate(Wound.Type, Wound.GetSeverity(), Age) > 0.f ? 1.f : 1.f - ComputeAge01(Wound.Type, Wound.GetSeverity(), Age);
		Lost += (Wound.Type == EAedirWoundType::Puncture ? PunctureBloodRoom : CutBloodRoom) * Wound.GetSeverity() * Open;
	}
	Lost += SeveredBones.Num() * SeverBloodRoom;
	return FMath::Min(Lost, BloodRoomLostMax);
}

uint8 UAedirWoundComponent::AllocateWoundId()
{
	for (int32 Attempt = 0; Attempt < 256; ++Attempt)
	{
		const uint8 Candidate = NextWoundId++;
		if (!ActiveWounds.ContainsByPredicate([Candidate](const FAedirWound& Wound) { return Wound.Id == Candidate; }))
		{
			return Candidate;
		}
	}

	return NextWoundId;
}

namespace
{
	// Where a wound lies in the bind pose of the body, the frame its skin and the clothes on it are drawn in.
	FVector WoundBindPoint(const USkeletalMeshComponent* Mesh, const FAedirWound& Wound)
	{
		const USkinnedAsset* Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
		if (!Asset)
		{
			return FVector::ZeroVector;
		}
		const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
		FTransform Pose = FTransform::Identity;
		for (int32 Index = Skeleton.FindBoneIndex(WoundResolveBone(Mesh, Wound.Bone)); Index != INDEX_NONE; Index = Skeleton.GetParentIndex(Index))
		{
			Pose = Pose * Skeleton.GetRefBonePose()[Index];
		}
		return Pose.TransformPosition(Wound.Offset);
	}

	// Whether a piece worn covers a bone: the bone itself or one of the two above it is among those it covers.
	bool WoundCovered(const USkeletalMeshComponent* Mesh, const AAedirItemActor* Item, FName Bone)
	{
		const USkinnedAsset* Asset = Mesh ? Mesh->GetSkinnedAsset() : nullptr;
		if (!Asset || !Item)
		{
			return false;
		}
		const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
		int32 Index = Skeleton.FindBoneIndex(Bone);
		for (int32 Up = 0; Up < 3 && Index != INDEX_NONE; ++Up, Index = Skeleton.GetParentIndex(Index))
		{
			if (Item->ArmorBones.Contains(Skeleton.GetBoneName(Index)))
			{
				return true;
			}
		}
		return false;
	}
	constexpr float WoundSoakIntervalSeconds = 0.25f;
}

void UAedirWoundComponent::SoakClothes(float DeltaTime)
{
	SoakTimer += DeltaTime;
	if (SoakTimer < WoundSoakIntervalSeconds)
	{
		return;
	}
	const float Step = SoakTimer;
	SoakTimer = 0.f;
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	const UWorld* World = GetWorld();
	if (!Creature || !Mesh || !World)
	{
		return;
	}
	// In water the blood comes off the body and out of the clothes.
	const UCharacterMovementComponent* Movement = Creature->GetCharacterMovement();
	if (Movement && Movement->IsInWater())
	{
		WashBlood(WaterWashPerSecond * Step);
	}
	const TArray<AAedirItemActor*> Worn = Creature->Interaction ? Creature->Interaction->GetWornItemsCopy() : TArray<AAedirItemActor*>();
	const double Now = GetWoundServerTime();
	const float WorldNow = static_cast<float>(World->GetTimeSeconds());
	for (FAedirWound& Wound : ActiveWounds)
	{
		if (Wound.Type == EAedirWoundType::Bruise)
		{
			continue;
		}
		const float Severity = Wound.GetSeverity();
		const float Age = static_cast<float>(FMath::Max(0.0, Now - Wound.StartServerTime));
		const float Rate = Wound.Type == EAedirWoundType::Cut ? GetCutFlowMlPerSecond(Wound, Age) : ComputeBleedRate(Wound.Type, Severity, Age);
		// Fresh blood comes back over what was washed off.
		if (Rate > 0.f)
		{
			Wound.Washed255 = 0;
		}
		if (Rate <= 0.f && Age > 1.f)
		{
			continue;
		}
		const FVector Where = WoundBindPoint(Mesh, Wound);
		const float Opened = WoundDecalRadius(Wound.Type, Severity, Wound.BruiseMm, CutBloodRadiusMinMaxCm, PunctureBloodRadiusCm) * ClothStainRadiusShare;
		const float Radius = FMath::Max(Opened, FMath::Min(FMath::Sqrt(GetShedMl(Wound, Age) * ClothSoakCm2PerMl / UE_PI), ClothStainMostCm));
		const float CreptCm = FMath::Max(Radius - Opened, 0.f) * ClothRunShare;
		for (AAedirItemActor* Item : Worn)
		{
			if (Item && Item->TakesBlood() && WoundCovered(Mesh, Item, WoundResolveBone(Mesh, Wound.Bone)))
			{
				const FAedirBloodStain* Had = Item->Stains.FindByPredicate([&Wound](const FAedirBloodStain& S) { return S.WoundId == Wound.Id; });
				const float Grown = (Had ? Had->Amount : 0.f) + Step * (0.15f + Rate);
				Item->SoakBlood(Where, Radius, FMath::Min(Grown, FMath::Max(Severity, 0.25f) * ClothSoakShare), Wound.Id, WorldNow, CreptCm);
			}
		}
	}
}

void UAedirWoundComponent::WashBlood(float Share)
{
	if (!IsAuthoritative() || Share <= 0.f)
	{
		return;
	}
	for (int32 Index = BloodMarks.Num() - 1; Index >= 0; --Index)
	{
		BloodMarks[Index].RadiusCm *= FMath::Clamp(1.f - Share, 0.f, 1.f);
		if (BloodMarks[Index].RadiusCm < 0.15f)
		{
			BloodMarks.RemoveAtSwap(Index);
		}
	}
	for (FAedirWound& Wound : ActiveWounds)
	{
		if (Wound.Type != EAedirWoundType::Bruise)
		{
			Wound.Washed255 = static_cast<uint8>(FMath::Clamp(static_cast<float>(Wound.Washed255) + Share * 255.f, 0.f, 255.f));
		}
	}
	if (const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner()); Creature && Creature->Interaction)
	{
		for (AAedirItemActor* Item : Creature->Interaction->GetWornItemsCopy())
		{
			if (Item)
			{
				Item->WashBlood(Share);
			}
		}
	}
}

void UAedirWoundComponent::UpdateBleeding(float DeltaTime)
{
	SoakClothes(DeltaTime);
	const double Now = GetWoundServerTime();

	for (int32 Index = ActiveWounds.Num() - 1; Index >= 0; --Index)
	{
		// A bruise fades away; the blood of a cut or a hole dries on the skin and stays.
		const FAedirWound& Wound = ActiveWounds[Index];
		const float Age = static_cast<float>(FMath::Max(0.0, Now - Wound.StartServerTime));
		if (Wound.Type == EAedirWoundType::Bruise && Age >= GetBruiseLifeSeconds())
		{
			ActiveWounds.RemoveAt(Index);
		}
	}

	const AActor* Owner = GetOwner();
	UAedirStatsComponent* Stats = Owner ? Owner->FindComponentByClass<UAedirStatsComponent>() : nullptr;
	if (!Stats || Stats->IsDead())
	{
		return;
	}
	// Wounds not yet closed leave the body room for less blood, and those that bleed let it out.
	Stats->SetBloodCapacity(100.f - ComputeBloodRoomLost(Now));
	Stats->LoseBlood(ComputeTotalBleedRate(Now) * DeltaTime);
}

void UAedirWoundComponent::EnsureWoundVisuals()
{
	AEDIR_HITCH_SCOPE("EnsureVisuals");
	for (int32 Index = Visuals.Num() - 1; Index >= 0; --Index)
	{
		const uint8 VisualId = Visuals[Index].Id;
		const bool bStillWounded = ActiveWounds.ContainsByPredicate([VisualId](const FAedirWound& Wound) { return Wound.Id == VisualId; });
		if (!bStillWounded)
		{
			if (Visuals[Index].Decal)
			{
				Visuals[Index].Decal->DestroyComponent();
			}
			if (Visuals[Index].Run)
			{
				Visuals[Index].Run->DestroyComponent();
			}

			Visuals.RemoveAt(Index);
		}
	}

	USkeletalMeshComponent* Mesh = GetBodyMesh();

	for (const FAedirWound& Wound : ActiveWounds)
	{
		FAedirWoundVisual* Visual = FindVisual(Wound.Id);
		if (!Visual)
		{
			FAedirWoundVisual& NewVisual = Visuals.AddDefaulted_GetRef();
			NewVisual.Id = Wound.Id;
			NewVisual.Random = FRandomStream(static_cast<int32>(Wound.Id) + 1);
			Visual = &NewVisual;
		}

		const float Radius = WoundDecalRadius(Wound.Type, Wound.GetSeverity(), Wound.BruiseMm, CutBloodRadiusMinMaxCm, PunctureBloodRadiusCm);
		// Wounds and bruises are drawn on the skin itself.
		if (UsesSkinBlood())
		{
			continue;
		}
		if (!Visual->Decal)
		{
			UMaterialInterface* Parent = Mesh ? WoundResolveMaterial(WoundSlotForType(Wound.Type)) : nullptr;
			if (Parent)
			{
				UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, this);
				const float Roll = static_cast<float>(Visual->Random.FRandRange(0.0, 360.0));
				Visual->Material = Material;
				Visual->Decal = CreateWoundDecal(Mesh, Wound, Material, Radius, Roll);
				Visual->DecalRadius = Radius;
			}
		}
		// An open wound has blood running from it down the skin.
		if (!Visual->Run && Mesh && Wound.Type != EAedirWoundType::Bruise)
		{
			if (UMaterialInterface* RunParent = WoundResolveMaterial(WoundRunSlot()))
			{
				Visual->RunMaterial = UMaterialInstanceDynamic::Create(RunParent, this);
				Visual->RunMaterial->SetScalarParameterValue(TEXT("Seed"), static_cast<float>(Visual->Random.FRandRange(0.0, 10.0)));
				// The cut itself lets out a little at once, more the worse it is; bleeding carries it on from there.
				Visual->RunLength = WoundRunOpenShare + WoundRunOpenPerSeverity * FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f);
				Visual->RunMaterial->SetScalarParameterValue(TEXT("Length01"), Visual->RunLength);
				Visual->Run = CreateRunDecal(Mesh, Wound, Visual->RunMaterial);
			}
		}
		if (Visual->Decal && !FMath::IsNearlyEqual(Visual->DecalRadius, Radius))
		{
			Visual->Decal->DecalSize = FVector(WoundDecalDepth, Radius, Radius);
			Visual->Decal->MarkRenderStateDirty();
			Visual->DecalRadius = Radius;
		}
	}
}

void UAedirWoundComponent::UpdateWoundVisuals(float DeltaTime)
{
	AEDIR_HITCH_SCOPE("UpdateVisuals");
	const AActor* Owner = GetOwner();
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	UWorld* World = GetWorld();
	UAedirBloodSubsystem* Blood = World ? World->GetSubsystem<UAedirBloodSubsystem>() : nullptr;
	if (!Owner || !Mesh)
	{
		return;
	}

	const double Now = GetWoundServerTime();

	for (const FAedirWound& Wound : ActiveWounds)
	{
		FAedirWoundVisual* Visual = FindVisual(Wound.Id);
		if (!Visual)
		{
			continue;
		}

		const float Severity = Wound.GetSeverity();
		const float Age = static_cast<float>(FMath::Max(0.0, Now - Wound.StartServerTime));

		if (Visual->Material)
		{
			Visual->Material->SetScalarParameterValue(FName(TEXT("Severity")), Severity);
			Visual->Material->SetScalarParameterValue(FName(TEXT("Age01")), ComputeAge01(Wound.Type, Severity, Age));
		}

		// Both slowed by the hands pressed on it.
		const float Rate = ComputeBleedRate(Wound.Type, Severity, Age, GetBleedScale(Wound)) * GetPressKept(Wound);
		const float FlowMl = GetCutFlowMlPerSecond(Wound, Age);
		// The run creeps further down while the wound bleeds, quicker the more it bleeds, and dries once it has stopped.
		if (Wound.Type != EAedirWoundType::Bruise)
		{
			// The cut itself lets out a little at once, more the worse it is; bleeding carries it on from there.
			const float Opened = WoundRunOpenShare + WoundRunOpenPerSeverity * FMath::Clamp(Severity, 0.f, 1.f);
			float Shed = FMath::Max(Opened - Visual->RunLength, 0.f);
			Visual->RunLength = FMath::Max(Visual->RunLength, Opened);
			if (Rate > 0.f || FlowMl > 0.f)
			{
				// A cut's front runs as fast as what it lets out carries it; a stab or a split creeps by its bleeding.
				const bool bCut = Wound.Type == EAedirWoundType::Cut;
				const float FrontCmPerSecond = FMath::Lerp(static_cast<float>(CutRunFrontCmPerSecondMinMax.X), static_cast<float>(CutRunFrontCmPerSecondMinMax.Y),
					FMath::Clamp(FlowMl / FMath::Max(CutRunFastMlPerSecond, 0.01f), 0.f, 1.f));
				const float Grows = DeltaTime * (bCut ? FrontCmPerSecond / FMath::Max(GetFullRunCm(Wound), 1.f) : WoundRunShareBase + Rate * WoundRunSharePerBleed);
				Shed += Grows;
				Visual->RunLength = FMath::Min(Visual->RunLength + Grows, 1.f);
				Visual->RunWet = 1.f;
			}
			else
			{
				Visual->RunWet = FMath::Max(Visual->RunWet - DeltaTime / WoundRunDrySeconds, 0.f);
			}
			UpdateBloodStreams(*Visual, Wound, Shed, DeltaTime);
		}
		if (Visual->RunMaterial)
		{
			Visual->RunMaterial->SetScalarParameterValue(TEXT("Length01"), Visual->RunLength);
			Visual->RunMaterial->SetScalarParameterValue(TEXT("Wet"), Visual->RunWet);
		}
		if ((Rate <= 0.f && FlowMl <= 0.f) || Wound.Type == EAedirWoundType::Bruise || !Blood)
		{
			continue;
		}
		// A hand or a forearm on it, or rubbing past it, takes its blood on.
		if (GetHeavy(Wound) > 0.f)
		{
			const FVector At = WoundBoneTransform(Mesh, Wound.Bone).TransformPosition(Wound.Offset);
			for (const TCHAR* Name : { TEXT("hand_l"), TEXT("hand_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r") })
			{
				const FName Rubs(Name);
				if (WoundResolveBone(Mesh, Rubs).IsNone() || Mesh->IsBoneHiddenByName(Rubs) || Rubs == Wound.Bone || Mesh->GetBoneIndex(Rubs) == Mesh->GetBoneIndex(Mesh->GetParentBone(Wound.Bone))
					|| Mesh->GetParentBone(Rubs) == Wound.Bone)
				{
					continue;
				}
				// The hand's middle lies a little past the wrist; of the forearm its lower half.
				const FTransform Limb = WoundBoneTransform(Mesh, Rubs);
				const FVector Middle = Rubs.ToString().StartsWith(TEXT("hand")) ? Limb.GetLocation() + (Limb.GetLocation() - Mesh->GetBoneLocation(Mesh->GetParentBone(Rubs))).GetSafeNormal() * 7.0 : Limb.GetLocation();
				const double Off = FVector::Dist(Middle, At);
				if (Off < BloodRubNearCm)
				{
					AddBloodMark(Rubs, Middle + (At - Middle).GetSafeNormal() * FMath::Min(Off, 3.0), FMath::Min(DeltaTime, 0.5f) * 2.f, BloodRubMostCm);
				}
			}
		}

		// A cut lying on the ground lets its blood straight onto it, under it, and drips none.
		if (Wound.Type == EAedirWoundType::Cut && FlowMl > 0.f && GetWorld())
		{
			Visual->SeepMl += FlowMl * DeltaTime;
			Visual->SeepTimer -= DeltaTime;
			if (Visual->SeepTimer <= 0.f)
			{
				Visual->SeepTimer = SeepEverySeconds;
				const FVector At = WoundBoneTransform(GetBodyMesh(), Wound.Bone).TransformPosition(Wound.Offset);
				FCollisionObjectQueryParams Ground;
				Ground.AddObjectTypesToQuery(ECC_WorldStatic);
				FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(AedirSeepGround), false, Owner);
				FHitResult Below;
				Visual->bSeeping = GetWorld()->LineTraceSingleByObjectType(Below, At, At - FVector(0.0, 0.0, SeepNearGroundCm), Ground, GroundQuery);
				// Lifted off the ground, or moved along it, its blood flows out anew from where it lies now.
				if (!Visual->bSeeping || FVector::Dist(Below.ImpactPoint, Visual->SeepGround) > SeepMovedCm)
				{
					Visual->SeepTotalMl = 0.f;
					Visual->SeepOutlineCm = -1.f;
					Visual->SeepGround = Visual->bSeeping ? FVector(Below.ImpactPoint) : FVector::ZeroVector;
				}
				if (Visual->bSeeping)
				{
					const float Angle = static_cast<float>(Visual->Random.FRandRange(0.0, 2.0 * UE_PI));
					const float Far = SeepSpreadCm * FMath::Sqrt(Visual->Random.FRand());
					// Out from under the body, away from its middle along the ground.
					const FVector Middle = GetBodyMesh() ? GetBodyMesh()->Bounds.Origin : At;
					const FVector Out = FVector(At.X - Middle.X, At.Y - Middle.Y, 0.0).GetSafeNormal();
					const float OutCm = static_cast<float>(Visual->Random.FRandRange(FMath::Min(SeepOutCmMinMax.X, SeepOutCmMinMax.Y), SeepOutCmMinMax.Y));
					FVector Onto = Below.ImpactPoint + Out * OutCm + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Far;
					Visual->SeepTotalMl += Visual->SeepMl;
					if (Visual->SeepOutlineCm < 0.f)
					{
						FindSeepWay(*Visual, Below.ImpactPoint, Out, Ground, GroundQuery);
					}
					if (Visual->SeepOutlineCm >= 0.f)
					{
						// Flowed out along the ground as far as all it let out reaches, at most a little past the body.
						const float Reach = FMath::Min(SeepReachCmPerRootMl * FMath::Sqrt(Visual->SeepTotalMl), Visual->SeepOutlineCm + SeepPastOutlineCm);
						const float Along = Reach * FMath::Lerp(FMath::Clamp(SeepNearShare, 0.f, 1.f), 1.f, static_cast<float>(Visual->Random.FRand()));
						Onto = Below.ImpactPoint + Visual->SeepWay * Along + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Far;
						UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Blood] %s's %s seeps %.1f mL (%.1f mL in all) %.0f cm out from under it towards %s, the body's outline %.0f cm that way"),
							*GetNameSafe(Owner), *Wound.Bone.ToString(), Visual->SeepMl, Visual->SeepTotalMl, Along, *Visual->SeepWay.ToCompactString(), Visual->SeepOutlineCm);
					}
					FHitResult Outside;
					if (GetWorld()->LineTraceSingleByObjectType(Outside, Onto + FVector(0.0, 0.0, SeepNearGroundCm), Onto - FVector(0.0, 0.0, SeepNearGroundCm), Ground, GroundQuery))
					{
						Onto = Outside.ImpactPoint;
					}
					Blood->SeepOnGround(Onto, Below.ImpactNormal, Visual->SeepMl);
				}
				Visual->SeepMl = 0.f;
			}
			if (Visual->bSeeping)
			{
				continue;
			}
		}

		Visual->DripTimer -= DeltaTime;
		if (Visual->DripTimer > 0.f)
		{
			continue;
		}

		// Where it drips from, and as large as the flow makes the drops.
		const bool bCutDrips = Wound.Type == EAedirWoundType::Cut;
		FVector Location;
		const bool bDrips = FindDripFrom(*Visual, Wound, Location) && DripThroughCloth(Wound, Age, Visual->Random, Location);
		const FVector Velocity = FVector(0.f, 0.f, WoundDripGravityVelocity) + Owner->GetVelocity() * WoundDripCarryScale;
		const float DropSize = bCutDrips ? FMath::Clamp(FlowMl / FMath::Max(CutRunFastMlPerSecond, 0.01f), 0.f, 1.f) : 1.f;
		const float Gravity = GetWorld() ? -GetWorld()->GetGravityZ() : 980.f;
		// The ground under it: a drop that would have fallen past it since it fell due is let go just above it, landing now.
		double GroundZ = Location.Z - WoundDripGroundSearchCm;
		if (bDrips && GetWorld())
		{
			FCollisionObjectQueryParams Ground;
			Ground.AddObjectTypesToQuery(ECC_WorldStatic);
			Ground.AddObjectTypesToQuery(ECC_WorldDynamic);
			FCollisionQueryParams GroundQuery(SCENE_QUERY_STAT(AedirDripGround), false, Owner);
			FHitResult Below;
			if (GetWorld()->LineTraceSingleByObjectType(Below, Location, Location - FVector(0.0, 0.0, WoundDripGroundSearchCm), Ground, GroundQuery))
			{
				GroundZ = Below.ImpactPoint.Z;
			}
		}
		// The wound is looked at only so often: every drop that fell due since is let go, each already as far down as it has
		// fallen since then. A cut drips a drop for every CutDripDropMl it lets out, at most CutDripsMostPerSecond, larger the
		// faster it flows; a stab or a split by its bleeding.
		for (int32 Drop = 0; Visual->DripTimer <= 0.f && Drop < WoundDripsMostAtOnce; ++Drop)
		{
			const float Since = -Visual->DripTimer;
			if (bDrips)
			{
				FVector From = Location + Velocity * Since - FVector(0.f, 0.f, 0.5f * Gravity * Since * Since);
				From.Z = FMath::Max(From.Z, FMath::Min(GroundZ + WoundDripAboveGroundCm, Location.Z));
				Blood->SpawnDrop(From, Velocity - FVector(0.f, 0.f, Gravity * Since), DropSize);
			}
			const float Spread = static_cast<float>(Visual->Random.FRandRange(0.6, 1.4));
			const float CutInterval = FMath::Max(FMath::Max(CutDripDropMl, 0.005f) / FMath::Max(FlowMl, 0.001f), 1.f / FMath::Max(CutDripsMostPerSecond, 0.1f));
			Visual->DripTimer += bCutDrips ? FMath::Min(CutInterval, 5.f) * Spread
				: static_cast<float>(Visual->Random.FRandRange(WoundDripMinInterval, WoundDripMaxInterval))
					/ FMath::Clamp(Rate * (Wound.Type == EAedirWoundType::Split ? SplitDripsPerBleed : 1.f), WoundDripMinRate, WoundDripMaxRate);
		}
		Visual->DripTimer = FMath::Max(Visual->DripTimer, 0.f);
	}
}

void UAedirWoundComponent::UpdateBloodStreams(FAedirWoundVisual& Visual, const FAedirWound& Wound, float Shed, float DeltaTime)
{
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh || !Mesh->GetSkinnedAsset())
	{
		return;
	}
	Visual.StreamsUnfedSeconds.SetNumZeroed(Visual.Streams.Num());
	for (float& Unfed : Visual.StreamsUnfedSeconds)
	{
		Unfed += DeltaTime;
	}
	// The way down the skin at the wound as the body lies now, put into the bind pose: the world's down brought into the
	// bone, the bone as it stands in the bind pose, and what of it goes into the skin taken off.
	const FName Bone = WoundResolveBone(Mesh, Wound.Bone);
	const FTransform Bind = WoundBindPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), Bone);
	const FVector Normal = Bind.TransformVectorNoScale(Wound.Normal).GetSafeNormal();
	const FVector Down = Bind.TransformVectorNoScale(WoundBoneTransform(Mesh, Wound.Bone).InverseTransformVectorNoScale(-FVector::UpVector));
	const FVector Slope = FVector::VectorPlaneProject(Down, Normal);
	const FVector3f Way(Slope.GetSafeNormal());
	// Every few seconds: each stream's length and how far its way lies from the way down the skin now.
	Visual.StreamLogSeconds -= DeltaTime;
	if (CVarAedirSkinBloodLog.GetValueOnGameThread() != 0 && Visual.StreamLogSeconds <= 0.f)
	{
		Visual.StreamLogSeconds = 5.f;
		FString Told;
		for (int32 Index = 0; Index < Visual.Streams.Num(); ++Index)
		{
			const FVector4f& Flow = Visual.Streams[Index];
			const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector3f::DotProduct(FVector3f(Flow.X, Flow.Y, Flow.Z), Way), -1.f, 1.f)));
			Told += FString::Printf(TEXT(" [%d%s %.2f long, %.0f deg off down, unfed %.0f s]"), Index, Index == Visual.RunningStream ? TEXT(" running") : TEXT(""), Flow.W, Off,
				Visual.StreamsUnfedSeconds.IsValidIndex(Index) ? Visual.StreamsUnfedSeconds[Index] : 0.f);
		}
		const float Age = static_cast<float>(GetWoundServerTime() - Wound.StartServerTime);
		UE_LOG(LogAedir, Log, TEXT("[Wounds] streams of the wound on %s, skin slope %.2f, shed %.4f, %.0f mL a minute out of it, %.2f of it left by the hands on it:%s"), *Wound.Bone.ToString(), Slope.Size(), Shed,
			GetCutFlowMlPerSecond(Wound, Age) * 60.f, GetPressKept(Wound), *Told);
	}
	if (Shed <= 0.f || Slope.Size() < BloodStreamLeastSlope)
	{
		return;
	}
	FVector4f* Running = Visual.Streams.IsEmpty() ? nullptr : &Visual.Streams[FMath::Clamp(Visual.RunningStream, 0, Visual.Streams.Num() - 1)];
	const float Turned = Running ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector3f::DotProduct(FVector3f(Running->X, Running->Y, Running->Z), Way), -1.f, 1.f))) : 180.f;
	if (Turned > BloodStreamTurnDegrees)
	{
		const bool bHeld = FVector3f::DotProduct(Visual.NewWay, Way) > FMath::Cos(FMath::DegreesToRadians(BloodStreamTurnDegrees));
		Visual.NewWaySeconds = bHeld ? Visual.NewWaySeconds + DeltaTime : 0.f;
		Visual.NewWay = Way;
		Visual.NewWayShed += Shed;
		// The first blood takes the way there is at once.
		if (Running && Visual.NewWaySeconds < BloodStreamSettleSeconds)
		{
			return;
		}
		Shed = Visual.NewWayShed;
		if (Visual.Streams.Num() >= FMath::Clamp(BloodStreamsMax, 1, 4))
		{
			// What has run stays where it ran: with no room for another way, the fresh blood goes down the nearest one there is.
			int32 Nearest = 0;
			for (int32 Index = 1; Index < Visual.Streams.Num(); ++Index)
			{
				const auto Along = [&](int32 At) { return FVector3f::DotProduct(FVector3f(Visual.Streams[At].X, Visual.Streams[At].Y, Visual.Streams[At].Z), Way); };
				Nearest = Along(Index) > Along(Nearest) ? Index : Nearest;
			}
			Visual.RunningStream = Nearest;
		}
		else
		{
			Visual.RunningStream = Visual.Streams.Add(FVector4f(Way.X, Way.Y, Way.Z, 0.f));
			Visual.StreamsUnfedSeconds.Add(0.f);
			UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Wounds] blood from the wound on %s runs a new way (turned %.0f degrees), %d streams"), *Wound.Bone.ToString(), Turned, Visual.Streams.Num());
		}
		Running = &Visual.Streams[Visual.RunningStream];
	}
	Visual.NewWaySeconds = 0.f;
	Visual.NewWayShed = 0.f;
	Running->W = FMath::Min(Running->W + Shed, 1.f);
	Visual.StreamsUnfedSeconds[Visual.RunningStream] = 0.f;
}

bool UAedirWoundComponent::FindDripFrom(const FAedirWoundVisual& Visual, const FAedirWound& Wound, FVector& From) const
{
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh)
	{
		return false;
	}
	const FTransform Reference = WoundBoneTransform(Mesh, Wound.Bone);
	From = Reference.TransformPosition(Wound.Offset);
	if (!Mesh->GetSkinnedAsset() || !Visual.Streams.IsValidIndex(Visual.RunningStream))
	{
		return true;
	}
	// The way the blood runs now, from the bind pose back into the world.
	const FName Bone = WoundResolveBone(Mesh, Wound.Bone);
	const FVector4f& Flow = Visual.Streams[Visual.RunningStream];
	const FTransform Bind = WoundBindPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), Bone);
	const FVector Way = Reference.TransformVectorNoScale(Bind.InverseTransformVectorNoScale(FVector(Flow.X, Flow.Y, Flow.Z))).GetSafeNormal();
	const FVector Level(Way.X, Way.Y, 0.0);
	FBodyInstance* Part = Mesh->GetBodyInstance(Bone);
	// Running down a standing body it falls from under the wound.
	if (Level.Size() < DripFromEdgeLeastSideways || !Part || !Part->IsValidBodyInstance())
	{
		return true;
	}
	// Running sideways round a part of a body lying down: off its edge on that side, where the skin turns under, once the run
	// has got that far.
	const FVector Out = Level.GetSafeNormal();
	const FVector Centre = Part->GetCOMPosition();
	FHitResult Edge;
	if (!Part->LineTrace(Edge, Centre + Out * 60.0, Centre, false))
	{
		return true;
	}
	if (FVector::Dist(From, Edge.ImpactPoint) > Flow.W * GetFullRunCm(Wound))
	{
		return false;
	}
	From = Edge.ImpactPoint + Out;
	// More of the body lying under that edge (an arm over the chest, a leg over the other): the blood runs on over it and drips
	// off where nothing of the body is under it any more.
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirDripUnder), false);
	FHitResult Under;
	int32 Steps = 0;
	for (; Steps < WoundDripRunOverSteps && Mesh->LineTraceComponent(Under, From, From - FVector(0.0, 0.0, 300.0), Query); ++Steps)
	{
		From += Out * WoundDripRunOverStepCm;
	}
	// The skin lies a little past the body's shapes: off its edge, not from under it.
	From += Out * WoundDripPastShapesCm;
	UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() >= 2, LogAedir, Log, TEXT("[Wounds] blood from the wound on %s drips off the edge of %s at %s, %d steps out over more of the body, the way %s"),
		*Wound.Bone.ToString(), *Bone.ToString(), *From.ToCompactString(), Steps, *Out.ToCompactString());
	return true;
}

bool UAedirWoundComponent::DripThroughCloth(const FAedirWound& Wound, float AgeSeconds, FRandomStream& Random, FVector& From) const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Creature || !Creature->Interaction || !Mesh)
	{
		return true;
	}
	const FName Bone = WoundResolveBone(Mesh, Wound.Bone);
	const FAedirBloodStain* Stain = nullptr;
	double HemZ = TNumericLimits<double>::Max();
	for (const AAedirItemActor* Item : Creature->Interaction->GetWornItemsCopy())
	{
		if (!Item || !Item->TakesBlood() || !WoundCovered(Mesh, Item, Bone))
		{
			continue;
		}
		const FAedirBloodStain* Has = Item->Stains.FindByPredicate([&Wound](const FAedirBloodStain& S) { return S.WoundId == Wound.Id; });
		TInlineComponentArray<USkeletalMeshComponent*> Parts(Item);
		for (const USkeletalMeshComponent* Part : Parts)
		{
			if (Has && Part && Part->GetSkeletalMeshAsset())
			{
				Stain = Has;
				HemZ = FMath::Min(HemZ, Part->GetSkeletalMeshAsset()->GetImportedBounds().GetBox().Min.Z);
			}
		}
	}
	if (!Stain)
	{
		return true;
	}
	// How far down the cloth its hem lies under the wound, the clothes being told in the bind pose; along an arm there is none.
	const FVector At = WoundBindPoint(Mesh, Wound);
	const double ToHem = At.Z - HemZ;
	const FString Name = Bone.ToString();
	const bool bArm = Name.Contains(TEXT("arm")) || Name.StartsWith(TEXT("hand")) || Name.StartsWith(TEXT("clavicle"));
	const bool bStands = Mesh->GetSocketQuaternion(TEXT("spine_03")).RotateVector(FVector::ForwardVector).Z > 0.7 || Mesh->GetBoneLocation(TEXT("head")).Z - Mesh->GetBoneLocation(TEXT("pelvis")).Z > 35.0;
	if (!bArm && bStands && ToHem > 0.0 && Stain->Radius + Stain->RunCm * Stain->Amount >= ToHem)
	{
		const FVector Out = FVector(From.X - Mesh->GetBoneLocation(TEXT("pelvis")).X, From.Y - Mesh->GetBoneLocation(TEXT("pelvis")).Y, 0.0).GetSafeNormal();
		const FVector Along = FVector::CrossProduct(Out, FVector::UpVector);
		From += FVector(0.0, 0.0, -ToHem) + Out * 2.0 + Along * Random.FRandRange(-0.6f, 0.6f) * Stain->Radius;
		return true;
	}
	return Random.FRand() < ClothDripsThroughShare;
}

void UAedirWoundComponent::AddBloodMark(FName Bone, const FVector& WorldLocation, float RadiusCm, float MostCm)
{
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	const UWorld* World = GetWorld();
	if (!Mesh || !World || !Mesh->GetSkinnedAsset() || RadiusCm <= 0.f || BloodMarksMost <= 0)
	{
		return;
	}
	const FName On = WoundResolveBone(Mesh, Bone);
	const FVector Offset = WoundBoneTransform(Mesh, On).InverseTransformPosition(WorldLocation);
	FAedirBloodMark* Mark = BloodMarks.FindByPredicate([&](const FAedirBloodMark& Each) { return Each.Bone == On && FVector::Dist(Each.Offset, Offset) < FMath::Max(BloodMarkJoinCm, Each.RadiusCm); });
	if (!Mark)
	{
		if (BloodMarks.Num() >= BloodMarksMost)
		{
			BloodMarks.RemoveAt(0);
		}
		Mark = &BloodMarks.AddDefaulted_GetRef();
		Mark->Bone = On;
		Mark->Offset = Offset;
		Mark->Seed = static_cast<uint8>(FMath::RandRange(0, 16));
	}
	Mark->RadiusCm = FMath::Max(Mark->RadiusCm, FMath::Min(FMath::Sqrt(FMath::Square(Mark->RadiusCm) + FMath::Square(RadiusCm)), MostCm));
	Mark->ShedTime = GetWoundServerTime();
	// Into the clothes over it too.
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (IsAuthoritative() && Creature && Creature->Interaction)
	{
		const FVector Bind = WoundBindPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), On).TransformPosition(Offset);
		for (AAedirItemActor* Item : Creature->Interaction->GetWornItemsCopy())
		{
			if (Item && Item->TakesBlood() && WoundCovered(Mesh, Item, On))
			{
				Item->SoakBlood(Bind, Mark->RadiusCm, ClothSoakShare, 0, static_cast<float>(World->GetTimeSeconds()));
			}
		}
	}
}

bool UAedirWoundComponent::UsesSkinBlood()
{
	if (!bSkinBloodTried)
	{
		AEDIR_HITCH_SCOPE("SkinBloodSetup");
		bSkinBloodTried = true;
		USkeletalMeshComponent* Mesh = GetBodyMesh();
		UMaterialInterface* Parent = Mesh ? LoadObject<UMaterialInterface>(nullptr, WoundSkinBloodPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
		UE_CLOG(Mesh && !Parent, LogAedir, Warning, TEXT("[Wounds] %s is missing: open wounds are laid on as before"), WoundSkinBloodPath);
		if (Parent)
		{
			SkinBlood = UMaterialInstanceDynamic::Create(Parent, this);
			SkinBlood->SetScalarParameterValue(TEXT("BloodFilmCm"), SkinBloodFilmCm);
			ToldBloodFilmCm = SkinBloodFilmCm;
			Mesh->SetOverlayMaterial(SkinBlood);
			// The face is a model of its own over the head, moved by the same bones: it shows the same blood and bruises.
			if (const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner()); Creature && Creature->Face)
			{
				Creature->Face->SetOverlayMaterial(SkinBlood);
			}
		}
	}
	return SkinBlood != nullptr;
}

void UAedirWoundComponent::UpdateSkinBlood()
{
	AEDIR_HITCH_SCOPE("SkinBlood");
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh || !UsesSkinBlood() || !Mesh->GetSkinnedAsset())
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetSkinnedAsset()->GetRefSkeleton();

	// Every wound and bruise, one texel each in the material's data texture.
	if (!SkinBloodData)
	{
		SkinBloodData = UTexture2D::CreateTransient(WoundSkinBloodSlots, WoundSkinBloodRows, PF_A32B32G32R32F);
		if (!SkinBloodData)
		{
			return;
		}
		SkinBloodData->SRGB = false;
		SkinBloodData->Filter = TF_Nearest;
		SkinBloodData->CompressionSettings = TC_HDR;
		SkinBloodData->NeverStream = true;
		SkinBloodData->UpdateResource();
		SkinBlood->SetTextureParameterValue(TEXT("Data"), SkinBloodData);
	}
	FLinearColor* Texels = new FLinearColor[WoundSkinBloodSlots * WoundSkinBloodRows];
	FMemory::Memzero(Texels, sizeof(FLinearColor) * WoundSkinBloodSlots * WoundSkinBloodRows);
	const int32 Count = FMath::Min(ActiveWounds.Num(), WoundSkinBloodSlots);
	const double Now = GetWoundServerTime();
	// After the wounds, the blood that came from elsewhere: a mark through the skin where it landed, shrinking as it wears off.
	BloodMarks.RemoveAll([this, Now](const FAedirBloodMark& Mark) { return Now - Mark.ShedTime > BloodMarkWearSeconds; });
	const int32 Marks = FMath::Min(BloodMarks.Num(), WoundSkinBloodSlots - Count);
	for (int32 Index = 0; Index < Marks; ++Index)
	{
		const FAedirBloodMark& Mark = BloodMarks[Index];
		const int32 Slot = Count + Index;
		const FTransform Bind = WoundBindPose(Skeleton, Mark.Bone);
		const FVector Point = Bind.TransformPosition(Mark.Offset);
		// It landed on the shapes the body is hit by, which lie a little off the skin: a short rod towards the bone goes through it.
		const FVector In = (Mark.Offset.IsNearlyZero() ? FVector::UpVector : FVector::VectorPlaneProject(Mark.Offset, FVector::ForwardVector)).GetSafeNormal();
		const FVector Rod = Bind.TransformVectorNoScale(In);
		const float Worn = FMath::Clamp(static_cast<float>(Now - Mark.ShedTime) / FMath::Max(BloodMarkWearSeconds, 1.f), 0.f, 1.f);
		const float Dry = FMath::Clamp(static_cast<float>(Now - Mark.ShedTime) / (FMath::Max(BloodDryGameHours, 0.01f) * AedirGameDaySeconds / 24.f), 0.f, 1.f);
		Texels[Slot] = FLinearColor(Point.X, Point.Y, Point.Z, Mark.RadiusCm * (1.f - 0.6f * Worn));
		Texels[WoundSkinBloodSlots + Slot] = FLinearColor(FMath::Min(1.f, (1.f - Worn) * 2.f), Dry, 0.f, static_cast<float>(Mark.Seed));
		Texels[WoundSkinBloodCutRow * WoundSkinBloodSlots + Slot] = FLinearColor(Rod.X, Rod.Y, Rod.Z, 2.5f);
		Texels[WoundSkinBloodHeavyRow * WoundSkinBloodSlots + Slot] = FLinearColor(0.f, 0.f, 0.f, 1.f);
	}
	for (int32 Slot = 0; Slot < WoundSkinBloodSlots; ++Slot)
	{
		FLinearColor Where(0.f, 0.f, 0.f, 0.f);
		FLinearColor How(0.f, 0.f, 0.f, 0.f);
		if (Slot < Count)
		{
			const FAedirWound& Wound = ActiveWounds[Slot];
			const float Severity = Wound.GetSeverity();
			const float Age = static_cast<float>(FMath::Max(0.0, Now - Wound.StartServerTime));
			const FTransform Bind = WoundBindPose(Skeleton, WoundResolveBone(Mesh, Wound.Bone));
			FVector Point = Bind.TransformPosition(Wound.Offset);
			// Each on the skin itself: a blow found on the body's collision (a bruise too) lands centimetres off it, and a
			// bruise drawn round a point that far off the skin barely touches it.
			const FVector Off = Bind.TransformVectorNoScale(Wound.Normal).GetSafeNormal();
			const float Lift = LiftToSkin(Wound, Point, Off);
			Point += Off * Lift;
			const FAedirWoundVisual* Visual = FindVisual(Wound.Id);
			// The runs creep down as the wound bleeds, each as far as the old laid-on run went (a cut's further, a stab's or a
			// split's no further than StabRunLongestCm), the way the skin went down while it ran; the longest tells the
			// material how far from the wound to look for them.
			const float FullRunCm = GetFullRunCm(Wound);
			float RunCm = 0.f;
			const int32 StreamCount = Visual && Wound.Type != EAedirWoundType::Bruise ? FMath::Min(Visual->Streams.Num(), WoundSkinBloodCutRow - WoundSkinBloodStreamRow - 1) : 0;
			const FVector Normal = Bind.TransformVectorNoScale(Wound.Normal).GetSafeNormal();
			Texels[WoundSkinBloodStreamRow * WoundSkinBloodSlots + Slot] = FLinearColor(Normal.X, Normal.Y, Normal.Z, static_cast<float>(StreamCount));
			if (Wound.Type != EAedirWoundType::Bruise)
			{
				// As long as the opening UpdateOpenCuts draws: the blood wells out all along it.
				const bool bStab = Wound.Type == EAedirWoundType::Puncture;
				const float CutHalf = bStab ? FMath::Lerp(static_cast<float>(StabHalfWidthMinMaxCm.X), static_cast<float>(StabHalfWidthMinMaxCm.Y), Severity) * 1.6f
					: Wound.Type == EAedirWoundType::Split ? FMath::Lerp(static_cast<float>(SplitHalfWidthMinMaxCm.X), static_cast<float>(SplitHalfWidthMinMaxCm.Y), Severity)
					: FMath::Lerp(static_cast<float>(CutHalfLengthMinMaxCm.X), static_cast<float>(CutHalfLengthMinMaxCm.Y), Severity);
				const FVector CutWay = FVector::VectorPlaneProject(Bind.TransformVectorNoScale(Wound.Along), Normal).GetSafeNormal();
				Texels[WoundSkinBloodCutRow * WoundSkinBloodSlots + Slot] = FLinearColor(CutWay.X, CutWay.Y, CutWay.Z, CutWay.IsNearlyZero() ? 0.f : CutHalf);
			}
			for (int32 Stream = 0; Stream < StreamCount; ++Stream)
			{
				const FVector4f& Flow = Visual->Streams[Stream];
				RunCm = FMath::Max(RunCm, Flow.W * FullRunCm);
				// How dry it is rides on its way's length: 1 wet, up to 2 dried.
				const float Unfed = Visual->StreamsUnfedSeconds.IsValidIndex(Stream) ? Visual->StreamsUnfedSeconds[Stream] : 0.f;
				const float Long = 1.f + FMath::Clamp(Unfed / FMath::Max(BloodStreamDrySeconds, 1.f), 0.f, 1.f);
				Texels[(WoundSkinBloodStreamRow + 1 + Stream) * WoundSkinBloodSlots + Slot] = FLinearColor(Flow.X * Long, Flow.Y * Long, Flow.Z * Long, Flow.W * FullRunCm);
			}
			// A cut that bleeds heavily does so over the skin under it as one sheet first, which splits into more runs, and the
			// skin all round it is smeared.
			const float Heavy = GetHeavy(Wound);
			const float SmearCm = GetSmearCm(Wound, Age);
			if (Heavy > 0.f)
			{
				const float SheetCm = Wound.Type == EAedirWoundType::Cut ? FMath::Min(RunCm * CutSheetShareOfRun, CutSheetMostCm) * Heavy : 0.f;
				Texels[WoundSkinBloodSheetRow * WoundSkinBloodSlots + Slot] = FLinearColor(SheetCm, Wound.Type == EAedirWoundType::Cut ? FMath::RoundToFloat(Heavy * static_cast<float>(FMath::Max(CutRunsMostExtra, 0))) : 0.f, BloodSmearStrength, 0.f);
				Texels[WoundSkinBloodHeavyRow * WoundSkinBloodSlots + Slot] = FLinearColor(
					FMath::Max(FMath::Lerp(static_cast<float>(BloodRunWideMinMax.X), static_cast<float>(BloodRunWideMinMax.Y), Heavy) - 1.f, 0.f),
					Wound.Type == EAedirWoundType::Cut ? FMath::Lerp(static_cast<float>(BloodSheetSideCmMinMax.X), static_cast<float>(BloodSheetSideCmMinMax.Y), Heavy) : 0.f, SmearCm, 0.f);
			}
			// A bruise keeps its size and turns from reddish purple to purple-blue and on to yellow, fading as it goes.
			float Left = 1.f;
			const float Stage = Wound.Type == EAedirWoundType::Bruise ? GetBruiseStage(Age, Left) : 0.f;
			Where = FLinearColor(Point.X, Point.Y, Point.Z, WoundDecalRadius(Wound.Type, Severity, Wound.BruiseMm, CutBloodRadiusMinMaxCm, PunctureBloodRadiusCm));
			// A bruise has no run: the material knows it by a run length below zero.
			const bool bBruise = Wound.Type == EAedirWoundType::Bruise;
			// A bruise turns by its age; shed blood by how long it has had to dry, fresh while it still runs.
			float Look = Stage;
			if (!bBruise)
			{
				const float DrySeconds = FMath::Max(BloodDryGameHours, 0.01f) * AedirGameDaySeconds / 24.f;
				Look = FMath::Clamp(Age / DrySeconds, 0.f, 1.f);
				if (ComputeBleedRate(Wound.Type, Severity, Age) > 0.f || GetCutFlowMlPerSecond(Wound, Age) > 0.f)
				{
					Look = FMath::Min(Look, BloodBleedingDryShare);
				}
			}
			// Washed off, the blood round it is gone, as much as was washed.
			Left = bBruise ? Left : 1.f - static_cast<float>(Wound.Washed255) / 255.f;
			const float Strength = bBruise ? FMath::Lerp(static_cast<float>(BruiseStrengthMinMax.X), static_cast<float>(BruiseStrengthMinMax.Y), FMath::Clamp(Severity, 0.f, 1.f)) * BruiseOpacityScale * Left : FMath::Max(Severity, 0.2f) * Left;
			How = FLinearColor(Strength, Look, bBruise ? -1.f : FMath::Max(RunCm, SmearCm), static_cast<float>(Wound.Id % 17));
			UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Wounds] skin blood %d on %s at %s (moved %.1f cm onto the skin), radius %.1f, run %.1f cm, strength %.2f, look %.2f"), Slot, *Wound.Bone.ToString(), *Point.ToCompactString(), Lift, Where.A, RunCm, Strength, Look);
		}
		if (Slot < Count || Slot >= Count + Marks)
		{
			Texels[Slot] = Where;
			Texels[WoundSkinBloodSlots + Slot] = How;
		}
	}
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, WoundSkinBloodSlots, WoundSkinBloodRows);
	SkinBloodData->UpdateTextureRegions(0, 1, Region, WoundSkinBloodSlots * sizeof(FLinearColor), sizeof(FLinearColor), reinterpret_cast<uint8*>(Texels),
		[](uint8* Data, const FUpdateTextureRegion2D* Regions)
		{
			delete[] reinterpret_cast<FLinearColor*>(Data);
			delete Regions;
		});
	SkinBlood->SetScalarParameterValue(TEXT("Count"), static_cast<float>(Count + Marks));
}

int32 UAedirWoundComponent::GetCutLevel(float Speed, float Protection) const
{
	return Speed < EdgeCutLeastSpeed ? 0 : Speed * (1.f - FMath::Clamp(Protection, 0.f, 1.f)) >= FMath::Max(MuscleCutLeastSpeed, EdgeCutLeastSpeed) ? 2 : 1;
}

float UAedirWoundComponent::GetCutDeepShare(int32 Level, float Speed) const
{
	if (Level < 1)
	{
		return 0.f;
	}
	if (Level >= 2)
	{
		return 1.f;
	}
	const float Fast = Speed < 0.f ? 0.f : FMath::Clamp((Speed - EdgeCutLeastSpeed) / FMath::Max(MuscleCutLeastSpeed - EdgeCutLeastSpeed, 1.f), 0.f, 1.f);
	return FMath::Lerp(static_cast<float>(MuscleCutShareMinMax.X), static_cast<float>(MuscleCutShareMinMax.Y), Fast);
}

float UAedirWoundComponent::GetCutDepthCm(int32 Level, FName Bone, const FVector& WorldLocation, float Speed) const
{
	AEDIR_HITCH_SCOPE("CutDepth");
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	const float Scale = Mesh ? static_cast<float>(Mesh->GetComponentScale().X) : 1.f;
	if (Level < 1)
	{
		return 0.f;
	}
	if (!Mesh || !Mesh->GetSkinnedAsset())
	{
		return SkinThicknessCm * Scale;
	}
	// To the nearest bone from there, as both lie in the body's bind pose.
	float Depth = static_cast<float>(MuscleCutDepthMinMaxCm.Y);
	const FName Resolved = WoundResolveBone(Mesh, Bone);
	const FVector Bind = WoundBindPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), Resolved).TransformPosition(WoundBoneTransform(Mesh, Resolved).InverseTransformPosition(WorldLocation));
	static const FString BonesPath = FString(WoundAnatomyPath) + TEXT("SK_AnatomyBones.SK_AnatomyBones");
	const USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *BonesPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Model && Model->GetSkeleton() == Mesh->GetSkeletalMeshAsset()->GetSkeleton())
	{
		if (const FVector3f* Nearest = WoundNearest(WoundSurface(Model), Bind))
		{
			Depth = static_cast<float>(FVector::Dist(FVector(*Nearest), Bind));
		}
	}
	// Into the muscle, through the skin and the share of the way on to the bone the edge has the speed for.
	const float ToBone = FMath::Clamp(Depth, static_cast<float>(MuscleCutDepthMinMaxCm.X), static_cast<float>(MuscleCutDepthMinMaxCm.Y));
	const float Skin = FMath::Min(SkinThicknessCm, ToBone);
	return FMath::Lerp(Skin, ToBone, GetCutDeepShare(Level, Speed)) * Scale;
}

float UAedirWoundComponent::LiftToSkin(const FAedirWound& Wound, const FVector& Point, const FVector& Normal)
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	TPair<FVector, float>& Lift = CutLift.FindOrAdd(Wound.Id, TPair<FVector, float>(FVector(TNumericLimits<float>::Max()), 0.f));
	if (!Lift.Key.Equals(Wound.Offset, 0.01))
	{
		AEDIR_HITCH_SCOPE("LiftToSkin");
		const FVector3f* Nearest = WoundNearest(WoundSurface(Mesh->GetSkeletalMeshAsset()), Point);
		const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
		const FVector3f* OnFace = Creature && Creature->Face ? WoundNearest(WoundSurface(Creature->Face->GetSkeletalMeshAsset()), Point) : nullptr;
		if (OnFace && (!Nearest || FVector3f::DistSquared(*OnFace, FVector3f(Point)) < FVector3f::DistSquared(*Nearest, FVector3f(Point))))
		{
			Nearest = OnFace;
		}
		Lift.Key = Wound.Offset;
		Lift.Value = Nearest ? static_cast<float>(FVector::DotProduct(FVector(*Nearest) - Point, Normal)) : 0.f;
	}
	return Lift.Value;
}

void UAedirWoundComponent::TellCuts(UMaterialInstanceDynamic* Look, UTexture2D* Data) const
{
	if (Look && Data)
	{
		Look->SetTextureParameterValue(TEXT("Cuts"), Data);
		Look->SetScalarParameterValue(TEXT("CutCount"), static_cast<float>(CutCount));
		Look->SetScalarParameterValue(TEXT("InsideBloodOverlay"), CutInsideBloodOverlay);
	}
}

void UAedirWoundComponent::TellSeverZones() const
{
	for (const FAedirOpenSkin& Skin : OpenSkins)
	{
		UMaterialInstanceDynamic* Open = Cast<UMaterialInstanceDynamic>(Skin.Open.Get());
		if (!Open)
		{
			continue;
		}
		FLinearColor Beyond(0.f, 0.f, 0.f, 0.f);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FAedirSeverZone Zone = SeverZones.IsValidIndex(Index) ? SeverZones[Index] : FAedirSeverZone();
			Open->SetVectorParameterValue(*FString::Printf(TEXT("SeverJoint%d"), Index), FLinearColor(Zone.Joint.X, Zone.Joint.Y, Zone.Joint.Z, Zone.Radius));
			Open->SetVectorParameterValue(*FString::Printf(TEXT("SeverAxis%d"), Index), FLinearColor(Zone.Axis.X, Zone.Axis.Y, Zone.Axis.Z, Zone.Behind));
			Beyond.Component(Index) = Zone.Beyond;
		}
		Open->SetVectorParameterValue(TEXT("SeverBeyond"), Beyond);
		Open->SetScalarParameterValue(TEXT("SeverHides"), 1.f);
	}
}

void UAedirWoundComponent::OpenSkin(bool bOpen)
{
	AEDIR_HITCH_SCOPE("OpenSkin");
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (!bOpen)
	{
		for (const FAedirOpenSkin& Skin : OpenSkins)
		{
			if (Skin.Mesh.IsValid() && Skin.Closed.IsValid() && Skin.Mesh->GetMaterial(Skin.Slot) == Skin.Open.Get())
			{
				Skin.Mesh->SetMaterial(Skin.Slot, Skin.Closed.Get());
			}
		}
		OpenSkins.Reset();
		OpenSkinKeep.Reset();
		for (UProceduralMeshComponent* Wall : CutWalls)
		{
			if (Wall)
			{
				Wall->SetVisibility(false);
			}
		}
		if (Muscle)
		{
			Muscle->SetVisibility(false);
		}
		if (BoneLayer)
		{
			BoneLayer->SetVisibility(false);
		}
		return;
	}
	if (!Mesh || !Creature)
	{
		return;
	}
	if (!Muscle)
	{
		const auto Add = [&](const TCHAR* Name, const TCHAR* Asset) -> USkeletalMeshComponent*
		{
			const FString Path = FString(WoundAnatomyPath) + Asset + TEXT(".") + Asset;
			AEDIR_HITCH_SCOPE("OpenSkin.Layer");
			USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
			// Only the body it was made for: the same bones, standing the same way.
			if (!Model || !Mesh->GetSkeletalMeshAsset() || Model->GetSkeleton() != Mesh->GetSkeletalMeshAsset()->GetSkeleton())
			{
				return nullptr;
			}
			USkeletalMeshComponent* Layer = NewObject<USkeletalMeshComponent>(Creature, Name);
			Layer->SetSkeletalMeshAsset(Model);
			Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Layer->SetCastShadow(false);
			Layer->SetupAttachment(Mesh);
			Layer->RegisterComponent();
			Layer->SetLeaderPoseComponent(Mesh);
			Layer->bUseAttachParentBound = true;
			for (const FName& Bone : SeveredBones)
			{
				Layer->HideBoneByName(Bone, PBO_None);
			}
			return Layer;
		};
		Muscle = Add(TEXT("Muscle"), TEXT("SK_AnatomyMuscle"));
		BoneLayer = Add(TEXT("Bones"), TEXT("SK_AnatomyBones"));
		// The face has teeth of its own, which move with its mouth.
		AEDIR_HITCH_SCOPE("OpenSkin.Bare");
		for (int32 Slot = 0; BoneLayer && Slot < BoneLayer->GetNumMaterials(); ++Slot)
		{
			const FName Name = BoneLayer->GetMaterialSlotNames()[Slot];
			if (Name == TEXT("UpperTeeth") || Name == TEXT("LowerTeeth"))
			{
				BoneLayer->ShowMaterialSection(Slot, Slot, false, 0);
				continue;
			}
			// On the body a bone is drawn only where a cut is open to it (M_AedirBone's Masked): it never shows through whole
			// skin, as a kneecap would where the knee folds.
			if (UMaterialInstanceDynamic* Bare = BoneLayer->CreateDynamicMaterialInstance(Slot))
			{
				Bare->SetScalarParameterValue(TEXT("Masked"), 1.f);
			}
		}
		MuscleLook = Muscle ? Muscle->CreateDynamicMaterialInstance(0) : nullptr;
	}
	if (!Muscle)
	{
		return;
	}
	Muscle->SetVisibility(true);
	if (BoneLayer)
	{
		BoneLayer->SetVisibility(true);
	}
	for (USkeletalMeshComponent* Layer : { Mesh, Creature->Face.Get() })
	{
		for (int32 Slot = 0; Layer && Slot < Layer->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Closed = Layer->GetMaterial(Slot);
			UMaterialInstanceDynamic* Own = Cast<UMaterialInstanceDynamic>(Closed);
			const UMaterialInterface* Base = Own ? Own->Parent.Get() : Closed;
			if (!Base || Base->GetName().EndsWith(TEXT("_Open")))
			{
				continue;
			}
			AEDIR_HITCH_SCOPE("OpenSkin.Swap");
			const FString Name = Base->GetName() + TEXT("_Open");
			const FString Package = WoundAnatomyPath + Name;
			// Whether there is an open skin for it is looked up on disk once for each.
			static TMap<FString, bool> Exists;
			const bool* Has = Exists.Find(Package);
			if (!Has)
			{
				Has = &Exists.Add(Package, FPackageName::DoesPackageExist(Package));
			}
			UMaterialInterface* Opening = *Has ? LoadObject<UMaterialInterface>(nullptr, *(Package + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
			if (!Opening)
			{
				continue;
			}
			FAedirOpenSkin& Skin = OpenSkins.AddDefaulted_GetRef();
			Skin.Mesh = Layer;
			Skin.Slot = Slot;
			Skin.Closed = Closed;
			UMaterialInstanceDynamic* Open = UMaterialInstanceDynamic::Create(Opening, this);
			if (Own)
			{
				Open->CopyParameterOverrides(Own);
			}
			Skin.Open = Open;
			OpenSkinKeep.Add(Closed);
			OpenSkinKeep.Add(Open);
			Layer->SetMaterial(Slot, Open);
		}
	}
	TellSeverZones();
	UE_LOG(LogAedir, Log, TEXT("[Layers] %s's skin opens: %d skins, the muscle under it"), *GetNameSafe(GetOwner()), OpenSkins.Num());
}

void UAedirWoundComponent::UpdateOpenCuts()
{
	AEDIR_HITCH_SCOPE("OpenCuts");
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Mesh || !Mesh->GetSkinnedAsset())
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetSkinnedAsset()->GetRefSkeleton();
	const double Now = GetWoundServerTime();
	TArray<FLinearColor> Texels;
	Texels.SetNumZeroed(WoundCutSlots * WoundCutRows);
	TArray<FName> Bones;
	int32 Count = 0;
	// The newest first: past the most there is room for, the oldest are no longer shown open.
	for (int32 Index = ActiveWounds.Num() - 1; Index >= 0 && Count < WoundCutSlots; --Index)
	{
		const FAedirWound& Wound = ActiveWounds[Index];
		if (Wound.Type == EAedirWoundType::Bruise)
		{
			continue;
		}
		const float Severity = Wound.GetSeverity();
		const float Healed = ComputeAge01(Wound.Type, Severity, static_cast<float>(FMath::Max(0.0, Now - Wound.StartServerTime)));
		// Healing closes it, told in steps of a hundredth so it is not told anew every tick.
		const float Gape = FMath::Max(0.f, 1.f - FMath::FloorToFloat(Healed * 100.f) / 100.f);
		const bool bStab = Wound.Type == EAedirWoundType::Puncture;
		const bool bSplit = Wound.Type == EAedirWoundType::Split;
		const FVector2D& Widths = bStab ? StabHalfWidthMinMaxCm : bSplit ? SplitHalfWidthMinMaxCm : CutHalfWidthMinMaxCm;
		const float Depth = Wound.bToBone ? 1.f : Wound.GetDeepShare();
		const float Wide = FMath::Lerp(static_cast<float>(Widths.X), static_cast<float>(Widths.Y), Severity) * Gape * (bStab || bSplit ? 1.f : FMath::Lerp(1.f, DeepCutWideScale, FMath::Clamp(Depth, 0.f, 1.f)));
		// A split is round, told to the materials by its half length below 0.
		const float Long = bStab ? Wide * 1.6f : bSplit ? -Wide : FMath::Lerp(static_cast<float>(CutHalfLengthMinMaxCm.X), static_cast<float>(CutHalfLengthMinMaxCm.Y), Severity);
		if (Wide < 0.03f)
		{
			continue;
		}
		const FTransform Bind = WoundBindPose(Skeleton, WoundResolveBone(Mesh, Wound.Bone));
		FVector Point = Bind.TransformPosition(Wound.Offset);
		const FVector Normal = Bind.TransformVectorNoScale(Wound.Normal).GetSafeNormal();
		Point += Normal * LiftToSkin(Wound, Point, Normal);
		const FVector Along = FVector::VectorPlaneProject(Bind.TransformVectorNoScale(Wound.Along), Normal).GetSafeNormal();
		Texels[Count] = FLinearColor(Point.X, Point.Y, Point.Z, Long);
		Texels[WoundCutSlots + Count] = FLinearColor(Along.X, Along.Y, Along.Z, Wide);
		// How deep it goes in hundredths (0 the skin alone, 100 to the bone) as w's whole part, and how wide the muscle gapes
		// (a share of the skin's half width, below 1) as its fraction: the materials open the muscle to the bone, cut a groove
		// into it, or leave it whole.
		const float MuscleGape = FMath::Clamp(MuscleGapeShare * Gape, 0.f, 0.99f);
		const float DeepAndGape = Depth > 0.f && MuscleGape > 0.f ? FMath::Clamp(FMath::RoundToFloat(Depth * 100.f), 1.f, 100.f) + MuscleGape : 0.f;
		Texels[WoundCutSlots * 2 + Count] = FLinearColor(Normal.X, Normal.Y, Normal.Z, DeepAndGape);
		Bones.Add(WoundResolveBone(Mesh, Wound.Bone));
		++Count;
	}
	// Layers hidden to look into a cut (aedir.HideWoundLayers).
	const int32 Hide = CVarAedirHideWoundLayers.GetValueOnGameThread();
	if (Hide != 0 && !OpenSkins.IsEmpty())
	{
		if (BoneLayer)
		{
			BoneLayer->SetVisibility((Hide & 1) == 0);
		}
		if (Muscle)
		{
			Muscle->SetVisibility((Hide & 2) == 0);
		}
	}
	else if (!OpenSkins.IsEmpty() && Muscle && !Muscle->IsVisible())
	{
		Muscle->SetVisibility(true);
		if (BoneLayer)
		{
			BoneLayer->SetVisibility(true);
		}
	}
	// What the dev views of a cut ask of the materials (aedir.HideWoundLayers 4, aedir.WoundLayerView, aedir.MuscleRemap,
	// aedir.MusclePush, aedir.MusclePushFall, aedir.MuscleMid, aedir.MusclePale, aedir.MusclePaleCurve, aedir.MuscleMidAt,
	// aedir.CutBottomSky), told while any is on and once more as the last goes off.
	const int32 View = CVarAedirWoundLayerView.GetValueOnGameThread();
	const float Remap = CVarAedirMuscleRemap.GetValueOnGameThread();
	const float Push = CVarAedirMusclePush.GetValueOnGameThread();
	const float PushFall = CVarAedirMusclePushFall.GetValueOnGameThread();
	const float MidAt = CVarAedirMuscleMidAt.GetValueOnGameThread();
	const float PaleCurve = CVarAedirMusclePaleCurve.GetValueOnGameThread();
	const float BottomSky = CVarAedirCutBottomSky.GetValueOnGameThread();
	TArray<FString> MidParts;
	CVarAedirMuscleMid.GetValueOnGameThread().ParseIntoArrayWS(MidParts);
	const bool bMid = MidParts.Num() == 3;
	TArray<FString> PaleParts;
	CVarAedirMusclePale.GetValueOnGameThread().ParseIntoArrayWS(PaleParts);
	const bool bPale = PaleParts.Num() == 3;
	const bool bLayerLook = (Hide & 4) != 0 || View != 0 || Remap >= 0.f || Push >= 0.f || PushFall >= 0.f || MidAt >= 0.f || PaleCurve >= 0.f || BottomSky >= 0.f || bMid || bPale;
	if ((bLayerLook || bLayerLookSet) && !OpenSkins.IsEmpty())
	{
		for (const FAedirOpenSkin& Skin : OpenSkins)
		{
			if (UMaterialInstanceDynamic* Open = Skin.Open.Get())
			{
				Open->SetScalarParameterValue(TEXT("SkinHidden"), (Hide & 4) != 0 ? 1.f : 0.f);
				Open->SetScalarParameterValue(TEXT("LayerView"), static_cast<float>(View));
				float OwnSky = 0.f;
				if (Open->Parent && Open->Parent->GetScalarParameterValue(TEXT("CutBottomSky"), OwnSky))
				{
					Open->SetScalarParameterValue(TEXT("CutBottomSky"), BottomSky >= 0.f ? BottomSky : OwnSky);
				}
			}
		}
		if (MuscleLook)
		{
			MuscleLook->SetScalarParameterValue(TEXT("WholeShown"), (Hide & 4) != 0 ? 1.f : 0.f);
			MuscleLook->SetScalarParameterValue(TEXT("LayerView"), static_cast<float>(View));
			// Each told as the cvar says, or put back to the material's own.
			const TPair<const TCHAR*, float> Asked[] = { { TEXT("MuscleRemap"), Remap }, { TEXT("MusclePushCm"), Push }, { TEXT("MusclePushFallCm"), PushFall }, { TEXT("MuscleMidAt"), MidAt }, { TEXT("MusclePaleCurve"), PaleCurve }, { TEXT("CutBottomSky"), BottomSky } };
			for (const TPair<const TCHAR*, float>& One : Asked)
			{
				float Own = 0.f;
				if (MuscleLook->Parent && MuscleLook->Parent->GetScalarParameterValue(One.Key, Own))
				{
					MuscleLook->SetScalarParameterValue(One.Key, One.Value >= 0.f ? One.Value : Own);
				}
			}
			FLinearColor OwnMid;
			if (MuscleLook->Parent && MuscleLook->Parent->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("MuscleMid")), OwnMid))
			{
				MuscleLook->SetVectorParameterValue(TEXT("MuscleMid"), bMid ? FLinearColor(FCString::Atof(*MidParts[0]), FCString::Atof(*MidParts[1]), FCString::Atof(*MidParts[2])) : OwnMid);
			}
			FLinearColor OwnPale;
			if (MuscleLook->Parent && MuscleLook->Parent->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("MusclePale")), OwnPale))
			{
				MuscleLook->SetVectorParameterValue(TEXT("MusclePale"), bPale ? FLinearColor(FCString::Atof(*PaleParts[0]), FCString::Atof(*PaleParts[1]), FCString::Atof(*PaleParts[2])) : OwnPale);
			}
		}
		bLayerLookSet = bLayerLook;
	}
	// The blood film's thickness, told again whenever it changes (aedir.BloodFilm, or SkinBloodFilmCm).
	if (SkinBlood)
	{
		const float Asked = CVarAedirBloodFilm.GetValueOnGameThread();
		const float Film = Asked >= 0.f ? Asked : SkinBloodFilmCm;
		if (Film != ToldBloodFilmCm)
		{
			SkinBlood->SetScalarParameterValue(TEXT("BloodFilmCm"), Film);
			ToldBloodFilmCm = Film;
		}
	}
	const int32 Walls = CVarAedirCutWall.GetValueOnGameThread();
	if (Count == CutCount && (Count == 0 || Texels == CutTexels) && Walls == ToldCutWall)
	{
		return;
	}
	ToldCutWall = Walls;
	CutBones = MoveTemp(Bones);
	// The skin stays open while a limb is off: its own is hidden round the stump.
	const bool bOpen = Count > 0 || !SeverZones.IsEmpty();
	if (bOpen != !OpenSkins.IsEmpty())
	{
		OpenSkin(bOpen);
	}
	CutCount = Count;
	CutTexels = MoveTemp(Texels);
	if (OpenSkins.IsEmpty())
	{
		// Nothing opens on this body: the blood over the cuts is not thinned either.
		if (SkinBlood)
		{
			SkinBlood->SetScalarParameterValue(TEXT("CutCount"), 0.f);
		}
		return;
	}
	if (!CutData)
	{
		CutData = WoundMakeCutData(CutTexels);
	}
	else
	{
		FLinearColor* Copy = new FLinearColor[CutTexels.Num()];
		FMemory::Memcpy(Copy, CutTexels.GetData(), CutTexels.Num() * sizeof(FLinearColor));
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, WoundCutSlots, WoundCutRows);
		CutData->UpdateTextureRegions(0, 1, Region, WoundCutSlots * sizeof(FLinearColor), sizeof(FLinearColor), reinterpret_cast<uint8*>(Copy),
			[](uint8* Data, const FUpdateTextureRegion2D* Regions)
			{
				delete[] reinterpret_cast<FLinearColor*>(Data);
				delete Regions;
			});
	}
	for (const FAedirOpenSkin& Skin : OpenSkins)
	{
		TellCuts(Skin.Open.Get(), CutData);
	}
	TellCuts(MuscleLook, CutData);
	TellCuts(SkinBlood, CutData);
	for (int32 Slot = 0; BoneLayer && Slot < BoneLayer->GetNumMaterials(); ++Slot)
	{
		TellCuts(Cast<UMaterialInstanceDynamic>(BoneLayer->GetMaterial(Slot)), CutData);
	}
	UpdateCutWalls();
}

void UAedirWoundComponent::UpdateCutWalls()
{
	AEDIR_HITCH_SCOPE("CutWalls");
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	AActor* Owner = GetOwner();
	const bool bShown = ToldCutWall != 0 && !OpenSkins.IsEmpty() && Mesh && Mesh->GetSkeletalMeshAsset() && Owner && CutData;
	const int32 Shown = bShown ? FMath::Min(CutCount, CutBones.Num()) : 0;
	for (int32 Slot = Shown; Slot < CutWalls.Num(); ++Slot)
	{
		if (CutWalls[Slot])
		{
			CutWalls[Slot]->SetVisibility(false);
		}
	}
	if (Shown == 0)
	{
		return;
	}
	UMaterialInterface* WallBase = LoadObject<UMaterialInterface>(nullptr, *(FString(WoundAnatomyPath) + TEXT("M_AedirCutWall.M_AedirCutWall")), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!WallBase)
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const FWoundSurface& Skin = WoundSurface(Mesh->GetSkeletalMeshAsset());
	const FWoundSurface* Flesh = Muscle && Muscle->GetSkeletalMeshAsset() ? &WoundSurface(Muscle->GetSkeletalMeshAsset()) : nullptr;
	const FWoundSurface* Bones = BoneLayer && BoneLayer->GetSkeletalMeshAsset() ? &WoundSurface(BoneLayer->GetSkeletalMeshAsset()) : nullptr;
	const int32 Round = FMath::Clamp(CutWallSegments, 8, 256);
	const float Below = CutWallBelowCm;
	for (int32 Slot = 0; Slot < Shown; ++Slot)
	{
		const FLinearColor& A = CutTexels[Slot];
		const FLinearColor& B = CutTexels[WoundCutSlots + Slot];
		const FLinearColor& C = CutTexels[WoundCutSlots * 2 + Slot];
		const FVector Center(A.R, A.G, A.B);
		const FVector Along = FVector(B.R, B.G, B.B).GetSafeNormal();
		const FVector Normal = FVector(C.R, C.G, C.B).GetSafeNormal();
		const FVector Across = FVector::CrossProduct(Normal, Along);
		// A split is round; a cut as long as told and as wide (the material finds its true, ragged edge from these).
		const float Long = A.A < 0.f ? B.A : FMath::Abs(A.A);
		const float Wide = FMath::Max(B.A, 0.05f);
		const float Depth = FMath::FloorToFloat(C.A + 0.0001f) / 100.f;
		const bool bIntoMuscle = Depth > 0.f && FMath::Frac(C.A + 0.0001f) > 0.f;
		const float Most = CutWallMostDeepCm;
		// Each column round the ring: how far below the cut's middle the skin lies there, how far under the skin the muscle,
		// and how far under the skin its bottom is.
		TArray<FVector> Way;
		TArray<float> Sag;
		// How the skin falls away from the cut's middle as a corner is moved out along its way (the material moves it onto the
		// cut's edge): its fall's first and second steps per cm out, from the skin found a half and four fifths again out.
		TArray<FVector2D> Falls;
		TArray<float> ToMuscle;
		TArray<float> ToBottom;
		float MiddleBottom = 0.f;
		for (int32 Step = 0; Step <= Round; ++Step)
		{
			const bool bMiddle = Step == Round;
			const double Turn = 2.0 * UE_DOUBLE_PI * Step / Round;
			const FVector Out = bMiddle ? FVector::ZeroVector : Along * (FMath::Cos(Turn) * Long) + Across * (FMath::Sin(Turn) * Wide);
			const FVector Over = Center + Out + Normal * 3.0;
			const float SkinAt = WoundDepthUnder(Skin, Over, -Normal, CutWallSearchCm, 0.f, Most);
			const float Down = SkinAt >= 0.f ? SkinAt - 3.f : 0.f;
			const FVector OnSkin = Center + Out - Normal * Down;
			FVector2D Fall = FVector2D::ZeroVector;
			const float Reach = static_cast<float>(Out.Size());
			if (!bMiddle && SkinAt >= 0.f && Reach > 0.05f)
			{
				const float Near = -0.5f * Reach;
				const float Far = 0.8f * Reach;
				const float AtNear = WoundDepthUnder(Skin, Over + Out.GetSafeNormal() * Near, -Normal, CutWallSearchCm, 0.f, Most);
				const float AtFar = WoundDepthUnder(Skin, Over + Out.GetSafeNormal() * Far, -Normal, CutWallSearchCm, 0.f, Most);
				if (AtNear >= 0.f && AtFar >= 0.f)
				{
					// s(d) = s0 + a d + b d^2 through the three.
					const float S1 = AtNear - SkinAt;
					const float S3 = AtFar - SkinAt;
					const float B2 = (S3 / Far - S1 / Near) / (Far - Near);
					const float A1 = S1 / Near - B2 * Near;
					Fall = FVector2D(A1, B2);
				}
			}
			const float MuscleAt = Flesh ? WoundDepthUnder(*Flesh, OnSkin, -Normal, CutWallSearchCm, 0.05f, Most) : -1.f;
			const float Fat = MuscleAt >= 0.f ? FMath::Max(MuscleAt, CutWallDermisCm + 0.1f) : SkinThicknessCm;
			float Bottom = Fat + Below;
			if (bIntoMuscle)
			{
				const float BoneAt = Bones ? WoundDepthUnder(*Bones, OnSkin, -Normal, CutWallSearchCm, Fat, Most) : -1.f;
				const float ToBone = BoneAt >= 0.f ? BoneAt : Fat + static_cast<float>(MuscleCutDepthMinMaxCm.Y);
				Bottom = Depth >= 1.f ? ToBone + Below : FMath::Lerp(Fat, ToBone, Depth) + Below;
			}
			if (bMiddle)
			{
				MiddleBottom = Bottom + Down;
				continue;
			}
			Way.Add(Out);
			Sag.Add(Down);
			Falls.Add(Fall);
			ToMuscle.Add(Fat);
			ToBottom.Add(Bottom);
		}
		// The rings, from the top: how far under the skin each lies, whether it follows the skin's edge (0) or the muscle's
		// opening (1), and the colour's red the material draws by (1 the dermis, down past 0.75 the fat, under 0.12 the meat).
		struct FRing { int32 Kind; float Red; bool bLayer; };
		TArray<FRing> Rings = { { 0, 1.f, false }, { 1, 0.8f, false }, { 2, 0.7f, false }, { 3, 0.3f, false }, { 4, 0.05f, false } };
		if (bIntoMuscle)
		{
			Rings.Add({ 4, 0.f, true });
			Rings.Add({ 5, 0.f, true });
		}
		const auto Under = [&](int32 Kind, int32 Step)
		{
			switch (Kind)
			{
			case 0: return 0.02f;
			case 1: return CutWallDermisCm;
			case 2: return CutWallDermisCm + 0.02f;
			case 3: return ToMuscle[Step];
			case 4: return ToMuscle[Step] + 0.15f;
			default: return ToBottom[Step];
			}
		};
		TArray<FVector> Corners;
		TArray<FVector> Normals;
		TArray<FVector2D> Which;
		TArray<FVector2D> Sags;
		TArray<float> Bends;
		TArray<FLinearColor> Reds;
		TArray<int32> Triangles;
		for (const FRing& Ring : Rings)
		{
			for (int32 Step = 0; Step < Round; ++Step)
			{
				Corners.Add(Center + Way[Step] - Normal * (Sag[Step] + Under(Ring.Kind, Step)));
				Normals.Add(-Way[Step].GetSafeNormal());
				Which.Add(FVector2D(Slot, Ring.bLayer ? 1.f : 0.f));
				Sags.Add(FVector2D(Sag[Step], Falls[Step].X));
				Bends.Add(Falls[Step].Y);
				Reds.Add(FLinearColor(Ring.Red, 0.f, 0.f, 1.f));
			}
		}
		for (int32 Ring = 0; Ring + 1 < Rings.Num(); ++Ring)
		{
			for (int32 Step = 0; Step < Round; ++Step)
			{
				const int32 Next = (Step + 1) % Round;
				const int32 A0 = Ring * Round + Step;
				const int32 A1 = Ring * Round + Next;
				const int32 B0 = (Ring + 1) * Round + Step;
				const int32 B1 = (Ring + 1) * Round + Next;
				Triangles.Append({ A0, B0, A1, A1, B0, B1 });
			}
		}
		// Closed at the bottom: round its middle, under the bone or the muscle, so nothing behind it shows.
		const int32 Last = (Rings.Num() - 1) * Round;
		const int32 Middle = Corners.Add(Center - Normal * MiddleBottom);
		Normals.Add(Normal);
		Which.Add(FVector2D(Slot, Rings.Last().bLayer ? 1.f : 0.f));
		Sags.Add(FVector2D(0.f, 0.f));
		Bends.Add(0.f);
		Reds.Add(FLinearColor(0.f, 0.f, 0.f, 1.f));
		for (int32 Step = 0; Step < Round; ++Step)
		{
			Triangles.Append({ Last + Step, Middle, Last + (Step + 1) % Round });
		}
		if (!CutWalls.IsValidIndex(Slot))
		{
			CutWalls.SetNum(Slot + 1);
		}
		TObjectPtr<UProceduralMeshComponent>& Wall = CutWalls[Slot];
		if (!Wall)
		{
			Wall = NewObject<UProceduralMeshComponent>(Owner);
			Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Wall->SetCastShadow(false);
			// The material moves its corners out onto the cut's true edge.
			Wall->SetBoundsScale(2.f);
			Wall->SetupAttachment(Mesh);
			Wall->RegisterComponent();
		}
		// Carried by the bone the cut lies on: its corners told in the bone's own frame, each brought there from the bind pose
		// point by point (the bind pose's frame carries scale, which a component's frame cannot undo whole), and the bind pose
		// place kept in the third and fourth UVs for the material, with the way from the bind pose's frame to the bone's.
		const FTransform Bind = WoundBindPose(Skeleton, CutBones[Slot]);
		TArray<FVector2D> BindXY;
		TArray<FVector2D> BindZ;
		for (int32 Index = 0; Index < Corners.Num(); ++Index)
		{
			BindXY.Add(FVector2D(Corners[Index].X, Corners[Index].Y));
			BindZ.Add(FVector2D(Corners[Index].Z, Bends[Index]));
			Corners[Index] = Bind.InverseTransformPosition(Corners[Index]);
			Normals[Index] = Bind.InverseTransformVectorNoScale(Normals[Index]);
		}
		Wall->AttachToComponent(Mesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, CutBones[Slot]);
		Wall->CreateMeshSection_LinearColor(0, Corners, Triangles, Normals, Which, Sags, BindXY, BindZ, Reds, TArray<FProcMeshTangent>(), false);
		if (!CutWallLooks.IsValidIndex(Slot))
		{
			CutWallLooks.SetNum(Slot + 1);
		}
		if (!CutWallLooks[Slot])
		{
			CutWallLooks[Slot] = UMaterialInstanceDynamic::Create(WallBase, this);
		}
		UMaterialInstanceDynamic* Look = CutWallLooks[Slot];
		TellCuts(Look, CutData);
		const FVector ToBoneX = Bind.InverseTransformVector(FVector::XAxisVector);
		const FVector ToBoneY = Bind.InverseTransformVector(FVector::YAxisVector);
		const FVector ToBoneZ = Bind.InverseTransformVector(FVector::ZAxisVector);
		Look->SetVectorParameterValue(TEXT("BindToBoneX"), FLinearColor(ToBoneX.X, ToBoneX.Y, ToBoneX.Z, 0.f));
		Look->SetVectorParameterValue(TEXT("BindToBoneY"), FLinearColor(ToBoneY.X, ToBoneY.Y, ToBoneY.Z, 0.f));
		Look->SetVectorParameterValue(TEXT("BindToBoneZ"), FLinearColor(ToBoneZ.X, ToBoneZ.Y, ToBoneZ.Z, 0.f));
		Wall->SetMaterial(0, ToldCutWall == 2 ? static_cast<UMaterialInterface*>(UMaterial::GetDefaultMaterial(MD_Surface)) : static_cast<UMaterialInterface*>(Look));
		Wall->SetVisibility(true);
		UE_LOG(LogAedir, Log, TEXT("[Layers] the wall's cut: middle %s, facing %s, along %s, %.1f by %.1f cm; skin %.1f cm below the middle at its first corner, the muscle %.1f under it, the bottom %.1f, the middle's bottom %.1f"),
			*Center.ToCompactString(), *Normal.ToCompactString(), *Along.ToCompactString(), Long, Wide, Sag[0], ToMuscle[0], ToBottom[0], MiddleBottom);
		UE_LOG(LogAedir, Log, TEXT("[Layers] %s's cut on %s has a wall of %d corners (its first at %s, its bottom's middle at %s) round %s, %.1f cm across, the cut itself at %s"), *GetNameSafe(Owner), *CutBones[Slot].ToString(), Corners.Num(),
			*Wall->GetComponentTransform().TransformPosition(Corners[0]).ToCompactString(), *Wall->GetComponentTransform().TransformPosition(Corners[Middle]).ToCompactString(),
			*Wall->Bounds.Origin.ToCompactString(), Wall->Bounds.SphereRadius * 2.f, *Mesh->GetBoneTransform(CutBones[Slot]).TransformPosition(WoundBindPose(Skeleton, CutBones[Slot]).InverseTransformPosition(Center)).ToCompactString());
	}
	UE_LOG(LogAedir, Log, TEXT("[Layers] %s's cuts have %d walls"), *GetNameSafe(Owner), Shown);
}

void UAedirWoundComponent::KeepCutsOnPiece(AActor* Piece, FName Bone)
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Piece || CutCount == 0 || CutTexels.IsEmpty() || !Mesh || !Mesh->GetSkinnedAsset())
	{
		return;
	}
	// The piece's own copy of the cuts: the body's go on healing, or go, without it.
	UTexture2D* Data = WoundMakeCutData(CutTexels);
	const FVector At = WoundBindPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), Bone).GetLocation();
	TInlineComponentArray<UMeshComponent*> Parts(Piece);
	// The skin left round the stump is made the same way.
	for (USceneComponent* Child : Mesh->GetAttachChildren())
	{
		if (UMeshComponent* Left = Cast<UMeshComponent>(Child); Left && AedirSever::IsStumpOf(Left, Bone))
		{
			Parts.Add(Left);
		}
	}
	for (UMeshComponent* Part : Parts)
	{
		for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
		{
			UMaterialInstanceDynamic* Worn = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(Slot));
			if (!Worn || (Worn != MuscleLook && !OpenSkins.ContainsByPredicate([Worn](const FAedirOpenSkin& Skin) { return Skin.Open.Get() == Worn; })))
			{
				continue;
			}
			UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Worn->Parent, Part);
			Look->CopyParameterOverrides(Worn);
			TellCuts(Look, Data);
			Look->SetScalarParameterValue(TEXT("OnPiece"), 1.f);
			Look->SetScalarParameterValue(TEXT("SeverHides"), 0.f);
			Look->SetVectorParameterValue(TEXT("PieceAt"), FLinearColor(At.X, At.Y, At.Z, 0.f));
			Part->SetMaterial(Slot, Look);
		}
	}
}

void UAedirWoundComponent::ShowSkinOnPiece(AActor* Piece, FName Bone)
{
	const USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (!Piece || !Mesh)
	{
		return;
	}
	// The piece and the stump's copy of the skin round the joint wear the body's open skin, which hides its own skin there:
	// their copies of it do not.
	TInlineComponentArray<UMeshComponent*> Parts(Piece);
	for (USceneComponent* Child : Mesh->GetAttachChildren())
	{
		if (UMeshComponent* Left = Cast<UMeshComponent>(Child); Left && AedirSever::IsStumpOf(Left, Bone))
		{
			Parts.Add(Left);
		}
	}
	for (UMeshComponent* Part : Parts)
	{
		for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
		{
			UMaterialInstanceDynamic* Worn = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(Slot));
			if (!Worn)
			{
				continue;
			}
			if (OpenSkins.ContainsByPredicate([Worn](const FAedirOpenSkin& Skin) { return Skin.Open.Get() == Worn; }))
			{
				UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Worn->Parent, Part);
				Look->CopyParameterOverrides(Worn);
				Look->SetScalarParameterValue(TEXT("SeverHides"), 0.f);
				Part->SetMaterial(Slot, Look);
			}
			else
			{
				Worn->SetScalarParameterValue(TEXT("SeverHides"), 0.f);
			}
		}
	}
}

FAedirWoundVisual* UAedirWoundComponent::FindVisual(uint8 Id)
{
	return Visuals.FindByPredicate([Id](const FAedirWoundVisual& Visual) { return Visual.Id == Id; });
}

UDecalComponent* UAedirWoundComponent::CreateWoundDecal(USkeletalMeshComponent* Mesh, const FAedirWound& Wound, UMaterialInstanceDynamic* Material, float Radius, float Roll)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Mesh || !Material)
	{
		return nullptr;
	}

	UDecalComponent* Decal = NewObject<UDecalComponent>(Owner, NAME_None, RF_Transient);
	Owner->AddInstanceComponent(Decal);
	Decal->SetDecalMaterial(Material);
	Decal->DecalSize = FVector(WoundDecalDepth, Radius, Radius);
	Decal->RegisterComponent();
	Decal->AttachToComponent(Mesh, FAttachmentTransformRules::KeepRelativeTransform, Wound.Bone);

	const FVector LocalNormal = Wound.Normal;
	FRotator Rotation = FRotationMatrix::MakeFromX(-LocalNormal).Rotator();
	Rotation.Roll = Roll;
	Decal->SetRelativeLocationAndRotation(Wound.Offset, Rotation);

	return Decal;
}

UDecalComponent* UAedirWoundComponent::CreateRunDecal(USkeletalMeshComponent* Mesh, const FAedirWound& Wound, UMaterialInstanceDynamic* Material)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Mesh || !Material)
	{
		return nullptr;
	}
	// Laid on the skin with its top at the wound and its length the way down the skin goes as the body stands when struck.
	const FTransform Reference = WoundBoneTransform(Mesh, Wound.Bone);
	const FVector Normal = Wound.Normal.GetSafeNormal();
	FVector Down = FVector::VectorPlaneProject(Reference.InverseTransformVectorNoScale(-FVector::UpVector), Normal).GetSafeNormal();
	if (Down.IsNearlyZero())
	{
		Down = FVector::VectorPlaneProject(Reference.InverseTransformVectorNoScale(-Owner->GetActorForwardVector()), Normal).GetSafeNormal();
	}
	const float HalfLength = WoundRunHalfLengthMinCm + WoundRunHalfLengthPerSeverityCm * FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f);

	UDecalComponent* Decal = NewObject<UDecalComponent>(Owner, NAME_None, RF_Transient);
	Owner->AddInstanceComponent(Decal);
	Decal->SetDecalMaterial(Material);
	Decal->DecalSize = FVector(WoundRunDepthCm, WoundRunHalfWidthCm, HalfLength);
	Decal->SetFadeScreenSize(0.f);
	Decal->RegisterComponent();
	Decal->AttachToComponent(Mesh, FAttachmentTransformRules::KeepRelativeTransform, Wound.Bone);
	// The top of the decal's picture lies towards its own -Z: turned so that end is at the wound and the runs go down.
	Decal->SetRelativeLocationAndRotation(Wound.Offset + Down * HalfLength, FRotationMatrix::MakeFromXZ(-Normal, Down).Rotator());
	return Decal;
}

void UAedirWoundComponent::OnRep_Wounds()
{
	if (!IsDedicatedServer())
	{
		EnsureWoundVisuals();
	}
}

FVector UAedirWoundComponent::FindWoundOutward(FName Bone, const FVector& Normal, const FVector& InBlowWay, FVector& At) const
{
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	FVector Outward = Normal.GetSafeNormal();
	FBodyInstance* Body = Mesh ? Mesh->GetBodyInstance(Bone) : nullptr;
	if (Body && Body->IsValidBodyInstance())
	{
		// Where the blow was found may lie off the body (the thickness of a blade, a shape swept ahead): the skin nearest it.
		float DistanceSquared = 0.f;
		FVector Nearest;
		if (Body->GetSquaredDistanceToBody(At, DistanceSquared, Nearest) && DistanceSquared > KINDA_SMALL_NUMBER)
		{
			At = Nearest;
		}
		// Off the part's own middle, across its length.
		const FTransform Reference = Mesh->GetBoneTransform(Bone);
		const FVector Own = (At - Body->GetCOMPosition()).GetSafeNormal();
		const FVector Across = FVector::VectorPlaneProject(Own, Reference.GetUnitAxis(EAxis::X)).GetSafeNormal();
		const FVector Off = Across.IsNearlyZero() ? Own : Across;
		// A normal that points into the body (a sweep begun inside it) is not the skin's.
		if (Outward.IsNearlyZero() || FVector::DotProduct(Outward, Off) < WoundOutwardLeastDot)
		{
			Outward = Off;
		}
	}
	if (Outward.IsNearlyZero())
	{
		Outward = -InBlowWay.GetSafeNormal();
	}
	return Outward.IsNearlyZero() ? FVector::UpVector : Outward;
}

void UAedirWoundComponent::MulticastWoundSpray_Implementation(FVector Location, FVector Direction, float Severity, EAedirWoundType Type, FVector Outward, float Force, FName Bone, USceneComponent* Striker, FName StrikerBone, float BladeSpeed)
{
	AEDIR_HITCH_SCOPE("Spray");
	if (IsDedicatedServer())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (UAedirBloodSubsystem* Blood = World ? World->GetSubsystem<UAedirBloodSubsystem>() : nullptr)
	{
		Blood->SpawnSpray(Location, Direction, Severity, Type, Outward, Force, GetBodyMesh(), Bone, Striker, StrikerBone, BladeSpeed);
		if (Type != EAedirWoundType::Bruise && StrikerBone.IsNone())
		{
			Blood->BloodyWeapon(Cast<UMeshComponent>(Striker), Location, Severity);
		}
	}
}

namespace
{
	// aedir.Crush <bone> <yaw> <up> <joules> <blows>: that many blunt blows of that many joules each on one place of the
	// player's skin over the bone, on the side yaw degrees round from the front (90 the right) and up that much, as fists
	// landing there again and again would crush it, to see what they leave.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirCrush(TEXT("aedir.Crush"), TEXT("aedir.Crush <bone> <yaw> <up> <joules> <blows>: blunt blows on one place of the player's skin."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			ACharacter* Player = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
			UAedirWoundComponent* Wounds = Player ? Player->FindComponentByClass<UAedirWoundComponent>() : nullptr;
			USkeletalMeshComponent* Mesh = Player ? Player->GetMesh() : nullptr;
			const FName Bone = Args.IsValidIndex(0) ? FName(*Args[0]) : FName(TEXT("head"));
			if (!Wounds || !Mesh || Mesh->GetBoneIndex(Bone) == INDEX_NONE)
			{
				UE_LOG(LogAedir, Warning, TEXT("[Crush] no player body with a bone %s"), *Bone.ToString());
				return;
			}
			const float Yaw = Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 0.f;
			const float Up = Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 0.f;
			const float Joules = Args.IsValidIndex(3) ? FCString::Atof(*Args[3]) : 40.f;
			const int32 Blows = Args.IsValidIndex(4) ? FMath::Max(FCString::Atoi(*Args[4]), 1) : 4;
			const FVector Way = (Player->GetActorForwardVector().RotateAngleAxis(Yaw, FVector::UpVector) + FVector(0.f, 0.f, Up)).GetSafeNormal();
			const FVector Under = Mesh->GetBoneLocation(Bone);
			FHitResult Skin;
			const bool bSkin = Mesh->LineTraceComponent(Skin, Under + Way * 40.f, Under, FCollisionQueryParams(SCENE_QUERY_STAT(AedirCrushTest), false));
			const FVector At = bSkin ? FVector(Skin.ImpactPoint) : Under + Way * 8.f;
			EAedirCrush Reached = EAedirCrush::None;
			for (int32 Blow = 0; Blow < Blows; ++Blow)
			{
				Reached = FMath::Max(Reached, Wounds->AddCrush(Bone, At, Way, Joules, 0.f));
			}
			UE_LOG(LogAedir, Log, TEXT("[Crush] %d blows of %.0f J on %s at %s (%s): came as far as %d"), Blows, Joules, *Bone.ToString(), *At.ToCompactString(), bSkin ? TEXT("on the skin") : TEXT("off the bone"), static_cast<int32>(Reached));
		}));
}

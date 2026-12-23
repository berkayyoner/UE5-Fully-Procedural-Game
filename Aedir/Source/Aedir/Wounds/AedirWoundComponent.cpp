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
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "Net/UnrealNetwork.h"
#include "UObject/SoftObjectPath.h"
#include "Wounds/AedirBloodSubsystem.h"
#include "Wounds/AedirHitchLog.h"
#include "Weather/AedirWeatherManager.h"
#include "Items/AedirItemActor.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	constexpr float AedirWoundPulseSeconds = 0.8f;
	// How much more than its cutting energy a single blow needs to take off a limb that has not been hurt yet.
	// A cut counts towards taking a limb off from this share of what parts it; the limb gives once its cuts add up to this
	// share, or at once to a single blow of this share; an injured limb needs this share of it.
	constexpr float AedirSeverGoodCutShare = 0.85f;
	constexpr float AedirSeverInjuredShare = 0.7f;
	constexpr int32 AedirWoundPulseDrops = 5;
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
	TAutoConsoleVariable<int32> CVarAedirSkinBloodLog(TEXT("aedir.SkinBloodLog"), 0, TEXT("Log where each wound's blood is drawn on the skin (1)."));
	TAutoConsoleVariable<int32> CVarAedirHideWoundLayers(TEXT("aedir.HideWoundLayers"), 0, TEXT("Hide layers under the skin to see what a cut shows: 1 the bones, 2 the muscle, 3 both."));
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
	constexpr int32 WoundSkinBloodRows = WoundSkinBloodCutRow + 1;

	// The open cuts' own data (see AedirEditor/Scripts/anatomy.py): at most this many at once, three rows.
	constexpr int32 WoundCutSlots = 64;
	constexpr int32 WoundCutRows = 3;
	// An edge's way along the skin shorter than this (of 1) says nothing of how the cut runs.
	constexpr double WoundCutWayLeast = 0.3;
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
		EnsureWoundVisuals();
		UpdateWoundVisuals(DeltaTime);
		if (!ActiveWounds.IsEmpty() || SkinBlood)
		{
			UpdateSkinBlood();
			UpdateOpenCuts();
		}
	}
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
		return FMath::Lerp(20.f, 80.f, Alpha);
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

float UAedirWoundComponent::ComputeBleedRate(EAedirWoundType Type, float Severity, float AgeSeconds)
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

	const FVector2D& SplitRate = GetDefault<UAedirWoundComponent>()->SplitBleedPerSecondMinMax;
	const float BaseRate = Type == EAedirWoundType::Split ? FMath::Lerp(static_cast<float>(SplitRate.X), static_cast<float>(SplitRate.Y), FMath::Clamp(Severity, 0.f, 1.f))
		: (Type == EAedirWoundType::Puncture ? 1.1f : 0.8f) * FMath::Clamp(Severity, 0.f, 1.f);
	return BaseRate * (1.f - Age / ClotSeconds);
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
	FAedirBluntWear* Worn = bFace && !Spot->bSplit ? BluntWear.Find(ResolvedBone) : nullptr;
	if (Worn && Worn->Joules >= FMath::Max(FaceSplitWearJoules, Worn->SplitAt + FaceSplitStepJoules))
	{
		const float Severity = FMath::Lerp(static_cast<float>(SplitSeverityMinMax.X), static_cast<float>(SplitSeverityMinMax.Y),
			FMath::Clamp(FMath::GetRangePct(FaceSplitWearJoules, FMath::Max(BluntDarkestJoules * 2.f, FaceSplitWearJoules + 1.f), Worn->Joules), 0.f, 1.f));
		UE_LOG(LogAedir, Log, TEXT("[Crush] %s's %s: the skin of the face bursts open, worn %.0f J by the blows on it (splits at %.0f, again %.0f more), split %.2f bad"),
			*GetNameSafe(GetOwner()), *ResolvedBone.ToString(), Worn->Joules, FaceSplitWearJoules, FaceSplitStepJoules, Severity);
		Worn->SplitAt = Worn->Joules;
		Spot->bSplit = true;
		OpenWound(ResolvedBone, WorldLocation, WorldNormal, EAedirWoundType::Split, Severity, false, WorldNormal, CrushSameSpotCm);
	}
	else if (Spot->bSplit || (Spot->Joules >= SplitJoules && Spot->Blows >= FMath::RoundToInt(CrushSplitJoulesBlows.Y)))
	{
		const float Worse = FMath::GetRangePct(SplitJoules, FMath::Max(static_cast<float>(CrushBoneJoulesBlows.X), SplitJoules + 1.f), Spot->Joules);
		const float Severity = FMath::Lerp(static_cast<float>(SplitSeverityMinMax.X), static_cast<float>(SplitSeverityMinMax.Y), FMath::Clamp(Worse, 0.f, 1.f));
		UE_LOG(LogAedir, Log, TEXT("[Crush] %s's %s: the skin %s under %d blows, %.0f J together, split %.2f bad"), *GetNameSafe(GetOwner()), *ResolvedBone.ToString(),
			Spot->bSplit ? TEXT("tears further") : TEXT("bursts open"), Spot->Blows, Spot->Joules, Severity);
		Spot->bSplit = true;
		OpenWound(ResolvedBone, Reference.TransformPosition(Spot->Offset), WorldNormal, EAedirWoundType::Split, Severity, false, WorldNormal, CrushSameSpotCm);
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
	SprayShareNow = SliceSprayShare;
	OpenWound(WoundResolveBone(Mesh, Bone), WorldLocation, WorldNormal, EAedirWoundType::Cut, FMath::Clamp(Severity, 0.f, 1.f), false, SprayDirection, SliceMergeCm);
	SprayShareNow = 1.f;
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
	if (Type == EAedirWoundType::Bruise)
	{
		float Contact = BruiseBodyRadiusCm;
		if (USceneComponent* Striker = SprayStriker.Get())
		{
			UPrimitiveComponent* Weapon = Cast<UPrimitiveComponent>(Striker);
			if (Striker->IsA<USkeletalMeshComponent>() && !SprayStrikerBone.IsNone())
			{
				Contact = BruiseFistRadiusCm;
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
	const float Merge = Type == EAedirWoundType::Bruise ? BruiseSameSpotShare * static_cast<float>(BruiseMm) * 0.1f / Scale : MergeCm > 0.f ? MergeCm : WoundMergeDistance;
	// On the face, a wound at one eye merges only with one at the same eye, and one at neither with one at neither: the
	// eyes lie nearer each other than wounds merge.
	const bool bFace = WoundIsFace(ResolvedBone);
	const int32 Eye = bFace ? UAedirEyeComponent::FindEyeAt(GetOwner(), WorldLocation) : INDEX_NONE;
	FAedirWound* Existing = ActiveWounds.FindByPredicate([&](const FAedirWound& Wound)
	{
		return Wound.Bone == ResolvedBone && Wound.Type == Type && FVector::Dist(Wound.Offset, LocalOffset) <= (Type == EAedirWoundType::Bruise ? FMath::Max(Merge, BruiseSameSpotShare * Wound.BruiseMm * 0.1f / Scale) : Merge)
			&& (!bFace || UAedirEyeComponent::FindEyeAt(GetOwner(), Reference.TransformPosition(Wound.Offset)) == Eye);
	});

	const bool bMerged = Existing != nullptr;
	if (Existing)
	{
		Existing->Severity255 = bAdd ? static_cast<uint8>(FMath::Min(255, static_cast<int32>(Existing->Severity255) + static_cast<int32>(AddedSeverity255))) : FMath::Max(Existing->Severity255, AddedSeverity255);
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
			Stats->LoseBlood(FMath::Clamp(Severity, 0.f, 1.f) * WoundBloodAtOnce);
		}
	}

	OnWounded.Broadcast(Type, ResolvedBone, Severity);
	// It flies on the way the blow went, a little off the skin where it opened: a blow from the right throws it to the
	// left. When that way goes into the body, it comes out of the skin on the far side of it.
	FVector At = WorldLocation;
	FVector Outward = FindWoundOutward(ResolvedBone, WorldNormal, Direction, At);
	const FVector Spray = (Direction * WoundSprayBlowShare + Outward * (1.f - WoundSprayBlowShare)).GetSafeNormal();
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
	MulticastWoundSpray(At, Spray, Severity, Type, Outward, FMath::Lerp(WoundSpraySlowShare, 1.f, SprayForce) * SprayShareNow, ResolvedBone, SprayStriker.Get(), SprayStrikerBone);
	SprayForce = 1.f;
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
		if (AActor* Piece = AedirSever::CutLimb(Body, Bone, PlanePoint, PlaneNormal, Push, BoneProudCm, &Zone))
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
	const float Total = GetTotalBleedRate() + SeverBleedPerSecond;
	if (Total <= 0.f)
	{
		return;
	}

	// A heart still beating throws it out in beats from each parted limb.
	PulseTimer -= DeltaTime;
	if (!bDead && PulseTimer <= 0.f && !SeveredBones.IsEmpty())
	{
		PulseTimer = AedirWoundPulseSeconds;
		for (const FName& Bone : SeveredBones)
		{
			const FName Parent = Character->GetMesh()->GetParentBone(Bone);
			const FVector From = Character->GetMesh()->GetBoneLocation(Bone);
			const FVector Out = (From - Character->GetMesh()->GetBoneLocation(Parent)).GetSafeNormal();
			for (int32 Drop = 0; Drop < AedirWoundPulseDrops; ++Drop)
			{
				Blood->SpawnDrop(From, Out * FMath::FRandRange(110.f, 260.f) + FMath::VRand() * 35.f);
			}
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
		Total += ComputeBleedRate(Wound.Type, Wound.GetSeverity(), static_cast<float>(Now - Wound.StartServerTime));
	}

	return Total;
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
		const float Rate = ComputeBleedRate(Wound.Type, Severity, Age);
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
		const float Radius = WoundDecalRadius(Wound.Type, Severity, Wound.BruiseMm, CutBloodRadiusMinMaxCm, PunctureBloodRadiusCm) * ClothStainRadiusShare;
		for (AAedirItemActor* Item : Worn)
		{
			if (Item && Item->TakesBlood() && WoundCovered(Mesh, Item, WoundResolveBone(Mesh, Wound.Bone)))
			{
				const FAedirBloodStain* Had = Item->Stains.FindByPredicate([&Wound](const FAedirBloodStain& S) { return S.WoundId == Wound.Id; });
				const float Grown = (Had ? Had->Amount : 0.f) + Step * (0.15f + Rate);
				Item->SoakBlood(Where, Radius, FMath::Min(Grown, FMath::Max(Severity, 0.25f) * ClothSoakShare), Wound.Id, WorldNow);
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

		const float Rate = ComputeBleedRate(Wound.Type, Severity, Age);
		// The run creeps further down while the wound bleeds, quicker the more it bleeds, and dries once it has stopped.
		if (Wound.Type != EAedirWoundType::Bruise)
		{
			// The cut itself lets out a little at once, more the worse it is; bleeding carries it on from there.
			const float Opened = WoundRunOpenShare + WoundRunOpenPerSeverity * FMath::Clamp(Severity, 0.f, 1.f);
			float Shed = FMath::Max(Opened - Visual->RunLength, 0.f);
			Visual->RunLength = FMath::Max(Visual->RunLength, Opened);
			if (Rate > 0.f)
			{
				Shed += DeltaTime * (WoundRunShareBase + Rate * WoundRunSharePerBleed);
				Visual->RunLength = FMath::Min(Visual->RunLength + DeltaTime * (WoundRunShareBase + Rate * WoundRunSharePerBleed), 1.f);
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
		if (Rate <= 0.f || Wound.Type == EAedirWoundType::Bruise || !Blood)
		{
			continue;
		}

		Visual->DripTimer -= DeltaTime;
		if (Visual->DripTimer > 0.f)
		{
			continue;
		}

		const float IntervalSeconds = static_cast<float>(Visual->Random.FRandRange(WoundDripMinInterval, WoundDripMaxInterval));
		Visual->DripTimer = IntervalSeconds / FMath::Clamp(Rate, WoundDripMinRate, WoundDripMaxRate);

		const FTransform Reference = WoundBoneTransform(Mesh, Wound.Bone);
		const FVector Location = Reference.TransformPosition(Wound.Offset);
		const FVector Velocity = FVector(0.f, 0.f, WoundDripGravityVelocity) + Owner->GetVelocity() * WoundDripCarryScale;
		Blood->SpawnDrop(Location, Velocity);
	}
}

void UAedirWoundComponent::UpdateBloodStreams(FAedirWoundVisual& Visual, const FAedirWound& Wound, float Shed, float DeltaTime)
{
	USkeletalMeshComponent* Mesh = GetBodyMesh();
	if (Shed <= 0.f || !Mesh || !Mesh->GetSkinnedAsset())
	{
		return;
	}
	// The way down the skin at the wound as the body lies now, put into the bind pose: the world's down brought into the
	// bone, the bone as it stands in the bind pose, and what of it goes into the skin taken off.
	const FName Bone = WoundResolveBone(Mesh, Wound.Bone);
	const FTransform Bind = WoundBindPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), Bone);
	const FVector Normal = Bind.TransformVectorNoScale(Wound.Normal).GetSafeNormal();
	const FVector Down = Bind.TransformVectorNoScale(WoundBoneTransform(Mesh, Wound.Bone).InverseTransformVectorNoScale(-FVector::UpVector));
	const FVector Slope = FVector::VectorPlaneProject(Down, Normal);
	if (Slope.Size() < BloodStreamLeastSlope)
	{
		return;
	}
	const FVector3f Way(Slope.GetSafeNormal());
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
			UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Wounds] blood from the wound on %s runs a new way (turned %.0f degrees), %d streams"), *Wound.Bone.ToString(), Turned, Visual.Streams.Num());
		}
		Running = &Visual.Streams[Visual.RunningStream];
	}
	Visual.NewWaySeconds = 0.f;
	Visual.NewWayShed = 0.f;
	Running->W = FMath::Min(Running->W + Shed, 1.f);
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
			// The runs creep down as the wound bleeds, each as far as the old laid-on run went, the way the skin went down
			// while it ran; the longest tells the material how far from the wound to look for them.
			const float FullRunCm = 2.f * (WoundRunHalfLengthMinCm + WoundRunHalfLengthPerSeverityCm * FMath::Clamp(Severity, 0.f, 1.f));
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
				Texels[(WoundSkinBloodStreamRow + 1 + Stream) * WoundSkinBloodSlots + Slot] = FLinearColor(Flow.X, Flow.Y, Flow.Z, Flow.W * FullRunCm);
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
				if (ComputeBleedRate(Wound.Type, Severity, Age) > 0.f)
				{
					Look = FMath::Min(Look, BloodBleedingDryShare);
				}
			}
			// Washed off, the blood round it is gone, as much as was washed.
			Left = bBruise ? Left : 1.f - static_cast<float>(Wound.Washed255) / 255.f;
			const float Strength = bBruise ? FMath::Lerp(static_cast<float>(BruiseStrengthMinMax.X), static_cast<float>(BruiseStrengthMinMax.Y), FMath::Clamp(Severity, 0.f, 1.f)) * BruiseOpacityScale * Left : FMath::Max(Severity, 0.2f) * Left;
			How = FLinearColor(Strength, Look, bBruise ? -1.f : RunCm, static_cast<float>(Wound.Id % 17));
			UE_CLOG(CVarAedirSkinBloodLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Wounds] skin blood %d on %s at %s (moved %.1f cm onto the skin), radius %.1f, run %.1f cm, strength %.2f, look %.2f"), Slot, *Wound.Bone.ToString(), *Point.ToCompactString(), Lift, Where.A, RunCm, Strength, Look);
		}
		Texels[Slot] = Where;
		Texels[WoundSkinBloodSlots + Slot] = How;
	}
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, WoundSkinBloodSlots, WoundSkinBloodRows);
	SkinBloodData->UpdateTextureRegions(0, 1, Region, WoundSkinBloodSlots * sizeof(FLinearColor), sizeof(FLinearColor), reinterpret_cast<uint8*>(Texels),
		[](uint8* Data, const FUpdateTextureRegion2D* Regions)
		{
			delete[] reinterpret_cast<FLinearColor*>(Data);
			delete Regions;
		});
	SkinBlood->SetScalarParameterValue(TEXT("Count"), static_cast<float>(Count));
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
		Look->SetScalarParameterValue(TEXT("CutLight"), FMath::Lerp(CutInsideLightMinMax.X, CutInsideLightMinMax.Y, AAedirWeatherManager::GetDaylight(GetWorld())));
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
		++Count;
	}
	// Layers hidden to look into a cut (aedir.HideWoundLayers).
	if (const int32 Hide = CVarAedirHideWoundLayers.GetValueOnGameThread(); Hide != 0 && !OpenSkins.IsEmpty())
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
	if (Count == CutCount && (Count == 0 || Texels == CutTexels))
	{
		return;
	}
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

FVector UAedirWoundComponent::FindWoundOutward(FName Bone, const FVector& Normal, const FVector& BlowWay, FVector& At) const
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
		Outward = -BlowWay.GetSafeNormal();
	}
	return Outward.IsNearlyZero() ? FVector::UpVector : Outward;
}

void UAedirWoundComponent::MulticastWoundSpray_Implementation(FVector Location, FVector Direction, float Severity, EAedirWoundType Type, FVector Outward, float Force, FName Bone, USceneComponent* Striker, FName StrikerBone)
{
	AEDIR_HITCH_SCOPE("Spray");
	if (IsDedicatedServer())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (UAedirBloodSubsystem* Blood = World ? World->GetSubsystem<UAedirBloodSubsystem>() : nullptr)
	{
		Blood->SpawnSpray(Location, Direction, Severity, Type, Outward, Force, GetBodyMesh(), Bone, Striker, StrikerBone);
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

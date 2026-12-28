#include "Items/AedirClothCutComponent.h"

#include "Aedir.h"
#include "AnimationRuntime.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "TimerManager.h"
#include "Wounds/AedirWoundComponent.h"

static TAutoConsoleVariable<int32> CVarAedirClothCutLog(TEXT("aedir.ClothCutLog"), 0, TEXT("Logs every cut a blade leaves in clothes: the piece, how long the slit is against the wound under it, and where."));

// For measuring a cut against the wound under it: aedir.ClothCutView 1 draws the openings in everybody's clothes green
// (the cloth kept whole), 2 hides the clothes worn so the wounds show, 0 is the game's own look.
static FAutoConsoleCommandWithWorldAndArgs CAedirClothCutView(TEXT("aedir.ClothCutView"), TEXT("Clothes' cuts: 0 as in the game, 1 the openings drawn green, 2 the clothes hidden."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const int32 Mode = Args.IsValidIndex(0) ? FCString::Atoi(*Args[0]) : 0;
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			TArray<USkeletalMeshComponent*> Clothes;
			if (It->Braies)
			{
				Clothes.Add(It->Braies);
			}
			for (const AAedirItemActor* Item : It->Interaction ? It->Interaction->GetWornItemsCopy() : TArray<AAedirItemActor*>())
			{
				TArray<USkeletalMeshComponent*> Meshes;
				if (Item && Item->TakesBlood())
				{
					Item->GetComponents<USkeletalMeshComponent>(Meshes);
				}
				Clothes.Append(Meshes);
			}
			for (USkeletalMeshComponent* Cloth : Clothes)
			{
				Cloth->SetHiddenInGame(Mode == 2);
				for (int32 Slot = 0; Slot < Cloth->GetNumMaterials(); ++Slot)
				{
					if (UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(Cloth->GetMaterial(Slot)); Look && AedirClothMarks::Draws(Look))
					{
						Look->SetScalarParameterValue(TEXT("CutDebug"), Mode == 1 ? 1.f : 0.f);
					}
				}
			}
		}
		UE_LOG(LogAedir, Display, TEXT("[ClothCut] view %d"), Mode);
	}));

// For finding what is drawn through an opening: aedir.ClothCutProbe shadow <0|1> lets the worn clothes cast shadows or
// not; rt <0|1> keeps them in the ray traced scene or not; hide <item id> <0|1> hides one kind of worn piece.
static FAutoConsoleCommandWithWorldAndArgs CAedirClothCutProbe(TEXT("aedir.ClothCutProbe"), TEXT("shadow <0|1> | rt <0|1> | hide <item id> <0|1>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString What = Args.IsValidIndex(0) ? Args[0] : FString();
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			for (const AAedirItemActor* Item : It->Interaction ? It->Interaction->GetWornItemsCopy() : TArray<AAedirItemActor*>())
			{
				const AAedirCatalogItem* Catalog = Cast<AAedirCatalogItem>(Item);
				TArray<USkeletalMeshComponent*> Meshes;
				if (Catalog && Catalog->TakesBlood())
				{
					Catalog->GetComponents<USkeletalMeshComponent>(Meshes);
				}
				for (USkeletalMeshComponent* Cloth : Meshes)
				{
					if (What == TEXT("shadow"))
					{
						Cloth->SetCastShadow(Args.IsValidIndex(1) && FCString::Atoi(*Args[1]) != 0);
					}
					else if (What == TEXT("rt"))
					{
						Cloth->SetVisibleInRayTracing(Args.IsValidIndex(1) && FCString::Atoi(*Args[1]) != 0);
					}
					else if (What == TEXT("hide") && Args.IsValidIndex(1) && Catalog->CatalogId == FName(*Args[1]))
					{
						Cloth->SetHiddenInGame(Args.IsValidIndex(2) && FCString::Atoi(*Args[2]) != 0);
					}
				}
			}
		}
		UE_LOG(LogAedir, Display, TEXT("[ClothCut] probe %s"), *FString::Join(Args, TEXT(" ")));
	}));

// For tests: aedir.ClothCutStab <bone> [joules=300] [from yaw=0]: a point driven into the player's own body there from
// that side (0 the front), as a thrust lands it, so the hole it leaves in the clothes can be seen (HitMe cuts or bruises).
static FAutoConsoleCommandWithWorldAndArgs CAedirClothCutStab(TEXT("aedir.ClothCutStab"), TEXT("A thrust into the player's body: <bone> [joules] [from yaw]."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		AAedirCreature* Player = Controller ? Cast<AAedirCreature>(Controller->GetPawn()) : nullptr;
		if (!Player || !Player->Wounds || !Player->GetMesh())
		{
			return;
		}
		const FName Bone = Args.IsValidIndex(0) ? FName(*Args[0]) : FName(TEXT("spine_03"));
		const float Joules = Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 300.f;
		const FVector From = FRotator(0.f, Player->GetActorRotation().Yaw + (Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 0.f), 0.f).Vector();
		const FVector At = Player->GetMesh()->GetBoneLocation(Bone) + From * 10.f;
		const bool bWounded = Player->Wounds->AddWound(Bone, At, From, EAedirDamageType::Pierce, Joules, 0.f, -From * 200.f, FMath::Sqrt(2.f * Joules / 2.f) * 100.f);
		UE_LOG(LogAedir, Display, TEXT("[ClothCut] stab on %s, %.0f J: %s"), *Bone.ToString(), Joules, bWounded ? TEXT("wounded") : TEXT("no wound"));
	}));

namespace
{
	// The braies cover the hips and the thighs.
	const FName ClothCutBraiesBones[] = { TEXT("pelvis"), TEXT("thigh_l"), TEXT("thigh_r") };

	// A game day passes in 72 real minutes; blood on the braies dries over this many game hours, and creeps down this far.
	constexpr float ClothCutGameHourSeconds = 72.f * 60.f / 24.f;
	constexpr float ClothCutBraiesDryHours = 6.f;
	constexpr float ClothCutBraiesRunCm = 3.f;

	// A point's hole in the skin is this many times as long as it is wide, as the wound component draws it.
	constexpr float ClothCutStabLongShare = 1.6f;
}

UAedirClothCutComponent::UAedirClothCutComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UAedirClothCutComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UAedirClothCutComponent, BraiesCuts);
	DOREPLIFETIME(UAedirClothCutComponent, BraiesStains);
}

void UAedirClothCutComponent::BeginPlay()
{
	Super::BeginPlay();
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (Creature && Creature->HasAuthority() && Creature->Wounds)
	{
		Creature->Wounds->OnWounded.AddDynamic(this, &UAedirClothCutComponent::HandleWounded);
		Creature->Wounds->OnSevered.AddDynamic(this, &UAedirClothCutComponent::HandleSevered);
	}
}

bool UAedirClothCutComponent::Covers(const TArray<FName>& Bones, FName Bone) const
{
	// The bone itself or one of the two above it, as the blood soaks into what covers it.
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const USkinnedAsset* Asset = Creature && Creature->GetMesh() ? Creature->GetMesh()->GetSkinnedAsset() : nullptr;
	if (!Asset)
	{
		return false;
	}
	const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
	int32 Index = Skeleton.FindBoneIndex(Bone);
	for (int32 Up = 0; Up < 3 && Index != INDEX_NONE; ++Up, Index = Skeleton.GetParentIndex(Index))
	{
		if (Bones.Contains(Skeleton.GetBoneName(Index)))
		{
			return true;
		}
	}
	return false;
}

bool UAedirClothCutComponent::LiesOver(const USkinnedMeshComponent* Cloth, const FAedirClothCut& Cut) const
{
	const USkinnedAsset* Asset = Cloth ? Cloth->GetSkinnedAsset() : nullptr;
	const FSkeletalMeshRenderData* Render = Asset ? Asset->GetResourceForRendering() : nullptr;
	if (!Render || Render->LODRenderData.IsEmpty())
	{
		return true;
	}
	const FPositionVertexBuffer& Positions = Render->LODRenderData[0].StaticVertexBuffers.PositionVertexBuffer;
	// Without the model's points kept on this side (a cooked build may drop them), the bone alone says.
	if (!Positions.GetVertexData() || Positions.GetNumVertices() == 0)
	{
		return true;
	}
	const FVector3f Where(FVector(Cut.Where));
	const FVector3f Out(FVector(Cut.Normal));
	const float Side2 = FMath::Square(OverSideCm + Cut.HalfWidthCm);
	for (uint32 Index = 0; Index < Positions.GetNumVertices(); ++Index)
	{
		const FVector3f Off = Positions.VertexPosition(Index) - Where;
		const float Along = FVector3f::DotProduct(Off, Out);
		if (Along > -OverBackCm && Along < OverReachCm && (Off - Out * Along).SizeSquared() < Side2)
		{
			return true;
		}
	}
	return false;
}

bool UAedirClothCutComponent::MakeCut(const FAedirWound& Wound, FAedirClothCut& Cut) const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	const USkinnedAsset* Asset = Body ? Body->GetSkinnedAsset() : nullptr;
	const UAedirWoundComponent* Wounds = Creature ? Creature->Wounds.Get() : nullptr;
	if (!Asset || !Wounds || (Wound.Type != EAedirWoundType::Cut && Wound.Type != EAedirWoundType::Puncture))
	{
		return false;
	}
	const int32 Index = Asset->GetRefSkeleton().FindBoneIndex(Wound.Bone);
	if (Index == INDEX_NONE)
	{
		return false;
	}
	// The wound in the bind pose, the frame the clothes are drawn in.
	const FTransform Bind = FAnimationRuntime::GetComponentSpaceTransformRefPose(Asset->GetRefSkeleton(), Index);
	const FVector Normal = Bind.TransformVectorNoScale(Wound.Normal).GetSafeNormal();
	FVector Along = FVector::VectorPlaneProject(Bind.TransformVectorNoScale(Wound.Along), Normal).GetSafeNormal();
	if (Along.IsNearlyZero())
	{
		Along = FVector::CrossProduct(Normal, FVector::UpVector).GetSafeNormal();
	}
	const float Severity = Wound.GetSeverity();
	Cut.Where = Bind.TransformPosition(Wound.Offset);
	Cut.Normal = Normal;
	Cut.Along = Along;
	Cut.bStab = Wound.Type == EAedirWoundType::Puncture;
	// As long as the wound's opening in the skin, as the wound component draws it.
	if (Cut.bStab)
	{
		// The skin's hole is 1.6 times as long as it is wide.
		Cut.HalfLengthCm = FMath::Lerp(static_cast<float>(Wounds->StabHalfWidthMinMaxCm.X), static_cast<float>(Wounds->StabHalfWidthMinMaxCm.Y), Severity) * ClothCutStabLongShare * StabHoleShare;
		Cut.HalfWidthCm = Cut.HalfLengthCm;
	}
	else
	{
		Cut.HalfLengthCm = FMath::Lerp(static_cast<float>(Wounds->CutHalfLengthMinMaxCm.X), static_cast<float>(Wounds->CutHalfLengthMinMaxCm.Y), Severity) * CutLengthShare;
		Cut.HalfWidthCm = FMath::Max3(FMath::Lerp(static_cast<float>(Wounds->CutHalfWidthMinMaxCm.X), static_cast<float>(Wounds->CutHalfWidthMinMaxCm.Y), Severity) * CutWidthShare,
			Cut.HalfLengthCm * CutGapeOfLength, CutHalfWidthMinCm);
	}
	Cut.WoundId = Wound.Id;
	Cut.Seed = static_cast<uint8>((static_cast<int32>(Wound.Id) * 53 + 17) & 255);
	return true;
}

void UAedirClothCutComponent::HandleWounded(EAedirWoundType Type, FName Bone, float Severity)
{
	AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (!Creature || !Creature->Wounds || (Type != EAedirWoundType::Cut && Type != EAedirWoundType::Puncture))
	{
		return;
	}
	const TArray<AAedirItemActor*> Worn = Creature->Interaction ? Creature->Interaction->GetWornItemsCopy() : TArray<AAedirItemActor*>();
	const bool bBraies = Creature->Braies && Creature->Braies->IsVisible();
	bool bBraiesCut = false;
	for (const FAedirWound& Wound : Creature->Wounds->ActiveWounds)
	{
		// Only a wound that is new or made worse since its cut was last made.
		const TPair<uint8, float>* Had = Seen.Find(Wound.Id);
		if (Had && Had->Key == Wound.Severity255 && Had->Value == Wound.StartServerTime)
		{
			continue;
		}
		FAedirClothCut Cut;
		if (!MakeCut(Wound, Cut))
		{
			continue;
		}
		UE_CLOG(CVarAedirClothCutLog.GetValueOnGameThread() != 0 && Worn.IsEmpty(), LogAedir, Display, TEXT("[ClothCut] %s wears nothing over the %s on %s"),
			*Creature->GetName(), Cut.bStab ? TEXT("stab") : TEXT("cut"), *Wound.Bone.ToString());
		Seen.Add(Wound.Id, TPair<uint8, float>(Wound.Severity255, Wound.StartServerTime));
		for (AAedirItemActor* Item : Worn)
		{
			if (!Item || !Item->TakesBlood())
			{
				continue;
			}
			if (!Covers(Item->ArmorBones, Wound.Bone))
			{
				UE_CLOG(CVarAedirClothCutLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothCut] %s's %s does not cover %s"),
					*Creature->GetName(), Cast<AAedirCatalogItem>(Item) ? *Cast<AAedirCatalogItem>(Item)->CatalogId.ToString() : *Item->GetName(), *Wound.Bone.ToString());
				continue;
			}
			if (!LiesOver(Item->FindComponentByClass<USkeletalMeshComponent>(), Cut))
			{
				UE_CLOG(CVarAedirClothCutLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothCut] %s's %s does not lie over the %s on %s"),
					*Creature->GetName(), Cast<AAedirCatalogItem>(Item) ? *Cast<AAedirCatalogItem>(Item)->CatalogId.ToString() : *Item->GetName(), Cut.bStab ? TEXT("stab") : TEXT("cut"), *Wound.Bone.ToString());
				continue;
			}
			Item->CutCloth(Cut);
			const AAedirCatalogItem* Catalog = Cast<AAedirCatalogItem>(Item);
			UE_CLOG(CVarAedirClothCutLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothCut] %s's %s: %s %.1f cm long over a %s of %.1f cm on %s at %s"),
				*Creature->GetName(), Catalog ? *Catalog->CatalogId.ToString() : *Item->GetName(), Cut.bStab ? TEXT("hole") : TEXT("slit"), 2.f * Cut.HalfLengthCm, Cut.bStab ? TEXT("stab") : TEXT("cut"),
				2.f * Cut.HalfLengthCm / (Cut.bStab ? StabHoleShare : CutLengthShare), *Wound.Bone.ToString(), *FVector(Cut.Where).ToCompactString());
		}
		if (bBraies && Covers(TArray<FName>(ClothCutBraiesBones, UE_ARRAY_COUNT(ClothCutBraiesBones)), Wound.Bone) && LiesOver(Creature->Braies, Cut))
		{
			FAedirClothCut* Same = BraiesCuts.FindByPredicate([&Cut](const FAedirClothCut& C) { return C.WoundId == Cut.WoundId && C.bStab == Cut.bStab; });
			if (Same)
			{
				Same->HalfLengthCm = FMath::Max(Same->HalfLengthCm, Cut.HalfLengthCm);
				Same->HalfWidthCm = FMath::Max(Same->HalfWidthCm, Cut.HalfWidthCm);
			}
			else
			{
				if (BraiesCuts.Num() >= AedirClothMarks::CutSlots)
				{
					BraiesCuts.RemoveAt(0);
				}
				BraiesCuts.Add(Cut);
			}
			// The blood of the wound soaks the linen round the slit.
			FAedirBloodStain* Stain = BraiesStains.FindByPredicate([&Cut](const FAedirBloodStain& S) { return S.WoundId == Cut.WoundId; });
			if (!Stain)
			{
				if (BraiesStains.Num() >= AedirClothMarks::Slots)
				{
					BraiesStains.RemoveAt(0);
				}
				Stain = &BraiesStains.AddDefaulted_GetRef();
				Stain->Where = Cut.Where;
				Stain->WoundId = Cut.WoundId;
				Stain->Seed = Cut.Seed & 15;
			}
			Stain->Radius = FMath::Max(Stain->Radius, Cut.HalfLengthCm * BraiesStainShare);
			Stain->Amount = FMath::Clamp(FMath::Max(Stain->Amount, FMath::Max(Wound.GetSeverity(), 0.25f) * BraiesSoakShare), 0.f, 1.f);
			Stain->ShedTime = GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds()) : 0.f;
			bBraiesCut = true;
			UE_CLOG(CVarAedirClothCutLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothCut] %s's braies: %s %.1f cm long on %s"),
				*Creature->GetName(), Cut.bStab ? TEXT("hole") : TEXT("slit"), 2.f * Cut.HalfLengthCm, *Wound.Bone.ToString());
		}
	}
	if (bBraiesCut)
	{
		DrawBraies();
	}
}

void UAedirClothCutComponent::RingCuts(const USkinnedMeshComponent* Cloth, const FVector& Where, const FVector& Out, TArray<FAedirClothCut>& Cuts) const
{
	const USkinnedAsset* Asset = Cloth ? Cloth->GetSkinnedAsset() : nullptr;
	const FSkeletalMeshRenderData* Render = Asset ? Asset->GetResourceForRendering() : nullptr;
	if (!Render || Render->LODRenderData.IsEmpty())
	{
		return;
	}
	const FPositionVertexBuffer& Positions = Render->LODRenderData[0].StaticVertexBuffers.PositionVertexBuffer;
	if (!Positions.GetVertexData() || Positions.GetNumVertices() == 0)
	{
		return;
	}
	// Round the line by sectors: how far out the cloth lies in each where it crosses the line.
	const int32 Count = FMath::Clamp(SeverRingCuts, 3, 16);
	FVector U, V;
	Out.FindBestAxisVectors(U, V);
	TArray<float> Far;
	TArray<int32> Many;
	Far.Init(0.f, Count);
	Many.Init(0, Count);
	for (uint32 Index = 0; Index < Positions.GetNumVertices(); ++Index)
	{
		const FVector Off = FVector(Positions.VertexPosition(Index)) - Where;
		const double Along = FVector::DotProduct(Off, Out);
		const FVector Round = Off - Out * Along;
		const double Radius = Round.Size();
		if (FMath::Abs(Along) > SeverRingBandCm || Radius > SeverRingMostCm || Radius < KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const double Angle = FMath::Atan2(FVector::DotProduct(Round, V), FVector::DotProduct(Round, U));
		const int32 Sector = FMath::Clamp(FMath::FloorToInt32((Angle + UE_DOUBLE_PI) / UE_DOUBLE_TWO_PI * Count), 0, Count - 1);
		Far[Sector] += static_cast<float>(Radius);
		++Many[Sector];
	}
	for (int32 Sector = 0; Sector < Count; ++Sector)
	{
		if (Many[Sector] == 0)
		{
			continue;
		}
		const double Angle = (Sector + 0.5) / Count * UE_DOUBLE_TWO_PI - UE_DOUBLE_PI;
		const FVector Way = U * FMath::Cos(Angle) + V * FMath::Sin(Angle);
		const float Radius = Far[Sector] / static_cast<float>(Many[Sector]);
		FAedirClothCut& Cut = Cuts.AddDefaulted_GetRef();
		Cut.Where = Where + Way * Radius;
		Cut.Normal = Way;
		Cut.Along = FVector::CrossProduct(Out, Way).GetSafeNormal();
		Cut.HalfLengthCm = Radius * static_cast<float>(UE_DOUBLE_PI) / static_cast<float>(Count) * SeverRingOverlap;
		Cut.HalfWidthCm = SeverCutHalfWidthCm;
		Cut.Seed = static_cast<uint8>((Sector * 37 + 11) & 255);
	}
}

void UAedirClothCutComponent::HandleSevered(FName Bone, FVector PlanePoint, FVector PlaneNormal)
{
	AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const USkeletalMeshComponent* Body = Creature ? Creature->GetMesh() : nullptr;
	const USkinnedAsset* Asset = Body ? Body->GetSkinnedAsset() : nullptr;
	const int32 Index = Asset ? Asset->GetRefSkeleton().FindBoneIndex(Bone) : INDEX_NONE;
	if (Index == INDEX_NONE)
	{
		return;
	}
	// The cut line in the bind pose, the frame the clothes are drawn in.
	const FTransform Now = Body->GetBoneTransform(Index);
	const FTransform Bind = FAnimationRuntime::GetComponentSpaceTransformRefPose(Asset->GetRefSkeleton(), Index);
	const FVector Where = Bind.TransformPosition(Now.InverseTransformPosition(PlanePoint));
	const FVector Out = Bind.TransformVectorNoScale(Now.InverseTransformVectorNoScale(PlaneNormal)).GetSafeNormal();
	if (Out.IsNearlyZero())
	{
		return;
	}
	const TArray<AAedirItemActor*> Worn = Creature->Interaction ? Creature->Interaction->GetWornItemsCopy() : TArray<AAedirItemActor*>();
	for (AAedirItemActor* Item : Worn)
	{
		if (!Item || !Item->TakesBlood() || !Covers(Item->ArmorBones, Bone))
		{
			continue;
		}
		TArray<FAedirClothCut> Cuts;
		RingCuts(Item->FindComponentByClass<USkeletalMeshComponent>(), Where, Out, Cuts);
		for (const FAedirClothCut& Cut : Cuts)
		{
			Item->CutCloth(Cut);
		}
		const AAedirCatalogItem* Catalog = Cast<AAedirCatalogItem>(Item);
		UE_CLOG(CVarAedirClothCutLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothCut] %s's %s cut through where %s came off: %d slits round it, %.1f cm round"),
			*Creature->GetName(), Catalog ? *Catalog->CatalogId.ToString() : *Item->GetName(), *Bone.ToString(), Cuts.Num(),
			Cuts.IsEmpty() ? 0.f : 2.f * static_cast<float>(UE_DOUBLE_PI) * FVector::Dist(FVector(Cuts[0].Where), Where));
	}
	if (Creature->Braies && Creature->Braies->IsVisible() && Covers(TArray<FName>(ClothCutBraiesBones, UE_ARRAY_COUNT(ClothCutBraiesBones)), Bone))
	{
		TArray<FAedirClothCut> Cuts;
		RingCuts(Creature->Braies, Where, Out, Cuts);
		for (const FAedirClothCut& Cut : Cuts)
		{
			if (BraiesCuts.Num() >= AedirClothMarks::CutSlots)
			{
				BraiesCuts.RemoveAt(0);
			}
			BraiesCuts.Add(Cut);
		}
		UE_CLOG(CVarAedirClothCutLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[ClothCut] %s's braies cut through where %s came off: %d slits round it"),
			*Creature->GetName(), *Bone.ToString(), Cuts.Num());
		if (!Cuts.IsEmpty())
		{
			DrawBraies();
		}
	}
}

void UAedirClothCutComponent::OnRep_Braies()
{
	DrawBraies();
}

void UAedirClothCutComponent::DrawBraies()
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	UMaterialInstanceDynamic* Look = Creature && Creature->Braies ? Cast<UMaterialInstanceDynamic>(Creature->Braies->GetMaterial(0)) : nullptr;
	if (!Look || !AedirClothMarks::Draws(Look) || (BraiesCuts.IsEmpty() && BraiesStains.IsEmpty()) || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const float Now = GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds()) : 0.f;
	AedirClothMarks::Draw(BraiesMarks, Look, BraiesStains, BraiesCuts, Now, ClothCutBraiesDryHours * ClothCutGameHourSeconds, ClothCutBraiesRunCm);

	// The blood dries: drawn again every little while until all of it has.
	const float DrySeconds = ClothCutBraiesDryHours * ClothCutGameHourSeconds;
	const bool bDrying = BraiesStains.ContainsByPredicate([Now, DrySeconds](const FAedirBloodStain& S) { return Now - S.ShedTime < DrySeconds; });
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (bDrying && !Timers.IsTimerActive(BraiesDryTimer))
	{
		Timers.SetTimer(BraiesDryTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { DrawBraies(); }), 2.f, true);
	}
	else if (!bDrying)
	{
		Timers.ClearTimer(BraiesDryTimer);
	}
}

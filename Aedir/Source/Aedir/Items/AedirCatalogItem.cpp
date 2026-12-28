#include "Items/AedirCatalogItem.h"
#include "Aedir.h"
#include "EngineUtils.h"
#include "Game/AedirClasses.h"

#include "AnimationRuntime.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/SkeletalMesh.h"
#include "Graphics/AedirScannedMaterial.h"
#include "Creature/AedirStatsComponent.h"

#include "Combat/AedirCombatComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Items/AedirClothCut.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemCatalog.h"
#include "Items/AedirItemBodyComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Rendering/PositionVertexBuffer.h"
#include "StaticMeshResources.h"
#include "UObject/StrongObjectPtr.h"
#include "Misc/ScopeExit.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "TimerManager.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// The material of worn soft garments, wet and dirtied with the body (UAedirClothSoilComponent).
	const TCHAR* const CatalogClothWornPath = TEXT("/Game/Aedir/Cloth/M_AedirClothWorn.M_AedirClothWorn");
	constexpr float CatalogPolearmMinLengthCm = 140.f;
	TAutoConsoleVariable<int32> CVarAedirClothWornLook(TEXT("aedir.ClothWornLook"), 1, TEXT("Soft worn garments wear the clothing material that gets wet and dirty (1), or the plain scanned material (0), to compare; for garments put on from now on."));

	// The clothing material, or none when it is turned off or missing (then said once): the garment keeps the scanned one.
	const TCHAR* CatalogClothWornMaster()
	{
		if (CVarAedirClothWornLook.GetValueOnGameThread() == 0)
		{
			return nullptr;
		}
		static bool bMissing = false;
		if (!bMissing && !LoadObject<UMaterialInterface>(nullptr, CatalogClothWornPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			bMissing = true;
			UE_LOG(LogAedir, Warning, TEXT("%s is missing: worn clothes wear the scanned material and do not show wet or dirt."), CatalogClothWornPath);
		}
		return bMissing ? nullptr : CatalogClothWornPath;
	}

	TAutoConsoleVariable<int32> CVarAedirItemShapeHulls(TEXT("aedir.ItemShapeHulls"), 1, TEXT("Items shown by a model collide as the model is shaped, in convex pieces (1), or as their plain box (0); for items made from now on."));
	TAutoConsoleVariable<int32> CVarAedirShapeHullLog(TEXT("aedir.ShapeHullLog"), 0, TEXT("1: each item kind's convex pieces are logged as they are made, where along it and how wide and thick each is."));
	const FLinearColor CatalogItemSteel(0.55f, 0.57f, 0.6f);
	const FLinearColor CatalogItemWood(0.36f, 0.22f, 0.12f);

	// Engine basic shapes are 100 cm across at unit scale.
	constexpr float CatalogItemShapeCm = 100.f;

	// Crossguard, grip and pommel sizes of the swords, in cm.
	constexpr float CatalogItemPommelSize = 3.f;
	constexpr float CatalogItemGuardThickness = 1.4f;

	// Armour laid on the ground lies on a body at least this many cm on each side.
	constexpr float CatalogLaidMinSizeCm = 2.f;

	EAedirCatalogShape CatalogItemRootShape(FName Id)
	{
		const FString IdText = Id.ToString();
		if (IdText == TEXT("Bracers") || IdText == TEXT("SmallPotionPoison") || IdText == TEXT("SmallPotionBlood"))
		{
			return EAedirCatalogShape::Cylinder;
		}

		if (IdText == TEXT("Boulder"))
		{
			return EAedirCatalogShape::Sphere;
		}

		return EAedirCatalogShape::Cube;
	}
}

AAedirCatalogItem::AAedirCatalogItem()
{
	ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	ConstructorHelpers::FObjectFinder<UMaterialInterface> MaterialFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	CubeMesh = CubeFinder.Object;
	CylinderMesh = CylinderFinder.Object;
	SphereMesh = SphereFinder.Object;
	BaseMaterial = MaterialFinder.Object;
}

AAedirCatalogItem* AAedirCatalogItem::SpawnCatalogItem(UWorld* World, FName Id, const FTransform& Transform)
{
	if (!World || !UAedirItemCatalog::Find(Id))
	{
		return nullptr;
	}

	AAedirCatalogItem* Item = World->SpawnActorDeferred<AAedirCatalogItem>(AedirClasses::Find<AAedirCatalogItem>(TEXT("BP_AedirItem")), Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Item)
	{
		return nullptr;
	}

	Item->CatalogId = Id;
	Item->FinishSpawning(Transform);
	return Item;
}

void AAedirCatalogItem::BeginPlay()
{
	Super::BeginPlay();

	ApplyDefinition();
}

void AAedirCatalogItem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AAedirCatalogItem, CatalogId);
}

void AAedirCatalogItem::Use_Implementation(AAedirCreature* User)
{
	if (ItemClass == EAedirItemClass::Food)
	{
		const FAedirItemDef* Def = UAedirItemCatalog::Find(CatalogId);
		if (!HasAuthority() || !Def || !User || !User->Stats)
		{
			return;
		}

		User->Stats->AddFood(Def->FoodValue, Def->DrinkValue);
		User->Stats->AddBlood(Def->BloodValue);
		User->Stats->AddBloodMaking(Def->BloodMakingValue);
		OnUsed(User);
		if (++UsesSpent >= Def->Uses)
		{
			Destroy();
		}
		return;
	}

	if (ItemClass != EAedirItemClass::Armor)
	{
		Super::Use_Implementation(User);
		return;
	}

	if (!HasAuthority() || !User || !User->Combat || !User->Interaction || bWorn)
	{
		return;
	}

	if (User->Interaction->WearItem(this, HeldHand))
	{
		const float CurrentProtection = User->Combat->GetArmorProtection(ArmorZone);
		User->Combat->SetArmorProtection(ArmorZone, FMath::Max(CurrentProtection, ArmorProtection));
		OnUsed(User);
	}
}

void AAedirCatalogItem::BuildSplitParts(const FAedirItemDef& Def, UStaticMeshComponent* Model, const FVector& Scale3D)
{
	SplitParts.Reset();
	SplitPartHomes.Reset();
	const UStaticMesh* Whole = Model ? Model->GetStaticMesh() : nullptr;
	if (!Whole || Def.PartMeshPaths.IsEmpty())
	{
		return;
	}
	// The pieces share the whole model's frame: each is set where the whole was, and the whole is no longer shown.
	const FBox WholeBox = Whole->GetBoundingBox();
	const FVector WholeSize = WholeBox.GetSize();
	const int32 Across = WholeSize.X >= WholeSize.Y && WholeSize.X >= WholeSize.Z ? 0 : WholeSize.Y >= WholeSize.Z ? 1 : 2;
	const double Middle = WholeBox.GetCenter()[Across];
	for (const FString& Path : Def.PartMeshPaths)
	{
		UStaticMesh* PartMesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UStaticMeshComponent* Part = PartMesh ? NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient) : nullptr;
		if (!Part)
		{
			continue;
		}
		Part->SetupAttachment(Mesh);
		Part->SetAbsolute(false, false, true);
		Part->SetStaticMesh(PartMesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetWorldScale3D(Scale3D);
		Part->SetRelativeRotation(Model->GetRelativeRotation());
		Part->SetRelativeLocation(Model->GetRelativeLocation());
		SplitPartHomes.Add(FTransform(Part->GetRelativeRotation(), RelativeToHome(Part->GetRelativeLocation()), Part->GetRelativeScale3D()));
		// Lying, the pieces are pushed together across the gap the body filled, so they lie side by side.
		if (!bWorn)
		{
			const FBox PartBox = PartMesh->GetBoundingBox();
			const double Inner = PartBox.GetCenter()[Across] < Middle ? PartBox.Max[Across] : PartBox.Min[Across];
			FVector Shift = FVector::ZeroVector;
			Shift[Across] = Middle - Inner;
			const FVector InItem = Model->GetRelativeRotation().RotateVector(Shift * Scale3D) / BodyScale;
			Part->SetRelativeLocation(Model->GetRelativeLocation() + InItem);
		}
		Part->RegisterComponent();
		AedirScannedMaterial::Apply(Part, AedirScannedMaterial::FolderOfPath(Def.MeshPath));
		DetailMeshes.Add(Part);
		SplitParts.Add(Part);
	}
	if (!SplitParts.IsEmpty())
	{
		Model->SetVisibility(false);
	}
	if (bWorn)
	{
		WearSplitParts(Def);
	}
}

void AAedirCatalogItem::WearSplitParts(const FAedirItemDef& Def)
{
	USkeletalMeshComponent* Body = Holder ? Holder->GetMesh() : nullptr;
	const USkeletalMesh* Asset = Body ? Body->GetSkeletalMeshAsset() : nullptr;
	const FName Carrier = GetAttachParentSocketName();
	if (!Asset || SplitParts.IsEmpty() || Def.PartBones.IsEmpty() || Asset->GetRefSkeleton().FindBoneIndex(Carrier) == INDEX_NONE)
	{
		return;
	}
	// Each piece is put on its bone where it sits on the body standing at rest, worn by the bone the item hangs from, so it
	// moves with that bone from then on, whatever pose the body is in now.
	const FTransform CarrierWorld = Body->GetSocketTransform(Carrier, RTS_World);
	const FTransform CarrierRest(Asset->GetComposedRefPoseMatrix(Carrier));
	TArray<FName> Free = Def.PartBones;
	for (int32 Index = 0; Index < SplitParts.Num(); ++Index)
	{
		UStaticMeshComponent* Part = SplitParts[Index];
		if (!Part || Free.IsEmpty() || Part->GetAttachParent() == Body)
		{
			continue;
		}
		const FVector Scale = Part->GetComponentScale();
		if (SplitPartHomes.IsValidIndex(Index))
		{
			const FTransform& Home = SplitPartHomes[Index];
			Part->SetRelativeTransform(FTransform(Home.GetRotation(), HomeToRelative(Home.GetLocation()), Home.GetScale3D()));
		}
		Part->SetWorldScale3D(Scale);
		FTransform OnCarrier = Part->GetComponentTransform().GetRelativeTransform(CarrierWorld);
		OnCarrier.SetScale3D(FVector::OneVector);
		const FTransform AtRest = OnCarrier * CarrierRest;
		const FVector Centre = AtRest.TransformPosition(Part->GetStaticMesh() ? Part->GetStaticMesh()->GetBoundingBox().GetCenter() * (Scale / Body->GetComponentScale()) : FVector::ZeroVector);
		int32 Nearest = 0;
		double Best = TNumericLimits<double>::Max();
		for (int32 Bone = 0; Bone < Free.Num(); ++Bone)
		{
			const double Distance = FVector::DistSquared(Centre, FTransform(Asset->GetComposedRefPoseMatrix(Free[Bone])).GetLocation());
			if (Distance < Best)
			{
				Best = Distance;
				Nearest = Bone;
			}
		}
		const FName Bone = Free[Nearest];
		Free.RemoveAt(Nearest);
		FTransform OnBone = AtRest.GetRelativeTransform(FTransform(Asset->GetComposedRefPoseMatrix(Bone)));
		Part->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform, Bone);
		OnBone.SetScale3D(FVector::OneVector);
		Part->SetRelativeTransform(OnBone);
		// Fitted on a body of the usual size: on a bigger one its place on the bone has grown with it, and so does the piece.
		Part->SetWorldScale3D(Scale * GetWornGrowth());
		Part->SetVisibility(true);
		UE_LOG(LogTemp, Verbose, TEXT("Item %s: piece %d worn on %s."), *CatalogId.ToString(), Index, *Bone.ToString());
	}
}

static TAutoConsoleVariable<int32> CVarAedirCloth(TEXT("aedir.Cloth"), 1, TEXT("Worn clothes hang and swing as cloth while the bodies' physics is on (1), or never (0)."));

bool AAedirCatalogItem::IsClothOn()
{
	// Cloth goes with the bodies' physics: posed directly (aedir.DirectPose), the clothes only follow the bones.
	static const IConsoleVariable* Posed = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.DirectPose"));
	return CVarAedirCloth.GetValueOnGameThread() != 0 && !(Posed && Posed->GetInt() != 0);
}

void AAedirCatalogItem::SetClothOn(UWorld* World, bool bOn)
{
	CVarAedirCloth->Set(bOn ? 1 : 0, ECVF_SetByCode);
	bOn = IsClothOn();
	for (TActorIterator<AAedirCatalogItem> It(World); It; ++It)
	{
		if (USkeletalMeshComponent* Worn = It->WornMesh.Get())
		{
			Worn->bDisableClothSimulation = !bOn;
			Worn->RecreateClothingActors();
		}
	}
	// The braies' bow cord with them.
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		if (USkeletalMeshComponent* Braies = It->GetBraies())
		{
			Braies->bDisableClothSimulation = !bOn;
			Braies->RecreateClothingActors();
		}
	}
}

void AAedirCatalogItem::ApplyWornLook()
{
	const FAedirItemDef* Def = UAedirItemCatalog::Find(CatalogId);
	ON_SCOPE_EXIT
	{
		LogWornPlaces();
	};
	if (Def && !Def->PartMeshPaths.IsEmpty())
	{
		WearSplitParts(*Def);
		return;
	}
	USkeletalMeshComponent* Body = Holder ? Holder->GetMesh() : nullptr;
	// A piece worn as it was modelled hangs on its bone the way it was fitted, as much bigger as the body is: its place on the
	// bone grows with the body, so the model must too.
	if (Def && Def->WornMeshPath.IsEmpty() && Body)
	{
		const float Growth = GetWornGrowth();
		for (int32 Index = 0; Index < DetailMeshes.Num(); ++Index)
		{
			UStaticMeshComponent* Detail = DetailMeshes[Index];
			if (Detail && !SplitParts.Contains(Detail))
			{
				// Its place on the item spreads with the bone the item hangs from, as the bone's own scale spreads what hangs on it.
				if (DetailHomesCm.IsValidIndex(Index))
				{
					Detail->SetRelativeLocation(HomeToRelative(DetailHomesCm[Index]));
				}
				Detail->SetWorldScale3D(Detail->GetComponentScale() * (Growth / AppliedWornGrowth));
			}
		}
		AppliedWornGrowth = Growth;
		return;
	}
	if (!Def || Def->WornMeshPath.IsEmpty() || !Body || WornMesh)
	{
		return;
	}
	USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *Def->WornMeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Model)
	{
		UE_LOG(LogTemp, Warning, TEXT("Item %s: worn model %s is missing."), *CatalogId.ToString(), *Def->WornMeshPath);
		return;
	}

	// The piece bends with the body bone by bone, and what stood for it on the bone is put away.
	WornMesh = NewObject<USkeletalMeshComponent>(this);
	WornMesh->SetSkeletalMeshAsset(Model);
	WornMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WornMesh->SetupAttachment(Body);
	WornMesh->RegisterComponent();
	WornMesh->SetLeaderPoseComponent(Body);
	// the wearer's strength shape, where the piece carries the body's Strength morph
	Holder->ApplyStrengthShape();
	WornMesh->bDisableClothSimulation = !IsClothOn();
	if (Def->ArmorMaterial == EAedirArmorMaterial::Soft && !bWornClothInRayTracing)
	{
		WornMesh->SetVisibleInRayTracing(false);
	}
	// Each section wears the scanned material with the textures named after it; soft garments wear the clothing material
	// that gets wet and dirty with them.
	const bool bSoft = Def->ArmorMaterial == EAedirArmorMaterial::Soft;
	const TArray<FSkeletalMaterial>& Slots = Model->GetMaterials();
	for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
	{
		if (UMaterialInterface* Material = AedirScannedMaterial::Make(WornMesh, Def->WornLookFolder.IsEmpty() ? Slots[Slot].MaterialSlotName.ToString() : Def->WornLookFolder, !Model->GetMeshClothingAssets().IsEmpty(), bSoft ? CatalogClothWornMaster() : nullptr))
		{
			if (UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(Material); Look && bSoft && Look->GetBaseMaterial() && Look->GetBaseMaterial()->GetPathName() == CatalogClothWornPath)
			{
				Look->SetScalarParameterValue(TEXT("Soak"), Def->WornSoak);
				Look->SetScalarParameterValue(TEXT("ClothFuzz"), Def->WornFuzz);
				Look->SetScalarParameterValue(TEXT("LayerOutCm"), Def->WornLayerOutCm);
			}
			WornMesh->SetMaterial(Slot, Material);
		}
	}
	Mesh->SetVisibility(false, false);
	for (const TObjectPtr<UStaticMeshComponent>& Detail : DetailMeshes)
	{
		if (Detail)
		{
			Detail->SetVisibility(false);
		}
	}
	for (const TObjectPtr<UPoseableMeshComponent>& Piece : LaidPieces)
	{
		if (Piece)
		{
			Piece->SetVisibility(false);
		}
	}
	RefreshStains();
}

void AAedirCatalogItem::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (WornMesh)
	{
		WornMesh->DestroyComponent();
		WornMesh = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AAedirCatalogItem::OnRep_CatalogId()
{
	ApplyDefinition();
}

void AAedirCatalogItem::ApplyDefinition()
{
	const FAedirItemDef* Def = UAedirItemCatalog::Find(CatalogId);
	if (!Def || !Mesh || AppliedCatalogId == CatalogId)
	{
		return;
	}

	AppliedCatalogId = CatalogId;

	ItemName = Def->DisplayName;
	ItemClass = Def->ItemClass;
	Weight = Def->WeightKg;
	bTwoHanded = Def->bTwoHanded;
	bDrinkable = Def->DrinkValue > 0.f || Def->ItemClass == EAedirItemClass::Poison;
	// The reach of a weapon counts from the hand to the tip.
	WeaponLength = Def->WeaponLengthCm > 0.f ? Def->WeaponLengthCm * 0.5f - Def->GripCm : 0.f;
	bPolearm = Def->WeaponLengthCm >= CatalogPolearmMinLengthCm;
	GripLocalCm = Def->GripCm;
	GripSpanCm = Def->GripSpanCm;
	bHangsDiagonal = Def->bHangsDiagonal;
	bUseHandGrip = true;
	DamageType = Def->DamageType;
	Damage = Def->FlatDamage;
	ArmorZone = Def->ArmorZone;
	ArmorProtection = Def->ArmorProtection;
	ArmorAttachBone = Def->ArmorAttachBone;
	ArmorMaterial = Def->ArmorMaterial;
	ArmorBones = Def->ArmorBones;
	bOpenFace = Def->bOpenFace;
	WornTransform = FTransform(Def->WornRotation, Def->WornOffsetCm);
	BodyScale = Def->BodyScale;
	// The box is only what the model is solid as; the model is placed through it, so it looks the same.
	if (Def->ItemClass == EAedirItemClass::Weapon && !Def->MeshPath.IsEmpty())
	{
		BodyScale.Z = FMath::Max(BodyScale.Z, static_cast<double>(WeaponLeastSolidThicknessCm) / 100.0);
	}

	Mesh->SetMassOverrideInKg(NAME_None, Weight, true);

	BuildVisual(*Def);
}

void AAedirCatalogItem::BuildSheath(const FAedirItemDef& Def)
{
	UStaticMesh* Model = Def.ScabbardMeshPath.IsEmpty() ? nullptr : LoadObject<UStaticMesh>(nullptr, *Def.ScabbardMeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Model)
	{
		return;
	}
	// The scabbard runs along the blade from the guard to past the point, its mouth at the guard. Its model stands on its
	// tip with the mouth up, as the blade's own model does.
	const FBox Box = Model->GetBoundingBox();
	const FVector Size = Box.GetSize();
	const float Length = FMath::Max(Def.ScabbardLengthCm, 1.f);
	const float Scale = Length / FMath::Max(static_cast<float>(Size.Z), 1.f);
	// Turned with the blade, so its flat lies along the blade's flat.
	const FQuat Fix = Def.ModelFixRotation.Quaternion();
	const FQuat Turn = Fix * FRotator(90.f, 0.f, 0.f).Quaternion();
	const float Blade = Def.WeaponLengthCm;
	Sheath = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Sheath->SetupAttachment(Mesh);
	Sheath->SetAbsolute(false, false, true);
	Sheath->SetStaticMesh(Model);
	Sheath->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Sheath->SetWorldScale3D(FVector(Scale));
	Sheath->SetRelativeRotation(Turn);
	const FVector Middle(-Blade * 0.5f + Length * 0.5f - 2.f, 0.f, 0.f);
	Sheath->SetRelativeLocation((Turn.RotateVector(-Box.GetCenter() * Scale) + Middle + Def.ModelShiftCm) / BodyScale);
	Sheath->RegisterComponent();
	Sheath->SetVisibility(bHolstered);
	DetailMeshes.Add(Sheath);
}

void AAedirCatalogItem::BuildVisual(const FAedirItemDef& Def)
{
	ClearDetails();
	Sheath = nullptr;

	if (Def.MeshPath.IsEmpty() && !Def.WornMeshPath.IsEmpty() && BuildLaidArmour(Def))
	{
		return;
	}

	if (!Def.MeshPath.IsEmpty())
	{
		if (UStaticMesh* Scanned = LoadObject<UStaticMesh>(nullptr, *Def.MeshPath))
		{
			// The item's length runs along X and its middle on the root, so grips and belts need not know what the model looks like.
			const FBox Box = Scanned->GetBoundingBox();
			const FVector Size = Box.GetSize();
			FRotator Turn = FRotator::ZeroRotator;
			double Longest = Size.X;
			if (Size.Y > Longest) { Longest = Size.Y; Turn = FRotator(0.f, -90.f, 0.f); }
			// A bucket or a pot keeps standing the way it was made.
			const bool bSquat = Def.bStandsUpright;
			if (Size.Z > Longest && !bSquat) { Longest = Size.Z; Turn = FRotator(Def.DrinkValue > 0.f || Def.bModelTopForward ? -90.f : 90.f, 0.f, 0.f); } // A jug has its top towards the front of the item, where it is drunk from.
			Longest = FMath::Max(Longest, Size.Z * (bSquat ? 1.0 : 0.0));
			if (Def.bModelAsIs)
			{
				Turn = FRotator::ZeroRotator;
				Longest = FMath::Max3(Size.X, Size.Y, Size.Z);
			}
			if (Def.bModelReversed)
			{
				Turn = (FRotator(0.f, 180.f, 0.f).Quaternion() * Turn.Quaternion()).Rotator();
			}
			const double Wanted = Def.ModelLengthCm > 0.f ? Def.ModelLengthCm : Def.WeaponLengthCm > 0.f ? Def.WeaponLengthCm : FMath::Max3(Def.BodyScale.X, Def.BodyScale.Y, Def.BodyScale.Z) * 100.0;
			const float ModelScale = static_cast<float>(Wanted / FMath::Max(Longest, 1.0));
			Mesh->SetStaticMesh(GetShapeMesh(EAedirCatalogShape::Cube));
			Mesh->SetMaterial(0, nullptr);
			Mesh->SetRelativeScale3D(BodyScale);
			Mesh->SetVisibility(false, false);
			if (UStaticMeshComponent* Model = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient))
			{
				Model->SetupAttachment(Mesh);
				Model->SetAbsolute(false, false, true);
				Model->SetStaticMesh(Scanned);
				Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				// The length is the weapon's own; across it the model may be slimmed.
				FVector Scale3D(ModelScale * Def.ModelThickShare);
				const int32 LongAxis = Longest == Size.X ? 0 : Longest == Size.Y ? 1 : 2;
				Scale3D[LongAxis] = ModelScale;
				Model->SetWorldScale3D(Scale3D);
				// Laid along the item, then turned and set off as the model's own measure asks, so the handle is where the palm is.
				const FQuat Fix = Def.ModelFixRotation.Quaternion();
				const FQuat Placed = Fix * Turn.Quaternion();
				Model->SetRelativeRotation(Placed);
				Model->SetRelativeLocation((Fix.RotateVector(Turn.RotateVector(-Box.GetCenter() * ModelScale) + FVector(Def.ModelCenterCm, 0.f, 0.f)) + Def.ModelShiftCm) / BodyScale);
				Model->RegisterComponent();
				AedirScannedMaterial::Apply(Model, AedirScannedMaterial::FolderOfPath(Def.MeshPath));
				DetailMeshes.Add(Model);
				TArray<UStaticMeshComponent*> Shown = { Model };
				BuildSplitParts(Def, Model, Scale3D);
				for (const FString& PartPath : Def.ExtraMeshPaths)
				{
					UStaticMesh* PartMesh = LoadObject<UStaticMesh>(nullptr, *PartPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
					UStaticMeshComponent* Part = PartMesh ? NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient) : nullptr;
					if (!Part)
					{
						continue;
					}
					Part->SetupAttachment(Mesh);
					Part->SetAbsolute(false, false, true);
					Part->SetStaticMesh(PartMesh);
					Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Part->SetWorldScale3D(Scale3D);
					Part->SetRelativeRotation(Placed);
					Part->SetRelativeLocation(Model->GetRelativeLocation());
					Part->RegisterComponent();
					DetailMeshes.Add(Part);
					Shown.Add(Part);
				}
				BuildSheath(Def);
				// Solid as its model is shaped; failing that, as the box round it while it lies, so it never seems to float.
				if (!BuildShapeHulls(Def, Shown))
				{
					FitRestBox(Model);
				}
				for (const TObjectPtr<UStaticMeshComponent>& Detail : DetailMeshes)
				{
					DetailHomesCm.Add(Detail ? RelativeToHome(Detail->GetRelativeLocation()) : FVector::ZeroVector);
				}
				return;
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("Item %s: model %s is missing, building its shape instead."), *Def.Id.ToString(), *Def.MeshPath);
	}

	Mesh->SetVisibility(true, false);
	Mesh->SetStaticMesh(GetShapeMesh(CatalogItemRootShape(Def.Id)));
	Mesh->SetMaterial(0, CreateColorMaterial(Def.Color));
	Mesh->SetRelativeScale3D(BodyScale);

	BuildDetails(Def.Id);
}

void AAedirCatalogItem::BuildDetails(FName Id)
{
	const FString IdText = Id.ToString();

	if (IdText == TEXT("Dagger"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(-15.f, 0.f, 0.f), FVector(CatalogItemGuardThickness, 9.f, 1.6f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cylinder, FVector(-21.f, 0.f, 0.f), FVector(9.f, 2.2f, 2.2f), FRotator(90.f, 0.f, 0.f), CatalogItemWood);
		AddDetail(EAedirCatalogShape::Sphere, FVector(-26.3f, 0.f, 0.f), FVector(CatalogItemPommelSize, CatalogItemPommelSize, CatalogItemPommelSize), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("ShortSword"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(-35.f, 0.f, 0.f), FVector(CatalogItemGuardThickness, 12.f, 1.8f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cylinder, FVector(-42.f, 0.f, 0.f), FVector(11.f, 2.4f, 2.4f), FRotator(90.f, 0.f, 0.f), CatalogItemWood);
		AddDetail(EAedirCatalogShape::Sphere, FVector(-48.6f, 0.f, 0.f), FVector(CatalogItemPommelSize, CatalogItemPommelSize, CatalogItemPommelSize), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("Longsword"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(-59.f, 0.f, 0.f), FVector(CatalogItemGuardThickness, 20.f, 2.f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cylinder, FVector(-73.f, 0.f, 0.f), FVector(27.f, 2.7f, 2.7f), FRotator(90.f, 0.f, 0.f), CatalogItemWood);
		AddDetail(EAedirCatalogShape::Sphere, FVector(-88.1f, 0.f, 0.f), FVector(3.4f, 3.4f, 3.4f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("Sword"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(-52.5f, 0.f, 0.f), FVector(CatalogItemGuardThickness, 18.f, 2.f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cylinder, FVector(-62.f, 0.f, 0.f), FVector(17.f, 2.6f, 2.6f), FRotator(90.f, 0.f, 0.f), CatalogItemWood);
		AddDetail(EAedirCatalogShape::Sphere, FVector(-72.6f, 0.f, 0.f), FVector(CatalogItemPommelSize, CatalogItemPommelSize, CatalogItemPommelSize), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("BattleAxe"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(30.f, 6.f, 0.f), FVector(2.6f, 12.f, 11.f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cube, FVector(-40.f, 0.f, 0.f), FVector(3.f, 3.f, 3.f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("Mace"))
	{
		AddDetail(EAedirCatalogShape::Sphere, FVector(29.f, 0.f, 0.f), FVector(9.5f, 9.5f, 9.5f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("Warhammer"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(38.5f, 0.f, 0.f), FVector(7.f, 6.f, 13.f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cube, FVector(34.f, 0.f, 0.f), FVector(4.f, 3.f, 6.f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("Club"))
	{
		AddDetail(EAedirCatalogShape::Sphere, FVector(29.f, 0.f, 0.f), FVector(10.f, 10.f, 10.f), FRotator::ZeroRotator, CatalogItemWood);
	}
	else if (IdText == TEXT("Spear"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(84.f, 0.f, 0.f), FVector(4.f, 1.8f, 1.8f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cube, FVector(93.f, 0.f, 0.f), FVector(6.f, 1.6f, 1.6f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("Quarterstaff"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(81.f, 0.f, 0.f), FVector(8.f, 4.4f, 4.4f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cube, FVector(-81.f, 0.f, 0.f), FVector(8.f, 4.4f, 4.4f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("Halberd"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(70.f, 11.f, 0.f), FVector(22.f, 20.f, 1.4f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cube, FVector(70.f, -8.f, 0.f), FVector(5.f, 14.f, 1.6f), FRotator::ZeroRotator, CatalogItemSteel);
		AddDetail(EAedirCatalogShape::Cube, FVector(91.f, 0.f, 0.f), FVector(20.f, 3.f, 1.4f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("IronCuirass"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(12.f, 0.f, 4.f), FVector(2.f, 20.f, 8.f), FRotator::ZeroRotator, CatalogItemSteel);
	}
	else if (IdText == TEXT("SmallPotionPoison") || IdText == TEXT("SmallPotionBlood"))
	{
		AddDetail(EAedirCatalogShape::Cube, FVector(0.f, 0.f, 7.5f), FVector(3.f, 3.f, 2.4f), FRotator::ZeroRotator, CatalogItemWood);
	}
}

void AAedirCatalogItem::AddDetail(EAedirCatalogShape Shape, const FVector& CenterCm, const FVector& SizeCm, const FRotator& Rotation, const FLinearColor& Color)
{
	UStaticMeshComponent* Detail = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Detail->SetStaticMesh(GetShapeMesh(Shape));
	Detail->SetupAttachment(Mesh);
	Detail->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// The root carries BodyScale, so child transforms are divided by it to land in centimetres in the world.
	Detail->SetRelativeLocation(CenterCm / BodyScale);
	Detail->SetRelativeRotation(Rotation);
	// Scale combines per axis regardless of rotation, so the size is first expressed along the detail's own axes and only then divided by the parent's scale.
	Detail->SetRelativeScale3D(Rotation.UnrotateVector(SizeCm).GetAbs() / BodyScale / CatalogItemShapeCm);
	Detail->SetMaterial(0, CreateColorMaterial(Color));

	Detail->RegisterComponent();
	AddInstanceComponent(Detail);
	DetailMeshes.Add(Detail);
}

void AAedirCatalogItem::ClearDetails()
{
	for (const TObjectPtr<UStaticMeshComponent>& Detail : DetailMeshes)
	{
		if (Detail)
		{
			Detail->DestroyComponent();
		}
	}
	if (UAedirItemBodyComponent* Body = Cast<UAedirItemBodyComponent>(Mesh))
	{
		Body->SetShapeBody(nullptr);
	}

	DetailMeshes.Reset();
	DetailHomesCm.Reset();
	for (const TObjectPtr<UPoseableMeshComponent>& Piece : LaidPieces)
	{
		if (Piece)
		{
			Piece->DestroyComponent();
		}
	}
	LaidPieces.Reset();
}

bool AAedirCatalogItem::BuildLaidArmour(const FAedirItemDef& Def)
{
	USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *Def.WornMeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Model)
	{
		return false;
	}

	// The whole model is laid down once: a pair worn on both arms or legs lies as the pair it is, not as two copies of it
	// (a scanned pair is skinned to both sides at once, so hiding one side does not take it away).
	TArray<FName> Pieces = { Def.ArmorAttachBone };

	// The body faces +Y in the model and stands along +Z: laid on its back, its front looks up and its head points along
	// the item's length. Shoes are set down standing on their soles, as they are worn.
	const bool bStands = Def.ArmorAttachBone.ToString().StartsWith(TEXT("foot"));
	const FRotator OnItsBack = bStands ? FRotator::ZeroRotator : FMatrix(FVector(0.f, 1.f, 0.f), FVector(0.f, 0.f, 1.f), FVector(1.f, 0.f, 0.f), FVector::ZeroVector).Rotator();
	// The body it lies on the ground with is the model's own box, laid down: the whole garment rests on the ground with it,
	// none of it reaching below (a box sized from the item's worn bulk would leave most of a shirt hanging through the floor).
	const FBox ModelBox = Model->GetImportedBounds().GetBox();
	const FBox LaidBox = ModelBox.IsValid ? ModelBox.TransformBy(FTransform(OnItsBack)) : FBox(FVector(-Def.BodyScale * 50.f), FVector(Def.BodyScale * 50.f));
	BodyScale = FVector::Max(LaidBox.GetSize(), FVector(CatalogLaidMinSizeCm)) / 100.f;
	UE_LOG(LogAedir, Log, TEXT("[Laid] %s lies on a body of %s cm, the model's box %s to %s"), *Def.Id.ToString(), *(BodyScale * 100.f).ToCompactString(), *ModelBox.Min.ToCompactString(), *ModelBox.Max.ToCompactString());
	Mesh->SetStaticMesh(GetShapeMesh(EAedirCatalogShape::Cube));
	Mesh->SetMaterial(0, nullptr);
	Mesh->SetRelativeScale3D(BodyScale);
	Mesh->SetVisibility(false, false);

	for (int32 Index = 0; Index < Pieces.Num(); ++Index)
	{
		UPoseableMeshComponent* Piece = NewObject<UPoseableMeshComponent>(this, NAME_None, RF_Transient);
		Piece->SetSkinnedAssetAndUpdate(Model);
		Piece->SetupAttachment(Mesh);
		Piece->SetAbsolute(false, false, true);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetCastShadow(true);
		Piece->SetRelativeRotation(OnItsBack);
		Piece->SetRelativeLocation(-LaidBox.GetCenter() / BodyScale);
		Piece->RegisterComponent();
		for (int32 Other = 0; Other < Pieces.Num(); ++Other)
		{
			if (Other != Index)
			{
				Piece->HideBoneByName(Pieces[Other], PBO_None);
			}
		}
		const TArray<FSkeletalMaterial>& Slots = Model->GetMaterials();
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			// Soft garments lie in their clothing material, so the cuts in them show on the ground too.
			const bool bSoft = Def.ArmorMaterial == EAedirArmorMaterial::Soft;
			if (UMaterialInterface* Material = AedirScannedMaterial::Make(Piece, Def.WornLookFolder.IsEmpty() ? Slots[Slot].MaterialSlotName.ToString() : Def.WornLookFolder, !Model->GetMeshClothingAssets().IsEmpty(), bSoft ? CatalogClothWornMaster() : nullptr))
			{
				if (UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(Material); Look && bSoft)
				{
					Look->SetScalarParameterValue(TEXT("Soak"), Def.WornSoak);
					Look->SetScalarParameterValue(TEXT("ClothFuzz"), Def.WornFuzz);
				}
				Piece->SetMaterial(Slot, Material);
			}
		}
		LaidPieces.Add(Piece);
	}
	RefreshStains();
	return !LaidPieces.IsEmpty();
}

void AAedirCatalogItem::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	const UWorld* World = GetWorld();
	if (World && !World->IsGameWorld())
	{
		AppliedCatalogId = NAME_None;
		ApplyDefinition();
	}
}

void AAedirCatalogItem::LogWornPlaces() const
{
	const USkeletalMeshComponent* Body = Holder ? Holder->GetMesh() : nullptr;
	if (!Body || !bWorn)
	{
		return;
	}
	// Where the middle of each shown piece sits on the bone it hangs from, in the bone's own cm (its scale taken out), and
	// how big the body is: the same piece on bodies of every size should read the same here, grown with the body.
	for (const TObjectPtr<UStaticMeshComponent>& Detail : DetailMeshes)
	{
		if (!Detail || !Detail->IsVisible() || !Detail->GetStaticMesh())
		{
			continue;
		}
		const FName Bone = Detail->GetAttachParent() == Body ? Detail->GetAttachSocketName() : GetAttachParentSocketName();
		const FTransform BoneWorld = Body->GetSocketTransform(Bone, RTS_World);
		const FVector Middle = Detail->GetComponentTransform().TransformPosition(Detail->GetStaticMesh()->GetBoundingBox().GetCenter());
		const FTransform Feet(Holder->GetActorQuat(), Holder->GetActorLocation() - FVector(0.f, 0.f, Holder->GetSimpleCollisionHalfHeight()));
		UE_LOG(LogAedir, Log, TEXT("[Worn] %s's %s on %s: middle at %s cm on the bone, %s cm from the feet (the bone at %s), the bone %s big, the piece %s"), *CatalogId.ToString(),
			*Detail->GetName(), *Bone.ToString(), *BoneWorld.InverseTransformPosition(Middle).ToCompactString(), *Feet.InverseTransformPosition(Middle).ToCompactString(),
			*Feet.InverseTransformPosition(BoneWorld.GetLocation()).ToCompactString(), *BoneWorld.GetScale3D().ToCompactString(), *Detail->GetComponentScale().ToCompactString());
	}
}

FVector AAedirCatalogItem::GetCarrierScale() const
{
	const USceneComponent* Carrier = Mesh ? Mesh->GetAttachParent() : nullptr;
	return Carrier ? Carrier->GetSocketTransform(Mesh->GetAttachSocketName()).GetScale3D() : FVector::OneVector;
}

FVector AAedirCatalogItem::RelativeToHome(const FVector& Relative) const
{
	return Mesh ? Relative * Mesh->GetComponentScale() / FVector::Max(GetCarrierScale().GetAbs(), FVector(0.001)) : Relative;
}

FVector AAedirCatalogItem::HomeToRelative(const FVector& HomeCm) const
{
	return Mesh ? HomeCm * GetCarrierScale() / FVector::Max(Mesh->GetComponentScale().GetAbs(), FVector(0.001)) : HomeCm;
}

float AAedirCatalogItem::GetWornGrowth() const
{
	return Holder ? FMath::Max(static_cast<float>(Holder->GetActorScale3D().Z), 0.1f) / FMath::Max(WornFittedBodyScale, 0.1f) : 1.f;
}

namespace
{
	const TCHAR* const ItemStainMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirBloodSkin.M_AedirBloodSkin");
	constexpr int32 ItemStainSlots = 64;
	// A game day passes in 72 real minutes.
	constexpr float ItemStainGameHourSeconds = 72.f * 60.f / 24.f;
	// Blood soaks a little further into cloth than it lies on the skin, and creeps a little way down it.
	constexpr float ItemStainRunCm = 3.f;
}

void AAedirCatalogItem::RefreshStains()
{
	TArray<UMeshComponent*> Shown;
	if (WornMesh)
	{
		Shown.Add(WornMesh);
	}
	for (const TObjectPtr<UPoseableMeshComponent>& Piece : LaidPieces)
	{
		if (Piece)
		{
			Shown.Add(Piece);
		}
	}
	const float Now = GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds()) : 0.f;
	const float DrySeconds = FMath::Max(StainDryGameHours, 0.01f) * ItemStainGameHourSeconds;
	// The clothing materials draw the blood and the cuts themselves; anything else wears the blood over it.
	TArray<UMeshComponent*> Overlaid;
	for (UMeshComponent* Part : Shown)
	{
		bool bDrawn = false;
		for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
		{
			UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(Slot));
			if (Look && AedirClothMarks::Draws(Look) && GetNetMode() != NM_DedicatedServer)
			{
				AedirClothMarks::Draw(MarksData, Look, Stains, ClothCuts, Now, DrySeconds, ItemStainRunCm);
				bDrawn = true;
			}
		}
		if (!bDrawn)
		{
			Overlaid.Add(Part);
		}
		else if (StainMaterial && Part->GetOverlayMaterial() == StainMaterial)
		{
			Part->SetOverlayMaterial(nullptr);
		}
	}
	if (Stains.IsEmpty())
	{
		for (UMeshComponent* Part : Overlaid)
		{
			if (Part->GetOverlayMaterial() == StainMaterial && StainMaterial)
			{
				Part->SetOverlayMaterial(nullptr);
			}
		}
		GetWorldTimerManager().ClearTimer(StainDryTimer);
		return;
	}
	// While there is blood on it, it is drawn again every little while as it dries.
	if (!GetWorldTimerManager().IsTimerActive(StainDryTimer))
	{
		GetWorldTimerManager().SetTimer(StainDryTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { RefreshStains(); }), 2.f, true);
	}
	if (Overlaid.IsEmpty() || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (!StainMaterial)
	{
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, ItemStainMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		StainData = Parent ? UTexture2D::CreateTransient(ItemStainSlots, 2, PF_A32B32G32R32F) : nullptr;
		if (!StainData)
		{
			return;
		}
		StainData->SRGB = false;
		StainData->Filter = TF_Nearest;
		StainData->CompressionSettings = TC_HDR;
		StainData->NeverStream = true;
		StainData->UpdateResource();
		StainMaterial = UMaterialInstanceDynamic::Create(Parent, this);
		StainMaterial->SetTextureParameterValue(TEXT("Data"), StainData);
	}
	FLinearColor* Texels = new FLinearColor[ItemStainSlots * 2];
	const int32 Count = FMath::Min(Stains.Num(), ItemStainSlots);
	for (int32 Slot = 0; Slot < ItemStainSlots; ++Slot)
	{
		FLinearColor Where(0.f, 0.f, 0.f, 0.f);
		FLinearColor How(0.f, 0.f, 0.f, 0.f);
		if (Slot < Count)
		{
			const FAedirBloodStain& Stain = Stains[Slot];
			Where = FLinearColor(Stain.Where.X, Stain.Where.Y, Stain.Where.Z, Stain.Radius);
			How = FLinearColor(FMath::Max(Stain.Amount, 0.05f), FMath::Clamp((Now - Stain.ShedTime) / DrySeconds, 0.f, 1.f), FMath::Max(ItemStainRunCm, Stain.RunCm) * Stain.Amount, static_cast<float>(Stain.Seed));
		}
		Texels[Slot] = Where;
		Texels[ItemStainSlots + Slot] = How;
	}
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, ItemStainSlots, 2);
	StainData->UpdateTextureRegions(0, 1, Region, ItemStainSlots * sizeof(FLinearColor), sizeof(FLinearColor), reinterpret_cast<uint8*>(Texels),
		[](uint8* Data, const FUpdateTextureRegion2D* Regions)
		{
			delete[] reinterpret_cast<FLinearColor*>(Data);
			delete Regions;
		});
	StainMaterial->SetScalarParameterValue(TEXT("Count"), static_cast<float>(Count));
	for (UMeshComponent* Part : Overlaid)
	{
		Part->SetOverlayMaterial(StainMaterial);
	}
}

void AAedirCatalogItem::ClearWornLook()
{
	AppliedWornGrowth = 1.f;
	if (WornMesh)
	{
		WornMesh->DestroyComponent();
		WornMesh = nullptr;
	}
	// Built again as it lies on the ground or sits in a hand.
	AppliedCatalogId = NAME_None;
	ApplyDefinition();
}

UStaticMesh* AAedirCatalogItem::GetShapeMesh(EAedirCatalogShape Shape) const
{
	switch (Shape)
	{
	case EAedirCatalogShape::Cylinder:
		return CylinderMesh;
	case EAedirCatalogShape::Sphere:
		return SphereMesh;
	case EAedirCatalogShape::Cube:
	default:
		return CubeMesh;
	}
}

UMaterialInstanceDynamic* AAedirCatalogItem::CreateColorMaterial(const FLinearColor& Color)
{
	if (!BaseMaterial)
	{
		return nullptr;
	}

	UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
	}

	return Material;
}

bool AAedirCatalogItem::BuildShapeHulls(const FAedirItemDef& Def, const TArray<UStaticMeshComponent*>& Shown)
{
	UAedirItemBodyComponent* Body = Cast<UAedirItemBodyComponent>(Mesh);
	if (!bShapeHulls || !Body || CVarAedirItemShapeHulls.GetValueOnGameThread() == 0)
	{
		return false;
	}
	// One body for every item of a kind: the models, their placing and the box they sit in are the kind's own.
	static TMap<FName, TStrongObjectPtr<UBodySetup>> Shaped;
	// The cross of a blade is one of the pieces it collides as: where it lies is taken from them.
	const auto Measure = [this](const UBodySetup* Setup)
	{
		TArray<FBox> Boxes;
		for (const FKConvexElem& Elem : Setup->AggGeom.ConvexElems)
		{
			Boxes.Add(Elem.ElemBox);
		}
		MeasureGuard(Boxes);
	};
	if (const TStrongObjectPtr<UBodySetup>* Known = Shaped.Find(CatalogId))
	{
		Body->SetShapeBody(Known->Get());
		Measure(Known->Get());
		return true;
	}

	// Every point of the shown models in the item's own frame, in cm (the root's box scale left out), with the piece of the
	// model it belongs to: points that meet in a triangle are of one piece, so a guard or a hook made apart stays apart.
	const FTransform Root(Mesh->GetComponentQuat(), Mesh->GetComponentLocation());
	TArray<FVector> Points;
	TArray<int32> PointPiece;
	TArray<int32> Parent;
	const auto FindRoot = [&Parent](int32 Node)
	{
		while (Parent[Node] != Node)
		{
			Parent[Node] = Parent[Parent[Node]];
			Node = Parent[Node];
		}
		return Node;
	};
	const FBox Whole = [&]()
	{
		FBox Box(ForceInit);
		for (const UStaticMeshComponent* Part : Shown)
		{
			if (const UStaticMesh* Model = Part ? Part->GetStaticMesh() : nullptr)
			{
				Box += Model->GetBoundingBox().TransformBy(Part->GetComponentTransform().GetRelativeTransform(Root));
			}
		}
		return Box;
	}();
	if (!Whole.IsValid)
	{
		return false;
	}
	const double Length = FMath::Max(Whole.GetSize().X, 0.1);
	// Long edges are walked in steps of a bin, so the cross section is known all along even where a model has few triangles.
	const double BinCm = FMath::Max(static_cast<double>(ShapeHullBinCm), 0.2);
	const double EdgeStep = BinCm;
	for (const UStaticMeshComponent* Part : Shown)
	{
		const UStaticMesh* Model = Part ? Part->GetStaticMesh() : nullptr;
		const FStaticMeshRenderData* Render = Model ? Model->GetRenderData() : nullptr;
		if (!Render || Render->LODResources.IsEmpty())
		{
			continue;
		}
		const FStaticMeshLODResources& Lod = Render->LODResources[0];
		const FPositionVertexBuffer& Positions = Lod.VertexBuffers.PositionVertexBuffer;
		if (!Positions.GetVertexData() || Positions.GetNumVertices() == 0)
		{
			continue;
		}
		const FTransform ToItem = Part->GetComponentTransform().GetRelativeTransform(Root);
		// Corners at the same place (split for their texture) are one corner.
		TMap<FIntVector, int32> Welded;
		TArray<int32> CornerOf;
		CornerOf.SetNumUninitialized(Positions.GetNumVertices());
		for (uint32 Index = 0; Index < Positions.GetNumVertices(); ++Index)
		{
			const FVector At = ToItem.TransformPosition(FVector(Positions.VertexPosition(Index)));
			const FIntVector Key(FMath::RoundToInt(At.X * 100.0), FMath::RoundToInt(At.Y * 100.0), FMath::RoundToInt(At.Z * 100.0));
			if (const int32* Same = Welded.Find(Key))
			{
				CornerOf[Index] = *Same;
				continue;
			}
			CornerOf[Index] = Points.Num();
			Welded.Add(Key, Points.Num());
			Parent.Add(Points.Num());
			Points.Add(At);
		}
		const FIndexArrayView Indices = Lod.IndexBuffer.GetArrayView();
		TArray<TPair<int32, int32>> LongEdges;
		for (int32 Corner = 0; Corner + 2 < Indices.Num(); Corner += 3)
		{
			const int32 Tri[3] = { CornerOf[Indices[Corner]], CornerOf[Indices[Corner + 1]], CornerOf[Indices[Corner + 2]] };
			for (int32 Side = 0; Side < 3; ++Side)
			{
				const int32 A = Tri[Side];
				const int32 B = Tri[(Side + 1) % 3];
				Parent[FindRoot(A)] = FindRoot(B);
				if (FVector::Dist(Points[A], Points[B]) > EdgeStep && A < B)
				{
					LongEdges.Emplace(A, B);
				}
			}
		}
		for (const TPair<int32, int32>& Edge : LongEdges)
		{
			const int32 Steps = FMath::CeilToInt(static_cast<float>(FVector::Dist(Points[Edge.Key], Points[Edge.Value]) / EdgeStep));
			for (int32 Step = 1; Step < Steps; ++Step)
			{
				Parent.Add(Points.Num());
				Parent[Points.Num()] = Edge.Key;
				Points.Add(FMath::Lerp(Points[Edge.Key], Points[Edge.Value], static_cast<double>(Step) / Steps));
			}
		}
	}
	if (Points.Num() < 4)
	{
		UE_LOG(LogAedir, Log, TEXT("[Shape] %s: its model gives no points to shape its body from; it collides as its box"), *CatalogId.ToString());
		return false;
	}
	PointPiece.SetNumUninitialized(Points.Num());
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		PointPiece[Index] = FindRoot(Index);
	}

	const double Overlap = FMath::Max(ShapeHullOverlapCm, 0.f);
	const double Join = FMath::Max(ShapeHullJoinCm, 0.f);
	const int32 MostHulls = FMath::Max(ShapeHullMaxCount, 1);
	// The cross section all along, bin by bin: how far out it reaches on each side across and up. A bin no point fell in
	// takes the one before it.
	const int32 Bins = FMath::Max(FMath::CeilToInt(static_cast<float>(Length / BinCm)), 1);
	const auto BinOf = [&](double X) { return FMath::Clamp(FMath::FloorToInt(static_cast<float>((X - Whole.Min.X) / BinCm)), 0, Bins - 1); };
	TArray<FBox> Section;
	Section.Init(FBox(ForceInit), Bins);
	for (const FVector& Point : Points)
	{
		Section[BinOf(Point.X)] += FVector(0.0, Point.Y, Point.Z);
	}
	for (int32 Bin = 1; Bin < Bins; ++Bin)
	{
		if (!Section[Bin].IsValid && Section[Bin - 1].IsValid)
		{
			Section[Bin] = Section[Bin - 1];
		}
	}
	for (int32 Bin = Bins - 2; Bin >= 0; --Bin)
	{
		if (!Section[Bin].IsValid && Section[Bin + 1].IsValid)
		{
			Section[Bin] = Section[Bin + 1];
		}
	}
	const double StepCm = FMath::Max(static_cast<double>(ShapeHullStepCm), 0.2);
	const auto Steps = [&](const FBox& Slice, const FBox& Next)
	{
		return Slice.IsValid && Next.IsValid && (FMath::Abs(Next.Min.Y - Slice.Min.Y) > StepCm || FMath::Abs(Next.Max.Y - Slice.Max.Y) > StepCm
			|| FMath::Abs(Next.Min.Z - Slice.Min.Z) > StepCm || FMath::Abs(Next.Max.Z - Slice.Max.Z) > StepCm);
	};
	// The cuts along the length for slices at most Longest long: one wherever the section steps out or in (a hard cut, which
	// nothing overlaps across), others where a slice has grown long enough. A slice measures a step against the bins it has
	// so far, so a blade narrowing slowly to its point is not cut at every bin.
	struct FAedirCut
	{
		double At = 0.0;
		bool bHard = false;
	};
	const auto CutsFor = [&](double Longest)
	{
		TArray<FAedirCut> Cuts;
		int32 First = 0;
		FBox Slice = Section[0];
		for (int32 Bin = 1; Bin < Bins; ++Bin)
		{
			const bool bStep = Steps(Slice, Section[Bin]);
			if (bStep || (Bin - First) * BinCm >= Longest - KINDA_SMALL_NUMBER)
			{
				Cuts.Add({ Whole.Min.X + Bin * BinCm, bStep });
				First = Bin;
				Slice = Section[Bin];
				continue;
			}
			Slice += Section[Bin];
		}
		return Cuts;
	};
	// Into the slices, each piece of the model apart; the points near a soft cut go into both, so the hulls meet.
	// Pieces of a slice that touch or nearly do are one: a scanned model is often many shells laid over each other.
	const auto Group = [&](const TArray<FAedirCut>& Cuts)
	{
		const int32 Count = Cuts.Num() + 1;
		TArray<TMap<int32, TArray<FVector>>> InSlice;
		InSlice.SetNum(Count);
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const double At = Points[Index].X;
			int32 Slice = 0;
			while (Slice < Cuts.Num() && At >= Cuts[Slice].At)
			{
				++Slice;
			}
			InSlice[Slice].FindOrAdd(PointPiece[Index]).Add(Points[Index]);
			if (Slice > 0 && !Cuts[Slice - 1].bHard && At - Cuts[Slice - 1].At < Overlap)
			{
				InSlice[Slice - 1].FindOrAdd(PointPiece[Index]).Add(Points[Index]);
			}
			if (Slice < Cuts.Num() && !Cuts[Slice].bHard && Cuts[Slice].At - At < Overlap)
			{
				InSlice[Slice + 1].FindOrAdd(PointPiece[Index]).Add(Points[Index]);
			}
		}
		TArray<TArray<FVector>> Groups;
		for (TMap<int32, TArray<FVector>>& Slice : InSlice)
		{
			TArray<TArray<FVector>> Pieces;
			TArray<FBox> Boxes;
			for (TPair<int32, TArray<FVector>>& Piece : Slice)
			{
				Boxes.Add(FBox(Piece.Value).ExpandBy(Join * 0.5));
				Pieces.Add(MoveTemp(Piece.Value));
			}
			for (bool bJoined = true; bJoined;)
			{
				bJoined = false;
				for (int32 One = 0; One < Pieces.Num() && !bJoined; ++One)
				{
					for (int32 Other = One + 1; Other < Pieces.Num() && !bJoined; ++Other)
					{
						if (Boxes[One].Intersect(Boxes[Other]))
						{
							Pieces[One].Append(Pieces[Other]);
							Boxes[One] += Boxes[Other];
							Pieces.RemoveAtSwap(Other);
							Boxes.RemoveAtSwap(Other);
							bJoined = true;
						}
					}
				}
			}
			Groups.Append(MoveTemp(Pieces));
		}
		return Groups;
	};
	// More pieces than a body may have: the slices are let grow longer until it fits; the steps stay cut.
	double Longest = FMath::Max(static_cast<double>(ShapeHullSliceCm), BinCm);
	TArray<FAedirCut> Cuts = CutsFor(Longest);
	TArray<TArray<FVector>> Groups = Group(Cuts);
	for (int32 Tries = 0; (Groups.Num() > MostHulls || Cuts.Num() + 1 > ShapeHullMaxSlices) && Tries < 12; ++Tries)
	{
		Longest *= 1.35;
		Cuts = CutsFor(Longest);
		Groups = Group(Cuts);
	}
	const int32 Used = Cuts.Num() + 1;
	int32 HardCuts = 0;
	for (const FAedirCut& Cut : Cuts)
	{
		HardCuts += Cut.bHard ? 1 : 0;
	}

	const bool bWeapon = Def.ItemClass == EAedirItemClass::Weapon;
	const double Thinnest = bWeapon ? FMath::Max(WeaponLeastSolidThicknessCm, ShapeHullMinThicknessCm) : ShapeHullMinThicknessCm;
	const int32 Most = FMath::Max(ShapeHullPoints, 8);
	UBodySetup* Setup = NewObject<UBodySetup>(GetTransientPackage(), NAME_None, RF_Transient);
	Setup->BodySetupGuid = FGuid::NewGuid();
	Setup->bGenerateMirroredCollision = false;
	Setup->bDoubleSidedGeometry = true;
	Setup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	const auto AddHull = [&](const TArray<FVector>& Set)
	{
		if (Set.IsEmpty() || Setup->AggGeom.ConvexElems.Num() >= MostHulls)
		{
			return;
		}
		// The piece's furthest points every way and corner-wise, then an even share of the rest.
		TArray<FVector> Hull;
		static const FVector Ways[] = { FVector(1, 0, 0), FVector(-1, 0, 0), FVector(0, 1, 0), FVector(0, -1, 0), FVector(0, 0, 1), FVector(0, 0, -1),
			FVector(1, 1, 1), FVector(1, 1, -1), FVector(1, -1, 1), FVector(1, -1, -1), FVector(-1, 1, 1), FVector(-1, 1, -1), FVector(-1, -1, 1), FVector(-1, -1, -1) };
		for (const FVector& Way : Ways)
		{
			const FVector* Best = &Set[0];
			for (const FVector& Point : Set)
			{
				Best = FVector::DotProduct(Point, Way) > FVector::DotProduct(*Best, Way) ? &Point : Best;
			}
			Hull.AddUnique(*Best);
		}
		const int32 Rest = Most - Hull.Num();
		const int32 Step = Rest > 0 ? FMath::Max(Set.Num() / Rest, 1) : Set.Num();
		for (int32 Index = Step / 2; Index < Set.Num() && Hull.Num() < Most; Index += Step)
		{
			Hull.AddUnique(Set[Index]);
		}
		// Too thin a way, it is made as thick as the least a solid piece may be, evenly about its middle: each point is
		// set on the near face, grown out, and a twin set on the far face.
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const FBox Bounds(Hull);
			const double Thick = Bounds.GetSize()[Axis];
			if (Thick >= Thinnest)
			{
				continue;
			}
			const double Middle = Bounds.GetCenter()[Axis];
			const double Half = Thinnest * 0.5;
			const int32 Count = Hull.Num();
			for (int32 Index = 0; Index < Count; ++Index)
			{
				FVector Twin = Hull[Index];
				Hull[Index][Axis] = Middle + Half;
				Twin[Axis] = Middle - Half;
				Hull.Add(Twin);
			}
		}
		FKConvexElem Elem;
		Elem.VertexData.Reserve(Hull.Num());
		// In cm: the root carries no scale once it has this body (SetShapeBody), so nothing stretches the pieces.
		Elem.VertexData.Append(Hull);
		Elem.UpdateElemBox();
		Setup->AggGeom.ConvexElems.Add(MoveTemp(Elem));
	};

	for (const TArray<FVector>& Piece : Groups)
	{
		AddHull(Piece);
	}
	if (Setup->AggGeom.ConvexElems.IsEmpty())
	{
		return false;
	}
	Setup->bHasCookedCollisionData = true;
	Setup->InvalidatePhysicsData();
	Setup->CreatePhysicsMeshes();
	if (CVarAedirShapeHullLog.GetValueOnGameThread() != 0)
	{
		for (const FKConvexElem& Elem : Setup->AggGeom.ConvexElems)
		{
			const FBox Box = Elem.ElemBox;
			UE_LOG(LogAedir, Log, TEXT("[Shape] %s piece: along %.1f to %.1f, across %.1f to %.1f, up %.1f to %.1f cm, %d points"), *CatalogId.ToString(), Box.Min.X, Box.Max.X,
				Box.Min.Y, Box.Max.Y, Box.Min.Z, Box.Max.Z, Elem.VertexData.Num());
		}
	}
	Shaped.Add(CatalogId, TStrongObjectPtr<UBodySetup>(Setup));
	UE_LOG(LogAedir, Log, TEXT("[Shape] %s collides as its model in %d convex pieces from %d points, %.0f cm long in %d slices, %d of them cut where its section steps"), *CatalogId.ToString(), Setup->AggGeom.ConvexElems.Num(), Points.Num(), Length, Used, HardCuts);
	Body->SetShapeBody(Setup);
	Measure(Setup);
	return true;
}

void AAedirCatalogItem::SetLayeredOver(bool bOver)
{
	const FAedirItemDef* Def = UAedirItemCatalog::Find(CatalogId);
	if (!WornMesh || !Def || Def->WornLayerOutCm <= 0.f)
	{
		return;
	}
	const float Out = bOver ? Def->WornLayerOutCm : 0.f;
	for (int32 Slot = 0; Slot < WornMesh->GetNumMaterials(); ++Slot)
	{
		if (UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(WornMesh->GetMaterial(Slot)))
		{
			float Now = 0.f;
			if (Look->GetScalarParameterValue(TEXT("LayerOutCm"), Now) && Now != Out)
			{
				Look->SetScalarParameterValue(TEXT("LayerOutCm"), Out);
			}
		}
	}
}

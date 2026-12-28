#include "AedirCreature.h"
#include "Creature/AedirGestureComponent.h"
#include "Player/AedirPlayerCharacter.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/BodySetup.h"

#include "Creature/AedirWayFinder.h"

#include "Aedir.h"
#include "AedirGroupSubsystem.h"
#include "Combat/AedirCombatComponent.h"
#include "Items/AedirInteractionComponent.h"
#include "Creature/AedirRaceCatalog.h"
#include "AedirStatsComponent.h"
#include "Animation/AedirGaitComponent.h"
#include "Animation/AedirProceduralAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ClothingAsset.h"
#include "Graphics/AedirScannedMaterial.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirClothCutComponent.h"
#include "Items/AedirClothSoilComponent.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Math/RotationMatrix.h"
#include "Movement/AedirCharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"
#include "Physics/AedirBalanceComponent.h"
#include "Surface/AedirFootstepComponent.h"
#include "Wounds/AedirWoundComponent.h"

// The aged braies on trial, until one is chosen: read when a body is made.
static TAutoConsoleVariable<int32> CVarAedirBraiesAged(TEXT("aedir.BraiesAged"), 0, TEXT("Bodies made from now on wear braies of coarse yellowed linen (1), or the present ones (0)."));
static TAutoConsoleVariable<float> CVarAedirBraiesYellowing(TEXT("aedir.BraiesYellowing"), 1.f, TEXT("How yellow the aged braies have gone: 0 as woven, 0.5 a little, 1 middling, 1.6 much."));
static TAutoConsoleVariable<float> CVarAedirBraiesGrime(TEXT("aedir.BraiesGrime"), 0.6f, TEXT("How much grime lies in the aged braies' seat, thighs, band and hems (0 to 1)."));
static TAutoConsoleVariable<float> CVarAedirBraiesThreadMm(TEXT("aedir.BraiesThreadMm"), 1.75f, TEXT("How thick the aged braies' threads are, middle to middle (mm); the present linen's are 0.7."));
static TAutoConsoleVariable<float> CVarAedirBraiesVary(TEXT("aedir.BraiesVary"), 0.25f, TEXT("How far yellowing, grime and wear differ from person to person (share either way)."));
static TAutoConsoleVariable<int32> CVarAedirBraies(TEXT("aedir.Braies"), 1, TEXT("Every body wears its linen braies under all else (1), or goes bare under it (0), to look at the body itself."));
static TAutoConsoleVariable<int32> CVarAedirCordLog(TEXT("aedir.CordLog"), 0, TEXT("Log where the player's braies cord hangs as simulated, ten times a second (1), or not (0)."));
static TAutoConsoleVariable<int32> CVarAedirLinenDebug(TEXT("aedir.LinenDebug"), 0, TEXT("The braies show what their linen reads of the cut instead of the cloth: 1 worn (red), stained (green) and bent (blue); 2 the seams, the stitches and the frayed strip."));
static TAutoConsoleVariable<int32> CVarAedirClutchArmPass(TEXT("aedir.ClutchArmPass"), 1, TEXT("While a hand holds a wound, the body's arms and its own weapon pass each other (1), or push each other (0)."));
static TAutoConsoleVariable<int32> CVarAedirSelfCollision(TEXT("aedir.SelfCollision"), 1, TEXT("Whether a body stands against its own weapon and its arms against its trunk (1), or passes through them (0)."));

namespace
{
	const TCHAR* const AedirBraiesPath = TEXT("/Game/Megascans/3D_Assets/MedievalBraies/SK_MedievalBraies.SK_MedievalBraies");
	const TCHAR* const AedirLinenPath = TEXT("/Game/Aedir/Cloth/M_AedirLinen.M_AedirLinen");
	const TCHAR* const AedirLinenAgedPath = TEXT("/Game/Aedir/Cloth/M_AedirLinenAged.M_AedirLinenAged");
	const TCHAR* const AedirManBodyPath = TEXT("/Game/Aedir/Characters/MetaHuman/Build/MHC_AedirMan/Body/SKM_MHC_AedirMan_BodyMesh.SKM_MHC_AedirMan_BodyMesh");
	const TCHAR* const AedirManFaceAnimPath = TEXT("/Game/Aedir/Characters/MetaHuman/Common/Face/ABP_Face.ABP_Face_C");
	const TCHAR* const AedirManFacePath = TEXT("/Game/Aedir/Characters/MetaHuman/Build/MHC_AedirMan/Face/SKM_MHC_AedirMan_FaceMesh.SKM_MHC_AedirMan_FaceMesh");

	TAutoConsoleVariable<int32> CVarAedirBodyTrial(TEXT("aedir.BodyTrial"), 0,
		TEXT("Trial of the sculpted bodies, read as a body comes into the world: 0 the usual one, 1 thin, 2 middle, 3 strong. Set it before the map loads (-dpcvars=aedir.BodyTrial=1)."));

	// The trial's own copy of a part ("Body", "Face" or "Braies"), or none when the trial is off or was not made.
	USkeletalMesh* LoadBodyTrialPart(const TCHAR* Part)
	{
		static const TCHAR* const Builds[] = { TEXT("Thin"), TEXT("Middle"), TEXT("Strong") };
		const int32 Trial = CVarAedirBodyTrial.GetValueOnGameThread();
		if (Trial < 1 || Trial > static_cast<int32>(UE_ARRAY_COUNT(Builds)))
		{
			return nullptr;
		}
		const FString Name = FString::Printf(TEXT("SKM_BodyTrial_%s_%s"), Builds[Trial - 1], Part);
		return LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("/Game/Aedir/Characters/BodyTrial/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
}

namespace
{
	// The bit the hands of every body and what they hold share, so two hands can hold one grip.
	constexpr uint8 AedirHandMaskBit = 128;
	// The feet pass each other too: in a quick turn or a narrow step one foot brushes past the other, and catching there would
	// trip the walk. The legs above them stay solid.
	constexpr uint8 AedirFootMaskBit = 64;
}

namespace
{
	constexpr float AedirWalkProbeCm = 110.f;
	constexpr float AedirWayGoalMovedCm = 300.f;
	constexpr float AedirWayCheckSeconds = 0.5f;
	constexpr float AedirWayLookAheadCm = 1500.f;
	constexpr float AedirWayGroundUpCm = 300.f;
	constexpr float AedirWayGroundDownCm = 600.f;
	constexpr int32 AedirWayCellsPerFrame = 30;
	constexpr float AedirWayPointReachedCm = 70.f;
	constexpr float AedirWalkCheckSeconds = 0.8f;
	constexpr float AedirWalkStuckCm = 25.f;
	constexpr float AedirWalkDetourSeconds = 1.4f;
	constexpr float AedirWalkMaxDropCm = 200.f;
}

namespace
{
	TAutoConsoleVariable<int32> CVarAedirFaceAnimEarly(TEXT("aedir.FaceAnimEarly"), 0, TEXT("A new body's face has its animation from the start and is set up once (1), or is given it as the body enters play and is set up again (0)."));
}

AAedirCreature::AAedirCreature(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UAedirCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	bUseControllerRotationYaw = false;

	// The skin takes its own wounds and the blood running from them. What lies on the ground reaches only a few centimetres
	// up from it, so at most the soles standing in it take some.
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		Body->SetReceivesDecals(true);
	}

	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->bOrientRotationToMovement = false;
		Movement->bUseControllerDesiredRotation = false;
		// No higher than a leg lifts in a step: anything taller, the body would be left hanging on as the capsule went up.
		Movement->MaxStepHeight = 35.f;
	}

	Stats = CreateDefaultSubobject<UAedirStatsComponent>(TEXT("Stats"));
	Balance = CreateDefaultSubobject<UAedirBalanceComponent>(TEXT("Balance"));
	Gait = CreateDefaultSubobject<UAedirGaitComponent>(TEXT("Gait"));
	Interaction = CreateDefaultSubobject<UAedirInteractionComponent>(TEXT("Interaction"));
	Combat = CreateDefaultSubobject<UAedirCombatComponent>(TEXT("Combat"));
	ClothSoil = CreateDefaultSubobject<UAedirClothSoilComponent>(TEXT("ClothSoil"));
	ClothCut = CreateDefaultSubobject<UAedirClothCutComponent>(TEXT("ClothCut"));
	Footsteps = CreateDefaultSubobject<UAedirFootstepComponent>(TEXT("Footsteps"));
	Wounds = CreateDefaultSubobject<UAedirWoundComponent>(TEXT("Wounds"));
	Gesture = CreateDefaultSubobject<UAedirGestureComponent>(TEXT("Gesture"));

	// Everyone is a plain bald man in underwear made with MetaHuman, so tests read more clearly than with the mannequin; the
	// mannequin stays for a build without him.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> ManBody(AedirManBodyPath);
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> ManFace(AedirManFacePath);
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> DefaultBodyMesh(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));

	if (USkeletalMeshComponent* MeshComponent = GetMesh())
	{
		if (ManBody.Succeeded())
		{
			MeshComponent->SetSkeletalMeshAsset(ManBody.Object);
		}
		else if (DefaultBodyMesh.Succeeded())
		{
			MeshComponent->SetSkeletalMeshAsset(DefaultBodyMesh.Object);
		}
		MeshComponent->SetRelativeLocation(FVector(0.f, 0.f, -GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
		MeshComponent->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
		MeshComponent->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		MeshComponent->SetAnimInstanceClass(UAedirProceduralAnimInstance::StaticClass());
		MeshComponent->bEnableUpdateRateOptimizations = false;
		MeshComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		// Nothing listens for the body's overlaps (the capsule's are kept), and finding them for every bone's body each
		// time it moves cost about a millisecond a frame in a fight.
		MeshComponent->SetGenerateOverlapEvents(false);
	}
	Face = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Face"));
	Face->SetupAttachment(GetMesh());
	Face->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Face->SetGenerateOverlapEvents(false);
	Face->bUseAttachParentBound = true;
	if (ManFace.Succeeded() && ManBody.Succeeded())
	{
		Face->SetSkeletalMeshAsset(ManFace.Object);
		static ConstructorHelpers::FClassFinder<UAnimInstance> ManFaceAnim(AedirManFaceAnimPath);
		if (ManFaceAnim.Succeeded() && CVarAedirFaceAnimEarly.GetValueOnGameThread() != 0)
		{
			Face->SetAnimInstanceClass(ManFaceAnim.Class);
		}
	}
}

void AAedirCreature::UseManBody()
{
	USkeletalMesh* const TrialBody = LoadBodyTrialPart(TEXT("Body"));
	USkeletalMesh* const TrialFace = TrialBody ? LoadBodyTrialPart(TEXT("Face")) : nullptr;
	USkeletalMesh* Body = TrialBody ? TrialBody : LoadObject<USkeletalMesh>(nullptr, AedirManBodyPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (Body && GetMesh() && GetMesh()->GetSkeletalMeshAsset() != Body)
	{
		GetMesh()->SetSkeletalMeshAsset(Body);
	}
	if (Face && Body)
	{
		if (TrialFace)
		{
			Face->SetSkeletalMeshAsset(TrialFace);
		}
		if (!Face->GetSkeletalMeshAsset())
		{
			Face->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr, AedirManFacePath, nullptr, LOAD_NoWarn | LOAD_Quiet));
		}
		// The face runs its own animation, which takes the body's pose and curves and works the face's rig from the curves:
		// following the body's bones alone it would keep one look forever.
		if (!FaceAnim)
		{
			FaceAnim = LoadClass<UAnimInstance>(nullptr, AedirManFaceAnimPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		if (FaceAnim)
		{
			Face->SetLeaderPoseComponent(nullptr);
			// Already its own, it is not set up a second and third time.
			if (Face->GetAnimClass() != FaceAnim)
			{
				Face->SetAnimationMode(EAnimationMode::AnimationBlueprint);
				Face->SetAnimInstanceClass(FaceAnim);
			}
			// It takes the body's bones once physics has moved them: taken before, it copied the animated pose, and the head
			// stood upright where the pose had it while the struck or falling body bent and turned under it.
			if (bFaceAfterPhysics)
			{
				Face->SetTickGroup(TG_PostPhysics);
				Face->AddTickPrerequisiteComponent(GetMesh());
			}
		}
		else
		{
			Face->SetLeaderPoseComponent(GetMesh());
		}
	}
	// The body's lesser detail steps keep a fraction of its bones (122 and 40 of 198), and what is worn over it, the braies
	// and the clothes, hangs on the bones they let go: far off, or with less detail asked for, the clothes stood still while
	// the body moved under them, and the face's lesser steps tore its skin out of place. The body and face keep every bone.
	if (bFullBodyDetail)
	{
		GetMesh()->SetForcedLOD(1);
		if (Face)
		{
			Face->SetForcedLOD(1);
		}
	}
}

void AAedirCreature::ApplyBodyMask()
{
	USkeletalMeshComponent* Body = GetMesh();
	if (!Body)
	{
		return;
	}
	if (CVarAedirSelfCollision.GetValueOnGameThread() == 0)
	{
		Body->BodyInstance.SetMaskFilter(BodyMaskBit);
		for (FBodyInstance* Part : Body->Bodies)
		{
			if (Part)
			{
				Part->SetMaskFilter(BodyMaskBit);
			}
		}
		return;
	}
	// Nothing passes through a body, not even what it holds itself: the trunk, the arms and the legs stand against its own
	// weapon as against anyone's, and the arms against the trunk, as the physics asset pairs them. Only the hands pass each
	// other, so two hands can close on one grip, and the feet each other.
	Body->BodyInstance.SetMaskFilter(0);
	for (FBodyInstance* Part : Body->Bodies)
	{
		if (Part && Part->BodySetup.IsValid())
		{
			const FString Bone = Part->BodySetup->BoneName.ToString();
			// The hands carry the body's own bit as well: what this body holds passes through its own hands, which close on it,
			// and strikes everyone else's.
			Part->SetMaskFilter(Bone.StartsWith(TEXT("hand")) ? (AedirHandMaskBit | BodyMaskBit) : Bone.StartsWith(TEXT("foot")) || Bone.StartsWith(TEXT("ball")) ? AedirFootMaskBit
				: bArmsPassEachOther && (Bone.StartsWith(TEXT("lowerarm")) || Bone.StartsWith(TEXT("upperarm"))) ? BodyMaskBit : 0);
		}
	}
}

void AAedirCreature::SetArmsPassEachOther(bool bPass)
{
	bPass &= CVarAedirClutchArmPass.GetValueOnGameThread() != 0;
	if (bArmsPassEachOther != bPass)
	{
		bArmsPassEachOther = bPass;
		ApplyBodyMask();
	}
}

uint8 AAedirCreature::GetHeldMaskBit() const
{
	return BodyMaskBit;
}

void AAedirCreature::BeginPlay()
{
	UseManBody();
	Super::BeginPlay();
	if (CapsuleRadiusCm > 0.f && GetCapsuleComponent())
	{
		GetCapsuleComponent()->SetCapsuleRadius(FMath::Min(CapsuleRadiusCm, GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()), false);
	}

	// The body is solid to every other body, held weapon, corpse and loose thing: it is a physics body of its own, and only the
	// capsules, which carry the bodies about, pass through it.
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		Body->SetCollisionObjectType(ECC_PhysicsBody);
		Body->SetCollisionResponseToAllChannels(ECR_Block);
		Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}

	// The player's body has a bit of its own; the others share seven, so a weapon can tell its own body from anyone else's.
	static uint8 NextCreatureBit = 0;
	// Bits 64 and 128 are the feet's and the hands'; the others share the five between.
	BodyMaskBit = IsPlayerControlled() ? 1 : static_cast<uint8>(1 << (1 + NextCreatureBit++ % 5));
	ApplyBodyMask();

	// The braies, on a body that is drawn; a build without them goes in the body's own underwear.
	USkeletalMesh* BraiesModel = GetNetMode() != NM_DedicatedServer ? LoadObject<USkeletalMesh>(nullptr, AedirBraiesPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (USkeletalMesh* TrialBraies = BraiesModel ? LoadBodyTrialPart(TEXT("Braies")) : nullptr)
	{
		BraiesModel = TrialBraies;
	}
	if (BraiesModel && GetMesh())
	{
		Braies = NewObject<USkeletalMeshComponent>(this, TEXT("Braies"));
		Braies->SetSkeletalMeshAsset(BraiesModel);
		Braies->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Braies->SetupAttachment(GetMesh());
		Braies->RegisterComponent();
		Braies->SetLeaderPoseComponent(GetMesh());
		Braies->bUseAttachParentBound = true;
		Braies->SetVisibleInRayTracing(bBraiesInRayTracing);
		// The bow's cord is cloth, simulated with the clothes' cloth.
		Braies->bDisableClothSimulation = !AAedirCatalogItem::IsClothOn();
		ApplyBraiesLook();
		GetWorldTimerManager().SetTimer(BraiesTimer, this, &AAedirCreature::UpdateBraies, 0.25f, true, 0.f);
		GetWorldTimerManager().SetTimer(BraiesCordTimer, this, &AAedirCreature::LogBraiesCord, 0.1f, true);
	}

	ApplyAppearance();
	if (Stats)
	{
		Stats->OnStrengthChanged.AddDynamic(this, &AAedirCreature::ApplySizeScale);
		ApplySizeScale(Stats->GetSizeScale());
	}
}

void AAedirCreature::UpdateBraies()
{
	if (!Braies || !Interaction || !GetMesh())
	{
		return;
	}
	// The linen's debug view follows its console variable.
	if (UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(Braies->GetMaterial(0)))
	{
		Look->SetScalarParameterValue(TEXT("DebugLook"), static_cast<float>(CVarAedirLinenDebug.GetValueOnGameThread()));
		// Under a shirt the linen is drawn nearer the eye only down the legs, below the crotch, so the seat never shows
		// through the shirt hanging over it; the groin is under the shirt there anyway.
		const bool bUnderShirt = Interaction->GetArmorAt(TEXT("spine_01"), GetMesh()->GetBoneLocation(TEXT("spine_01")), EAedirDamageType::Blunt).bCovered;
		Look->SetScalarParameterValue(TEXT("NearerTopCm"), bUnderShirt ? BraiesNearerUnderShirtTopCm : BraiesNearerTopCm);
	}
	const bool bShown = CVarAedirBraies.GetValueOnGameThread() != 0 && !Interaction->GetArmorAt(TEXT("thigh_l"), GetMesh()->GetBoneLocation(TEXT("thigh_l")), EAedirDamageType::Blunt).bCovered;
	// A shirt is drawn out over the trousers' waist only while trousers are worn under it.
	for (AAedirItemActor* Worn : Interaction->GetWornItemsCopy())
	{
		if (AAedirCatalogItem* Garment = Cast<AAedirCatalogItem>(Worn))
		{
			Garment->SetLayeredOver(!bShown);
		}
	}
	if (Braies->IsVisible() != bShown)
	{
		Braies->SetVisibility(bShown);
		UE_LOG(LogAedir, Verbose, TEXT("[Braies] %s's braies %s"), *GetName(), bShown ? TEXT("show") : TEXT("are under what is worn"));
	}
}

void AAedirCreature::ApplyBraiesLook()
{
	UMaterialInterface* Linen = CVarAedirBraiesAged.GetValueOnGameThread() != 0 ? LoadObject<UMaterialInterface>(nullptr, AedirLinenAgedPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	const bool bAged = Linen != nullptr;
	if (!Linen)
	{
		Linen = LoadObject<UMaterialInterface>(nullptr, AedirLinenPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	if (!Braies)
	{
		return;
	}
	if (!Linen)
	{
		// A build without the linen wears the braies' own drawn weave (said once).
		static bool bSaid = false;
		UE_CLOG(!bSaid, LogAedir, Warning, TEXT("%s is missing: the braies wear their scanned material and do not show wet or dirt."), AedirLinenPath);
		bSaid = true;
		AedirScannedMaterial::Apply(Braies, TEXT("MedievalBraies"));
		return;
	}
	UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Linen, Braies);
	Look->SetVectorParameterValue(TEXT("Tint"), BraiesTint);
	Look->SetScalarParameterValue(TEXT("FrayAmount"), BraiesFray);
	if (bAged)
	{
		// The coarse weave's tile is 128 threads across. Each person's differ a little, the same for that person every time.
		const FRandomStream Person(static_cast<int32>(GetTypeHash(GetName())));
		const float Vary = FMath::Clamp(CVarAedirBraiesVary.GetValueOnGameThread(), 0.f, 1.f);
		Look->SetScalarParameterValue(TEXT("WeaveCm"), FMath::Max(CVarAedirBraiesThreadMm.GetValueOnGameThread(), 0.1f) * 12.8f);
		Look->SetScalarParameterValue(TEXT("Yellowing"), CVarAedirBraiesYellowing.GetValueOnGameThread() * (1.f + Person.FRandRange(-Vary, Vary)));
		Look->SetScalarParameterValue(TEXT("Grime"), CVarAedirBraiesGrime.GetValueOnGameThread() * (1.f + Person.FRandRange(-Vary, Vary)));
		Look->SetScalarParameterValue(TEXT("WearAmount"), BraiesWear * (1.f + Person.FRandRange(-Vary, Vary)));
	}
	else
	{
		Look->SetScalarParameterValue(TEXT("WeaveCm"), BraiesWeaveCm);
		Look->SetScalarParameterValue(TEXT("WeaveContrast"), BraiesWeaveContrast);
		Look->SetScalarParameterValue(TEXT("WearAmount"), BraiesWear);
		Look->SetScalarParameterValue(TEXT("StainAmount"), BraiesStain);
		Look->SetScalarParameterValue(TEXT("Fuzz"), BraiesFuzz);
	}
	Look->SetScalarParameterValue(TEXT("NearerCm"), BraiesNearerCm);
	Look->SetScalarParameterValue(TEXT("DebugLook"), static_cast<float>(CVarAedirLinenDebug.GetValueOnGameThread()));
	for (int32 Slot = 0; Slot < FMath::Max(Braies->GetNumMaterials(), 1); ++Slot)
	{
		Braies->SetMaterial(Slot, Look);
	}
	if (ClothCut)
	{
		ClothCut->DrawBraies();
	}
}

void AAedirCreature::LogBraiesCord()
{
	if (CVarAedirCordLog.GetValueOnGameThread() == 0 || !Braies || !GetMesh() || !IsPlayerControlled())
	{
		return;
	}
	// The cord's points as simulated, in the pelvis' own frame (x along the spine, the others across and through it): the
	// end hanging lowest, and the middle of them all; their change from line to line is the swing.
	const TMap<int32, FClothSimulData>& Sim = Braies->GetCurrentClothingData_GameThread();
	const FTransform Pelvis = GetMesh()->GetSocketTransform(TEXT("pelvis"));
	int32 Points = 0;
	FVector Mean = FVector::ZeroVector;
	FVector Lowest = FVector::ZeroVector;
	float LowestZ = TNumericLimits<float>::Max();
	for (const TPair<int32, FClothSimulData>& Entry : Sim)
	{
		// The simulation's points lie in its own space, which its transform takes to the world.
		for (const FVector3f& At : Entry.Value.Positions)
		{
			const FVector World = Entry.Value.Transform.TransformPosition((FVector)At);
			Mean += World;
			++Points;
			if (World.Z < LowestZ)
			{
				LowestZ = World.Z;
				Lowest = World;
			}
		}
	}
	// The stretch: along each point's way back to the knot over the cord, how much longer it is now than as made.
	const UClothingAssetCommon* Cloth = Braies->GetSkeletalMeshAsset() && !Braies->GetSkeletalMeshAsset()->GetMeshClothingAssets().IsEmpty()
		? Cast<UClothingAssetCommon>(Braies->GetSkeletalMeshAsset()->GetMeshClothingAssets()[0]) : nullptr;
	const FClothSimulData* Cord = Sim.Find(0);
	float Stretch = 0.f;
	float Longest = 0.f;
	if (Cloth && !Cloth->LodData.IsEmpty() && Cord && Cord->Positions.Num() == Cloth->LodData[0].PhysicalMeshData.Vertices.Num())
	{
		const TArray<FVector3f>& Made = Cloth->LodData[0].PhysicalMeshData.Vertices;
		if (BraiesCordWay.Num() != Made.Num())
		{
			// The knot: where the most points crowd within a centimetre; the ways from it over the cord's edges, shortest first.
			TArray<TArray<int32>> Next;
			Next.SetNum(Made.Num());
			const TArray<uint32>& Corners = Cloth->LodData[0].PhysicalMeshData.Indices;
			for (int32 Corner = 0; Corner + 2 < Corners.Num(); Corner += 3)
			{
				for (int32 Side = 0; Side < 3; ++Side)
				{
					Next[Corners[Corner + Side]].AddUnique(Corners[Corner + (Side + 1) % 3]);
					Next[Corners[Corner + (Side + 1) % 3]].AddUnique(Corners[Corner + Side]);
				}
			}
			int32 Crowded = 0;
			FVector3f Knot = FVector3f::ZeroVector;
			for (const FVector3f& At : Made)
			{
				int32 Near = 0;
				FVector3f Sum = FVector3f::ZeroVector;
				for (const FVector3f& Other : Made)
				{
					if (FVector3f::DistSquared(At, Other) < 1.f)
					{
						++Near;
						Sum += Other;
					}
				}
				if (Near > Crowded)
				{
					Crowded = Near;
					Knot = Sum / static_cast<float>(Near);
				}
			}
			BraiesCordWay.Init(INDEX_NONE, Made.Num());
			BraiesCordMade.Init(TNumericLimits<float>::Max(), Made.Num());
			TArray<bool> Done;
			Done.Init(false, Made.Num());
			for (int32 Point = 0; Point < Made.Num(); ++Point)
			{
				BraiesCordMade[Point] = FVector3f::Dist(Made[Point], Knot) < 0.9f ? 0.f : BraiesCordMade[Point];
			}
			for (int32 Round = 0; Round < Made.Num(); ++Round)
			{
				int32 Nearest = INDEX_NONE;
				for (int32 Point = 0; Point < Made.Num(); ++Point)
				{
					Nearest = !Done[Point] && BraiesCordMade[Point] < TNumericLimits<float>::Max() && (Nearest == INDEX_NONE || BraiesCordMade[Point] < BraiesCordMade[Nearest]) ? Point : Nearest;
				}
				if (Nearest == INDEX_NONE)
				{
					break;
				}
				Done[Nearest] = true;
				for (const int32 Other : Next[Nearest])
				{
					const float Way = BraiesCordMade[Nearest] + FVector3f::Dist(Made[Nearest], Made[Other]);
					if (Way < BraiesCordMade[Other])
					{
						BraiesCordMade[Other] = Way;
						BraiesCordWay[Other] = Nearest;
					}
				}
			}
		}
		for (int32 Point = 0; Point < BraiesCordWay.Num(); ++Point)
		{
			if (BraiesCordWay[Point] == INDEX_NONE || BraiesCordMade[Point] == TNumericLimits<float>::Max())
			{
				continue;
			}
			float Now = 0.f;
			for (int32 At = Point; BraiesCordWay[At] != INDEX_NONE; At = BraiesCordWay[At])
			{
				Now += FVector3f::Dist(Cord->Positions[At], Cord->Positions[BraiesCordWay[At]]);
			}
			Stretch = FMath::Max(Stretch, Now - BraiesCordMade[Point]);
			Longest = FMath::Max(Longest, BraiesCordMade[Point]);
		}
	}
	if (Points == 0)
	{
		UE_LOG(LogAedir, Display, TEXT("[Cord] no cord simulated (cloth disabled %d, simulation %d)"), Braies->bDisableClothSimulation ? 1 : 0, Braies->GetClothingSimulation() ? 1 : 0);
		return;
	}
	Mean /= Points;
	UE_LOG(LogAedir, Display, TEXT("[Cord] t %.2f points %d end %s middle %s speed %.0f yaw %.1f stretch %.2f of %.1f cm"), GetWorld()->GetTimeSeconds(), Points,
		*Pelvis.InverseTransformPosition(Lowest).ToCompactString(), *Pelvis.InverseTransformPosition(Mean).ToCompactString(), GetVelocity().Size2D(), GetActorRotation().Yaw,
		Stretch, Longest);
}

void AAedirCreature::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AAedirCreature, GroupId);
	DOREPLIFETIME(AAedirCreature, CarriedWeight);
	DOREPLIFETIME(AAedirCreature, RaceId);
}

void AAedirCreature::SetGroupId_Implementation(FName NewGroupId)
{
	GroupId = NewGroupId;
	OnGroupIdChanged.Broadcast(GroupId);
}

void AAedirCreature::SetRace_Implementation(FName NewRaceId)
{
	const FAedirRaceDef* Race = UAedirRaceCatalog::Find(NewRaceId);
	if (!Race)
	{
		UE_LOG(LogAedir, Warning, TEXT("Unknown race %s"), *NewRaceId.ToString());
		return;
	}

	if (Stats)
	{
		Stats->ApplyRace(*Race);
	}

	RaceId = Race->Id;
	OnRaceChanged.Broadcast(RaceId);
}

FText AAedirCreature::GetRaceDisplayName() const
{
	const FAedirRaceDef* Race = UAedirRaceCatalog::Find(RaceId);
	return Race ? Race->DisplayName : FText::GetEmpty();
}

EAedirRelation AAedirCreature::GetRelationTo(const AAedirCreature* Other) const
{
	const UWorld* World = GetWorld();
	const UAedirGroupSubsystem* Subsystem = World ? World->GetSubsystem<UAedirGroupSubsystem>() : nullptr;
	if (!Other || !Subsystem)
	{
		return EAedirRelation::Neutral;
	}

	return Subsystem->GetRelation(GroupId, Other->GroupId);
}

bool AAedirCreature::IsEnemyOf(const AAedirCreature* Other) const
{
	return GetRelationTo(Other) == EAedirRelation::Enemy;
}

bool AAedirCreature::IsFriendOf(const AAedirCreature* Other) const
{
	return Other && Other != this && (Other->GroupId == GroupId || GetRelationTo(Other) == EAedirRelation::Ally);
}

float AAedirCreature::ReceiveCreatureDamage(float Amount, EAedirHarm Harm)
{
	if (!HasAuthority() || !Stats)
	{
		return 0.f;
	}

	const float Applied = Stats->ApplyDamage(Amount, Harm);
	// The one who plays it feels a blow that hurt it.
	if (AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(this))
	{
		Player->ShakeViewFromHurt(Applied);
	}
	return Applied;
}

float AAedirCreature::GetCarriedWeight() const
{
	return CarriedWeight;
}

void AAedirCreature::SetCarriedWeight(float NewCarriedWeight)
{
	if (!HasAuthority())
	{
		return;
	}

	CarriedWeight = FMath::Max(0.f, NewCarriedWeight);
}

float AAedirCreature::GetCarryCapacity() const
{
	return Stats ? Stats->GetCarryCapacity() : 0.f;
}

void AAedirCreature::MoveLocal(FVector2D Input)
{
	const FRotator BaseRotation = Controller ? GetControlRotation() : GetActorRotation();
	const FRotationMatrix YawMatrix(FRotator(0.f, BaseRotation.Yaw, 0.f));

	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::X), static_cast<float>(Input.Y));
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::Y), static_cast<float>(Input.X));
}

void AAedirCreature::TurnBodyTo(float Yaw, float DeltaSeconds, float TurnDegreesPerSecond)
{
	SetActorRotation(FMath::RInterpConstantTo(FRotator(0.f, GetActorRotation().Yaw, 0.f), FRotator(0.f, Yaw, 0.f), DeltaSeconds, TurnDegreesPerSecond));
}

FVector AAedirCreature::SteerAlongWay(const FVector& Goal, float DeltaSeconds)
{
	UWorld* World = GetWorld();
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, HalfHeight);

	if (FVector::DistSquared2D(Goal, WayGoal) > FMath::Square(AedirWayGoalMovedCm))
	{
		WayPoints.Reset();
		WaySearch.Reset();
		WayGoal = Goal;
		WayCheckTimer = 0.f;
	}

	WayCheckTimer -= DeltaSeconds;
	if (WayCheckTimer <= 0.f)
	{
		WayCheckTimer = AedirWayCheckSeconds;
		// Far off, only the stretch ahead counts: it is looked at again when it gets there.
		FVector Target = Goal;
		const float Far = static_cast<float>(FVector::Dist2D(Feet, Goal));
		if (Far > AedirWayLookAheadCm)
		{
			Target = Feet + (Goal - Feet).GetSafeNormal2D() * AedirWayLookAheadCm;
		}
		FVector TargetGround;
		const bool bGround = FAedirWayFinder::FindGround(World, Target, AedirWayGroundUpCm, AedirWayGroundDownCm, this, TargetGround);
		if (bGround && FAedirWayFinder::CanWalkStraight(World, Feet, TargetGround, this))
		{
			WayPoints.Reset();
			WaySearch.Reset();
			return Goal;
		}
		if (WayPoints.IsEmpty() && !WaySearch.IsValid())
		{
			FVector GoalGround = Goal;
			FAedirWayFinder::FindGround(World, Goal, AedirWayGroundUpCm, AedirWayGroundDownCm, this, GoalGround);
			WaySearch = MakeShared<FAedirWayFinder>();
			WaySearch->Begin(World, Feet, GoalGround, this);
		}
	}

	if (WaySearch.IsValid() && WaySearch->Step(AedirWayCellsPerFrame))
	{
		WayPoints = WaySearch->GetPoints();
		WaySearch.Reset();
	}

	while (!WayPoints.IsEmpty() && FVector::DistSquared2D(WayPoints[0], Feet) < FMath::Square(AedirWayPointReachedCm))
	{
		WayPoints.RemoveAt(0);
	}
	return WayPoints.IsEmpty() ? Goal : WayPoints[0] + FVector(0.f, 0.f, HalfHeight);
}

void AAedirCreature::WalkTowards(const FVector& FinalGoal, float DeltaSeconds, float TurnDegreesPerSecond)
{
	const FVector Goal = SteerAlongWay(FinalGoal, DeltaSeconds);
	const FVector From = GetActorLocation();
	WalkCheckTimer += DeltaSeconds;
	if (WalkCheckTimer >= AedirWalkCheckSeconds)
	{
		if (FVector::DistSquared2D(From, WalkCheckLocation) < AedirWalkStuckCm * AedirWalkStuckCm && WalkDetourSeconds <= 0.f)
		{
			WalkDetourSeconds = AedirWalkDetourSeconds;
			WalkDetourYaw = FMath::RandBool() ? 90.f : -90.f;
			// The way it was on does not work out after all.
			WayPoints.Reset();
			WayCheckTimer = AedirWalkDetourSeconds;
		}
		WalkCheckLocation = From;
		WalkCheckTimer = 0.f;
	}
	WalkDetourSeconds = FMath::Max(WalkDetourSeconds - DeltaSeconds, 0.f);

	// A goal taken from a body thrown about by physics can be broken for a frame; a broken direction would break the probes.
	if (Goal.ContainsNaN() || From.ContainsNaN() || FVector::DistSquared2D(Goal, From) < 1.f)
	{
		return;
	}
	const float GoalYaw = static_cast<float>((Goal - From).Rotation().Yaw) + (WalkDetourSeconds > 0.f ? WalkDetourYaw : 0.f);
	if (!FMath::IsFinite(GoalYaw))
	{
		return;
	}
	const float FeetZ = static_cast<float>(From.Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirWalkProbe), false, this);
	UWorld* World = GetWorld();

	// The first way that is near the wanted one and has ground under it and nothing in front of it.
	float WalkYaw = GoalYaw;
	for (const float Offset : { 0.f, 35.f, -35.f, 70.f, -70.f, 110.f, -110.f, 150.f, -150.f })
	{
		const FVector Way = FRotator(0.f, GoalYaw + Offset, 0.f).Vector();
		const FVector Ahead = From + Way * AedirWalkProbeCm;
		FHitResult Hit;
		const bool bWall = World->LineTraceSingleByChannel(Hit, From, Ahead, ECC_Visibility, Params);
		const bool bGround = World->LineTraceSingleByChannel(Hit, Ahead, FVector(Ahead.X, Ahead.Y, FeetZ - AedirWalkMaxDropCm), ECC_Visibility, Params);
		if (!bWall && bGround)
		{
			WalkYaw = GoalYaw + Offset;
			AddMovementInput(Way, 1.f);
			break;
		}
	}
	TurnBodyTo(WalkYaw, DeltaSeconds, TurnDegreesPerSecond);
}

void AAedirCreature::SetWantsToRun(bool bWantsToRun)
{
	if (UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement()))
	{
		Movement->SetWantsToRun(bWantsToRun);
	}
}

void AAedirCreature::SetWantsToCrouch(bool bWantsToCrouch)
{
	if (bWantsToCrouch)
	{
		Crouch();
	}
	else
	{
		UnCrouch();
	}
}

void AAedirCreature::StartJump()
{
	if (bIsCrouched)
	{
		UnCrouch();
		return;
	}

	// A jump starts with a short crouch; the movement component fires the jump once it is over.
	if (UAedirCharacterMovementComponent* AedirMovement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement()))
	{
		if (AedirMovement->BeginJumpWindup())
		{
			return;
		}
	}

	Jump();
}

void AAedirCreature::StopJump()
{
	StopJumping();
}

void AAedirCreature::SetWantsFightStance(bool bWantsFightStance)
{
	if (UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement()))
	{
		Movement->SetWantsFightStance(bWantsFightStance);
	}
}

bool AAedirCreature::IsRunning() const
{
	const UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement());
	return Movement && Movement->IsRunningNow();
}

bool AAedirCreature::IsInFightStance() const
{
	const UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement());
	return Movement && Movement->bWantsFightStance;
}

static TAutoConsoleVariable<int32> CVarAedirBodySizeVariation(TEXT("aedir.BodySizeVariation"), 1, TEXT("Every body a little taller or shorter by its name (1) or all of one height (0)."));

static TAutoConsoleVariable<int32> CVarAedirBodySizeScale(TEXT("aedir.BodySizeScale"), 1, TEXT("Bodies sized by their strength and race (1) or all of one size (0)."));

void AAedirCreature::ApplySizeScale(float NewSizeScale)
{
	ApplyStrengthShape();
	if (CVarAedirBodySizeScale.GetValueOnGameThread() == 0)
	{
		SetActorScale3D(FVector::OneVector);
		return;
	}
	SetActorScale3D(FVector(NewSizeScale * AppearanceHeight));
}

void AAedirCreature::ApplyStrengthShape()
{
	USkeletalMeshComponent* Body = GetMesh();
	const USkeletalMesh* BodyMesh = Body ? Body->GetSkeletalMeshAsset() : nullptr;
	if (CVarAedirBodyTrial.GetValueOnGameThread() > 0)
	{
		// The trial's bodies are whole shapes of their own: neither the morph nor the thickened bones come on top of them.
		if (Stats)
		{
			Stats->bBulkFromShape = true;
		}
		return;
	}
	const bool bHasMorph = BodyMesh && !StrengthMorphName.IsNone() && BodyMesh->FindMorphTarget(StrengthMorphName) != nullptr;
	if (Stats)
	{
		Stats->bBulkFromShape = bHasMorph;
	}
	if (!bHasMorph)
	{
		return;
	}
	const float Share = Stats ? Stats->GetStrengthShare() : 0.f;
	const float Weight = FMath::Clamp(Share + (AppearanceBulk - 1.f) * AppearanceBulkMorphShare, 0.f, 1.f);
	Body->SetMorphTarget(StrengthMorphName, Weight, false);
	if (Face && Face->GetSkeletalMeshAsset() && Face->GetSkeletalMeshAsset()->FindMorphTarget(StrengthMorphName))
	{
		Face->SetMorphTarget(StrengthMorphName, Weight, false);
	}
	// What is worn over the body (the braies, the garments of worn items) follows the body's pose but not its morph
	// weights, so each piece carrying the morph is given the same weight.
	TArray<USceneComponent*> Worn;
	Body->GetChildrenComponents(true, Worn);
	for (USceneComponent* Child : Worn)
	{
		USkeletalMeshComponent* Piece = Cast<USkeletalMeshComponent>(Child);
		if (Piece && Piece != Face && Piece->GetSkeletalMeshAsset() && Piece->GetSkeletalMeshAsset()->FindMorphTarget(StrengthMorphName))
		{
			Piece->SetMorphTarget(StrengthMorphName, Weight, false);
		}
	}
}

void AAedirCreature::ApplyAppearance()
{
	// Drawn from the body's own name, so the same person looks the same every time: a little taller or shorter, a little
	// heavier or slighter in build than strength alone makes them, and a skin of its own.
	static const FLinearColor Skins[] = {
		FLinearColor(0.93f, 0.76f, 0.64f), FLinearColor(0.86f, 0.66f, 0.52f), FLinearColor(0.76f, 0.56f, 0.42f), FLinearColor(0.62f, 0.44f, 0.32f),
		FLinearColor(0.47f, 0.32f, 0.23f), FLinearColor(0.34f, 0.23f, 0.17f), FLinearColor(0.96f, 0.82f, 0.72f), FLinearColor(0.80f, 0.62f, 0.50f) };
	FRandomStream Random(static_cast<int32>(GetTypeHash(GetName())));
	AppearanceHeight = Random.FRandRange(0.95f, 1.05f);
	if (CVarAedirBodySizeVariation.GetValueOnGameThread() == 0)
	{
		AppearanceHeight = 1.f;
	}
	AppearanceBulk = Random.FRandRange(0.92f, 1.08f);
	SkinTint = Skins[Random.RandHelper(UE_ARRAY_COUNT(Skins))] * Random.FRandRange(0.94f, 1.06f);
	SkinTint.A = 1.f;
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInstanceDynamic* Skin = Body->CreateDynamicMaterialInstance(Slot))
			{
				Skin->SetVectorParameterValue(TEXT("Tint"), SkinTint);
			}
		}
	}
}

void AAedirCreature::OnRep_GroupId()
{
	OnGroupIdChanged.Broadcast(GroupId);
}

void AAedirCreature::OnRep_RaceId()
{
	OnRaceChanged.Broadcast(RaceId);
}

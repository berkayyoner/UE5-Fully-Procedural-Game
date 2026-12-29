#include "Game/AedirVillage.h"

#include "Aedir.h"
#include "Game/AedirDoor.h"
#include "Game/AedirSceneryActors.h"
#include "Game/AedirVillageSettings.h"
#include "Game/AedirWorldDresser.h"
#include "Game/AedirWorldPlan.h"
#include "Graphics/AedirFoliageSubsystem.h"
#include "Graphics/AedirScannedMaterial.h"
#include "Player/AedirPlayerCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "KismetProceduralMeshLibrary.h"
#include "LandscapeProxy.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "ProceduralMeshComponent.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "TimerManager.h"
#include "Weather/AedirWindSubsystem.h"

const FName UAedirVillageSubsystem::VillagerSpotTag(TEXT("AedirVillagerSpot"));

namespace
{
	const TCHAR* const VillageScanned = TEXT("/Game/Megascans/3D_Assets/");
	const TCHAR* const VillageMaskPath = TEXT("/Game/Aedir/Materials/Landscape/T_AedirGroundMask.T_AedirGroundMask");
	const TCHAR* const VillageSmokePath = TEXT("/Game/Aedir/Materials/M_AedirHearthSmoke.M_AedirHearthSmoke");
	const TCHAR* const VillageManyPath = TEXT("/Game/Aedir/Materials/M_AedirScannedMany.M_AedirScannedMany");
	const FName VillageTag(TEXT("AedirVillage"));
	// Nothing within this of the camp's middle is ever moved: the tests stand there.
	constexpr float CampKeepCm = 2200.f;

	// The ground mask: a square of cells over the middle of the land, as M_AedirLandscape reads it (AedirGroundMaskRect).
	constexpr int32 MaskSize = 2048;
	constexpr float MaskOriginCm = -25600.f;
	constexpr float MaskCellCm = 51200.f / MaskSize;
	// The four grounds painted (trodden earth, mud, dry soil, stone) are the texture's red, green, blue and alpha, which lie in
	// a cell of it in the order blue, green, red, alpha: the byte each ground is kept in.
	constexpr int32 MaskByte[4] = { 2, 1, 0, 3 };

	// The timber-frame walls of the kit, a storey high, from a pace wide to three.
	const TCHAR* const VillageWalls[] = { TEXT("MedievalModularWall1x2MA"), TEXT("MedievalModularWall15x2M"),
		TEXT("MedievalModularWall2x2MD"), TEXT("MedievalModularWall2x2MG"), TEXT("MedievalModularWall2x2MH"), TEXT("MedievalModularWall3x2M") };
	// The squared timber posts, rafters and beams are cut from.
	const TCHAR* const VillageTimber = TEXT("OldWoodenBoards/SM_WoodenPlank_01");
	const TCHAR* const VillageStones[] = { TEXT("MossyStonesPack/SM_MossyStonesPack_00"), TEXT("MossyStonesPack/SM_MossyStonesPack_01"),
		TEXT("MossyStonesPack/SM_MossyStonesPack_02"), TEXT("MossyStonesPack/SM_MossyStonesPack_03") };

	// The wattle hurdle's own length without the ends of its rods, and how much of its stakes goes into the ground (cm).
	constexpr float WattleCm = 200.f;
	constexpr float WattleSunkCm = 20.f;

	FVector2D Perp(const FVector2D& V) { return FVector2D(-V.Y, V.X); }
	FVector2D Dir(float Radians) { return FVector2D(FMath::Cos(Radians), FMath::Sin(Radians)); }
	float YawOf(const FVector2D& V) { return FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X)); }

	// How far a point is from a line of points, and how far along it the nearest point lies (cm).
	float DistanceToLine(const TArray<FVector2D>& Points, const FVector2D& P)
	{
		float Best = UE_BIG_NUMBER;
		for (int32 Index = 0; Index + 1 < Points.Num(); ++Index)
		{
			const FVector2D A = Points[Index];
			const FVector2D AB = Points[Index + 1] - A;
			const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / FMath::Max(AB.SizeSquared(), 1.0), 0.0, 1.0);
			Best = FMath::Min(Best, static_cast<float>(FVector2D::Distance(P, A + AB * T)));
		}
		return Best;
	}

	// Within a turned rectangle: how far outside its edge a point is (cm, below zero inside).
	float OutsidePlot(const FVector2D& P, const FVector2D& Middle, const FVector2D& Along, float HalfLength, float HalfWidth)
	{
		const FVector2D D = P - Middle;
		const float X = FMath::Abs(static_cast<float>(FVector2D::DotProduct(D, Along))) - HalfLength;
		const float Y = FMath::Abs(static_cast<float>(FVector2D::DotProduct(D, Perp(Along)))) - HalfWidth;
		return FMath::Max(X, Y);
	}

	float Noise(const FVector2D& Cm, float ScaleCm, float Offset)
	{
		return FMath::PerlinNoise2D(Cm / ScaleCm + FVector2D(Offset, Offset * 0.61f)) * 0.5f + 0.5f;
	}

	// A model's flat size: how long it is along its longest flat side, whether that side is its Y, and how thick across.
	struct FFlatSize
	{
		float Along = 100.f;
		float Across = 10.f;
		float Height = 100.f;
		bool bAlongY = false;
	};
	FFlatSize FlatSize(const UStaticMesh* Mesh)
	{
		FFlatSize Out;
		if (Mesh)
		{
			const FVector Size = Mesh->GetBoundingBox().GetSize();
			Out.bAlongY = Size.Y > Size.X;
			Out.Along = static_cast<float>(FMath::Max(Size.X, Size.Y));
			Out.Across = static_cast<float>(FMath::Min(Size.X, Size.Y));
			Out.Height = static_cast<float>(Size.Z);
		}
		return Out;
	}

	// Where a model goes so that the middle of its flat bounds, at its foot, lands on a point: turned to run along Along,
	// scaled by Scale in its own axes (along, across, up).
	FTransform PlaceOnFoot(const UStaticMesh* Mesh, const FVector& Foot, const FVector2D& Along, const FVector& AlongAcrossUp)
	{
		const FFlatSize Flat = FlatSize(Mesh);
		const FBox Box = Mesh->GetBoundingBox();
		const FRotator Turn(0.f, YawOf(Along) - (Flat.bAlongY ? 90.f : 0.f), 0.f);
		const FVector Scale = Flat.bAlongY ? FVector(AlongAcrossUp.Y, AlongAcrossUp.X, AlongAcrossUp.Z) : AlongAcrossUp;
		const FVector Pivot(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
		return FTransform(Turn, Foot - Turn.RotateVector(Pivot * Scale), Scale);
	}
}

void UAedirVillageSubsystem::Deinitialize()
{
	// The mask is the landscape's own texture: left clean for the editor once play ends.
	if (MaskTexture && MaskTexture->GetResource())
	{
		uint8* Clean = static_cast<uint8*>(FMemory::MallocZeroed(MaskSize * MaskSize * 4));
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, MaskSize, MaskSize);
		MaskTexture->UpdateTextureRegions(0, 1, Region, MaskSize * 4, 4, Clean, [](uint8* Data, const FUpdateTextureRegion2D* Regions) { FMemory::Free(Data); delete Regions; });
	}
	Super::Deinitialize();
}

float UAedirVillageSubsystem::GroundZ(const FVector2D& Cm) const
{
	for (TActorIterator<ALandscapeProxy> It(GetWorld()); It; ++It)
	{
		if (const TOptional<float> Height = It->GetHeightAtLocation(FVector(Cm, 0.0)))
		{
			return Height.GetValue();
		}
	}
	return 0.f;
}

void UAedirVillageSubsystem::RiseOver(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm, float& OutLow, float& OutHigh) const
{
	OutLow = UE_BIG_NUMBER;
	OutHigh = -UE_BIG_NUMBER;
	constexpr int32 Steps = 6;
	for (int32 X = 0; X <= Steps; ++X)
	{
		for (int32 Y = 0; Y <= Steps; ++Y)
		{
			const FVector2D P = Middle + Along * FMath::Lerp(-HalfLengthCm, HalfLengthCm, X / float(Steps)) + Perp(Along) * FMath::Lerp(-HalfDepthCm, HalfDepthCm, Y / float(Steps));
			const float Z = GroundZ(P);
			OutLow = FMath::Min(OutLow, Z);
			OutHigh = FMath::Max(OutHigh, Z);
		}
	}
}

int32 UAedirVillageSubsystem::CountObstacles(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm, TArray<AActor*>* OutRemovable, TMap<FString, int32>* OutBlockers) const
{
	UWorld* World = GetWorld();
	const float Z = GroundZ(Middle);
	TArray<FOverlapResult> Hits;
	FCollisionObjectQueryParams Types;
	Types.AddObjectTypesToQuery(ECC_WorldStatic);
	Types.AddObjectTypesToQuery(ECC_WorldDynamic);
	Types.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirVillageSite), false);
	World->OverlapMultiByObjectType(Hits, FVector(Middle, Z + 230.f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), Types,
		FCollisionShape::MakeBox(FVector(HalfLengthCm, HalfDepthCm, 200.f)), Params);
	TSet<TPair<const UPrimitiveComponent*, int32>> Seen;
	for (const FOverlapResult& Hit : Hits)
	{
		AActor* Owner = Hit.GetActor();
		const UPrimitiveComponent* Component = Hit.GetComponent();
		if (!Component || !Owner || Owner->IsA<ALandscapeProxy>() || Owner == Village || Owner->IsA<APawn>() || Owner->ActorHasTag(VillageTag)
			|| (Owner->ActorHasTag(UAedirFoliageSubsystem::MeadowTag) && !Component->ComponentHasTag(UAedirFoliageSubsystem::TrunkTag)))
		{
			continue;
		}
		// Only what stops a body stands in the way: not the reach of a trigger, a sound or the weather.
		if (Component->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
		{
			continue;
		}
		// A loose rock or log the scenery scattered over the open land, well out from the camp, is taken up from where the
		// village stands; a tree, anything big, and everything by the camp (where the tests stand) is never moved.
		const float Radius = static_cast<float>(Owner->GetComponentsBoundingBox().GetExtent().Size2D());
		if (OutRemovable && Owner->IsA<AStaticMeshActor>() && Radius < 350.f && FVector2D::Distance(FVector2D(Owner->GetActorLocation()), CampCm) > CampKeepCm)
		{
			OutRemovable->AddUnique(Owner);
			continue;
		}
		if (OutBlockers)
		{
			++OutBlockers->FindOrAdd(FString::Printf(TEXT("%s, %s, of %s, reaching %.0f m"), *Component->GetClass()->GetName(), *Component->GetCollisionProfileName().ToString(),
				Component->ComponentHasTag(UAedirFoliageSubsystem::TrunkTag) ? TEXT("a tree") : *Owner->GetClass()->GetName(), Component->Bounds.SphereRadius / 100.f));
		}
		Seen.Add(TPair<const UPrimitiveComponent*, int32>(Component, Hit.ItemIndex));
	}
	return Seen.Num();
}

int32 UAedirVillageSubsystem::ClearFootprint(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm)
{
	TArray<AActor*> Loose;
	CountObstacles(Middle, Along, HalfLengthCm, HalfDepthCm, &Loose);
	for (AActor* Actor : Loose)
	{
		UE_LOG(LogAedir, Log, TEXT("[Village] took up %s from (%.0f, %.0f) m, where the village stands."), *Actor->GetName(), Actor->GetActorLocation().X / 100.f, Actor->GetActorLocation().Y / 100.f);
		Actor->Destroy();
	}
	return Loose.Num();
}

bool UAedirVillageSubsystem::IsFootprintClear(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm) const
{
	TArray<AActor*> Loose;
	return CountObstacles(Middle, Along, HalfLengthCm, HalfDepthCm, &Loose) == 0;
}

bool UAedirVillageSubsystem::KeepsClear(const FVector2D& Cm, float MarginCm) const
{
	if (OutsidePlot(Cm, PenMiddle, PenX, PenHalfCm + ShedDepthCm, PenHalfCm + ShedDepthCm) < MarginCm)
	{
		return true;
	}
	if (FVector2D::Distance(Cm, GreenCm) < GreenRadiusCm + 1200.f + MarginCm)
	{
		return true;
	}
	for (const FHouse& House : Houses)
	{
		if (OutsidePlot(Cm, House.Middle, Perp(House.Front), House.LengthCm * 0.5f + 300.f, House.DepthCm * 0.5f + 300.f) < MarginCm)
		{
			return true;
		}
	}
	for (const FPlot& Plot : Fields)
	{
		if (OutsidePlot(Cm, Plot.Middle, Plot.Along, Plot.HalfLengthCm, Plot.HalfWidthCm) < MarginCm)
		{
			return true;
		}
	}
	for (const FPlot& Plot : Gardens)
	{
		if (OutsidePlot(Cm, Plot.Middle, Plot.Along, Plot.HalfLengthCm, Plot.HalfWidthCm) < MarginCm)
		{
			return true;
		}
	}
	for (const FLine* Line : { &Lane, &Road })
	{
		if (Line->Points.Num() > 1 && DistanceToLine(Line->Points, Cm) < Line->HalfWidthCm + MarginCm)
		{
			return true;
		}
	}
	return false;
}

UStaticMesh* UAedirVillageSubsystem::Kit(const TCHAR* Name) const
{
	FString Folder = Name;
	FString Path;
	if (Folder.Contains(TEXT("/")))
	{
		FString Asset;
		Folder.Split(TEXT("/"), &Folder, &Asset);
		Path = FString::Printf(TEXT("%s%s/%s.%s"), VillageScanned, *Folder, *Asset, *Asset);
	}
	else
	{
		Path = FString::Printf(TEXT("%s%s/SM_%s.SM_%s"), VillageScanned, Name, Name, Name);
	}
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UE_CLOG(!Mesh, LogAedir, Warning, TEXT("[Village] model %s is missing."), *Path);
	return Mesh;
}

void UAedirVillageSubsystem::Dress(UMeshComponent* Piece, const UStaticMesh* Mesh)
{
	// A scanned model wears its folder's own maps on the scanned material, one material to a folder however many pieces wear
	// it. The kit's walls came with material instances of a master the project does not have; they are not kept.
	if (!Mesh->GetPathName().StartsWith(VillageScanned))
	{
		return;
	}
	FString Folder = AedirScannedMaterial::FolderOfPath(Mesh->GetPathName());
	// The boards the village is timbered with are weathered greyer than the scan.
	Folder = Folder == TEXT("OldWoodenBoards") ? FString(AAedirDoor::TimberFolder) : Folder;
	// Pieces drawn many at once need the copy of the scanned material made for that.
	const bool bMany = Piece->IsA<UInstancedStaticMeshComponent>();
	const FString Key = Folder + (bMany ? TEXT("|many") : TEXT(""));
	TObjectPtr<UMaterialInterface>* Found = Dressings.Find(Key);
	if (!Found)
	{
		UMaterialInterface* Made = AedirScannedMaterial::Make(Village, Folder, false, bMany ? VillageManyPath : nullptr);
		Made = Made ? Made : AedirScannedMaterial::Make(Village, AedirScannedMaterial::FolderOfPath(Mesh->GetPathName()), false, bMany ? VillageManyPath : nullptr);
		UE_CLOG(!Made, LogAedir, Warning, TEXT("[Village] %s has no maps of its own: it keeps the material it came with."), *Mesh->GetName());
		Found = &Dressings.Add(Key, Made);
	}
	if (UMaterialInterface* Scanned = *Found)
	{
		for (int32 Slot = 0; Slot < FMath::Max(Piece->GetNumMaterials(), 1); ++Slot)
		{
			Piece->SetMaterial(Slot, Scanned);
		}
	}
}

UStaticMeshComponent* UAedirVillageSubsystem::AddMesh(UStaticMesh* Mesh, const FTransform& Where)
{
	if (!Mesh || !Village)
	{
		return nullptr;
	}
	UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(Village);
	Piece->SetStaticMesh(Mesh);
	Piece->SetMobility(EComponentMobility::Static);
	Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Piece->SetCanEverAffectNavigation(false);
	Piece->SetupAttachment(Village->GetRootComponent());
	Piece->SetWorldTransform(Where);
	Piece->RegisterComponent();
	Dress(Piece, Mesh);
	return Piece;
}

UInstancedStaticMeshComponent* UAedirVillageSubsystem::Instances(UStaticMesh* Mesh)
{
	if (!Mesh || !Village)
	{
		return nullptr;
	}
	if (TObjectPtr<UInstancedStaticMeshComponent>* Found = InstancesByMesh.Find(Mesh))
	{
		return *Found;
	}
	UInstancedStaticMeshComponent* Many = NewObject<UInstancedStaticMeshComponent>(Village);
	Many->SetStaticMesh(Mesh);
	Many->SetMobility(EComponentMobility::Static);
	Many->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Many->SetCanEverAffectNavigation(false);
	Many->SetupAttachment(Village->GetRootComponent());
	Many->RegisterComponent();
	Dress(Many, Mesh);
	InstancesByMesh.Add(Mesh, Many);
	return Many;
}

void UAedirVillageSubsystem::AddRise(const FVector2D& Edge, const FVector2D& Out, float TopZ, float HeightCm, float HalfWidthCm)
{
	if (HeightCm < 0.5f)
	{
		return;
	}
	const float Steep = FMath::DegreesToRadians(UAedirVillageSettings::Get().StepSlopeDegrees);
	constexpr float HalfThick = 4.f;
	// Its foot goes on a little into the ground.
	const float Long = HeightCm / FMath::Sin(Steep) + 10.f;
	// Its top end stands just proud of the edge: a body coming up it never meets the edge's upright side.
	TopZ += 2.f;
	const FVector Down = FVector(Out * FMath::Cos(Steep), -FMath::Sin(Steep));
	const FVector Up = FVector(Out * FMath::Sin(Steep), FMath::Cos(Steep));
	UBoxComponent* Rise = AddStop(FVector(Edge, TopZ) + Down * (Long * 0.5f) - Up * HalfThick, FRotationMatrix::MakeFromXZ(Down, Up).ToQuat(), FVector(Long * 0.5f, HalfWidthCm, HalfThick), false);
	Rise->SetCollisionResponseToAllChannels(ECR_Ignore);
	Rise->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Rise->SetCanEverAffectNavigation(false);
}

UBoxComponent* UAedirVillageSubsystem::AddStop(const FVector& Middle, const FQuat& Turn, const FVector& Extent, bool bBlocksCamera)
{
	UBoxComponent* Stop = NewObject<UBoxComponent>(Village);
	Stop->SetMobility(EComponentMobility::Static);
	Stop->SetBoxExtent(Extent.ComponentMax(FVector(1.f)));
	Stop->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	if (!bBlocksCamera)
	{
		Stop->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}
	Stop->SetCanEverAffectNavigation(true);
	Stop->SetHiddenInGame(true);
	Stop->SetupAttachment(Village->GetRootComponent());
	Stop->SetWorldLocationAndRotation(Middle, Turn);
	Stop->RegisterComponent();
	return Stop;
}

UStaticMeshComponent* UAedirVillageSubsystem::AddProp(const TCHAR* Name, const FVector2D& At, float Yaw, float Scale, bool bStop, float Z)
{
	UStaticMesh* Mesh = Kit(Name);
	if (!Mesh)
	{
		return nullptr;
	}
	const float Ground = Z == TNumericLimits<float>::Lowest() ? GroundZ(At) : Z;
	const FTransform Where = PlaceOnFoot(Mesh, FVector(At, Ground - 2.f * Scale), Dir(FMath::DegreesToRadians(Yaw)), FVector(Scale));
	UStaticMeshComponent* Piece = AddMesh(Mesh, Where);
	if (Piece && bStop)
	{
		// A box round it as it stands: the scanned models carry no shapes of their own to stop a body.
		const FBox Box = Mesh->GetBoundingBox();
		const FVector Extent = Box.GetExtent() * Where.GetScale3D();
		AddStop(Where.TransformPosition(Box.GetCenter()), Where.GetRotation(), Extent, false);
	}
	return Piece;
}

namespace
{
	// Where a long piece goes to run from A to B, as thick as ThicknessCm across.
	FTransform LayAlong(const UStaticMesh* Mesh, const FVector& A, const FVector& B, float ThicknessCm)
	{
		const FBox Box = Mesh->GetBoundingBox();
		const FVector Size = Box.GetSize();
		// Its longest axis is laid from A to B.
		const int32 Long = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : (Size.Y >= Size.Z ? 1 : 2);
		const float Length = static_cast<float>(FVector::Distance(A, B));
		FVector Scale(ThicknessCm / FMath::Max(static_cast<float>(Size.X), 1.f), ThicknessCm / FMath::Max(static_cast<float>(Size.Y), 1.f), ThicknessCm / FMath::Max(static_cast<float>(Size.Z), 1.f));
		Scale[Long] = Length / FMath::Max(static_cast<float>(Size[Long]), 1.f);
		const FVector Way = (B - A).GetSafeNormal();
		const FVector LocalLong = Long == 0 ? FVector::ForwardVector : (Long == 1 ? FVector::RightVector : FVector::UpVector);
		const FQuat Turn = FQuat::FindBetweenNormals(LocalLong, Way);
		return FTransform(Turn, (A + B) * 0.5f - Turn.RotateVector(Box.GetCenter() * Scale), Scale);
	}
}

UStaticMeshComponent* UAedirVillageSubsystem::AddBeam(UStaticMesh* Mesh, const FVector& A, const FVector& B, float ThicknessCm)
{
	return Mesh ? AddMesh(Mesh, LayAlong(Mesh, A, B, ThicknessCm)) : nullptr;
}

void UAedirVillageSubsystem::AddPole(UStaticMesh* Mesh, const FVector& A, const FVector& B, float ThicknessCm)
{
	if (UInstancedStaticMeshComponent* Many = Instances(Mesh))
	{
		Many->AddInstance(LayAlong(Mesh, A, B, ThicknessCm), true);
	}
}

void UAedirVillageSubsystem::AddTwoFaced(UStaticMesh* Mesh, const FVector& Foot, const FVector2D& Along, const FVector& Scale)
{
	// The kit has one face to a wall and nothing behind it: the same piece mirrored through the wall is its inner face, so
	// every timber and window lies in the same place on both.
	AddMesh(Mesh, PlaceOnFoot(Mesh, Foot, Along, Scale));
	AddMesh(Mesh, PlaceOnFoot(Mesh, Foot, Along, FVector(Scale.X, -Scale.Y, Scale.Z)));
}

float UAedirVillageSubsystem::AddWall(const FVector2D& From, const FVector2D& To, const FVector2D& Outward, float Z, FRandomStream& Random)
{
	// The kit's walls show their face to their own Y: the wall is laid from whichever end turns that outwards.
	const bool bAlong = FVector2D::DotProduct(Perp(To - From), Outward) > 0.0;
	const FVector2D A = bAlong ? From : To;
	const FVector2D B = bAlong ? To : From;
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	const float Length = static_cast<float>(FVector2D::Distance(A, B));
	// The kit piece nearest the length, among those within a tenth of the best, chosen by chance.
	TArray<TPair<UStaticMesh*, float>> Fits;
	float BestFit = UE_BIG_NUMBER;
	for (const TCHAR* Name : VillageWalls)
	{
		if (UStaticMesh* Mesh = Kit(Name))
		{
			const float Stretch = Length / FMath::Max(FlatSize(Mesh).Along * S.KitScale, 1.f);
			const float Fit = FMath::Abs(FMath::Loge(Stretch));
			Fits.Add({ Mesh, Fit });
			BestFit = FMath::Min(BestFit, Fit);
		}
	}
	Fits.RemoveAll([BestFit](const TPair<UStaticMesh*, float>& One) { return One.Value > BestFit + 0.1f; });
	if (Fits.IsEmpty())
	{
		return 0.f;
	}
	UStaticMesh* Mesh = Fits[Random.RandHelper(Fits.Num())].Key;
	const FFlatSize Flat = FlatSize(Mesh);
	const FVector2D Along = (B - A).GetSafeNormal();
	// Every wall of a house to one height, whatever its piece was scanned at, so the roof and the gables sit on all of them.
	const float Height = 200.f * S.KitScale;
	const FVector Scale(Length / FMath::Max(Flat.Along, 1.f), S.KitScale, Height / FMath::Max(Flat.Height, 1.f));
	AddTwoFaced(Mesh, FVector((A + B) * 0.5f, Z), Along, Scale);
	const float Thick = FMath::Max(Flat.Across * S.KitScale, 18.f);
	// What stops bodies is the wall as it stands, from the lowest ground under it to its top.
	AddStop(FVector((A + B) * 0.5f, Z + Height * 0.5f - 30.f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), FVector(Length * 0.5f, Thick * 0.5f, Height * 0.5f + 30.f), true);
	return Height;
}

UMaterialInterface* UAedirVillageSubsystem::Thatch()
{
	if (!ThatchMaterial)
	{
		ThatchMaterial = AedirScannedMaterial::Make(Village, TEXT("ThatchRoof"), true);
	}
	return ThatchMaterial;
}

UMaterialInterface* UAedirVillageSubsystem::Hay()
{
	if (!HayMaterial)
	{
		HayMaterial = AedirScannedMaterial::Make(Village, TEXT("HayPile"), true);
	}
	return HayMaterial;
}

void UAedirVillageSubsystem::AddThatch(const FTransform& Frame, float LengthCm, float DepthCm, float WallTopCm, float RiseCm, bool bOneSlope)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	UProceduralMeshComponent* Roof = NewObject<UProceduralMeshComponent>(Village);
	Roof->SetupAttachment(Village->GetRootComponent());
	Roof->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Roof->SetCanEverAffectNavigation(false);
	Roof->RegisterComponent();
	Roof->SetWorldTransform(Frame);
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FProcMeshTangent> Tangents;
	const float Tile = S.ThatchTileCm;
	// A sheet of straw Columns by Rows cells, its corners and texture (in cm) given by the two shares across it, facing Out.
	// Its normals are read off the sheet itself, so lumps and rounded edges are lit as they lie.
	const auto Sheet = [&](int32 Columns, int32 Rows, const FVector& Out, TFunctionRef<FVector(float, float)> At, TFunctionRef<FVector2D(float, float)> Cloth)
	{
		const int32 Base = Verts.Num();
		const float StepU = 1.f / Columns;
		const float StepV = 1.f / Rows;
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const float U = Column * StepU;
				const float V = Row * StepV;
				const FVector AlongU = At(FMath::Min(U + StepU, 1.f), V) - At(FMath::Max(U - StepU, 0.f), V);
				const FVector AlongV = At(U, FMath::Min(V + StepV, 1.f)) - At(U, FMath::Max(V - StepV, 0.f));
				FVector Normal = FVector::CrossProduct(AlongU, AlongV).GetSafeNormal();
				Normal = Normal.IsNearlyZero() ? Out : (FVector::DotProduct(Normal, Out) < 0.0 ? -Normal : Normal);
				Verts.Add(At(U, V));
				Normals.Add(Normal);
				UVs.Add(Cloth(U, V) / Tile);
				Tangents.Add(FProcMeshTangent(AlongU.GetSafeNormal(), false));
			}
		}
		const FVector Middle = At(0.5f, 0.5f);
		const bool bFlip = FVector::DotProduct(FVector::CrossProduct(At(0.5f + StepU, 0.5f) - Middle, At(0.5f, 0.5f + StepV) - Middle), Out) < 0.0;
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 A = Base + Row * (Columns + 1) + Column;
				const int32 B = A + 1;
				const int32 C = A + Columns + 1;
				const int32 D = C + 1;
				if (bFlip)
				{
					Tris.Append({ A, B, C, B, D, C });
				}
				else
				{
					Tris.Append({ A, C, B, B, C, D });
				}
			}
		}
	};
	const float HalfDepth = DepthCm * 0.5f;
	const float Pitch = FMath::Atan2(RiseCm, bOneSlope ? DepthCm : HalfDepth);
	const float Eave = S.ThatchEaveOverhangCm;
	const float X0 = -LengthCm * 0.5f - S.ThatchGableOverhangCm;
	const float X1 = LengthCm * 0.5f + S.ThatchGableOverhangCm;
	const float Length = X1 - X0;
	const float Thick = S.ThatchThicknessCm;
	// No two roofs lumpy alike: the noise is read where the house stands.
	const FVector2D Here(Frame.GetLocation().X * 0.013, Frame.GetLocation().Y * 0.013);
	const auto Lump = [&Here](float Along, float Down, float ScaleCm) { return static_cast<float>(FMath::PerlinNoise2D(Here + FVector2D(Along, Down) / ScaleCm)); };
	// The ridge hangs a little between the gables, the rest of the roof with it, less and less towards the eaves.
	const auto Sag = [&S](float U, float Down) { return -S.ThatchSagCm * (1.f - FMath::Square(2.f * U - 1.f)) * (1.f - 0.6f * Down); };
	UStaticMesh* Pole = Kit(VillageTimber);
	const int32 Columns = FMath::Clamp(FMath::RoundToInt(Length / 9.f), 6, 170);
	FRandomStream Loose(GetTypeHash(Here));
	// One loose straw, narrowing to its tip, seen from both sides.
	const auto Stalk = [&](const FVector& Root, const FVector& Way, float Long, float Droop)
	{
		const FVector Side = FVector::CrossProduct(Way, Loose.VRand()).GetSafeNormal() * (S.ThatchStrawWideCm * Loose.FRandRange(0.35f, 0.65f));
		const FVector Mid = Root + Way * Long * 0.55f - FVector(0.f, 0.f, Droop * 0.3f);
		const FVector Tip = Root + Way * Long - FVector(0.f, 0.f, Droop);
		const FVector2D From(Loose.FRandRange(0.f, 900.f), Loose.FRandRange(0.f, 900.f));
		const FVector Facing = FVector::CrossProduct(Side, Way).GetSafeNormal();
		for (const float Face : { 1.f, -1.f })
		{
			const int32 A = Verts.Num();
			Verts.Append({ Root - Side, Root + Side, Mid - Side * 0.8f, Mid + Side * 0.8f, Tip });
			UVs.Append({ From / Tile, (From + FVector2D(1.0, 0.0)) / Tile, (From + FVector2D(0.0, Long * 0.55f)) / Tile, (From + FVector2D(1.0, Long * 0.55f)) / Tile, (From + FVector2D(0.5, Long)) / Tile });
			for (int32 Corner = 0; Corner < 5; ++Corner)
			{
				Normals.Add(Facing * Face);
				Tangents.Add(FProcMeshTangent(Side.GetSafeNormal(), false));
			}
			if (Face > 0.f)
			{
				Tris.Append({ A, A + 2, A + 1, A + 1, A + 2, A + 3, A + 2, A + 4, A + 3 });
			}
			else
			{
				Tris.Append({ A, A + 1, A + 2, A + 1, A + 3, A + 2, A + 2, A + 3, A + 4 });
			}
		}
	};
	// Straws standing out of a cut end that runs Long cm, its points given by the share along it and the share from its upper to its lower edge.
	const auto Fray = [&](float Long, const FVector& Out, TFunctionRef<FVector(float, float)> At, float Share)
	{
		const int32 Many = FMath::RoundToInt(Long * 0.01f * S.ThatchStrawsPerMetre * Share);
		for (int32 Index = 0; Index < Many; ++Index)
		{
			const float U = Loose.FRand();
			// In tufts, and most of them low, where the ends have worked loose.
			if (Loose.FRand() > 0.75f + 0.9f * Lump(U * Long, 4100.f, 17.f))
			{
				continue;
			}
			const float V = 1.f - FMath::Square(Loose.FRand()) * 0.95f;
			const bool bHangs = Loose.FRand() < S.ThatchHangingShare;
			const float Reach = bHangs ? Loose.FRandRange(0.4f, 1.f) * S.ThatchHangingMostCm : FMath::Lerp(static_cast<float>(S.ThatchStrawLongMinMaxCm.X), static_cast<float>(S.ThatchStrawLongMinMaxCm.Y), FMath::Square(Loose.FRand()));
			const FVector Way = (Out + Loose.VRand() * 0.4f - FVector(0.f, 0.f, bHangs ? 1.1f : 0.15f)).GetSafeNormal();
			Stalk(At(U, V) - Way * 3.f, Way, Reach + 3.f, Reach * (bHangs ? 0.25f : 0.12f));
		}
	};

	const auto Slope = [&](float Side)
	{
		const float RidgeY = bOneSlope ? -HalfDepth * Side : 0.f;
		const float RidgeZ = WallTopCm + RiseCm;
		const FVector Out = FVector(0.f, FMath::Sin(Pitch) * Side, FMath::Cos(Pitch));
		const FVector Down = FVector(0.f, FMath::Cos(Pitch) * Side, -FMath::Sin(Pitch));
		const float Reach = (HalfDepth + Eave - RidgeY * Side) / FMath::Cos(Pitch);
		// Cut by hand: long shallow waves, both edges of the cut together, and small unevenness of each edge's own.
		const auto RaggedEnd = [&](float X, float Edge)
		{
			return (Lump(X, 600.f * Side, 150.f) * 0.6f + Lump(X, Edge, 34.f) * 0.25f + Lump(X, Edge + 50.f, 11.f) * 0.2f) * S.ThatchRaggedCm;
		};
		// The underside's face, and the outside's: thick straw, lumpy, its lowest ends ragged and rounded over.
		const auto Under = [&](float U, float V)
		{
			const float Ragged = V > 0.98f ? RaggedEnd(X0 + U * Length, 700.f * Side) : 0.f;
			return FVector(X0 + U * Length, RidgeY, RidgeZ + Sag(U, V)) + Down * (V * Reach + Ragged);
		};
		const auto Over = [&](float U, float V)
		{
			const float X = X0 + U * Length;
			const float Run = V * Reach;
			const float Swell = (Lump(X, Run + 900.f * Side, 130.f) * 0.7f + Lump(X, Run + 300.f * Side, 38.f) * 0.3f) * S.ThatchLumpCm;
			const float Round = 1.f - 0.3f * FMath::Square(FMath::Clamp((V * Reach - (Reach - Thick * 0.8f)) / (Thick * 0.8f), 0.f, 1.f));
			const float GableRound = 1.f - 0.2f * FMath::Square(FMath::Clamp(1.f - FMath::Min(U, 1.f - U) * Length / (Thick * 0.7f), 0.f, 1.f));
			const float Ragged = V > 0.98f ? RaggedEnd(X, 500.f * Side) : 0.f;
			// At the ridge the two slopes' outsides meet over its middle.
			const float Meet = bOneSlope ? 0.f : FMath::Tan(Pitch) * Thick * FMath::Max(0.f, 1.f - V * 6.f);
			return FVector(X, RidgeY, RidgeZ + Sag(U, V)) + Down * (Run + Ragged - Meet) + Out * ((Thick + Swell) * Round * GableRound);
		};
		const int32 Rows = FMath::Clamp(FMath::RoundToInt(Reach / 24.f), 4, 40);
		Sheet(Columns, Rows, Out, Over, [&](float U, float V)
		{
			// The straw's texture wanders a little over the roof.
			const float X = U * Length;
			const float Run = V * Reach;
			return FVector2D(X + Lump(X, Run + 2100.f * Side, 340.f) * S.ThatchWanderCm, Run + Lump(X + 700.f, Run + 2600.f * Side, 340.f) * S.ThatchWanderCm + 53.f * Side);
		});
		Sheet(Columns, 6, -Out, Under, [&](float U, float V) { return FVector2D(U * Length + 37.f, V * Reach); });
		// The cut ends of the straw at the eave and up the two gables.
		// Swelling out between its edges and uneven, the texture's straws shortened to their ends.
		const auto Cut = [&](float U, float V)
		{
			const float X = U * Length;
			const float Swell = FMath::Sin(V * UE_PI) * S.ThatchEndSwellCm * (1.f + 1.2f * Lump(X, V * 30.f + 1700.f * Side, 14.f));
			return FVector(FMath::Lerp(Over(U, 1.f), Under(U, 1.f), static_cast<double>(V)) + Down * Swell);
		};
		Sheet(Columns, 6, Down, Cut, [&](float U, float V) { return FVector2D(U * Length, V * Thick * 3.f); });
		Fray(Length, Down, Cut, 1.f);
		for (const float End : { 0.f, 1.f })
		{
			Fray(Reach, FVector(End > 0.5f ? 0.9f : -0.9f, 0.f, 0.f) + Down * 0.45f, [&](float U, float V) { return FMath::Lerp(Over(End, U), Under(End, U), static_cast<double>(V)); }, 0.6f);
		}
		for (const float End : { 0.f, 1.f })
		{
			Sheet(Rows, 1, FVector(End > 0.5f ? 1.f : -1.f, 0.f, 0.f), [&](float U, float V) { return FMath::Lerp(Over(End, U), Under(End, U), static_cast<double>(V)); },
				[&](float U, float V) { return FVector2D(V * Thick * 3.f, U * Reach); });
		}
		if (bOneSlope)
		{
			Sheet(Columns, 1, -Down, [&](float U, float V) { return FMath::Lerp(Over(U, 0.f), Under(U, 0.f), static_cast<double>(V)); }, [&](float U, float V) { return FVector2D(U * Length, V * Thick); });
		}
		// The rafters the straw is tied to, seen from inside and at the eaves.
		const int32 Rafters = FMath::Max(2, FMath::RoundToInt(LengthCm / FMath::Max(S.RafterSpacingCm, 30.f)));
		for (int32 Index = 0; Index <= Rafters; ++Index)
		{
			const float U = (Index / float(Rafters) * (LengthCm - 24.f) + 12.f + S.ThatchGableOverhangCm) / Length;
			const FVector Lower = -Out * (S.RafterThicknessCm * 0.45f);
			AddPole(Pole, Frame.TransformPosition(Under(U, 0.f) + Lower), Frame.TransformPosition(Under(U, 0.96f) + Lower), S.RafterThicknessCm);
		}
		// What stops a thrown thing or a body on the roof: a slab along the slope.
		const FVector Middle = Frame.TransformPosition(FVector(0.f, RidgeY, RidgeZ) + Down * Reach * 0.5f + Out * Thick * 0.5f);
		const FQuat Tilt = Frame.GetRotation() * FQuat(FVector::ForwardVector, -Pitch * Side);
		AddStop(Middle, Tilt, FVector(Length * 0.5f, Reach * 0.5f, Thick * 0.5f), true);
	};
	Slope(1.f);
	if (!bOneSlope)
	{
		Slope(-1.f);
		// The ridge bound in a thick saddle of straw laid over where the two slopes meet, its skirts ragged.
		const float Peak = WallTopCm + RiseCm + Thick / FMath::Cos(Pitch);
		const float Skirt = S.ThatchThicknessCm * 1.5f;
		const auto Saddle = [&](float U, float V)
		{
			const float X = X0 + 4.f + U * (Length - 8.f);
			const float Side = V < 0.5f ? -1.f : 1.f;
			const float Far = FMath::Abs(V * 2.f - 1.f);
			const float Run = Far * (Skirt + Lump(X, 1500.f * Side, 24.f) * S.ThatchRaggedCm * 1.6f * Far);
			// Rounded over the top: lowered most at the very peak, where the slopes would meet in an edge.
			const float Top = -FMath::Square(1.f - FMath::Min(Far * 2.5f, 1.f)) * Thick * 0.3f;
			const float Fat = S.ThatchLumpCm + 5.f - 4.f * Far * Far * Far;
			return FVector(X, Side * Run * FMath::Cos(Pitch) + Side * Far * FMath::Sin(Pitch) * Fat, Peak + Sag(U, 0.f) - Run * FMath::Sin(Pitch) + Top + FMath::Cos(Pitch) * Fat + Lump(X, 1200.f, 60.f) * 3.f);
		};
		Sheet(Columns, 12, FVector::UpVector, Saddle, [&](float U, float V) { return FVector2D(U * Length + 61.f, V * Skirt * 2.f); });
		// Crossed sticks pinned over the ridge hold the saddle down.
		const int32 Pairs = FMath::Max(2, FMath::RoundToInt(LengthCm / FMath::Max(S.RidgeStickSpacingCm, 40.f)));
		for (int32 Index = 0; Index < Pairs; ++Index)
		{
			const float U = (Index + 0.5f) / Pairs;
			const float X = X0 + U * Length;
			const float Top = Peak + Sag(U, 0.f) + S.ThatchLumpCm;
			for (const float Side : { -1.f, 1.f })
			{
				const FVector Foot(X + Side * 4.f, Side * Skirt * 0.95f * FMath::Cos(Pitch), Top - Skirt * 0.95f * FMath::Sin(Pitch) + 12.f);
				const FVector Tip(X + Side * 4.f, -Side * 24.f, Top + 34.f + Lump(X, 40.f * Side, 30.f) * 14.f);
				AddPole(Pole, Frame.TransformPosition(Foot), Frame.TransformPosition(Tip), S.RidgeStickCm);
			}
		}
	}
	Roof->CreateMeshSection(0, Verts, Tris, Normals, UVs, TArray<FColor>(), Tangents, false);
	if (UMaterialInterface* Straw = Thatch())
	{
		Roof->SetMaterial(0, Straw);
	}
}

void UAedirVillageSubsystem::AddHayHeap(const FVector2D& At, float RadiusCm, float HeightCm, FRandomStream& Random)
{
	UProceduralMeshComponent* Heap = NewObject<UProceduralMeshComponent>(Village);
	Heap->SetupAttachment(Village->GetRootComponent());
	Heap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Heap->SetCanEverAffectNavigation(false);
	Heap->RegisterComponent();
	const float Ground = GroundZ(At) - 8.f;
	Heap->SetWorldLocation(FVector(At, Ground));
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	constexpr int32 Around = 20;
	constexpr int32 Rings = 8;
	const float Lump = Random.FRandRange(0.f, 10.f);
	// A dome a little lumpy and slumped, its texture wrapped round it.
	for (int32 Ring = 0; Ring <= Rings; ++Ring)
	{
		const float T = Ring / float(Rings);
		const float Elevation = T * UE_HALF_PI;
		for (int32 Step = 0; Step <= Around; ++Step)
		{
			const float Angle = Step / float(Around) * UE_TWO_PI;
			const float Wobble = 1.f + 0.12f * (FMath::PerlinNoise2D(FVector2D(Angle * 1.3f + Lump, T * 2.f)));
			const float R = RadiusCm * FMath::Cos(Elevation) * Wobble * (1.f + 0.15f * (1.f - T));
			const float Z = HeightCm * FMath::Pow(FMath::Sin(Elevation), 0.8f);
			const FVector P(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, Z);
			Verts.Add(P);
			Normals.Add(FVector(FMath::Cos(Angle) * FMath::Cos(Elevation) * HeightCm, FMath::Sin(Angle) * FMath::Cos(Elevation) * HeightCm, FMath::Sin(Elevation) * RadiusCm).GetSafeNormal());
			// The scan of a hay pile is a round patch in the middle of its map: laid over the heap from its top outwards.
			UVs.Add(FVector2D(0.47, 0.47) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * (1.f - T) * 0.21f);
		}
	}
	for (int32 Ring = 0; Ring < Rings; ++Ring)
	{
		for (int32 Step = 0; Step < Around; ++Step)
		{
			const int32 A = Ring * (Around + 1) + Step;
			const int32 B = A + Around + 1;
			Tris.Append({ A, B, A + 1, A + 1, B, B + 1 });
		}
	}
	Heap->CreateMeshSection(0, Verts, Tris, Normals, UVs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	if (UMaterialInterface* Straw = Hay())
	{
		Heap->SetMaterial(0, Straw);
	}
	AddStop(FVector(At, Ground + HeightCm * 0.4f), FQuat::Identity, FVector(RadiusCm * 0.75f, RadiusCm * 0.75f, HeightCm * 0.4f), false);
}

void UAedirVillageSubsystem::AddWoodpile(const FVector2D& At, const FVector2D& Along, float LengthCm, FRandomStream& Random)
{
	UStaticMesh* Logs = Kit(TEXT("Firewood"));
	if (!Logs)
	{
		return;
	}
	const FFlatSize Flat = FlatSize(Logs);
	const float Ground = GroundZ(At);
	// The split logs lie across the pile, their cut ends showing, row upon row, each row set in the hollows of the last.
	const float Size = UAedirVillageSettings::Get().LogLengthCm / FMath::Max(Flat.Along, 1.f);
	const float Wide = FMath::Max(Flat.Across * Size, 5.f);
	const float Layer = FMath::Max(Flat.Height * Size * 0.88f, 5.f);
	const int32 PerRow = FMath::Clamp(FMath::RoundToInt(LengthCm / Wide), 1, 40);
	const int32 Rows = FMath::Clamp(FMath::RoundToInt(105.f / Layer), 2, 10);
	UInstancedStaticMeshComponent* Pile = Instances(Logs);
	TArray<FTransform> Placed;
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		// The upper rows are used up a little from one end.
		const int32 Count = FMath::Max(1, PerRow - (Row >= Rows - 2 ? (Row - Rows + 3) * PerRow / 7 : 0));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Offset = (Index - (PerRow - 1) * 0.5f + (Row % 2 ? 0.5f : 0.f)) * Wide;
			const FVector2D P = At + Along * Offset + Perp(Along) * Random.FRandRange(-5.f, 5.f);
			const FVector2D Way = Perp(Along) * (Random.FRand() < 0.5f ? 1.0 : -1.0) + Along * Random.FRandRange(-0.08f, 0.08f);
			Placed.Add(PlaceOnFoot(Logs, FVector(P, Ground + Row * Layer - 3.f), Way.GetSafeNormal(), FVector(Size, Size * Random.FRandRange(0.95f, 1.25f), Size * Random.FRandRange(0.9f, 1.1f))));
		}
	}
	if (Pile)
	{
		Pile->AddInstances(Placed, false, true, false);
	}
	AddStop(FVector(At, Ground + Rows * Layer * 0.5f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), FVector(LengthCm * 0.5f, Flat.Along * Size * 0.5f, Rows * Layer * 0.5f), false);
}

// Seconds between two looks at the wind for the smoke.
static constexpr float SmokeLookSeconds = 0.05f;

void UAedirVillageSubsystem::AddSmoke(const FVector& At, float Scale)
{
	// Drawn on a card by its material alone. The smoke effect the camp uses strikes every puff against the world on the
	// game thread, and six of those cost 6 ms a frame.
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	UStaticMesh* Card = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* Wisp = LoadObject<UMaterialInterface>(nullptr, VillageSmokePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Card || !Wisp)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Village] %s is missing: no smoke over the roofs."), VillageSmokePath);
		return;
	}
	const float Tall = S.SmokeHeightCm * Scale;
	UMaterialInstanceDynamic* Own = UMaterialInstanceDynamic::Create(Wisp, Village);
	Own->SetScalarParameterValue(TEXT("Seed"), static_cast<float>(FMath::Frac(At.X * 0.0137 + At.Y * 0.0071)) * 9.f);
	Own->SetScalarParameterValue(TEXT("Thickness"), S.SmokeThickness);
	Own->SetScalarParameterValue(TEXT("Tall"), Tall);
	Own->SetScalarParameterValue(TEXT("Wide"), S.SmokeWidthCm * Scale);
	Smokes.Add(Own);
	SmokesTall.Add(Tall);
	// One card, which the material turns about its upright to whoever looks.
	{
		if (UStaticMeshComponent* Smoke = AddMesh(Card, FTransform(FRotator(0.f, 0.f, 90.f), At + FVector(0.f, 0.f, Tall * 0.5f - 25.f), FVector(S.SmokeWidthCm * Scale, Tall, 1.f) / 100.f)))
		{
			Smoke->SetMaterial(0, Own);
			Smoke->SetCastShadow(false);
			// Turned and leaning, it still fits in these bounds.
			Smoke->SetBoundsScale(1.5f + S.SmokeLeanMost);
		}
	}
	if (!SmokeTimer.IsValid())
	{
		GetWorld()->GetTimerManager().SetTimer(SmokeTimer, this, &UAedirVillageSubsystem::LeanSmoke, SmokeLookSeconds, true);
	}
}

void UAedirVillageSubsystem::LeanSmoke()
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	const UAedirWindSubsystem* Wind = UAedirWindSubsystem::Find(GetWorld());
	const FVector2D Blowing = Wind ? FVector2D(Wind->GetWindVelocity()) : FVector2D::ZeroVector;
	const FVector2D Wanted = Blowing.GetSafeNormal() * (S.SmokeLeanMost * (1.0 - FMath::Exp(-Blowing.Size() / FMath::Max(S.SmokeLeanWindCm, 1.f))));
	const FVector2D Step = (Wanted - SmokeLean) * (1.f - FMath::Exp(-SmokeLookSeconds / FMath::Max(S.SmokeLeanSeconds, 0.05f)));
	SmokeLean += Step;
	// Too little a change to see on a smoke this high is kept for later.
	if (FVector2D::Distance(SmokeLean, SmokeLeanDrawn) < 0.002)
	{
		return;
	}
	SmokeLeanDrawn = SmokeLean;
	for (int32 Index = 0; Index < Smokes.Num(); ++Index)
	{
		if (Smokes[Index])
		{
			Smokes[Index]->SetVectorParameterValue(TEXT("Lean"), FLinearColor(SmokeLean.X * SmokesTall[Index], SmokeLean.Y * SmokesTall[Index], 0.f));
		}
	}
}

void UAedirVillageSubsystem::AddSpot(FName Kind, const FVector2D& At, float Yaw)
{
	const FTransform Where(FRotator(0.f, Yaw, 0.f), FVector(At, GroundZ(At)));
	FAedirVillagerSpot& Spot = VillagerSpots.AddDefaulted_GetRef();
	Spot.Kind = Kind;
	Spot.Where = Where;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AActor* Marker = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), Where, Params))
	{
		USceneComponent* Root = NewObject<USceneComponent>(Marker, TEXT("Spot"));
		Marker->SetRootComponent(Root);
		Root->RegisterComponent();
		Marker->SetActorTransform(Where);
		Marker->Tags.Add(VillagerSpotTag);
		Marker->Tags.Add(Kind);
	}
}

void UAedirVillageSubsystem::AddView(FName Name, const FVector2D& Stand, const FVector2D& LookAt)
{
	Views.Add(Name, TPair<FVector, float>(FVector(Stand, GroundZ(Stand)), YawOf(LookAt - Stand)));
}

bool UAedirVillageSubsystem::GetView(FName Name, FVector& OutStand, float& OutYaw) const
{
	if (const TPair<FVector, float>* Found = Views.Find(Name))
	{
		OutStand = Found->Key;
		OutYaw = Found->Value;
		return true;
	}
	return false;
}

TArray<FName> UAedirVillageSubsystem::GetViewNames() const
{
	TArray<FName> Names;
	Views.GetKeys(Names);
	return Names;
}

bool UAedirVillageSubsystem::ChoosePenSite(const FVector2D& Camp, float CampYaw, float Wider)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	PenHalfCm = S.PenSideM * 50.f;
	GreenRadiusCm = static_cast<float>(S.GreenRadiusMinMaxM.Y) * 100.f;
	const FVector2D CampAhead = Dir(FMath::DegreesToRadians(CampYaw));
	struct FSite { FVector2D Pen; FVector2D X; float Score; };
	TArray<FSite> Sites;
	int32 Tried = 0;
	int32 Rejected[4] = { 0, 0, 0, 0 };
	Blockers.Reset();
	// Every few metres out to the furthest the pen may stand, the gate turned every way in turn: the village need not lie
	// straight beyond the pen from the camp.
	const float Nearest = static_cast<float>(Wider > 1.5f ? S.PenDistanceMinMaxM.Y * (Wider - 1.f) : S.PenDistanceMinMaxM.X) * 100.f;
	const float Furthest = static_cast<float>(S.PenDistanceMinMaxM.Y) * 100.f * Wider;
	const float Step = FMath::Max(S.PenSearchStepM, 1.f) * 100.f;
	for (float OffX = -Furthest; OffX <= Furthest; OffX += Step)
	{
		for (float OffY = -Furthest; OffY <= Furthest; OffY += Step)
		{
			const FVector2D Offset(OffX, OffY);
			const float Distance = static_cast<float>(Offset.Size());
			if (Distance < Nearest || Distance > Furthest)
			{
				continue;
			}
			++Tried;
			const FVector2D P = Camp + Offset;
			if (AedirWorldPlan::StreamDistance(P) < PenHalfCm * 1.45f + 1200.f)
			{
				++Rejected[0];
				continue;
			}
			// The square that lies inside the pen however it is turned: when that is uneven or taken, so is every pen here.
			const float Inner = PenHalfCm * UE_INV_SQRT_2;
			float Low, High;
			RiseOver(P, FVector2D(1.0, 0.0), Inner, Inner, Low, High);
			if (High - Low > S.PenMaxRiseM * 100.f)
			{
				++Rejected[1];
				continue;
			}
			TArray<AActor*> Middle;
			if (CountObstacles(P, FVector2D(1.0, 0.0), Inner, Inner, &Middle, &Blockers) > 0)
			{
				++Rejected[3];
				continue;
			}
			for (int32 Turn = 0; Turn < 16; ++Turn)
			{
				const FVector2D X = Dir(FMath::DegreesToRadians(Turn * 22.5f));
				const FVector2D G = P + X * (PenHalfCm + S.GreenBeyondGateM * 100.f);
				// The village keeps off the camp as the pen does.
				if (AedirWorldPlan::StreamDistance(G) < GreenRadiusCm + 2500.f || FVector2D::Distance(G, Camp) < GreenRadiusCm + CampKeepCm)
				{
					continue;
				}
				RiseOver(P, X, PenHalfCm + 200.f, PenHalfCm + 200.f, Low, High);
				if (High - Low > S.PenMaxRiseM * 100.f)
				{
					continue;
				}
				float GreenLow, GreenHigh;
				RiseOver(G, X, GreenRadiusCm + 900.f, GreenRadiusCm + 900.f, GreenLow, GreenHigh);
				if (GreenHigh - GreenLow > 900.f)
				{
					++Rejected[2];
					continue;
				}
				// No tree or anything big in the pen; loose rocks out on the land are taken up, but the fewer the better.
				TArray<AActor*> Loose;
				if (CountObstacles(P - X * ShedDepthCm * 0.5f, X, PenHalfCm + ShedDepthCm * 0.5f + 100.f, PenHalfCm + 100.f, &Loose, &Blockers) > 0)
				{
					continue;
				}
				// A tree in the lane or on the green is walked round, but better none.
				const FVector2D Way = P + X * (PenHalfCm + S.GreenBeyondGateM * 50.f);
				const int32 InLane = CountObstacles(Way, X, S.GreenBeyondGateM * 50.f, 350.f, &Loose);
				const int32 AtGreen = CountObstacles(G, X, GreenRadiusCm * 0.7f, GreenRadiusCm * 0.7f, &Loose);
				const float Score = -FMath::Min(InLane, 6) * 5.f - FMath::Min(AtGreen, 12) * 1.5f - Distance / 100.f * 0.3f - Loose.Num() * 0.5f - (High - Low) / 100.f * 12.f - (GreenHigh - GreenLow) / 100.f * 5.f
					- FMath::Max(static_cast<float>(FVector2D::DotProduct(Offset / Distance, CampAhead)), 0.f) * 8.f;
				Sites.Add({ P, X, Score });
			}
		}
	}
	UE_LOG(LogAedir, Log, TEXT("[Village] tried %d pen places: %d too near the stream, %d too uneven, %d with something standing in the middle; %d greens too uneven; %d ways to stand the pen left."),
		Tried, Rejected[0], Rejected[1], Rejected[3], Rejected[2], Sites.Num());
	Blockers.ValueSort([](int32 A, int32 B) { return A > B; });
	int32 Shown = 0;
	for (const TPair<FString, int32>& Pair : Blockers)
	{
		if (++Shown > 12)
		{
			break;
		}
		UE_LOG(LogAedir, Log, TEXT("[Village] in the way %d times: %s."), Pair.Value, *Pair.Key);
	}
	// Of the best of them, the one with room for the most houses round its green.
	Sites.Sort([](const FSite& A, const FSite& B) { return A.Score > B.Score; });
	float BestScore = -UE_BIG_NUMBER;
	FSite Best;
	const auto Take = [this, &S](const FSite& Site)
	{
		PenMiddle = Site.Pen;
		PenX = Site.X;
		PenY = Perp(Site.X);
		GreenCm = Site.Pen + Site.X * (PenHalfCm + S.GreenBeyondGateM * 100.f);
		// The lane runs from the gate to the green; the houses keep off it.
		Lane.Points = { PenMiddle + PenX * (PenHalfCm - 150.f), GreenCm - PenX * (GreenRadiusCm * 0.3f) };
		Lane.HalfWidthCm = S.LaneHalfWidthM * 100.f;
	};
	TArray<FSite> Looked;
	for (const FSite& Site : Sites)
	{
		if (Looked.Num() >= S.PenSitesCompared)
		{
			break;
		}
		if (Looked.ContainsByPredicate([&Site](const FSite& Other) { return FVector2D::Distance(Other.Pen, Site.Pen) < 700.0 && FVector2D::DotProduct(Other.X, Site.X) > 0.8; }))
		{
			continue;
		}
		Looked.Add(Site);
		Take(Site);
		FRandomStream Random(S.Seed);
		PlanHouses(Random);
		const float Score = Site.Score + Houses.Num() * 20.f;
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Site;
		}
	}
	Houses.Reset();
	if (Looked.IsEmpty())
	{
		return false;
	}
	Take(Best);
	return true;
}

void UAedirVillageSubsystem::PlanHouses(FRandomStream& Random)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	Houses.Reset();
	const float Depth = S.HouseDepthM * 100.f * S.KitScale;
	// Round the green, leaving the way to the pen and the way out along the road open: to each side of the road in turn.
	const int32 Count = FMath::Max(S.HouseCount, 1);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Side = Index % 2 ? -1.f : 1.f;
		const int32 Rank = Index / 2;
		const int32 PerSide = (Count + 1) / 2;
		const float Base = FMath::Lerp(32.f, 132.f, PerSide > 1 ? Rank / float(PerSide - 1) : 0.5f) * Side;
		bool bPlaced = false;
		for (int32 Try = 0; Try < 24 && !bPlaced; ++Try)
		{
			const float Angle = FMath::DegreesToRadians(Base + Random.FRandRange(-10.f, 10.f) * (Try > 0 ? 1.f + Try * 0.12f : 0.3f));
			const float Radius = FMath::Lerp(static_cast<float>(S.GreenRadiusMinMaxM.X), static_cast<float>(S.GreenRadiusMinMaxM.Y), Random.FRand()) * 100.f + Try * 40.f;
			const FVector2D Out = PenX * FMath::Cos(Angle) + PenY * FMath::Sin(Angle);
			FHouse House;
			House.LengthCm = Random.FRandRange(static_cast<float>(S.HouseLengthMinMaxM.X), static_cast<float>(S.HouseLengthMinMaxM.Y)) * 100.f * S.KitScale;
			House.DepthCm = Depth;
			House.Middle = GreenCm + Out * (Radius + Depth * 0.5f);
			House.Front = -Out;
			const FVector2D Along = Perp(House.Front);
			// Clear of the pen, the lane, the road's start and the other houses, with room to walk between.
			if (OutsidePlot(House.Middle, PenMiddle, PenX, PenHalfCm + ShedDepthCm, PenHalfCm + ShedDepthCm) < House.LengthCm * 0.7f + 600.f)
			{
				continue;
			}
			bool bCrowded = false;
			for (const FHouse& Other : Houses)
			{
				bCrowded |= FVector2D::Distance(Other.Middle, House.Middle) < (Other.LengthCm + House.LengthCm) * 0.5f + 450.f;
			}
			if (bCrowded || DistanceToLine(Lane.Points, House.Middle) < House.LengthCm * 0.6f + Lane.HalfWidthCm + 250.f)
			{
				continue;
			}
			float Low, High;
			RiseOver(House.Middle, Along, House.LengthCm * 0.5f + 60.f, House.DepthCm * 0.5f + 60.f, Low, High);
			if (High - Low > S.HouseMaxRiseCm || AedirWorldPlan::StreamDistance(House.Middle) < 1800.f)
			{
				continue;
			}
			if (!IsFootprintClear(House.Middle, Along, House.LengthCm * 0.5f + 150.f, House.DepthCm * 0.5f + 150.f))
			{
				continue;
			}
			House.FloorZ = High + 4.f;
			House.LowZ = Low;
			House.DoorAlongCm = Random.FRandRange(-0.18f, 0.18f) * House.LengthCm;
			Houses.Add(House);
			bPlaced = true;
		}
		UE_CLOG(!bPlaced, LogAedir, Verbose, TEXT("[Village] house %d found no clear, level ground and was left out."), Index);
	}
	// The houses nearest the pen can be gone into.
	Houses.Sort([this](const FHouse& A, const FHouse& B) { return FVector2D::DistSquared(A.Middle, PenMiddle) < FVector2D::DistSquared(B.Middle, PenMiddle); });
	for (int32 Index = 0; Index < Houses.Num(); ++Index)
	{
		Houses[Index].bOpen = Index < S.OpenHouseCount;
	}
}

void UAedirVillageSubsystem::PlanGround(FRandomStream& Random)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	// The road out: from the green's far edge on along the pen's line, turning gently where the ground is easiest.
	Road.Points.Reset();
	Road.HalfWidthCm = S.RoadHalfWidthM * 100.f;
	FVector2D At = GreenCm + PenX * (GreenRadiusCm * 0.3f);
	FVector2D Heading = PenX;
	Road.Points.Add(At);
	const float Step = 800.f;
	for (float Run = 0.f; Run < S.RoadLengthM * 100.f; Run += Step)
	{
		float BestCost = UE_BIG_NUMBER;
		FVector2D BestHeading = Heading;
		for (float Bend = -0.35f; Bend <= 0.351f; Bend += 0.175f)
		{
			const float Turn = FMath::Atan2(Heading.Y, Heading.X) + Bend;
			const FVector2D Next = At + Dir(Turn) * Step;
			const float Climb = FMath::Abs(GroundZ(Next) - GroundZ(At)) / Step;
			const float Wander = (Noise(Next, 9000.f, 3.1f) - 0.5f) * 0.4f;
			const float Cost = Climb * 10.f + FMath::Abs(Bend - Wander) + (AedirWorldPlan::StreamDistance(Next) < 1500.f ? 5.f : 0.f)
				+ FMath::Abs(static_cast<float>(FVector2D::DotProduct(Dir(Turn), PenY))) * 0.6f;
			if (Cost < BestCost)
			{
				BestCost = Cost;
				BestHeading = Dir(Turn);
			}
		}
		Heading = BestHeading;
		At += Heading * Step;
		Road.Points.Add(At);
	}

	// The ploughed strip beside the village, on whichever side has room.
	Fields.Reset();
	for (const float Share : { 1.f, 0.75f, 0.5f })
	{
		const float HalfLength = static_cast<float>(S.FieldLengthWidthM.X) * 50.f * Share;
		const float HalfWidth = static_cast<float>(S.FieldLengthWidthM.Y) * 50.f * FMath::Sqrt(Share);
		// Beyond the houses all round the green, lying along or across; the nearest place that is clear.
		for (float Out = GreenRadiusCm + S.HouseDepthM * 100.f * S.KitScale + HalfWidth + 700.f; Out < GreenRadiusCm + 5500.f && Fields.IsEmpty(); Out += 500.f)
		{
			for (int32 Turn = 0; Turn < 16 && Fields.IsEmpty(); ++Turn)
			{
				const FVector2D Way = Dir(FMath::Atan2(PenX.Y, PenX.X) + Turn * UE_TWO_PI / 16.f);
				const FVector2D Middle = GreenCm + Way * Out;
				const FVector2D Along = Perp(Way);
				float Low, High;
				RiseOver(Middle, Along, HalfLength, HalfWidth, Low, High);
				if (High - Low > 450.f || AedirWorldPlan::StreamDistance(Middle) < HalfLength + 1200.f || FVector2D::Distance(Middle, CampCm) < HalfLength + CampKeepCm
					|| OutsidePlot(PenMiddle, Middle, Along, HalfLength + PenHalfCm * 1.45f + ShedDepthCm, HalfWidth + PenHalfCm * 1.45f + ShedDepthCm) < 0.f)
				{
					continue;
				}
				bool bTaken = false;
				for (const FHouse& House : Houses)
				{
					bTaken |= OutsidePlot(House.Middle, Middle, Along, HalfLength + House.LengthCm * 0.5f + 300.f, HalfWidth + House.LengthCm * 0.5f + 300.f) < 0.f;
				}
				for (const FVector2D& Point : Road.Points)
				{
					bTaken |= OutsidePlot(Point, Middle, Along, HalfLength + 400.f, HalfWidth + 400.f) < 0.f;
				}
				if (!bTaken && IsFootprintClear(Middle, Along, HalfLength + 100.f, HalfWidth + 100.f))
				{
					ClearFootprint(Middle, Along, HalfLength + 100.f, HalfWidth + 100.f);
					Fields.Add({ Middle, Along, HalfLength, HalfWidth });
				}
			}
		}
	}

	// A garden behind each house that cannot be gone into, fenced.
	Gardens.Reset();
	for (const FHouse& House : Houses)
	{
		if (House.bOpen || Gardens.Num() >= 3)
		{
			continue;
		}
		const FVector2D Middle = House.Middle - House.Front * (House.DepthCm * 0.5f + 420.f);
		if (IsFootprintClear(Middle, Perp(House.Front), 330.f, 260.f) && !Fields.ContainsByPredicate([&Middle](const FPlot& Field) { return OutsidePlot(Middle, Field.Middle, Field.Along, Field.HalfLengthCm, Field.HalfWidthCm) < 400.f; }))
		{
			ClearFootprint(Middle, Perp(House.Front), 330.f, 260.f);
			Gardens.Add({ Middle, Perp(House.Front), 300.f, 230.f });
		}
	}

	// Paths from each door to the green.
	Paths.Reset();
	for (const FHouse& House : Houses)
	{
		const FVector2D Door = House.Middle + House.Front * (House.DepthCm * 0.5f) + Perp(House.Front) * House.DoorAlongCm;
		const FVector2D Toward = (GreenCm - Door).GetSafeNormal();
		FLine Path;
		Path.HalfWidthCm = S.PathHalfWidthM * 100.f;
		Path.Points = { Door + House.Front * 30.f, Door + House.Front * 250.f, GreenCm - Toward * 170.f };
		Paths.Add(Path);
	}
	(void)Random;
}

void UAedirVillageSubsystem::BuildFence(const FVector2D& From, const FVector2D& To, bool bWattle, FRandomStream& Random)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	UStaticMesh* Section = Kit(bWattle ? TEXT("Wattle") : TEXT("WoodenFence"));
	const float Length = static_cast<float>(FVector2D::Distance(From, To));
	if (!Section || Length < 20.f)
	{
		return;
	}
	const FVector2D Along = (To - From) / Length;
	FFlatSize Flat = FlatSize(Section);
	// A hurdle's rods run on past its 2 m into the next one's.
	Flat.Along = bWattle ? WattleCm : Flat.Along;
	const float Sink = bWattle ? WattleSunkCm : 0.f;
	const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / Flat.Along));
	const float Each = Length / Count;
	UInstancedStaticMeshComponent* Rails = Instances(Section);
	TArray<FTransform> Placed;
	float HighestFoot = -UE_BIG_NUMBER;
	float LowestFoot = UE_BIG_NUMBER;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector2D Middle = From + Along * (Each * (Index + 0.5f));
		const float Ground = FMath::Min(GroundZ(Middle - Along * Each * 0.45f), GroundZ(Middle + Along * Each * 0.45f));
		HighestFoot = FMath::Max(HighestFoot, Ground);
		LowestFoot = FMath::Min(LowestFoot, Ground);
		// Each section a little different: flipped end for end, leaning a touch, sunk a little.
		const FVector2D Way = Random.FRand() < 0.5f ? Along : -Along;
		FTransform Where = PlaceOnFoot(Section, FVector(Middle, Ground - Sink - Random.FRandRange(4.f, 10.f)), Way, FVector(Each / Flat.Along, 1.f, Random.FRandRange(0.95f, 1.05f)));
		Where.ConcatenateRotation(FQuat(FVector::ForwardVector, FMath::DegreesToRadians(Random.FRandRange(-1.5f, 1.5f))));
		Placed.Add(Where);
	}
	if (Rails)
	{
		Rails->AddInstances(Placed, false, true, false);
	}
	{
		const float Base = LowestFoot - 20.f;
		const float Top = HighestFoot + S.FenceStopHeightCm;
		AddStop(FVector((From + To) * 0.5f, (Base + Top) * 0.5f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), FVector(Length * 0.5f, S.FenceStopThicknessCm * 0.5f, (Top - Base) * 0.5f), false);
	}
}

void UAedirVillageSubsystem::BuildPen(FRandomStream& Random)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	const float H = PenHalfCm;
	const auto At = [this](float X, float Y) { return PenMiddle + PenX * X + PenY * Y; };
	const float Gate = S.PenGateWidthM * 50.f;
	UStaticMesh* Pole = Kit(VillageTimber);
	ClearFootprint(PenMiddle - PenX * ShedDepthCm * 0.5f, PenX, PenHalfCm + ShedDepthCm * 0.5f + 150.f, PenHalfCm + 150.f);
	ClearFootprint(GreenCm, PenX, 400.f, 400.f);
	// The shed stands in the back fence, its open front to the pen: its walls are the pen's edge where it stands.
	ShedHalfWidthCm = 375.f * S.KitScale / 1.25f;
	ShedDepthCm = 380.f;
	const float ShedAlong = H * 0.35f;
	ShedMiddle = At(-H, ShedAlong);
	// Back (-X), with the gap for the shed; the two sides; the front (+X) with the open gateway in its middle.
	BuildFence(At(-H, -H), At(-H, ShedAlong - ShedHalfWidthCm), false, Random);
	BuildFence(At(-H, ShedAlong + ShedHalfWidthCm), At(-H, H), false, Random);
	BuildFence(At(-H, H), At(H, H), true, Random);
	BuildFence(At(H, -H), At(-H, -H), true, Random);
	BuildFence(At(H, H), At(H, Gate), true, Random);
	BuildFence(At(H, -Gate), At(H, -H), true, Random);
	// Stout posts at the corners and either side of the gateway.
	for (const FVector2D& Corner : { At(-H, -H), At(-H, H), At(H, H), At(H, -H), At(H, Gate), At(H, -Gate) })
	{
		const float Ground = GroundZ(Corner);
		AddBeam(Pole, FVector(Corner, Ground - 30.f), FVector(Corner, Ground + 165.f), 22.f);
	}
	// The gate itself swung right back outside the fence, so nothing stands across the way.
	if (UStaticMesh* Section = Kit(TEXT("WoodenFence")))
	{
		const FFlatSize Flat = FlatSize(Section);
		const FVector2D Hinge = At(H, Gate);
		const FVector2D Swung = (PenX * 0.94 + PenY * 0.34).GetSafeNormal();
		const float GateLength = FMath::Min(Gate * 2.f * 0.8f, Flat.Along);
		const FVector2D Middle = Hinge + Swung * (GateLength * 0.5f) + PenY * 15.f;
		AddMesh(Section, PlaceOnFoot(Section, FVector(Middle, GroundZ(Middle) - 4.f), Swung, FVector(GateLength / Flat.Along, 1.f, 1.f)));
		AddStop(FVector(Middle, GroundZ(Middle) + 60.f), FQuat(FVector::UpVector, FMath::Atan2(Swung.Y, Swung.X)), FVector(GateLength * 0.5f, 10.f, 65.f), false);
	}

	// The shed: a back wall and two sides of the kit, two posts at its open front, a lean-to of thatch over it.
	{
		const FVector2D Back = ShedMiddle - PenX * ShedDepthCm;
		const FVector2D Left = PenY * ShedHalfWidthCm;
		float Low, High;
		RiseOver(ShedMiddle - PenX * ShedDepthCm * 0.5f, PenY, ShedHalfWidthCm, ShedDepthCm * 0.5f, Low, High);
		const float Floor = High + 2.f;
		const float WallHeight = AddWall(Back - Left, Back + Left, -PenX, Floor, Random);
		AddWall(Back - Left, ShedMiddle - Left, -PenY, Floor, Random);
		AddWall(Back + Left, ShedMiddle + Left, PenY, Floor, Random);
		const float FrontTop = Floor + WallHeight + 40.f;
		for (const FVector2D& Post : { ShedMiddle - Left, ShedMiddle + Left })
		{
			AddBeam(Pole, FVector(Post, GroundZ(Post) - 20.f), FVector(Post, FrontTop + 10.f), 20.f);
		}
		AddBeam(Kit(VillageTimber), FVector(ShedMiddle - Left - PenY * 20.f, FrontTop), FVector(ShedMiddle + Left + PenY * 20.f, FrontTop), 18.f);
		// The lean-to rises from the back wall's top to over the front posts, with the low side at the back.
		const FTransform Frame(FRotator(0.f, YawOf(PenY), 0.f), FVector(ShedMiddle - PenX * ShedDepthCm * 0.5f, 0.f));
		AddThatch(FTransform(Frame.GetRotation(), FVector(ShedMiddle - PenX * ShedDepthCm * 0.5f, Floor)), ShedHalfWidthCm * 2.f, ShedDepthCm, WallHeight, 40.f, true);
		AddHayHeap(ShedMiddle - PenX * ShedDepthCm * 0.55f + PenY * ShedHalfWidthCm * 0.35f, 130.f, 120.f, Random);
		AddHayHeap(ShedMiddle - PenX * ShedDepthCm * 0.6f - PenY * ShedHalfWidthCm * 0.4f, 100.f, 90.f, Random);
	}
	// A trough along the back fence on the other side, a little hay by it; the middle of the pen stays empty.
	AddProp(TEXT("OldWoodenTrough"), At(-H + 110.f, -H * 0.45f), YawOf(PenY), 1.f, true);
	AddHayHeap(At(-H + 120.f, -H * 0.15f), 80.f, 55.f, Random);
	AddProp(TEXT("OldWoodenBucketA"), At(-H + 90.f, -H * 0.62f), Random.FRandRange(0.f, 360.f), 1.f, false);
	PenFrame = FTransform(FRotator(0.f, YawOf(PenX), 0.f), FVector(PenMiddle, GroundZ(PenMiddle)));
}

void UAedirVillageSubsystem::BuildHouse(const FHouse& House, int32 Index, FRandomStream& Random)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	const FVector2D Along = Perp(House.Front);
	const float HalfL = House.LengthCm * 0.5f;
	const float HalfD = House.DepthCm * 0.5f;
	const auto At = [&House, &Along](float X, float Y) { return House.Middle + Along * X + House.Front * Y; };
	const float Z = House.FloorZ;
	UStaticMesh* Pole = Kit(VillageTimber);
	UStaticMesh* Beam = Pole;
	ClearFootprint(House.Middle + House.Front * 100.f, Along, House.LengthCm * 0.5f + 150.f, House.DepthCm * 0.5f + 250.f);

	// The front with its doorway, the back, and the two gable ends between them.
	const float DoorHalf = S.DoorWidthM * 50.f * S.KitScale;
	const float DoorX = House.DoorAlongCm;
	float WallHeight = AddWall(At(-HalfL, HalfD), At(DoorX - DoorHalf, HalfD), House.Front, Z, Random);
	WallHeight = FMath::Max(WallHeight, AddWall(At(DoorX + DoorHalf, HalfD), At(HalfL, HalfD), House.Front, Z, Random));
	AddWall(At(-HalfL, -HalfD), At(0.f, -HalfD), -House.Front, Z, Random);
	AddWall(At(0.f, -HalfD), At(HalfL, -HalfD), -House.Front, Z, Random);
	AddWall(At(-HalfL, -HalfD), At(-HalfL, 0.f), -Along, Z, Random);
	AddWall(At(-HalfL, 0.f), At(-HalfL, HalfD), -Along, Z, Random);
	AddWall(At(HalfL, -HalfD), At(HalfL, 0.f), Along, Z, Random);
	AddWall(At(HalfL, 0.f), At(HalfL, HalfD), Along, Z, Random);
	if (WallHeight <= 0.f)
	{
		WallHeight = 200.f * S.KitScale;
	}
	const float Top = Z + WallHeight;
	// Corner posts over the joints, and the lintel over the doorway with its posts.
	for (const FVector2D& Corner : { At(-HalfL, -HalfD), At(-HalfL, HalfD), At(HalfL, -HalfD), At(HalfL, HalfD) })
	{
		AddBeam(Pole, FVector(Corner, House.LowZ - 25.f), FVector(Corner, Top + 5.f), 24.f);
	}
	for (const float Side : { -1.f, 1.f })
	{
		const FVector2D Jamb = At(DoorX + Side * (DoorHalf + 7.f), HalfD);
		AddBeam(Pole, FVector(Jamb, House.LowZ - 15.f), FVector(Jamb, Top), 20.f);
	}
	const float DoorTop = Top - 22.f;
	AddBeam(Beam, FVector(At(DoorX - DoorHalf - 25.f, HalfD), DoorTop + 9.f), FVector(At(DoorX + DoorHalf + 25.f, HalfD), DoorTop + 9.f), 18.f);
	AddStop(FVector(At(DoorX, HalfD), (DoorTop + Top) * 0.5f + 5.f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), FVector(DoorHalf + 10.f, 14.f, (Top - DoorTop) * 0.5f + 5.f), true);
	// The walls stand on a low footing of field stone, laid in courses from the ground up to just over their foot.
	const auto Footing = [&](const FVector2D& From, const FVector2D& To, const FVector2D& Out)
	{
		const float Length = static_cast<float>(FVector2D::Distance(From, To));
		const int32 Count = FMath::Max(1, FMath::RoundToInt(Length / (S.FootingStoneCm * 0.84f)));
		for (int32 Course = 0; Course < 8; ++Course)
		{
			const float StoneTop = Z + S.FootingAboveFloorCm - Course * S.FootingCourseCm * 0.86f;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float Share = (Index + (Course % 2 ? 1.f : 0.5f)) / Count;
				const FVector2D P = From + (To - From) * FMath::Min(Share, 1.f) + Out * (5.f + Course * 2.f + Random.FRandRange(-1.5f, 1.5f));
				if (StoneTop < GroundZ(P) - 4.f)
				{
					continue;
				}
				UStaticMesh* Stone = Kit(VillageStones[Random.RandHelper(2)]);
				if (UInstancedStaticMeshComponent* Stones = Instances(Stone))
				{
					const FFlatSize Flat = FlatSize(Stone);
					const FVector Scale(S.FootingStoneCm * Random.FRandRange(0.92f, 1.15f) / FMath::Max(Flat.Along, 1.f), 30.f / FMath::Max(Flat.Across, 1.f), S.FootingCourseCm * Random.FRandRange(1.f, 1.15f) / FMath::Max(Flat.Height, 1.f));
					Stones->AddInstance(PlaceOnFoot(Stone, FVector(P, StoneTop - S.FootingCourseCm + Random.FRandRange(-1.5f, 1.5f)), Perp(Out) * (Random.FRand() < 0.5f ? 1.0 : -1.0), Scale), true);
				}
			}
		}
	};
	Footing(At(-HalfL, HalfD), At(DoorX - DoorHalf - 8.f, HalfD), House.Front);
	Footing(At(DoorX + DoorHalf + 8.f, HalfD), At(HalfL, HalfD), House.Front);
	Footing(At(-HalfL, -HalfD), At(HalfL, -HalfD), -House.Front);
	Footing(At(-HalfL, -HalfD), At(-HalfL, HalfD), -Along);
	Footing(At(HalfL, -HalfD), At(HalfL, HalfD), Along);
	// The wall posts where two pieces of wall meet.
	for (const FVector2D& Joint : { At(0.f, -HalfD), At(-HalfL, 0.f), At(HalfL, 0.f) })
	{
		AddBeam(Pole, FVector(Joint, Z), FVector(Joint, Top), 26.f);
	}
	AddFloor(House);
	// The gables over the two ends, fitted to the house's depth: their height sets the roof's pitch.
	float Rise = House.DepthCm * 0.55f;
	if (UStaticMesh* Gable = Kit(Random.FRand() < 0.5f ? TEXT("MedievalModularGable4") : TEXT("MedievalModularGable4M")))
	{
		const FFlatSize Flat = FlatSize(Gable);
		const float Scale = House.DepthCm / FMath::Max(Flat.Along, 1.f);
		// The scan's timbers hang below its foot: its own zero stands on the walls.
		const float Hang = static_cast<float>(-Gable->GetBoundingBox().Min.Z) * Scale;
		Rise = Flat.Height * Scale - Hang;
		for (const float End : { -HalfL, HalfL })
		{
			// Its face out of the house, as the walls' under it.
			const FVector2D Way = FVector2D::DotProduct(Perp(House.Front), Along * End) > 0.0 ? House.Front : -House.Front;
			AddTwoFaced(Gable, FVector(At(End, 0.f), Top - 2.f - Hang), Way, FVector(Scale, S.KitScale, Scale));
		}
	}
	const FTransform Frame(FRotator(0.f, YawOf(Along), 0.f), FVector(House.Middle, Z));
	AddThatch(Frame, House.LengthCm, House.DepthCm, WallHeight, Rise, false);
	// Smoke from the hearth seeps out through the thatch at the ridge.
	AddSmoke(FVector(At(-HalfL * 0.35f, 0.f), Top + Rise + S.ThatchThicknessCm + 5.f), 1.f);

	// The door: one that opens on its hinge in a house that can be gone into, a shut one in the rest.
	const float LeafWidth = DoorHalf * 2.f - 6.f;
	const float LeafHeight = DoorTop - Z - 4.5f;
	const FVector2D Hinge = At(DoorX - DoorHalf + 3.f, HalfD);
	if (House.bOpen)
	{
		const FVector2D Inward = -House.Front;
		const float Sign = FVector2D::DotProduct(Perp(Along), Inward) > 0.0 ? 1.f : -1.f;
		const FTransform Where(FRotator(0.f, YawOf(Along), 0.f), FVector(Hinge, Z + 2.5f));
		if (AAedirDoor* Door = GetWorld()->SpawnActorDeferred<AAedirDoor>(AAedirDoor::StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			Door->Configure(LeafWidth, LeafHeight, 6.f, Sign);
			Door->FinishSpawning(Where);
			Door->Tags.Add(VillageTag);
			Doors.Add(Door);
		}
		BuildRoom(House, Index, Random);
	}
	else
	{
		const FTransform LeafAt(FRotator(0.f, YawOf(Along), 0.f), FVector(At(DoorX, HalfD), Z + 2.f + LeafHeight * 0.5f));
		const float Inward = FVector2D::DotProduct(Perp(Along), -House.Front) > 0.0 ? 1.f : -1.f;
		AAedirDoor::ForEachPlank(LeafWidth, LeafHeight, 6.f, Inward, S.Seed + Index, [&](UStaticMesh* Board, const FTransform& Where) { AddMesh(Board, Where * LeafAt); });
		AAedirDoor::ForEachPull(LeafWidth, LeafHeight, 6.f, [&](UStaticMesh* Pull, const FTransform& Where)
		{
			UStaticMeshComponent* Iron = Pull ? AddMesh(Pull, Where * LeafAt) : nullptr;
			if (UMaterialInterface* Look = Iron ? AAedirDoor::PullMaterial(Iron) : nullptr)
			{
				Iron->SetMaterial(0, Look);
			}
		});
		AddStop(FVector(At(DoorX, HalfD), Z + LeafHeight * 0.5f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), FVector(LeafWidth * 0.5f, 8.f, LeafHeight * 0.5f), true);
	}
	// A stone step before the door where the floor stands above the ground outside.
	const FVector2D Step = At(DoorX, HalfD + 46.f);
	const float Drop = Z - GroundZ(Step);
	if (Drop > 12.f)
	{
		if (UStaticMesh* Stone = Kit(VillageStones[1]))
		{
			// A broad flat slab, half way up from the ground to the floor.
			const FFlatSize Flat = FlatSize(Stone);
			const float StepTop = Z - Drop * 0.5f;
			constexpr float Thick = 30.f;
			AddMesh(Stone, PlaceOnFoot(Stone, FVector(Step, StepTop - Thick), Along, FVector(135.f / FMath::Max(Flat.Along, 1.f), 66.f / FMath::Max(Flat.Across, 1.f), Thick / FMath::Max(Flat.Height, 1.f))));
			AddStop(FVector(Step, StepTop - Thick * 0.5f - 2.f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), FVector(56.f, 27.f, Thick * 0.5f), false);
			// Up onto the slab from before it and from both sides.
			const float SlabTop = StepTop - 2.f;
			const auto Slope = [&](const FVector2D& Edge, const FVector2D& Out, float HalfWidth)
			{
				AddRise(Edge, Out, SlabTop, SlabTop - GroundZ(Edge + Out * 15.f), HalfWidth);
			};
			Slope(At(DoorX, HalfD + 73.f), House.Front, 56.f);
			Slope(At(DoorX - 56.f, HalfD + 46.f), -Along, 27.f);
			Slope(At(DoorX + 56.f, HalfD + 46.f), Along, 27.f);
			AddRise(At(DoorX, HalfD), House.Front, Z, Z - SlabTop, DoorHalf - 4.f);
		}
	}
	else
	{
		AddRise(At(DoorX, HalfD), House.Front, Z, Z - GroundZ(At(DoorX, HalfD + 15.f)), DoorHalf - 4.f);
	}

	// Round the outside: a bench by the door, a barrel, things leant on the walls, a woodpile at a gable end.
	AddProp(TEXT("OldWoodenBench"), At(DoorX + (DoorX > 0.f ? -1.f : 1.f) * (DoorHalf + 130.f), HalfD + 55.f), YawOf(Along), 1.f, true);
	if (Index % 2 == 0)
	{
		AddProp(TEXT("BarrelOnStand"), At(HalfL - 60.f, HalfD + 60.f), Random.FRandRange(0.f, 360.f), 1.f, true);
	}
	else
	{
		AddProp(TEXT("OldWoodenBucketB"), At(-HalfL + 70.f, HalfD + 40.f), Random.FRandRange(0.f, 360.f), 1.f, false);
	}
	const float WoodEnd = Index % 2 ? -1.f : 1.f;
	const FVector2D Pile = At(WoodEnd * (HalfL + 70.f), -HalfD * 0.2f);
	AddWoodpile(Pile, House.Front, House.DepthCm * 0.55f, Random);
	if (Index == 0)
	{
		WoodpileSpot = Pile + Along * WoodEnd * 110.f;
	}
	if (Index == 1)
	{
		AddProp(TEXT("Ladder"), At(-WoodEnd * (HalfL - 80.f), -HalfD - 35.f), YawOf(Along), 1.f, false);
	}
}

void UAedirVillageSubsystem::AddFloor(const FHouse& House)
{
	// Earth rammed level from wall to wall, its sides going down behind the footing to under the lowest ground.
	const FVector2D Along = Perp(House.Front);
	const FTransform Frame(FRotator(0.f, YawOf(Along), 0.f), FVector(House.Middle, House.FloorZ));
	const FVector Half(House.LengthCm * 0.5f, House.DepthCm * 0.5f, FMath::Max(House.FloorZ - House.LowZ + 30.f, 20.f));
	UProceduralMeshComponent* Ground = NewObject<UProceduralMeshComponent>(Village);
	Ground->SetupAttachment(Village->GetRootComponent());
	Ground->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ground->SetCanEverAffectNavigation(false);
	Ground->RegisterComponent();
	Ground->SetWorldTransform(Frame);
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FProcMeshTangent> Tangents;
	const auto Face = [&](const FVector& Corner, const FVector& U, const FVector& V)
	{
		const int32 Base = Verts.Num();
		const FVector Normal = FVector::CrossProduct(U, V).GetSafeNormal();
		for (const FVector2D& Share : { FVector2D(0.0, 0.0), FVector2D(1.0, 0.0), FVector2D(0.0, 1.0), FVector2D(1.0, 1.0) })
		{
			Verts.Add(Corner + U * Share.X + V * Share.Y);
			Normals.Add(Normal);
			UVs.Add(FVector2D(Share.X * U.Size(), Share.Y * V.Size()) / 220.0);
			Tangents.Add(FProcMeshTangent(U.GetSafeNormal(), false));
		}
		Tris.Append({ Base, Base + 2, Base + 1, Base + 1, Base + 2, Base + 3 });
	};
	const FVector X(Half.X * 2.0, 0.0, 0.0);
	const FVector Y(0.0, Half.Y * 2.0, 0.0);
	const FVector Down(0.0, 0.0, -Half.Z);
	Face(FVector(-Half.X, -Half.Y, 0.0), X, Y);
	Face(FVector(-Half.X, Half.Y, 0.0), X, Down);
	Face(FVector(Half.X, -Half.Y, 0.0), -X, Down);
	Face(FVector(Half.X, Half.Y, 0.0), -Y, Down);
	Face(FVector(-Half.X, -Half.Y, 0.0), Y, Down);
	Ground->CreateMeshSection(0, Verts, Tris, Normals, UVs, TArray<FColor>(), Tangents, false);
	if (!FloorMaterial)
	{
		FloorMaterial = AedirScannedMaterial::Make(Village, TEXT("EarthFloor"), true);
	}
	if (FloorMaterial)
	{
		Ground->SetMaterial(0, FloorMaterial);
	}
	AddStop(Frame.TransformPosition(FVector(0.0, 0.0, -Half.Z * 0.5)), Frame.GetRotation(), FVector(Half.X, Half.Y, Half.Z * 0.5), true);
}

void UAedirVillageSubsystem::BuildRoom(const FHouse& House, int32 Index, FRandomStream& Random)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	const FVector2D Along = Perp(House.Front);
	const float HalfL = House.LengthCm * 0.5f;
	const float HalfD = House.DepthCm * 0.5f;
	const auto At = [&House, &Along](float X, float Y) { return House.Middle + Along * X + House.Front * Y; };
	// The room is laid out away from the door's swing.
	const float DoorSide = House.DoorAlongCm >= 0.f ? 1.f : -1.f;
	const float Floor = House.FloorZ;

	// The hearth in the middle: a ring of stones, embers, a fire that lights the room.
	const FVector2D Hearth = At(-DoorSide * HalfL * 0.12f, -HalfD * 0.05f);
	if (UStaticMesh* Rock = Kit(VillageStones[1]))
	{
		UInstancedStaticMeshComponent* Ring = Instances(Rock);
		constexpr int32 Stones = 13;
		for (int32 Stone = 0; Stone < Stones && Ring; ++Stone)
		{
			const FVector2D Out = Dir(Stone * UE_TWO_PI / Stones + Random.FRandRange(-0.06f, 0.06f));
			const float Size = Random.FRandRange(0.85f, 1.05f);
			Ring->AddInstance(PlaceOnFoot(Rock, FVector(Hearth + Out * 56.f, Floor - 4.f), Perp(Out), FVector(Size)), true);
		}
	}
	AddProp(TEXT("CoalA"), Hearth, 0.f, 1.4f, false);
	// Split logs leant together over the embers, and the flames among them.
	if (UStaticMesh* Log = Kit(TEXT("Firewood")))
	{
		for (int32 Tongue = 0; Tongue < 6; ++Tongue)
		{
			const FVector2D Out = Dir(Tongue * UE_TWO_PI / 6.f + Random.FRandRange(-0.25f, 0.25f));
			AddPole(Log, FVector(Hearth + Out * 32.f, Floor + 2.f), FVector(Hearth - Out * 5.f, Floor + 26.f), Random.FRandRange(7.f, 10.f));
		}
	}
	UStaticMesh* Card = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* Burning = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/M_AedirHearthFire.M_AedirHearthFire"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const FTransform FireAt(FVector(Hearth, Floor + 5.f));
	if (AAedirFlame* Fire = GetWorld()->SpawnActorDeferred<AAedirFlame>(AAedirFlame::StaticClass(), FireAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
	{
		// It gives the light and the crackle; its own thin tongues, made for torches, give way to the hearth's.
		Fire->Configure(S.HearthFlameCm, S.HearthCandelas, false);
		Fire->FinishSpawning(FireAt);
		Fire->Tags.Add(VillageTag);
		if (UInstancedStaticMeshComponent* Thin = Burning ? Fire->FindComponentByClass<UInstancedStaticMeshComponent>() : nullptr)
		{
			Thin->SetVisibility(false);
		}
	}
	UE_CLOG(!Burning, LogAedir, Warning, TEXT("[Village] the hearth's fire has no material: it gives light but shows no flames."));
	for (int32 Leaf = 0; Leaf < S.HearthFlameCards && Card && Burning; ++Leaf)
	{
		const float Tall = S.HearthFlameCm * Random.FRandRange(0.8f, 1.1f);
		const FVector2D Off = Dir(Leaf * 2.4f) * 6.f;
		// The plane stood upright, its texture's foot down, turned its share of the half circle.
		const FTransform Where(FRotator(0.f, Leaf * 180.f / S.HearthFlameCards, 90.f), FVector(Hearth + Off, Floor + 3.f + Tall * 0.5f), FVector(Tall * S.HearthFlameWidthShare, Tall, 1.f) / 100.f);
		if (UStaticMeshComponent* Flame = AddMesh(Card, Where))
		{
			UMaterialInstanceDynamic* Own = UMaterialInstanceDynamic::Create(Burning, Flame);
			Own->SetScalarParameterValue(TEXT("Seed"), Random.FRandRange(0.f, 5.f));
			Own->SetScalarParameterValue(TEXT("Brightness"), S.HearthFlameBrightness);
			Flame->SetMaterial(0, Own);
			Flame->SetCastShadow(false);
		}
	}
	// A soft light under the roof, so the room by day is dim, not black.
	UPointLightComponent* Fill = NewObject<UPointLightComponent>(Village);
	Fill->SetupAttachment(Village->GetRootComponent());
	Fill->SetIntensityUnits(ELightUnits::Candelas);
	Fill->SetIntensity(S.RoomFillCandelas);
	Fill->SetAttenuationRadius(S.RoomFillReachCm);
	Fill->SetLightColor(FLinearColor(1.f, 0.86f, 0.7f));
	Fill->SetCastShadows(false);
	Fill->SetSourceRadius(80.f);
	Fill->RegisterComponent();
	Fill->SetWorldLocation(FVector(House.Middle, Floor + 210.f * S.KitScale));

	// The table and its bench at the far end from the door, the bed along the back wall at the other, a chest at its foot.
	const float FarEnd = -DoorSide;
	AddProp(TEXT("OldWoodenTable"), At(FarEnd * (HalfL - 120.f), HalfD * 0.15f), YawOf(House.Front), 1.f, true, Floor);
	AddProp(TEXT("OldWoodenBench"), At(FarEnd * (HalfL - 200.f), HalfD * 0.15f), YawOf(House.Front), 1.f, true, Floor);
	AddProp(TEXT("OldWoodenCarafe"), At(FarEnd * (HalfL - 120.f), HalfD * 0.3f), 0.f, 0.42f, false, Floor + 80.f);
	// The bed: a low frame of boards with a straw tick on it.
	{
		const FVector2D Bed = At(DoorSide * (HalfL - 125.f), -HalfD + 70.f);
		if (UStaticMesh* Bench = Kit(TEXT("OldWoodenBench")))
		{
			const FFlatSize Flat = FlatSize(Bench);
			const float Scale = 190.f / FMath::Max(Flat.Along, 1.f);
			for (const float Side : { -1.f, 1.f })
			{
				const FVector2D P = Bed + House.Front * Side * 24.f;
				AddMesh(Bench, PlaceOnFoot(Bench, FVector(P, Floor), Along, FVector(Scale, 1.f, 0.8f)));
			}
			const float Top = Floor + Flat.Height * 0.8f;
			UProceduralMeshComponent* Tick = NewObject<UProceduralMeshComponent>(Village);
			Tick->SetupAttachment(Village->GetRootComponent());
			Tick->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Tick->RegisterComponent();
			Tick->SetWorldTransform(FTransform(FRotator(0.f, YawOf(Along), 0.f), FVector(Bed, Top)));
			// A soft flattened slab of straw, its edges rounded down.
			TArray<FVector> Verts;
			TArray<int32> Tris;
			TArray<FVector> Normals;
			TArray<FVector2D> UVs;
			constexpr int32 NX = 10, NY = 6;
			for (int32 Y = 0; Y <= NY; ++Y)
			{
				for (int32 X = 0; X <= NX; ++X)
				{
					const float U = X / float(NX) * 2.f - 1.f;
					const float V = Y / float(NY) * 2.f - 1.f;
					const float Edge = FMath::Max(FMath::Abs(U), FMath::Abs(V));
					const float Height = 16.f * FMath::Sqrt(FMath::Max(1.f - FMath::Pow(Edge, 6.f), 0.f)) + 1.f;
					Verts.Add(FVector(U * 95.f, V * 45.f, Height));
					Normals.Add(FVector(-U * 0.3f, -V * 0.3f, 1.f).GetSafeNormal());
					UVs.Add(FVector2D(0.47 + U * 0.17, 0.47 + V * 0.08));
				}
			}
			for (int32 Y = 0; Y < NY; ++Y)
			{
				for (int32 X = 0; X < NX; ++X)
				{
					const int32 A = Y * (NX + 1) + X;
					const int32 B = A + NX + 1;
					Tris.Append({ A, B, A + 1, A + 1, B, B + 1 });
				}
			}
			Tick->CreateMeshSection(0, Verts, Tris, Normals, UVs, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
			if (UMaterialInterface* Straw = Hay())
			{
				Tick->SetMaterial(0, Straw);
			}
			AddStop(FVector(Bed, (Floor + Top + 16.f) * 0.5f), FQuat(FVector::UpVector, FMath::Atan2(Along.Y, Along.X)), FVector(95.f, 50.f, (Top + 16.f - Floor) * 0.5f), false);
		}
		AddProp(TEXT("OldWoodenChest"), At(DoorSide * (HalfL - 260.f), -HalfD + 55.f), YawOf(House.Front), 0.9f, true, Floor);
	}
	// Pots and a bucket by the hearth, a sack of straw by the wall.
	AddProp(TEXT("OldMetalPotA"), Hearth + House.Front * 80.f + Along * 40.f, Random.FRandRange(0.f, 360.f), 1.f, false, Floor);
	AddProp(TEXT("OldWoodenBucketA"), At(FarEnd * (HalfL - 60.f), -HalfD + 50.f), Random.FRandRange(0.f, 360.f), 1.f, false, Floor);
	if (Index == 0)
	{
		AddProp(TEXT("JuteJug"), At(FarEnd * (HalfL - 50.f), HalfD - 60.f), 0.f, 1.f, false, Floor);
	}
}

void UAedirVillageSubsystem::BuildYards(FRandomStream& Random)
{
	// The well on the green.
	const float Ground = GroundZ(GreenCm);
	// Its wall: courses of field stone, each stone over the joint of the two below, dark down the middle.
	if (UStaticMesh* Rock = Kit(VillageStones[1]))
	{
		UInstancedStaticMeshComponent* Wall = Instances(Rock);
		constexpr int32 Round = 15;
		for (int32 Course = 0; Course < 5 && Wall; ++Course)
		{
			for (int32 Stone = 0; Stone < Round; ++Stone)
			{
				const FVector2D Out = Dir((Stone + (Course % 2) * 0.5f) * UE_TWO_PI / Round + Random.FRandRange(-0.05f, 0.05f));
				const float Size = Random.FRandRange(1.18f, 1.36f);
				Wall->AddInstance(PlaceOnFoot(Rock, FVector(GreenCm + Out * 82.f, Ground - 10.f + Course * 17.f), Perp(Out) * (Random.FRand() < 0.5f ? 1.0 : -1.0), FVector(Size, Size, Size * 0.92f)), true);
			}
		}
	}
	if (UStaticMesh* Disc = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
	{
		UStaticMeshComponent* Dark = AddMesh(Disc, FTransform(FQuat::Identity, FVector(GreenCm, Ground + 20.f), FVector(1.35f, 1.35f, 0.02f)));
		if (UMaterialInterface* Black = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineDebugMaterials/BlackUnlitMaterial.BlackUnlitMaterial"), nullptr, LOAD_NoWarn | LOAD_Quiet); Black && Dark)
		{
			Dark->SetMaterial(0, Black);
		}
	}
	AddStop(FVector(GreenCm, Ground + 45.f), FQuat::Identity, FVector(95.f, 95.f, 45.f), false);
	// The windlass over it, its trestles standing on the stones.
	AddProp(TEXT("OldWellCrank"), GreenCm, YawOf(PenX), 0.82f, false, Ground + 71.f);
	AddProp(TEXT("OldWoodenBucketB"), GreenCm + PenY * 130.f, 0.f, 1.f, false);
	AddProp(TEXT("OldWoodenBench"), GreenCm - PenY * 420.f + PenX * 150.f, YawOf(PenX) + 20.f, 1.f, true);

	// Gardens: fenced plots of turned soil behind the houses, a haystack by the field, a cart-load of firewood by the road.
	for (const FPlot& Garden : Gardens)
	{
		const FVector2D A = Garden.Middle - Garden.Along * Garden.HalfLengthCm - Perp(Garden.Along) * Garden.HalfWidthCm;
		const FVector2D B = Garden.Middle + Garden.Along * Garden.HalfLengthCm - Perp(Garden.Along) * Garden.HalfWidthCm;
		const FVector2D C = Garden.Middle + Garden.Along * Garden.HalfLengthCm + Perp(Garden.Along) * Garden.HalfWidthCm;
		const FVector2D D = Garden.Middle - Garden.Along * Garden.HalfLengthCm + Perp(Garden.Along) * Garden.HalfWidthCm;
		BuildFence(A, B, true, Random);
		BuildFence(B, C, true, Random);
		BuildFence(D, A, true, Random);
		// The side towards the house (C to D) is left open as the way in. Rows of leeks and greens stand on the beds.
		TArray<UInstancedStaticMeshComponent*> Greens;
		for (const TCHAR* Name : { TEXT("GrassClumps/SM_GrassClumps_A"), TEXT("GrassClumps/SM_GrassClumps_B"), TEXT("GrassClumps/SM_GrassClumps_C") })
		{
			if (UInstancedStaticMeshComponent* Many = Plants(Name))
			{
				Greens.Add(Many);
			}
		}
		// The beds lie between the paths trodden every 110 cm; two rows stand on each.
		AddRidges(Garden.Middle, Garden.Along, Garden.HalfLengthCm - 45.f, Garden.HalfWidthCm - 45.f, 110.f, UAedirVillageSettings::Get().RidgeHeightCm, 25.f);
		for (float Row = -Garden.HalfWidthCm + 51.f; Row < Garden.HalfWidthCm - 50.f && !Greens.IsEmpty(); Row += 27.5f)
		{
			if (FMath::Abs(FMath::Frac(Row / 110.f + 100.f) - 0.5f) > 0.26f)
			{
				continue;
			}
			UInstancedStaticMeshComponent* Kind = Greens[Random.RandHelper(Greens.Num())];
			const float Tall = Random.FRandRange(1.3f, 1.8f);
			for (float X = -Garden.HalfLengthCm + 70.f; X < Garden.HalfLengthCm - 60.f; X += 34.f)
			{
				if (Random.FRand() < 0.12f)
				{
					continue;
				}
				const FVector2D P = Garden.Middle + Garden.Along * (X + Random.FRandRange(-5.f, 5.f)) + Perp(Garden.Along) * (Row + Random.FRandRange(-4.f, 4.f));
				Kind->AddInstance(FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), FVector(P, GroundZ(P) + UAedirVillageSettings::Get().RidgeHeightCm * 0.5f), FVector(Tall * Random.FRandRange(0.8f, 1.15f))), true);
			}
		}
	}
	for (const FPlot& Field : Fields)
	{
		// Young corn along the ridges over the sown part, thinner towards the edges.
		TArray<UInstancedStaticMeshComponent*> Corn;
		for (const TCHAR* Asset : { TEXT("GrassClumps/SM_GrassClumps_A"), TEXT("GrassClumps/SM_GrassClumps_B"), TEXT("GrassClumps/SM_GrassClumps_C") })
		{
			if (UInstancedStaticMeshComponent* Many = Plants(Asset))
			{
				Corn.Add(Many);
			}
		}
		const UAedirVillageSettings& S = UAedirVillageSettings::Get();
		AddRidges(Field.Middle, Field.Along, Field.HalfLengthCm, Field.HalfWidthCm, S.FurrowSpacingCm, S.RidgeHeightCm, 110.f);
		const int32 Rows = FMath::FloorToInt(Field.HalfWidthCm / S.FurrowSpacingCm);
		for (int32 Row = -Rows; Row < Rows && !Corn.IsEmpty(); ++Row)
		{
			for (float X = Field.HalfLengthCm - 60.f; X > Field.HalfLengthCm * (1.f - 2.f * S.FieldSownShare); X -= S.FieldPlantCm)
			{
				if (Random.FRand() < 0.1f)
				{
					continue;
				}
				const FVector2D P = Field.Middle + Field.Along * (X + Random.FRandRange(-9.f, 9.f)) + Perp(Field.Along) * ((Row + 0.5f) * S.FurrowSpacingCm + Random.FRandRange(-8.f, 8.f));
				// Rooted near the ridge's crown, its height given whatever size the model was made.
				UInstancedStaticMeshComponent* Kind = Corn[Random.RandHelper(Corn.Num())];
				const float Made = FMath::Max(static_cast<float>(Kind->GetStaticMesh()->GetBoundingBox().GetSize().Z), 1.f);
				const float Tall = FMath::Lerp(static_cast<float>(S.CropHeightMinMaxCm.X), static_cast<float>(S.CropHeightMinMaxCm.Y), Random.FRand());
				Kind->AddInstance(FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), FVector(P, GroundZ(P) + S.RidgeHeightCm * 0.85f), FVector(Tall / Made)), true);
			}
		}
		HaystackSpot = Field.Middle - Field.Along * (Field.HalfLengthCm + 350.f);
		AddHayHeap(HaystackSpot, 210.f, 260.f, Random);
		AddBeam(Kit(VillageTimber), FVector(HaystackSpot, GroundZ(HaystackSpot) - 20.f), FVector(HaystackSpot, GroundZ(HaystackSpot) + 330.f), 12.f);
		AddProp(TEXT("OldScythe"), Field.Middle - Field.Along * (Field.HalfLengthCm + 120.f) + Perp(Field.Along) * 250.f, Random.FRandRange(0.f, 360.f), 1.f, false);
	}
	if (Road.Points.Num() > 2)
	{
		const FVector2D Way = (Road.Points[2] - Road.Points[1]).GetSafeNormal();
		AddWoodpile(Road.Points[1] + Perp(Way) * (Road.HalfWidthCm + 220.f), Way, 260.f, Random);
		AddProp(TEXT("StakesAndWedges/SM_StakesAndWedges_00"), Road.Points[1] + Perp(Way) * (Road.HalfWidthCm + 140.f) + Way * 200.f, Random.FRandRange(0.f, 360.f), 1.f, false);
	}
}

UInstancedStaticMeshComponent* UAedirVillageSubsystem::Plants(const TCHAR* Name)
{
	if (TObjectPtr<UInstancedStaticMeshComponent>* Found = PlantsByName.Find(Name))
	{
		return *Found;
	}
	FString Folder, Asset;
	FString(Name).Split(TEXT("/"), &Folder, &Asset);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Aedir/Megascans/Grass/%s/%s.%s"), *Folder, *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Mesh || !Village)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Village] the plant %s is missing."), Name);
		return nullptr;
	}
	// As the meadow's own grass is drawn: it moves with the wind, casts no shadow map and is left out of the bounced light.
	UInstancedStaticMeshComponent* Many = NewObject<UInstancedStaticMeshComponent>(Village);
	Many->SetStaticMesh(Mesh);
	Many->SetMobility(EComponentMobility::Movable);
	Many->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Many->SetCanEverAffectNavigation(false);
	Many->SetCastShadow(false);
	Many->SetReceivesDecals(false);
	Many->SetAffectDynamicIndirectLighting(false);
	Many->SetAffectDistanceFieldLighting(false);
	Many->SetVisibleInRayTracing(false);
	Many->SetCullDistances(9000, 12000);
	Many->SetupAttachment(Village->GetRootComponent());
	Many->RegisterComponent();
	PlantsByName.Add(Name, Many);
	return Many;
}

bool UAedirVillageSubsystem::IsYardFree(const FVector2D& At, float RadiusCm) const
{
	if (OutsidePlot(At, PenMiddle, PenX, PenHalfCm + ShedDepthCm, PenHalfCm) < RadiusCm + 60.f || FVector2D::Distance(At, GreenCm) < 330.f + RadiusCm)
	{
		return false;
	}
	for (const FHouse& House : Houses)
	{
		if (OutsidePlot(At, House.Middle, Perp(House.Front), House.LengthCm * 0.5f, House.DepthCm * 0.5f) < RadiusCm * 0.5f)
		{
			return false;
		}
	}
	for (const TArray<FPlot>* Plots : { &Fields, &Gardens })
	{
		for (const FPlot& Plot : *Plots)
		{
			if (OutsidePlot(At, Plot.Middle, Plot.Along, Plot.HalfLengthCm, Plot.HalfWidthCm) < RadiusCm + 30.f)
			{
				return false;
			}
		}
	}
	for (const FLine* Line : { &Lane, &Road })
	{
		if (Line->Points.Num() > 1 && DistanceToLine(Line->Points, At) < Line->HalfWidthCm + RadiusCm + 30.f)
		{
			return false;
		}
	}
	for (const FLine& Path : Paths)
	{
		if (DistanceToLine(Path.Points, At) < Path.HalfWidthCm + RadiusCm + 20.f)
		{
			return false;
		}
	}
	return IsFootprintClear(At, FVector2D(1.0, 0.0), RadiusCm, RadiusCm);
}

void UAedirVillageSubsystem::AddLeaning(const TCHAR* Name, const FVector2D& Foot, const FVector2D& Toward, float LeanDegrees, bool bOtherEndUp)
{
	UStaticMesh* Mesh = Kit(Name);
	if (!Mesh)
	{
		return;
	}
	const FBox Box = Mesh->GetBoundingBox();
	const FVector Size = Box.GetSize();
	const int32 Long = Size.X >= Size.Y && Size.X >= Size.Z ? 0 : (Size.Y >= Size.Z ? 1 : 2);
	FVector Up = FVector::ZeroVector;
	Up[Long] = bOtherEndUp ? -1.0 : 1.0;
	const float Lean = FMath::DegreesToRadians(LeanDegrees);
	const FVector Way(Toward.X * FMath::Sin(Lean), Toward.Y * FMath::Sin(Lean), FMath::Cos(Lean));
	const FQuat Turn = FQuat::FindBetweenNormals(Up, Way);
	AddMesh(Mesh, FTransform(Turn, FVector(Foot, GroundZ(Foot) - 3.f) + Way * (Size[Long] * 0.5) - Turn.RotateVector(Box.GetCenter())));
}

void UAedirVillageSubsystem::AddWashing(const FVector2D& From, const FVector2D& To, FRandomStream& Random)
{
	UStaticMesh* Wood = Kit(VillageTimber);
	const float Length = static_cast<float>(FVector2D::Distance(From, To));
	const FVector2D Along = (To - From) / FMath::Max(Length, 1.f);
	constexpr float Height = 205.f;
	constexpr float Sag = 16.f;
	const FVector A(From, GroundZ(From) + Height);
	const FVector B(To, GroundZ(To) + Height);
	for (const FVector& Top : { A, B })
	{
		const FVector Out = FVector(Along, 0.0) * (Top == A ? -14.0 : 14.0);
		AddBeam(Wood, Top - FVector(0.f, 0.f, Height + 45.f), Top + Out + FVector(0.f, 0.f, 9.f), 9.f);
		AddStop(Top - FVector(0.f, 0.f, Height * 0.5f), FQuat::Identity, FVector(5.f, 5.f, Height * 0.5f), false);
	}
	const auto Rope = [&](float Share) { return FMath::Lerp(A, B, Share) - FVector(0.f, 0.f, Sag * 4.f * Share * (1.f - Share)); };
	for (int32 Piece = 0; Piece < 10; ++Piece)
	{
		AddPole(Wood, Rope(Piece / 10.f), Rope((Piece + 1) / 10.f), 1.3f);
	}
	// Sheets, shirts' lengths and cloths of undyed linen and wool dyed with madder and woad, thrown over the line and hanging in folds.
	const FLinearColor Dyes[] = { FLinearColor(0.56f, 0.51f, 0.41f), FLinearColor(0.44f, 0.38f, 0.29f), FLinearColor(0.25f, 0.085f, 0.06f), FLinearColor(0.62f, 0.58f, 0.49f), FLinearColor(0.10f, 0.15f, 0.21f) };
	int32 Dye = Random.RandHelper(UE_ARRAY_COUNT(Dyes));
	float X = Random.FRandRange(35.f, 60.f);
	while (X < Length - 90.f)
	{
		const float Wide = FMath::Min(Random.FRandRange(55.f, 125.f), Length - 35.f - X);
		const float Drop = Random.FRandRange(60.f, 125.f);
		const float Fold = Random.FRandRange(13.f, 19.f);
		const float Phase = Random.FRandRange(0.f, UE_TWO_PI);
		UProceduralMeshComponent* Cloth = NewObject<UProceduralMeshComponent>(Village);
		Cloth->SetupAttachment(Village->GetRootComponent());
		Cloth->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Cloth->SetCanEverAffectNavigation(false);
		Cloth->RegisterComponent();
		constexpr int32 Across = 40;
		constexpr int32 Down = 14;
		TArray<FVector> Verts;
		TArray<FVector2D> UVs;
		TArray<int32> Tris;
		const FVector Side(Perp(Along), 0.0);
		for (int32 Row = 0; Row <= Down; ++Row)
		{
			// Over the line and down the far side a little, then all the way down the near one.
			const float Hang = FMath::Lerp(-0.35f, 1.f, Row / float(Down)) * Drop;
			for (int32 Column = 0; Column <= Across; ++Column)
			{
				const float U = Column / float(Across);
				const float Deep = FMath::Clamp(FMath::Abs(Hang) / 50.f, 0.f, 1.f);
				// Gathered a little at the line, the folds opening downwards.
				const float Wave = FMath::Sin(U * Wide / Fold * UE_TWO_PI * 0.5f + Phase) * (1.2f + 4.2f * Deep) + FMath::Sin(U * 5.1f + Phase * 2.f) * 3.f * Deep;
				const FVector At = Rope((X + U * Wide) / Length) + Side * ((Hang < 0.f ? -1.6f : 1.6f) + Wave) - FVector(0.f, 0.f, FMath::Abs(Hang) + FMath::Sin(U * 7.f + Phase) * 1.5f * Deep - 0.8f);
				Verts.Add(At);
				UVs.Add(FVector2D(U * Wide, Hang) / 40.f);
			}
		}
		for (int32 Row = 0; Row < Down; ++Row)
		{
			for (int32 Column = 0; Column < Across; ++Column)
			{
				const int32 I = Row * (Across + 1) + Column;
				Tris.Append({ I, I + Across + 1, I + 1, I + 1, I + Across + 1, I + Across + 2 });
			}
		}
		TArray<FVector> Normals;
		TArray<FProcMeshTangent> Tangents;
		UKismetProceduralMeshLibrary::CalculateTangentsForMesh(Verts, Tris, UVs, Normals, Tangents);
		Cloth->CreateMeshSection(0, Verts, Tris, Normals, UVs, TArray<FColor>(), Tangents, false);
		if (UMaterialInterface* Look = ClothLook(Dyes[Dye], Random))
		{
			Cloth->SetMaterial(0, Look);
		}
		Dye = (Dye + 1 + Random.RandHelper(2)) % UE_ARRAY_COUNT(Dyes);
		X += Wide + Random.FRandRange(8.f, 45.f);
	}
}

UMaterialInterface* UAedirVillageSubsystem::ClothLook(const FLinearColor& Dye, FRandomStream& Random)
{
	// Hand-woven stuff: threads of uneven thickness and dye, on the scanned two-sided material.
	UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/MI_AedirScannedTwoSided.MI_AedirScannedTwoSided"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	constexpr int32 Side = 128;
	UTexture2D* Weave = UTexture2D::CreateTransient(Side, Side, PF_B8G8R8A8);
	if (!Master || !Weave)
	{
		return nullptr;
	}
	TArray<float> Threads;
	for (int32 Index = 0; Index < Side * 2; ++Index)
	{
		Threads.Add(Random.FRandRange(0.86f, 1.08f));
	}
	FColor* Texels = static_cast<FColor*>(Weave->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
	for (int32 Y = 0; Y < Side; ++Y)
	{
		for (int32 X = 0; X < Side; ++X)
		{
			const float Lie = (X + Y) % 2 ? Threads[X] : Threads[Side + Y];
			Texels[Y * Side + X] = (Dye * Lie).ToFColor(true);
		}
	}
	Weave->GetPlatformData()->Mips[0].BulkData.Unlock();
	Weave->SRGB = true;
	Weave->UpdateResource();
	UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Master, Village);
	Look->SetTextureParameterValue(TEXT("BaseColor"), Weave);
	if (UTexture* Normal = LoadObject<UTexture>(nullptr, TEXT("/Game/Aedir/Cloth/T_AedirLinenWeave_N.T_AedirLinenWeave_N"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Look->SetTextureParameterValue(TEXT("Normal"), Normal);
	}
	if (UTexture* Dull = LoadObject<UTexture>(nullptr, TEXT("/Game/Megascans/3D_Assets/MedievalShirtWhite/T_MedievalShirtWhite_RMF.T_MedievalShirtWhite_RMF"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Look->SetTextureParameterValue(TEXT("Masks"), Dull);
	}
	return Look;
}

void UAedirVillageSubsystem::AddRidges(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfWidthCm, float SpacingCm, float HeightCm, float EdgeCm)
{
	if (HeightCm <= 0.f || SpacingCm < 20.f)
	{
		return;
	}
	const FVector2D Across = Perp(Along);
	const float StepX = 34.f;
	const float StepY = SpacingCm / 10.f;
	const int32 CountX = FMath::CeilToInt(HalfLengthCm * 2.f / StepX);
	const int32 CountY = FMath::CeilToInt(HalfWidthCm * 2.f / StepY);
	const FVector Origin(Middle, GroundZ(Middle));
	TArray<FVector> Verts;
	TArray<FVector2D> UVs;
	TArray<int32> Tris;
	Verts.Reserve((CountX + 1) * (CountY + 1));
	for (int32 Y = 0; Y <= CountY; ++Y)
	{
		const float V = -HalfWidthCm + Y * HalfWidthCm * 2.f / CountY;
		for (int32 X = 0; X <= CountX; ++X)
		{
			const float U = -HalfLengthCm + X * HalfLengthCm * 2.f / CountX;
			const FVector2D P = Middle + Along * U + Across * V;
			// The plough wanders; the ridge crumbles here and there and runs out at the plot's edge, under the ground.
			const float Wander = (Noise(P, 700.f, 3.7f) - 0.5f) * SpacingCm * 0.22f;
			const float Ridge = 0.5f - 0.5f * FMath::Cos((V + Wander) / SpacingCm * UE_TWO_PI);
			const float Inside = -OutsidePlot(P, Middle, Along, HalfLengthCm, HalfWidthCm) + (Noise(P, 210.f, 7.7f) - 0.5f) * EdgeCm;
			const float In = FMath::SmoothStep(0.f, EdgeCm, Inside);
			const float Clods = (Noise(P, 31.f, 2.3f) - 0.5f) * 0.55f + (Noise(P, 13.f, 6.9f) - 0.5f) * 0.3f;
			const float Lift = HeightCm * (Ridge * (0.72f + 0.5f * Noise(P, 160.f, 1.3f)) + Clods * (0.35f + 0.65f * Ridge)) * In - 3.f - (1.f - In) * 9.f;
			Verts.Add(FVector(P, GroundZ(P) + Lift) - Origin);
			UVs.Add(FVector2D(U, V) / 220.f);
		}
	}
	for (int32 Y = 0; Y < CountY; ++Y)
	{
		for (int32 X = 0; X < CountX; ++X)
		{
			const int32 I = Y * (CountX + 1) + X;
			Tris.Append({ I, I + CountX + 1, I + 1, I + 1, I + CountX + 1, I + CountX + 2 });
		}
	}
	TArray<FVector> Normals;
	TArray<FProcMeshTangent> Tangents;
	Normals.SetNumUninitialized(Verts.Num());
	Tangents.SetNum(Verts.Num());
	for (int32 Y = 0; Y <= CountY; ++Y)
	{
		for (int32 X = 0; X <= CountX; ++X)
		{
			const auto At = [&](int32 AtX, int32 AtY) { return Verts[FMath::Clamp(AtY, 0, CountY) * (CountX + 1) + FMath::Clamp(AtX, 0, CountX)]; };
			const FVector Run = At(X + 1, Y) - At(X - 1, Y);
			const FVector Normal = FVector::CrossProduct(Run, At(X, Y + 1) - At(X, Y - 1)).GetSafeNormal();
			Normals[Y * (CountX + 1) + X] = Normal.Z < 0.0 ? -Normal : Normal;
			Tangents[Y * (CountX + 1) + X] = FProcMeshTangent(Run.GetSafeNormal(), false);
		}
	}
	UProceduralMeshComponent* Earth = NewObject<UProceduralMeshComponent>(Village);
	Earth->SetupAttachment(Village->GetRootComponent());
	Earth->bUseComplexAsSimpleCollision = true;
	Earth->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Earth->SetCanEverAffectNavigation(false);
	Earth->SetCastShadow(true);
	Earth->RegisterComponent();
	Earth->SetWorldLocation(Origin);
	Earth->CreateMeshSection(0, Verts, Tris, Normals, UVs, TArray<FColor>(), Tangents, true);
	if (!TilledMaterial)
	{
		// The rammed floor's material with dark turned earth on it.
		TilledMaterial = AedirScannedMaterial::Make(Village, TEXT("EarthFloor"), true);
		if (UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(TilledMaterial))
		{
			if (UTexture* Dark = LoadObject<UTexture>(nullptr, TEXT("/Game/Aedir/Megascans/TilledEarth/T_TilledEarth_BaseColor.T_TilledEarth_BaseColor"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Look->SetTextureParameterValue(TEXT("BaseColor"), Dark);
			}
			if (UTexture* Clods = LoadObject<UTexture>(nullptr, TEXT("/Game/Aedir/Megascans/MuddyGround/T_MuddyGround_Normal.T_MuddyGround_Normal"), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Look->SetTextureParameterValue(TEXT("Normal"), Clods);
			}
		}
	}
	if (TilledMaterial)
	{
		Earth->SetMaterial(0, TilledMaterial);
	}
}

void UAedirVillageSubsystem::DressYard(const FHouse& House, int32 Index, FRandomStream& Random)
{
	const FVector2D Along = Perp(House.Front);
	const float HalfL = House.LengthCm * 0.5f;
	const float HalfD = House.DepthCm * 0.5f;
	const auto At = [&House, &Along](float X, float Y) { return House.Middle + Along * X + House.Front * Y; };
	const float Any = Random.FRandRange(0.f, 360.f);
	// The woodpile stands at this gable, so the work with wood does too; the beasts and the washing keep to the other.
	const float WoodEnd = Index % 2 ? -1.f : 1.f;
	const float DoorX = House.DoorAlongCm;
	const float BenchSide = DoorX > 0.f ? -1.f : 1.f;
	const auto Put = [&](const TCHAR* Name, const FVector2D& Where, float Yaw, float Radius, bool bStop, float Scale = 1.f)
	{
		return IsYardFree(Where, Radius) ? AddProp(Name, Where, Yaw, Scale, bStop) : nullptr;
	};

	// By every door: a jug or a churn, and tools leant on the wall.
	AddProp(Index % 3 == 0 ? TEXT("MedievalButterChurn") : TEXT("JuteJug"), At(DoorX - BenchSide * 105.f, HalfD + 48.f), Any, 1.f, false);
	AddLeaning(Index % 2 ? TEXT("OldShovel") : TEXT("Branch"), At(DoorX - BenchSide * 165.f, HalfD + 58.f), -House.Front, 11.f, false);

	// A chopping place by the woodpile: the block, its axe, split logs lying about.
	const FVector2D Block = At(WoodEnd * (HalfL + 215.f), -HalfD * 0.1f);
	if (Put(TEXT("OldStump"), Block, Any, 45.f, true, 0.8f))
	{
		if (UStaticMesh* Log = Kit(TEXT("Firewood")))
		{
			for (int32 Piece = 0; Piece < 14; ++Piece)
			{
				const FVector2D P = Block + Dir(Random.FRandRange(0.f, UE_TWO_PI)) * Random.FRandRange(48.f, 135.f);
				const FQuat Lying = FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f).Quaternion() * FRotator(0.f, 0.f, Random.FRandRange(0.f, 360.f)).Quaternion();
				AddMesh(Log, FTransform(Lying, FVector(P, GroundZ(P) + 4.f), FVector(Random.FRandRange(1.3f, 1.9f), 1.4f, 1.4f)));
			}
		}
		AddLeaning(TEXT("Axe"), Block + (House.Middle - Block).GetSafeNormal() * -34.f, (House.Middle - Block).GetSafeNormal(), 24.f, false);
	}

	const FVector2D Other = At(-WoodEnd * (HalfL + 260.f), -30.f);
	if (Index % 3 == 2)
	{
		// The beast's place: a rail to tie it to, its trough, hay thrown down and what it leaves.
		if (Put(TEXT("HorseHitchingPost"), Other, YawOf(House.Front), 150.f, true))
		{
			Put(TEXT("OldWoodenTrough"), Other + Along * WoodEnd * -120.f, YawOf(House.Front), 90.f, true);
			AddHayHeap(Other + Along * WoodEnd * -110.f - House.Front * 215.f, 75.f, 42.f, Random);
			for (int32 Heap = 0; Heap < 4; ++Heap)
			{
				const FVector2D P = Other + Along * Random.FRandRange(-170.f, 170.f) + House.Front * Random.FRandRange(-240.f, 240.f);
				AddProp(TEXT("HorseManure"), P, Random.FRandRange(0.f, 360.f), Random.FRandRange(0.7f, 1.f), false);
			}
		}
	}
	else
	{
		// Washing on a line, beside the house or else behind it.
		for (const FVector2D& Middle : { Other, At(0.f, -HalfD - 300.f), At(-WoodEnd * (HalfL + 330.f), HalfD * 0.8f) })
		{
			const FVector2D Way = Middle.Equals(Other) ? House.Front : Along;
			if (IsYardFree(Middle, 40.f) && IsYardFree(Middle + Way * 210.f, 40.f) && IsYardFree(Middle - Way * 210.f, 40.f))
			{
				AddWashing(Middle - Way * 210.f, Middle + Way * 210.f, Random);
				AddProp(TEXT("OldWoodenBucketA"), Middle + Way * 70.f + Perp(Way) * 75.f, Any, 1.f, false);
				break;
			}
		}
	}
	if (Index % 3 == 1)
	{
		Put(TEXT("StakesAndWedges/SM_StakesAndWedges_00"), At(WoodEnd * (HalfL + 120.f), HalfD * 0.9f), Any, 50.f, false);
		Put(TEXT("OldWoodenTrough"), At(-BenchSide * (HalfL - 150.f), HalfD + 95.f), YawOf(Along), 60.f, true, 0.7f);
	}
}

void UAedirVillageSubsystem::SowTufts(FRandomStream& Random)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	TArray<UInstancedStaticMeshComponent*> Kinds;
	TArray<TArray<FTransform>> Placed;
	for (const TCHAR* Name : { TEXT("GrassClumps/SM_GrassClumps_A"), TEXT("GrassClumps/SM_GrassClumps_B"), TEXT("GrassClumps/SM_GrassClumps_C"), TEXT("WildGrass/SM_WildGrass_A"),
		TEXT("WildGrass/SM_WildGrass_C"), TEXT("WildGrass/SM_WildGrass_E"), TEXT("WildGrass/SM_WildGrass_G"), TEXT("MeadowGrass/SM_MeadowGrass_A"), TEXT("MeadowGrass/SM_MeadowGrass_D") })
	{
		if (UInstancedStaticMeshComponent* Many = Plants(Name))
		{
			Kinds.Add(Many);
		}
	}
	Placed.SetNum(Kinds.Num());
	int32 Count = 0;
	const auto Tuft = [&](const FVector2D& P, float Share, float TallShare)
	{
		// In drifts, not one after another.
		if (Kinds.IsEmpty() || Random.FRand() > Share * S.TuftShare * FMath::SmoothStep(0.3f, 0.55f, Noise(P, 190.f, 15.7f)) * 1.35f)
		{
			return;
		}
		const int32 Kind = Random.RandHelper(Kinds.Num());
		const float Made = FMath::Max(static_cast<float>(Kinds[Kind]->GetStaticMesh()->GetBoundingBox().GetSize().Z), 1.f);
		const float Tall = FMath::Lerp(static_cast<float>(S.TuftHeightMinMaxCm.X), static_cast<float>(S.TuftHeightMinMaxCm.Y), Random.FRand()) * TallShare;
		Placed[Kind].Add(FTransform(FRotator(Random.FRandRange(-7.f, 7.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-7.f, 7.f)), FVector(P, GroundZ(P) - 1.5f), FVector(FMath::Clamp(Tall / Made, 0.25f, 1.4f))));
		++Count;
	};
	const auto AlongEdge = [&](const FVector2D& From, const FVector2D& To, const FVector2D& Out, float Nearest, float Furthest, float Share, float TallShare)
	{
		const float Length = static_cast<float>(FVector2D::Distance(From, To));
		for (float Run = 0.f; Run < Length; Run += S.TuftSpacingCm * Random.FRandRange(0.6f, 1.4f))
		{
			Tuft(FMath::Lerp(From, To, Run / Length) + Out * Random.FRandRange(Nearest, Furthest), Share, TallShare);
		}
	};
	// Round every house but before its door, thickest at the back; two lines of it, so it runs out unevenly.
	for (const FHouse& House : Houses)
	{
		const FVector2D Along = Perp(House.Front);
		const float HalfL = House.LengthCm * 0.5f;
		const float HalfD = House.DepthCm * 0.5f;
		const auto At = [&](float X, float Y) { return House.Middle + Along * X + House.Front * Y; };
		for (int32 Line = 0; Line < 2; ++Line)
		{
			const float Near = Line ? 48.f : 26.f;
			const float Far = Line ? 115.f : 52.f;
			const float Share = Line ? 0.55f : 1.f;
			AlongEdge(At(-HalfL, -HalfD), At(HalfL, -HalfD), -House.Front, Near, Far, Share, 1.f);
			AlongEdge(At(-HalfL, -HalfD), At(-HalfL, HalfD), -Along, Near, Far, Share, 0.9f);
			AlongEdge(At(HalfL, -HalfD), At(HalfL, HalfD), Along, Near, Far, Share, 0.9f);
			AlongEdge(At(-HalfL, HalfD), At(House.DoorAlongCm - 130.f, HalfD), House.Front, Near, Far * 0.8f, Share * 0.9f, 0.75f);
			AlongEdge(At(House.DoorAlongCm + 130.f, HalfD), At(HalfL, HalfD), House.Front, Near, Far * 0.8f, Share * 0.9f, 0.75f);
		}
	}
	const auto RoundPlot = [&](const FVector2D& Middle, const FVector2D& Along, float HalfLength, float HalfWidth, float Near, float Far, float Share, float TallShare)
	{
		const FVector2D Across = Perp(Along);
		for (const float Side : { -1.f, 1.f })
		{
			AlongEdge(Middle - Along * HalfLength + Across * Side * HalfWidth, Middle + Along * HalfLength + Across * Side * HalfWidth, Across * Side, Near, Far, Share, TallShare);
			AlongEdge(Middle - Across * HalfWidth + Along * Side * HalfLength, Middle + Across * HalfWidth + Along * Side * HalfLength, Along * Side, Near, Far, Share, TallShare);
		}
	};
	for (const FPlot& Garden : Gardens)
	{
		RoundPlot(Garden.Middle, Garden.Along, Garden.HalfLengthCm, Garden.HalfWidthCm, 6.f, 45.f, 1.f, 1.f);
	}
	for (const FPlot& Field : Fields)
	{
		RoundPlot(Field.Middle, Field.Along, Field.HalfLengthCm, Field.HalfWidthCm, -40.f, 130.f, 1.f, 0.8f);
		RoundPlot(Field.Middle, Field.Along, Field.HalfLengthCm, Field.HalfWidthCm, 20.f, 220.f, 0.8f, 0.7f);
	}
	RoundPlot(PenMiddle, PenX, PenHalfCm, PenHalfCm, 8.f, 70.f, 0.9f, 1.f);
	// On both edges of the ways and, thinner and trodden low, between the ruts.
	const auto OnWay = [&](const FLine& Line, float Share, bool bBetween)
	{
		for (int32 Index = 0; Index + 1 < Line.Points.Num(); ++Index)
		{
			const FVector2D A = Line.Points[Index];
			const FVector2D B = Line.Points[Index + 1];
			const FVector2D Side = Perp((B - A).GetSafeNormal());
			AlongEdge(A, B, Side, Line.HalfWidthCm * 0.75f, Line.HalfWidthCm + 130.f, Share, 0.55f);
			AlongEdge(A, B, -Side, Line.HalfWidthCm * 0.75f, Line.HalfWidthCm + 130.f, Share, 0.55f);
			if (bBetween)
			{
				AlongEdge(A, B, Side, -24.f, 24.f, Share * S.GrassBetweenRuts, 0.35f);
			}
		}
	};
	OnWay(Lane, 0.9f, true);
	OnWay(Road, 0.9f, true);
	for (const FLine& Path : Paths)
	{
		OnWay(Path, 1.1f, false);
	}
	for (int32 Kind = 0; Kind < Kinds.Num(); ++Kind)
	{
		Kinds[Kind]->AddInstances(Placed[Kind], false, true, false);
	}
	UE_LOG(LogAedir, Log, TEXT("[Village] %d tufts of rank grass at the walls, fences and ways."), Count);
}

void UAedirVillageSubsystem::SetGroundLook(float Amount) const
{
	UMaterialParameterCollection* Look = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Aedir/Materials/MPC_AedirGround.MPC_AedirGround"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Look)
	{
		return;
	}
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	UWorld* World = GetWorld();
	UKismetMaterialLibrary::SetScalarParameterValue(World, Look, TEXT("MeadowVariation"), S.MeadowVariation * Amount);
	UKismetMaterialLibrary::SetScalarParameterValue(World, Look, TEXT("MeadowTufts"), S.MeadowTufts * Amount);
	UKismetMaterialLibrary::SetScalarParameterValue(World, Look, TEXT("WornBorderCm"), S.WornBorderCm * Amount);
	UKismetMaterialLibrary::SetVectorParameterValue(World, Look, TEXT("MeadowDry"), S.MeadowDry);
	UKismetMaterialLibrary::SetVectorParameterValue(World, Look, TEXT("MeadowDeep"), S.MeadowDeep);
	UE_LOG(LogAedir, Log, TEXT("[Village] ground look %.2f."), Amount);
}

static FAutoConsoleCommandWithWorldAndArgs AedirGroundLookCommand(TEXT("aedir.GroundLook"), TEXT("The meadow's colours from afar and the worn borders of ways and yards, 0 (plain) to 1."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr;
		if (Village && !Args.IsEmpty())
		{
			Village->SetGroundLook(FMath::Clamp(FCString::Atof(*Args[0]), 0.f, 1.f));
		}
	}));

void UAedirVillageSubsystem::PaintGround()
{
	SetGroundLook(UAedirVillageSettings::Get().GroundLook);
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	Mask.SetNumZeroed(MaskSize * MaskSize * 4);
	// Lays one channel over a stretch of cells, as much as the shape says, keeping the most of what was there.
	const auto Paint = [this](const FBox2D& Area, TFunctionRef<FVector4f(const FVector2D&)> Shape)
	{
		const int32 X0 = FMath::Clamp(FMath::FloorToInt((Area.Min.X - MaskOriginCm) / MaskCellCm), 0, MaskSize - 1);
		const int32 X1 = FMath::Clamp(FMath::CeilToInt((Area.Max.X - MaskOriginCm) / MaskCellCm), 0, MaskSize - 1);
		const int32 Y0 = FMath::Clamp(FMath::FloorToInt((Area.Min.Y - MaskOriginCm) / MaskCellCm), 0, MaskSize - 1);
		const int32 Y1 = FMath::Clamp(FMath::CeilToInt((Area.Max.Y - MaskOriginCm) / MaskCellCm), 0, MaskSize - 1);
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			for (int32 X = X0; X <= X1; ++X)
			{
				const FVector2D P(MaskOriginCm + (X + 0.5f) * MaskCellCm, MaskOriginCm + (Y + 0.5f) * MaskCellCm);
				const FVector4f Amount = Shape(P);
				uint8* Cell = &Mask[(Y * MaskSize + X) * 4];
				for (int32 Channel = 0; Channel < 4; ++Channel)
				{
					const uint8 Value = static_cast<uint8>(FMath::Clamp(Amount[Channel], 0.f, 1.f) * 255.f + 0.5f);
					uint8& Byte = Cell[MaskByte[Channel]];
					Byte = FMath::Max(Byte, Value);
				}
			}
		}
	};
	const auto Around = [](const FVector2D& Middle, float Reach) { return FBox2D(Middle - FVector2D(Reach), Middle + FVector2D(Reach)); };
	const auto Feather = [](float Outside, float Width) { return 1.f - FMath::SmoothStep(0.f, Width, Outside); };
	// Worn ground that is half gone is gone in patches, down to the size of a foot: whole where it is whole, tatters at its edge.
	const auto Broken = [](const FVector2D& P, float Amount)
	{
		const float Grain = Noise(P, 170.f, 11.3f) * 0.4f + Noise(P, 75.f, 12.9f) * 0.35f + Noise(P, 38.f, 14.1f) * 0.25f;
		return FMath::SmoothStep(-0.38f, 0.38f, Amount - 0.12f - Grain * 0.76f) * FMath::Min(1.f, Amount * 2.f);
	};

	// The pen: trodden earth all over, mud in patches and thickest by the gate, the trough and the shed; worn grass at its edge.
	Paint(Around(PenMiddle, PenHalfCm * 1.6f + ShedDepthCm), [&](const FVector2D& P)
	{
		const float Out = OutsidePlot(P, PenMiddle, PenX, PenHalfCm, PenHalfCm);
		const float Edge = Feather(Out + 60.f, 260.f) * (0.75f + 0.25f * Noise(P, 380.f, 1.7f));
		const float Gate = FMath::Max(0.f, 1.f - static_cast<float>(FVector2D::Distance(P, PenMiddle + PenX * PenHalfCm)) / 650.f);
		const float Trough = FMath::Max(0.f, 1.f - static_cast<float>(FVector2D::Distance(P, PenMiddle - PenX * (PenHalfCm - 110.f) - PenY * PenHalfCm * 0.45f)) / 420.f);
		const float ShedFloor = OutsidePlot(P, ShedMiddle - PenX * ShedDepthCm * 0.5f, PenY, ShedHalfWidthCm, ShedDepthCm * 0.5f) < 0.f ? 0.7f : 0.f;
		const float Patches = FMath::SmoothStep(0.52f, 0.72f, Noise(P, 520.f, 4.2f)) * 0.85f;
		const float MudAmount = FMath::Max(FMath::Max(Patches, Gate * 0.9f), FMath::Max(Trough, ShedFloor)) * Edge;
		// Dry, paler ground where it is trodden least, so the pen is not one flat colour.
			const float Dry = FMath::SmoothStep(0.5f, 0.75f, Noise(P, 700.f, 8.3f)) * Edge * (1.f - MudAmount) * 0.8f;
			return FVector4f(Edge * (1.f - MudAmount * 0.85f) * (1.f - Dry * 0.6f), MudAmount, Dry, 0.f);
	});
	// The lane from the gate to the green and the road out: dry packed soil with muddy ruts, its edges trodden.
	const auto PaintLine = [&](const FLine& Line, float SoilShare, bool bRuts)
	{
		FBox2D Area(ForceInit);
		for (const FVector2D& Point : Line.Points)
		{
			Area += Point;
		}
		Area = Area.ExpandBy(Line.HalfWidthCm + 300.f);
		Paint(Area, [&](const FVector2D& P)
		{
			const float Off = DistanceToLine(Line.Points, P);
			const float Edge = FMath::Min(S.WornEdgeCm, Line.HalfWidthCm * 1.3f);
			float Body = Broken(P, Feather(Off - Line.HalfWidthCm * 0.6f - (Noise(P, 340.f, 2.9f) - 0.5f) * Line.HalfWidthCm * 0.9f, Edge));
			// Two ruts pressed by the wheels, wandering a little, deep here and dry there; grass holds on between them.
			const float Wheel = FMath::Abs(Off + (Noise(P, 420.f, 5.7f) - 0.5f) * 30.f - S.RutGaugeCm * 0.5f);
			const float Rut = bRuts ? FMath::Max(0.f, 1.f - Wheel / 30.f) * (0.45f + 0.55f * FMath::SmoothStep(0.35f, 0.6f, Noise(P, 300.f, 9.4f))) : 0.f;
			const float Between = bRuts ? S.GrassBetweenRuts * Feather(Off - 14.f, 26.f) * FMath::SmoothStep(0.35f, 0.6f, Noise(P, 230.f, 3.3f) * 0.6f + Noise(P, 60.f, 1.9f) * 0.4f) : 0.f;
			Body *= 1.f - Between;
			return FVector4f(Body * (1.f - SoilShare) * (1.f - Rut), FMath::Max(Rut, 0.f) * FMath::Max(Body, 0.6f * Rut), Body * SoilShare * (1.f - Rut * 0.8f), 0.f);
		});
	};
	PaintLine(Lane, 0.55f, true);
	PaintLine(Road, 0.7f, true);
	for (const FLine& Path : Paths)
	{
		PaintLine(Path, 0.15f, false);
	}
	// The green: grass left standing, worn round the well and where people cross it.
	Paint(Around(GreenCm, 400.f), [&](const FVector2D& P)
	{
		const float Off = static_cast<float>(FVector2D::Distance(P, GreenCm));
		return FVector4f(Feather(Off - 160.f, 220.f) * 0.9f, Feather(Off - 110.f, 60.f) * 0.5f, 0.f, Feather(Off - 95.f, 30.f) * 0.8f);
	});
	// Inside every house trodden earth, and a muddy doorstep before each door; a worn yard round each.
	for (const FHouse& House : Houses)
	{
		const FVector2D Along = Perp(House.Front);
		const FVector2D Door = House.Middle + House.Front * (House.DepthCm * 0.5f) + Along * House.DoorAlongCm;
		Paint(Around(House.Middle, House.LengthCm + 400.f), [&](const FVector2D& P)
		{
			const float Inside = OutsidePlot(P, House.Middle, Along, House.LengthCm * 0.5f, House.DepthCm * 0.5f);
			// Trodden widest before the front, where the work is done; the drip of the eaves keeps a wet line under them.
			const float Before = FMath::Clamp(static_cast<float>(FVector2D::DotProduct(P - House.Middle, House.Front)) / (House.DepthCm * 0.5f), 0.f, 1.f);
			const float Yard = Broken(P, Feather(Inside - FMath::Lerp(20.f, 150.f, Before), S.WornEdgeCm * 1.3f) * FMath::Lerp(0.75f, 1.f, Before));
			const float Drip = FMath::Max(0.f, 1.f - FMath::Abs(Inside - 62.f) / 24.f) * 0.55f * Noise(P, 120.f, 4.4f);
			const float Step = Broken(P, Feather(static_cast<float>(FVector2D::Distance(P, Door + House.Front * 90.f)) - 60.f, 220.f));
			const float Dry = Yard * FMath::SmoothStep(0.45f, 0.65f, Noise(P, 360.f, 6.1f)) * 0.7f;
			const float Mud = FMath::Max(Step * 0.75f, Drip);
			return FVector4f(FMath::Max(Inside < 0.f ? 1.f : 0.f, Yard * (1.f - Dry) * (1.f - Mud * 0.7f)), Mud, Dry, 0.f);
		});
	}
	// The field in furrows: ridges of dry soil and wet hollows between, its headland trodden.
	for (const FPlot& Field : Fields)
	{
		Paint(Around(Field.Middle, Field.HalfLengthCm + 400.f), [&](const FVector2D& P)
		{
			// Its edges as the plough left them, not ruled.
			const float Out = OutsidePlot(P, Field.Middle, Field.Along, Field.HalfLengthCm, Field.HalfWidthCm) + (Noise(P, 330.f, 7.7f) - 0.5f) * 170.f + (Noise(P, 90.f, 5.3f) - 0.5f) * 60.f;
			const float In = Broken(P, Feather(Out, S.WornEdgeCm * 0.8f));
			const float Across = static_cast<float>(FVector2D::DotProduct(P - Field.Middle, Perp(Field.Along)));
			const float Furrow = 0.5f + 0.5f * FMath::Cos(Across / S.FurrowSpacingCm * UE_TWO_PI);
			return FVector4f(Feather(Out - 120.f, 160.f) * 0.5f * (1.f - In), In * FMath::SmoothStep(0.55f, 0.95f, Furrow) * 0.8f, In, 0.f);
		});
	}
	for (const FPlot& Garden : Gardens)
	{
		Paint(Around(Garden.Middle, Garden.HalfLengthCm + 200.f), [&](const FVector2D& P)
		{
			const float In = Feather(OutsidePlot(P, Garden.Middle, Garden.Along, Garden.HalfLengthCm - 30.f, Garden.HalfWidthCm - 30.f), 40.f);
			const float Across = static_cast<float>(FVector2D::DotProduct(P - Garden.Middle, Perp(Garden.Along)));
			const float Bed = 0.5f + 0.5f * FMath::Cos(Across / 110.f * UE_TWO_PI);
			return FVector4f(0.f, In * FMath::SmoothStep(0.7f, 1.f, Bed) * 0.6f, In, 0.f);
		});
	}

	MaskTexture = LoadObject<UTexture2D>(nullptr, VillageMaskPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!MaskTexture || !MaskTexture->GetResource() || MaskTexture->GetSizeX() != MaskSize || MaskTexture->GetPixelFormat() != PF_B8G8R8A8)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Village] the ground mask %s is missing or not a %dx%d BGRA8 texture (%s, %dx%d, format %d): the ground is left unworn."), VillageMaskPath, MaskSize, MaskSize,
			MaskTexture ? TEXT("found") : TEXT("not found"), MaskTexture ? MaskTexture->GetSizeX() : 0, MaskTexture ? MaskTexture->GetSizeY() : 0, MaskTexture ? static_cast<int32>(MaskTexture->GetPixelFormat()) : -1);
		MaskTexture = nullptr;
		return;
	}
	uint8* Copy = static_cast<uint8*>(FMemory::Malloc(Mask.Num()));
	FMemory::Memcpy(Copy, Mask.GetData(), Mask.Num());
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, MaskSize, MaskSize);
	MaskTexture->UpdateTextureRegions(0, 1, Region, MaskSize * 4, 4, Copy, [](uint8* Data, const FUpdateTextureRegion2D* Regions) { FMemory::Free(Data); delete Regions; });
	int32 Worn = 0;
	for (int32 Cell = 0; Cell < MaskSize * MaskSize; ++Cell)
	{
		Worn += (Mask[Cell * 4] | Mask[Cell * 4 + 1] | Mask[Cell * 4 + 2] | Mask[Cell * 4 + 3]) > 20 ? 1 : 0;
	}
	UE_LOG(LogAedir, Log, TEXT("[Village] ground worn over %.0f square metres."), Worn * MaskCellCm * MaskCellCm / 10000.f);
}

void UAedirVillageSubsystem::SowAndClear()
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	UAedirFoliageSubsystem* Foliage = GetWorld()->GetSubsystem<UAedirFoliageSubsystem>();
	if (!Foliage)
	{
		return;
	}
	const FVector2D Middle = (PenMiddle + GreenCm) * 0.5f;
	Foliage->PlantMeadow(FVector(Middle, GroundZ(Middle)), S.MeadowHalfM * 100.f, S.MeadowDensity, S.Seed + 11, S.MeadowFlowerShare);
	// No grass where the ground is worn: the pen, the lanes, the floors, the field.
	const int32 Cleared = Foliage->ClearGrassWhere([this](const FVector2D& Cm)
	{
		const int32 X = FMath::FloorToInt((Cm.X - MaskOriginCm) / MaskCellCm);
		const int32 Y = FMath::FloorToInt((Cm.Y - MaskOriginCm) / MaskCellCm);
		if (X < 0 || Y < 0 || X >= MaskSize || Y >= MaskSize || Mask.IsEmpty())
		{
			return 0.f;
		}
		const uint8* Cell = &Mask[(Y * MaskSize + X) * 4];
		const float Worn = FMath::Min(Cell[0] + Cell[1] + Cell[2] + Cell[3], 255) / 255.f;
		return FMath::SmoothStep(0.15f, 0.65f, Worn);
	}, S.Seed + 12);
	UE_LOG(LogAedir, Log, TEXT("[Village] grass sown round the village and %d blades pulled from worn ground."), Cleared);
}

void UAedirVillageSubsystem::MarkSpots()
{
	VillagerSpots.Reset();
	AddSpot(TEXT("Well"), GreenCm + PenY * 150.f, YawOf(-PenY));
	for (int32 Index = 0; Index < FMath::Min(Houses.Num(), 2); ++Index)
	{
		const FHouse& House = Houses[Index];
		const FVector2D Door = House.Middle + House.Front * (House.DepthCm * 0.5f + 90.f) + Perp(House.Front) * House.DoorAlongCm;
		AddSpot(TEXT("Doorway"), Door, YawOf(House.Front));
	}
	if (!WoodpileSpot.IsZero())
	{
		AddSpot(TEXT("Woodpile"), WoodpileSpot, YawOf(-Perp(Houses[0].Front)));
	}
	for (const FPlot& Field : Fields)
	{
		AddSpot(TEXT("FieldEdge"), Field.Middle - Perp(Field.Along) * (Field.HalfWidthCm + 120.f), YawOf(Perp(Field.Along)));
	}
	AddSpot(TEXT("PenFence"), PenMiddle + PenX * (PenHalfCm + 110.f) + PenY * (PenHalfCm * 0.55f), YawOf(-PenX));
	AddSpot(TEXT("PenFence"), PenMiddle + PenY * (PenHalfCm + 110.f), YawOf(-PenY));
	if (!Gardens.IsEmpty())
	{
		AddSpot(TEXT("Garden"), Gardens[0].Middle, YawOf(Gardens[0].Along));
	}
	if (!HaystackSpot.IsZero())
	{
		AddSpot(TEXT("Haystack"), HaystackSpot + PenY * 300.f, YawOf(-PenY));
	}
	AddSpot(TEXT("Green"), GreenCm - PenY * 420.f + PenX * 220.f, YawOf(PenY));
	if (Road.Points.Num() > 3)
	{
		AddSpot(TEXT("Road"), Road.Points[2] + Perp(Road.Points[3] - Road.Points[2]).GetSafeNormal() * (Road.HalfWidthCm + 100.f), YawOf(Road.Points[1] - Road.Points[2]));
	}
	FString List;
	for (const FAedirVillagerSpot& Spot : VillagerSpots)
	{
		List += FString::Printf(TEXT(" %s(%.0f,%.0f)"), *Spot.Kind.ToString(), Spot.Where.GetLocation().X / 100.f, Spot.Where.GetLocation().Y / 100.f);
	}
	UE_LOG(LogAedir, Log, TEXT("[Village] %d villager spots:%s"), VillagerSpots.Num(), *List);
}

// Nobody in the game asks for a navmesh: people find their way by FAedirWayFinder. Building one round the village stops the game
// for a moment at the start, so it is only made when asked for (1), to measure or to look at.
static TAutoConsoleVariable<int32> CVarAedirVillageNavmesh(TEXT("aedir.VillageNavmesh"), 0,
	TEXT("1: a navmesh is built round the village as the game begins. 0: none, nobody uses it. Read once, when the village is built."));

void UAedirVillageSubsystem::MakeWalkable()
{
	if (CVarAedirVillageNavmesh.GetValueOnGameThread() == 0)
	{
		UE_LOG(LogAedir, Log, TEXT("[Village] no navmesh is built (aedir.VillageNavmesh 0)."));
		return;
	}
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	UWorld* World = GetWorld();
	UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Navigation)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Village] no navigation system in this world: the village has no walkable ground for its people."));
		return;
	}
	// The bounds of the walkable ground are a box round the village; the navigation builds the ground inside it as play goes.
	const FVector2D Middle = (PenMiddle + GreenCm) * 0.5f;
	const float Z = GroundZ(Middle);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ANavMeshBoundsVolume* Bounds = World->SpawnActor<ANavMeshBoundsVolume>(ANavMeshBoundsVolume::StaticClass(), FTransform(FVector(Middle, Z)), Params);
	if (!Bounds)
	{
		return;
	}
	UBoxComponent* Box = NewObject<UBoxComponent>(Bounds, TEXT("WalkableBox"));
	Box->SetBoxExtent(FVector(S.NavHalfM * 100.f, S.NavHalfM * 100.f, 6000.f));
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetCanEverAffectNavigation(false);
	Box->SetupAttachment(Bounds->GetRootComponent());
	Box->RegisterComponent();
	Box->SetWorldLocation(FVector(Middle, Z));
	// Cells fine enough that a doorway stands open in them however the house is turned.
	if (ARecastNavMesh* Ground = Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::Create)))
	{
		for (const ENavigationDataResolution Resolution : { ENavigationDataResolution::Low, ENavigationDataResolution::Default, ENavigationDataResolution::High })
		{
			Ground->SetCellSize(Resolution, S.NavCellCm);
		}
		Ground->RebuildAll();
	}
	Navigation->OnNavigationBoundsUpdated(Bounds);
	UE_LOG(LogAedir, Log, TEXT("[Village] walkable ground asked for over %s."), *Bounds->GetComponentsBoundingBox(true).ToString());
}

bool UAedirVillageSubsystem::LogWalks() const
{
	UWorld* World = GetWorld();
	UNavigationSystemV1* Navigation = World ? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World) : nullptr;
	if (!Navigation || !Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
	{
		UE_LOG(LogAedir, Log, TEXT("[Village] walks: no walkable ground yet."));
		return false;
	}
	const FVector From(PenMiddle, GroundZ(PenMiddle) + 90.f);
	const FVector2D Gate = PenMiddle + PenX * PenHalfCm;
	const auto Walk = [&](const TCHAR* Name, const FVector& To, const FVector2D* Through)
	{
		UNavigationPath* Path = Navigation->FindPathToLocationSynchronously(World, From, To);
		if (!Path || !Path->IsValid() || Path->PathPoints.Num() < 2)
		{
			UE_LOG(LogAedir, Log, TEXT("[Village] walk to %s: no way found (building now: %d)."), Name, Navigation->IsNavigationBeingBuilt(World) ? 1 : 0);
			return;
		}
		const auto NearestTo = [&Path](const FVector2D& Point)
		{
			float Nearest = UE_BIG_NUMBER;
			for (int32 Index = 0; Index + 1 < Path->PathPoints.Num(); ++Index)
			{
				Nearest = FMath::Min(Nearest, DistanceToLine({ FVector2D(Path->PathPoints[Index]), FVector2D(Path->PathPoints[Index + 1]) }, Point));
			}
			return Nearest / 100.f;
		};
		const FVector End = Path->PathPoints.Last();
		UE_LOG(LogAedir, Log, TEXT("[Village] walk to %s: %d turns, %.1f m, ends %.1f m from the goal%s, passes %.1f m from the gateway's middle%s."),
			Name, Path->PathPoints.Num(), Path->GetPathLength() / 100.f, FVector::Dist2D(End, To) / 100.f, Path->IsPartial() ? TEXT(" (partial)") : TEXT(""), NearestTo(Gate),
			Through ? *FString::Printf(TEXT(", %.1f m from the doorway"), NearestTo(*Through)) : TEXT(""));
	};
	for (int32 Index = 0; Index < Houses.Num(); ++Index)
	{
		if (!Houses[Index].bOpen)
		{
			continue;
		}
		const FHouse& House = Houses[Index];
		const FVector2D Door = House.Middle + House.Front * (House.DepthCm * 0.5f) + Perp(House.Front) * House.DoorAlongCm;
		const FVector2D Room = House.Middle - House.Front * (House.DepthCm * 0.2f);
		Walk(*FString::Printf(TEXT("the room of house %d"), Index), FVector(Room, House.FloorZ + 90.f), &Door);
	}
	if (Road.Points.Num() > 1)
	{
		Walk(TEXT("the road"), FVector(Road.Points.Last(FMath::Min(Road.Points.Num() - 1, 8)), GroundZ(Road.Points.Last(FMath::Min(Road.Points.Num() - 1, 8))) + 90.f), nullptr);
	}
	return true;
}

void UAedirVillageSubsystem::MoveStart()
{
	UWorld* World = GetWorld();
	const FVector Ground(PenMiddle, GroundZ(PenMiddle));
	const FRotator Facing(0.f, YawOf(PenX), 0.f);
	APlayerStart* Start = nullptr;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		Start = *It;
		break;
	}
	FVector OldStart = FVector(CampCm, 0.f);
	if (Start)
	{
		OldStart = Start->GetActorLocation();
		Start->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		Start->SetActorLocationAndRotation(Ground + FVector(0.f, 0.f, 100.f), Facing);
	}
	// Whoever has just come in at the camp's start stands in the pen instead.
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Player = It->Get();
		AAedirPlayerCharacter* Body = Player ? Cast<AAedirPlayerCharacter>(Player->GetPawn()) : nullptr;
		if (Body && FVector::Dist2D(Body->GetActorLocation(), OldStart) < 600.f)
		{
			Body->WarpTo(static_cast<float>(PenMiddle.X) / 100.f, static_cast<float>(PenMiddle.Y) / 100.f, Facing.Yaw);
		}
	}
}

void UAedirVillageSubsystem::BuildVillage(const FVector& Camp, float CampYaw)
{
	const UAedirVillageSettings& S = UAedirVillageSettings::Get();
	UWorld* World = GetWorld();
	if (bBuilt || !S.bBuildVillage || !World || !World->IsGameWorld())
	{
		return;
	}
	const double Began = FPlatformTime::Seconds();
	CampCm = FVector2D(Camp);
	FRandomStream Random(S.Seed);
	// Nearest the camp first; when there is no room, further and further out, so there is always a village.
	bool bFound = false;
	for (float Wider = 1.f; Wider <= 3.f && !bFound; Wider += 1.f)
	{
		bFound = ChoosePenSite(CampCm, CampYaw, Wider);
	}
	if (!bFound)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Village] found no clear, level ground for the pen near the camp: no village is built."));
		return;
	}
	bBuilt = true;
	FActorSpawnParameters Params;
	Params.Name = TEXT("AedirVillage");
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Village = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	Village->Tags.Add(VillageTag);
	USceneComponent* Root = NewObject<USceneComponent>(Village, TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	Village->SetRootComponent(Root);
	Root->RegisterComponent();

	Green = FVector(GreenCm, GroundZ(GreenCm));
	PlanHouses(Random);
	PlanGround(Random);
	const double Planned = FPlatformTime::Seconds();

	BuildPen(Random);
	for (int32 Index = 0; Index < Houses.Num(); ++Index)
	{
		BuildHouse(Houses[Index], Index, Random);
	}
	BuildYards(Random);
	if (S.bYardThings)
	{
		for (int32 Index = 0; Index < Houses.Num(); ++Index)
		{
			DressYard(Houses[Index], Index, Random);
		}
	}
	SowTufts(Random);
	const double Built = FPlatformTime::Seconds();
	PaintGround();
	SowAndClear();
	const double Worn = FPlatformTime::Seconds();
	if (UAedirWorldDresser* Dresser = World->GetSubsystem<UAedirWorldDresser>())
	{
		Dresser->DressVillage(FVector2D((PenMiddle + GreenCm) * 0.5f), CampCm, [this](const FVector2D& Cm) { return KeepsClear(Cm, UAedirVillageSettings::Get().KeepClearM * 100.f); });
	}
	const double Dressed = FPlatformTime::Seconds();
	MarkSpots();
	MakeWalkable();

	// Places to look from.
	const FVector2D Gate = PenMiddle + PenX * PenHalfCm;
	AddView(TEXT("pen"), PenMiddle - PenX * PenHalfCm * 0.4f, Gate);
	AddView(TEXT("pen_back"), PenMiddle + PenX * PenHalfCm * 0.55f + PenY * PenHalfCm * 0.2f, PenMiddle - PenX * PenHalfCm);
	AddView(TEXT("gate"), Gate + PenX * 900.f + PenY * 250.f, PenMiddle);
	AddView(TEXT("lane"), Gate + PenX * 450.f, GreenCm);
	if (Houses.Num() > 0)
	{
		const FHouse& House = Houses[0];
		const FVector2D Door = House.Middle + House.Front * (House.DepthCm * 0.5f) + Perp(House.Front) * House.DoorAlongCm;
		AddView(TEXT("green"), GreenCm - (House.Middle - GreenCm).GetSafeNormal() * 300.f, House.Middle);
		AddView(TEXT("door"), Door + House.Front * 320.f, Door);
		AddView(TEXT("doorstep"), Door + House.Front * 85.f, Door);
		AddView(TEXT("doorin"), Door - House.Front * 100.f, Door);
		AddView(TEXT("doorrun"), Door + House.Front * 600.f, Door);
		AddView(TEXT("inside"), Door - House.Front * 110.f, House.Middle - House.Front * House.DepthCm * 0.5f - Perp(House.Front) * House.DoorAlongCm);
		const float FarSide = House.DoorAlongCm >= 0.f ? -1.f : 1.f;
		AddView(TEXT("inside2"), House.Middle + Perp(House.Front) * FarSide * (House.LengthCm * 0.5f - 70.f) - House.Front * 40.f, Door);
	}
	if (Road.Points.Num() > 6)
	{
		AddView(TEXT("road"), Road.Points[5], GreenCm);
	}
	for (const FPlot& Field : Fields)
	{
		AddView(TEXT("field"), Field.Middle - Field.Along * (Field.HalfLengthCm + 200.f) - Perp(Field.Along) * (Field.HalfWidthCm * 0.65f), Field.Middle + Field.Along * Field.HalfLengthCm);
	}
	if (const UAedirWorldDresser* Dresser = World->GetSubsystem<UAedirWorldDresser>())
	{
		FVector2D Stand;
		float Yaw = 0.f;
		if (Dresser->GetNearestOutcropView(GreenCm, Stand, Yaw))
		{
			Views.Add(TEXT("rocks"), TPair<FVector, float>(FVector(Stand, GroundZ(Stand)), Yaw));
		}
	}
	{
		// The vista: the highest open ground within reach that looks back over the village.
		FVector2D Best = GreenCm;
		float BestZ = -UE_BIG_NUMBER;
		for (int32 Turn = 0; Turn < 24; ++Turn)
		{
			for (float Reach = 6000.f; Reach <= 14000.f; Reach += 2000.f)
			{
				const FVector2D P = GreenCm + Dir(Turn * UE_TWO_PI / 24.f) * Reach;
				const float Z = GroundZ(P);
				if (Z > BestZ && AedirWorldPlan::StreamDistance(P) > 2000.f && CountObstacles(P, FVector2D(1.0, 0.0), 300.f, 300.f) == 0)
				{
					BestZ = Z;
					Best = P;
				}
			}
		}
		AddView(TEXT("vista"), Best, (PenMiddle + GreenCm) * 0.5f);
	}
	MoveStart();
	int32 Pieces = 0;
	for (const TPair<TObjectPtr<UStaticMesh>, TObjectPtr<UInstancedStaticMeshComponent>>& Pair : InstancesByMesh)
	{
		Pieces += Pair.Value ? Pair.Value->GetInstanceCount() : 0;
	}
	UE_LOG(LogAedir, Log, TEXT("[Village] pen at (%.0f, %.0f) m facing %.0f deg, green at (%.0f, %.0f) m; %d houses (%d open, %d doors), %d gardens, %d fields; %d components, %d instanced pieces."),
		PenMiddle.X / 100.f, PenMiddle.Y / 100.f, YawOf(PenX), GreenCm.X / 100.f, GreenCm.Y / 100.f, Houses.Num(), Houses.FilterByPredicate([](const FHouse& H) { return H.bOpen; }).Num(), Doors.Num(),
		Gardens.Num(), Fields.Num(), Village->GetComponents().Num(), Pieces);
	UE_LOG(LogAedir, Log, TEXT("[Village] planned %.0f ms, built %.0f ms, ground and grass %.0f ms, rocks and woods %.0f ms, %.0f ms in all."),
		(Planned - Began) * 1000.0, (Built - Planned) * 1000.0, (Worn - Built) * 1000.0, (Dressed - Worn) * 1000.0, (FPlatformTime::Seconds() - Began) * 1000.0);
	for (int32 Index = 0; Index < Houses.Num(); ++Index)
	{
		UE_LOG(LogAedir, Log, TEXT("[Village] house %d at (%.0f, %.0f) m, %.1f x %.1f m, front facing %.0f deg, floor rises %.0f cm%s."), Index, Houses[Index].Middle.X / 100.f, Houses[Index].Middle.Y / 100.f,
			Houses[Index].LengthCm / 100.f, Houses[Index].DepthCm / 100.f, YawOf(Houses[Index].Front), Houses[Index].FloorZ - Houses[Index].LowZ, Houses[Index].bOpen ? TEXT(", can be gone into") : TEXT(""));
	}
}

namespace
{
	AAedirPlayerCharacter* VillagePlayer(UWorld* World)
	{
		return World ? Cast<AAedirPlayerCharacter>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
	}

	// aedir.WarpPen [x y yaw]: stands the player in the pen, x metres towards the gate and y to its left from the pen's middle,
	// facing yaw degrees from the way out through the gate.
	FAutoConsoleCommandWithWorldAndArgs GAedirWarpPen(TEXT("aedir.WarpPen"), TEXT("Stands the player in the pen: [x y yaw], metres towards the gate and to its left from the pen's middle, and degrees from facing the gate."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr;
			AAedirPlayerCharacter* Player = VillagePlayer(World);
			if (!Village || !Player || !Village->IsBuilt())
			{
				UE_LOG(LogAedir, Warning, TEXT("[Village] aedir.WarpPen: no pen in this world."));
				return;
			}
			const float X = Args.Num() > 0 ? FCString::Atof(*Args[0]) * 100.f : 0.f;
			const float Y = Args.Num() > 1 ? FCString::Atof(*Args[1]) * 100.f : 0.f;
			const float Yaw = Args.Num() > 2 ? FCString::Atof(*Args[2]) : 0.f;
			const FTransform Pen = Village->GetPenFrame();
			const FVector At = Pen.TransformPosition(FVector(X, Y, 0.f));
			AAedirDoor::LetBodiesPass(World, 0.4f);
			Player->WarpTo(static_cast<float>(At.X) / 100.f, static_cast<float>(At.Y) / 100.f, Pen.Rotator().Yaw + Yaw);
		}));

	// aedir.VillageView <name>: stands the player at one of the village's places to look from.
	FAutoConsoleCommandWithWorldAndArgs GAedirVillageView(TEXT("aedir.VillageView"), TEXT("Stands the player at a place to look at the village from: pen, pen_back, gate, lane, green, door, inside, inside2, road, field, rocks, vista."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr;
			AAedirPlayerCharacter* Player = VillagePlayer(World);
			FVector Stand;
			float Yaw = 0.f;
			if (!Village || !Player || Args.IsEmpty() || !Village->GetView(FName(*Args[0]), Stand, Yaw))
			{
				FString Names;
				for (const FName& Name : Village ? Village->GetViewNames() : TArray<FName>())
				{
					Names += TEXT(" ") + Name.ToString();
				}
				UE_LOG(LogAedir, Warning, TEXT("[Village] aedir.VillageView: no such view; there are:%s"), *Names);
				return;
			}
			AAedirDoor::LetBodiesPass(World, 0.4f);
			Player->WarpTo(static_cast<float>(Stand.X) / 100.f, static_cast<float>(Stand.Y) / 100.f, Yaw);
			UE_LOG(LogAedir, Log, TEXT("[Village] view %s from (%.1f, %.1f) m facing %.0f deg."), *Args[0], Stand.X / 100.f, Stand.Y / 100.f, Yaw);
		}));

	// aedir.VillageWalks: logs the ways the village's people would walk, over the walkable ground as it is now.
	FAutoConsoleCommandWithWorld GAedirVillageWalks(TEXT("aedir.VillageWalks"), TEXT("Logs the walks from the pen out of its gate to the rooms of the houses and down the road."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr)
			{
				Village->LogWalks();
			}
		}));

	// aedir.DoorsShut: tells every village door to shut.
	FAutoConsoleCommandWithWorld GAedirDoorsShut(TEXT("aedir.DoorsShut"), TEXT("Tells every village door to shut."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr)
			{
				for (const TObjectPtr<AAedirDoor>& Door : Village->GetDoors())
				{
					if (Door)
					{
						Door->Close();
					}
				}
			}
		}));

	// aedir.DoorsOpen: tells every village door to open, as the people of the village do.
	FAutoConsoleCommandWithWorld GAedirDoorsOpen(TEXT("aedir.DoorsOpen"), TEXT("Tells every village door to open, as the village's people do."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr)
			{
				for (const TObjectPtr<AAedirDoor>& Door : Village->GetDoors())
				{
					if (Door)
					{
						Door->Open();
					}
				}
			}
		}));

	// aedir.DoorsLocked <0/1>: unlocks or locks every village door.
	FAutoConsoleCommandWithWorldAndArgs GAedirDoorsLocked(TEXT("aedir.DoorsLocked"), TEXT("1 locks every village door, 0 unlocks them."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr)
			{
				for (const TObjectPtr<AAedirDoor>& Door : Village->GetDoors())
				{
					if (Door)
					{
						Door->SetLocked(!Args.IsEmpty() && FCString::Atoi(*Args[0]) != 0);
					}
				}
			}
		}));

	// aedir.DoorMark <words>: writes them into the log, to find a step of a door test by.
	FAutoConsoleCommandWithWorldAndArgs GAedirDoorMark(TEXT("aedir.DoorMark"), TEXT("Writes the words given into the log."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			UE_LOG(LogAedir, Log, TEXT("[Door] ---- %s"), *FString::Join(Args, TEXT(" ")));
		}));

	// aedir.DoorStates: logs how far each door stands open.
	FAutoConsoleCommandWithWorld GAedirDoorStates(TEXT("aedir.DoorStates"), TEXT("Logs each village door: told open or shut, and how far it stands open."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UAedirVillageSubsystem* Village = World ? World->GetSubsystem<UAedirVillageSubsystem>() : nullptr)
			{
				const AAedirPlayerCharacter* Player = VillagePlayer(World);
				for (const TObjectPtr<AAedirDoor>& Door : Village->GetDoors())
				{
					if (Door)
					{
						UE_LOG(LogAedir, Log, TEXT("[Door] %s %s%s, at %.0f deg, player %.0f cm in through it, %.0f cm from it, going %.0f cm/s."), *Door->GetName(), Door->IsOpen() ? TEXT("open") : TEXT("shut"), Door->IsLatched() ? TEXT(" on the latch") : TEXT(""), Door->GetOpenDegrees(),
							Player ? static_cast<float>(FVector::DotProduct(Player->GetActorLocation() - Door->GetActorLocation(), Door->GetInward())) : -1.f,
							Player ? FVector::Dist(Player->GetActorLocation(), Door->GetHandlePoint()) : -1.f, Player ? Player->GetVelocity().Size2D() : 0.0);
					}
				}
			}
		}));
}

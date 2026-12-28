#include "Effects/AedirStrikeMarks.h"

#include "Aedir.h"
#include "Combat/AedirDustPuff.h"
#include "Combat/AedirSparkFlash.h"
#include "Effects/AedirBladeNotchComponent.h"
#include "Effects/AedirWoodChips.h"
#include "Graphics/AedirFoliageSubsystem.h"
#include "Graphics/AedirTrunkFit.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "EngineUtils.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirItemActor.h"
#include "Misc/App.h"

namespace
{
	// A line through the world against the blade's own collision only (pieces that follow its shape), from Start towards
	// End: where it first meets it, if it does. Asked of the world by the blade's kind, as the blade's body answers no
	// line asked of it alone (its pieces are made at run time).
	bool TraceBlade(const AAedirItemActor* Item, const FVector& Start, const FVector& End, FHitResult& OutHit)
	{
		UWorld* World = Item ? Item->GetWorld() : nullptr;
		if (!World || !Item->Mesh)
		{
			return false;
		}
		TArray<FHitResult> Hits;
		World->LineTraceMultiByObjectType(Hits, Start, End, FCollisionObjectQueryParams(Item->Mesh->GetCollisionObjectType()), FCollisionQueryParams(SCENE_QUERY_STAT(AedirStrikeBlade), false));
		for (const FHitResult& Each : Hits)
		{
			if (Each.GetComponent() == Item->Mesh)
			{
				OutHit = Each;
				return true;
			}
		}
		return false;
	}

	TAutoConsoleVariable<int32> CVarAedirStrikeLog(TEXT("aedir.StrikeLog"), 0, TEXT("Logs the sparks, chips and nicks of each blow, and the time spent on them each second (1)."));

	// aedir.PlaceStone [ahead cm] [height cm] [wood|iron]: for striking stone, a block of it this far ahead of the player,
	// its middle this high off the ground, across the player's way, fixed in place; with "wood" or "iron", a block of that.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirPlaceStone(TEXT("aedir.PlaceStone"), TEXT("Places a fixed block of stone (or wood, or iron) ahead of the player to strike: [ahead cm] [height cm] [wood|iron]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			APawn* Player = Controller ? Controller->GetPawn() : nullptr;
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Player || !Cube)
			{
				return;
			}
			const float Ahead = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 80.f;
			const float Height = Args.IsValidIndex(1) ? FCString::Atof(*Args[1]) : 110.f;
			const bool bWood = Args.IsValidIndex(2) && Args[2].Equals(TEXT("wood"), ESearchCase::IgnoreCase);
			const bool bIron = Args.IsValidIndex(2) && Args[2].Equals(TEXT("iron"), ESearchCase::IgnoreCase);
			// Ahead as the player looks, which the body may stand turned from.
			const FVector Forward = FRotator(0.0, Controller->GetControlRotation().Yaw, 0.0).Vector();
			FVector Foot = Player->GetActorLocation();
			FHitResult Ground;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirPlaceStone), false, Player);
			if (World->LineTraceSingleByChannel(Ground, Foot, Foot - FVector(0.f, 0.f, 300.f), ECC_Visibility, Query))
			{
				Foot = Ground.ImpactPoint;
			}
			FActorSpawnParameters Parameters;
			// Named as stone, wood or iron, it is read as such, as a thing in the world is by its name.
			Parameters.Name = MakeUniqueObjectName(World->GetCurrentLevel(), AStaticMeshActor::StaticClass(), bWood ? TEXT("AedirStrikeWood") : bIron ? TEXT("AedirStrikeIron") : TEXT("AedirStrikeStone"));
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AStaticMeshActor* Block = World->SpawnActor<AStaticMeshActor>(Foot + Forward * (Ahead + 15.f) + FVector(0.f, 0.f, Height), Forward.Rotation(), Parameters);
			if (!Block)
			{
				return;
			}
			Block->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Block->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Block->SetActorScale3D(FVector(0.3f, 1.6f, 0.9f));
			Block->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
			if (UMaterialInterface* Plain = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
			{
				UMaterialInstanceDynamic* Grey = UMaterialInstanceDynamic::Create(Plain, Block);
				Grey->SetVectorParameterValue(TEXT("Color"), bWood ? FLinearColor(0.32f, 0.2f, 0.1f) : bIron ? FLinearColor(0.045f, 0.045f, 0.05f) : FLinearColor(0.16f, 0.16f, 0.15f));
				Block->GetStaticMeshComponent()->SetMaterial(0, Grey);
			}
			UE_LOG(LogAedir, Display, TEXT("[Strike] PlaceStone: %s %.0f cm ahead, middle %.0f cm up"), *Block->GetName(), Ahead, Height);
		}));

	// aedir.NotchCam [dist cm] [side]: for looking at the nicks, a camera held to the nearest nicked blade this far off its
	// flat, on the given side (1 or -1), looking at its newest nick; "aedir.NotchCam 0" gives the view back.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirNotchCam(TEXT("aedir.NotchCam"), TEXT("Looks at the newest nick of the nearest nicked blade: [dist cm] [side 1|-1]; 0 gives the view back."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			APawn* Player = Controller ? Controller->GetPawn() : nullptr;
			if (!Player)
			{
				return;
			}
			const float Away = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 12.f;
			const float Side = Args.IsValidIndex(1) && FCString::Atof(*Args[1]) < 0.f ? -1.f : 1.f;
			if (Away <= 0.f)
			{
				Controller->SetViewTarget(Player);
				return;
			}
			const AAedirItemActor* Nearest = nullptr;
			const UAedirBladeNotchComponent* NearestNotches = nullptr;
			for (TActorIterator<AAedirItemActor> It(World); It; ++It)
			{
				const UAedirBladeNotchComponent* Notches = It->FindComponentByClass<UAedirBladeNotchComponent>();
				if (Notches && Notches->GetNotches().Num() > 0 && It->Mesh
					&& (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation())))
				{
					Nearest = *It;
					NearestNotches = Notches;
				}
			}
			if (!Nearest)
			{
				UE_LOG(LogAedir, Display, TEXT("[Strike] NotchCam: no nicked blade"));
				return;
			}
			const FAedirBladeNotch& Newest = NearestNotches->GetNotches().Last();
			const FTransform& Blade = Nearest->Mesh->GetComponentTransform();
			const FVector Point = Blade.TransformPosition(Newest.Local);
			const FVector Flat = Blade.TransformVectorNoScale(Newest.LocalAcross).GetSafeNormal() * Side;
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FVector From = Point + Flat * Away;
			if (ACameraActor* Camera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), From, (Point - From).Rotation(), Parameters))
			{
				// Held to the blade, so the nick stays in view however the blade moves.
				Camera->AttachToComponent(Nearest->Mesh, FAttachmentTransformRules::KeepWorldTransform);
				Camera->GetCameraComponent()->SetFieldOfView(14.f);
				Controller->SetViewTarget(Camera);
			}
			// Whether the steel lies under the nick, looked for through the blade's flat right at it and a nick's width round it.
			int32 OnSteel = 0;
			const FVector Along = Nearest->Mesh->GetForwardVector();
			const FVector Wide = FVector::CrossProduct(Along, Flat).GetSafeNormal();
			for (const FVector& Round : { FVector::ZeroVector, Along * Newest.SizeCm * 0.5f, Along * -Newest.SizeCm * 0.5f, Wide * Newest.SizeCm * 0.5f, Wide * -Newest.SizeCm * 0.5f })
			{
				FHitResult Steel;
				OnSteel += TraceBlade(Nearest, Point + Round + Flat * 3.f, Point + Round - Flat * 3.f, Steel) ? 1 : 0;
			}
			UE_LOG(LogAedir, Display, TEXT("[Strike] NotchCam: %s, %d nicks, newest %.2f cm at %s, steel under %d of 5 points round it"), *Nearest->GetName(), NearestNotches->GetNotches().Num(), Newest.SizeCm, *Point.ToString(), OnSteel);
		}));

	// aedir.ChipThrow [ahead cm] [share 0-1] [bare]: for looking at the chips on open ground, a spray knocked up out of the
	// ground this far ahead of the player as from a blow of that share of the hardest, so they come down on the ground about
	// there; "bare" takes the nearest place from there out with no grass.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirChipThrow(TEXT("aedir.ChipThrow"), TEXT("Throws a spray of wood chips onto the ground ahead: [ahead cm] [share 0-1] [bare: the nearest ground with no grass]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			UAedirStrikeMarks* Marks = World ? World->GetSubsystem<UAedirStrikeMarks>() : nullptr;
			if (!Controller || !Controller->GetPawn() || !Marks)
			{
				return;
			}
			const float Ahead = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 120.f;
			const float Share = Args.IsValidIndex(1) ? FMath::Clamp(FCString::Atof(*Args[1]), 0.f, 1.f) : 0.6f;
			// Ahead as the player looks, or the nearest place round about from there out with no grass to hide them in.
			FVector Forward = FRotator(0.0, Controller->GetControlRotation().Yaw, 0.0).Vector();
			FVector Over = Controller->GetPawn()->GetActorLocation() + Forward * Ahead;
			const bool bBare = Args.IsValidIndex(2) && Args[2].Equals(TEXT("bare"), ESearchCase::IgnoreCase);
			if (const UAedirFoliageSubsystem* Foliage = bBare ? World->GetSubsystem<UAedirFoliageSubsystem>() : nullptr)
			{
				bool bFound = false;
				for (float Out = Ahead; Out <= Ahead + 1500.f && !bFound; Out += 50.f)
				{
					for (float Turn = 0.f; Turn < 360.f && !bFound; Turn += 15.f)
					{
						const FVector Way = Forward.RotateAngleAxis(Turn, FVector::UpVector);
						const FVector Spot = Controller->GetPawn()->GetActorLocation() + Way * Out;
						if (!Foliage->IsGrassAt(Spot - FVector(0.f, 0.f, 90.f), 80.f))
						{
							Over = Spot;
							Forward = Way;
							bFound = true;
						}
					}
				}
			}
			FHitResult Ground;
			if (!World->LineTraceSingleByChannel(Ground, Over, Over - FVector(0.f, 0.f, 400.f), ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AedirChipThrow), false, Controller->GetPawn())))
			{
				return;
			}
			if (AAedirWoodChips* Spray = AAedirWoodChips::Spawn(World, FVector(Ground.ImpactPoint) + FVector(0.f, 0.f, 20.f), FVector::UpVector, Forward, Share, Controller->GetPawn()))
			{
				Marks->KeepChipSpray(Spray);
				UE_LOG(LogAedir, Display, TEXT("[Strike] ChipThrow: %d chips from %s, on %s"), Spray->GetChipCount(), *FVector(Ground.ImpactPoint).ToString(), *GetNameSafe(Ground.GetActor()));
			}
		}));

	// aedir.ChipCam [dist cm]: for looking at the chips of the last blow into wood where they came down, a camera this far
	// from the middle of them, looking down at them from the side; "aedir.ChipCam 0" gives the view back.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirChipCam(TEXT("aedir.ChipCam"), TEXT("Looks at where the chips of the last blow into wood lie: [dist cm]; 0 gives the view back."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			UAedirStrikeMarks* Marks = World ? World->GetSubsystem<UAedirStrikeMarks>() : nullptr;
			if (!Controller || !Marks)
			{
				return;
			}
			const float Away = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 60.f;
			if (Away <= 0.f)
			{
				Controller->SetViewTarget(Controller->GetPawn());
				return;
			}
			const AAedirWoodChips* Last = nullptr;
			for (const TWeakObjectPtr<AActor>& Each : Marks->GetChipSprays())
			{
				Last = Each.IsValid() ? Cast<AAedirWoodChips>(Each.Get()) : Last;
			}
			if (!Last)
			{
				UE_LOG(LogAedir, Display, TEXT("[Strike] ChipCam: no chips lie about"));
				return;
			}
			FVector Middle;
			const int32 Lying = Last->GetLyingChips(Middle);
			const FVector Toward = Controller->GetPawn() ? (Controller->GetPawn()->GetActorLocation() - Middle).GetSafeNormal2D() : FVector::ForwardVector;
			const FVector From = Middle + (Toward.RotateAngleAxis(50.f, FVector::UpVector) * 0.6f + FVector(0.f, 0.f, 0.8f)).GetSafeNormal() * Away;
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (ACameraActor* Camera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), From, (Middle - From).Rotation(), Parameters))
			{
				Camera->GetCameraComponent()->SetFieldOfView(50.f);
				Controller->SetViewTarget(Camera);
			}
			const UAedirFoliageSubsystem* Foliage = World->GetSubsystem<UAedirFoliageSubsystem>();
			int32 DarkOffWood = 0;
			const int32 Dark = Last->GetDarkChips(DarkOffWood);
			UE_LOG(LogAedir, Display, TEXT("[Strike] ChipCam: %d of %d chips lie, round %s, on %s; %d dark, %d of them lain off the wood and drawn paler"), Lying, Last->GetChipCount(), *Middle.ToString(),
				Foliage && Foliage->IsGrassAt(Middle, 40.f) ? TEXT("grass") : TEXT("bare ground"), Dark, DarkOffWood);
		}));

	// aedir.CutCam [dist cm]: for looking at the cuts, a camera this far out from the newest cut in wood or scrape on iron,
	// a little to the side, looking at it; "aedir.CutCam 0" gives the view back.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirCutCam(TEXT("aedir.CutCam"), TEXT("Looks at the newest cut in wood or scrape on iron: [dist cm]; 0 gives the view back."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			UAedirStrikeMarks* Marks = World ? World->GetSubsystem<UAedirStrikeMarks>() : nullptr;
			if (!Controller || !Marks)
			{
				return;
			}
			const float Away = Args.IsValidIndex(0) ? FCString::Atof(*Args[0]) : 40.f;
			if (Away <= 0.f)
			{
				Controller->SetViewTarget(Controller->GetPawn());
				return;
			}
			const UDecalComponent* Last = nullptr;
			for (const TWeakObjectPtr<UDecalComponent>& Each : Marks->GetCuts())
			{
				Last = Each.IsValid() ? Each.Get() : Last;
			}
			if (!Last)
			{
				UE_LOG(LogAedir, Display, TEXT("[Strike] CutCam: no cuts"));
				return;
			}
			// The decal looks into the face along its own forward way: the camera stands out of the face, turned a little
			// across the cut and up so its depth shows.
			const FVector Middle = Last->GetComponentLocation();
			const FVector Out = -Last->GetForwardVector();
			const FVector From = Middle + (Out + Last->GetRightVector() * 0.35f + FVector(0.f, 0.f, 0.2f)).GetSafeNormal() * Away;
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (ACameraActor* Camera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), From, (Middle - From).Rotation(), Parameters))
			{
				Camera->GetCameraComponent()->SetFieldOfView(40.f);
				Controller->SetViewTarget(Camera);
			}
			UE_LOG(LogAedir, Display, TEXT("[Strike] CutCam: %d cuts; newest on %s (%s) at %s, %.1f by %.1f cm box, fading %s"), Marks->GetCuts().Num(), *GetNameSafe(Last->GetOwner()), *GetNameSafe(Last->GetAttachParent()), *Middle.ToString(), Last->DecalSize.Z * 2.0, Last->DecalSize.Y * 2.0,
				Last->GetFadeDuration() > 0.f ? *FString::Printf(TEXT("after %.0f s over %.0f s"), Last->GetFadeStartDelay(), Last->GetFadeDuration()) : TEXT("never"));
		}));

	// aedir.SurfaceOf <name>: what each thing whose name, or the name of a shape it is made of, holds the text is struck as
	// (dry, body, wood, stone or metal), told by a line run at its middle from above, or else from the side.
	FAutoConsoleCommandWithWorldAndArgs CmdAedirSurfaceOf(TEXT("aedir.SurfaceOf"), TEXT("Logs what each thing whose name holds the text is struck as: <name>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World || !Args.IsValidIndex(0))
			{
				return;
			}
			int32 Found = 0;
			for (TActorIterator<AActor> It(World); It && Found < 12; ++It)
			{
				// By its name or the name of a shape it is made of.
				const UStaticMeshComponent* Named = nullptr;
				for (const UActorComponent* Part : It->GetComponents())
				{
					const UStaticMeshComponent* Shape = Cast<UStaticMeshComponent>(Part);
					Named = !Named && Shape && Shape->GetStaticMesh() && Shape->GetStaticMesh()->GetName().Contains(Args[0]) ? Shape : Named;
				}
				if (!Named && !It->GetName().Contains(Args[0]))
				{
					continue;
				}
				FVector Middle;
				FVector Extent;
				It->GetActorBounds(true, Middle, Extent);
				if (Named)
				{
					Middle = Named->Bounds.Origin;
					Extent = Named->Bounds.BoxExtent;
				}
				FHitResult Hit;
				FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirSurfaceOf), false);
				Query.bReturnPhysicalMaterial = true;
				const FVector From = Middle + FVector(Extent.X + 30.f, 0.f, Extent.Z + 30.f);
				bool bHit = World->LineTraceSingleByChannel(Hit, From, Middle, ECC_Visibility, Query) && Hit.GetActor() == *It;
				// Hidden from above by something else, from the side at its middle's height.
				bHit = bHit || (World->LineTraceSingleByChannel(Hit, Middle + FVector(0.f, Extent.Y + 30.f, 0.f), Middle, ECC_Visibility, Query) && Hit.GetActor() == *It);
				UE_LOG(LogAedir, Display, TEXT("[Strike] SurfaceOf: %s (%s) at %s: %s"), *It->GetName(), *GetNameSafe(bHit ? Hit.GetComponent() : nullptr), *Middle.ToString(),
					bHit ? *StaticEnum<EAedirDustGround>()->GetNameStringByValue(static_cast<int64>(AAedirDustPuff::GroundOf(Hit))) : TEXT("not hit"));
				++Found;
			}
			UE_CLOG(Found == 0, LogAedir, Display, TEXT("[Strike] SurfaceOf: nothing named %s"), *Args[0]);
		}));

	// aedir.TrunkGap: for each kind of tree in the meadow, its first tree's drawn bark against what stops things there, at
	// 50, 120 and 180 cm up, measured each way round by a line run in from outside towards the trunk's middle: how far out of
	// the bark (or into it, below 0) the first trunk piece met lies, the mean of those and the worst.
	FAutoConsoleCommandWithWorld CmdAedirTrunkGap(TEXT("aedir.TrunkGap"), TEXT("Logs how far each kind of tree's trunk collision lies from its drawn bark at three heights."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			const UAedirFoliageSubsystem* Foliage = World ? World->GetSubsystem<UAedirFoliageSubsystem>() : nullptr;
			if (!Foliage)
			{
				return;
			}
			for (const UInstancedSkinnedMeshComponent* Trees : Foliage->GetTreeMeshes())
			{
				const USkeletalMesh* Model = Trees ? Cast<USkeletalMesh>(Trees->GetSkinnedAsset()) : nullptr;
				const TArray<FAedirTrunkRing>* Rings = FAedirTrunkFit::FindRings(Model);
				FTransform Placed;
				if (!Rings || Trees->GetInstanceCount() == 0 || !Trees->GetInstanceTransform(Trees->GetInstanceId(0), Placed, true))
				{
					continue;
				}
				const float Scale = static_cast<float>(Placed.GetScale3D().Z);
				for (const float Height : { 50.f, 120.f, 180.f })
				{
					float Sum = 0.f;
					float Worst = 0.f;
					float Bark = 0.f;
					int32 Met = 0;
					const int32 Ways = 32;
					for (int32 Way = 0; Way < Ways; ++Way)
					{
						const float Angle = (Way + 0.25f) * UE_TWO_PI / Ways;
						FVector2D Middle;
						const float Reach = FAedirTrunkFit::ReachAt(*Rings, Height, Angle, Middle);
						const FVector Centre = Placed.TransformPosition(FVector(Middle.X, Middle.Y, Height));
						const FVector Out = Placed.TransformVectorNoScale(FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f));
						TArray<FHitResult> Hits;
						World->LineTraceMultiByChannel(Hits, Centre + Out * (Reach * Scale + 60.f), Centre, ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(AedirTrunkGap), false));
						for (const FHitResult& Hit : Hits)
						{
							if (Hit.GetActor() == Trees->GetOwner() && Cast<UCapsuleComponent>(Hit.GetComponent()))
							{
								const float Gap = static_cast<float>(FVector::DotProduct(FVector(Hit.ImpactPoint) - Centre, Out)) - Reach * Scale;
								Sum += FMath::Abs(Gap);
								Worst = FMath::Abs(Gap) > FMath::Abs(Worst) ? Gap : Worst;
								Bark += Reach * Scale;
								++Met;
								break;
							}
						}
					}
					UE_LOG(LogAedir, Display, TEXT("[Trunk] %s at %s, %.0f cm up: bark %.1f cm round, collision off it by %.2f cm on the mean, worst %.2f cm (%d of %d ways met)"), *Model->GetName(),
						*Placed.GetLocation().ToCompactString(), Height, Met > 0 ? Bark / Met : 0.f, Met > 0 ? Sum / Met : 0.f, Worst, Met, Ways);
				}
			}
			// What the trunks cost a body moving among them: a walker's capsule swept past each tree's foot a hundred times.
			int32 Sweeps = 0;
			int32 Blocked = 0;
			const double Start = FPlatformTime::Seconds();
			for (const UInstancedSkinnedMeshComponent* Trees : Foliage->GetTreeMeshes())
			{
				for (int32 Index = 0; Trees && Index < Trees->GetInstanceCount(); ++Index)
				{
					FTransform Placed;
					if (!Trees->GetInstanceTransform(Trees->GetInstanceId(Index), Placed, true))
					{
						continue;
					}
					for (int32 Try = 0; Try < 100; ++Try)
					{
						const float Angle = Try * UE_TWO_PI / 100.f;
						const FVector Across(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
						const FVector Foot = Placed.GetLocation() + FVector(0.f, 0.f, 100.f);
						FHitResult Hit;
						Blocked += World->SweepSingleByChannel(Hit, Foot - Across * 150.f + Across.RotateAngleAxis(90.f, FVector::UpVector) * 20.f, Foot + Across * 150.f, FQuat::Identity, ECC_Pawn,
							FCollisionShape::MakeCapsule(34.f, 88.f), FCollisionQueryParams(SCENE_QUERY_STAT(AedirTrunkGap), false)) ? 1 : 0;
						++Sweeps;
					}
				}
			}
			UE_LOG(LogAedir, Display, TEXT("[Trunk] %d walker sweeps past the trees' feet in %.2f ms (%.1f us each), %d blocked"), Sweeps, (FPlatformTime::Seconds() - Start) * 1000.0,
				Sweeps > 0 ? (FPlatformTime::Seconds() - Start) * 1e6 / Sweeps : 0.0, Blocked);
		}));

	// aedir.StrikeCam: for watching the marks, a camera this far (cm) from each place a weapon strikes the world, set up there
	// as the blow lands, looking at it from beside the face struck (0 leaves the view alone).
	TAutoConsoleVariable<float> CVarAedirStrikeCam(TEXT("aedir.StrikeCam"), 0.f, TEXT("For watching the marks: a camera this far (cm) from each place a weapon strikes the world, looking at it (0 off)."));

	// aedir.StrikeShots: with the strike camera on, this many pictures taken of each blow, one every StrikeShotEverySeconds
	// of the game's time from the frame it lands, named by aedir.StrikeShotName, the blow's count and the picture's.
	TAutoConsoleVariable<int32> CVarAedirStrikeShots(TEXT("aedir.StrikeShots"), 0, TEXT("With aedir.StrikeCam on: pictures taken of each blow from the frame it lands (0 none)."));
	TAutoConsoleVariable<float> CVarAedirStrikeShotEvery(TEXT("aedir.StrikeShotEverySeconds"), 0.02f, TEXT("Seconds of the game's time between the pictures of a blow (aedir.StrikeShots)."));
	TAutoConsoleVariable<FString> CVarAedirStrikeShotName(TEXT("aedir.StrikeShotName"), TEXT("strike"), TEXT("The name the pictures of blows are saved under (aedir.StrikeShots)."));

	void StrikeCamLook(UWorld* World, const FVector& Point, const FVector& Normal)
	{
		const float Away = CVarAedirStrikeCam.GetValueOnGameThread();
		APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		if (Away <= 0.f || !Controller)
		{
			return;
		}
		static TWeakObjectPtr<ACameraActor> Camera;
		if (!Camera.IsValid() || Camera->GetWorld() != World)
		{
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Camera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), Point, FRotator::ZeroRotator, Parameters);
		}
		if (!Camera.IsValid())
		{
			return;
		}
		// Towards the player, whose side of the thing struck is the side struck, round a little and a little above: the
		// sparks or chips fly out across the view.
		const FVector Toward = Controller->GetPawn() ? Controller->GetPawn()->GetActorLocation() - Point : Normal;
		const FVector Out = FVector::VectorPlaneProject(Toward, FVector::UpVector).GetSafeNormal();
		const FVector Way = ((Out.IsNearlyZero() ? FVector::ForwardVector : Out).RotateAngleAxis(40.f, FVector::UpVector) + FVector(0.f, 0.f, 0.35f)).GetSafeNormal();
		const FVector From = Point + Way * Away;
		Camera->SetActorLocationAndRotation(From, (Point - From).Rotation());
		Controller->SetViewTarget(Camera.Get());
	}

	float StrikeShare(float EnergyJoules, const FVector2D& JoulesMinMax)
	{
		return FMath::Clamp(FMath::GetRangePct(static_cast<float>(JoulesMinMax.X), static_cast<float>(JoulesMinMax.Y), EnergyJoules), 0.f, 1.f);
	}

	// Where on the blade the place struck lies: on its edge beside the place, within the length of the blade. False if the
	// place is off the blade (struck with the hilt or the guard, or too far from the steel).
	bool StrikeEdgePoint(const AAedirItemActor* Item, const FVector& Point, float MostOffCm, FVector& OutEdge, FVector& OutAcross)
	{
		const FVector Across = Item->GetFlatNormalWorld();
		if (Across.IsNearlyZero())
		{
			return false;
		}
		const FVector Along = Item->GetActorForwardVector();
		const FVector Wide = FVector::CrossProduct(Along, Across).GetSafeNormal();
		const FVector Grip = Item->GetGripWorld();
		const FVector From = Point - Grip;
		const float AlongCm = static_cast<float>(FVector::DotProduct(From, Along));
		const float Length = Item->GetWeaponLength() * static_cast<float>(Item->GetActorScale3D().X);
		if (AlongCm < 0.f || AlongCm > Length)
		{
			UE_CLOG(UAedirStrikeMarks::IsLogging(), LogAedir, Log, TEXT("[Strike] no nick: struck %.1f cm along %s's blade of %.1f, %.1f cm from its grip, %.1f from its middle, held by %s"), AlongCm, *Item->GetName(), Length, From.Size(), FVector::Dist(Point, Item->GetBoundsCenterWorld()), *GetNameSafe(Item->GetAttachParentActor()));
			return false;
		}
		// Half the blade's width, from the model; the place is brought onto the edge on its own side of the blade.
		const FVector WideLocal = Item->GetActorQuat().UnrotateVector(Wide);
		const FVector Half = Item->GetShownHalfSizeCm();
		const float HalfWide = static_cast<float>(FMath::Abs(WideLocal.X) * Half.X + FMath::Abs(WideLocal.Y) * Half.Y + FMath::Abs(WideLocal.Z) * Half.Z);
		const float SideCm = static_cast<float>(FVector::DotProduct(From, Wide));
		const float OffCm = FMath::Abs(static_cast<float>(FVector::DotProduct(From, Across)));
		if (OffCm > MostOffCm || FMath::Abs(SideCm) > HalfWide + MostOffCm)
		{
			UE_CLOG(UAedirStrikeMarks::IsLogging(), LogAedir, Log, TEXT("[Strike] no nick: struck %.1f cm off the flat, %.1f cm to the side of %.1f"), OffCm, SideCm, HalfWide);
			return false;
		}
		OutEdge = Grip + Along * AlongCm + Wide * FMath::Clamp(SideCm, -HalfWide, HalfWide);
		OutAcross = Across;
		// The steel's own edge there, found by looking in at the blade's collision (pieces that follow its shape) from past
		// the box on the struck side: a curved blade's edge lies well inside the box round it. Through the blade's middle
		// first, then a little to either side of it.
		if (Item->Mesh)
		{
			const float Way = SideCm < 0.f ? -1.f : 1.f;
			const FVector Middle = Grip + Along * AlongCm;
			for (const float Off : { 0.f, 0.15f, -0.15f, 0.4f, -0.4f })
			{
				FHitResult Steel;
				// Through the whole box: a curved blade's steel may lie past the line of its grip.
				const FVector Start = Middle + Wide * Way * (HalfWide + 2.f) + Across * Off;
				if (TraceBlade(Item, Start, Middle - Wide * Way * (HalfWide + 2.f) + Across * Off, Steel))
				{
					OutEdge = Steel.ImpactPoint;
					UE_CLOG(UAedirStrikeMarks::IsLogging(), LogAedir, Log, TEXT("[Strike] edge found %.1f cm along, %.2f cm off the box's side clamp"), AlongCm, FVector::Dist(OutEdge, Grip + Along * AlongCm + Wide * FMath::Clamp(SideCm, -HalfWide, HalfWide)));
					break;
				}
			}
		}
		return true;
	}

	// A steel edge met stone or steel at Point with EnergyJoules: nicked there by as much. The nick's length, or 0.
	float StrikeNotch(const UAedirStrikeMarks* Marks, const AAedirItemActor* Item, const FVector& Point, float EnergyJoules)
	{
		if (!Marks || !Item || !Item->IsSteelWeapon() || Item->GetDamageType() != EAedirDamageType::Slash || EnergyJoules < Marks->NotchJoulesMinMax.X)
		{
			return 0.f;
		}
		FVector Edge;
		FVector Across;
		if (!StrikeEdgePoint(Item, Point, Marks->NotchMostOffBladeCm, Edge, Across))
		{
			return 0.f;
		}
		const float Size = FMath::Lerp(static_cast<float>(Marks->NotchSizeCmMinMax.X), static_cast<float>(Marks->NotchSizeCmMinMax.Y), StrikeShare(EnergyJoules, Marks->NotchJoulesMinMax));
		// The nicks are the blade's own: made on it here, kept and saved with it.
		if (UAedirBladeNotchComponent* Notches = UAedirBladeNotchComponent::FindOrAdd(const_cast<AAedirItemActor*>(Item)))
		{
			Notches->AddNotch(Edge, Across, Size);
		}
		return Size;
	}

	// A cut or a scrape laid on the face struck at Point, out of it the way Normal, long the way Line along the face: Length
	// and Width across it (cm), its slit as wide as Slit of its inside (0 to 1), in the colours given; held to the thing
	// struck, so it stays where it was made if that moves, and gone with it. How long it was laid (cm), or 0.
	float StrikeCut(UAedirStrikeMarks* Marks, const FHitResult& Hit, const FVector& Point, const FVector& Normal, const FVector& Line, float Length, float Width, float Slit, const FLinearColor& Inner, const FLinearColor& Rim, bool bMetal)
	{
		USceneComponent* On = Hit.GetComponent();
		AActor* Owner = On ? On->GetOwner() : nullptr;
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/M_AedirStrikeCut.M_AedirStrikeCut"));
		// Laid along the face; a line straight into it gives no way along it, and the cut lies level instead.
		FVector Along = FVector::VectorPlaneProject(Line, Normal).GetSafeNormal();
		Along = Along.IsNearlyZero() ? FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal() : Along;
		if (!Owner || !Material || Along.IsNearlyZero() || Length <= 0.f)
		{
			return 0.f;
		}
		UMaterialInstanceDynamic* Look = UMaterialInstanceDynamic::Create(Material, Owner);
		// The material's cut is drawn within InnerReach of its box's middle, long way and short, the short way squashed by
		// Squash: the box is made as much larger than the cut.
		constexpr float InnerReach = 0.7f;
		const float Squash = bMetal ? Marks->MetalScrapeSquash : Marks->WoodCutSquash;
		const FVector2D Roughness = bMetal ? Marks->MetalScrapeRoughness : Marks->WoodCutRoughness;
		Look->SetVectorParameterValue(TEXT("Inner"), Inner);
		Look->SetVectorParameterValue(TEXT("Rim"), Rim);
		Look->SetScalarParameterValue(TEXT("InnerReach"), InnerReach);
		Look->SetScalarParameterValue(TEXT("Squash"), Squash);
		Look->SetScalarParameterValue(TEXT("SlitWidth"), FMath::Clamp(Slit, 0.f, 1.f) * InnerReach);
		Look->SetScalarParameterValue(TEXT("Metallic"), bMetal ? 1.f : 0.f);
		Look->SetScalarParameterValue(TEXT("Grain"), bMetal ? 0.f : Marks->WoodCutGrain);
		Look->SetScalarParameterValue(TEXT("InnerRoughness"), static_cast<float>(Roughness.X));
		Look->SetScalarParameterValue(TEXT("RimRoughness"), static_cast<float>(Roughness.Y));
		UDecalComponent* Cut = NewObject<UDecalComponent>(Owner);
		Cut->SetDecalMaterial(Look);
		// Its size is in centimetres of the world, whatever the thing's scale.
		Cut->SetAbsolute(false, false, true);
		Cut->SetFadeScreenSize(0.002f);
		// A decal's material runs its first texture coordinate along the box's up way: that is laid along the cut.
		Cut->DecalSize = FVector(Marks->CutThroughCm, Width * 0.5f * Squash / InnerReach, Length * 0.5f / InnerReach);
		Cut->SetWorldLocationAndRotation(Point, FRotationMatrix::MakeFromXZ(-Normal, Along).ToQuat());
		Cut->RegisterComponent();
		Cut->AttachToComponent(On, FAttachmentTransformRules::KeepWorldTransform);
		// It wears off at last; the thing it lies on stays.
		Cut->SetFadeOut(FMath::Max(Marks->CutSeconds - Marks->CutFadeSeconds, 0.f), Marks->CutFadeSeconds, false);
		Marks->KeepCut(Cut);
		return Length;
	}
}

bool UAedirStrikeMarks::IsLogging()
{
	return CVarAedirStrikeLog.GetValueOnGameThread() != 0;
}

void UAedirStrikeMarks::CountWork(const UWorld* World, double Seconds)
{
	if (UAedirStrikeMarks* Marks = World ? World->GetSubsystem<UAedirStrikeMarks>() : nullptr)
	{
		Marks->WorkSeconds += Seconds;
	}
}

void UAedirStrikeMarks::WorldStrike(const AAedirItemActor* Item, const FHitResult& Hit, float IntoSpeed, float EnergyJoules)
{
	UWorld* World = Item ? Item->GetWorld() : nullptr;
	UAedirStrikeMarks* Marks = World ? World->GetSubsystem<UAedirStrikeMarks>() : nullptr;
	if (!Marks || Cast<APawn>(Hit.GetActor()))
	{
		return;
	}
	const double Start = FPlatformTime::Seconds();
	const EAedirDustGround Ground = AAedirDustPuff::GroundOf(Hit);
	const FVector Point = Hit.ImpactPoint;
	// Out of the face struck, towards the hand that struck it: a hit heard from the weapon's side gives the normal of the
	// weapon's own surface, into the thing struck, and sparks and chips sent that way would fly into the stone or the wood.
	FVector Normal = Hit.ImpactNormal.IsNearlyZero() ? FVector::UpVector : FVector(Hit.ImpactNormal);
	const bool bTurned = FVector::DotProduct(Normal, Item->GetGripWorld() - Point) < 0.0;
	if (bTurned)
	{
		Normal = -Normal;
	}
	int32 Sparks = 0;
	int32 Chips = 0;
	float Notch = 0.f;
	float CutCm = 0.f;
	float BiteCm = 0.f;
	// The blade came on the way it was going, into the face struck.
	const FVector Swing = Item->GetVelocity().IsNearlyZero() ? -Normal : Item->GetVelocity().GetSafeNormal();
	StrikeCamLook(World, Point, Normal);
	if (CVarAedirStrikeCam.GetValueOnGameThread() > 0.f && CVarAedirStrikeShots.GetValueOnGameThread() > 0)
	{
		++Marks->ShotBlow;
		Marks->ShotsLeft = CVarAedirStrikeShots.GetValueOnGameThread();
		Marks->ShotTaken = 0;
		Marks->ShotWait = 0.f;
	}
	// Steel on stone strikes sparks and is nicked; wood on stone, or steel on earth, does neither.
	if (Ground == EAedirDustGround::Stone && Item->IsSteelWeapon() && EnergyJoules >= Marks->SparkJoulesMinMax.X)
	{
		Sparks = AAedirSparkFlash::Spawn(World, Point, Normal, StrikeShare(EnergyJoules, Marks->SparkJoulesMinMax), Marks->StoneSparkSizeTimes, Item);
	}
	if (Ground == EAedirDustGround::Stone)
	{
		Notch = StrikeNotch(Marks, Item, Point, EnergyJoules);
	}
	// Steel on iron is steel on steel: small sparks, as of two blades meeting, a nick, and a bright scrape along the way it
	// swung. Anything else on iron only clangs and knocks a little dust off it.
	if (Ground == EAedirDustGround::Metal && Item->IsSteelWeapon())
	{
		if (EnergyJoules >= Marks->SparkJoulesMinMax.X)
		{
			Sparks = AAedirSparkFlash::Spawn(World, Point, Normal, StrikeShare(EnergyJoules, Marks->SparkJoulesMinMax), Marks->MetalSparkSizeTimes, Item);
		}
		Notch = StrikeNotch(Marks, Item, Point, EnergyJoules);
		if (EnergyJoules >= Marks->MetalScrapeJoulesMinMax.X)
		{
			const float Share = StrikeShare(EnergyJoules, Marks->MetalScrapeJoulesMinMax);
			const float Length = FMath::Lerp(static_cast<float>(Marks->MetalScrapeLengthCmMinMax.X), static_cast<float>(Marks->MetalScrapeLengthCmMinMax.Y), Share);
			const float Width = FMath::Lerp(static_cast<float>(Marks->MetalScrapeWidthCmMinMax.X), static_cast<float>(Marks->MetalScrapeWidthCmMinMax.Y), Share);
			// Along the way it swung; struck square on, along the edge that met it.
			const FVector Way = FVector::VectorPlaneProject(Swing, Normal).SizeSquared() > 0.1 ? Swing : Item->GetActorForwardVector();
			CutCm = StrikeCut(Marks, Hit, Point, Normal, Way, Length, Width, 0.f, Marks->MetalScrapeInner, Marks->MetalScrapeRim, true);
		}
	}
	// A blade biting into wood cuts it, along the edge that bit, as deep as the blow had behind it and came square on.
	if (Ground == EAedirDustGround::Wood && Item->IsSteelWeapon() && Item->GetDamageType() == EAedirDamageType::Slash && EnergyJoules >= Marks->WoodCutJoulesMinMax.X)
	{
		const float Share = StrikeShare(EnergyJoules, Marks->WoodCutJoulesMinMax);
		const float Square = FMath::Abs(static_cast<float>(FVector::DotProduct(Swing, Normal)));
		const float Bite = Share * Square;
		BiteCm = FMath::Lerp(static_cast<float>(Marks->WoodCutDepthCmMinMax.X), static_cast<float>(Marks->WoodCutDepthCmMinMax.Y), Bite);
		const float Length = FMath::Lerp(static_cast<float>(Marks->WoodCutLengthCmMinMax.X), static_cast<float>(Marks->WoodCutLengthCmMinMax.Y), Share);
		const float Width = FMath::Lerp(static_cast<float>(Marks->WoodCutWidthCmMinMax.X), static_cast<float>(Marks->WoodCutWidthCmMinMax.Y), Bite);
		// Along the blade, where it lies on the face; a blade come in along its own length scores the way it swung.
		const FVector Edge = FVector::VectorPlaneProject(Item->GetActorForwardVector(), Normal).SizeSquared() > 0.1 ? Item->GetActorForwardVector() : Swing;
		CutCm = StrikeCut(Marks, Hit, Point, Normal, Edge, Length, Width, 0.25f + 0.75f * Bite, Marks->WoodCutInner, Marks->WoodCutRim, false);
	}
	// A blade biting into wood knocks chips out of it.
	if (Ground == EAedirDustGround::Wood && Item->IsSteelWeapon() && Item->GetDamageType() == EAedirDamageType::Slash && EnergyJoules >= Marks->ChipJoulesMinMax.X)
	{
		if (AAedirWoodChips* Spray = AAedirWoodChips::Spawn(World, Point, Normal, Swing, StrikeShare(EnergyJoules, Marks->ChipJoulesMinMax), Item))
		{
			Chips = Spray->GetChipCount();
			Marks->KeepChipSpray(Spray);
		}
	}
	const double Spent = FPlatformTime::Seconds() - Start;
	Marks->WorkSeconds += Spent;
	UE_CLOG(IsLogging(), LogAedir, Log, TEXT("[Strike] %s on %s (%s) at %.0f cm/s, %.0f J: %d sparks, %d chips, nick %.2f cm, cut %.1f cm bitten %.1f cm, %.3f ms%s"), *Item->GetName(), *GetNameSafe(Hit.GetActor()),
		*StaticEnum<EAedirDustGround>()->GetNameStringByValue(static_cast<int64>(Ground)), IntoSpeed, EnergyJoules, Sparks, Chips, Notch, CutCm, BiteCm, Spent * 1000.0, bTurned ? TEXT(" (normal turned out)") : TEXT(""));
}

void UAedirStrikeMarks::KeepCut(UDecalComponent* Cut)
{
	Cuts.RemoveAll([](const TWeakObjectPtr<UDecalComponent>& Each) { return !Each.IsValid(); });
	Cuts.Add(Cut);
	while (Cuts.Num() > MostCuts)
	{
		if (UDecalComponent* Oldest = Cuts[0].Get())
		{
			Oldest->DestroyComponent();
		}
		Cuts.RemoveAt(0);
	}
}

void UAedirStrikeMarks::KeepChipSpray(AActor* Spray)
{
	ChipSprays.RemoveAll([](const TWeakObjectPtr<AActor>& Each) { return !Each.IsValid(); });
	ChipSprays.Add(Spray);
	while (ChipSprays.Num() > MostChipSprays)
	{
		if (AActor* Oldest = ChipSprays[0].Get())
		{
			Oldest->Destroy();
		}
		ChipSprays.RemoveAt(0);
	}
}

void UAedirStrikeMarks::BladesMeet(const AAedirItemActor* Item, const AAedirItemActor* OtherItem, const FVector& Point, const FVector& Normal, float EnergyJoules)
{
	UWorld* World = Item ? Item->GetWorld() : nullptr;
	UAedirStrikeMarks* Marks = World ? World->GetSubsystem<UAedirStrikeMarks>() : nullptr;
	if (!Marks)
	{
		return;
	}
	const double Start = FPlatformTime::Seconds();
	// Where the blades crossed: the nearest places of their two lengths to each other. The place the clash was heard at may
	// lie off one of them (the other's hand or guard, struck in the same sweep), and each is nicked on itself.
	FVector OnMine = Point;
	FVector OnTheirs = Point;
	if (OtherItem)
	{
		const FVector MyGrip = Item->GetGripWorld();
		const FVector TheirGrip = OtherItem->GetGripWorld();
		const FVector MyTip = MyGrip + Item->GetActorForwardVector() * (Item->GetWeaponLength() * Item->GetActorScale3D().X);
		const FVector TheirTip = TheirGrip + OtherItem->GetActorForwardVector() * (OtherItem->GetWeaponLength() * OtherItem->GetActorScale3D().X);
		FVector Near;
		FVector TheirNear;
		FMath::SegmentDistToSegmentSafe(MyGrip, MyTip, TheirGrip, TheirTip, Near, TheirNear);
		if (FVector::Dist(Near, TheirNear) < Marks->NotchMostOffBladeCm * 2.f)
		{
			OnMine = Near;
			OnTheirs = TheirNear;
		}
		UE_CLOG(IsLogging(), LogAedir, Log, TEXT("[Strike] blades cross %.1f cm apart, %.1f and %.1f cm from where they were heard to meet"), FVector::Dist(Near, TheirNear), FVector::Dist(Near, Point), FVector::Dist(TheirNear, Point));
	}
	// Both edges are nicked where they met, each by the whole blow: steel gives as good as it gets.
	const float Mine = StrikeNotch(Marks, Item, OnMine, EnergyJoules);
	const float Theirs = StrikeNotch(Marks, OtherItem, OnTheirs, EnergyJoules);
	const double Spent = FPlatformTime::Seconds() - Start;
	Marks->WorkSeconds += Spent;
	UE_CLOG(IsLogging(), LogAedir, Log, TEXT("[Strike] %s meets %s at %.0f J: nicks %.2f and %.2f cm, %.3f ms"), *Item->GetName(), *GetNameSafe(OtherItem), EnergyJoules, Mine, Theirs, Spent * 1000.0);
}

void UAedirStrikeMarks::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// What the marks are drawn with is loaded now, not on the first blow, where loading it held that frame up.
	static const TCHAR* const Paths[] = {
		TEXT("/Engine/BasicShapes/Plane.Plane"), TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"),
		TEXT("/Game/Aedir/Materials/M_AedirBolt.M_AedirBolt"), TEXT("/Game/Aedir/Materials/M_AedirBladeNotch.M_AedirBladeNotch"),
		TEXT("/Game/Aedir/Materials/M_AedirStrikeCut.M_AedirStrikeCut") };
	for (const TCHAR* Path : Paths)
	{
		if (UObject* Loaded = LoadObject<UObject>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Preloaded.Add(Loaded);
		}
	}
}

void UAedirStrikeMarks::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	// The pictures of the last blow, a few frames apart (dev, aedir.StrikeShots).
	ShotWait -= DeltaTime;
	if (ShotsLeft > 0 && ShotWait <= 0.f)
	{
		ShotWait = FMath::Max(CVarAedirStrikeShotEvery.GetValueOnGameThread(), 0.f);
		--ShotsLeft;
		// Through the player's console, where the picture command is heard (the engine's own does not know it).
		if (APlayerController* Controller = GetWorld()->GetFirstPlayerController())
		{
			Controller->ConsoleCommand(FString::Printf(TEXT("HighResShot 1600x900 filename=%s_%d_%d.png"), *CVarAedirStrikeShotName.GetValueOnGameThread(), ShotBlow, ShotTaken++), false);
		}
	}
	// Once a second, the time the marks took over it, when they took any.
	++WorkFrames;
	LogClock += FApp::GetDeltaTime();
	if (LogClock < 1.f)
	{
		return;
	}
	UE_CLOG(IsLogging() && WorkSeconds > 0.0, LogAedir, Log, TEXT("[Strike] marks took %.3f ms over the last %.2f s (%d frames, %.4f ms a frame); %d chip sprays lie about"),
		WorkSeconds * 1000.0, LogClock, WorkFrames, WorkSeconds * 1000.0 / FMath::Max(WorkFrames, 1), ChipSprays.Num());
	WorkSeconds = 0.0;
	WorkFrames = 0;
	LogClock = 0.f;
}

TStatId UAedirStrikeMarks::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirStrikeMarks, STATGROUP_Tickables);
}

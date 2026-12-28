#include "Dev/AedirDevTools.h"
#include "Chaos/ImplicitObject.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "UObject/UObjectIterator.h"
#include "Physics/AedirBodyControlComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "ProceduralMeshComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "AnimationRuntime.h"
#include "DrawDebugHelpers.h"
#include "Engine/SkeletalMesh.h"
#include "Npc/AedirNpc.h"
#include "Combat/AedirCombatTypes.h"
#include "Combat/AedirCombatComponent.h"
#include "Fists/AedirFistArms.h"
#include "Combat/AedirSparkFlash.h"
#include "Creature/AedirGestureComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirCreatureTypes.h"
#include "Engine/World.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirInteractionComponent.h"
#include "UI/AedirJournalSubsystem.h"

FAedirDevReported& UAedirDevTools::OnReported()
{
	static FAedirDevReported Delegate;
	return Delegate;
}

int32 UAedirDevTools::SpawnBandits(UWorld* World, const FVector& Center, const FVector& FacePoint, int32 Count, bool bArmed, FName ChosenWeapon)
{
	constexpr float BanditSpacingCm = 120.f;
	static const TCHAR* const BanditNames[] = { TEXT("Bandit"), TEXT("Bandit Cutthroat"), TEXT("Bandit Marauder"), TEXT("Road Thief") };
	static const TCHAR* const BanditWeaponIds[] = { TEXT("ShortSword"), TEXT("Mace"), TEXT("BattleAxe"), TEXT("Sword"), TEXT("Club") };

	if (!World)
	{
		return 0;
	}

	const FVector ToFace = (FacePoint - Center).GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, ToFace);

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	int32 Spawned = 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float SideOffset = (static_cast<float>(Index) - static_cast<float>(Count - 1) * 0.5f) * BanditSpacingCm;
		const FVector Location = Center + Right * SideOffset;
		const FRotator Facing(0.f, (FacePoint - Location).Rotation().Yaw, 0.f);

		AAedirNpc* Enemy = World->SpawnActor<AAedirNpc>(AAedirNpc::StaticClass(), Location, Facing, SpawnParameters);
		if (!Enemy)
		{
			continue;
		}

		++Spawned;
		Enemy->InitNpc(EAedirNpcRole::Enemy, FText::FromString(BanditNames[FMath::RandRange(0, UE_ARRAY_COUNT(BanditNames) - 1)]), FText::GetEmpty());

		const FTransform HandTransform(Facing, Location + FVector(0.f, 0.f, 100.f));
		if (bArmed && Enemy->Interaction)
		{
			const FName WeaponId = ChosenWeapon.IsNone() ? FName(BanditWeaponIds[FMath::RandRange(0, UE_ARRAY_COUNT(BanditWeaponIds) - 1)]) : ChosenWeapon;
			if (AAedirCatalogItem* Weapon = AAedirCatalogItem::SpawnCatalogItem(World, WeaponId, HandTransform))
			{
				Enemy->Interaction->EquipImmediate(EAedirHand::Right, Weapon);
			}
		}

		if (FMath::RandBool())
		{
			if (AAedirCatalogItem* Armor = AAedirCatalogItem::SpawnCatalogItem(World, FName(TEXT("LinenShirt")), HandTransform))
			{
				Armor->Use(Enemy);
			}
		}
	}

	return Spawned;
}

#if !UE_BUILD_SHIPPING

#include "Aedir.h"
#include "Combat/AedirCombatTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Creature/AedirCreatureTypes.h"
#include "Creature/AedirRaceCatalog.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemCatalog.h"
#include "Animation/AedirGaitComponent.h"
#include "Animation/AedirProceduralAnimInstance.h"
#include "Combat/AedirCombatComponent.h"
#include "Fists/AedirFistArms.h"
#include "Camera/CameraActor.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Physics/AedirBalanceComponent.h"
#include "Physics/AedirBodyControlComponent.h"
#include "TimerManager.h"
#include "Player/AedirPlayerCharacter.h"
#include "UObject/Class.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSubsystem.h"
#include "Wounds/AedirBloodSubsystem.h"
#include "Wounds/AedirWoundComponent.h"
#include "Wounds/AedirEyeComponent.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "PhysicsEngine/BodyInstance.h"

namespace
{
	constexpr float DevToolsSpawnForwardCm = 90.f;
	constexpr float DevToolsSpawnUpCm = 80.f;
	constexpr float DevToolsSpawnSpreadCm = 45.f;
	constexpr float DevToolsEnemyDistanceCm = 450.f;
	constexpr float DevToolsWoundEnergyJoules = 60.f;
	constexpr float DevToolsWeatherTransitionSeconds = 3.f;
	constexpr float DevToolsSkillDefaultAmount = 10.f;
	constexpr float DevToolsHurtDefaultAmount = 20.f;
	constexpr float DevToolsScreenMessageSeconds = 8.f;

	void DevToolsReport(const FString& Message)
	{
		UE_LOG(LogAedir, Display, TEXT("[Dev] %s"), *Message);
		UAedirDevTools::OnReported().Broadcast(Message);

		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, DevToolsScreenMessageSeconds, FColor::Cyan, Message);
		}
	}

	TArray<FString> DevToolsTokens(const FString& Args)
	{
		TArray<FString> Tokens;
		Args.ParseIntoArrayWS(Tokens);
		return Tokens;
	}

	FString DevToolsEnumNames(const UEnum* Enum, int32 Count)
	{
		FString Names;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (!Names.IsEmpty())
			{
				Names += TEXT(", ");
			}

			Names += Enum->GetNameStringByIndex(Index);
		}

		return Names;
	}

	FRotator DevToolsFlatYaw(const AAedirPlayerCharacter* Player)
	{
		return FRotator(0.f, Player->GetActorRotation().Yaw, 0.f);
	}

	FString DevToolsRaceIds()
	{
		FString Names;
		for (const FName& Id : UAedirRaceCatalog::GetIds())
		{
			if (!Names.IsEmpty())
			{
				Names += TEXT(", ");
			}

			Names += Id.ToString();
		}

		return Names;
	}

	bool DevToolsIsToken(const FString& Token, const TCHAR* Expected)
	{
		return Token.Equals(Expected, ESearchCase::IgnoreCase);
	}
}

// The eyes (Eye command): wounds opened at them through the wound component as blows would, read back by UAedirEyeComponent.
namespace
{
	// Eye <hurt|destroy|crush|blind|heal|info> [left|right|both] [me|selected|nearest] [joules=<n>]: hurt opens a shallow,
	// bleeding cut at the eye; destroy a cut to the bone there; crush lands blows on it until its flesh is crushed; blind puts
	// both out; heal has the eyes see again (the wounds stay on the face); info says how they are. The eye is the left one
	// unless another is named; on the player unless the one clicked in the console or the nearest is named.
	void DevToolsEye(AAedirPlayerCharacter* Player, const FString& Args)
	{
		const TArray<FString> Tokens = DevToolsTokens(Args);
		const FString Action = Tokens.IsValidIndex(0) ? Tokens[0].ToLower() : FString();
		bool bSides[2] = { true, false };
		float Joules = 60.f;
		AAedirCreature* Target = Player;
		for (int32 Index = 1; Index < Tokens.Num(); ++Index)
		{
			const FString& Token = Tokens[Index];
			if (DevToolsIsToken(Token, TEXT("left")) || DevToolsIsToken(Token, TEXT("l")))
			{
				bSides[0] = true;
				bSides[1] = false;
			}
			else if (DevToolsIsToken(Token, TEXT("right")) || DevToolsIsToken(Token, TEXT("r")))
			{
				bSides[0] = false;
				bSides[1] = true;
			}
			else if (DevToolsIsToken(Token, TEXT("both")))
			{
				bSides[0] = bSides[1] = true;
			}
			else if (DevToolsIsToken(Token, TEXT("me")))
			{
				Target = Player;
			}
			else if (DevToolsIsToken(Token, TEXT("selected")))
			{
				Target = Cast<AAedirCreature>(Player->GetConsoleSelection());
			}
			else if (DevToolsIsToken(Token, TEXT("nearest")))
			{
				Target = nullptr;
				for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
				{
					if (*It != Player && (!Target || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Target->GetActorLocation(), Player->GetActorLocation())))
					{
						Target = *It;
					}
				}
			}
			else if (Token.StartsWith(TEXT("joules=")))
			{
				Joules = FMath::Max(FCString::Atof(*Token.RightChop(7)), 1.f);
			}
		}
		const bool bKnown = Action == TEXT("hurt") || Action == TEXT("destroy") || Action == TEXT("crush") || Action == TEXT("blind") || Action == TEXT("heal") || Action == TEXT("info");
		if (!bKnown)
		{
			DevToolsReport(TEXT("Usage: Eye <hurt|destroy|crush|blind|heal|info> [left|right|both] [me|selected|nearest] [joules=60]"));
			return;
		}
		USkeletalMeshComponent* Body = Target ? Target->GetMesh() : nullptr;
		if (!Body || !Target->Wounds)
		{
			DevToolsReport(TEXT("Eye: no body to look at"));
			return;
		}
		// The player has the eyes from the start; anyone else is given them now.
		UAedirEyeComponent* Eyes = Target->FindComponentByClass<UAedirEyeComponent>();
		if (!Eyes)
		{
			Eyes = NewObject<UAedirEyeComponent>(Target, TEXT("EyeSight"));
			Eyes->RegisterComponent();
		}
		if (Action == TEXT("blind"))
		{
			bSides[0] = bSides[1] = true;
		}
		if (Action == TEXT("heal"))
		{
			Eyes->HealEyes();
		}
		else if (Action != TEXT("info"))
		{
			UAedirWoundComponent* Wounds = Target->Wounds;
			const FVector HeadAt = Body->GetBoneLocation(Eyes->HeadBone);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				FVector EyeAt;
				if (!bSides[Side] || !Eyes->GetEyeLocation(Side == 0, EyeAt))
				{
					continue;
				}
				// On the skin in front of the eye, found by a line in from outside the face; kept within the eye's reach.
				const FVector Normal = ((EyeAt - HeadAt).GetSafeNormal() + Target->GetActorForwardVector()).GetSafeNormal();
				FVector Location = EyeAt;
				FHitResult Skin;
				if (Body->LineTraceComponent(Skin, EyeAt + Normal * 30.f, EyeAt, FCollisionQueryParams(SCENE_QUERY_STAT(AedirDevEye), false)))
				{
					Location = EyeAt + (Skin.ImpactPoint - EyeAt).GetClampedToMaxSize(Eyes->EyeReachCm * 0.6f);
				}
				const FVector Way = Target->GetActorRightVector() * (Wounds->EdgeCutLeastSpeed + 50.f);
				bool bDone = false;
				if (Action == TEXT("crush"))
				{
					const int32 Blows = FMath::Max(FMath::RoundToInt(Wounds->CrushFleshJoulesBlows.Y), 1);
					const float Each = static_cast<float>(Wounds->CrushFleshJoulesBlows.X) / static_cast<float>(Blows) + 5.f;
					EAedirCrush Reached = EAedirCrush::None;
					for (int32 Blow = 0; Blow < Blows; ++Blow)
					{
						Reached = FMath::Max(Reached, Wounds->AddCrush(Eyes->HeadBone, Location, Normal, Each, 0.f));
					}
					bDone = Reached >= EAedirCrush::FleshCrushed;
				}
				else
				{
					// Laid as an edge's cut, which merges only with one right beside it: a blow's cut merges with any
					// within the wound component's merge distance, which takes in the other eye.
					Wounds->SetCutWay(Way, Normal, Action == TEXT("hurt") ? 0 : 2);
					bDone = Wounds->AddSlice(Eyes->HeadBone, Location, Normal, UAedirWoundComponent::ComputeSeverity(EAedirDamageType::Slash, Joules, 0.f), Normal, -1.f);
				}
				DevToolsReport(FString::Printf(TEXT("Eye %s on %s's %s eye: %s, %.1f cm from the eye"), *Action, *Target->GetName(), Side == 0 ? TEXT("left") : TEXT("right"),
					bDone ? TEXT("done") : TEXT("nothing came of it"), FVector::Dist(Location, EyeAt)));
			}
		}
		if (Action == TEXT("info"))
		{
			// Every wound on the head and face: its kind, how bad, and how far it lies from each eye.
			FVector EyeAt[2];
			const bool bEyes = Eyes->GetEyeLocation(true, EyeAt[0]) && Eyes->GetEyeLocation(false, EyeAt[1]);
			for (const FAedirWound& Wound : Target->Wounds->ActiveWounds)
			{
				if (!bEyes || Wound.Bone.IsNone() || Body->GetBoneIndex(Wound.Bone) == INDEX_NONE || FVector::Dist(Body->GetBoneLocation(Wound.Bone), Body->GetBoneLocation(Eyes->HeadBone)) > 30.f)
				{
					continue;
				}
				const FVector At = Body->GetSocketTransform(Wound.Bone, RTS_World).TransformPosition(Wound.Offset);
				DevToolsReport(FString::Printf(TEXT("Eye: wound %d on %s, %s %.2f deep %.2f, %.1f cm from the left eye, %.1f from the right"), Wound.Id, *Wound.Bone.ToString(),
					*StaticEnum<EAedirWoundType>()->GetNameStringByValue(static_cast<int64>(Wound.Type)), Wound.GetSeverity(), Wound.GetDeepShare(), FVector::Dist(At, EyeAt[0]), FVector::Dist(At, EyeAt[1])));
			}
		}
		Eyes->Refresh();
		DevToolsReport(FString::Printf(TEXT("Eye: %s"), *Eyes->Describe()));
	}
}

void UAedirDevTools::Execute(AAedirPlayerCharacter* Player, const FString& Command, const FString& Args)
{
	if (!Player)
	{
		return;
	}

	if (Command == TEXT("SpawnItem"))
	{
		SpawnItem(Player, Args);
	}
	else if (Command == TEXT("ListItems"))
	{
		ListItems(Player, Args);
	}
	else if (Command == TEXT("SpawnEnemy"))
	{
		SpawnEnemy(Player, Args);
	}
	else if (Command == TEXT("KillAll"))
	{
		KillAll(Player, Args);
	}
	else if (Command == TEXT("ClearDead"))
	{
		// Takes the dead bodies away with whatever hangs on them, so a fresh one set up in the same place is the only one there.
		int32 Gone = 0;
		TArray<AAedirCreature*> Dead;
		for (TActorIterator<AAedirCreature> Iterator(Player->GetWorld()); Iterator; ++Iterator)
		{
			if (*Iterator != Player && Iterator->Stats && Iterator->Stats->IsDead())
			{
				Dead.Add(*Iterator);
			}
		}
		for (AAedirCreature* Body : Dead)
		{
			TArray<AActor*> Hung;
			Body->GetAttachedActors(Hung, true, true);
			for (AActor* Thing : Hung)
			{
				Thing->Destroy();
			}
			Body->Destroy();
			++Gone;
		}
		DevToolsReport(FString::Printf(TEXT("Took away %d dead bodies"), Gone));
	}
	else if (Command == TEXT("BoneAxes"))
	{
		// Where a bone's own axes point on the standing body, in the mesh's frame: for fitting what is worn on it.
		if (const USkeletalMeshComponent* Body = Player->GetMesh())
		{
			for (const FString& Bone : DevToolsTokens(Args))
			{
				const int32 Index = Body->GetBoneIndex(FName(*Bone));
				if (Index == INDEX_NONE)
				{
					continue;
				}
				const FTransform Ref = FAnimationRuntime::GetComponentSpaceTransformRefPose(Body->GetSkeletalMeshAsset()->GetRefSkeleton(), Index);
				DevToolsReport(FString::Printf(TEXT("BoneAxes %s at %s: X %s Y %s Z %s"), *Bone, *Ref.GetLocation().ToCompactString(),
					*Ref.GetUnitAxis(EAxis::X).ToCompactString(), *Ref.GetUnitAxis(EAxis::Y).ToCompactString(), *Ref.GetUnitAxis(EAxis::Z).ToCompactString()));
			}
		}
	}
	else if (Command == TEXT("Holster"))
	{
		// Puts what the right hand holds on the belt, or the left with "l".
		if (Player->Interaction)
		{
			const TArray<FString> Tokens = DevToolsTokens(Args);
			Player->Interaction->HolsterToWaist(Tokens.IsValidIndex(0) && DevToolsIsToken(Tokens[0], TEXT("l")) ? EAedirHand::Left : EAedirHand::Right);
		}
	}
	else if (Command == TEXT("WaistInfo"))
	{
		// Where each thing on the belt hangs, in the body's own frame (forward, right, up), and which way its point looks.
		if (Player->Interaction)
		{
			const FTransform Body = Player->GetActorTransform();
			for (const AAedirItemActor* Item : Player->Interaction->GetWaistItemsCopy())
			{
				if (Item)
				{
					DevToolsReport(FString::Printf(TEXT("Waist %s at %s point %s grip %s hidden %d"), *Item->GetName(), *Body.InverseTransformPositionNoScale(Item->GetActorLocation()).ToCompactString(),
						*Body.InverseTransformVectorNoScale(Item->GetActorForwardVector()).ToCompactString(), *Body.InverseTransformPositionNoScale(Item->GetGripWorld()).ToCompactString(), Item->IsHidden() ? 1 : 0));
				}
			}
		}
	}
	else if (Command == TEXT("ClearItems"))
	{
		// Takes away everything in the hands and on the belt, for trying one item after another.
		if (UAedirInteractionComponent* Hands = Player->Interaction)
		{
			TArray<AAedirItemActor*> Owned = Hands->GetWaistItemsCopy();
			Owned.AddUnique(Hands->GetHeldItem(EAedirHand::Right));
			Owned.AddUnique(Hands->GetHeldItem(EAedirHand::Left));
			for (AAedirItemActor* Item : Owned)
			{
				if (Item)
				{
					Hands->RemoveOwnedItem(Item);
				}
			}
		}
	}
	else if (Command == TEXT("LayDecal"))
	{
		// A decal material laid flat on the ground in front of the feet, large, to look at it on its own.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		const FString Path = Tokens.IsValidIndex(0) ? Tokens[0] : FString(TEXT("/Game/Aedir/Materials/M_BloodRun.M_BloodRun"));
		if (UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, *Path))
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, Player);
			Material->SetScalarParameterValue(TEXT("Length01"), Tokens.IsValidIndex(1) ? FCString::Atof(*Tokens[1]) : 1.f);
			Material->SetScalarParameterValue(TEXT("Wet"), 1.f);
			Material->SetScalarParameterValue(TEXT("Severity"), 1.f);
			// "white": drawn white and full, to see its shape on any ground.
			if (Tokens.IsValidIndex(2) && Tokens[2] == TEXT("white"))
			{
				Material->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
				Material->SetScalarParameterValue(TEXT("Strength"), 1.f);
				Material->SetScalarParameterValue(TEXT("Mirror"), Tokens.IsValidIndex(3) ? FCString::Atof(*Tokens[3]) : 0.f);
			}
			if (Tokens.IsValidIndex(2) && Tokens[2] == TEXT("body"))
			{
				// On the chest instead, projected into it from the front, with its top at the breastbone.
				const FVector Chest = Player->GetMesh()->GetBoneLocation(TEXT("spine_04")) + Player->GetActorForwardVector() * 12.f - FVector(0.f, 0.f, 10.f);
				UGameplayStatics::SpawnDecalAttached(Material, FVector(12.f, 5.f, 14.f), Player->GetMesh(), TEXT("spine_04"), Chest, FRotationMatrix::MakeFromXZ(-Player->GetActorForwardVector(), -FVector::UpVector).Rotator(), EAttachLocation::KeepWorldPosition, 60.f);
			}
			else
			{
				// The fifth word, after the mirror, is how far ahead it is laid (cm).
				const float Ahead = Tokens.IsValidIndex(4) ? FMath::Max(FCString::Atof(*Tokens[4]), 0.f) : 80.f;
				const FVector At = Player->GetActorLocation() + Player->GetActorForwardVector() * Ahead - FVector(0.f, 0.f, 90.f);
				UGameplayStatics::SpawnDecalAtLocation(Player, Material, FVector(30.f, 15.f, 40.f), At, FRotationMatrix::MakeFromXZ(-FVector::UpVector, Player->GetActorForwardVector()).Rotator(), 60.f);
			}
			DevToolsReport(FString::Printf(TEXT("Decal %s laid in front"), *Path));
		}
	}
	else if (Command == TEXT("Dent"))
	{
		// A blow of so many joules on the front of a bone, as the armour there takes it: Dent <bone> <joules>.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		const FName Bone(Tokens.IsValidIndex(0) ? *Tokens[0] : TEXT("spine_04"));
		const float Joules = Tokens.IsValidIndex(1) ? FCString::Atof(*Tokens[1]) : 200.f;
		USkeletalMeshComponent* Body = Player->GetMesh();
		const FVector Front = Player->GetActorForwardVector();
		FVector Point = Body->GetBoneLocation(Bone) + Front * 15.f;
		FVector Normal = Front;
		FHitResult Skin;
		if (Body->LineTraceComponent(Skin, Point + Front * 30.f, Body->GetBoneLocation(Bone), FCollisionQueryParams(SCENE_QUERY_STAT(AedirDevDent), false)))
		{
			Point = Skin.ImpactPoint;
			Normal = Skin.ImpactNormal;
		}
		const FAedirArmorHit Hit = Player->Interaction ? Player->Interaction->GetArmorAt(Bone, Point, EAedirDamageType::Blunt) : FAedirArmorHit();
		if (AAedirItemActor* Piece = Cast<AAedirItemActor>(Hit.PieceActor.Get()))
		{
			Piece->TakeArmorBlow(Joules);
			Player->Combat->MulticastArmourDent(Player, Bone, Point, Normal, Joules);
			DevToolsReport(FString::Printf(TEXT("%s dented with %.0f J: wear %.2f, takes %.0f%% of a blunt blow now"), *Piece->GetName(), Joules, Piece->ArmorWear,
				Player->Interaction->GetArmorAt(Bone, Point, EAedirDamageType::Blunt).Protection * 100.f));
		}
		else
		{
			DevToolsReport(FString::Printf(TEXT("No armour on %s"), *Bone.ToString()));
		}
		// "off": the piece is knocked off as a hard blow to it would.
		if (Tokens.IsValidIndex(2) && Tokens[2] == TEXT("off"))
		{
			const FAedirArmorHit Back = Player->Interaction->GetArmorAt(Bone, Body->GetBoneLocation(Bone) - Front * 12.f, EAedirDamageType::Blunt);
			if (AAedirItemActor* Piece = Cast<AAedirItemActor>(Back.PieceActor.Get()))
			{
				Player->Interaction->KnockOffWorn(Piece, Front * -250.f + FVector(0.f, 0.f, 150.f));
				DevToolsReport(FString::Printf(TEXT("%s knocked off"), *Piece->GetName()));
			}
		}
	}
	else if (Command == TEXT("ArmourInfo"))
	{
		// What the worn armour takes of an edge, a point and a blunt blow on each part of the body, struck from the front, the
		// back, the outer side and from below.
		const USkeletalMeshComponent* Body = Player->GetMesh();
		const UAedirInteractionComponent* Hands = Player->Interaction;
		if (Body && Hands)
		{
			const FVector Forward = Player->GetActorForwardVector();
			const FVector Right = Player->GetActorRightVector();
			const FVector Up = Player->GetActorUpVector();
			for (const TCHAR* Bone : { TEXT("head"), TEXT("neck_01"), TEXT("spine_05"), TEXT("spine_03"), TEXT("spine_01"), TEXT("pelvis"), TEXT("clavicle_r"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("thigh_r"), TEXT("calf_r") })
			{
				FString Line = FString::Printf(TEXT("%-11s"), Bone);
				const FVector At = Body->GetBoneLocation(FName(Bone));
				const FString Side = FString(Bone);
				const FVector Outer = Side.EndsWith(TEXT("_l")) ? -Right : Right;
				for (const TPair<const TCHAR*, FVector>& From : { TPair<const TCHAR*, FVector>(TEXT("front"), Forward * 8.f + Up * 5.f), TPair<const TCHAR*, FVector>(TEXT("back"), -Forward * 8.f + Up * 5.f),
					TPair<const TCHAR*, FVector>(TEXT("side"), Outer * 8.f + Up * 4.f), TPair<const TCHAR*, FVector>(TEXT("below"), -Up * 6.f - Outer * 1.f) })
				{
					Line += FString::Printf(TEXT(" %s"), From.Key);
					for (const EAedirDamageType Type : { EAedirDamageType::Slash, EAedirDamageType::Pierce, EAedirDamageType::Blunt })
					{
						const FAedirArmorHit Hit = Hands->GetArmorAt(FName(Bone), At + From.Value, Type);
						Line += FString::Printf(TEXT(" %3.0f"), Hit.Protection * 100.f);
					}
				}
				UE_LOG(LogAedir, Display, TEXT("[Armour] %s"), *Line);
			}
		}
	}
	else if (Command == TEXT("CloudFlash"))
	{
		// A flash in the clouds straight ahead of the view, a kilometre and a half away.
		if (UAedirWeatherSubsystem* Weather = Player->GetWorld()->GetSubsystem<UAedirWeatherSubsystem>(); Weather && Weather->GetManager())
		{
			const FVector Ahead = Player->GetControlRotation().Vector().GetSafeNormal2D() * 150000.f;
			const_cast<AAedirWeatherManager*>(Weather->GetManager())->FlashClouds(Player->GetActorLocation() + Ahead);
		}
	}
	else if (Command == TEXT("SetWeatherType"))
	{
		SetWeather(Player, Args);
	}
	else if (Command == TEXT("Heal"))
	{
		Heal(Player, Args);
	}
	else if (Command == TEXT("Hurt"))
	{
		Hurt(Player, Args);
	}
	else if (Command == TEXT("God"))
	{
		God(Player, Args);
	}
	else if (Command == TEXT("HeadBlow"))
	{
		// HeadBlow <share>: a blow to the player's head taking that share of its full health, as one in a fight would.
		const float Share = FCString::Atof(*Args);
		if (Player->Stats)
		{
			const bool bWasGod = Player->Stats->bInvulnerable;
			Player->Stats->bInvulnerable = false;
			const float Applied = Player->ReceiveCreatureDamage(Player->Stats->GetMaxHealth() * Share);
			Player->Stats->bInvulnerable = bWasGod;
			Player->Stats->TakeHeadBlow(Applied);
			DevToolsReport(FString::Printf(TEXT("A blow to the head of %.0f, knocked out for %.0f s"), Applied, Player->Stats->GetKnockoutSecondsLeft()));
		}
	}
	else if (Command == TEXT("DieNow"))
	{
		// DieNow: the player dies at once.
		if (Player->Stats)
		{
			Player->Stats->bInvulnerable = false;
			Player->Stats->Die();
			DevToolsReport(TEXT("The player dies"));
		}
	}
	else if (Command == TEXT("LookInfo"))
	{
		// LookInfo: the view's grading now, and how dark and grey being senseless or dying has it.
		DevToolsReport(Player->DevLookInfo());
	}
	else if (Command == TEXT("GiveSkill"))
	{
		GiveSkill(Player, Args);
	}
	else if (Command == TEXT("SetRace"))
	{
		SetRace(Player, Args);
	}
	else if (Command == TEXT("Wound"))
	{
		Wound(Player, Args);
	}
	else if (Command == TEXT("ClutchTest"))
	{
		ClutchTest(Player, Args);
	}
	else if (Command == TEXT("Eye"))
	{
		DevToolsEye(Player, Args);
	}
	else if (Command == TEXT("ScaleCheck"))
	{
		ScaleCheck(Player, Args);
	}
	else if (Command == TEXT("BloodTest"))
	{
		BloodTest(Player, Args);
	}
	else if (Command == TEXT("DebugBody"))
	{
		DebugBody(Player, Args);
	}
	else if (Command == TEXT("DevHelp"))
	{
		Help(Player, Args);
	}
	else if (Command == TEXT("SetStat"))
	{
		SetStat(Player, Args);
	}
	else if (Command == TEXT("Stats"))
	{
		PrintStats(Player, Args);
	}
	else if (Command == TEXT("Lean"))
	{
		// Lean <cm/s2> [forward|back|left|right] [seconds]: the trunk drawn steadily over, no blow.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		const float Accel = Tokens.IsValidIndex(0) ? FMath::Max(FCString::Atof(*Tokens[0]), 0.f) : 150.f;
		const FString Way = Tokens.IsValidIndex(1) ? Tokens[1].ToLower() : FString(TEXT("forward"));
		const float Seconds = Tokens.IsValidIndex(2) ? FMath::Max(FCString::Atof(*Tokens[2]), 0.f) : 3.f;
		const FVector Forward = Player->GetActorForwardVector();
		const FVector Right = Player->GetActorRightVector();
		const FVector Direction = Way == TEXT("back") ? -Forward : Way == TEXT("left") ? -Right : Way == TEXT("right") ? Right : Forward;
		if (Player->Balance)
		{
			Player->Balance->SetDevLean(Direction * Accel, Seconds);
			DevToolsReport(FString::Printf(TEXT("Leaning %s at %.0f cm/s2 for %.1f s"), *Way, Accel, Seconds));
		}
	}
	else if (Command == TEXT("Push"))
	{
		Push(Player, Args);
	}
	else if (Command == TEXT("ElbowCheck"))
	{
		// ElbowCheck <label>: whether either elbow is bent the wrong way. A real elbow folds so that it points down, out from
		// the body or back; one pointing up, in across the chest and forward at once is bent backwards. The score is how far
		// the elbow lies towards that wrong side of the line from shoulder to wrist (1 fully wrong, -1 fully right).
		const TArray<FString> Tokens = DevToolsTokens(Args);
		const FString Label = Tokens.IsValidIndex(0) ? Tokens[0] : FString(TEXT("pose"));
		const USkeletalMeshComponent* Mesh = Player->GetMesh();
		const FTransform Body = Player->GetActorTransform();
		FString Line = FString::Printf(TEXT("[Elbow] %s"), *Label);
		for (const TCHAR* Suffix : { TEXT("_l"), TEXT("_r") })
		{
			const float Outward = FString(Suffix) == TEXT("_l") ? -1.f : 1.f;
			const FVector Shoulder = Body.InverseTransformPosition(Mesh->GetBoneLocation(FName(*FString::Printf(TEXT("upperarm%s"), Suffix))));
			const FVector Elbow = Body.InverseTransformPosition(Mesh->GetBoneLocation(FName(*FString::Printf(TEXT("lowerarm%s"), Suffix))));
			const FVector Wrist = Body.InverseTransformPosition(Mesh->GetBoneLocation(FName(*FString::Printf(TEXT("hand%s"), Suffix))));
			const FVector Along = (Wrist - Shoulder).GetSafeNormal();
			const FVector Off = FVector::VectorPlaneProject(Elbow - Shoulder, Along);
			const FVector Wrong = FVector::VectorPlaneProject(FVector(0.5f, -Outward * 0.6f, 0.6f), Along).GetSafeNormal();
			const float Bend = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct((Shoulder - Elbow).GetSafeNormal(), (Wrist - Elbow).GetSafeNormal())), -1.f, 1.f)));
			// Wrong is an elbow standing up over the arm's line with the hand not up over the shoulder, or folded in across
			// the chest: up share scaled down as the hand rises, plus the share pointing inward.
			const FVector UpSide = FVector::VectorPlaneProject(FVector::UpVector, Along).GetSafeNormal();
			const FVector InSide = FVector::VectorPlaneProject(FVector(0.f, -Outward, 0.f), Along).GetSafeNormal();
			const float HandHigh = FMath::SmoothStep(15.f, 40.f, static_cast<float>(Wrist.Z - Shoulder.Z));
			const FVector OffDir = Off.GetSafeNormal();
			const float Score = Off.Size() < 2.0 ? 0.f : FMath::Max(static_cast<float>(FVector::DotProduct(OffDir, UpSide)) - 0.5f * HandHigh, static_cast<float>(FVector::DotProduct(OffDir, InSide)) - 0.35f);
			(void)Wrong;
			// The forearm as the upper arm sees it: a real elbow only ever folds it one way in that frame.
			const FTransform Upper = Mesh->GetBoneTransform(Mesh->GetBoneIndex(FName(*FString::Printf(TEXT("upperarm%s"), Suffix))));
			const FVector ForearmInUpper = Upper.InverseTransformVectorNoScale(Mesh->GetBoneLocation(FName(*FString::Printf(TEXT("hand%s"), Suffix))) - Mesh->GetBoneLocation(FName(*FString::Printf(TEXT("lowerarm%s"), Suffix)))).GetSafeNormal();
			Line += FString::Printf(TEXT(" %s score=%.2f bend=%.0f off=%.0f fl=%.2f,%.2f,%.2f"), FString(Suffix) == TEXT("_l") ? TEXT("left") : TEXT("right"), Score, 180.f - Bend, Off.Size(), ForearmInUpper.X, ForearmInUpper.Y, ForearmInUpper.Z);
		}
		// The same forearm as the pose has it, before the body's own arm goes after it.
		if (UAedirProceduralAnimInstance* Posed = Cast<UAedirProceduralAnimInstance>(Mesh->GetAnimInstance()))
		{
			for (int32 Slot = 0; Slot < 2; ++Slot)
			{
				const FTransform Upper = Posed->GetPoseArmWorld(Slot, 0);
				const FVector Elbow = Posed->GetPoseArmWorld(Slot, 1).GetLocation();
				const FVector Wrist = Posed->GetPoseArmWorld(Slot, 2).GetLocation();
				const FVector ForearmInUpper = Upper.InverseTransformVectorNoScale(Wrist - Elbow).GetSafeNormal();
				const float Bend = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct((Upper.GetLocation() - Elbow).GetSafeNormal(), (Wrist - Elbow).GetSafeNormal())), -1.f, 1.f)));
				Line += FString::Printf(TEXT(" pose%s bend=%.0f fl=%.2f,%.2f,%.2f"), Slot == 0 ? TEXT("left") : TEXT("right"), 180.f - Bend, ForearmInUpper.X, ForearmInUpper.Y, ForearmInUpper.Z);
			}
		}
		UE_LOG(LogAedir, Display, TEXT("%s"), *Line);
	}
	else if (Command == TEXT("BloodCount"))
	{
		// BloodCount: how many drops of blood are in the world now.
		const UAedirBloodSubsystem* Blood = Player->GetWorld()->GetSubsystem<UAedirBloodSubsystem>();
		UE_LOG(LogAedir, Display, TEXT("[Dev] BloodCount %d drops flying, %d marks on the ground"), Blood ? Blood->GetFlyingCount() : 0, Blood ? Blood->GetSplatCount() : 0);
	}
	else if (Command == TEXT("SeverMe"))
	{
		// SeverMe <bone> [near]: the player's limb at that bone (or, with "near", the nearest other body's) is cut off at once,
		// as by a great blow from the front.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		const FName Bone = Tokens.IsValidIndex(0) ? FName(*Tokens[0]) : FName(TEXT("lowerarm_l"));
		AAedirCreature* Target = Player;
		if (Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[1], TEXT("near")))
		{
			Target = nullptr;
			for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
			{
				if (*It != Player && (!Target || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Target->GetActorLocation(), Player->GetActorLocation())))
				{
					Target = *It;
				}
			}
		}
		if (Target && Target->Wounds && Target->GetMesh()->GetBoneIndex(Bone) != INDEX_NONE)
		{
			const FVector At = Target->GetMesh()->GetBoneLocation(Bone);
			const bool bCut = Target->Wounds->TrySever(Bone, At, (At - Target->GetMesh()->GetBoneLocation(Target->GetMesh()->GetParentBone(Bone))).GetSafeNormal(), Target->GetActorRightVector() * 200.f, 100000.f, 0.f, true);
			UE_LOG(LogAedir, Display, TEXT("[Dev] SeverMe %s on %s: %s"), *Bone.ToString(), *Target->GetName(), bCut ? TEXT("cut off") : TEXT("not cut"));
		}
	}
	else if (Command == TEXT("NpcGuard"))
	{
		// NpcGuard <aim across> <aim up> [two]: the nearest other body raises what its right hand holds in the fight stance and
		// keeps it still there, at that aim (shares of the field, -1 to 1), in both hands with "two": a held parry to swing into.
		// NpcGuard off lets it go.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		AAedirCreature* Target = nullptr;
		for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
		{
			if (*It != Player && (!Target || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Target->GetActorLocation(), Player->GetActorLocation())))
			{
				Target = *It;
			}
		}
		UAedirFistArms* Fists = Target ? Target->FindComponentByClass<UAedirFistArms>() : nullptr;
		if (Fists)
		{
			const bool bOff = Tokens.IsValidIndex(0) && DevToolsIsToken(Tokens[0], TEXT("off"));
			// NpcGuard watch: the guard is set on the line of the next fast blow swung at it.
			if (Tokens.IsValidIndex(0) && DevToolsIsToken(Tokens[0], TEXT("watch")) && Target->Combat)
			{
				Target->Combat->bDevGuardWatch = true;
				UE_LOG(LogAedir, Display, TEXT("[Dev] NpcGuard %s watches the next blow to take its guard on its line"), *Target->GetName());
				return;
			}
			const FVector2D At(Tokens.IsValidIndex(0) && !bOff ? FCString::Atof(*Tokens[0]) : 0.f, Tokens.IsValidIndex(1) ? FCString::Atof(*Tokens[1]) : 0.f);
			Fists->SetHeld(EAedirHand::Right, !bOff);
			Fists->SetTwoHand(Tokens.IsValidIndex(2) && DevToolsIsToken(Tokens[2], TEXT("two")));
			Fists->DevSetPose(At, 0.f, !bOff);
			UE_LOG(LogAedir, Display, TEXT("[Dev] NpcGuard %s holds %s at %.2f %.2f%s"), *Target->GetName(), bOff ? TEXT("nothing") : TEXT("its guard"), At.X, At.Y, Fists->IsTwoHand() ? TEXT(" in both hands") : TEXT(""));
		}
	}
	else if (Command == TEXT("HandFront"))
	{
		// HandFront: each hand felt all round, whether a blow landing there is stopped by the knuckles of an armed hand: from
		// the knuckles' way, from over the back of the hand, from the palm's and from the wrist's.
		const USkeletalMeshComponent* Mesh = Player->GetMesh();
		for (const TCHAR* Side : { TEXT("_l"), TEXT("_r") })
		{
			const FName HandBone(FString(TEXT("hand")) + Side);
			const FVector Wrist = Mesh->GetBoneLocation(HandBone);
			const FVector Knuckle = Mesh->GetBoneLocation(FName(FString(TEXT("middle_01")) + Side));
			const FVector Front = (Knuckle - Wrist).GetSafeNormal();
			const FVector Palm = FVector::VectorPlaneProject(Mesh->GetBoneLocation(FName(FString(TEXT("middle_02")) + Side)) - Knuckle, Front).GetSafeNormal();
			const FVector Across = FVector::CrossProduct(Front, Palm);
			const FBodyInstance* Part = Mesh->GetBodyInstance(HandBone);
			const TPair<const TCHAR*, FVector> Ways[] = { { TEXT("front"), Front }, { TEXT("front and back of it"), (Front - Palm * 0.5).GetSafeNormal() }, { TEXT("back"), -Palm }, { TEXT("palm"), Palm }, { TEXT("side"), Across }, { TEXT("wrist"), -Front } };
			for (const TPair<const TCHAR*, FVector>& Way : Ways)
			{
				float Gap = 0.f;
				FVector At = Knuckle;
				if (Part && Part->GetSquaredDistanceToBody((Wrist + Knuckle) * 0.5 + Way.Value * 30.0, Gap, At))
				{
					UE_LOG(LogAedir, Display, TEXT("[HandFront] hand%s from the %s: %s"), Side, Way.Key, Player->Combat->IsOnArmedHandFront(HandBone, At) ? TEXT("stopped") : TEXT("hurts"));
				}
			}
		}
	}
	else if (Command == TEXT("HitMe"))
	{
		// HitMe <bone> <joules> <from yaw> [cut 0|1] [nearest]: a blow on the player's own body, or on the living person nearest
		// it, as a weapon would land it, coming from that side (0 the front, 90 the right), for seeing how the body takes it.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		FName Bone = Tokens.IsValidIndex(0) ? FName(*Tokens[0]) : FName(TEXT("spine_03"));
		const float Joules = Tokens.IsValidIndex(1) ? FCString::Atof(*Tokens[1]) : 200.f;
		const float FromYaw = Tokens.IsValidIndex(2) ? FCString::Atof(*Tokens[2]) : 0.f;
		const bool bCut = Tokens.IsValidIndex(3) && FCString::Atoi(*Tokens[3]) != 0;
		AAedirCreature* Target = Player;
		if (Tokens.IsValidIndex(4) && Tokens[4] == TEXT("nearest"))
		{
			double Best = TNumericLimits<double>::Max();
			// Anybody else alive with a body that keeps its balance, as Knockdown nearest finds them.
			for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
			{
				const double Dist = FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation());
				if (*It != Player && It->Balance && !(It->Stats && It->Stats->IsDead()) && Dist < Best)
				{
					Best = Dist;
					Target = *It;
				}
			}
		}
		const FVector From = FRotator(0.f, Target->GetActorRotation().Yaw + FromYaw, 0.f).Vector();
		FVector At = Target->GetMesh()->GetBoneLocation(Bone);
		// A bone of the face alone (an eye, a cheek): the blow lands on the head, on the skin over it, as an edge there would.
		if (Target->GetMesh()->GetBoneIndex(Bone) == INDEX_NONE && Target->Face && Target->Face->GetBoneIndex(Bone) != INDEX_NONE)
		{
			const FVector Under = Target->Face->GetBoneLocation(Bone);
			FHitResult Skin;
			const bool bSkin = Target->GetMesh()->LineTraceComponent(Skin, Under + From * 30.f, Under, FCollisionQueryParams(SCENE_QUERY_STAT(AedirDevHitFace), false));
			Bone = TEXT("head");
			// A hand or arm in the way is not the face: then right on the bone.
			At = (bSkin && Skin.BoneName == Bone ? FVector(Skin.ImpactPoint) : Under) - From * 10.f;
		}
		if (Target->Balance)
		{
			FAedirImpactInfo Impact;
			Impact.Bone = Bone;
			Impact.Zone = UAedirCombatComponent::ClassifyBodyZone(Bone);
			Impact.EnergyJoules = Joules * 0.45f;
			Impact.Direction = -From;
			Impact.Location = At + From * 10.f;
			Impact.MassKg = 3.f;
			Impact.RelativeSpeed = FMath::Sqrt(2.f * Joules / 3.f) * 100.f;
			Target->Balance->ApplyHitReaction(Impact);
		}
		if (Target->Wounds)
		{
			Target->Wounds->AddWound(Bone, At + From * 10.f, From, bCut ? EAedirDamageType::Slash : EAedirDamageType::Blunt, Joules, 0.f, -From * 200.f, FMath::Sqrt(2.f * Joules / 3.f) * 100.f);
		}
		DevToolsReport(FString::Printf(TEXT("Hit on %s of %s: %.0f J from %.0f deg, balance %.2f"), *Bone.ToString(), *Target->GetName(), Joules, FromYaw, Target->Balance ? Target->Balance->GetBalance() : 1.f));
	}
	else if (Command == TEXT("NpcSurrender"))
	{
		// NpcSurrender [group]: everybody, or everybody of that group, gives up at once.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		for (TActorIterator<AAedirNpc> It(Player->GetWorld()); It; ++It)
		{
			if ((!Tokens.IsValidIndex(0) || It->GroupId == FName(*Tokens[0])) && It->Gesture && It->Stats && !It->Stats->IsDead())
			{
				It->Gesture->SetSurrendering(true);
			}
		}
	}
	else if (Command == TEXT("NpcGroup"))
	{
		// NpcGroup <group> [count]: the living person nearest the player joins it, or the count of them nearest.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		TArray<AAedirNpc*> Living;
		for (TActorIterator<AAedirNpc> It(Player->GetWorld()); It; ++It)
		{
			if (It->Stats && !It->Stats->IsDead())
			{
				Living.Add(*It);
			}
		}
		const FVector From = Player->GetActorLocation();
		Living.Sort([&From](const AAedirNpc& A, const AAedirNpc& B) { return FVector::DistSquared(A.GetActorLocation(), From) < FVector::DistSquared(B.GetActorLocation(), From); });
		const int32 Count = Tokens.IsValidIndex(1) ? FMath::Max(FCString::Atoi(*Tokens[1]), 1) : 1;
		for (int32 Index = 0; Tokens.IsValidIndex(0) && Index < FMath::Min(Count, Living.Num()); ++Index)
		{
			Living[Index]->SetGroupId(FName(*Tokens[0]));
			DevToolsReport(FString::Printf(TEXT("%s is one of the %s now"), *Living[Index]->GetName(), *Tokens[0]));
		}
	}
	else if (Command == TEXT("NpcAggression"))
	{
		// NpcAggression <0-100>: of everybody.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		for (TActorIterator<AAedirNpc> It(Player->GetWorld()); Tokens.IsValidIndex(0) && It; ++It)
		{
			It->SetAggression(FCString::Atof(*Tokens[0]) * 0.01f);
		}
	}
	else if (Command == TEXT("NpcBlood"))
	{
		// NpcBlood <0-100> [group]: of everybody, or of everybody of that group.
		const TArray<FString> Tokens = DevToolsTokens(Args);
		for (TActorIterator<AAedirNpc> It(Player->GetWorld()); Tokens.IsValidIndex(0) && It; ++It)
		{
			if (It->Stats && (!Tokens.IsValidIndex(1) || It->GroupId == FName(*Tokens[1])))
			{
				It->Stats->SetBlood(FCString::Atof(*Tokens[0]));
				DevToolsReport(FString::Printf(TEXT("%s has %.0f blood"), *It->GetName(), It->Stats->GetBloodFraction() * 100.f));
			}
		}
	}
	else if (Command == TEXT("Knockdown"))
	{
		Knockdown(Player, Args);
	}
	else if (Command == TEXT("SetHealth"))
	{
		SetHealthOrBlood(Player, Args, false);
	}
	else if (Command == TEXT("SetBlood"))
	{
		SetHealthOrBlood(Player, Args, true);
	}
	else if (Command == TEXT("PhysicsRate"))
	{
		// The steps per second of the physics, as the setting of that name sets it; with no number, the rate now.
		UPhysicsSettings* Physics = UPhysicsSettings::Get();
		const float Hz = FCString::Atof(*Args.TrimStartAndEnd());
		if (Hz >= 30.f)
		{
			Physics->bSubstepping = true;
			Physics->MaxSubstepDeltaTime = 1.f / FMath::Min(Hz, 480.f);
			Physics->MaxSubsteps = 16;
		}
		DevToolsReport(FString::Printf(TEXT("Physics steps %.0f times a second"), 1.f / FMath::Max(Physics->MaxSubstepDeltaTime, KINDA_SMALL_NUMBER)));
	}
	else if (Command == TEXT("SpawnArmedEnemy"))
	{
		SpawnArmedEnemy(Player, Args);
	}
	else if (Command == TEXT("AI"))
	{
		ToggleAI(Player, Args);
	}
	else if (Command == TEXT("Freeze"))
	{
		Freeze(Player, Args);
	}
	else if (Command == TEXT("Sparks"))
	{
		Sparks(Player, Args);
	}
	else if (Command == TEXT("FallTest"))
	{
		FallTest(Player, Args);
	}
	else if (Command == TEXT("TrunkInfo"))
	{
		// How far the hips and the shoulders are turned from the way the body faces, and the waist between them, in degrees
		// (to the right positive), as the bones lie.
		if (USkeletalMeshComponent* TrunkMesh = Player->GetMesh())
		{
			const FTransform Body = Player->GetActorTransform();
			const auto TurnOf = [&](const TCHAR* Left, const TCHAR* Right)
			{
				const FVector Across = TrunkMesh->GetBoneLocation(FName(Right)) - TrunkMesh->GetBoneLocation(FName(Left));
				const FVector Facing = Body.InverseTransformVectorNoScale(FVector::CrossProduct(Across, FVector::UpVector));
				return FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X));
			};
			const double Hips = TurnOf(TEXT("thigh_l"), TEXT("thigh_r"));
			const double Shoulders = TurnOf(TEXT("upperarm_l"), TEXT("upperarm_r"));
			DevToolsReport(FString::Printf(TEXT("TrunkInfo %s hips %.1f shoulders %.1f waist %.1f"), *Args, Hips, Shoulders, FMath::UnwindDegrees(Shoulders - Hips)));
		}
	}
	else if (Command == TEXT("GaitInfo"))
	{
		GaitInfo(Player, Args);
	}
	else if (Command == TEXT("ReachTest"))
	{
		ReachTest(Player, Args);
	}
	else if (Command == TEXT("CrouchTest"))
	{
		CrouchTest(Player, Args);
	}
	else if (Command == TEXT("PlaceWall"))
	{
		PlaceWall(Player, Args);
	}
	else if (Command == TEXT("FaceTree"))
	{
		FaceTree(Player, Args);
	}
	else if (Command == TEXT("AutoMove"))
	{
		AutoMove(Player, Args);
	}
	else if (Command == TEXT("ShotCam"))
	{
		ShotCam(Player, Args);
	}
	else if (Command == TEXT("PlaceItem"))
	{
		PlaceItem(Player, Args);
	}
	else if (Command == TEXT("PoseArm"))
	{
		PoseArm(Player, Args);
	}
	else if (Command == TEXT("OffHandFree"))
	{
		// OffHandFree <0|1>: lets go of a two-handed grip with the second hand, as holding the right button does.
		if (Player->Combat)
		{
			Player->Combat->SetOffHandFree(FCString::Atoi(*Args) != 0);
		}
	}
	else if (Command == TEXT("GripInfo"))
	{
		GripInfo(Player, Args);
	}
	else if (Command == TEXT("JitterProbe"))
	{
		JitterProbe(Player, Args);
	}
	else if (Command == TEXT("GripProbe"))
	{
		GripProbe(Player, Args);
	}
	else if (Command == TEXT("ClothGap"))
	{
		ClothGap(Player, Args);
	}
	else if (Command == TEXT("GrabPiece"))
	{
		GrabPiece(Player, Args);
	}
	else if (Command == TEXT("HoldGap"))
	{
		HoldGap(Player, Args);
	}
	else if (Command == TEXT("ItemProbe"))
	{
		ItemProbe(Player, Args);
	}
	else if (Command == TEXT("HipProbe"))
	{
		HipProbe(Player, Args);
	}
	else if (Command == TEXT("MouseDrive"))
	{
		MouseDrive(Player, Args);
	}
	else if (Command == TEXT("ShapeInfo"))
	{
		// ShapeInfo items: each item within five metres, loose or held, how many pieces its body collides as, how fast it goes and how
		// high the lowest point of its body stands over the ground under it (below 0 it sinks, well above it floats).
		if (DevToolsTokens(Args).Contains(TEXT("items")))
		{
			for (TActorIterator<AAedirItemActor> It(Player->GetWorld()); It; ++It)
			{
				UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(It->GetRootComponent());
				FBodyInstance* Body = Root ? Root->GetBodyInstance() : nullptr;
				if (!Body || FVector::Dist(It->GetActorLocation(), Player->GetActorLocation()) > 500.f)
				{
					continue;
				}
				const FBox Box = Body->GetBodyBounds();
				FHitResult Ground;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirShapeInfo), false, *It);
				const bool bGround = Player->GetWorld()->LineTraceSingleByObjectType(Ground, FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Max.Z + 50.0), FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z - 200.0), FCollisionObjectQueryParams(ECC_WorldStatic), Params);
				const UBodySetup* Setup = Root->GetBodySetup();
				UE_LOG(LogAedir, Display, TEXT("[ShapeInfo] %s%s: %d convex, %d boxes, root scale %s, body %s cm; going %.1f cm/s; lowest point %.1f cm over the ground"), *It->GetName(), It->IsHeld() ? TEXT(" (held)") : TEXT(""),
					Setup ? Setup->AggGeom.ConvexElems.Num() : 0, Setup ? Setup->AggGeom.BoxElems.Num() : 0, *Root->GetComponentScale().ToCompactString(), *Box.GetSize().ToCompactString(), Root->GetPhysicsLinearVelocity().Size(), bGround ? Box.Min.Z - Ground.ImpactPoint.Z : -1.0);
			}
			return;
		}
		// What each physical shape of the player's hands and of the item they hold is, for collision: its own channel and the
		// channels it blocks.
		USkeletalMeshComponent* Mesh = Player->GetMesh();
		for (const TCHAR* Bone : { TEXT("hand_r"), TEXT("hand_l"), TEXT("lowerarm_r") })
		{
			FBodyInstance* Body = Mesh ? Mesh->GetBodyInstance(FName(Bone)) : nullptr;
			if (!Body)
			{
				continue;
			}
			FPhysicsCommand::ExecuteRead(Body->ActorHandle, [&](const FPhysicsActorHandle& Actor)
			{
				TArray<FPhysicsShapeHandle> Shapes;
				Body->GetAllShapes_AssumesLocked(Shapes);
				for (const FPhysicsShapeHandle& Shape : Shapes)
				{
					const FCollisionFilterData Sim = FPhysicsInterface::GetSimulationFilter(Shape);
					const FCollisionFilterData Query = FPhysicsInterface::GetQueryFilter(Shape);
					UE_LOG(LogAedir, Display, TEXT("[ShapeInfo] %s shape sim w0=%08x w1=%08x w2=%08x w3=%08x (channel %u) query w1=%08x w3=%08x"), Bone,
						Sim.Word0, Sim.Word1, Sim.Word2, Sim.Word3, Sim.Word3 >> 24, Query.Word1, Query.Word3);
				}
			});
		}
	}
	else
	{
		DevToolsReport(FString::Printf(TEXT("Unknown dev command %s"), *Command));
	}
}

void UAedirDevTools::SpawnItem(AAedirPlayerCharacter* Player, const FString& Args)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	if (Tokens.IsEmpty())
	{
		DevToolsReport(TEXT("Usage: SpawnItem <Id> [hold]. Run ListItems for the ids."));
		return;
	}

	const FName Id(*Tokens[0]);
	UWorld* World = Player->GetWorld();
	if (!World || !UAedirItemCatalog::Find(Id))
	{
		DevToolsReport(FString::Printf(TEXT("Unknown item %s. Run ListItems for the ids."), *Tokens[0]));
		return;
	}

	// Items spawned one after the other are spread sideways, so they do not land inside each other.
	static int32 SpawnCounter = 0;
	const float SideOffset = static_cast<float>((SpawnCounter++ % 9) - 4) * DevToolsSpawnSpreadCm;
	const FVector Location = Player->GetActorLocation() + Player->GetActorForwardVector() * DevToolsSpawnForwardCm
		+ Player->GetActorRightVector() * SideOffset + FVector(0.f, 0.f, DevToolsSpawnUpCm);
	AAedirCatalogItem* Item = AAedirCatalogItem::SpawnCatalogItem(World, Id, FTransform(DevToolsFlatYaw(Player), Location));
	if (!Item)
	{
		DevToolsReport(FString::Printf(TEXT("Could not spawn %s"), *Tokens[0]));
		return;
	}

	// "npcwear": the nearest NPC puts it on; "npcwear mail" or "npcwear plate" makes the piece of that stuff first.
	if (Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[1], TEXT("npcwear")))
	{
		if (Tokens.IsValidIndex(2) && DevToolsIsToken(Tokens[2], TEXT("mail")))
		{
			Item->ArmorMaterial = EAedirArmorMaterial::Mail;
		}
		else if (Tokens.IsValidIndex(2) && DevToolsIsToken(Tokens[2], TEXT("plate")))
		{
			Item->ArmorMaterial = EAedirArmorMaterial::Plate;
		}
		// The nearest one still living and not on its way out: a body killed a moment ago may lie nearer.
		AAedirNpc* Nearest = nullptr;
		for (TActorIterator<AAedirNpc> It(World); It; ++It)
		{
			if (It->IsActorBeingDestroyed() || (It->Stats && It->Stats->IsDead()))
			{
				continue;
			}
			if (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation()))
			{
				Nearest = *It;
			}
		}
		const bool bWorn = Nearest && Nearest->Interaction && Nearest->Interaction->EquipImmediate(EAedirHand::Left, Item) && Nearest->Interaction->WearItem(Item, EAedirHand::Left);
		DevToolsReport(FString::Printf(TEXT("%s %s on %s"), *Tokens[0], bWorn ? TEXT("worn") : TEXT("could not be worn"), Nearest ? *Nearest->GetName() : TEXT("nobody")));
		return;
	}

	// "wear": the player puts it on at once.
	if (Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[1], TEXT("wear")))
	{
		const bool bWorn = Player->Interaction && Player->Interaction->EquipImmediate(EAedirHand::Left, Item) && Player->Interaction->WearItem(Item, EAedirHand::Left);
		DevToolsReport(FString::Printf(TEXT("%s %s"), *Tokens[0], bWorn ? TEXT("worn") : TEXT("could not be worn")));
		return;
	}

	// "don": into the right hand, which then puts it on as a player does.
	if (Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[1], TEXT("don")))
	{
		const bool bTaken = Player->Interaction && Player->Interaction->EquipImmediate(EAedirHand::Right, Item);
		if (bTaken)
		{
			Player->Interaction->UseHeld(EAedirHand::Right);
		}
		DevToolsReport(FString::Printf(TEXT("%s %s"), *Tokens[0], bTaken ? TEXT("being put on") : TEXT("could not be taken")));
		return;
	}

	const bool bHold = Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[1], TEXT("hold"));
	if (!bHold)
	{
		DevToolsReport(FString::Printf(TEXT("Spawned %s in front of the player"), *Tokens[0]));
		return;
	}

	if (Player->Interaction && Player->Interaction->EquipImmediate(EAedirHand::Right, Item))
	{
		DevToolsReport(FString::Printf(TEXT("Spawned %s in the right hand"), *Tokens[0]));
	}
	else
	{
		DevToolsReport(FString::Printf(TEXT("Spawned %s, but the right hand could not take it"), *Tokens[0]));
	}
}

void UAedirDevTools::ListItems(AAedirPlayerCharacter* Player, const FString& Args)
{
	DevToolsReport(TEXT("Catalog items:"));
	for (const FAedirItemDef& Def : UAedirItemCatalog::GetAll())
	{
		DevToolsReport(FString::Printf(TEXT("  %s  (%s, %.2f kg)"), *Def.Id.ToString(), *Def.DisplayName.ToString(), Def.WeightKg));
	}
}

void UAedirDevTools::SpawnEnemy(AAedirPlayerCharacter* Player, const FString& Args)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const int32 Count = FMath::Clamp(Tokens.IsValidIndex(0) ? FCString::Atoi(*Tokens[0]) : 1, 1, 6);
	const bool bArmed = Tokens.IsValidIndex(1) && FCString::Atoi(*Tokens[1]) != 0;
	// SpawnEnemy [count] [armed] [distance cm]: how far ahead, for a fight at arm's length.
	const float Distance = Tokens.IsValidIndex(2) ? FMath::Max(FCString::Atof(*Tokens[2]), 40.f) : DevToolsEnemyDistanceCm;

	UWorld* World = Player->GetWorld();
	if (!World)
	{
		return;
	}

	const FRotator Yaw = DevToolsFlatYaw(Player);
	const FVector PlayerLocation = Player->GetActorLocation();
	const int32 Spawned = SpawnBandits(World, PlayerLocation + Yaw.Vector() * Distance, PlayerLocation, Count, bArmed);

	DevToolsReport(FString::Printf(TEXT("Spawned %d enemies (%s)"), Spawned, bArmed ? TEXT("armed") : TEXT("unarmed")));
}

void UAedirDevTools::SpawnArmedEnemy(AAedirPlayerCharacter* Player, const FString& Args)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const int32 Count = FMath::Clamp(Tokens.IsValidIndex(0) ? FCString::Atoi(*Tokens[0]) : 1, 1, 6);
	FName WeaponId = NAME_None;
	if (Tokens.IsValidIndex(1))
	{
		// The weapon is named as in the catalog, in any case.
		for (const FAedirItemDef& Def : UAedirItemCatalog::GetAll())
		{
			if (Def.Id.ToString().Equals(Tokens[1], ESearchCase::IgnoreCase) || Def.DisplayName.ToString().Equals(Tokens[1], ESearchCase::IgnoreCase))
			{
				WeaponId = Def.Id;
				break;
			}
		}
		if (WeaponId.IsNone())
		{
			FString Weapons;
			for (const FAedirItemDef& Def : UAedirItemCatalog::GetAll())
			{
				if (Def.ItemClass == EAedirItemClass::Weapon)
				{
					Weapons += (Weapons.IsEmpty() ? TEXT("") : TEXT(", ")) + Def.Id.ToString();
				}
			}
			DevToolsReport(FString::Printf(TEXT("Unknown weapon %s. Weapons: %s"), *Tokens[1], *Weapons));
			return;
		}
	}
	UWorld* World = Player->GetWorld();
	if (!World)
	{
		return;
	}
	const FRotator Yaw = DevToolsFlatYaw(Player);
	const FVector PlayerLocation = Player->GetActorLocation();
	// A third word puts them that far ahead (cm), as SpawnEnemy does.
	const float Distance = Tokens.IsValidIndex(2) ? FMath::Max(FCString::Atof(*Tokens[2]), 40.f) : DevToolsEnemyDistanceCm;
	const int32 Spawned = SpawnBandits(World, PlayerLocation + Yaw.Vector() * Distance, PlayerLocation, Count, true, WeaponId);
	DevToolsReport(FString::Printf(TEXT("Spawned %d enemies armed with %s"), Spawned, WeaponId.IsNone() ? TEXT("random weapons") : *WeaponId.ToString()));
}

void UAedirDevTools::KillAll(AAedirPlayerCharacter* Player, const FString& Args)
{
	UWorld* World = Player->GetWorld();
	if (!World)
	{
		return;
	}

	int32 Targets = 0;
	for (TActorIterator<AAedirCreature> Iterator(World); Iterator; ++Iterator)
	{
		AAedirCreature* Creature = *Iterator;
		if (Creature == Player || !Creature->Stats || Creature->Stats->IsDead())
		{
			continue;
		}

		Creature->Stats->Die();
		++Targets;
	}

	DevToolsReport(FString::Printf(TEXT("Applied lethal damage to %d creatures"), Targets));
}

void UAedirDevTools::SetWeather(AAedirPlayerCharacter* Player, const FString& Args)
{
	const UEnum* WeatherEnum = StaticEnum<EAedirWeather>();
	const TArray<FString> Tokens = DevToolsTokens(Args);
	if (Tokens.IsEmpty())
	{
		DevToolsReport(FString::Printf(TEXT("Usage: SetWeatherType <Name>. Names: %s"), *DevToolsEnumNames(WeatherEnum, WeatherEnum->NumEnums())));
		return;
	}

	const int64 Value = WeatherEnum->GetValueByNameString(Tokens[0]);
	if (Value == INDEX_NONE)
	{
		DevToolsReport(FString::Printf(TEXT("Unknown weather %s"), *Tokens[0]));
		return;
	}

	UWorld* World = Player->GetWorld();
	const UAedirWeatherSubsystem* WeatherSubsystem = World ? World->GetSubsystem<UAedirWeatherSubsystem>() : nullptr;
	AAedirWeatherManager* Manager = WeatherSubsystem ? WeatherSubsystem->GetManager() : nullptr;
	if (!Manager)
	{
		DevToolsReport(TEXT("No weather manager in this world"));
		return;
	}

	Manager->SetWeather(static_cast<EAedirWeather>(Value), DevToolsWeatherTransitionSeconds);
	DevToolsReport(FString::Printf(TEXT("Weather changing to %s"), *Tokens[0]));
}

void UAedirDevTools::Heal(AAedirPlayerCharacter* Player, const FString& Args)
{
	// The creature picked in the console if there is one, else the player.
	AAedirCreature* Target = Cast<AAedirCreature>(Player->GetConsoleSelection());
	if (!Target)
	{
		Target = Player;
	}
	if (!Target->Stats)
	{
		return;
	}

	Target->Stats->RestoreAll();
	// Fed and watered as well.
	Target->Stats->SetNeeds(100.f, 100.f);
	// The body too: wounds closed, broken bones whole, cut-off limbs back on, limbs sound.
	if (Target->Wounds)
	{
		const int32 WasWounds = Target->Wounds->GetWoundCount();
		const bool bWasBroken = Target->Wounds->IsLimbBroken(EAedirLimb::LeftArm) || Target->Wounds->IsLimbBroken(EAedirLimb::RightArm) || Target->Wounds->IsLimbBroken(EAedirLimb::LeftLeg) || Target->Wounds->IsLimbBroken(EAedirLimb::RightLeg);
		const int32 Regrown = Target->Wounds->RestoreSevered();
		Target->Wounds->HealAll();
		DevToolsReport(FString::Printf(TEXT("Healed %s: %d wounds%s, %d cut-off limbs back, %d wounds left"), *Target->GetName(), WasWounds, bWasBroken ? TEXT(" and the broken bones") : TEXT(""), Regrown, Target->Wounds->GetWoundCount()));
	}
	if (Target->Combat)
	{
		Target->Combat->ClearLimbInjuries();
	}
	DevToolsReport(FString::Printf(TEXT("%s: health, mana, stamina, hunger and thirst restored, wounds, broken bones and cut-off limbs healed"), *Target->GetName()));
}

void UAedirDevTools::Hurt(AAedirPlayerCharacter* Player, const FString& Args)
{
	if (!Player->Stats)
	{
		return;
	}

	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Amount = Tokens.IsEmpty() ? DevToolsHurtDefaultAmount : FCString::Atof(*Tokens[0]);
	const float Applied = Player->Stats->ApplyDamage(Amount);
	DevToolsReport(FString::Printf(TEXT("Applied %.1f damage, health %.1f, blood %.1f"), Applied, Player->Stats->GetHealth(), Player->Stats->GetBlood()));
}

void UAedirDevTools::God(AAedirPlayerCharacter* Player, const FString& Args)
{
	if (!Player->Stats)
	{
		return;
	}

	Player->Stats->bInvulnerable = !Player->Stats->bInvulnerable;
	DevToolsReport(Player->Stats->bInvulnerable ? TEXT("God mode on") : TEXT("God mode off"));
}

void UAedirDevTools::GiveSkill(AAedirPlayerCharacter* Player, const FString& Args)
{
	const UEnum* SkillEnum = StaticEnum<EAedirSkill>();
	const int32 SkillCount = static_cast<int32>(EAedirSkill::Count);
	const TArray<FString> Tokens = DevToolsTokens(Args);
	if (Tokens.IsEmpty() || !Player->Stats)
	{
		DevToolsReport(FString::Printf(TEXT("Usage: GiveSkill <SkillName or index> [amount]. Skills: %s"), *DevToolsEnumNames(SkillEnum, SkillCount)));
		return;
	}

	int32 SkillIndex = INDEX_NONE;
	if (Tokens[0].IsNumeric())
	{
		SkillIndex = FCString::Atoi(*Tokens[0]);
	}
	else
	{
		SkillIndex = static_cast<int32>(SkillEnum->GetValueByNameString(Tokens[0]));
		if (SkillIndex < 0)
		{
			// Also accept the menu names ("One-Handed", "Archery", "Smithing" ...), ignoring case, spaces and hyphens.
			const auto Normalize = [](FString Text)
			{
				Text = Text.Replace(TEXT(" "), TEXT("")).Replace(TEXT("-"), TEXT(""));
				return Text.ToLower();
			};
			const FString Wanted = Normalize(Tokens[0]);
			for (int32 Index = 0; Index < SkillCount; ++Index)
			{
				if (Normalize(UAedirJournalSubsystem::GetSkillDisplayName(static_cast<EAedirSkill>(Index))) == Wanted)
				{
					SkillIndex = Index;
					break;
				}
			}
		}
	}

	if (SkillIndex < 0 || SkillIndex >= SkillCount)
	{
		DevToolsReport(FString::Printf(TEXT("Unknown skill %s"), *Tokens[0]));
		return;
	}

	const float Amount = Tokens.IsValidIndex(1) ? FCString::Atof(*Tokens[1]) : DevToolsSkillDefaultAmount;
	Player->Stats->AddSkillExperience(static_cast<EAedirSkill>(SkillIndex), Amount);
	DevToolsReport(FString::Printf(TEXT("%s now %.1f"), *SkillEnum->GetNameStringByIndex(SkillIndex), Player->Stats->GetSkill(static_cast<EAedirSkill>(SkillIndex))));
}

void UAedirDevTools::SetRace(AAedirPlayerCharacter* Player, const FString& Args)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const FAedirRaceDef* Race = Tokens.IsEmpty() ? nullptr : UAedirRaceCatalog::Find(FName(*Tokens[0]));
	if (!Race)
	{
		DevToolsReport(FString::Printf(TEXT("Usage: SetRace <%s>"), *DevToolsRaceIds()));
		return;
	}

	// The derived Exec SetRace(FString) hides the base SetRace(FName), so the base version is called explicitly.
	Player->AAedirCreature::SetRace(Race->Id);
	DevToolsReport(FString::Printf(TEXT("Race set to %s"), *Race->DisplayName.ToString()));
}

void UAedirDevTools::Wound(AAedirPlayerCharacter* Player, const FString& Args)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const FString TypeToken = Tokens.IsEmpty() ? TEXT("Cut") : Tokens[0];

	EAedirDamageType DamageType = EAedirDamageType::Slash;
	if (DevToolsIsToken(TypeToken, TEXT("Bruise")))
	{
		DamageType = EAedirDamageType::Blunt;
	}
	else if (DevToolsIsToken(TypeToken, TEXT("Puncture")))
	{
		DamageType = EAedirDamageType::Pierce;
	}
	else if (!DevToolsIsToken(TypeToken, TEXT("Cut")))
	{
		DevToolsReport(TEXT("Usage: Wound <Bruise|Cut|Puncture> [npc] [bone=upperarm_l] [joules=60] [way=0] [deep] [depth=0..1] [round=0] [up=0]"));
		return;
	}

	FName Bone(TEXT("upperarm_l"));
	float Energy = DevToolsWoundEnergyJoules;
	float WayDegrees = 0.f;
	int32 Level = 1;
	float Depth = -1.f;
	float RoundDegrees = 0.f;
	float UpCm = 0.f;
	// npc: on the nearest other body instead of the player's.
	AAedirCreature* Target = Player;
	for (int32 Index = 1; Index < Tokens.Num(); ++Index)
	{
		FString BoneName = Tokens[Index];
		if (DevToolsIsToken(BoneName, TEXT("npc")))
		{
			AAedirCreature* Nearest = nullptr;
			for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
			{
				if (*It != Player && It->Wounds && (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation())))
				{
					Nearest = *It;
				}
			}
			Target = Nearest ? Nearest : Player;
			continue;
		}
		// round=<degrees>: from which way round the body it lands, 0 the front, 90 the body's left side, -90 its right, 180 the back.
		if (BoneName.StartsWith(TEXT("round=")))
		{
			RoundDegrees = FCString::Atof(*BoneName.RightChop(6));
			continue;
		}
		// up=<cm>: that far above (or below) the bone.
		if (BoneName.StartsWith(TEXT("up=")))
		{
			UpCm = FCString::Atof(*BoneName.RightChop(3));
			continue;
		}
		// joules=<n>: as hard a blow as that, for a deeper or a lighter wound.
		if (BoneName.StartsWith(TEXT("joules=")))
		{
			Energy = FMath::Max(FCString::Atof(*BoneName.RightChop(7)), 1.f);
			continue;
		}
		// way=<degrees>: which way the cut runs, 0 across the body, 90 up it.
		if (BoneName.StartsWith(TEXT("way=")))
		{
			WayDegrees = FCString::Atof(*BoneName.RightChop(4));
			continue;
		}
		// deep: through the muscle to the bone.
		if (BoneName == TEXT("deep"))
		{
			Level = 2;
			continue;
		}
		// depth=<0..1>: as far from the skin to the bone: 0 the skin alone, between into the muscle, 1 to the bone.
		if (BoneName.StartsWith(TEXT("depth=")))
		{
			Depth = FMath::Clamp(FCString::Atof(*BoneName.RightChop(6)), 0.f, 1.f);
			continue;
		}
		if (BoneName.StartsWith(TEXT("bone=")))
		{
			BoneName.RightChopInline(5);
		}

		Bone = FName(*BoneName);
	}

	const USkeletalMeshComponent* BodyMesh = Target->GetMesh();
	if (!BodyMesh || !Target->Wounds || BodyMesh->GetBoneIndex(Bone) == INDEX_NONE)
	{
		DevToolsReport(FString::Printf(TEXT("No bone %s on that body"), *Bone.ToString()));
		return;
	}

	// On the skin in front of the bone, where a blow from the front would have landed, or from round the body that far.
	const FVector Normal = Target->GetActorForwardVector().RotateAngleAxis(-RoundDegrees, Target->GetActorUpVector());
	FVector Location = BodyMesh->GetBoneLocation(Bone) + Target->GetActorUpVector() * UpCm;
	FHitResult Skin;
	if (const_cast<USkeletalMeshComponent*>(BodyMesh)->LineTraceComponent(Skin, Location + Normal * 40.f, Location, FCollisionQueryParams(SCENE_QUERY_STAT(AedirDevWound), false)))
	{
		Location = Skin.ImpactPoint;
	}
	// A bruise needs its place worn first: enough at once to bring it up.
	const float Joules = DamageType == EAedirDamageType::Blunt ? FMath::Max(Energy, Target->Wounds->BluntBruiseJoules + 1.f) : Energy;
	FVector Way = Target->GetActorRightVector().RotateAngleAxis(-WayDegrees, Normal);
	if (Depth >= 0.f)
	{
		// Into the muscle, as an edge as fast as cuts that far (the wound takes the depth from the edge's speed).
		const UAedirWoundComponent* Wounds = Target->Wounds;
		const FVector2D Shares = Wounds->MuscleCutShareMinMax;
		Level = Depth <= 0.f ? 0 : Depth >= 1.f ? 2 : 1;
		const float Fast = FMath::Clamp((Depth - static_cast<float>(Shares.X)) / FMath::Max(static_cast<float>(Shares.Y - Shares.X), 0.01f), 0.f, 1.f);
		Way *= FMath::Lerp(Wounds->EdgeCutLeastSpeed + 1.f, Wounds->MuscleCutLeastSpeed - 1.f, Fast);
	}
	Target->Wounds->SetCutWay(Way, Normal, Level);
	const bool bOpened = Target->Wounds->AddWound(Bone, Location, Normal, DamageType, Joules, 0.f, Normal);
	DevToolsReport(bOpened ? FString::Printf(TEXT("%s wound on %s"), *TypeToken, *Bone.ToString()) : TEXT("The wound was not created"));
}

namespace
{
	// Every shape of every body in the world whose place in its body carries a scale, each reported once into Seen.
	int32 DevToolsFindScaledShapes(UWorld* World, TSet<FString>& Seen)
	{
		int32 Found = 0;
		for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
		{
			UPrimitiveComponent* Component = *It;
			if (!Component || Component->GetWorld() != World || !Component->IsRegistered())
			{
				continue;
			}
			TArray<FBodyInstance*> Bodies;
			if (USkeletalMeshComponent* Skeletal = Cast<USkeletalMeshComponent>(Component))
			{
				Bodies.Append(Skeletal->Bodies);
			}
			else
			{
				Bodies.Add(Component->GetBodyInstance());
			}
			for (FBodyInstance* Body : Bodies)
			{
				FPhysicsActorHandle Handle = Body && Body->IsValidBodyInstance() ? Body->GetPhysicsActor() : nullptr;
				const Chaos::FImplicitObject* Geometry = Handle ? Handle->GetGameThreadAPI().GetGeometry() : nullptr;
				if (!Geometry)
				{
					continue;
				}
				// Another thing's shapes made part of this body at a size other than its own: placed right for now, they come
				// out with a scale the next time this body is resized.
				FPhysicsCommand::ExecuteRead(Handle, [&](const FPhysicsActorHandle& Actor)
				{
					TArray<FPhysicsShapeHandle> Shapes;
					Body->GetAllShapes_AssumesLocked(Shapes);
					for (const FPhysicsShapeHandle& Shape : Shapes)
					{
						const FVector Welded = Body->GetRelativeBodyTransform(Shape).GetScale3D();
						const FBodyInstance* Own = Body->GetOriginalBodyInstance(Shape);
						const UPrimitiveComponent* From = Own ? Own->OwnerComponent.Get() : nullptr;
						const FString Key = FString::Printf(TEXT("%s/%s/%s<-%s/%s"), *GetNameSafe(Component->GetOwner()), *Component->GetName(), Body->GetBodySetup() ? *Body->GetBodySetup()->BoneName.ToString() : TEXT("-"),
							From ? *GetNameSafe(From->GetOwner()) : TEXT("-"), *GetNameSafe(From));
						if (Welded.Equals(FVector::OneVector, 1.e-4) || Seen.Contains(Key))
						{
							continue;
						}
						Seen.Add(Key);
						++Found;
						DevToolsReport(FString::Printf(TEXT("[ScaleCheck] %s: welded at scale %s, comes out scaled when the body is resized"), *Key, *Welded.ToCompactString()));
					}
				});
				Geometry->VisitLeafObjects([&](const Chaos::FImplicitObject* Leaf, const Chaos::FRigidTransform3& Transform, int32, int32, int32 LeafIndex)
				{
					const Chaos::FVec3 Scale = Transform.GetScale3D();
					if (Scale.Equals(Chaos::FVec3(1), 1.e-4))
					{
						return;
					}
					const FString Key = FString::Printf(TEXT("%s/%s/%s/%d"), *GetNameSafe(Component->GetOwner()), *Component->GetName(), Body->GetBodySetup() ? *Body->GetBodySetup()->BoneName.ToString() : TEXT("-"), LeafIndex);
					if (Seen.Contains(Key))
					{
						return;
					}
					Seen.Add(Key);
					++Found;
					const FString Report = FString::Printf(TEXT("[ScaleCheck] %s: shape %d (%s) placed at scale %s, %s, welded %d, simulating %d"), *Key, LeafIndex,
						*Chaos::GetImplicitObjectTypeName(Leaf->GetType()).ToString(), *FVector(Scale).ToCompactString(), *Component->GetCollisionProfileName().ToString(),
						Body->WeldParent ? 1 : 0, Body->IsInstanceSimulatingPhysics() ? 1 : 0);
					DevToolsReport(Report);
				});
			}
		}
		return Found;
	}
}

void UAedirDevTools::ScaleCheck(AAedirPlayerCharacter* Player, const FString& Args)
{
	// ScaleCheck [watch|resize]: the physics shapes placed with a scale in their bodies, once or each second from now on; or
	// resize the player's body in the physics, which brings the scale of what is welded to it into its shapes.
	TSharedRef<TSet<FString>> Seen = MakeShared<TSet<FString>>();
	const int32 Found = DevToolsFindScaledShapes(Player->GetWorld(), *Seen);
	DevToolsReport(FString::Printf(TEXT("[ScaleCheck] %d shapes placed with a scale"), Found));
	if (Args.TrimStartAndEnd().Equals(TEXT("resize"), ESearchCase::IgnoreCase) && Player->GetMesh())
	{
		// Every part of the player's body a little smaller in the physics, as a body that is put on its feet again can be.
		for (FBodyInstance* Body : Player->GetMesh()->Bodies)
		{
			if (Body && Body->IsValidBodyInstance())
			{
				Body->UpdateBodyScale(Body->Scale3D * 0.97);
			}
		}
		const int32 Now = DevToolsFindScaledShapes(Player->GetWorld(), *MakeShared<TSet<FString>>());
		DevToolsReport(FString::Printf(TEXT("[ScaleCheck] resized, %d shapes with a scale before the physics steps"), Now));
	}
	if (Args.TrimStartAndEnd().Equals(TEXT("watch"), ESearchCase::IgnoreCase))
	{
		FTimerHandle Handle;
		Player->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Seen]()
		{
			DevToolsFindScaledShapes(Player->GetWorld(), *Seen);
		}), 1.f, true);
	}
}

void UAedirDevTools::ClutchTest(AAedirPlayerCharacter* Player, const FString& Args)
{
	// ClutchTest <place> [joules=<n>] [nearest|selected]: an open, bleeding cut on that place of the body, to watch a hand go
	// to it and hold it. Places: head, face, ear_l, ear_r, backhead, neck, throat, shoulder_l, shoulder_r, upperarm_l,
	// upperarm_r, forearm_l, forearm_r, hand_l, hand_r, chest, belly, side_l, side_r, back, thigh_l, thigh_r, calf_l, calf_r;
	// and over the arteries: groin_l, groin_r, innerthigh_l, innerthigh_r, knee_l, knee_r (its back), innerarm_l, innerarm_r,
	// wrist_l, wrist_r.
	struct FAedirClutchPlace
	{
		const TCHAR* Name;
		const TCHAR* Bone;
		FVector From;
		// Where along the line from one bone to another it lies, if not at its own bone; and from how far off it is looked for.
		const TCHAR* Start = nullptr;
		const TCHAR* End = nullptr;
		float Share = 0.f;
		float OffCm = 40.f;
	};
	static const FAedirClutchPlace Places[] = {
		{ TEXT("head"), TEXT("head"), FVector(1.0, 0.0, 0.4) },
		{ TEXT("face"), TEXT("head"), FVector(1.0, 0.0, 0.0) },
		{ TEXT("ear_l"), TEXT("head"), FVector(0.0, -1.0, 0.0) },
		{ TEXT("ear_r"), TEXT("head"), FVector(0.0, 1.0, 0.0) },
		{ TEXT("backhead"), TEXT("head"), FVector(-1.0, 0.0, 0.2) },
		{ TEXT("neck"), TEXT("neck_01"), FVector(0.35, 1.0, 0.0), TEXT("neck_01"), TEXT("head"), 0.6f, 15.f },
		{ TEXT("throat"), TEXT("neck_01"), FVector(1.0, 0.0, 0.0) },
		{ TEXT("shoulder_l"), TEXT("clavicle_l"), FVector(0.0, -0.5, 1.0) },
		{ TEXT("shoulder_r"), TEXT("clavicle_r"), FVector(0.0, 0.5, 1.0) },
		{ TEXT("upperarm_l"), TEXT("upperarm_l"), FVector(0.0, -1.0, 0.0) },
		{ TEXT("upperarm_r"), TEXT("upperarm_r"), FVector(0.0, 1.0, 0.0) },
		{ TEXT("forearm_l"), TEXT("lowerarm_l"), FVector(0.0, -1.0, 0.3) },
		{ TEXT("forearm_r"), TEXT("lowerarm_r"), FVector(0.0, 1.0, 0.3) },
		{ TEXT("hand_l"), TEXT("hand_l"), FVector(0.0, -1.0, 0.5) },
		{ TEXT("hand_r"), TEXT("hand_r"), FVector(0.0, 1.0, 0.5) },
		{ TEXT("chest"), TEXT("spine_04"), FVector(1.0, 0.0, 0.0) },
		{ TEXT("belly"), TEXT("spine_02"), FVector(1.0, 0.0, 0.0) },
		{ TEXT("side_l"), TEXT("spine_02"), FVector(0.0, -1.0, 0.0) },
		{ TEXT("side_r"), TEXT("spine_02"), FVector(0.0, 1.0, 0.0) },
		{ TEXT("back"), TEXT("spine_03"), FVector(-1.0, 0.0, 0.0) },
		{ TEXT("thigh_l"), TEXT("thigh_l"), FVector(1.0, -0.3, 0.0) },
		{ TEXT("thigh_r"), TEXT("thigh_r"), FVector(1.0, 0.3, 0.0) },
		{ TEXT("calf_l"), TEXT("calf_l"), FVector(1.0, -0.3, 0.0) },
		{ TEXT("calf_r"), TEXT("calf_r"), FVector(1.0, 0.3, 0.0) },
		{ TEXT("groin_l"), TEXT("pelvis"), FVector(1.0, 0.0, 0.0), TEXT("thigh_l"), TEXT("calf_l"), 0.f },
		{ TEXT("groin_r"), TEXT("pelvis"), FVector(1.0, 0.0, 0.0), TEXT("thigh_r"), TEXT("calf_r"), 0.f },
		{ TEXT("innerthigh_l"), TEXT("thigh_l"), FVector(1.0, 0.6, 0.0), TEXT("thigh_l"), TEXT("calf_l"), 0.4f, 14.f },
		{ TEXT("innerthigh_r"), TEXT("thigh_r"), FVector(1.0, -0.6, 0.0), TEXT("thigh_r"), TEXT("calf_r"), 0.4f, 14.f },
		{ TEXT("knee_l"), TEXT("calf_l"), FVector(-1.0, 0.0, 0.0), TEXT("calf_l"), TEXT("foot_l"), 0.03f },
		{ TEXT("knee_r"), TEXT("calf_r"), FVector(-1.0, 0.0, 0.0), TEXT("calf_r"), TEXT("foot_r"), 0.03f },
		{ TEXT("innerarm_l"), TEXT("upperarm_l"), FVector(0.8, 1.0, 0.0), TEXT("upperarm_l"), TEXT("lowerarm_l"), 0.6f, 9.f },
		{ TEXT("innerarm_r"), TEXT("upperarm_r"), FVector(0.8, -1.0, 0.0), TEXT("upperarm_r"), TEXT("lowerarm_r"), 0.6f, 9.f },
		{ TEXT("wrist_l"), TEXT("lowerarm_l"), FVector(0.6, 1.0, 0.0), TEXT("lowerarm_l"), TEXT("hand_l"), 0.88f, 9.f },
		{ TEXT("wrist_r"), TEXT("lowerarm_r"), FVector(0.6, -1.0, 0.0), TEXT("lowerarm_r"), TEXT("hand_r"), 0.88f, 9.f },
	};
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const FAedirClutchPlace* Place = nullptr;
	float Joules = 90.f;
	// With speed=<cm/s> the cut goes as deep as an edge coming that fast takes it; without, through the skin alone.
	float Speed = 0.f;
	AAedirCreature* Target = Player;
	for (const FString& Token : Tokens)
	{
		if (Token.StartsWith(TEXT("joules=")))
		{
			Joules = FMath::Max(FCString::Atof(*Token.RightChop(7)), 1.f);
			continue;
		}
		if (Token.StartsWith(TEXT("speed=")))
		{
			Speed = FMath::Max(FCString::Atof(*Token.RightChop(6)), 0.f);
			continue;
		}
		if (DevToolsIsToken(Token, TEXT("selected")))
		{
			Target = Cast<AAedirCreature>(Player->GetConsoleSelection());
			continue;
		}
		if (DevToolsIsToken(Token, TEXT("nearest")))
		{
			Target = nullptr;
			for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
			{
				if (*It != Player && !(It->Stats && It->Stats->IsDead()) && (!Target || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Target->GetActorLocation(), Player->GetActorLocation())))
				{
					Target = *It;
				}
			}
			continue;
		}
		for (const FAedirClutchPlace& Each : Places)
		{
			if (Token.Equals(Each.Name, ESearchCase::IgnoreCase))
			{
				Place = &Each;
			}
		}
	}
	if (!Place)
	{
		FString Names;
		for (const FAedirClutchPlace& Each : Places)
		{
			Names += FString(Each.Name) + TEXT(" ");
		}
		DevToolsReport(FString::Printf(TEXT("Usage: ClutchTest <place> [joules=90] [nearest|selected]. Places: %s"), *Names));
		return;
	}
	USkeletalMeshComponent* BodyMesh = Target ? Target->GetMesh() : nullptr;
	const FName Bone(Place->Bone);
	if (!BodyMesh || !Target->Wounds || BodyMesh->GetBoneIndex(Bone) == INDEX_NONE)
	{
		DevToolsReport(FString::Printf(TEXT("No body with a bone %s to wound"), Place->Bone));
		return;
	}
	// On the skin of that side of the bone, found by a line in from outside the body.
	const FVector Normal = Target->GetActorTransform().TransformVectorNoScale(Place->From.GetSafeNormal());
	FVector Location = Place->Start ? FMath::Lerp(BodyMesh->GetBoneLocation(Place->Start), BodyMesh->GetBoneLocation(Place->End), Place->Share) : BodyMesh->GetBoneLocation(Bone);
	FHitResult Skin;
	if (BodyMesh->LineTraceComponent(Skin, Location + Normal * Place->OffCm, Location, FCollisionQueryParams(SCENE_QUERY_STAT(AedirDevClutch), false)))
	{
		Location = Skin.ImpactPoint;
	}
	if (Speed > 0.f)
	{
		Target->Wounds->SetCutWay(FVector::CrossProduct(Normal, FVector::UpVector).GetSafeNormal() * Speed, FVector::UpVector, Target->Wounds->GetCutLevel(Speed));
	}
	const bool bOpened = Target->Wounds->AddWound(Bone, Location, Normal, EAedirDamageType::Slash, Joules, 0.f, Normal, Speed > 0.f ? Speed : -1.f);
	const int32 Count = Target->Wounds->ActiveWounds.Num();
	const float Severity = bOpened && Count > 0 ? Target->Wounds->ActiveWounds.Last().GetSeverity() : 0.f;
	DevToolsReport(bOpened ? FString::Printf(TEXT("A bleeding cut on %s's %s (%s), severity %.2f: watch a hand go to it (aedir.ClutchWatch 1 logs it)"), *Target->GetName(), Place->Name, Place->Bone, Severity)
		: FString::Printf(TEXT("No wound opened on %s's %s"), *Target->GetName(), Place->Name));
}

void UAedirDevTools::BloodTest(AAedirPlayerCharacter* Player, const FString& Args)
{
	UWorld* World = Player->GetWorld();
	UAedirBloodSubsystem* Blood = World ? World->GetSubsystem<UAedirBloodSubsystem>() : nullptr;
	if (!Blood)
	{
		DevToolsReport(TEXT("No blood subsystem in this world"));
		return;
	}

	// BloodTest [speed share] [severity]: a share given is kept for the sprays after it too, to try how far the drops go.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	if (Tokens.IsValidIndex(0))
	{
		Blood->SpraySpeedShare = FMath::Clamp(FCString::Atof(*Tokens[0]), 0.05f, 1.f);
	}
	const FVector Forward = Player->GetActorForwardVector();
	const FVector Location = Player->GetActorLocation() + Forward * 60.f + FVector(0.f, 0.f, 40.f);
	const float Severity = Tokens.IsValidIndex(1) ? FMath::Clamp(FCString::Atof(*Tokens[1]), 0.f, 1.f) : 0.9f;
	Blood->SpawnSpray(Location, Forward, Severity, EAedirWoundType::Cut, Forward);
	// Where it was asked for, and which way, to see the spray against: only with aedir.BloodLog, so shots of the blood stay clean.
	static const IConsoleVariable* BloodLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.BloodLog"));
	if (BloodLog && BloodLog->GetInt() != 0)
	{
		DrawDebugSphere(World, Location, 1.5f, 8, FColor::Green, false, 6.f);
		DrawDebugLine(World, Location, Location + Forward * 30.f, FColor::Cyan, false, 6.f, 0, 0.5f);
	}
	DevToolsReport(FString::Printf(TEXT("Blood spray spawned in front of the player at %s, at %.2f of the full speed"), *Location.ToCompactString(), Blood->SpraySpeedShare));
}

void UAedirDevTools::DebugBody(AAedirPlayerCharacter* Player, const FString& Args)
{
	const bool bEnabled = !Player->IsDebugBodyEnabled();
	Player->SetDebugBodyEnabled(bEnabled);
	DevToolsReport(bEnabled ? TEXT("Body debug drawing on") : TEXT("Body debug drawing off"));
}

void UAedirDevTools::Help(AAedirPlayerCharacter* Player, const FString& Args)
{
	DevToolsReport(TEXT("Dev commands:"));
	DevToolsReport(TEXT("  SpawnItem <Id> [hold]: spawn a catalog item in front, or hold it in the right hand"));
	DevToolsReport(TEXT("  ListItems: print the catalog ids"));
	DevToolsReport(TEXT("  SpawnEnemy <count 1-6> <armed 0|1>: bandits facing the player; SpawnArmedEnemy [count] [weapon]: armed ones, with that catalog weapon or random ones"));
	DevToolsReport(TEXT("  AI [0|1]: the others wait where they are (0) or move and fight (1); toggles without a value"));
	DevToolsReport(TEXT("  Freeze: hold the body or thing clicked in the console still where it is; again to let it go"));
	DevToolsReport(TEXT("  Sparks [strength 0-1] [bursts] [every s]: steel sparks an arm's length ahead, again and again"));
	DevToolsReport(TEXT("  SetHealth <value>, SetBlood <value>: of the one clicked in the console, or else the player's"));
	DevToolsReport(TEXT("  PhysicsRate [hz]: steps of the physics a second (30 to 480); with no number, the rate now"));
	DevToolsReport(TEXT("  KillAll: lethal damage to every other creature"));
	DevToolsReport(TEXT("  SetWeatherType <Sunny|ExtraSunny|Cloudy|Rainy|Stormy|Thunderstorm|Snowy>"));
	DevToolsReport(TEXT("  Heal: the selected creature (else you): refill health, mana, stamina, hunger and thirst, close wounds, mend bones, put cut-off limbs back"));
	DevToolsReport(TEXT("  Hurt <amount>: damage through the stats component"));
	DevToolsReport(TEXT("  God: toggle invulnerability"));
	DevToolsReport(TEXT("  GiveSkill <SkillName or index> <amount>"));
	DevToolsReport(TEXT("  ChooseRace <Human|Elf|DarkElf|Dwarf>: change the player's race and starting stats"));
	DevToolsReport(TEXT("  CharacterCreation: open the race picker (console command on the player)"));
	DevToolsReport(TEXT("  Wound <Bruise|Cut|Puncture> [bone=upperarm_l]"));
	DevToolsReport(TEXT("  ClutchTest <head|face|ear_l|ear_r|backhead|neck|throat|shoulder_l|...|thigh_r|calf_r> [joules=90] [nearest|selected]"));
	DevToolsReport(TEXT("  ScaleCheck [watch]: list physics shapes placed with a scale in their bodies (the physics' scale complaints); watch keeps checking each second"));
	DevToolsReport(TEXT("  BloodTest: blood spray in front of the player"));
	DevToolsReport(TEXT("  DebugBody: toggle centre of mass, support margin and hand drawing"));
	DevToolsReport(TEXT("  SetStat <Strength|Athletism|Health|Blood|Stamina|Mana> <value>: change a stat to see how the body reacts"));
	DevToolsReport(TEXT("  Stats: print the player's stats"));
	DevToolsReport(TEXT("  Push <strength 0-1>: shove the player's balance forward, 1 is a knockdown push"));
	DevToolsReport(TEXT("  Lean <cm/s2> [forward|back|left|right] [seconds]: draw the player's trunk steadily over, no blow"));
	DevToolsReport(TEXT("  Knockdown [me|nearest|all|selected] [forward|back|left|right]: throw bodies off their feet, the clicked one or else the player by default"));
	DevToolsReport(TEXT("  FallTest <height cm>: lift the player and let them fall"));
	DevToolsReport(TEXT("  GaitInfo <seconds> [interval]: log foot heights, foot positions and reach to the output log"));
	DevToolsReport(TEXT("  ReachTest <delay>, CrouchTest, AutoMove <forward> <right> [run], ShotCam <yaw> [dist] [height]|sky <sun|moon0|moon1> [fov]|off, PlaceItem <Id> <forward> <right>"));
	DevToolsReport(TEXT("  DevHelp: this list"));
}

void UAedirDevTools::SetStat(AAedirPlayerCharacter* Player, const FString& Args)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	UAedirStatsComponent* Stats = Player->Stats.Get();
	if (Tokens.Num() < 2 || !Stats)
	{
		DevToolsReport(TEXT("Usage: SetStat <Strength|Athletism|Health|Blood|Stamina|Hunger|Thirst|Mana> <value>"));
		return;
	}

	const float Value = FCString::Atof(*Tokens[1]);
	if (DevToolsIsToken(Tokens[0], TEXT("Strength")))
	{
		Stats->SetStrength(Value);
	}
	else if (DevToolsIsToken(Tokens[0], TEXT("Athletism")))
	{
		Stats->SetAthletism(Value);
	}
	else if (DevToolsIsToken(Tokens[0], TEXT("Health")))
	{
		const float Delta = Value - Stats->GetHealth();
		if (Delta > 0.f)
		{
			Stats->Heal(Delta);
		}
		else
		{
			Stats->ApplyDamage(-Delta);
		}
	}
	else if (DevToolsIsToken(Tokens[0], TEXT("Blood")))
	{
		Stats->SetBlood(Value);
	}
	else if (DevToolsIsToken(Tokens[0], TEXT("Stamina")))
	{
		const float Delta = Stats->GetStamina() - Value;
		if (Delta > 0.f)
		{
			Stats->ConsumeStamina(Delta);
		}
	}
	else if (DevToolsIsToken(Tokens[0], TEXT("Hunger")))
	{
		Stats->SetNeeds(Value, Stats->GetThirst());
	}
	else if (DevToolsIsToken(Tokens[0], TEXT("Thirst")))
	{
		Stats->SetNeeds(Stats->GetHunger(), Value);
	}
	else if (DevToolsIsToken(Tokens[0], TEXT("Mana")))
	{
		DevToolsReport(TEXT("Mana can only be refilled with Heal."));
		return;
	}
	else
	{
		DevToolsReport(FString::Printf(TEXT("Unknown stat %s"), *Tokens[0]));
		return;
	}

	PrintStats(Player, FString());
}

void UAedirDevTools::PrintStats(AAedirPlayerCharacter* Player, const FString& Args)
{
	const UAedirStatsComponent* Stats = Player->Stats.Get();
	if (!Stats)
	{
		return;
	}

	DevToolsReport(FString::Printf(TEXT("Strength %.0f  Athletism %.0f  Health %.0f/%.0f  Blood %.0f of %.0f  Stamina %.0f/%.0f  Magicka %.0f/%.0f"),
		Stats->Strength, Stats->Athletism, Stats->GetHealth(), Stats->GetMaxHealth(), Stats->GetBlood(), Stats->BloodCapacity, Stats->GetStamina(), Stats->GetMaxStamina(), Stats->GetMana(), Stats->GetMaxMana()));
}

void UAedirDevTools::Push(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Push [strength 0-1] [forward|back|left|right] [cm/s]: a shove at the trunk the way given (forward by default), as hard as
	// the strength costs the balance; the trunk and the hips are set going at the speed given (by default 220 cm/s at full
	// strength), so the weight is really moved off the feet and the body has to catch it, as after a shove.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Strength = Tokens.IsValidIndex(0) ? FMath::Clamp(FCString::Atof(*Tokens[0]), 0.f, 1.f) : 0.5f;
	const FString Way = Tokens.IsValidIndex(1) ? Tokens[1].ToLower() : FString(TEXT("forward"));
	const float Speed = Tokens.IsValidIndex(2) ? FMath::Max(FCString::Atof(*Tokens[2]), 0.f) : 220.f * Strength;
	const FVector Forward = Player->GetActorForwardVector();
	const FVector Right = Player->GetActorRightVector();
	const FVector Direction = Way == TEXT("back") ? -Forward : Way == TEXT("left") ? -Right : Way == TEXT("right") ? Right : Forward;
	USkeletalMeshComponent* Mesh = Player->GetMesh();
	int32 Moved = 0;
	for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"), TEXT("neck_01"), TEXT("head") })
	{
		FBodyInstance* Body = Mesh ? Mesh->GetBodyInstance(FName(Bone)) : nullptr;
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			Body->AddImpulse(Direction * Speed, true);
			++Moved;
		}
	}
	if (Player->Balance)
	{
		Player->Balance->ApplyBalanceImpact(Direction, Strength);
		DevToolsReport(FString::Printf(TEXT("Pushed %s with %.2f, the trunk set going at %.0f cm/s (%d bodies). Balance %.2f"), *Way, Strength, Speed, Moved, Player->Balance->GetBalance()));
	}
}

void UAedirDevTools::SetHealthOrBlood(AAedirPlayerCharacter* Player, const FString& Args, bool bBlood)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	AAedirCreature* Target = Cast<AAedirCreature>(Player->GetConsoleSelection());
	if (!Target)
	{
		Target = Player;
	}
	UAedirStatsComponent* Stats = Target->Stats;
	if (Tokens.IsEmpty() || !Stats)
	{
		DevToolsReport(bBlood ? TEXT("Usage: SetBlood <value>: the blood of the one clicked in the console, or else the player's") : TEXT("Usage: SetHealth <value>: the health of the one clicked in the console, or else the player's"));
		return;
	}
	const float Value = FCString::Atof(*Tokens[0]);
	// Set as a dev sets it: through the god mode and the floors a blow is kept to.
	const bool bWasGod = Stats->bInvulnerable;
	Stats->bInvulnerable = false;
	if (bBlood)
	{
		Stats->SetBlood(FMath::Clamp(Value, 0.f, Stats->BloodCapacity));
	}
	else
	{
		const float Delta = FMath::Clamp(Value, 0.f, Stats->GetMaxHealth()) - Stats->GetHealth();
		if (Delta > 0.f)
		{
			Stats->Heal(Delta);
		}
		else if (Delta < 0.f)
		{
			Stats->ApplyDamage(-Delta, EAedirHarm::Life);
		}
	}
	Stats->bInvulnerable = bWasGod;
	DevToolsReport(FString::Printf(TEXT("%s: health %.0f/%.0f, blood %.0f of %.0f"), *Target->GetName(), Stats->GetHealth(), Stats->GetMaxHealth(), Stats->GetBlood(), Stats->BloodCapacity));
}

void UAedirDevTools::ToggleAI(AAedirPlayerCharacter* Player, const FString& Args)
{
	IConsoleVariable* Still = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.NpcStill"));
	if (!Still)
	{
		return;
	}
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const bool bOn = Tokens.IsEmpty() ? Still->GetInt() != 0 : FCString::Atoi(*Tokens[0]) != 0;
	Still->Set(bOn ? 0 : 1, ECVF_SetByConsole);
	// Stopped, each one stands where it is now.
	if (!bOn)
	{
		for (TActorIterator<AAedirNpc> It(Player->GetWorld()); It; ++It)
		{
			if (UCharacterMovementComponent* Movement = It->GetCharacterMovement())
			{
				Movement->StopMovementImmediately();
			}
		}
	}
	DevToolsReport(bOn ? TEXT("AI on: the others move and fight again") : TEXT("AI off: the others wait where they are"));
}

namespace
{
	// What Freeze holds still: each body's gravity as it was, or a thing's physics, to give back when let go.
	struct FAedirFrozen
	{
		TArray<bool> Gravity;
		bool bSimulated = false;
		float Dilation = 1.f;
	};
	TMap<TWeakObjectPtr<AActor>, FAedirFrozen> AedirFrozen;
}

void UAedirDevTools::Freeze(AAedirPlayerCharacter* Player, const FString& Args)
{
	AActor* Target = Player->GetConsoleSelection();
	if (!Target)
	{
		DevToolsReport(TEXT("Freeze: click a body or a thing in the console first; Freeze again lets it go"));
		return;
	}
	AedirFrozen.Remove(TWeakObjectPtr<AActor>());
	AAedirCreature* Body = Cast<AAedirCreature>(Target);
	USkeletalMeshComponent* Mesh = Body ? Body->GetMesh() : nullptr;
	UPrimitiveComponent* Thing = Body ? nullptr : Cast<UPrimitiveComponent>(Target->GetRootComponent());
	if (FAedirFrozen* Was = AedirFrozen.Find(Target))
	{
		// Let go: it goes on from just as it is.
		Target->CustomTimeDilation = Was->Dilation;
		if (Mesh)
		{
			for (int32 Index = 0; Index < Mesh->Bodies.Num() && Index < Was->Gravity.Num(); ++Index)
			{
				if (FBodyInstance* Part = Mesh->Bodies[Index])
				{
					Part->SetEnableGravity(Was->Gravity[Index]);
				}
			}
			Mesh->bPauseAnims = false;
		}
		else if (Thing && Was->bSimulated)
		{
			Thing->SetSimulatePhysics(true);
		}
		if (UCharacterMovementComponent* Movement = Body ? Body->GetCharacterMovement() : nullptr)
		{
			Movement->SetComponentTickEnabled(true);
		}
		AedirFrozen.Remove(Target);
		DevToolsReport(FString::Printf(TEXT("Freeze: %s let go"), *Target->GetName()));
		return;
	}
	FAedirFrozen& Frozen = AedirFrozen.Add(Target);
	Frozen.Dilation = Target->CustomTimeDilation;
	if (Mesh)
	{
		// Its own time stops, so nothing of it moves the body on (the muscles hold the pose they last had), and its parts are
		// stopped where they are and kept from falling.
		Target->CustomTimeDilation = 0.f;
		Mesh->bPauseAnims = true;
		for (FBodyInstance* Part : Mesh->Bodies)
		{
			Frozen.Gravity.Add(Part ? Part->bEnableGravity : true);
			if (Part && Part->IsInstanceSimulatingPhysics())
			{
				Part->SetEnableGravity(false);
				Part->SetLinearVelocity(FVector::ZeroVector, false);
				Part->SetAngularVelocityInRadians(FVector::ZeroVector, false);
			}
		}
		if (UCharacterMovementComponent* Movement = Body->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
			Movement->SetComponentTickEnabled(false);
		}
	}
	else if (Thing)
	{
		Frozen.bSimulated = Thing->IsSimulatingPhysics();
		Thing->SetSimulatePhysics(false);
		Target->CustomTimeDilation = 0.f;
	}
	DevToolsReport(FString::Printf(TEXT("Freeze: %s held where it is; Freeze again lets it go"), *Target->GetName()));
}

void UAedirDevTools::Sparks(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Sparks [strength] [bursts] [every seconds]: steel struck an arm's length ahead of the player at chest height, as many
	// times as asked, wherever the player then stands and faces, so they can be watched from the player's own view.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Strength = Tokens.IsEmpty() ? 1.f : FMath::Clamp(FCString::Atof(*Tokens[0]), 0.f, 1.f);
	const int32 Bursts = Tokens.IsValidIndex(1) ? FMath::Clamp(FCString::Atoi(*Tokens[1]), 1, 200) : 1;
	const float Every = Tokens.IsValidIndex(2) ? FMath::Clamp(FCString::Atof(*Tokens[2]), 0.05f, 10.f) : 0.5f;
	const auto Strike = [Player, Strength]()
	{
		const FVector Ahead = Player->GetActorForwardVector();
		AAedirSparkFlash::Spawn(Player->GetWorld(), Player->GetActorLocation() + Ahead * 70.f + FVector(0.f, 0.f, 50.f), -Ahead, Strength);
	};
	Strike();
	if (Bursts > 1)
	{
		TSharedRef<int32> Left = MakeShared<int32>(Bursts - 1);
		TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
		Player->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Strike, Left, Handle]()
		{
			Strike();
			if (--(*Left) <= 0)
			{
				Player->GetWorldTimerManager().ClearTimer(*Handle);
			}
		}), Every, true);
	}
	DevToolsReport(FString::Printf(TEXT("Sparks at strength %.2f, %d bursts %.2f s apart"), Strength, Bursts, Every));
}

void UAedirDevTools::Knockdown(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Knockdown [me|nearest|all|selected] [forward|back|left|right]: throws a body off its feet the way given; by default the
	// one selected in the console (clicked on), or else the player's own.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	AAedirCreature* Selected = Cast<AAedirCreature>(Player->GetConsoleSelection());
	FString Who = Selected ? TEXT("selected") : TEXT("me");
	FString Way = TEXT("forward");
	for (const FString& Token : Tokens)
	{
		const FString Word = Token.ToLower();
		if (Word == TEXT("me") || Word == TEXT("nearest") || Word == TEXT("all") || (Word == TEXT("selected") && Selected))
		{
			Who = Word;
		}
		else if (Word == TEXT("forward") || Word == TEXT("back") || Word == TEXT("left") || Word == TEXT("right"))
		{
			Way = Word;
		}
		else
		{
			DevToolsReport(TEXT("Usage: Knockdown [me|nearest|all|selected] [forward|back|left|right] (selected needs something clicked)"));
			return;
		}
	}
	TArray<AAedirCreature*> Bodies;
	if (Who == TEXT("me"))
	{
		Bodies.Add(Player);
	}
	else if (Who == TEXT("selected"))
	{
		Bodies.Add(Selected);
	}
	else
	{
		AAedirCreature* Nearest = nullptr;
		for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
		{
			if (*It == Player || !It->Balance || (It->Stats && It->Stats->IsDead()))
			{
				continue;
			}
			if (Who == TEXT("all"))
			{
				Bodies.Add(*It);
			}
			else if (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation()))
			{
				Nearest = *It;
			}
		}
		if (Nearest)
		{
			Bodies.Add(Nearest);
		}
	}
	for (AAedirCreature* Body : Bodies)
	{
		if (!Body || !Body->Balance)
		{
			continue;
		}
		const FVector Toward = Way == TEXT("back") ? -Body->GetActorForwardVector() : Way == TEXT("left") ? -Body->GetActorRightVector() : Way == TEXT("right") ? Body->GetActorRightVector() : Body->GetActorForwardVector();
		Body->Balance->ApplyBalanceImpact(Toward, 2.f);
	}
	DevToolsReport(FString::Printf(TEXT("Knocked down %d %s (%s)"), Bodies.Num(), *Way, Bodies.Num() == 1 && Bodies[0] ? *Bodies[0]->GetName() : *Who));
}

void UAedirDevTools::GaitInfo(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Logs what the body really does for a number of seconds: heights of the foot bones above the floor, how far each ankle is
	// in front of the hip, and how far the right hand is from what it reaches for.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Seconds = Tokens.IsValidIndex(0) ? FMath::Clamp(FCString::Atof(*Tokens[0]), 0.1f, 60.f) : 5.f;
	const float Interval = Tokens.IsValidIndex(1) ? FMath::Clamp(FCString::Atof(*Tokens[1]), 0.02f, 5.f) : 0.5f;
	TSharedRef<float> Elapsed = MakeShared<float>(0.f);
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	Player->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Elapsed, Handle, Seconds, Interval]()
	{
		const FAedirGaitState& State = Player->Gait->GetGaitState();
		const USkeletalMeshComponent* Mesh = Player->GetMesh();
		const FVector ActorLocation = Player->GetActorLocation();
		const FVector Forward = Player->GetActorForwardVector().GetSafeNormal2D();
		const float FloorZ = static_cast<float>(ActorLocation.Z) - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 2.15f;

		// Height above the real ground under the bone.
		const auto Height = [&](const TCHAR* Bone)
		{
			const FVector BoneWorld = Mesh->GetBoneLocation(FName(Bone));
			FHitResult Hit;
			const FCollisionQueryParams Params(FName(TEXT("AedirGaitInfo")), false, Player);
			const bool bHit = Player->GetWorld()->LineTraceSingleByChannel(Hit, BoneWorld + FVector(0.f, 0.f, 80.f), BoneWorld - FVector(0.f, 0.f, 150.f), ECC_Visibility, Params);
			return static_cast<float>(BoneWorld.Z) - (bHit ? static_cast<float>(Hit.ImpactPoint.Z) : FloorZ);
		};
		const auto Ahead = [&](const TCHAR* Bone) { return static_cast<float>(FVector::DotProduct(Mesh->GetBoneLocation(FName(Bone)) - ActorLocation, Forward)); };

		float HandToItem = -1.f;
		const UAedirInteractionComponent* Interaction = Player->Interaction.Get();
		FVector ReachTarget;
		float ReachAlpha = 0.f;
		if (Interaction && Interaction->GetReachPose(EAedirHand::Right, ReachTarget, ReachAlpha))
		{
			HandToItem = static_cast<float>(FVector::Dist(Mesh->GetBoneLocation(FName(TEXT("hand_r"))), ReachTarget));
		}

		UE_LOG(LogAedir, Display, TEXT("[GaitInfo] t=%.2f speed=%.0f air=%d crouch=%d bal=%.2f margin=%.1f step=%d lift %.2f %.2f ankleZ %.1f %.1f ballZ %.1f %.1f ahead %.1f %.1f hip=%.1f spine=%.1f lower=%.1f lean=%.1f hipFwd=%.1f handToItem=%.1f held=%d/%d"),
			*Elapsed, Player->GetVelocity().Size2D(), Player->GetCharacterMovement()->IsFalling() ? 1 : 0, Player->bIsCrouched ? 1 : 0,
			Player->Balance ? Player->Balance->GetBalance() : -1.f, Player->Balance ? Player->Balance->GetSupportMargin() : 0.f,
			State.bStepping ? 1 : 0, State.LeftFootLift, State.RightFootLift,
			Height(TEXT("foot_l")), Height(TEXT("foot_r")), Height(TEXT("ball_l")), Height(TEXT("ball_r")), Ahead(TEXT("foot_l")), Ahead(TEXT("foot_r")),
			State.HipOffsetZ, State.SpineLeanPitch,
			Interaction ? Interaction->GetPelvisLowerZ() : 0.f, Interaction ? Interaction->GetReachLeanDegrees() : 0.f, Interaction ? Interaction->GetReachHipForward() : 0.f,
			HandToItem, Interaction && Interaction->GetHeldItem(EAedirHand::Left) ? 1 : 0, Interaction && Interaction->GetHeldItem(EAedirHand::Right) ? 1 : 0);
		// How the trunk really stands over the hips: forward lean of the line from the pelvis to the neck, in degrees, and where
		// the pelvis and the chest are ahead of the capsule, against what the pose asks.
		const FVector Trunk = Mesh->GetBoneLocation(FName(TEXT("neck_01"))) - Mesh->GetBoneLocation(FName(TEXT("pelvis")));
		const float TrunkLean = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(Trunk, Forward)), static_cast<float>(Trunk.Z)));
		UE_LOG(LogAedir, Display, TEXT("[GaitInfo]   trunkLean=%.1f pelvisAhead=%.1f chestAhead=%.1f pelvisZ=%.1f | pose pelvisPitch=%.1f spinePitch=%.1f hipZ=%.1f pelvisRoll=%.1f spineRoll=%.1f hipSide=%.1f"),
			TrunkLean, Ahead(TEXT("pelvis")), Ahead(TEXT("spine_05")), Height(TEXT("pelvis")),
			State.PelvisRotation.Pitch, State.SpineLeanPitch, State.HipOffsetZ, State.PelvisRollDegrees, State.SpineLeanRoll, State.HipLateralOffset);
		// How far apart the feet stand across the body.
		UE_LOG(LogAedir, Display, TEXT("[GaitInfo]   feetApart=%.1f across"), FMath::Abs(FVector::DotProduct(Mesh->GetBoneLocation(TEXT("foot_l")) - Mesh->GetBoneLocation(TEXT("foot_r")), Player->GetActorRightVector())));
		// Where the balls of the feet are in the world, to tell a foot standing on the ground from one sliding over it.
		const FVector BallL = Mesh->GetBoneLocation(TEXT("ball_l"));
		const FVector BallR = Mesh->GetBoneLocation(TEXT("ball_r"));
		UE_LOG(LogAedir, Display, TEXT("[GaitInfo]   ballW %.1f %.1f %.1f %.1f"), BallL.X, BallL.Y, BallR.X, BallR.Y);
		// The hips against the capsule: where they are, and where the pose holds them.
		if (const UAedirBodyControlComponent* Body = Player->FindComponentByClass<UAedirBodyControlComponent>(); Body && Body->IsReady())
		{
			UE_LOG(LogAedir, Display, TEXT("[GaitInfo]   hipRel=%.1f poseRel=%.1f capZ=%.1f"), Mesh->GetBoneLocation(FName(TEXT("pelvis"))).Z - ActorLocation.Z,
				Body->GetPoseLocation(TEXT("pelvis")).Z - ActorLocation.Z, ActorLocation.Z);
		}

		*Elapsed += Interval;
		if (*Elapsed >= Seconds)
		{
			Player->GetWorldTimerManager().ClearTimer(*Handle);
		}
	}), Interval, true);
}

void UAedirDevTools::AutoMove(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Walks the body with fixed input, so the gait can be measured and filmed without a keyboard.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Forward = Tokens.IsValidIndex(0) ? FCString::Atof(*Tokens[0]) : 0.f;
	const float Right = Tokens.IsValidIndex(1) ? FCString::Atof(*Tokens[1]) : 0.f;
	const bool bRun = Tokens.IsValidIndex(2) && FCString::Atoi(*Tokens[2]) != 0;
	const float TurnDegrees = Tokens.IsValidIndex(3) ? FCString::Atof(*Tokens[3]) : 0.f;
	if (AController* Controller = Player->GetController(); Controller && !FMath::IsNearlyZero(TurnDegrees))
	{
		Controller->SetControlRotation(Controller->GetControlRotation() + FRotator(0.f, TurnDegrees, 0.f));
	}
	Player->SetDevAutoMove(FVector2D(Right, Forward));
	Player->SetWantsToRun(bRun);
	DevToolsReport(FString::Printf(TEXT("AutoMove forward %.1f right %.1f run %d mode=%d maxSpeed=%.0f pause=%d"), Forward, Right, bRun ? 1 : 0, static_cast<int32>(Player->GetCharacterMovement()->MovementMode), Player->GetCharacterMovement()->GetMaxSpeed(), Player->GetWorld()->IsPaused() ? 1 : 0));
}

void UAedirDevTools::ShotCam(AAedirPlayerCharacter* Player, const FString& Args)
{
	// A camera fixed to the body at a yaw angle around it: 90 looks from the right side, 180 from the front. "ShotCam off" gives the view back.
	APlayerController* Controller = Cast<APlayerController>(Player->GetController());
	if (!Controller)
	{
		return;
	}

	const TArray<FString> Tokens = DevToolsTokens(Args);
	if (Tokens.IsValidIndex(0) && DevToolsIsToken(Tokens[0], TEXT("off")))
	{
		Controller->SetViewTarget(Player);
		return;
	}
	// ShotCam sky <sun|moon0|moon1> [fov]: a camera at the head looking straight at the sun or a moon, narrow to see its disc.
	if (Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[0], TEXT("sky")))
	{
		AAedirWeatherManager* Weather = nullptr;
		for (TActorIterator<AAedirWeatherManager> It(Player->GetWorld()); It; ++It)
		{
			Weather = *It;
			break;
		}
		if (!Weather)
		{
			DevToolsReport(TEXT("ShotCam sky: no weather manager"));
			return;
		}
		const FAedirSkyState& Sky = Weather->GetSkyState();
		const bool bSun = DevToolsIsToken(Tokens[1], TEXT("sun"));
		const int32 MoonIndex = DevToolsIsToken(Tokens[1], TEXT("moon1")) ? 1 : 0;
		const FVector Direction = bSun ? FVector(Sky.SunDirection) : FVector(Sky.Moons[MoonIndex].Direction);
		const float Fov = Tokens.IsValidIndex(2) ? FMath::Clamp(FCString::Atof(*Tokens[2]), 1.f, 120.f) : 20.f;
		ACameraActor* SkyCamera = Player->GetWorld()->SpawnActor<ACameraActor>();
		if (!SkyCamera)
		{
			return;
		}
		SkyCamera->SetActorLocationAndRotation(Player->GetActorLocation() + FVector(0.f, 0.f, 80.f), Direction.Rotation());
		SkyCamera->GetCameraComponent()->bConstrainAspectRatio = false;
		SkyCamera->GetCameraComponent()->SetFieldOfView(Fov);
		Controller->SetViewTarget(SkyCamera);
		DevToolsReport(FString::Printf(TEXT("ShotCam sky %s: %.1f deg up, disc %.2f deg across, fov %.0f"), *Tokens[1],
			FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Direction.Z, -1.0, 1.0))), bSun ? Sky.SunRadiusDegrees * 2.f : Sky.Moons[MoonIndex].RadiusDegrees * 2.f, Fov));
		return;
	}
	// ShotCam cut <stump|piece> [dist] [round] [tilt]: a camera looking at the cut end of the limb the nearest other body lost
	// last, dist off it, tilt degrees off straight on, from that way round it.
	if (Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[0], TEXT("cut")))
	{
		const AAedirCreature* Nearest = nullptr;
		for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
		{
			if (*It != Player && (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		FVector End;
		FVector Out;
		if (!Nearest || !Nearest->Wounds || !Nearest->Wounds->GetLastCutEnd(DevToolsIsToken(Tokens[1], TEXT("piece")), End, Out))
		{
			DevToolsReport(TEXT("ShotCam cut: nothing has been cut off the nearest body"));
			return;
		}
		const float Away = Tokens.IsValidIndex(2) ? FCString::Atof(*Tokens[2]) : 30.f;
		const float Round = Tokens.IsValidIndex(3) ? FCString::Atof(*Tokens[3]) : 0.f;
		const float Tilt = Tokens.IsValidIndex(4) ? FCString::Atof(*Tokens[4]) : 25.f;
		const FVector Side = FVector::VectorPlaneProject(FMath::Abs(Out.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector, Out).GetSafeNormal().RotateAngleAxis(Round, Out);
		FVector From = End + (Out * FMath::Cos(FMath::DegreesToRadians(Tilt)) + Side * FMath::Sin(FMath::DegreesToRadians(Tilt))) * Away;
		// Never under the ground.
		FHitResult Ground;
		if (Player->GetWorld()->LineTraceSingleByObjectType(Ground, FVector(From.X, From.Y, End.Z + 60.0), From - FVector(0.0, 0.0, 6.0), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(ShotCamCut), false)))
		{
			From.Z = FMath::Max(From.Z, Ground.ImpactPoint.Z + 6.0);
		}
		if (ACameraActor* CutCamera = Player->GetWorld()->SpawnActor<ACameraActor>(From, (End - From).Rotation()))
		{
			CutCamera->GetCameraComponent()->bConstrainAspectRatio = false;
			Controller->SetViewTarget(CutCamera);
		}
		DevToolsReport(FString::Printf(TEXT("ShotCam cut at %s, looking %s"), *End.ToCompactString(), *Out.ToCompactString()));
		return;
	}
	// ShotCam piece [yaw] [dist] [height]: a camera standing in the world looking at the piece cut off last, from that bearing.
	// ShotCam bone <bone> [yaw] [dist] [height]: the same, looking at a bone of the player's body where it lies.
	const bool bPiece = Tokens.IsValidIndex(0) && DevToolsIsToken(Tokens[0], TEXT("piece"));
	// ShotCam npc <bone> [yaw] [dist] [height]: the same of the nearest other body.
	const bool bNpc = Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[0], TEXT("npc"));
	const bool bBone = bNpc || (Tokens.IsValidIndex(1) && DevToolsIsToken(Tokens[0], TEXT("bone")));
	const AAedirCreature* Shown = Player;
	if (bNpc)
	{
		const AAedirCreature* Nearest = nullptr;
		for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
		{
			if (*It != Player && (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		Shown = Nearest ? Nearest : Player;
	}
	if (bPiece || bBone)
	{
		AActor* Piece = nullptr;
		for (TActorIterator<AActor> It(Player->GetWorld()); bPiece && It; ++It)
		{
			if (Cast<UProceduralMeshComponent>(It->GetRootComponent()) && (!Piece || It->CreationTime > Piece->CreationTime))
			{
				Piece = *It;
			}
		}
		if (bPiece && !Piece)
		{
			DevToolsReport(TEXT("ShotCam piece: nothing has been cut off"));
			return;
		}
		const int32 First = bBone ? 2 : 1;
		const FVector At = bBone ? Shown->GetMesh()->GetBoneLocation(FName(*Tokens[1])) : Piece->GetComponentsBoundingBox().GetCenter();
		// A yaw starting with "r" is from the way the body's hips face (0 before them, 90 on their right).
		float PieceYaw = Tokens.IsValidIndex(First) ? FCString::Atof(Tokens[First].StartsWith(TEXT("r")) ? *Tokens[First].Mid(1) : *Tokens[First]) : 0.f;
		if (bBone && Tokens.IsValidIndex(First) && Tokens[First].StartsWith(TEXT("r")))
		{
			const FVector Facing = FVector::CrossProduct(Shown->GetMesh()->GetBoneLocation(TEXT("thigh_r")) - Shown->GetMesh()->GetBoneLocation(TEXT("thigh_l")), FVector::UpVector).GetSafeNormal2D();
			PieceYaw += FMath::RadiansToDegrees(FMath::Atan2(Facing.Y, Facing.X));
		}
		const float PieceDistance = Tokens.IsValidIndex(First + 1) ? FCString::Atof(*Tokens[First + 1]) : 60.f;
		const float PieceHeight = Tokens.IsValidIndex(First + 2) ? FCString::Atof(*Tokens[First + 2]) : 25.f;
		const FVector From = At + FRotator(0.f, PieceYaw, 0.f).RotateVector(FVector(PieceDistance, 0.f, 0.f)) + FVector(0.f, 0.f, PieceHeight);
		if (ACameraActor* PieceCamera = Player->GetWorld()->SpawnActor<ACameraActor>(From, (At - From).Rotation()))
		{
			PieceCamera->GetCameraComponent()->bConstrainAspectRatio = false;
			Controller->SetViewTarget(PieceCamera);
		}
		// For a piece: how big it is, and how high its lowest point stands over the ground under it.
		FString Over;
		if (bPiece)
		{
			const FBox Bounds = Piece->GetComponentsBoundingBox();
			FHitResult Ground;
			FCollisionQueryParams Query(SCENE_QUERY_STAT(ShotCamGround), false, Piece);
			if (Player->GetWorld()->LineTraceSingleByObjectType(Ground, FVector(At.X, At.Y, Bounds.Max.Z + 5.0), FVector(At.X, At.Y, Bounds.Min.Z - 200.0), FCollisionObjectQueryParams(ECC_WorldStatic), Query))
			{
				Over = FString::Printf(TEXT(", size %s, lowest %.1f cm over the ground"), *Bounds.GetSize().ToCompactString(), Bounds.Min.Z - Ground.ImpactPoint.Z);
			}
		}
		DevToolsReport(FString::Printf(TEXT("ShotCam %s at %s%s"), bBone ? *Tokens[1] : *Piece->GetName(), *At.ToCompactString(), *Over));
		return;
	}

	const float YawDegrees = Tokens.IsValidIndex(0) ? FCString::Atof(*Tokens[0]) : 90.f;
	const float Distance = Tokens.IsValidIndex(1) ? FCString::Atof(*Tokens[1]) : 260.f;
	const float Height = Tokens.IsValidIndex(2) ? FCString::Atof(*Tokens[2]) : -20.f;
	const float LookHeight = Tokens.IsValidIndex(3) ? FCString::Atof(*Tokens[3]) : -30.f;

	const FRotator Yaw(0.f, YawDegrees, 0.f);
	const FVector RelativeLocation = Yaw.RotateVector(FVector(Distance, 0.f, 0.f)) + FVector(Tokens.IsValidIndex(4) ? FCString::Atof(*Tokens[4]) : 0.f, 0.f, Height);
	// A fifth number moves the point looked at forward, and the camera with it: to look closely at what the hands hold.
	const float LookForward = Tokens.IsValidIndex(4) ? FCString::Atof(*Tokens[4]) : 0.f;
	const FVector LookAt(LookForward, 0.f, LookHeight);

	ACameraActor* Camera = Player->GetWorld()->SpawnActor<ACameraActor>();
	if (!Camera)
	{
		return;
	}
	Camera->AttachToActor(Player, FAttachmentTransformRules::KeepRelativeTransform);
	Camera->SetActorRelativeLocation(RelativeLocation);
	Camera->SetActorRelativeRotation((LookAt - RelativeLocation).Rotation());
	Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	Controller->SetViewTarget(Camera);
}

void UAedirDevTools::PoseArm(AAedirPlayerCharacter* Player, const FString& Args)
{
	// PoseArm <hand 0|1> <guard 0|1> <aim yaw> <aim pitch> <extension> <thrust 0|1>: holds a stance without a mouse.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	if (Tokens.Num() < 6 || !Player->Combat)
	{
		return;
	}

	const EAedirHand Hand = FCString::Atoi(*Tokens[0]) == 0 ? EAedirHand::Left : EAedirHand::Right;
	Player->Combat->SetGuard(Hand, FCString::Atoi(*Tokens[1]) != 0);
	Player->Combat->DevSetArmAim(Hand, FVector2D(FCString::Atof(*Tokens[2]), FCString::Atof(*Tokens[3])), FCString::Atof(*Tokens[4]));
	Player->Combat->SetThrustMode(FCString::Atoi(*Tokens[5]) != 0);
}

void UAedirDevTools::HipProbe(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Every frame: the hips as drawn against where the pose has them (how far the body is let lag behind it), and how far
	// they move in the body's own frame from one frame to the next (a jump is the body snapped somewhere at once).
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Seconds = Tokens.IsValidIndex(0) ? FMath::Clamp(FCString::Atof(*Tokens[0]), 0.2f, 60.f) : 3.f;
	const FString Label = Tokens.IsValidIndex(1) ? FString(Tokens[1]) : FString(TEXT("probe"));
	struct FHipProbe
	{
		TOptional<FVector> Prev;
		TOptional<FVector> PrevWorld;
		TOptional<FVector> PrevBody;
		TOptional<FVector> PrevCamera;
		double MaxCameraJump = 0.0;
		double MaxCameraJumpAt = 0.0;
		TArray<FVector> PrevParts;
		double MaxWorldJump = 0.0;
		double MaxWorldJumpAt = 0.0;
		double SumGap = 0.0;
		double MaxGap = 0.0;
		double MaxJump = 0.0;
		double MaxJumpAt = 0.0;
		int32 Frames = 0;
		int32 PosedFrames = 0;
		float Elapsed = 0.f;
		uint64 LastFrame = 0;
		FString Label;
	};
	TSharedRef<FHipProbe> Probe = MakeShared<FHipProbe>();
	Probe->Label = Label;
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	Player->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Probe, Handle, Seconds, Label]()
	{
		if (Probe->LastFrame == GFrameCounter)
		{
			return;
		}
		Probe->LastFrame = GFrameCounter;
		Probe->Elapsed += Player->GetWorld()->GetDeltaSeconds();
		const USkeletalMeshComponent* Mesh = Player->GetMesh();
		const UAedirBodyControlComponent* Body = Player->FindComponentByClass<UAedirBodyControlComponent>();
		const FVector Hips = Mesh->GetBoneLocation(TEXT("pelvis"));
		const FBodyInstance* PelvisBody = Mesh->GetBodyInstance(TEXT("pelvis"));
		if (Body && Body->IsReady())
		{
			const double Gap = FVector::Dist(Hips, Body->GetPoseLocation(TEXT("pelvis")));
			Probe->SumGap += Gap;
			Probe->MaxGap = FMath::Max(Probe->MaxGap, Gap);
			Probe->PosedFrames += Body->IsWholePosed() ? 1 : 0;
		}
		const FVector Local = Player->GetActorTransform().InverseTransformPosition(Hips);
		if (Probe->Prev.IsSet())
		{
			const double Jump = FVector::Dist(Local, Probe->Prev.GetValue());
			if (Jump > Probe->MaxJump)
			{
				Probe->MaxJump = Jump;
				Probe->MaxJumpAt = Probe->Elapsed;
			}
		}
		Probe->Prev = Local;
		// In the world too: the capsule is set down where the body stands up, so in its frame the hips seem to jump then.
		if (Probe->PrevWorld.IsSet())
		{
			const double Jump = FVector::Dist(Hips, Probe->PrevWorld.GetValue());
			if (Jump > 6.0)
			{
				// Which parts went furthest with them, and how fast the hips go now.
				FString Parts;
				TArray<TPair<double, FName>> Moved;
				for (int32 Index = 0; Index < Mesh->Bodies.Num() && Index < Probe->PrevParts.Num(); ++Index)
				{
					if (const FBodyInstance* Part = Mesh->Bodies[Index]; Part && Part->BodySetup.IsValid())
					{
						Moved.Emplace(FVector::Dist(Part->GetUnrealWorldTransform().GetLocation(), Probe->PrevParts[Index]), Part->BodySetup->BoneName);
					}
				}
				Moved.Sort([](const TPair<double, FName>& A, const TPair<double, FName>& B) { return A.Key > B.Key; });
				for (int32 Index = 0; Index < Moved.Num(); ++Index)
				{
					Parts += FString::Printf(TEXT(" %s %.0f"), *Moved[Index].Value.ToString(), Moved[Index].Key);
				}
				UE_LOG(LogAedir, Display, TEXT("[HipProbe] %s: hips at %.0f cm/s %s; parts moved:%s"), *Probe->Label, PelvisBody ? PelvisBody->GetUnrealWorldVelocity().Size() : -1.f,
					PelvisBody ? *PelvisBody->GetUnrealWorldVelocity().ToCompactString() : TEXT("-"), *Parts);
				UE_LOG(LogAedir, Display, TEXT("[HipProbe] %s: the hips jump %.1f cm in the world at %.2f s (their body %.1f cm), frame %.3f s, down %d, getting up %d, the capsule %.1f cm from them"), *Probe->Label, Jump, Probe->Elapsed,
					PelvisBody && Probe->PrevBody.IsSet() ? FVector::Dist(PelvisBody->GetUnrealWorldTransform().GetLocation(), Probe->PrevBody.GetValue()) : -1.0, Player->GetWorld()->GetDeltaSeconds(), Player->Balance && Player->Balance->IsRagdoll() ? 1 : 0, Player->Balance && Player->Balance->IsGettingUp() ? 1 : 0, FVector::Dist2D(Player->GetActorLocation(), Hips));
			}
			if (Jump > Probe->MaxWorldJump)
			{
				Probe->MaxWorldJump = Jump;
				Probe->MaxWorldJumpAt = Probe->Elapsed;
			}
		}
		Probe->PrevWorld = Hips;
		// The view too: a camera that jumps in a frame is what the player sees of a body put somewhere at once.
		if (const APlayerController* Controller = Cast<APlayerController>(Player->GetController()); Controller && Controller->PlayerCameraManager)
		{
			const FVector Camera = Controller->PlayerCameraManager->GetCameraLocation();
			if (Probe->PrevCamera.IsSet())
			{
				const double Jump = FVector::Dist(Camera, Probe->PrevCamera.GetValue());
				if (Jump > 4.0)
				{
					UE_LOG(LogAedir, Display, TEXT("[HipProbe] %s: the camera jumps %.1f cm at %.2f s, frame %.3f s, down %d, getting up %d"), *Probe->Label, Jump, Probe->Elapsed, Player->GetWorld()->GetDeltaSeconds(),
						Player->Balance && Player->Balance->IsRagdoll() ? 1 : 0, Player->Balance && Player->Balance->IsGettingUp() ? 1 : 0);
				}
				if (Jump > Probe->MaxCameraJump)
				{
					Probe->MaxCameraJump = Jump;
					Probe->MaxCameraJumpAt = Probe->Elapsed;
				}
			}
			Probe->PrevCamera = Camera;
		}
		Probe->PrevParts.SetNum(Mesh->Bodies.Num());
		for (int32 Index = 0; Index < Mesh->Bodies.Num(); ++Index)
		{
			Probe->PrevParts[Index] = Mesh->Bodies[Index] ? Mesh->Bodies[Index]->GetUnrealWorldTransform().GetLocation() : FVector::ZeroVector;
		}
		if (PelvisBody)
		{
			Probe->PrevBody = PelvisBody->GetUnrealWorldTransform().GetLocation();
		}
		++Probe->Frames;
		if (Probe->Elapsed >= Seconds)
		{
			// Kept past the timer's end: clearing it lets go of what it holds, this too.
			const TSharedRef<FHipProbe> Kept = Probe;
			Player->GetWorldTimerManager().ClearTimer(*Handle);
			UE_LOG(LogAedir, Display, TEXT("[HipProbe] %s frames=%d gap mean %.1f max %.1f cm, biggest jump %.1f cm in a frame at %.2f s (in the world %.1f cm at %.2f s), posed %d frames, the camera's biggest jump %.1f cm at %.2f s"), *Kept->Label, Kept->Frames,
				Kept->SumGap / FMath::Max(Kept->Frames, 1), Kept->MaxGap, Kept->MaxJump, Kept->MaxJumpAt, Kept->MaxWorldJump, Kept->MaxWorldJumpAt, Kept->PosedFrames, Kept->MaxCameraJump, Kept->MaxCameraJumpAt);
		}
	}), 0.001f, true);
}

void UAedirDevTools::GripProbe(AAedirPlayerCharacter* Player, const FString& Args)
{
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Seconds = Tokens.IsValidIndex(0) ? FMath::Clamp(FCString::Atof(*Tokens[0]), 0.2f, 60.f) : 3.f;
	struct FGripProbe
	{
		TOptional<FTransform> First;
		double MostSlide = 0.0;
		double MostTurn = 0.0;
		double SumSlide = 0.0;
		double SumTurn = 0.0;
		double SumCrooked = 0.0;
		double MostCrooked = 0.0;
		double SumFirstCrooked = 0.0;
		double SumCrookedApart = 0.0;
		int32 Frames = 0;
		float Elapsed = 0.f;
		uint64 LastFrame = 0;
		FString Label;
	};
	TSharedRef<FGripProbe> Probe = MakeShared<FGripProbe>();
	Probe->Label = Tokens.IsValidIndex(1) ? FString(Tokens[1]) : FString(TEXT("probe"));
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	Player->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Probe, Handle, Seconds]()
	{
		if (Probe->LastFrame == GFrameCounter)
		{
			return;
		}
		Probe->LastFrame = GFrameCounter;
		Probe->Elapsed += Player->GetWorld()->GetDeltaSeconds();
		const USkeletalMeshComponent* Mesh = Player->GetMesh();
		const AAedirItemActor* Item = Player->Interaction ? Player->Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
		if (Item && Mesh)
		{
			// The left hand in the frame of the weapon.
			const FTransform Hand = Mesh->GetBoneTransform(Mesh->GetBoneIndex(TEXT("hand_l")));
			FTransform InItem = Hand.GetRelativeTransform(FTransform(Item->GetActorQuat(), Item->GetActorLocation()));
			InItem.SetScale3D(FVector::OneVector);
			if (!Probe->First.IsSet())
			{
				Probe->First = InItem;
			}
			const double Slide = FVector::Dist(InItem.GetLocation(), Probe->First->GetLocation());
			const double Turn = FMath::RadiansToDegrees(InItem.GetRotation().AngularDistance(Probe->First->GetRotation()));
			// The knuckles lie along the handle on a grip; crooked is how far off that they lie.
			const FVector Knuckles = (Mesh->GetBoneLocation(TEXT("index_01_l")) - Mesh->GetBoneLocation(TEXT("pinky_01_l"))).GetSafeNormal();
			const double Crooked = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector::DotProduct(Knuckles, Item->GetActorForwardVector())), 0.0, 1.0)));
			Probe->MostSlide = FMath::Max(Probe->MostSlide, Slide);
			Probe->MostTurn = FMath::Max(Probe->MostTurn, Turn);
			Probe->MostCrooked = FMath::Max(Probe->MostCrooked, Crooked);
			// The carrying hand's own, and how far apart the two lie.
			const FVector FirstKnuckles = (Mesh->GetBoneLocation(TEXT("index_01_r")) - Mesh->GetBoneLocation(TEXT("pinky_01_r"))).GetSafeNormal();
			Probe->SumFirstCrooked += FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector::DotProduct(FirstKnuckles, Item->GetActorForwardVector())), 0.0, 1.0)));
			Probe->SumCrookedApart += FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector::DotProduct(FirstKnuckles, Knuckles)), 0.0, 1.0)));
			Probe->SumSlide += Slide;
			Probe->SumTurn += Turn;
			Probe->SumCrooked += Crooked;
			++Probe->Frames;
		}
		if (Probe->Elapsed >= Seconds)
		{
			const TSharedRef<FGripProbe> Kept = Probe;
			Player->GetWorldTimerManager().ClearTimer(*Handle);
			const double N = FMath::Max(Kept->Frames, 1);
			UE_LOG(LogAedir, Display, TEXT("[GripProbe] %s frames=%d: the second hand slid %.1f cm on average, at most %.1f; turned %.1f deg on average, at most %.1f; its knuckles %.1f deg off the handle on average, at most %.1f (the carrying hand's %.1f, the two %.1f apart)"),
				*Kept->Label, Kept->Frames, Kept->SumSlide / N, Kept->MostSlide, Kept->SumTurn / N, Kept->MostTurn, Kept->SumCrooked / N, Kept->MostCrooked, Kept->SumFirstCrooked / N, Kept->SumCrookedApart / N);
		}
	}), 0.001f, true);
}

void UAedirDevTools::ClothGap(AAedirPlayerCharacter* Player, const FString& Args)
{
	const FString Wanted = Args.TrimStartAndEnd().IsEmpty() ? FString(TEXT("Braies")) : Args.TrimStartAndEnd();
	USkeletalMeshComponent* Body = Player->GetMesh();
	USkeletalMeshComponent* Cloth = nullptr;
	TArray<USkeletalMeshComponent*> Parts;
	Player->GetComponents<USkeletalMeshComponent>(Parts, true);
	TArray<AActor*> Attached;
	Player->GetAttachedActors(Attached, true, true);
	for (AActor* Other : Attached)
	{
		TArray<USkeletalMeshComponent*> More;
		Other->GetComponents<USkeletalMeshComponent>(More);
		Parts.Append(More);
	}
	for (USkeletalMeshComponent* Part : Parts)
	{
		if (Part && Part != Body && Part->IsVisible() && Part->GetSkeletalMeshAsset() && Part->GetSkeletalMeshAsset()->GetName().Contains(Wanted))
		{
			Cloth = Part;
		}
	}
	// Every point as it is drawn now, in the world.
	const auto Skinned = [](USkeletalMeshComponent* Mesh, TArray<FVector>& Out)
	{
		FSkeletalMeshRenderData* Render = Mesh->GetSkeletalMeshAsset() ? Mesh->GetSkeletalMeshAsset()->GetResourceForRendering() : nullptr;
		if (!Render || Render->LODRenderData.IsEmpty())
		{
			return;
		}
		FSkeletalMeshLODRenderData& Lod = Render->LODRenderData[0];
		TArray<FMatrix44f> RefToLocals;
		Mesh->CacheRefToLocalMatrices(RefToLocals);
		TArray<FVector3f> Points;
		USkeletalMeshComponent::ComputeSkinnedPositions(Mesh, Points, RefToLocals, Lod, Lod.SkinWeightVertexBuffer);
		const FTransform Frame = Mesh->GetComponentTransform();
		for (const FVector3f& Point : Points)
		{
			Out.Add(Frame.TransformPosition(FVector(Point)));
		}
	};
	TArray<FVector> Skin;
	TArray<FVector> Cover;
	if (Body)
	{
		Skinned(Body, Skin);
	}
	if (Cloth)
	{
		Skinned(Cloth, Cover);
	}
	if (Skin.IsEmpty() || Cover.IsEmpty())
	{
		DevToolsReport(FString::Printf(TEXT("ClothGap %s: %s"), *Wanted, Cloth ? TEXT("cannot read the points") : TEXT("nothing worn by that name")));
		return;
	}
	// The skin in cells of 3 cm, to find the nearest of it quickly.
	TMap<FIntVector, TArray<int32>> Cells;
	const auto CellOf = [](const FVector& P) { return FIntVector(FMath::FloorToInt(P.X / 3.0), FMath::FloorToInt(P.Y / 3.0), FMath::FloorToInt(P.Z / 3.0)); };
	for (int32 Index = 0; Index < Skin.Num(); ++Index)
	{
		Cells.FindOrAdd(CellOf(Skin[Index])).Add(Index);
	}
	const FVector Hips = Body->GetBoneLocation(TEXT("pelvis"));
	const FVector Forward = Player->GetActorForwardVector();
	const FVector Right = Player->GetActorRightVector();
	const double Low = Body->GetBoneLocation(TEXT("thigh_l")).Z - 12.0;
	const double High = Hips.Z + 8.0;
	TArray<double> Gaps[4];
	for (const FVector& Point : Cover)
	{
		if (Point.Z < Low || Point.Z > High)
		{
			continue;
		}
		double Best = 1.0e9;
		const FIntVector Cell = CellOf(Point);
		for (int32 X = -2; X <= 2; ++X)
		{
			for (int32 Y = -2; Y <= 2; ++Y)
			{
				for (int32 Z = -2; Z <= 2; ++Z)
				{
					if (const TArray<int32>* Near = Cells.Find(Cell + FIntVector(X, Y, Z)))
					{
						for (const int32 Index : *Near)
						{
							Best = FMath::Min(Best, FVector::DistSquared(Skin[Index], Point));
						}
					}
				}
			}
		}
		const FVector Out = (Point - Hips).GetSafeNormal2D();
		const double Ahead = FVector::DotProduct(Out, Forward);
		const double Aside = FMath::Abs(FVector::DotProduct(Out, Right));
		const int32 Way = Ahead < -0.7 ? 0 : Ahead < -0.35 ? 1 : Aside > 0.8 ? 2 : Ahead > 0.6 ? 3 : -1;
		if (Way >= 0 && Best < 1.0e8)
		{
			Gaps[Way].Add(FMath::Sqrt(Best));
		}
	}
	const TCHAR* Names[4] = { TEXT("back"), TEXT("back-side"), TEXT("side"), TEXT("front") };
	FString Line = FString::Printf(TEXT("ClothGap %s:"), *Cloth->GetSkeletalMeshAsset()->GetName());
	for (int32 Way = 0; Way < 4; ++Way)
	{
		Gaps[Way].Sort();
		if (!Gaps[Way].IsEmpty())
		{
			Line += FString::Printf(TEXT(" %s %d points %.1f cm (nine in ten under %.1f)"), Names[Way], Gaps[Way].Num(), Gaps[Way][Gaps[Way].Num() / 2], Gaps[Way][Gaps[Way].Num() * 9 / 10]);
		}
	}
	DevToolsReport(Line);
}

void UAedirDevTools::GrabPiece(AAedirPlayerCharacter* Player, const FString& Args)
{
	AActor* Piece = nullptr;
	for (TActorIterator<AActor> It(Player->GetWorld()); It; ++It)
	{
		if (Cast<UProceduralMeshComponent>(It->GetRootComponent()) && (!Piece || It->CreationTime > Piece->CreationTime))
		{
			Piece = *It;
		}
	}
	if (!Piece)
	{
		DevToolsReport(TEXT("GrabPiece: nothing has been cut off"));
		return;
	}
	const FVector At = Piece->GetComponentsBoundingBox().GetCenter();
	// On the side of it away from the body it came off, where there is room to stand.
	FVector Away(1.f, 0.f, 0.f);
	for (TActorIterator<AAedirCreature> It(Player->GetWorld()); It; ++It)
	{
		if (*It != Player && FVector::Dist2D(It->GetMesh()->GetBoneLocation(TEXT("pelvis")), At) < 200.f)
		{
			Away = (At - It->GetMesh()->GetBoneLocation(TEXT("pelvis"))).GetSafeNormal2D();
		}
	}
	const FVector Beside = At + Away * 50.f;
	Player->SetActorLocation(FVector(Beside.X, Beside.Y, Player->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
	if (AController* Controller = Player->GetController())
	{
		Controller->SetControlRotation((At - Player->GetPawnViewLocation()).Rotation());
	}
	Player->SetActorRotation(FRotator(0.f, (At - Player->GetActorLocation()).Rotation().Yaw, 0.f));
	DevToolsReport(FString::Printf(TEXT("GrabPiece: stands %.0f cm from %s, %.0f cm above it"), FVector::Dist2D(Player->GetActorLocation(), At), *Piece->GetName(), Player->GetActorLocation().Z - At.Z));
	FTimerHandle Press;
	Player->GetWorldTimerManager().SetTimer(Press, FTimerDelegate::CreateWeakLambda(Player, [Player]()
	{
		// A tap of the key: the hand goes out for what is in reach as the key comes up.
		if (Player->Interaction)
		{
			Player->Interaction->StartReach(EAedirHand::Right);
		}
	}), 0.3f, false);
	FTimerHandle Look;
	Player->GetWorldTimerManager().SetTimer(Look, FTimerDelegate::CreateWeakLambda(Player, [Player, Piece]()
	{
		const AAedirItemActor* Held = Player->Interaction ? Player->Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
		FVector Grip;
		const bool bGrabbing = Player->Interaction && Player->Interaction->IsGrabbingBody(EAedirHand::Right) && Player->Interaction->GetBodyGrabPoint(EAedirHand::Right, Grip);
		DevToolsReport(FString::Printf(TEXT("GrabPiece: the right hand holds %s, grabs a body %d, the piece %.0f cm from the hand, %.0f cm up"), *GetNameSafe(Held), bGrabbing ? 1 : 0,
			IsValid(Piece) ? FVector::Dist(Piece->GetComponentsBoundingBox().GetCenter(), Player->GetMesh()->GetBoneLocation(TEXT("hand_r"))) : -1.0, IsValid(Piece) ? Piece->GetComponentsBoundingBox().GetCenter().Z - Player->GetActorLocation().Z : 0.0));
	}), 2.5f, false);
}

void UAedirDevTools::HoldGap(AAedirPlayerCharacter* Player, const FString& Args)
{
	const USkeletalMeshComponent* Body = Player->GetMesh();
	if (!Body || !Player->Interaction)
	{
		return;
	}
	for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
	{
		const AAedirItemActor* Item = Player->Interaction->GetHeldItem(Hand);
		if (!Item)
		{
			continue;
		}
		const TCHAR* Side = Hand == EAedirHand::Left ? TEXT("_l") : TEXT("_r");
		// The nearest a point comes to any shown part of the thing, by the box of each part's model.
		const auto Gap = [Item](const FVector& Point)
		{
			double Best = UE_BIG_NUMBER;
			TArray<UStaticMeshComponent*> Parts;
			Item->GetComponents<UStaticMeshComponent>(Parts);
			for (const UStaticMeshComponent* Part : Parts)
			{
				if (!Part || !Part->IsVisible() || !Part->GetStaticMesh())
				{
					continue;
				}
				const FBox Box = Part->GetStaticMesh()->GetBoundingBox();
				const FTransform Frame = Part->GetComponentTransform();
				const FVector Local = Frame.InverseTransformPosition(Point);
				const FVector Closest(FMath::Clamp(Local.X, Box.Min.X, Box.Max.X), FMath::Clamp(Local.Y, Box.Min.Y, Box.Max.Y), FMath::Clamp(Local.Z, Box.Min.Z, Box.Max.Z));
				const bool bInside = Closest.Equals(Local);
				// Inside, how deep: the nearest face, below zero.
				const FVector Scale = Frame.GetScale3D().GetAbs();
				const double Deep = FMath::Min3(FMath::Min(Local.X - Box.Min.X, Box.Max.X - Local.X) * Scale.X, FMath::Min(Local.Y - Box.Min.Y, Box.Max.Y - Local.Y) * Scale.Y, FMath::Min(Local.Z - Box.Min.Z, Box.Max.Z - Local.Z) * Scale.Z);
				const double Distance = bInside ? -Deep : FVector::Dist(Frame.TransformPosition(Closest), Point);
				Best = FMath::Min(Best, Distance);
			}
			return Best;
		};
		const FVector HandAt = Body->GetBoneLocation(FName(*FString::Printf(TEXT("hand%s"), Side)));
		const FVector Middle = Body->GetBoneLocation(FName(*FString::Printf(TEXT("middle_01%s"), Side)));
		FString Line = FString::Printf(TEXT("HoldGap %s %s: palm %.1f"), Hand == EAedirHand::Left ? TEXT("left") : TEXT("right"), *Item->ItemName.ToString(), Gap(FMath::Lerp(HandAt, Middle, 0.62)));
		for (const TCHAR* Finger : { TEXT("thumb_03"), TEXT("index_03"), TEXT("middle_03"), TEXT("ring_03"), TEXT("pinky_03"), TEXT("middle_02") })
		{
			Line += FString::Printf(TEXT(", %s %.1f"), Finger, Gap(Body->GetBoneLocation(FName(*FString::Printf(TEXT("%s%s"), Finger, Side)))));
		}
		// Where the middle of what is shown is, seen from the hand: out from the palm (towards the thumb's side, as the grip
		// sets it), along the fingers and across the knuckles, and how far the shown thing reaches each way from its middle.
		const FVector Index = Body->GetBoneLocation(FName(*FString::Printf(TEXT("index_01%s"), Side)));
		const FVector Pinky = Body->GetBoneLocation(FName(*FString::Printf(TEXT("pinky_01%s"), Side)));
		const FVector Thumb = Body->GetBoneLocation(FName(*FString::Printf(TEXT("thumb_01%s"), Side)));
		const FVector Knuckles = (Index - Pinky).GetSafeNormal();
		const FVector Fingers = (Middle - HandAt).GetSafeNormal();
		FVector Out = FVector::CrossProduct(Knuckles, Fingers).GetSafeNormal();
		if (FVector::DotProduct(Out, Thumb - HandAt) < 0.0)
		{
			Out = -Out;
		}
		FBox Shown(ForceInit);
		TArray<UStaticMeshComponent*> Parts;
		Item->GetComponents<UStaticMeshComponent>(Parts);
		for (const UStaticMeshComponent* Part : Parts)
		{
			if (Part && Part->IsVisible() && Part->GetStaticMesh())
			{
				Shown += Part->Bounds.GetBox();
			}
		}
		const FVector Centre = Shown.IsValid ? Shown.GetCenter() : Item->GetActorLocation();
		const FVector From = Centre - HandAt;
		Line += FString::Printf(TEXT(" | middle from the hand: out %.1f, along the fingers %.1f, across %.1f; reaching %.1f; the hand's palm side faces out %.2f"),
			FVector::DotProduct(From, Out), FVector::DotProduct(From, Fingers), FVector::DotProduct(From, Knuckles), Shown.IsValid ? Shown.GetExtent().GetMin() : 0.0,
			FVector::DotProduct(Out, (Body->GetBoneLocation(FName(*FString::Printf(TEXT("middle_03%s"), Side))) - Middle).GetSafeNormal()));
		const FVector Half = Item->GetShownHalfSizeCm();
		Line += FString::Printf(TEXT("; its own half size %.1f %.1f %.1f, palm held %d, curl %.2f"), Half.X, Half.Y, Half.Z, Item->IsPalmHeld() ? 1 : 0, Item->GetHoldCurl());
		DevToolsReport(Line);
	}
}

void UAedirDevTools::ItemProbe(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Every frame, how fast each loose item within three metres goes; at the end the fastest and how far it went.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Seconds = Tokens.IsValidIndex(0) ? FMath::Clamp(FCString::Atof(*Tokens[0]), 0.2f, 60.f) : 3.f;
	const FString Label = Tokens.IsValidIndex(1) ? FString(Tokens[1]) : FString(TEXT("probe"));
	struct FItemProbe
	{
		TMap<TWeakObjectPtr<AAedirItemActor>, FVector> Start;
		TMap<TWeakObjectPtr<AAedirItemActor>, float> Fastest;
		float Elapsed = 0.f;
		uint64 LastFrame = 0;
		FString Label;
	};
	TSharedRef<FItemProbe> Probe = MakeShared<FItemProbe>();
	Probe->Label = Label;
	for (TActorIterator<AAedirItemActor> It(Player->GetWorld()); It; ++It)
	{
		if (!It->IsHeld() && FVector::Dist(It->GetActorLocation(), Player->GetActorLocation()) < 300.f)
		{
			Probe->Start.Add(*It, It->GetActorLocation());
			Probe->Fastest.Add(*It, 0.f);
		}
	}
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	Player->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Probe, Handle, Seconds]()
	{
		if (Probe->LastFrame == GFrameCounter)
		{
			return;
		}
		Probe->LastFrame = GFrameCounter;
		Probe->Elapsed += Player->GetWorld()->GetDeltaSeconds();
		for (TPair<TWeakObjectPtr<AAedirItemActor>, float>& Pair : Probe->Fastest)
		{
			if (Pair.Key.IsValid())
			{
				Pair.Value = FMath::Max(Pair.Value, static_cast<float>(Pair.Key->GetVelocity().Size()));
			}
		}
		if (Probe->Elapsed >= Seconds)
		{
			const TSharedRef<FItemProbe> Kept = Probe;
			Player->GetWorldTimerManager().ClearTimer(*Handle);
			for (const TPair<TWeakObjectPtr<AAedirItemActor>, float>& Pair : Kept->Fastest)
			{
				if (Pair.Key.IsValid())
				{
					UE_LOG(LogAedir, Display, TEXT("[ItemProbe] %s: %s (%.1f kg) at most %.0f cm/s, ended %.0f cm from where it lay"), *Kept->Label, *Pair.Key->ItemName.ToString(), Pair.Key->Weight, Pair.Value,
						FVector::Dist(Pair.Key->GetActorLocation(), Kept->Start.FindRef(Pair.Key)));
				}
			}
		}
	}), 0.001f, true);
}

void UAedirDevTools::JitterProbe(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Every frame, where the hands, the elbows and the held item's two ends are in the body's own frame. Smooth movement
	// changes speed slowly; shaking turns it round frame after frame. Reports, for each point, how often its way reverses
	// while moving, its root mean square acceleration and the largest, and how fast the item's axis turns back and forth.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Seconds = Tokens.IsValidIndex(0) ? FMath::Clamp(FCString::Atof(*Tokens[0]), 0.2f, 60.f) : 3.f;
	const FString Label = Tokens.IsValidIndex(1) ? FString(Tokens[1]) : FString(TEXT("probe"));
	constexpr int32 ProbePoints = 6;
	struct FProbe
	{
		FVector Prev[ProbePoints];
		FVector PrevStep[ProbePoints];
		bool bHasPrev = false;
		bool bHasStep = false;
		double SumAcc[ProbePoints] = {};
		double MaxAcc[ProbePoints] = {};
		int32 Reversals[ProbePoints] = {};
		// Shaking turns the acceleration round frame after frame; a swing turns it round a few times a second.
		FVector PrevAcc[ProbePoints];
		int32 AccFlips[ProbePoints] = {};
		int32 Frames = 0;
		FVector PrevAxis = FVector::ZeroVector;
		FVector PrevAxisStep = FVector::ZeroVector;
		int32 AxisReversals = 0;
		double SumAxisTurn = 0.0;
		// The item's turn about its own length: how fast, and how often that turn goes back the other way.
		FVector PrevSide = FVector::ZeroVector;
		double PrevRoll = 0.0;
		double SumRoll = 0.0;
		int32 RollFlips = 0;
		float Elapsed = 0.f;
		uint64 LastFrame = 0;
		FString Label;
	};
	TSharedRef<FProbe> Probe = MakeShared<FProbe>();
	Probe->Label = Label;
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	Player->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Probe, Handle, Seconds, Label]()
	{
		// A timer this short fires several times in one frame; only the first one of each counts.
		if (Probe->LastFrame == GFrameCounter)
		{
			return;
		}
		Probe->LastFrame = GFrameCounter;
		const float Dt = Player->GetWorld()->GetDeltaSeconds();
		Probe->Elapsed += Dt;
		const USkeletalMeshComponent* Mesh = Player->GetMesh();
		const FTransform Body = Player->GetActorTransform();
		const AAedirItemActor* Item = Player->Interaction ? Player->Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
		if (!Item && Player->Interaction)
		{
			Item = Player->Interaction->GetHeldItem(EAedirHand::Left);
		}
		const FVector Axis = Item ? Body.InverseTransformVectorNoScale(Item->GetActorRotation().Vector()) : FVector::ForwardVector;
		const double HalfLength = Item ? Item->BodyScale.X * 50.0 : 0.0;
		const FVector Side = Item ? Body.InverseTransformVectorNoScale(Item->GetActorRightVector()) : FVector::RightVector;
		FVector Now[ProbePoints] = {
			Body.InverseTransformPosition(Mesh->GetBoneLocation(TEXT("hand_r"))),
			Body.InverseTransformPosition(Mesh->GetBoneLocation(TEXT("hand_l"))),
			Body.InverseTransformPosition(Mesh->GetBoneLocation(TEXT("lowerarm_r"))),
			Body.InverseTransformPosition(Mesh->GetBoneLocation(TEXT("lowerarm_l"))),
			Item ? Body.InverseTransformPosition(Item->GetActorLocation()) + Axis * HalfLength : FVector::ZeroVector,
			Item ? Body.InverseTransformPosition(Item->GetActorLocation()) - Axis * HalfLength : FVector::ZeroVector };
		if (Probe->bHasPrev && Dt > KINDA_SMALL_NUMBER)
		{
			for (int32 Index = 0; Index < ProbePoints; ++Index)
			{
				const FVector Step = Now[Index] - Probe->Prev[Index];
				if (Probe->bHasStep)
				{
					const FVector AccVector = (Step - Probe->PrevStep[Index]) / (Dt * Dt);
					const double Acc = AccVector.Size();
					if (Probe->Frames > 1 && FVector::DotProduct(AccVector, Probe->PrevAcc[Index]) < -0.5 * AccVector.Size() * Probe->PrevAcc[Index].Size() && Acc > 300.0)
					{
						++Probe->AccFlips[Index];
					}
					Probe->PrevAcc[Index] = AccVector;
					Probe->SumAcc[Index] += Acc * Acc;
					Probe->MaxAcc[Index] = FMath::Max(Probe->MaxAcc[Index], Acc);
					if (FVector::DotProduct(Step, Probe->PrevStep[Index]) < 0.0 && Step.Size() > 0.15 && Probe->PrevStep[Index].Size() > 0.15)
					{
						++Probe->Reversals[Index];
					}
				}
				Probe->PrevStep[Index] = Step;
			}
			const FVector AxisStep = Axis - Probe->PrevAxis;
			if (Probe->bHasStep)
			{
				Probe->SumAxisTurn += FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Axis, Probe->PrevAxis), -1.0, 1.0)));
				if (FVector::DotProduct(AxisStep, Probe->PrevAxisStep) < 0.0 && AxisStep.Size() > 0.004 && Probe->PrevAxisStep.Size() > 0.004)
				{
					++Probe->AxisReversals;
				}
			}
			Probe->PrevAxisStep = AxisStep;
			{
				const FVector WasSide = FVector::VectorPlaneProject(Probe->PrevSide, Axis).GetSafeNormal();
				const double Roll = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(WasSide, Side), Axis), FVector::DotProduct(WasSide, Side))) / Dt;
				Probe->SumRoll += FMath::Abs(Roll) * Dt;
				if (Probe->bHasStep && Roll * Probe->PrevRoll < 0.0 && FMath::Abs(Roll) > 20.0 && FMath::Abs(Probe->PrevRoll) > 20.0)
				{
					++Probe->RollFlips;
				}
				Probe->PrevRoll = Roll;
			}
			Probe->bHasStep = true;
			++Probe->Frames;
		}
		for (int32 Index = 0; Index < ProbePoints; ++Index)
		{
			Probe->Prev[Index] = Now[Index];
		}
		Probe->PrevAxis = Axis;
		Probe->PrevSide = Side;
		Probe->bHasPrev = true;

		if (Probe->Elapsed >= Seconds)
		{
			static const TCHAR* const Names[ProbePoints] = { TEXT("handR"), TEXT("handL"), TEXT("elbowR"), TEXT("elbowL"), TEXT("tip"), TEXT("pommel") };
			FString Line = FString::Printf(TEXT("[Jitter] %s frames=%d"), *Probe->Label, Probe->Frames);
			const double Frames = FMath::Max(Probe->Frames - 1, 1);
			for (int32 Index = 0; Index < ProbePoints; ++Index)
			{
				Line += FString::Printf(TEXT(" %s rev/s=%.1f shake/s=%.1f rmsAcc=%.0f maxAcc=%.0f"), Names[Index], Probe->Reversals[Index] / Probe->Elapsed, Probe->AccFlips[Index] / Probe->Elapsed, FMath::Sqrt(Probe->SumAcc[Index] / Frames), Probe->MaxAcc[Index]);
			}
			Line += FString::Printf(TEXT(" axis rev/s=%.1f turn deg/s=%.0f roll deg/s=%.0f rollback/s=%.1f"), Probe->AxisReversals / Probe->Elapsed, Probe->SumAxisTurn / Probe->Elapsed, Probe->SumRoll / Probe->Elapsed, Probe->RollFlips / Probe->Elapsed);
			UE_LOG(LogAedir, Display, TEXT("%s"), *Line);
			// Last: clearing the timer from its own call frees this call's captures with it.
			Player->GetWorldTimerManager().ClearTimer(*Handle);
		}
	}), 0.0001f, true);
}

void UAedirDevTools::MouseDrive(AAedirPlayerCharacter* Player, const FString& Args)
{
	// The mouse goes round an ellipse: a wide swing side to side, rising and falling with it, as a player swinging does.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	if (Tokens.Num() < 5 || !Player->Combat)
	{
		return;
	}
	// Hand 2 is the view instead: the mouse turning the camera and the body with it, without a button held.
	const bool bLook = FCString::Atoi(*Tokens[0]) == 2;
	const EAedirHand Hand = FCString::Atoi(*Tokens[0]) == 0 ? EAedirHand::Left : EAedirHand::Right;
	const float Seconds = FMath::Clamp(FCString::Atof(*Tokens[1]), 0.1f, 60.f);
	const float AmpX = FCString::Atof(*Tokens[2]);
	const float AmpY = FCString::Atof(*Tokens[3]);
	const float Hz = FMath::Max(FCString::Atof(*Tokens[4]), 0.01f);
	TSharedRef<float> Elapsed = MakeShared<float>(0.f);
	TSharedRef<uint64> LastFrame = MakeShared<uint64>(0);
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	Player->GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(Player, [Player, Elapsed, LastFrame, Handle, Seconds, Hand, bLook, AmpX, AmpY, Hz]()
	{
		if (*LastFrame == GFrameCounter)
		{
			return;
		}
		*LastFrame = GFrameCounter;
		const float Dt = Player->GetWorld()->GetDeltaSeconds();
		const float Before = *Elapsed;
		*Elapsed += Dt;
		const float W = 2.f * UE_PI * Hz;
		// The mouse position is AmpX sin, AmpY sin twice as fast: a figure eight. Its change this frame is the input.
		const FVector2D Delta(AmpX * (FMath::Sin(W * *Elapsed) - FMath::Sin(W * Before)), AmpY * (FMath::Sin(2.f * W * *Elapsed) - FMath::Sin(2.f * W * Before)));
		if (bLook)
		{
			Player->AddControllerYawInput(static_cast<float>(Delta.X) * 0.5f);
			Player->AddControllerPitchInput(static_cast<float>(-Delta.Y) * 0.25f);
		}
		else
		{
			Player->Combat->AddSwingInput(Hand, Delta, Dt);
			// Bare fists (and what they hold) are steered by the mouse as the player's own mouse does, not through the swing.
			if (UAedirFistArms* Fists = Player->FindComponentByClass<UAedirFistArms>(); Fists && Fists->IsSteering())
			{
				Fists->AddMouse(Delta);
			}
		}
		if (*Elapsed >= Seconds)
		{
			Player->GetWorldTimerManager().ClearTimer(*Handle);
		}
	}), 0.0001f, true);
}

void UAedirDevTools::GripInfo(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Where each hand really closes on the item it holds, and where all loose items are, in the final pose of the frame.
	USkeletalMeshComponent* Mesh = Player->GetMesh();
	UWorld* World = Player->GetWorld();
	if (!Mesh || !World || !Player->Interaction)
	{
		return;
	}

	const FVector Capsule = Player->GetActorLocation();
	if (Player->Stats)
	{
		const FVector PelvisLocal = Player->GetActorTransform().InverseTransformPositionNoScale(Mesh->GetBoneLocation(TEXT("pelvis")));
		DevToolsReport(FString::Printf(TEXT("Body: stamina %.1f fatigue %.2f strength %.3f athletism %.3f balance %.2f ragdoll %d pelvis %.0f %.0f %.0f"), Player->Stats->GetStamina(), Player->Stats->GetFatigue(), Player->Stats->Strength, Player->Stats->Athletism,
			Player->Balance ? Player->Balance->GetBalance() : 1.f, Player->Balance && Player->Balance->IsRagdoll() ? 1 : 0, PelvisLocal.X, PelvisLocal.Y, PelvisLocal.Z));
	}
	const auto LegBend = [Mesh](const TCHAR* Thigh, const TCHAR* Calf, const TCHAR* Foot)
	{
		const FVector Knee = Mesh->GetBoneLocation(Calf);
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct((Knee - Mesh->GetBoneLocation(Thigh)).GetSafeNormal(), (Mesh->GetBoneLocation(Foot) - Knee).GetSafeNormal()), -1.0, 1.0)));
	};
	if (Player->Combat)
	{
		DevToolsReport(FString::Printf(TEXT("Grip joint force %.0f, half-sword %d"), Player->Combat->GetGripJointForce(), Player->Combat->IsHalfSwording() ? 1 : 0));
	}
	DevToolsReport(FString::Printf(TEXT("Knees bent %.1f %.1f deg"), LegBend(TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l")), LegBend(TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"))));
	for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
	{
		// Where the inside of the hand looks, and how much of that is towards the middle of the body.
		const TCHAR* PalmSuffix = Hand == EAedirHand::Left ? TEXT("_l") : TEXT("_r");
		const auto PalmBone = [Mesh, PalmSuffix](const TCHAR* Bone) { return Mesh->GetBoneLocation(FName(*FString::Printf(TEXT("%s%s"), Bone, PalmSuffix))); };
		const FVector PalmWrist = PalmBone(TEXT("hand"));
		const FVector PalmFacing = FVector::CrossProduct(PalmBone(TEXT("index_01")) - PalmBone(TEXT("pinky_01")), PalmBone(TEXT("middle_01")) - PalmWrist).GetSafeNormal() * (Hand == EAedirHand::Left ? 1.0 : -1.0);
		const FVector PalmLocal = Player->GetActorTransform().InverseTransformVectorNoScale(PalmFacing);
		const FVector WristLocal = Player->GetActorTransform().InverseTransformPositionNoScale(PalmWrist);
		DevToolsReport(FString::Printf(TEXT("Palm %s at %.0f %.0f %.0f looks %.2f %.2f %.2f, towards body %.2f"), PalmSuffix, WristLocal.X, WristLocal.Y, WristLocal.Z, PalmLocal.X, PalmLocal.Y, PalmLocal.Z, FVector::DotProduct(PalmLocal, FVector(-WristLocal.X, -WristLocal.Y, 0.0).GetSafeNormal())));

		const AAedirItemActor* Item = Player->Interaction->GetHeldItem(Hand);
		if (!Item)
		{
			continue;
		}

		const TCHAR* Suffix = Hand == EAedirHand::Left ? TEXT("_l") : TEXT("_r");
		const auto BoneWorld = [Mesh, Suffix](const TCHAR* Bone) { return Mesh->GetBoneLocation(FName(*FString::Printf(TEXT("%s%s"), Bone, Suffix))); };
		const FVector Wrist = BoneWorld(TEXT("hand"));
		const FVector Knuckles = BoneWorld(TEXT("index_01")) - BoneWorld(TEXT("pinky_01"));
		const FVector ToMiddle = BoneWorld(TEXT("middle_01")) - Wrist;
		FVector Normal = FVector::CrossProduct(Knuckles, ToMiddle).GetSafeNormal();
		if (FVector::DotProduct(Normal, BoneWorld(TEXT("thumb_01")) - Wrist) < 0.0)
		{
			Normal = -Normal;
		}
		const FVector Palm = Wrist + ToMiddle * AAedirItemActor::HandGripPalmShare + Normal * AAedirItemActor::HandGripPalmDepthCm;
		const FVector Axis = Item->GetActorForwardVector();
		const FVector FromItem = Palm - Item->GetActorLocation();
		const double AlongItem = FVector::DotProduct(FromItem, Axis);
		const double OffAxis = (FromItem - Axis * AlongItem).Size();
		const FVector Local = Player->GetActorTransform().InverseTransformPositionNoScale(Palm);
		const double KnucklesToBlade = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Knuckles.GetSafeNormal(), Axis), -1.0, 1.0)));
		const FVector ElbowWorld = BoneWorld(TEXT("lowerarm"));
		const FVector ElbowLocal = Player->GetActorTransform().InverseTransformPositionNoScale(ElbowWorld);
		const double ForearmToBlade = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct((Wrist - ElbowWorld).GetSafeNormal(), Axis), -1.0, 1.0)));
		// How far the hand has turned against the forearm since the last report, and how far around the forearm.
		const FName HandBone(*FString::Printf(TEXT("hand%s"), Suffix));
		const FName ForearmBone(*FString::Printf(TEXT("lowerarm%s"), Suffix));
		const FQuat WristNow = Mesh->GetBoneQuaternion(ForearmBone).Inverse() * Mesh->GetBoneQuaternion(HandBone);
		static FQuat LastWrist[2] = { FQuat::Identity, FQuat::Identity };
		const int32 HandSlot = Hand == EAedirHand::Left ? 0 : 1;
		const float WristTurn = FMath::RadiansToDegrees(static_cast<float>(LastWrist[HandSlot].AngularDistance(WristNow)));
		LastWrist[HandSlot] = WristNow;
		DevToolsReport(FString::Printf(TEXT("%s hand on %s: carrier=%d along=%.1f offAxis=%.1f knuckleAngle=%.0f palm local %.0f %.0f %.0f bladePitch=%.0f bladeYaw=%.0f wrist=%.0f turn=%.0f elbow local %.0f %.0f %.0f"),
			Hand == EAedirHand::Left ? TEXT("Left") : TEXT("Right"), *Item->ItemName.ToString(), Item->HeldHand == Hand ? 1 : 0, AlongItem, OffAxis, KnucklesToBlade,
			Local.X, Local.Y, Local.Z, Axis.Rotation().Pitch, FRotator::NormalizeAxis(Axis.Rotation().Yaw - Player->GetActorRotation().Yaw), ForearmToBlade, WristTurn, ElbowLocal.X, ElbowLocal.Y, ElbowLocal.Z));
		// Where the model itself really ends along the same axis, every part of it: the pommel end and the point.
		double Low = 1e9;
		double High = -1e9;
		TArray<UStaticMeshComponent*> Parts;
		Item->GetComponents<UStaticMeshComponent>(Parts);
		for (const UStaticMeshComponent* Part : Parts)
		{
			if (!Part || !Part->GetStaticMesh() || !Part->IsVisible())
			{
				continue;
			}
			const FBox Box = Part->GetStaticMesh()->GetBoundingBox();
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector P((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
				const double A = FVector::DotProduct(Part->GetComponentTransform().TransformPosition(P) - Item->GetActorLocation(), Axis);
				Low = FMath::Min(Low, A);
				High = FMath::Max(High, A);
			}
		}
		DevToolsReport(FString::Printf(TEXT("  %s model along the item: %.1f .. %.1f"), *Item->ItemName.ToString(), Low, High));
		if (Player->Combat)
		{
			DevToolsReport(FString::Printf(TEXT("  arm %s"), *Player->Combat->DevDescribeArm(Hand)));
		}
		// Where the face and the chest look, against the body's own forward; and which foot is ahead.
		const float BodyYaw = static_cast<float>(Player->GetActorRotation().Yaw);
		const auto FacingYaw = [Mesh, BodyYaw](const TCHAR* Bone, const TCHAR* Ahead)
		{
			const FVector Look = (Mesh->GetBoneLocation(FName(Ahead)) - Mesh->GetBoneLocation(FName(Bone))).GetSafeNormal2D();
			return FRotator::NormalizeAxis(static_cast<float>(Look.Rotation().Yaw) - BodyYaw);
		};
		const FVector Forward = Player->GetActorForwardVector().GetSafeNormal2D();
		const double LeftAhead = FVector::DotProduct(Mesh->GetBoneLocation(TEXT("foot_l")) - Player->GetActorLocation(), Forward);
		const double RightAhead = FVector::DotProduct(Mesh->GetBoneLocation(TEXT("foot_r")) - Player->GetActorLocation(), Forward);
		const FVector ShoulderLine = Mesh->GetBoneLocation(TEXT("upperarm_r")) - Mesh->GetBoneLocation(TEXT("upperarm_l"));
		const float ChestYaw = FRotator::NormalizeAxis(static_cast<float>(FVector::CrossProduct(FVector::UpVector, ShoulderLine).GetSafeNormal2D().Rotation().Yaw) - BodyYaw);
		const FVector EyeLine = Mesh->GetBoneLocation(Mesh->GetBoneIndex(TEXT("FACIAL_R_Eye")) != INDEX_NONE ? FName(TEXT("FACIAL_R_Eye")) : FName(TEXT("head"))) - Mesh->GetBoneLocation(Mesh->GetBoneIndex(TEXT("FACIAL_L_Eye")) != INDEX_NONE ? FName(TEXT("FACIAL_L_Eye")) : FName(TEXT("neck_01")));
		const FTransform HeadT = Mesh->GetBoneTransform(Mesh->GetBoneIndex(TEXT("head")));
		const float HeadYawY = FRotator::NormalizeAxis(static_cast<float>(HeadT.GetUnitAxis(EAxis::Y).Rotation().Yaw) - BodyYaw);
		(void)EyeLine;
		(void)FacingYaw;
		const FAedirGaitState& Gait = Player->Gait->GetGaitState();
		DevToolsReport(FString::Printf(TEXT("  facing: chest %.0f, head axis %.0f; feet ahead L %.0f R %.0f (lead %s); pose spine twist %.0f pelvis yaw %.0f neck %.0f head %.0f"), ChestYaw, HeadYawY, LeftAhead, RightAhead, LeftAhead > RightAhead ? TEXT("left") : TEXT("right"),
			Gait.SpineTwistYaw, Gait.PelvisRotation.Yaw, Gait.NeckLookRotation.Yaw, Gait.HeadLookRotation.Yaw));
		DevToolsReport(FString::Printf(TEXT("  view yaw %.0f, body yaw %.0f, view relative to body %.0f"), Player->GetControlRotation().Yaw, BodyYaw, FRotator::NormalizeAxis(Player->GetControlRotation().Yaw - BodyYaw)));
		if (UAedirProceduralAnimInstance* Anim = Cast<UAedirProceduralAnimInstance>(Player->GetMesh()->GetAnimInstance()))
		{
			// The right hand's blade through the pose: asked, after the arm, after the wrist, in the body's frame.
			FString Stages;
			for (int32 Stage = 0; Stage < 3; ++Stage)
			{
				const FRotator StageLocal = Player->GetActorTransform().InverseTransformVectorNoScale(Anim->DevGetPoseBlade(Stage, 1)).Rotation();
				Stages += FString::Printf(TEXT(" p%.0f y%.0f"), StageLocal.Pitch, StageLocal.Yaw);
			}
			DevToolsReport(FString::Printf(TEXT("  pose blade right:%s"), *Stages));
			// How far each physical hand is turned from its pose, and about which axis of the hand.
			for (int32 Slot = 0; Slot < 2; ++Slot)
			{
				const FQuat Physical = Player->GetMesh()->GetBoneQuaternion(Slot == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r")));
				const FQuat Delta = Anim->DevGetPoseHand(Slot).Inverse() * Physical;
				FVector HandTurnAxis;
				float OffAngle;
				Delta.ToAxisAndAngle(HandTurnAxis, OffAngle);
				const float LowerError = FMath::RadiansToDegrees(static_cast<float>(Anim->DevGetPoseHand(Slot).AngularDistance(Physical)));
				DevToolsReport(FString::Printf(TEXT("  hand %s off its pose by %.0f deg about hand axis %.2f %.2f %.2f"), Slot == 0 ? TEXT("left") : TEXT("right"), LowerError, HandTurnAxis.X, HandTurnAxis.Y, HandTurnAxis.Z));
			}
		}
	}

	for (const AAedirItemActor* Item : Player->Interaction->GetWaistItemsCopy())
	{
		if (Item)
		{
			const FVector Axis = Player->GetActorTransform().InverseTransformVectorNoScale(Item->GetActorForwardVector());
			DevToolsReport(FString::Printf(TEXT("Belt %s: axis local %.2f %.2f %.2f"), *Item->ItemName.ToString(), Axis.X, Axis.Y, Axis.Z));
		}
	}

	for (TActorIterator<AAedirItemActor> It(World); It; ++It)
	{
		if (!It->IsHeld())
		{
			const FVector Offset = It->GetActorLocation() - Capsule;
			DevToolsReport(FString::Printf(TEXT("Loose %s: %.1f kg at %.0f cm speed %.0f"), *It->ItemName.ToString(), It->Weight, Offset.Size2D(), It->GetVelocity().Size()));
		}
	}
}

void UAedirDevTools::PlaceItem(AAedirPlayerCharacter* Player, const FString& Args)
{
	// Lays a catalog item on the floor at an offset from the feet, to test a grab at an exact distance.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	UWorld* World = Player->GetWorld();
	if (Tokens.Num() < 3 || !World || !UAedirItemCatalog::Find(FName(*Tokens[0])))
	{
		DevToolsReport(TEXT("Usage: PlaceItem <Id> <forward cm> <right cm> [up cm from the feet, 20] [hips: below the hips instead, by up cm]"));
		return;
	}

	const float Up = Tokens.IsValidIndex(3) ? FCString::Atof(*Tokens[3]) : 20.f;
	FVector Location = Player->GetActorLocation()
		+ Player->GetActorForwardVector() * FCString::Atof(*Tokens[1])
		+ Player->GetActorRightVector() * FCString::Atof(*Tokens[2])
		- FVector(0.f, 0.f, Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - Up);
	// "hips": straight under where the hips are, as they lie, to put something under a body that is down.
	if (Tokens.IsValidIndex(4) && Tokens[4] == TEXT("hips") && Player->GetMesh())
	{
		const FVector Hips = Player->GetMesh()->GetBoneLocation(TEXT("pelvis"));
		Location = FVector(Hips.X + FCString::Atof(*Tokens[1]), Hips.Y + FCString::Atof(*Tokens[2]), Hips.Z - Up);
	}
	if (AAedirCatalogItem::SpawnCatalogItem(World, FName(*Tokens[0]), FTransform(DevToolsFlatYaw(Player), Location)))
	{
		DevToolsReport(FString::Printf(TEXT("Placed %s"), *Tokens[0]));
	}
}

void UAedirDevTools::ReachTest(AAedirPlayerCharacter* Player, const FString& Args)
{
	// A delay in seconds lets a freshly spawned item land first.
	const TArray<FString> Tokens = DevToolsTokens(Args);
	const float Delay = Tokens.IsValidIndex(0) ? FCString::Atof(*Tokens[0]) : 0.f;
	const bool bBothHands = Tokens.IsValidIndex(1) && FCString::Atoi(*Tokens[1]) != 0;
	FTimerHandle ReachTimer;
	Player->GetWorldTimerManager().SetTimer(ReachTimer, FTimerDelegate::CreateWeakLambda(Player, [Player, bBothHands]()
	{
		if (Player->Interaction)
		{
			Player->Interaction->StartReach(EAedirHand::Right);
			if (bBothHands)
			{
				Player->Interaction->StartReach(EAedirHand::Left);
			}
			DevToolsReport(TEXT("Right hand reaching"));
		}
	}), FMath::Max(Delay, 0.01f), false);
}

void UAedirDevTools::PlaceWall(AAedirPlayerCharacter* Player, const FString& Args)
{
	// A fixed block of stone this far ahead of the player (cm), across its way, chest high, to strike.
	UWorld* World = Player->GetWorld();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!World || !Cube)
	{
		DevToolsReport(TEXT("PlaceWall: no cube"));
		return;
	}
	const float Ahead = Args.IsEmpty() ? 70.f : FCString::Atof(*Args);
	const FVector Forward = Player->GetActorForwardVector().GetSafeNormal2D();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Name = MakeUniqueObjectName(World->GetCurrentLevel(), AStaticMeshActor::StaticClass(), TEXT("AedirPlacedWall"));
	AStaticMeshActor* Wall = World->SpawnActor<AStaticMeshActor>(Player->GetActorLocation() + Forward * (Ahead + 10.f) + FVector(0.f, 0.f, 20.f), Forward.Rotation(), Params);
	if (!Wall)
	{
		return;
	}
	Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	Wall->GetStaticMeshComponent()->SetStaticMesh(Cube);
	Wall->SetActorScale3D(FVector(0.2f, 2.f, 2.5f));
	Wall->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
	DevToolsReport(FString::Printf(TEXT("PlaceWall: a wall %.0f cm ahead"), Ahead));
}

void UAedirDevTools::FaceTree(AAedirPlayerCharacter* Player, const FString& Args)
{
	// The player stands this far (cm) from the middle of the nearest tree's trunk, facing it, the trunk turned this many
	// degrees off straight ahead (to the right for more than 0).
	UWorld* World = Player->GetWorld();
	TArray<FString> Parts;
	Args.ParseIntoArrayWS(Parts);
	const float Away = Parts.Num() > 0 ? FCString::Atof(*Parts[0]) : 110.f;
	const float OffDegrees = Parts.Num() > 1 ? FCString::Atof(*Parts[1]) : 0.f;
	const UCapsuleComponent* Nearest = nullptr;
	for (TObjectIterator<UCapsuleComponent> It; It; ++It)
	{
		// A tree's trunk is a standing capsule that stops all, and belongs to no body.
		if (It->GetWorld() != World || !It->IsRegistered() || Cast<APawn>(It->GetOwner()) || It->GetCollisionProfileName() != FName(TEXT("BlockAll")) || (It->GetScaledCapsuleHalfHeight() < 150.f && !It->ComponentHasTag(TEXT("AedirTrunk"))))
		{
			continue;
		}
		if (!Nearest || FVector::DistSquared2D(It->GetComponentLocation(), Player->GetActorLocation()) < FVector::DistSquared2D(Nearest->GetComponentLocation(), Player->GetActorLocation()))
		{
			Nearest = *It;
		}
	}
	if (!World || !Nearest)
	{
		DevToolsReport(TEXT("FaceTree: no tree"));
		return;
	}
	const FVector Trunk = Nearest->GetComponentLocation();
	const FVector From = (Player->GetActorLocation() - Trunk).GetSafeNormal2D();
	const FVector Stand = Trunk + (From.IsNearlyZero() ? FVector::BackwardVector : From) * Away;
	const float Yaw = static_cast<float>((Trunk - Stand).Rotation().Yaw) - OffDegrees;
	Player->WarpTo(static_cast<float>(Stand.X) / 100.f, static_cast<float>(Stand.Y) / 100.f, Yaw);
	DevToolsReport(FString::Printf(TEXT("FaceTree: trunk %s radius %.0f cm, standing %.0f cm off it, yaw %.0f"), *Trunk.ToCompactString(), Nearest->GetScaledCapsuleRadius(), Away, Yaw));
}

void UAedirDevTools::CrouchTest(AAedirPlayerCharacter* Player, const FString& Args)
{
	if (Player->bIsCrouched)
	{
		Player->UnCrouch();
	}
	else
	{
		Player->Crouch();
	}
	DevToolsReport(Player->bIsCrouched ? TEXT("Crouching") : TEXT("Standing"));
}

void UAedirDevTools::FallTest(AAedirPlayerCharacter* Player, const FString& Args)
{
	const float Height = Args.IsEmpty() ? 300.f : FMath::Clamp(FCString::Atof(*Args), 20.f, 5000.f);
	Player->SetActorLocation(Player->GetActorLocation() + FVector(0.f, 0.f, Height), false, nullptr, ETeleportType::TeleportPhysics);
	DevToolsReport(FString::Printf(TEXT("Dropping from %.0f cm"), Height));
}

namespace
{
	// The dev commands that have no key of their own on the player, reached from the console as aedir.<name> <args>.
	void RunPlayerDevCommand(UWorld* World, const TCHAR* Command, const TArray<FString>& Args)
	{
		for (TActorIterator<AAedirPlayerCharacter> Iterator(World); Iterator; ++Iterator)
		{
			UAedirDevTools::Execute(*Iterator, Command, FString::Join(Args, TEXT(" ")));
			return;
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAedirClearDead(TEXT("aedir.ClearDead"), TEXT("Takes the dead bodies away with whatever hangs on them."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { RunPlayerDevCommand(World, TEXT("ClearDead"), Args); }));

	FAutoConsoleCommandWithWorldAndArgs CmdAedirTrunkInfo(TEXT("aedir.TrunkInfo"), TEXT("Logs the player's hips, shoulders and waist turn from the bones: <label>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { RunPlayerDevCommand(World, TEXT("TrunkInfo"), Args); }));
}

#endif

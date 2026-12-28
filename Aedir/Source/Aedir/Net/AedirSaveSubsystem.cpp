#include "Net/AedirSaveSubsystem.h"

#include "Items/AedirCatalogItem.h"
#include "Items/AedirClothSoilComponent.h"
#include "Npc/AedirNpc.h"

#include "Aedir.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Effects/AedirBladeNotchComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "HUD/AedirMarkerSubsystem.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "Net/AedirSaveGame.h"
#include "UI/AedirJournalSubsystem.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSubsystem.h"
#include "World/AedirOffscreenSubsystem.h"

namespace
{
	const TCHAR* const AedirSaveDefaultPlayMap = TEXT("Lvl_AedirTest");
	constexpr int32 SaveSubsystemUserIndex = 0;
	constexpr float SaveSubsystemRestoreWeatherSeconds = 0.1f;
	constexpr double SaveSubsystemLocationRadiusCm = 20000.0;
	const TCHAR* const SaveSubsystemSlotPrefix = TEXT("Save_");

	// The nicks in an item's edge, as saved; none for an item that never took one.
	TArray<FAedirBladeNotch> SaveSubsystemNotchesOf(const AAedirItemActor* Item)
	{
		const UAedirBladeNotchComponent* Notches = Item ? Item->FindComponentByClass<UAedirBladeNotchComponent>() : nullptr;
		return Notches ? Notches->GetNotches() : TArray<FAedirBladeNotch>();
	}

	void SaveSubsystemSetNotches(AAedirItemActor* Item, const TArray<FAedirBladeNotch>& Notches)
	{
		if (Item && !Notches.IsEmpty())
		{
			if (UAedirBladeNotchComponent* Component = UAedirBladeNotchComponent::FindOrAdd(Item))
			{
				Component->SetNotches(Notches);
			}
		}
	}
	const TCHAR* const SaveSubsystemFileExtension = TEXT(".sav");
	const TCHAR* const SaveSubsystemMapPrefix = TEXT("Lvl_");

	// The closest discovered place around the player, otherwise the level name without its prefix.
	FString SaveSubsystemFindLocationName(const UWorld* World, const APawn* Pawn, const FString& MapName)
	{
		const UAedirMarkerSubsystem* Markers = World ? World->GetSubsystem<UAedirMarkerSubsystem>() : nullptr;
		if (Markers && Pawn)
		{
			const FAedirMapMarker* Closest = nullptr;
			double ClosestDistance = SaveSubsystemLocationRadiusCm;
			for (const FAedirMapMarker& Marker : Markers->GetMarkers())
			{
				const double Distance = FVector::Dist2D(Marker.Location, Pawn->GetActorLocation());
				if (Marker.Type == EAedirMarkerType::Area && Marker.bDiscovered && Distance < ClosestDistance)
				{
					ClosestDistance = Distance;
					Closest = &Marker;
				}
			}
			if (Closest)
			{
				return Closest->Label.ToString();
			}
		}

		return MapName.StartsWith(SaveSubsystemMapPrefix) ? MapName.RightChop(FCString::Strlen(SaveSubsystemMapPrefix)) : MapName;
	}

	FAedirCreatureSave SaveSubsystemMakeCreatureSave(const FString& PlayerKey, const AAedirCreature* Creature)
	{
		FAedirCreatureSave Result;
		Result.PlayerKey = PlayerKey;
		Result.Transform = Creature->GetActorTransform();
		Result.GroupId = Creature->GroupId;
		Result.RaceId = Creature->RaceId;

		if (const UAedirStatsComponent* Stats = Creature->Stats.Get())
		{
			// Senseless is not dead: a body with no health left that lives is kept with a little.
			Result.Health = Stats->IsDead() ? 0.f : FMath::Max(Stats->GetHealth(), 1.f);
			Result.Blood = Stats->IsDead() ? 0.f : FMath::Max(Stats->GetBlood(), 1.f);
			Result.MaxHealth = Stats->GetMaxHealth();
			Result.Mana = Stats->GetMana();
			Result.MaxMana = Stats->GetMaxMana();
			Result.Stamina = Stats->GetStamina();
			Result.MaxStamina = Stats->GetBaseMaxStamina();
			Result.Strength = Stats->Strength;
			Result.Athletism = Stats->Athletism;
			Result.Hunger = Stats->GetHunger();
			Result.Thirst = Stats->GetThirst();

			const int32 SkillCount = static_cast<int32>(EAedirSkill::Count);
			Result.Skills.SetNumZeroed(SkillCount);
			for (int32 Index = 0; Index < SkillCount; ++Index)
			{
				Result.Skills[Index] = Stats->GetSkill(static_cast<EAedirSkill>(Index));
			}
		}

		if (const UAedirClothSoilComponent* Soil = Creature->ClothSoil.Get())
		{
			Soil->GetSoilState(Result.ClothWetness, Result.ClothDirt, Result.ClothMudShare);
		}

		if (const UAedirInteractionComponent* Interaction = Creature->Interaction.Get())
		{
			const AAedirItemActor* LeftItem = Interaction->GetHeldItem(EAedirHand::Left);
			const AAedirItemActor* RightItem = Interaction->GetHeldItem(EAedirHand::Right);

			// Two-handed items are held by both hands; only the left entry is stored so they are restored once.
			const auto CatalogIdOf = [](const AAedirItemActor* Item)
			{
				const AAedirCatalogItem* Catalog = Cast<AAedirCatalogItem>(Item);
				return Catalog ? Catalog->CatalogId : FName();
			};
			Result.LeftHandId = CatalogIdOf(LeftItem);
			Result.RightHandId = RightItem != LeftItem ? CatalogIdOf(RightItem) : FName();
			Result.LeftHandItem = LeftItem ? TSoftClassPtr<AAedirItemActor>(LeftItem->GetClass()) : TSoftClassPtr<AAedirItemActor>();
			Result.RightHandItem = (RightItem && RightItem != LeftItem) ? TSoftClassPtr<AAedirItemActor>(RightItem->GetClass()) : TSoftClassPtr<AAedirItemActor>();
			Result.LeftHandNotches = SaveSubsystemNotchesOf(LeftItem);
			Result.RightHandNotches = RightItem != LeftItem ? SaveSubsystemNotchesOf(RightItem) : TArray<FAedirBladeNotch>();

			const TArray<AAedirItemActor*> WaistItems = Interaction->GetWaistItemsCopy();
			Result.WaistItems.SetNum(WaistItems.Num());
			Result.WaistIds.SetNum(WaistItems.Num());
			for (int32 Index = 0; Index < WaistItems.Num(); ++Index)
			{
				Result.WaistItems[Index] = WaistItems[Index] ? TSoftClassPtr<AAedirItemActor>(WaistItems[Index]->GetClass()) : TSoftClassPtr<AAedirItemActor>();
				Result.WaistIds[Index] = CatalogIdOf(WaistItems[Index]);
			}
		}

		return Result;
	}

	AAedirItemActor* SaveSubsystemSpawnItem(UWorld* World, const TSoftClassPtr<AAedirItemActor>& ItemClass, const FTransform& Transform, FName CatalogId = FName())
	{
		if (World && !CatalogId.IsNone())
		{
			return AAedirCatalogItem::SpawnCatalogItem(World, CatalogId, Transform);
		}

		UClass* Class = ItemClass.LoadSynchronous();
		if (!World || !Class || !Class->IsChildOf(AAedirItemActor::StaticClass()))
		{
			return nullptr;
		}

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<AAedirItemActor>(Class, Transform, SpawnParameters);
	}
}

FString AedirSaveSlots::MakeSlotName(int32 Number)
{
	return FString::Printf(TEXT("%s%03d"), SaveSubsystemSlotPrefix, Number);
}

int32 AedirSaveSlots::ParseSlotNumber(const FString& Slot)
{
	if (!Slot.StartsWith(SaveSubsystemSlotPrefix, ESearchCase::CaseSensitive))
	{
		return INDEX_NONE;
	}

	const FString Digits = Slot.RightChop(FCString::Strlen(SaveSubsystemSlotPrefix));
	if (Digits.IsEmpty() || !Digits.IsNumeric() || Digits.Contains(TEXT(".")) || Digits.Contains(TEXT("-")))
	{
		return INDEX_NONE;
	}

	const int32 Number = FCString::Atoi(*Digits);
	return Number > 0 ? Number : INDEX_NONE;
}

FString AedirSaveSlots::NextSlotName(const TArray<FString>& ExistingSlots)
{
	int32 Highest = 0;
	for (const FString& Slot : ExistingSlots)
	{
		Highest = FMath::Max(Highest, ParseSlotNumber(Slot));
	}
	return MakeSlotName(Highest + 1);
}

FString AedirSaveSlots::SlotFromFileName(const FString& FileName)
{
	return FileName.EndsWith(SaveSubsystemFileExtension, ESearchCase::IgnoreCase)
		? FileName.LeftChop(FCString::Strlen(SaveSubsystemFileExtension))
		: FString();
}

FString AedirSaveSlots::MakeDisplayName(const FString& Slot)
{
	if (Slot == QuickSaveSlot)
	{
		return TEXT("Quick Save");
	}

	const int32 Number = ParseSlotNumber(Slot);
	return Number != INDEX_NONE ? FString::Printf(TEXT("Save %d"), Number) : Slot;
}

void AedirSaveSlots::SortNewestFirst(TArray<FAedirSaveInfo>& Saves)
{
	Saves.StableSort([](const FAedirSaveInfo& A, const FAedirSaveInfo& B)
	{
		return A.Timestamp != B.Timestamp ? A.Timestamp > B.Timestamp : A.Slot > B.Slot;
	});
}

FString AedirSaveSlots::MakeSummary(int32 PlayerLevel, const FString& Location)
{
	if (PlayerLevel > 0 && !Location.IsEmpty())
	{
		return FString::Printf(TEXT("Level %d  -  %s"), PlayerLevel, *Location);
	}
	return PlayerLevel > 0 ? FString::Printf(TEXT("Level %d"), PlayerLevel) : Location;
}

FString AedirSaveSlots::FormatTimestamp(const FDateTime& Time)
{
	return Time.ToString(TEXT("%Y-%m-%d  %H:%M"));
}

void UAedirSaveSubsystem::Deinitialize()
{
	StopAutosave();

	Super::Deinitialize();
}

bool UAedirSaveSubsystem::SaveWorld(const FString& Slot)
{
	UWorld* World = GetWorld();
	if (!World || Slot.IsEmpty() || World->GetNetMode() == NM_Client)
	{
		return false;
	}

	UAedirSaveGame* Save = Cast<UAedirSaveGame>(UGameplayStatics::CreateSaveGameObject(UAedirSaveGame::StaticClass()));
	if (!Save)
	{
		return false;
	}

	Save->SaveVersion = UAedirSaveGame::CurrentSaveVersion;
	Save->Timestamp = FDateTime::UtcNow();
	Save->MapName = UGameplayStatics::GetCurrentLevelName(World);
	Save->WorldSeconds = World->GetTimeSeconds();

	if (UAedirWeatherSubsystem* WeatherSubsystem = World->GetSubsystem<UAedirWeatherSubsystem>())
	{
		if (const AAedirWeatherManager* Manager = WeatherSubsystem->GetManager())
		{
			Save->Weather = Manager->GetWeather();
		}
	}

	for (FConstPlayerControllerIterator Iterator = World->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		const APlayerController* PlayerController = Iterator->Get();
		const AAedirCreature* Creature = PlayerController ? Cast<AAedirCreature>(PlayerController->GetPawn()) : nullptr;
		// A guest's character belongs to the guest's own save. The story and the world belong to the host's.
		if (Creature && PlayerController->IsLocalController())
		{
			Save->Players.Add(SaveSubsystemMakeCreatureSave(MakePlayerKey(PlayerController), Creature));

			// The list entry describes the first player, which is the host in a shared world.
			if (Save->Players.Num() == 1)
			{
				Save->PlayerLevel = Creature->Stats ? UAedirJournalSubsystem::GetCharacterLevel(Creature->Stats.Get()) : 0;
				Save->LocationName = SaveSubsystemFindLocationName(World, Creature, Save->MapName);
			}
		}
	}

	for (TActorIterator<AAedirItemActor> Iterator(World); Iterator; ++Iterator)
	{
		const AAedirItemActor* Item = *Iterator;
		if (!Item || Item->IsHeld() || Item->IsActorBeingDestroyed())
		{
			continue;
		}

		FAedirItemSave ItemSave;
		ItemSave.ItemClass = TSoftClassPtr<AAedirItemActor>(Item->GetClass());
		ItemSave.Transform = Item->GetActorTransform();
		if (const AAedirCatalogItem* Catalog = Cast<AAedirCatalogItem>(Item))
		{
			ItemSave.CatalogId = Catalog->CatalogId;
		}
		const float SaveNow = static_cast<float>(World->GetTimeSeconds());
		for (FAedirBloodStain Stain : Item->Stains)
		{
			Stain.ShedTime -= SaveNow;
			Stain.WoundId = 0;
			ItemSave.Stains.Add(Stain);
		}
		for (FAedirClothCut Cut : Item->ClothCuts)
		{
			Cut.WoundId = 0;
			ItemSave.Cuts.Add(Cut);
		}
		ItemSave.Notches = SaveSubsystemNotchesOf(Item);
		Save->LooseItems.Add(ItemSave);
	}

	for (TActorIterator<AAedirNpc> Iterator(World); Iterator; ++Iterator)
	{
		const AAedirNpc* Npc = *Iterator;
		FAedirNpcSave& NpcSave = Save->Npcs.AddDefaulted_GetRef();
		NpcSave.Name = Npc->NpcName.ToString();
		NpcSave.Transform = Npc->GetActorTransform();
		// Someone on an errand when the game was saved waits where they got to.
		NpcSave.Order = static_cast<uint8>(Npc->Order == EAedirNpcOrder::GoingTo ? EAedirNpcOrder::Waiting : Npc->Order);
		Npc->CollectGear(NpcSave.Gear);
		NpcSave.bGearSaved = true;
		if (const UAedirClothSoilComponent* Soil = Npc->ClothSoil.Get())
		{
			Soil->GetSoilState(NpcSave.ClothWetness, NpcSave.ClothDirt, NpcSave.ClothMudShare);
		}
		if (Npc->Stats)
		{
			NpcSave.Health = Npc->Stats->GetHealth();
			NpcSave.Hunger = Npc->Stats->GetHunger();
			NpcSave.Thirst = Npc->Stats->GetThirst();
			NpcSave.bDead = Npc->Stats->IsDead();
		}
		for (const FAedirNpcRelationship& Relation : Npc->Relationships)
		{
			NpcSave.RelationKeys.Add(Relation.PlayerKey);
			NpcSave.RelationValues.Add(Relation.Value);
		}
	}

	if (UAedirOffscreenSubsystem* Offscreen = World->GetSubsystem<UAedirOffscreenSubsystem>())
	{
		Offscreen->WriteSave(Save->Offscreen);
	}

	if (!UGameplayStatics::SaveGameToSlot(Save, Slot, SaveSubsystemUserIndex))
	{
		UE_LOG(LogAedir, Warning, TEXT("Save to slot %s failed"), *Slot);
		return false;
	}

	UE_LOG(LogAedir, Log, TEXT("Saved world to slot %s: %d players, %d loose items"), *Slot, Save->Players.Num(), Save->LooseItems.Num());
	return true;
}

bool UAedirSaveSubsystem::LoadWorld(const FString& Slot)
{
	UWorld* World = GetWorld();
	if (!World || Slot.IsEmpty() || World->GetNetMode() == NM_Client)
	{
		return false;
	}

	if (!UGameplayStatics::DoesSaveGameExist(Slot, SaveSubsystemUserIndex))
	{
		UE_LOG(LogAedir, Warning, TEXT("Load failed: slot %s does not exist"), *Slot);
		return false;
	}

	const UAedirSaveGame* Save = Cast<UAedirSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, SaveSubsystemUserIndex));
	if (!Save)
	{
		UE_LOG(LogAedir, Warning, TEXT("Load failed: slot %s is not an Aedir save"), *Slot);
		return false;
	}

	if (Save->SaveVersion != UAedirSaveGame::CurrentSaveVersion)
	{
		UE_LOG(LogAedir, Warning, TEXT("Load failed: slot %s has save version %d, expected %d"), *Slot, Save->SaveVersion, UAedirSaveGame::CurrentSaveVersion);
		return false;
	}

	const FString CurrentMapName = UGameplayStatics::GetCurrentLevelName(World);
	if (Save->MapName != CurrentMapName)
	{
		UE_LOG(LogAedir, Warning, TEXT("Load failed: slot %s was saved on map %s, current map is %s"), *Slot, *Save->MapName, *CurrentMapName);
		return false;
	}

	TArray<AAedirCreature*> Creatures;
	TArray<FString> Keys;
	for (FConstPlayerControllerIterator Iterator = World->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		const APlayerController* PlayerController = Iterator->Get();
		AAedirCreature* Creature = PlayerController ? Cast<AAedirCreature>(PlayerController->GetPawn()) : nullptr;
		if (Creature)
		{
			Creatures.Add(Creature);
			Keys.Add(MakePlayerKey(PlayerController));
		}
	}

	// Matching keys win. Creatures without a match take the first unused saved entry in index order.
	TArray<int32> Assignment;
	Assignment.Init(INDEX_NONE, Creatures.Num());
	TArray<bool> SaveUsed;
	SaveUsed.Init(false, Save->Players.Num());

	for (int32 CreatureIndex = 0; CreatureIndex < Creatures.Num(); ++CreatureIndex)
	{
		for (int32 SaveIndex = 0; SaveIndex < Save->Players.Num(); ++SaveIndex)
		{
			if (!SaveUsed[SaveIndex] && Save->Players[SaveIndex].PlayerKey == Keys[CreatureIndex])
			{
				Assignment[CreatureIndex] = SaveIndex;
				SaveUsed[SaveIndex] = true;
				break;
			}
		}
	}

	int32 NextUnusedSave = 0;
	for (int32 CreatureIndex = 0; CreatureIndex < Creatures.Num(); ++CreatureIndex)
	{
		if (Assignment[CreatureIndex] != INDEX_NONE)
		{
			continue;
		}

		while (NextUnusedSave < Save->Players.Num() && SaveUsed[NextUnusedSave])
		{
			++NextUnusedSave;
		}

		if (NextUnusedSave < Save->Players.Num())
		{
			Assignment[CreatureIndex] = NextUnusedSave;
			SaveUsed[NextUnusedSave] = true;
		}
	}

	// Collect everything that is about to be replaced: the connected creatures' hand and waist items, then all loose items.
	TArray<AAedirItemActor*> ItemsToDestroy;
	for (AAedirCreature* Creature : Creatures)
	{
		UAedirInteractionComponent* Interaction = Creature->Interaction.Get();
		if (!Interaction)
		{
			continue;
		}

		for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
		{
			if (AAedirItemActor* HeldItem = Interaction->GetHeldItem(Hand))
			{
				ItemsToDestroy.AddUnique(HeldItem);
			}
		}

		for (AAedirItemActor* WaistItem : Interaction->GetWaistItemsCopy())
		{
			if (WaistItem)
			{
				ItemsToDestroy.AddUnique(WaistItem);
			}
		}

		for (AAedirItemActor* StowedItem : Interaction->GetBackpackItemsCopy())
		{
			if (StowedItem)
			{
				ItemsToDestroy.AddUnique(StowedItem);
			}
		}

		Interaction->ReleaseAllItems();
	}

	for (TActorIterator<AAedirItemActor> Iterator(World); Iterator; ++Iterator)
	{
		AAedirItemActor* Item = *Iterator;
		if (Item && !Item->IsHeld())
		{
			ItemsToDestroy.AddUnique(Item);
		}
	}

	for (AAedirItemActor* Item : ItemsToDestroy)
	{
		if (IsValid(Item))
		{
			Item->Destroy();
		}
	}

	if (UAedirWeatherSubsystem* WeatherSubsystem = World->GetSubsystem<UAedirWeatherSubsystem>())
	{
		if (AAedirWeatherManager* Manager = WeatherSubsystem->GetManager())
		{
			Manager->SetWeather(Save->Weather, SaveSubsystemRestoreWeatherSeconds);
		}
	}

	for (TActorIterator<AAedirNpc> Iterator(World); Iterator; ++Iterator)
	{
		AAedirNpc* Npc = *Iterator;
		const FString NpcName = Npc->NpcName.ToString();
		const FAedirNpcSave* NpcSave = Save->Npcs.FindByPredicate([&NpcName](const FAedirNpcSave& Entry) { return Entry.Name == NpcName; });
		if (!NpcSave)
		{
			continue;
		}
		if (NpcSave->bDead)
		{
			Npc->Destroy();
			continue;
		}
		Npc->SetActorTransform(NpcSave->Transform, false, nullptr, ETeleportType::TeleportPhysics);
		Npc->Order = static_cast<EAedirNpcOrder>(NpcSave->Order);
		if (Npc->Order == EAedirNpcOrder::Following && Creatures.IsValidIndex(0))
		{
			Npc->Leader = Creatures[0];
		}
		if (NpcSave->bGearSaved)
		{
			Npc->RestoreGear(NpcSave->Gear);
		}
		if (UAedirClothSoilComponent* Soil = Npc->ClothSoil.Get(); Soil && !NpcSave->ClothDirt.IsEmpty())
		{
			Soil->SetSoilState(NpcSave->ClothWetness, NpcSave->ClothDirt, NpcSave->ClothMudShare);
		}
		Npc->Relationships.Reset();
		for (int32 Index = 0; Index < NpcSave->RelationKeys.Num() && Index < NpcSave->RelationValues.Num(); ++Index)
		{
			Npc->ChangeRelationship(NpcSave->RelationKeys[Index], NpcSave->RelationValues[Index]);
		}
		if (Npc->Stats)
		{
			Npc->Stats->SetNeeds(NpcSave->Hunger, NpcSave->Thirst);
		}
	}

	// The people the offscreen world keeps come back from their records, as bodies near a player and records elsewhere.
	if (UAedirOffscreenSubsystem* Offscreen = World->GetSubsystem<UAedirOffscreenSubsystem>())
	{
		Offscreen->ReadSave(Save->Offscreen);
	}

	for (const FAedirItemSave& ItemSave : Save->LooseItems)
	{
		AAedirItemActor* Item = SaveSubsystemSpawnItem(World, ItemSave.ItemClass, ItemSave.Transform, ItemSave.CatalogId);
		SaveSubsystemSetNotches(Item, ItemSave.Notches);
		if (Item && (!ItemSave.Stains.IsEmpty() || !ItemSave.Cuts.IsEmpty()))
		{
			const float LoadNow = static_cast<float>(World->GetTimeSeconds());
			Item->ClothCuts = ItemSave.Cuts;
			Item->Stains = ItemSave.Stains;
			for (FAedirBloodStain& Stain : Item->Stains)
			{
				Stain.ShedTime += LoadNow;
			}
			Item->RefreshStains();
		}
	}

	for (int32 CreatureIndex = 0; CreatureIndex < Creatures.Num(); ++CreatureIndex)
	{
		if (Assignment[CreatureIndex] == INDEX_NONE)
		{
			continue;
		}

		AAedirCreature* Creature = Creatures[CreatureIndex];
		const FAedirCreatureSave& CreatureSave = Save->Players[Assignment[CreatureIndex]];

		Creature->TeleportTo(CreatureSave.Transform.GetLocation(), CreatureSave.Transform.Rotator(), false, true);
		ApplyGuestSafeCharacter(Creature, CreatureSave);
		Creature->SetGroupId(CreatureSave.GroupId);
		if (!CreatureSave.RaceId.IsNone())
		{
			// The race sets the base stats first; the saved stats are applied on top of it below.
			Creature->SetRace(CreatureSave.RaceId);
		}

		if (UAedirStatsComponent* Stats = Creature->Stats.Get())
		{
			Stats->ApplySavedState(
				CreatureSave.Health,
				CreatureSave.MaxHealth,
				CreatureSave.Mana,
				CreatureSave.MaxMana,
				CreatureSave.Stamina,
				CreatureSave.MaxStamina,
				CreatureSave.Strength,
				CreatureSave.Athletism,
				CreatureSave.Skills,
				CreatureSave.Blood);
		}
		if (UAedirClothSoilComponent* Soil = Creature->ClothSoil.Get(); Soil && !CreatureSave.ClothDirt.IsEmpty())
		{
			Soil->SetSoilState(CreatureSave.ClothWetness, CreatureSave.ClothDirt, CreatureSave.ClothMudShare);
		}

		UAedirInteractionComponent* Interaction = Creature->Interaction.Get();
		if (!Interaction)
		{
			continue;
		}

		const FTransform SpawnTransform(FQuat::Identity, Creature->GetActorLocation());

		if (AAedirItemActor* LeftItem = SaveSubsystemSpawnItem(World, CreatureSave.LeftHandItem, SpawnTransform, CreatureSave.LeftHandId))
		{
			SaveSubsystemSetNotches(LeftItem, CreatureSave.LeftHandNotches);
			if (!Interaction->EquipImmediate(EAedirHand::Left, LeftItem))
			{
				LeftItem->Destroy();
			}
		}

		if (AAedirItemActor* RightItem = SaveSubsystemSpawnItem(World, CreatureSave.RightHandItem, SpawnTransform, CreatureSave.RightHandId))
		{
			SaveSubsystemSetNotches(RightItem, CreatureSave.RightHandNotches);
			if (!Interaction->EquipImmediate(EAedirHand::Right, RightItem))
			{
				RightItem->Destroy();
			}
		}

		for (int32 WaistIndex = 0; WaistIndex < CreatureSave.WaistItems.Num(); ++WaistIndex)
		{
			if (AAedirItemActor* WaistItem = SaveSubsystemSpawnItem(World, CreatureSave.WaistItems[WaistIndex], SpawnTransform, CreatureSave.WaistIds.IsValidIndex(WaistIndex) ? CreatureSave.WaistIds[WaistIndex] : FName()))
			{
				if (!Interaction->HolsterImmediate(WaistIndex, WaistItem))
				{
					WaistItem->Destroy();
				}
			}
		}
	}

	UE_LOG(LogAedir, Log, TEXT("Loaded world from slot %s: %d saved players, %d loose items"), *Slot, Save->Players.Num(), Save->LooseItems.Num());
	return true;
}

bool UAedirSaveSubsystem::DoesSaveExist(const FString& Slot) const
{
	return !Slot.IsEmpty() && UGameplayStatics::DoesSaveGameExist(Slot, SaveSubsystemUserIndex);
}

bool UAedirSaveSubsystem::DeleteSave(const FString& Slot)
{
	return !Slot.IsEmpty() && UGameplayStatics::DeleteGameInSlot(Slot, SaveSubsystemUserIndex);
}

FDateTime UAedirSaveSubsystem::GetSaveTimestamp(const FString& Slot) const
{
	if (!DoesSaveExist(Slot))
	{
		return FDateTime(0);
	}

	const UAedirSaveGame* Save = Cast<UAedirSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, SaveSubsystemUserIndex));
	return Save ? Save->Timestamp : FDateTime(0);
}

TArray<FString> UAedirSaveSubsystem::FindSlotsOnDisk()
{
	TArray<FString> FileNames;
	const FString Pattern = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames"), FString::Printf(TEXT("*%s"), SaveSubsystemFileExtension));
	IFileManager::Get().FindFiles(FileNames, *Pattern, true, false);

	TArray<FString> Slots;
	for (const FString& FileName : FileNames)
	{
		const FString Slot = AedirSaveSlots::SlotFromFileName(FileName);
		if (!Slot.IsEmpty())
		{
			Slots.Add(Slot);
		}
	}
	return Slots;
}

TArray<FAedirSaveInfo> UAedirSaveSubsystem::ListSaves() const
{
	TArray<FAedirSaveInfo> Saves;
	for (const FString& Slot : FindSlotsOnDisk())
	{
		const UAedirSaveGame* Save = Cast<UAedirSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, SaveSubsystemUserIndex));
		if (!Save)
		{
			continue;
		}

		FAedirSaveInfo& Info = Saves.AddDefaulted_GetRef();
		Info.Slot = Slot;
		Info.DisplayName = AedirSaveSlots::MakeDisplayName(Slot);
		Info.Timestamp = Save->Timestamp;
		Info.PlayerLevel = Save->PlayerLevel;
		Info.Location = Save->LocationName;
		Info.MapName = Save->MapName;
	}

	AedirSaveSlots::SortNewestFirst(Saves);
	return Saves;
}

FString UAedirSaveSubsystem::SaveToNewSlot()
{
	const FString Slot = AedirSaveSlots::NextSlotName(FindSlotsOnDisk());
	return SaveWorld(Slot) ? Slot : FString();
}

void UAedirSaveSubsystem::StartAutosave(const FString& Slot, float IntervalSeconds)
{
	UWorld* World = GetWorld();
	if (!World || Slot.IsEmpty() || IntervalSeconds <= 0.f || World->GetNetMode() == NM_Client)
	{
		return;
	}

	StopAutosave();

	AutosaveSlot = Slot;
	World->GetTimerManager().SetTimer(AutosaveTimerHandle, FTimerDelegate::CreateUObject(this, &UAedirSaveSubsystem::AutosaveTick), IntervalSeconds, true);
}

void UAedirSaveSubsystem::StopAutosave()
{
	AutosaveSlot.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutosaveTimerHandle);
	}
}

void UAedirSaveSubsystem::ApplyGuestSafeCharacter(AAedirCreature* Creature, const FAedirCreatureSave& CreatureSave)
{
	if (Creature && Creature->Stats)
	{
		Creature->Stats->SetNeeds(CreatureSave.Hunger, CreatureSave.Thirst);
	}
}

bool UAedirSaveSubsystem::StoreGuestCharacter(const FString& Slot, const APlayerController* PlayerController)
{
	// The guest's slot keeps its own world and story. Only the character in it moves on.
	const AAedirCreature* Creature = PlayerController ? Cast<AAedirCreature>(PlayerController->GetPawn()) : nullptr;
	if (Slot.IsEmpty() || !Creature)
	{
		return false;
	}

	UAedirSaveGame* Save = Cast<UAedirSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, SaveSubsystemUserIndex));
	if (!Save)
	{
		Save = Cast<UAedirSaveGame>(UGameplayStatics::CreateSaveGameObject(UAedirSaveGame::StaticClass()));
		Save->MapName = AedirSaveDefaultPlayMap;
		Save->Timestamp = FDateTime::UtcNow();
	}

	FAedirCreatureSave Character = SaveSubsystemMakeCreatureSave(MakePlayerKey(PlayerController), Creature);
	if (!Save->Players.IsEmpty())
	{
		Character.Transform = Save->Players[0].Transform;
		Save->Players[0] = Character;
	}
	else
	{
		Save->Players.Add(Character);
	}
	return UGameplayStatics::SaveGameToSlot(Save, Slot, SaveSubsystemUserIndex);
}

void UAedirSaveSubsystem::GetCharacterOfSlot(const FString& Slot, FAedirCreatureSave& OutCharacter, bool& bOutFound) const
{
	bOutFound = false;
	if (const UAedirSaveGame* Save = Cast<UAedirSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, SaveSubsystemUserIndex)); Save && !Save->Players.IsEmpty())
	{
		OutCharacter = Save->Players[0];
		bOutFound = true;
	}
}

void UAedirSaveSubsystem::ApplyCharacter(AAedirCreature* Creature, const FAedirCreatureSave& Character)
{
	UWorld* World = GetWorld();
	if (!World || !Creature || !Creature->Stats || !Creature->Interaction)
	{
		return;
	}

	// The body in the host's world becomes the guest's own, without moving it from where the host's world put it.
	if (!Character.RaceId.IsNone())
	{
		Creature->SetRace(Character.RaceId);
	}
	UAedirStatsComponent* Stats = Creature->Stats.Get();
	Stats->ApplySavedState(Character.Health, Character.MaxHealth, Character.Mana, Character.MaxMana, Character.Stamina, Character.MaxStamina, Character.Strength, Character.Athletism, Character.Skills, Character.Blood);
	Stats->SetNeeds(Character.Hunger, Character.Thirst);
	if (UAedirClothSoilComponent* Soil = Creature->ClothSoil.Get(); Soil && !Character.ClothDirt.IsEmpty())
	{
		Soil->SetSoilState(Character.ClothWetness, Character.ClothDirt, Character.ClothMudShare);
	}

	const FTransform SpawnTransform = Creature->GetActorTransform();
	if (AAedirItemActor* Left = SaveSubsystemSpawnItem(World, Character.LeftHandItem, SpawnTransform, Character.LeftHandId))
	{
		SaveSubsystemSetNotches(Left, Character.LeftHandNotches);
		Creature->Interaction->EquipImmediate(EAedirHand::Left, Left);
	}
	if (AAedirItemActor* Right = SaveSubsystemSpawnItem(World, Character.RightHandItem, SpawnTransform, Character.RightHandId))
	{
		SaveSubsystemSetNotches(Right, Character.RightHandNotches);
		Creature->Interaction->EquipImmediate(EAedirHand::Right, Right);
	}
	for (int32 Index = 0; Index < Character.WaistIds.Num(); ++Index)
	{
		if (!Character.WaistIds[Index].IsNone())
		{
			if (AAedirItemActor* Waist = SaveSubsystemSpawnItem(World, TSoftClassPtr<AAedirItemActor>(), SpawnTransform, Character.WaistIds[Index]))
			{
				Creature->Interaction->HolsterImmediate(Index, Waist);
			}
		}
	}
}

FString UAedirSaveSubsystem::MakePlayerKey(const APlayerController* PlayerController)
{
	const APlayerState* PlayerState = PlayerController ? PlayerController->PlayerState.Get() : nullptr;
	if (!PlayerState)
	{
		return FString();
	}

	const FString PlayerName = PlayerState->GetPlayerName();
	const FUniqueNetIdRepl& UniqueId = PlayerState->GetUniqueId();
	if (!UniqueId.IsValid())
	{
		return PlayerName;
	}

	return FString::Printf(TEXT("%s|%s"), *PlayerName, *UniqueId.ToString());
}

void UAedirSaveSubsystem::AutosaveTick()
{
	if (!AutosaveSlot.IsEmpty())
	{
		SaveWorld(AutosaveSlot);
	}
}

#include "Dev/AedirConsoleCommands.h"

#include "Weather/AedirWeatherSubsystem.h"
#include "Weather/AedirWeatherManager.h"
#include "Aedir.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/PrimitiveComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Dev/AedirDevTools.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Game/AedirEntities.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemCatalog.h"
#include "Npc/AedirNpc.h"
#include "Npc/AedirTrainingDummy.h"
#include "Player/AedirPlayerCharacter.h"

namespace
{
	constexpr int32 ConsoleMaxAmount = 200;
	constexpr float ConsoleSpawnAheadCm = 160.f;
	constexpr float ConsoleSpawnUpCm = 60.f;

	const TCHAR* const ConsoleVerbs[] = { TEXT("help"), TEXT("player.additem"), TEXT("additem"), TEXT("player.removeitem"), TEXT("removeitem"), TEXT("spawn"), TEXT("placeatme"), TEXT("player.placeatme"), TEXT("enable"), TEXT("disable"), TEXT("delete"), TEXT("markfordelete"), TEXT("prid"), TEXT("kill"), TEXT("moveto"), TEXT("player.moveto"), TEXT("getpos"), TEXT("setscale"), TEXT("player.setav"), TEXT("player.getav"), TEXT("player.setstats"), TEXT("player.addstats"), TEXT("player.removestats"), TEXT("tgm"), TEXT("tdetect"), TEXT("notseen"), TEXT("ignoreplayer"), TEXT("setrelation"), TEXT("disarm"), TEXT("sw"), TEXT("setweather"), TEXT("settime"), TEXT("showinventory"), TEXT("player.showinventory") };
	const TCHAR* const ConsoleRefVerbs[] = { TEXT("enable"), TEXT("disable"), TEXT("delete"), TEXT("markfordelete"), TEXT("kill"), TEXT("moveto"), TEXT("player.moveto"), TEXT("getpos"), TEXT("setscale") };

	void ConsoleReport(const FString& Message)
	{
		UE_LOG(LogAedir, Display, TEXT("[Console] %s"), *Message);
		UAedirDevTools::OnReported().Broadcast(Message);
	}

	FString ConsoleDescribe(const AActor* Actor)
	{
		const FName Base = AedirEntities::BaseNameOfActor(Actor);
		return FString::Printf(TEXT("%s  Ref %08X  Base %08X (%s)"), *AedirEntities::DisplayNameOfActor(Actor), AedirEntities::RefIdOfActor(Actor), AedirEntities::BaseIdOfName(Base), *Base.ToString());
	}

	AActor* ConsoleFindRef(const AAedirPlayerCharacter* Player, const TArray<FString>& Words, int32 Index)
	{
		uint32 Ref = 0;
		const UAedirEntitySubsystem* Entities = Player->GetWorld()->GetSubsystem<UAedirEntitySubsystem>();
		AActor* Actor = Words.IsValidIndex(Index) && AedirEntities::ParseHex(Words[Index], Ref) && Entities ? Entities->FindByRef(Ref) : nullptr;
		if (!Actor)
		{
			ConsoleReport(Words.IsValidIndex(Index) ? FString::Printf(TEXT("Nothing has the reference %s."), *Words[Index]) : FString(TEXT("Click something first, or give its reference id.")));
		}
		return Actor;
	}

	int32 ConsoleAmount(const TArray<FString>& Words, int32 Index)
	{
		return FMath::Clamp(Words.IsValidIndex(Index) ? FCString::Atoi(*Words[Index]) : 1, 1, ConsoleMaxAmount);
	}

	void ConsoleForgetHeld(AAedirItemActor* Item)
	{
		AAedirCreature* Holder = Item->Holder.Get();
		if (Holder && Holder->Interaction)
		{
			Holder->Interaction->RemoveOwnedItem(Item);
		}
		else
		{
			Item->Destroy();
		}
	}

	void ConsoleSetTime(AAedirPlayerCharacter* Player, const TArray<FString>& Words)
	{
		const int32 Hour = Words.IsValidIndex(1) ? FCString::Atoi(*Words[1]) : -1;
		const int32 Minute = Words.IsValidIndex(2) ? FCString::Atoi(*Words[2]) : 0;
		if (!Words.IsValidIndex(1) || !Words[1].IsNumeric() || Hour < 0 || Hour > 23 || Minute < 0 || Minute > 59)
		{
			ConsoleReport(TEXT("Usage: settime <hour 0-23> [minute 0-59]"));
			return;
		}
		UWorld* World = Player->GetWorld();
		const UAedirWeatherSubsystem* Weather = World ? World->GetSubsystem<UAedirWeatherSubsystem>() : nullptr;
		AAedirWeatherManager* Manager = Weather ? Weather->GetManager() : nullptr;
		if (!Manager)
		{
			ConsoleReport(TEXT("No weather manager in this world"));
			return;
		}
		Manager->SetHour(Hour + Minute / 60.f);
		ConsoleReport(FString::Printf(TEXT("Time set to %02d:%02d"), Hour, Minute));
	}

	void ConsoleAddItem(AAedirPlayerCharacter* Player, const TArray<FString>& Words)
	{
		const FName Base = Words.IsValidIndex(1) ? AedirEntities::FindBaseName(Words[1]) : NAME_None;
		if (!UAedirItemCatalog::Find(Base) || !Player->Interaction)
		{
			ConsoleReport(TEXT("Usage: player.additem <BaseID or name> [amount]. Only items go into an inventory."));
			return;
		}
		const int32 Amount = ConsoleAmount(Words, 2);
		for (int32 Index = 0; Index < Amount; ++Index)
		{
			if (AAedirCatalogItem* Item = AAedirCatalogItem::SpawnCatalogItem(Player->GetWorld(), Base, FTransform(Player->GetActorLocation())))
			{
				Player->Interaction->StowNewItem(Item);
			}
		}
		ConsoleReport(FString::Printf(TEXT("Added %d %s to the inventory."), Amount, *Base.ToString()));
	}

	void ConsoleRemoveItem(AAedirPlayerCharacter* Player, const TArray<FString>& Words)
	{
		const FName Base = Words.IsValidIndex(1) ? AedirEntities::FindBaseName(Words[1]) : NAME_None;
		UAedirInteractionComponent* Hands = Player->Interaction.Get();
		if (Base.IsNone() || !Hands)
		{
			ConsoleReport(TEXT("Usage: player.removeitem <BaseID or name> [amount]."));
			return;
		}

		// From the inventory first, then whatever hangs on the belt, then the hands.
		TArray<AAedirItemActor*> Owned = Hands->GetBackpackItemsCopy();
		Owned.Append(Hands->GetWaistItemsCopy());
		Owned.Add(Hands->GetHeldItem(EAedirHand::Right));
		Owned.AddUnique(Hands->GetHeldItem(EAedirHand::Left));
		int32 Left = ConsoleAmount(Words, 2);
		int32 Removed = 0;
		for (AAedirItemActor* Item : Owned)
		{
			if (Left > 0 && AedirEntities::BaseNameOfActor(Item) == Base)
			{
				Hands->RemoveOwnedItem(Item);
				--Left;
				++Removed;
			}
		}
		ConsoleReport(FString::Printf(TEXT("Removed %d %s."), Removed, *Base.ToString()));
	}

	// The people put into the world by spawn, in order: #1 is the first of them.
	TArray<TWeakObjectPtr<AAedirNpc>>& ConsoleSpawnedPeople()
	{
		static TArray<TWeakObjectPtr<AAedirNpc>> People;
		return People;
	}

	// Someone of the world by reference id, by #number as spawned, by the name they go by or by the actor's own.
	AAedirNpc* ConsoleFindNpc(const AAedirPlayerCharacter* Player, const FString& Word)
	{
		if (Word.StartsWith(TEXT("#")))
		{
			const int32 Index = FCString::Atoi(*Word.Mid(1)) - 1;
			return ConsoleSpawnedPeople().IsValidIndex(Index) ? ConsoleSpawnedPeople()[Index].Get() : nullptr;
		}
		for (TActorIterator<AAedirNpc> It(Player->GetWorld()); It; ++It)
		{
			if (It->GetName() == Word || It->NpcName.ToString().StartsWith(Word))
			{
				return *It;
			}
		}
		uint32 Ref = 0;
		const UAedirEntitySubsystem* Entities = Player->GetWorld()->GetSubsystem<UAedirEntitySubsystem>();
		return Entities && AedirEntities::ParseHex(Word, Ref) ? Cast<AAedirNpc>(Entities->FindByRef(Ref)) : nullptr;
	}

	void ConsoleSetRelation(const AAedirPlayerCharacter* Player, const TArray<FString>& Words)
	{
		AAedirNpc* Npc = Words.IsValidIndex(1) ? ConsoleFindNpc(Player, Words[1]) : nullptr;
		const AAedirCreature* Other = Words.IsValidIndex(3) ? static_cast<const AAedirCreature*>(ConsoleFindNpc(Player, Words[3])) : Player;
		if (!Npc || !Other || !Words.IsValidIndex(2) || !Words[2].IsNumeric())
		{
			ConsoleReport(TEXT("Usage: setrelation <npc> <-100 to 100> [other npc], each by ref id, name or #number as spawned"));
			return;
		}
		Npc->SetRelationshipTo(Other, FCString::Atoi(*Words[2]));
		ConsoleReport(FString::Printf(TEXT("%s thinks %d of %s."), *Npc->NpcName.ToString(), Npc->GetRelationshipTo(Other), Other == Player ? TEXT("you") : *AedirEntities::DisplayNameOfActor(Other)));
	}

	TAutoConsoleVariable<float> CVarAedirSpawnRoom(TEXT("aedir.SpawnRoom"), 150.f, TEXT("How far apart (cm) spawn sets down more than two people, in rows before the player; 0 puts them in one line close together as before."));

	// A free place for the next of Amount people: in rows before the player, the nearest row first, none in a wall, a tree or
	// another body. Cell is the place looked at last and goes on from there. False with no free place left near.
	bool ConsoleFindPlace(const AAedirPlayerCharacter* Player, int32 Amount, float RoomCm, int32& Cell, FVector& OutWhere)
	{
		const UWorld* World = Player->GetWorld();
		const int32 Across = FMath::Clamp(FMath::CeilToInt32(FMath::Sqrt(Amount * 2.f)), 3, 10);
		const FVector Ahead = Player->GetActorForwardVector().GetSafeNormal2D();
		const FVector Right(-Ahead.Y, Ahead.X, 0.0);
		constexpr float BodyRadiusCm = 45.f;
		constexpr float BodyHalfCm = 92.f;
		constexpr float LookUpCm = 250.f;
		constexpr float LookDownCm = 600.f;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirSpawnPlace), false);
		for (const int32 Last = Cell + Amount * 8 + Across * 4; Cell < Last; )
		{
			const int32 Row = Cell / Across;
			const float Aside = (Cell % Across - (Across - 1) * 0.5f) * RoomCm;
			++Cell;
			const FVector Spot = Player->GetActorLocation() + Ahead * (ConsoleSpawnAheadCm + Row * RoomCm) + Right * Aside;
			FHitResult Ground;
			if (!World->LineTraceSingleByObjectType(Ground, Spot + FVector::UpVector * LookUpCm, Spot - FVector::UpVector * LookDownCm, FCollisionObjectQueryParams(ECC_WorldStatic), Params) || Ground.bStartPenetrating)
			{
				continue;
			}
			// A roof or a tree's crown is not the ground they are asked for on.
			const FVector Middle = Ground.ImpactPoint + FVector::UpVector * (BodyHalfCm + 12.f);
			if (Middle.Z > Player->GetActorLocation().Z + LookUpCm * 0.6f
				|| World->OverlapAnyTestByObjectType(Middle, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeCapsule(BodyRadiusCm, BodyHalfCm), Params)
				|| World->OverlapAnyTestByObjectType(Middle, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeCapsule(FMath::Max(RoomCm * 0.5f, BodyRadiusCm), FMath::Max(RoomCm * 0.5f, BodyHalfCm)), Params))
			{
				continue;
			}
			OutWhere = Middle;
			return true;
		}
		return false;
	}

	void ConsoleSpawn(AAedirPlayerCharacter* Player, const TArray<FString>& Words)
	{
		const FName Base = Words.IsValidIndex(1) ? AedirEntities::FindBaseName(Words[1]) : NAME_None;
		if (Base.IsNone() || Base == FName(TEXT("Player")))
		{
			ConsoleReport(TEXT("Usage: spawn <BaseID or name> [amount] [strength|-] [aggression 0-100|-] [items...]. Type help for the list."));
			return;
		}

		UWorld* World = Player->GetWorld();
		const int32 Amount = ConsoleAmount(Words, 2);
		int32 Cell = 0;
		for (int32 Index = 0; Index < Amount; ++Index)
		{
			FVector Where = Player->GetActorLocation() + Player->GetActorForwardVector() * (ConsoleSpawnAheadCm + Index * 40.f) + FVector(0.f, 0.f, ConsoleSpawnUpCm);
			// One or two are put down before the player, things in a line; more people stand in rows with room between them.
			const float RoomCm = CVarAedirSpawnRoom.GetValueOnGameThread();
			if (Amount > 2 && RoomCm > 0.f && !UAedirItemCatalog::Find(Base) && !ConsoleFindPlace(Player, Amount, RoomCm, Cell, Where))
			{
				ConsoleReport(FString::Printf(TEXT("No room for more here: %d of %d put down."), Index, Amount));
				break;
			}
			const FRotator Facing(0.f, Player->GetActorRotation().Yaw + 180.f, 0.f);
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			AActor* Spawned = nullptr;
			if (UAedirItemCatalog::Find(Base))
			{
				Spawned = AAedirCatalogItem::SpawnCatalogItem(World, Base, FTransform(Facing, Where));
			}
			else if (Base == FName(TEXT("TrainingDummy")))
			{
				Spawned = World->SpawnActor<AAedirTrainingDummy>(AAedirTrainingDummy::StaticClass(), Where, FRotator::ZeroRotator, Params);
			}
			else if (Base == FName(TEXT("Creature")))
			{
				Spawned = World->SpawnActor<AAedirCreature>(AAedirCreature::StaticClass(), Where, Facing, Params);
			}
			else if (AAedirNpc* Npc = World->SpawnActor<AAedirNpc>(AAedirNpc::StaticClass(), Where, Facing, Params))
			{
				const bool bEnemy = Base == FName(TEXT("NpcEnemy"));
				const bool bFollower = Base == FName(TEXT("NpcFollower"));
				// Everyone gets a name of their own, and what they are when it says nothing else.
				static const TCHAR* const Names[] = { TEXT("Hedda"), TEXT("Orvan"), TEXT("Brisk"), TEXT("Maelis"), TEXT("Tull"), TEXT("Vessa"), TEXT("Garrick"), TEXT("Ilse"), TEXT("Dovan"), TEXT("Runa"), TEXT("Calder"), TEXT("Neve") };
				// A name nobody in the world has yet, as relations and saves know people by it; with all of them taken, a numbered one.
				const FString By = bEnemy ? TEXT(" the Bandit") : bFollower ? TEXT(" the Sellsword") : TEXT("");
				TSet<FString> Taken;
				for (TActorIterator<AAedirNpc> It(World); It; ++It)
				{
					Taken.Add(It->NpcName.ToString());
				}
				const int32 First = FMath::RandRange(0, UE_ARRAY_COUNT(Names) - 1);
				FString Name;
				for (int32 Try = 0; Name.IsEmpty() || Taken.Contains(Name); ++Try)
				{
					const int32 Round = Try / UE_ARRAY_COUNT(Names);
					Name = Names[(First + Try) % UE_ARRAY_COUNT(Names)] + By + (Round > 0 ? FString::Printf(TEXT(" %d"), Round + 1) : FString());
				}
				Npc->InitNpc(bEnemy ? EAedirNpcRole::Enemy : bFollower ? EAedirNpcRole::Follower : EAedirNpcRole::Neutral, FText::FromString(Name), FText::FromString(TEXT("Nobody you would have heard of.")));
				// The strength and the aggression asked for; left out, it keeps the strength it has and an aggression of chance.
				if (Words.IsValidIndex(3) && Words[3].IsNumeric() && Npc->Stats)
				{
					Npc->Stats->SetStrength(FCString::Atof(*Words[3]));
				}
				if (Words.IsValidIndex(4) && Words[4].IsNumeric())
				{
					Npc->SetAggression(FCString::Atof(*Words[4]) * 0.01f);
				}
				// Every word after the aggression is an item it is given: armour and clothes are worn, weapons go into the hands
				// (right first), anything else onto the belt. "-" for the strength or the aggression keeps them as they are.
				int32 NextBelt = 0;
				for (int32 Word = 5; Word < Words.Num(); ++Word)
				{
					const FName ItemId = AedirEntities::FindBaseName(Words[Word]);
					const FAedirItemDef* Def = ItemId.IsNone() ? nullptr : UAedirItemCatalog::Find(ItemId);
					AAedirCatalogItem* Item = Def ? AAedirCatalogItem::SpawnCatalogItem(World, ItemId, FTransform(Facing, Where)) : nullptr;
					if (!Item || !Npc->Interaction)
					{
						ConsoleReport(FString::Printf(TEXT("  %s is not an item; left out"), *Words[Word]));
						if (Item)
						{
							Item->Destroy();
						}
						continue;
					}
					bool bGiven = false;
					if (Def->ItemClass == EAedirItemClass::Armor)
					{
						bGiven = Npc->Interaction->EquipImmediate(EAedirHand::Left, Item) && Npc->Interaction->WearItem(Item, EAedirHand::Left);
					}
					else if (Def->ItemClass == EAedirItemClass::Weapon)
					{
						bGiven = Npc->Interaction->EquipImmediate(EAedirHand::Right, Item) || (!Def->bTwoHanded && Npc->Interaction->EquipImmediate(EAedirHand::Left, Item));
					}
					while (!bGiven && NextBelt < 6)
					{
						bGiven = Npc->Interaction->HolsterImmediate(NextBelt++, Item);
					}
					if (!bGiven)
					{
						ConsoleReport(FString::Printf(TEXT("  %s could not be given; left on the ground"), *Words[Word]));
					}
				}
				Spawned = Npc;
				ConsoleSpawnedPeople().Add(Npc);
			}
			if (Spawned)
			{
				ConsoleReport(TEXT("Spawned ") + ConsoleDescribe(Spawned) + (Spawned->IsA<AAedirNpc>() ? FString::Printf(TEXT("  #%d"), ConsoleSpawnedPeople().Num()) : FString()));
			}
		}
	}

	void ConsoleSetEnabled(AActor* Actor, bool bEnabled)
	{
		UAedirEntityIdComponent* Id = Actor->FindComponentByClass<UAedirEntityIdComponent>();
		if (!Id || Id->bDisabled != bEnabled)
		{
			ConsoleReport(FString::Printf(TEXT("Already %s."), bEnabled ? TEXT("enabled") : TEXT("disabled")));
			return;
		}

		Id->bDisabled = !bEnabled;
		UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
		if (!bEnabled)
		{
			Id->bWasSimulating = Root && Root->IsSimulatingPhysics();
			if (Id->bWasSimulating)
			{
				Root->SetSimulatePhysics(false);
			}
			Id->ComponentsStopped.Reset();
			for (UActorComponent* Component : Actor->GetComponents())
			{
				if (Component->IsComponentTickEnabled())
				{
					Component->SetComponentTickEnabled(false);
					Id->ComponentsStopped.Add(Component);
				}
			}
		}
		else
		{
			for (UActorComponent* Component : Id->ComponentsStopped)
			{
				if (IsValid(Component))
				{
					Component->SetComponentTickEnabled(true);
				}
			}
			Id->ComponentsStopped.Reset();
			if (Id->bWasSimulating && Root)
			{
				Root->SetSimulatePhysics(true);
			}
		}
		Actor->SetActorHiddenInGame(!bEnabled);
		Actor->SetActorEnableCollision(bEnabled);
		Actor->SetActorTickEnabled(bEnabled);
		ConsoleReport(FString::Printf(TEXT("%s %s"), bEnabled ? TEXT("Enabled") : TEXT("Disabled"), *ConsoleDescribe(Actor)));
	}

	void ConsoleDelete(AAedirPlayerCharacter* Player, AActor* Actor)
	{
		if (Cast<AAedirPlayerCharacter>(Actor))
		{
			ConsoleReport(TEXT("A player cannot be deleted."));
			return;
		}
		ConsoleReport(TEXT("Deleted ") + ConsoleDescribe(Actor));
		if (AAedirItemActor* Item = Cast<AAedirItemActor>(Actor))
		{
			ConsoleForgetHeld(Item);
			return;
		}
		if (AAedirNpc* Npc = Cast<AAedirNpc>(Actor))
		{
			Npc->RestoreGear(TArray<FName>());
		}
		Actor->Destroy();
	}

	void ConsoleHelp(const TArray<FString>& Words)
	{
		const FString Filter = Words.IsValidIndex(1) ? Words[1] : FString();
		if (Filter.IsEmpty())
		{
			for (const FString& Entry : AedirConsoleCommands::GetHelp())
			{
				ConsoleReport(Entry);
			}
			ConsoleReport(TEXT("Click something to select it; a click elsewhere clears it. help <word> lists the base ids with that word, help * all of them."));
		}
		for (const FName& Name : AedirEntities::GetAllBaseNames())
		{
			if (!Filter.IsEmpty() && (Filter == TEXT("*") || Name.ToString().Contains(Filter)))
			{
				ConsoleReport(FString::Printf(TEXT("%08X  %s"), AedirEntities::BaseIdOfName(Name), *Name.ToString()));
			}
		}
	}

	void ConsoleShowInventory(const AAedirPlayerCharacter* Player)
	{
		if (!Player->Interaction)
		{
			return;
		}
		TMap<FName, int32> Counts;
		TArray<AAedirItemActor*> Owned = Player->Interaction->GetBackpackItemsCopy();
		Owned.Append(Player->Interaction->GetWaistItemsCopy());
		for (const AAedirItemActor* Item : Owned)
		{
			if (Item)
			{
				++Counts.FindOrAdd(AedirEntities::BaseNameOfActor(Item));
			}
		}
		for (const TPair<FName, int32>& Entry : Counts)
		{
			ConsoleReport(FString::Printf(TEXT("%08X  %s x%d"), AedirEntities::BaseIdOfName(Entry.Key), *Entry.Key.ToString(), Entry.Value));
		}
		ConsoleReport(FString::Printf(TEXT("%d kinds of thing carried."), Counts.Num()));
	}

	void ConsoleGetAv(const AAedirPlayerCharacter* Player, const TArray<FString>& Words)
	{
		const UAedirStatsComponent* Stats = Player->Stats.Get();
		const FString What = Words.IsValidIndex(1) ? Words[1].ToLower() : FString();
		if (Stats)
		{
			const float Value = What == TEXT("health") ? Stats->GetHealth() : What == TEXT("stamina") ? Stats->GetStamina() : What == TEXT("magicka") ? Stats->GetMana() : What == TEXT("strength") ? Stats->Strength : What == TEXT("athletics") ? Stats->Athletism : What == TEXT("hunger") ? Stats->GetHunger() : What == TEXT("thirst") ? Stats->GetThirst() : What == TEXT("blood") ? Stats->GetBlood() : -1.f;
			ConsoleReport(Value >= 0.f ? FString::Printf(TEXT("%s = %.1f"), *What, Value) : FString(TEXT("Usage: player.getav health|blood|stamina|magicka|strength|athletics|hunger|thirst")));
		}
	}

	const TCHAR* const ConsoleStatUsage = TEXT("Stats: health, blood, stamina, magicka, strength, athletics, hunger, thirst, or a skill: onehanded, twohanded, ranged, destruction, regeneration, illusion, metamorphosis, summon, heavyarmor, lightarmor, smelting, alchemy, enchanting.");

	// The skill a short console name stands for, or Count when it names none.
	EAedirSkill ConsoleSkillOf(const FString& What)
	{
		static const TPair<const TCHAR*, EAedirSkill> Names[] =
		{
			{ TEXT("onehanded"), EAedirSkill::SingleHandWeapon }, { TEXT("twohanded"), EAedirSkill::TwoHandedWeapon }, { TEXT("ranged"), EAedirSkill::RangedWeapon },
			{ TEXT("destruction"), EAedirSkill::DestructionMagic }, { TEXT("regeneration"), EAedirSkill::RegenerationMagic }, { TEXT("illusion"), EAedirSkill::IllusionMagic },
			{ TEXT("metamorphosis"), EAedirSkill::MetamorphosisMagic }, { TEXT("summon"), EAedirSkill::SummonMagic }, { TEXT("heavyarmor"), EAedirSkill::HeavyArmor },
			{ TEXT("lightarmor"), EAedirSkill::LightArmor }, { TEXT("smelting"), EAedirSkill::Smelting }, { TEXT("alchemy"), EAedirSkill::Alchemy }, { TEXT("enchanting"), EAedirSkill::Enchanting },
		};
		for (const TPair<const TCHAR*, EAedirSkill>& Name : Names)
		{
			if (What == Name.Key)
			{
				return Name.Value;
			}
		}
		return EAedirSkill::Count;
	}

	// The stat as it is now, or a negative number when the name is unknown.
	float ConsoleStatValue(const UAedirStatsComponent* Stats, const FString& What)
	{
		const EAedirSkill Skill = ConsoleSkillOf(What);
		return What == TEXT("health") ? Stats->GetHealth() : What == TEXT("stamina") ? Stats->GetStamina() : What == TEXT("magicka") || What == TEXT("mana") ? Stats->GetMana()
			: What == TEXT("strength") ? Stats->Strength : What == TEXT("athletics") ? Stats->Athletism : What == TEXT("hunger") ? Stats->GetHunger() : What == TEXT("thirst") ? Stats->GetThirst() : What == TEXT("blood") ? Stats->GetBlood()
			: Skill != EAedirSkill::Count ? Stats->GetSkill(Skill) : -1.f;
	}

	// player.setstats, addstats and removestats: one stat set to, raised by or lowered by an amount from 0 to 100.
	void ConsoleChangeStat(AAedirPlayerCharacter* Player, const TArray<FString>& Words, int32 Sign)
	{
		UAedirStatsComponent* Stats = Player->Stats.Get();
		const FString What = Words.IsValidIndex(1) ? Words[1].ToLower() : FString();
		const float Before = Stats ? ConsoleStatValue(Stats, What) : -1.f;
		if (!Stats || !Words.IsValidIndex(2) || Before < 0.f || !Words[2].IsNumeric())
		{
			ConsoleReport(FString::Printf(TEXT("Usage: %s <stat> <0-100>. %s"), *Words[0], ConsoleStatUsage));
			return;
		}

		const float Amount = FMath::Clamp(FCString::Atof(*Words[2]), 0.f, 100.f);
		const float Wanted = Sign == 0 ? Amount : Before + Sign * Amount;
		const EAedirSkill Skill = ConsoleSkillOf(What);
		if (What == TEXT("health"))
		{
			if (Wanted > Before)
			{
				Stats->Heal(Wanted - Before);
			}
			else
			{
				Stats->ApplyDamage(Before - Wanted);
			}
		}
		else if (What == TEXT("blood"))
		{
			Stats->SetBlood(Wanted);
		}
		else if (What == TEXT("stamina"))
		{
			Stats->SetStamina(Wanted);
		}
		else if (What == TEXT("magicka") || What == TEXT("mana"))
		{
			Stats->SetMana(Wanted);
		}
		else if (What == TEXT("strength"))
		{
			Stats->SetStrength(Wanted);
		}
		else if (What == TEXT("athletics"))
		{
			Stats->SetAthletism(Wanted);
		}
		else if (What == TEXT("hunger"))
		{
			Stats->SetNeeds(Wanted, Stats->GetThirst());
		}
		else if (What == TEXT("thirst"))
		{
			Stats->SetNeeds(Stats->GetHunger(), Wanted);
		}
		else if (Skill != EAedirSkill::Count)
		{
			Stats->SetSkill(Skill, Wanted);
		}
		ConsoleReport(FString::Printf(TEXT("%s: %.1f -> %.1f"), *What, Before, ConsoleStatValue(Stats, What)));
	}

	void ConsoleSetAv(AAedirPlayerCharacter* Player, const TArray<FString>& Words)
	{
		UAedirStatsComponent* Stats = Player->Stats.Get();
		const FString What = Words.IsValidIndex(1) ? Words[1].ToLower() : FString();
		const float Value = Words.IsValidIndex(2) ? FCString::Atof(*Words[2]) : 0.f;
		if (!Stats || !Words.IsValidIndex(2))
		{
			ConsoleReport(TEXT("Usage: player.setav strength|athletics|hunger|thirst <value>"));
		}
		else if (What == TEXT("strength"))
		{
			Stats->SetStrength(Value);
		}
		else if (What == TEXT("athletics"))
		{
			Stats->SetAthletism(Value);
		}
		else if (What == TEXT("hunger"))
		{
			Stats->SetNeeds(Value, Stats->GetThirst());
		}
		else if (What == TEXT("thirst"))
		{
			Stats->SetNeeds(Stats->GetHunger(), Value);
		}
		else
		{
			ConsoleReport(TEXT("Usage: player.setav strength|athletics|hunger|thirst <value>"));
			return;
		}
		ConsoleReport(FString::Printf(TEXT("%s set to %.1f"), *What, Value));
	}
}

namespace
{
	struct FConsoleCommandHelp
	{
		const TCHAR* Verb;
		const TCHAR* Usage;
	};

	const FConsoleCommandHelp ConsoleCommandHelp[] =
	{
		{ TEXT("help"), TEXT("help [word]  the commands, or the base ids containing the word (* for all)") },
		{ TEXT("player.additem"), TEXT("player.additem <base id or name> [amount]  puts items in the inventory") },
		{ TEXT("player.removeitem"), TEXT("player.removeitem <base id or name> [amount]  takes items out of the inventory") },
		{ TEXT("player.setstats"), TEXT("player.setstats <stat> <0-100>  sets a stat") },
		{ TEXT("player.addstats"), TEXT("player.addstats <stat> <0-100>  raises a stat") },
		{ TEXT("player.removestats"), TEXT("player.removestats <stat> <0-100>  lowers a stat") },
		{ TEXT("player.getav"), TEXT("player.getav <stat>  shows a stat") },
		{ TEXT("player.setav"), TEXT("player.setav <stat> <value>  sets strength, athletics, hunger or thirst") },
		{ TEXT("player.showinventory"), TEXT("player.showinventory  lists what is carried") },
		{ TEXT("spawn"), TEXT("spawn <base id or name> [amount] [strength|-] [aggression 0-100|-] [items...]  puts things in front of you (placeatme); an NPC without an aggression gets one at random; items after it are worn (armour, clothes), held (weapons) or put on its belt") },
		{ TEXT("enable"), TEXT("enable [ref id]  shows the selected thing again") },
		{ TEXT("disable"), TEXT("disable [ref id]  hides the selected thing") },
		{ TEXT("delete"), TEXT("delete [ref id]  removes the selected thing (markfordelete)") },
		{ TEXT("kill"), TEXT("kill [ref id]  kills the selected creature") },
		{ TEXT("moveto"), TEXT("moveto [ref id]  takes you to the selected thing") },
		{ TEXT("getpos"), TEXT("getpos [ref id]  where the selected thing is") },
		{ TEXT("setscale"), TEXT("setscale <scale>  resizes the selected thing") },
		{ TEXT("prid"), TEXT("prid <ref id>  selects a thing by its reference id") },
		{ TEXT("tgm"), TEXT("tgm  god mode on or off") },
		{ TEXT("tdetect"), TEXT("tdetect  the others stop seeing you, or see you again (also notseen [1|0])") },
		{ TEXT("notseen"), TEXT("notseen <1|0>  the others stop seeing you (1) or see you again (0); tdetect toggles the same") },
		{ TEXT("ignoreplayer"), TEXT("ignoreplayer [1|0]  the same as tdetect: the others leave you alone") },
		{ TEXT("setrelation"), TEXT("setrelation <npc> <-100 to 100> [other npc]  what someone (ref id, name or #number as spawned) thinks of you, or of the other; above 50 is a close friend, who steps into fights") },
		{ TEXT("disarm"), TEXT("disarm <npc>  what someone (ref id, name or #number as spawned) holds falls out of their hands") },
		{ TEXT("setweather"), TEXT("setweather <Sunny|ExtraSunny|Cloudy|Rainy|Stormy|Thunderstorm|Snowy>  changes the weather (sw)") },
		{ TEXT("settime"), TEXT("settime <hour> [minute]  puts the clock at that time of day, 0-23 and 0-59") },
		{ TEXT("noclip"), TEXT("noclip  fly through everything, Space up, Ctrl down, Shift faster; again to land (tcl)") },
		{ TEXT("physics"), TEXT("physics [0|1]  the bodies' physics and the clothes' cloth on or off (aedir.Cloth for the cloth alone)") },
	};

	// The player's own console commands (its Exec functions: Heal, Knockdown, SpawnEnemy and the rest), each with how it is
	// written and, where the build keeps it, the first line of what it does.
	struct FConsoleExecHelp
	{
		FString Verb;
		FString Usage;
	};

	const TArray<FConsoleExecHelp>& ConsoleExecCommands()
	{
		static TArray<FConsoleExecHelp> Commands;
		if (!Commands.IsEmpty())
		{
			return Commands;
		}
		for (TFieldIterator<UFunction> It(AAedirPlayerCharacter::StaticClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			const UFunction* Function = *It;
			if (!Function->HasAnyFunctionFlags(FUNC_Exec))
			{
				continue;
			}
			FString Usage = Function->GetName();
			for (TFieldIterator<FProperty> Param(Function); Param && Param->HasAnyPropertyFlags(CPF_Parm) && !Param->HasAnyPropertyFlags(CPF_ReturnParm); ++Param)
			{
				Usage += FString::Printf(TEXT(" <%s>"), *Param->GetName());
			}
#if WITH_METADATA
			FString Tip = Function->GetMetaData(TEXT("ToolTip"));
			Tip.Split(TEXT("\n"), &Tip, nullptr);
			Tip.ReplaceInline(TEXT("\r"), TEXT(""));
			if (!Tip.IsEmpty())
			{
				Usage += TEXT("  ") + Tip.TrimStartAndEnd().Left(110);
			}
#endif
			Commands.Add({ Function->GetName().ToLower(), Usage });
		}
		Commands.Sort([](const FConsoleExecHelp& A, const FConsoleExecHelp& B) { return A.Verb < B.Verb; });
		return Commands;
	}

	const TCHAR* const ConsoleStatNames[] = { TEXT("health"), TEXT("blood"), TEXT("stamina"), TEXT("magicka"), TEXT("strength"), TEXT("athletics"), TEXT("hunger"), TEXT("thirst"), TEXT("onehanded"), TEXT("twohanded"), TEXT("ranged"), TEXT("destruction"), TEXT("regeneration"), TEXT("illusion"), TEXT("metamorphosis"), TEXT("summon"), TEXT("heavyarmor"), TEXT("lightarmor"), TEXT("smelting"), TEXT("alchemy"), TEXT("enchanting") };
}

TArray<FString> AedirConsoleCommands::GetHelp()
{
	TArray<FString> Lines;
	for (const FConsoleCommandHelp& Entry : ConsoleCommandHelp)
	{
		Lines.Add(Entry.Usage);
	}
	for (const FConsoleExecHelp& Entry : ConsoleExecCommands())
	{
		Lines.Add(Entry.Usage);
	}
	return Lines;
}

TArray<FString> AedirConsoleCommands::GetSuggestions(const FString& Typed)
{
	TArray<FString> Lines;
	TArray<FString> Words;
	Typed.ParseIntoArrayWS(Words);
	if (Words.IsEmpty())
	{
		return Lines;
	}

	// Still on the first word: the commands it could become.
	const FString First = Words[0].ToLower();
	if (Words.Num() == 1 && !Typed.EndsWith(TEXT(" ")))
	{
		for (const FConsoleCommandHelp& Entry : ConsoleCommandHelp)
		{
			if (FString(Entry.Verb).StartsWith(First) || (!First.Contains(TEXT(".")) && FString(Entry.Verb).Contains(First)))
			{
				Lines.Add(Entry.Usage);
			}
		}
		// Then the player's own commands, those that start with what is typed first.
		TArray<FString> Containing;
		for (const FConsoleExecHelp& Entry : ConsoleExecCommands())
		{
			if (Entry.Verb.StartsWith(First))
			{
				Lines.Add(Entry.Usage);
			}
			else if (!First.Contains(TEXT(".")) && Entry.Verb.Contains(First))
			{
				Containing.Add(Entry.Usage);
			}
		}
		Lines.Append(Containing);
		return Lines;
	}

	// After a stats command: the stats whose names start with what is typed.
	if (First == TEXT("player.setstats") || First == TEXT("player.addstats") || First == TEXT("player.removestats") || First == TEXT("player.getav"))
	{
		const FString Partial = Words.Num() >= 2 && !(Words.Num() == 2 && Typed.EndsWith(TEXT(" "))) ? Words[1].ToLower() : FString();
		if (Words.Num() <= 2)
		{
			FString Matching;
			for (const TCHAR* Stat : ConsoleStatNames)
			{
				if (FString(Stat).StartsWith(Partial))
				{
					Matching += Matching.IsEmpty() ? Stat : FString(TEXT(", ")) + Stat;
				}
			}
			if (!Matching.IsEmpty())
			{
				Lines.Add(Matching);
			}
			return Lines;
		}
	}

	// Otherwise how the command is written.
	for (const FConsoleCommandHelp& Entry : ConsoleCommandHelp)
	{
		if (First == Entry.Verb)
		{
			Lines.Add(Entry.Usage);
		}
	}
	for (const FConsoleExecHelp& Entry : ConsoleExecCommands())
	{
		if (First == Entry.Verb)
		{
			Lines.Add(Entry.Usage);
		}
	}
	return Lines;
}

bool AedirConsoleCommands::IsCommand(const FString& Line)
{
	FString Verb;
	Line.Split(TEXT(" "), &Verb, nullptr);
	Verb = (Verb.IsEmpty() ? Line : Verb).ToLower();
	for (const TCHAR* Known : ConsoleVerbs)
	{
		if (Verb == Known)
		{
			return true;
		}
	}
	return false;
}

bool AedirConsoleCommands::TakesReference(const FString& Line)
{
	FString Verb;
	Line.Split(TEXT(" "), &Verb, nullptr);
	Verb = (Verb.IsEmpty() ? Line : Verb).ToLower();
	for (const TCHAR* Known : ConsoleRefVerbs)
	{
		if (Verb == Known)
		{
			return !Line.TrimEnd().Contains(TEXT(" "));
		}
	}
	return false;
}

void AedirConsoleCommands::Run(AAedirPlayerCharacter* Player, const FString& Line)
{
	TArray<FString> Words;
	Line.ParseIntoArrayWS(Words);
	if (!Player || !Player->HasAuthority() || Words.IsEmpty())
	{
		return;
	}

	const FString Verb = Words[0].ToLower();
	if (Verb == TEXT("help"))
	{
		ConsoleHelp(Words);
	}
	else if (Verb == TEXT("player.additem") || Verb == TEXT("additem"))
	{
		ConsoleAddItem(Player, Words);
	}
	else if (Verb == TEXT("player.removeitem") || Verb == TEXT("removeitem"))
	{
		ConsoleRemoveItem(Player, Words);
	}
	else if (Verb == TEXT("spawn") || Verb == TEXT("placeatme") || Verb == TEXT("player.placeatme"))
	{
		ConsoleSpawn(Player, Words);
	}
	else if (Verb == TEXT("prid"))
	{
		if (const AActor* Actor = ConsoleFindRef(Player, Words, 1))
		{
			ConsoleReport(ConsoleDescribe(Actor));
		}
	}
	else if (Verb == TEXT("enable") || Verb == TEXT("disable"))
	{
		if (AActor* Actor = ConsoleFindRef(Player, Words, 1))
		{
			ConsoleSetEnabled(Actor, Verb == TEXT("enable"));
		}
	}
	else if (Verb == TEXT("delete") || Verb == TEXT("markfordelete"))
	{
		if (AActor* Actor = ConsoleFindRef(Player, Words, 1))
		{
			ConsoleDelete(Player, Actor);
		}
	}
	else if (Verb == TEXT("kill"))
	{
		if (AAedirCreature* Creature = Cast<AAedirCreature>(ConsoleFindRef(Player, Words, 1)))
		{
			if (Creature->Stats)
			{
				Creature->Stats->Die();
			}
		}
	}
	else if (Verb == TEXT("moveto") || Verb == TEXT("player.moveto"))
	{
		if (const AActor* Actor = ConsoleFindRef(Player, Words, 1))
		{
			Player->TeleportTo(Actor->GetActorLocation() + Actor->GetActorForwardVector() * 120.f + FVector(0.f, 0.f, 60.f), Player->GetActorRotation());
		}
	}
	else if (Verb == TEXT("getpos"))
	{
		if (const AActor* Actor = ConsoleFindRef(Player, Words, 1))
		{
			ConsoleReport(Actor->GetActorLocation().ToCompactString());
		}
	}
	else if (Verb == TEXT("setscale"))
	{
		AActor* Actor = ConsoleFindRef(Player, Words, 1);
		if (Actor && Words.IsValidIndex(2))
		{
			Actor->SetActorScale3D(FVector(FCString::Atof(*Words[2])));
		}
	}
	else if (Verb == TEXT("player.getav"))
	{
		ConsoleGetAv(Player, Words);
	}
	else if (Verb == TEXT("player.setstats") || Verb == TEXT("player.addstats") || Verb == TEXT("player.removestats"))
	{
		ConsoleChangeStat(Player, Words, Verb == TEXT("player.setstats") ? 0 : Verb == TEXT("player.addstats") ? 1 : -1);
	}
	else if (Verb == TEXT("player.setav"))
	{
		ConsoleSetAv(Player, Words);
	}
	else if (Verb == TEXT("tdetect") || Verb == TEXT("notseen") || Verb == TEXT("ignoreplayer"))
	{
		// The others stop seeing the player, or see them again: a toggle, or "notseen 1"/"notseen 0".
		if (IConsoleVariable* NotSeen = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.NotSeen")))
		{
			const int32 Wanted = Words.IsValidIndex(1) ? (FCString::Atoi(*Words[1]) != 0 ? 1 : 0) : (NotSeen->GetInt() != 0 ? 0 : 1);
			NotSeen->Set(Wanted, ECVF_SetByConsole);
			ConsoleReport(Wanted != 0 ? TEXT("The others no longer see you.") : TEXT("The others see you again."));
		}
	}
	else if (Verb == TEXT("setrelation"))
	{
		ConsoleSetRelation(Player, Words);
	}
	else if (Verb == TEXT("disarm"))
	{
		const AAedirNpc* Npc = Words.IsValidIndex(1) ? ConsoleFindNpc(Player, Words[1]) : nullptr;
		if (!Npc || !Npc->Interaction)
		{
			ConsoleReport(TEXT("Usage: disarm <npc>, by ref id, name or #number as spawned"));
			return;
		}
		// Both hands, twice over: a weapon held in both is let go of by one after the other.
		for (int32 Times = 0; Times < 2; ++Times)
		{
			Npc->Interaction->DropHeld(EAedirHand::Left);
			Npc->Interaction->DropHeld(EAedirHand::Right);
		}
		ConsoleReport(FString::Printf(TEXT("%s is disarmed."), *Npc->NpcName.ToString()));
	}
	else if (Verb == TEXT("tgm"))
	{
		UAedirDevTools::God(Player, FString());
	}
	else if (Verb == TEXT("sw") || Verb == TEXT("setweather"))
	{
		UAedirDevTools::SetWeather(Player, Words.IsValidIndex(1) ? Words[1] : FString());
	}
	else if (Verb == TEXT("settime"))
	{
		ConsoleSetTime(Player, Words);
	}
	else if (Verb == TEXT("showinventory") || Verb == TEXT("player.showinventory"))
	{
		ConsoleShowInventory(Player);
	}
}

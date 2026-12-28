#include "Audio/AedirUISoundTable.h"

#include "Combat/AedirCombatTypes.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirItemActor.h"
#include "Sound/SoundBase.h"

namespace
{
	// Where each sound's takes are, how many there are, and how it is played. The takes are named <Stem>_<n>. A sound
	// with no takes has no recording yet and plays nothing. The menu sounds and the moments' stings are tuned notes in
	// D minor, so their pitch is never varied.
	struct FAedirUISoundSource
	{
		EAedirUISound Sound;
		const TCHAR* Folder;
		const TCHAR* Stem;
		int32 Takes;
		float Volume;
		float PitchMin;
		float PitchMax;
		float MinGap;
		float VolumeJitterDb = 0.f;
		float FadeLast = 0.f;
	};

	const FAedirUISoundSource UISoundSources[] =
	{
		// A deep, soft drum with a tail: each new one fades the last out sooner than a third may start, so a fast run over
		// many rows is never more than two at once.
		{ EAedirUISound::MenuHover, TEXT("UI"), TEXT("S_UI_Hover"), 3, 1.f, 1.f, 1.f, 0.12f, 0.f, 0.1f },
		{ EAedirUISound::MenuConfirm, TEXT("UI"), TEXT("S_UI_Confirm"), 3, 1.f, 1.f, 1.f, 0.05f },
		{ EAedirUISound::MenuBack, TEXT("UI"), TEXT("S_UI_Back"), 3, 1.f, 1.f, 1.f, 0.05f },
		{ EAedirUISound::MenuTab, TEXT("UI"), TEXT("S_UI_Tab"), 3, 1.f, 1.f, 1.f, 0.05f },
		{ EAedirUISound::MenuPrevNext, TEXT("UI"), TEXT("S_UI_PrevNext"), 3, 1.f, 1.f, 1.f, 0.035f },
		{ EAedirUISound::MenuOpen, TEXT("UI"), TEXT("S_UI_MenuOpen"), 3, 1.f, 1.f, 1.f, 0.1f },
		{ EAedirUISound::MenuClose, TEXT("UI"), TEXT("S_UI_MenuClose"), 3, 1.f, 1.f, 1.f, 0.1f },
		{ EAedirUISound::InventoryOpen, TEXT("Foley"), TEXT("S_Foley_InventoryOpen"), 5, 1.f, 0.97f, 1.03f, 0.1f, 1.5f },
		{ EAedirUISound::InventoryClose, TEXT("UI"), TEXT("S_UI_InventoryClose"), 3, 1.f, 1.f, 1.f, 0.1f },
		{ EAedirUISound::BookOpen, TEXT("UI"), TEXT("S_UI_BookOpen"), 2, 1.f, 1.f, 1.f, 0.1f },
		{ EAedirUISound::BookClose, TEXT("UI"), TEXT("S_UI_BookClose"), 2, 1.f, 1.f, 1.f, 0.1f },
		{ EAedirUISound::PageTurn, TEXT("UI"), TEXT("S_UI_PageTurn"), 3, 1.f, 1.f, 1.f, 0.06f },
		{ EAedirUISound::ScrollOpen, TEXT("UI"), TEXT("S_UI_ScrollOpen"), 2, 1.f, 1.f, 1.f, 0.1f },
		{ EAedirUISound::ScrollClose, TEXT("UI"), TEXT("S_UI_ScrollClose"), 2, 1.f, 1.f, 1.f, 0.1f },
		{ EAedirUISound::TakeAll, TEXT("UI"), TEXT("S_UI_TakeAll"), 2, 1.f, 1.f, 1.f, 0.15f },
		{ EAedirUISound::MessagePop, TEXT("UI"), TEXT("S_UI_MessagePop"), 3, 1.f, 1.f, 1.f, 0.12f },
		{ EAedirUISound::MessageFade, TEXT("UI"), TEXT("S_UI_MessageFade"), 2, 1.f, 1.f, 1.f, 0.25f },
		{ EAedirUISound::QuestNew, TEXT("UI"), TEXT("S_Event_QuestNew"), 1, 1.f, 1.f, 1.f, 1.f },
		{ EAedirUISound::QuestUpdate, TEXT("UI"), TEXT("S_Event_QuestUpdate"), 2, 1.f, 1.f, 1.f, 0.5f },
		{ EAedirUISound::QuestComplete, TEXT("UI"), TEXT("S_Event_QuestComplete"), 1, 1.f, 1.f, 1.f, 1.f },
		{ EAedirUISound::SkillUp, TEXT("UI"), TEXT("S_Event_SkillUp"), 2, 1.f, 1.f, 1.f, 0.8f },
		{ EAedirUISound::PerkChosen, TEXT("UI"), TEXT("S_Event_PerkChosen"), 1, 1.f, 1.f, 1.f, 0.5f },
		{ EAedirUISound::LevelUp, TEXT("UI"), TEXT("S_Event_LevelUp"), 1, 1.f, 1.f, 1.f, 2.f },
		{ EAedirUISound::NewLocation, TEXT("UI"), TEXT("S_Event_NewLocation"), 1, 1.f, 1.f, 1.f, 2.f },
		{ EAedirUISound::Reward, TEXT("UI"), TEXT("S_Event_Reward"), 2, 1.f, 1.f, 1.f, 0.4f },
		{ EAedirUISound::OutOfStamina, TEXT("UI"), TEXT("S_Event_OutOfStamina"), 2, 1.f, 0.97f, 1.03f, 1.5f },
		{ EAedirUISound::OutOfMagic, TEXT("UI"), TEXT("S_Event_OutOfMagic"), 1, 1.f, 0.98f, 1.02f, 1.5f },
		{ EAedirUISound::Repair, TEXT("UI"), TEXT("S_Event_Repair"), 3, 1.f, 0.96f, 1.04f, 0.3f },
		{ EAedirUISound::LockpickMove, TEXT("UI"), TEXT("S_Event_LockpickMove"), 3, 1.f, 0.9f, 1.12f, 0.04f },
		{ EAedirUISound::LockpickBreak, TEXT("UI"), TEXT("S_Event_LockpickBreak"), 2, 1.f, 0.96f, 1.04f, 0.3f },
		{ EAedirUISound::PotionMade, TEXT("UI"), TEXT("S_Event_PotionMade"), 2, 1.f, 1.f, 1.f, 0.5f },
		{ EAedirUISound::CriticalHit, TEXT("UI"), TEXT("S_Event_CriticalHit"), 2, 1.f, 0.96f, 1.04f, 0.15f },
		{ EAedirUISound::SpellFireCast, TEXT("UI"), TEXT("S_Event_SpellFireCast"), 0, 1.f, 0.95f, 1.05f, 0.1f },
		{ EAedirUISound::SpellFireImpact, TEXT("UI"), TEXT("S_Event_SpellFireImpact"), 1, 1.f, 0.95f, 1.05f, 0.1f },
		{ EAedirUISound::SpellFrostCast, TEXT("UI"), TEXT("S_Event_SpellFrostCast"), 1, 1.f, 0.95f, 1.05f, 0.1f },
		{ EAedirUISound::SpellFrostImpact, TEXT("UI"), TEXT("S_Event_SpellFrostImpact"), 1, 1.f, 0.95f, 1.05f, 0.1f },
		{ EAedirUISound::SpellLightningCast, TEXT("UI"), TEXT("S_Event_SpellLightningCast"), 1, 1.f, 0.95f, 1.05f, 0.1f },
		{ EAedirUISound::SpellLightningImpact, TEXT("UI"), TEXT("S_Event_SpellLightningImpact"), 1, 1.f, 0.95f, 1.05f, 0.1f },
		{ EAedirUISound::Portal, TEXT("UI"), TEXT("S_Event_Portal"), 1, 1.f, 1.f, 1.f, 1.f },
		{ EAedirUISound::Shrine, TEXT("UI"), TEXT("S_Event_Shrine"), 1, 1.f, 1.f, 1.f, 1.f },
		// The player's own recordings. Letting go has one take recorded, the other two made from it by small pitch and EQ
		// offsets.
		{ EAedirUISound::WearClothing, TEXT("Foley"), TEXT("S_Foley_WearClothing"), 2, 1.f, 0.97f, 1.03f, 0.3f, 1.5f },
		{ EAedirUISound::WearShoes, TEXT("Foley"), TEXT("S_Foley_WearShoes"), 4, 1.f, 0.97f, 1.03f, 0.3f, 1.5f },
		{ EAedirUISound::ItemRelease, TEXT("Foley"), TEXT("S_Foley_Release"), 3, 1.f, 0.97f, 1.03f, 0.08f, 1.5f },
		// Taking off sounds of the same cloth and leather as putting on, a little lower and softer.
		{ EAedirUISound::TakeOffClothing, TEXT("Foley"), TEXT("S_Foley_WearClothing"), 2, 0.8f, 0.93f, 0.98f, 0.3f, 1.5f },
		{ EAedirUISound::TakeOffShoes, TEXT("Foley"), TEXT("S_Foley_WearShoes"), 4, 0.8f, 0.93f, 0.98f, 0.3f, 1.5f },
	};

	// Item kinds taken up that sound of the player's own recordings instead (clothing; a blade or a club, one take recorded
	// and two made from it by small pitch and EQ offsets).
	struct FAedirItemFoley
	{
		EAedirItemSoundKind Kind;
		const TCHAR* Stem;
		int32 Takes;
	};
	const FAedirItemFoley ItemPickUpFoley[] =
	{
		{ EAedirItemSoundKind::Clothing, TEXT("S_Foley_GrabClothing"), 3 },
		{ EAedirItemSoundKind::Blade, TEXT("S_Foley_GrabWeapon"), 3 },
		{ EAedirItemSoundKind::Blunt, TEXT("S_Foley_GrabWeapon"), 3 },
	};
	constexpr float ItemFoleyPitchMin = 0.97f;
	constexpr float ItemFoleyPitchMax = 1.03f;
	constexpr float ItemFoleyVolumeJitterDb = 1.5f;

	// The item kinds' stems, in the order of EAedirItemSoundKind; each has three takes up and three down.
	const TCHAR* const ItemSoundStems[] =
	{
		TEXT("Blade"), TEXT("Blunt"), TEXT("Bow"), TEXT("Staff"), TEXT("LightArmour"), TEXT("HeavyArmour"), TEXT("Clothing"),
		TEXT("Book"), TEXT("Scroll"), TEXT("Potion"), TEXT("Ingredient"), TEXT("Key"), TEXT("Gold"), TEXT("Ammo"),
		TEXT("Torch"), TEXT("Wood"), TEXT("Metal"), TEXT("Stone"),
	};
	static_assert(UE_ARRAY_COUNT(ItemSoundStems) == static_cast<int32>(EAedirItemSoundKind::Count), "A stem for every item kind");
	static_assert(static_cast<int32>(EAedirUISound::TorchOut) == static_cast<int32>(EAedirUISound::BladeUp) + 2 * static_cast<int32>(EAedirItemSoundKind::Count), "Item sounds follow the item kinds, up then down");
	constexpr int32 ItemSoundTakes = 3;
	// Scrolls have no parchment recording yet, so they play nothing.
	int32 GetItemSoundTakes(EAedirItemSoundKind Kind)
	{
		return Kind == EAedirItemSoundKind::Scroll ? 0 : ItemSoundTakes;
	}
	constexpr float ItemSoundPitchMin = 0.95f;
	constexpr float ItemSoundPitchMax = 1.06f;
	constexpr float ItemSoundMinGap = 0.08f;

	const TCHAR* const UISoundAssetPath = TEXT("/Game/Aedir/Audio/DA_AedirUISounds.DA_AedirUISounds");

	FAedirUISoundEntry MakeEntry(EAedirUISound Sound, const TCHAR* Folder, const FString& Stem, int32 Takes, float Volume, float PitchMin, float PitchMax, float MinGap, float VolumeJitterDb = 0.f)
	{
		FAedirUISoundEntry Entry;
		Entry.Sound = Sound;
		Entry.Volume = Volume;
		Entry.VolumeJitterDb = VolumeJitterDb;
		Entry.PitchMinMax = FVector2D(PitchMin, PitchMax);
		Entry.MinGapSeconds = MinGap;
		for (int32 Take = 0; Take < Takes; ++Take)
		{
			const FString Name = FString::Printf(TEXT("%s_%d"), *Stem, Take);
			Entry.Takes.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Aedir/Audio/%s/%s.%s"), Folder, *Name, *Name))));
		}
		return Entry;
	}

	bool ItemIdHas(const FString& Id, std::initializer_list<const TCHAR*> Words)
	{
		for (const TCHAR* Word : Words)
		{
			if (Id.Contains(Word))
			{
				return true;
			}
		}
		return false;
	}
}

UAedirUISoundTable::UAedirUISoundTable()
{
	for (const FAedirUISoundSource& Source : UISoundSources)
	{
		Entries.Add(MakeEntry(Source.Sound, Source.Folder, Source.Stem, Source.Takes, Source.Volume, Source.PitchMin, Source.PitchMax, Source.MinGap, Source.VolumeJitterDb));
		Entries.Last().FadeLastSeconds = Source.FadeLast;
	}
	for (int32 Kind = 0; Kind < static_cast<int32>(EAedirItemSoundKind::Count); ++Kind)
	{
		const EAedirItemSoundKind ItemKind = static_cast<EAedirItemSoundKind>(Kind);
		const FAedirItemFoley* Foley = nullptr;
		for (const FAedirItemFoley& Own : ItemPickUpFoley)
		{
			Foley = Own.Kind == ItemKind ? &Own : Foley;
		}
		if (Foley)
		{
			Entries.Add(MakeEntry(GetItemSound(ItemKind, true), TEXT("Foley"), Foley->Stem, Foley->Takes, 1.f, ItemFoleyPitchMin, ItemFoleyPitchMax, ItemSoundMinGap, ItemFoleyVolumeJitterDb));
		}
		else
		{
			Entries.Add(MakeEntry(GetItemSound(ItemKind, true), TEXT("Items"), FString::Printf(TEXT("S_Item_%sUp"), ItemSoundStems[Kind]), GetItemSoundTakes(ItemKind), 1.f, ItemSoundPitchMin, ItemSoundPitchMax, ItemSoundMinGap));
		}
		Entries.Add(MakeEntry(GetItemSound(ItemKind, false), TEXT("Items"), FString::Printf(TEXT("S_Item_%sDown"), ItemSoundStems[Kind]), GetItemSoundTakes(ItemKind), 1.f, ItemSoundPitchMin, ItemSoundPitchMax, ItemSoundMinGap));
	}
	Entries.Add(MakeEntry(EAedirUISound::TorchOut, TEXT("Items"), TEXT("S_Item_TorchOut"), 0, 1.f, 0.96f, 1.04f, 0.3f));
}

const UAedirUISoundTable& UAedirUISoundTable::Get()
{
	// A saved table, when one has been made, replaces the defaults made here.
	static TWeakObjectPtr<const UAedirUISoundTable> Saved;
	static bool bLooked = false;
	if (!bLooked)
	{
		bLooked = true;
		Saved = LoadObject<UAedirUISoundTable>(nullptr, UISoundAssetPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	if (const UAedirUISoundTable* Table = Saved.Get())
	{
		return *Table;
	}
	return *GetDefault<UAedirUISoundTable>();
}

const FAedirUISoundEntry* UAedirUISoundTable::Find(EAedirUISound Sound) const
{
	return Entries.FindByPredicate([Sound](const FAedirUISoundEntry& Entry) { return Entry.Sound == Sound; });
}

const TCHAR* UAedirUISoundTable::GetName(EAedirUISound Sound)
{
	static TArray<FString> Names;
	if (Names.IsEmpty())
	{
		const UEnum* Enum = StaticEnum<EAedirUISound>();
		for (int32 Index = 0; Index < static_cast<int32>(EAedirUISound::Count); ++Index)
		{
			Names.Add(Enum->GetNameStringByValue(Index));
		}
	}
	const int32 Index = static_cast<int32>(Sound);
	return Names.IsValidIndex(Index) ? *Names[Index] : TEXT("Unknown");
}

float UAedirUISoundTable::GetGroupGain(EAedirUISound Sound) const
{
	const int32 Index = static_cast<int32>(Sound);
	const int32 FirstItem = static_cast<int32>(EAedirUISound::BladeUp);
	const bool bItemPickUp = Index >= FirstItem && Index < static_cast<int32>(EAedirUISound::TorchOut) && (Index - FirstItem) % 2 == 0;
	if (bItemPickUp)
	{
		return FMath::Pow(10.f, ItemPickUpVolumeDb / 20.f);
	}
	return Sound == EAedirUISound::ItemRelease ? FMath::Pow(10.f, ItemDropVolumeDb / 20.f) : 1.f;
}

EAedirUISound UAedirUISoundTable::GetItemSound(EAedirItemSoundKind Kind, bool bPickUp)
{
	return static_cast<EAedirUISound>(static_cast<int32>(EAedirUISound::BladeUp) + 2 * static_cast<int32>(Kind) + (bPickUp ? 0 : 1));
}

EAedirItemSoundKind UAedirUISoundTable::GetItemKind(const AAedirItemActor* Item)
{
	if (!Item)
	{
		return EAedirItemSoundKind::Wood;
	}

	// The catalog's name for the thing tells the kinds that have no class of their own.
	const AAedirCatalogItem* Catalog = Cast<AAedirCatalogItem>(Item);
	const FString Id = Catalog ? Catalog->CatalogId.ToString() : FString();
	if (ItemIdHas(Id, { TEXT("Torch") })) { return EAedirItemSoundKind::Torch; }
	if (ItemIdHas(Id, { TEXT("Arrow"), TEXT("Bolt"), TEXT("Quiver") })) { return EAedirItemSoundKind::Ammo; }
	if (ItemIdHas(Id, { TEXT("Bow") })) { return EAedirItemSoundKind::Bow; }
	if (ItemIdHas(Id, { TEXT("Key") })) { return EAedirItemSoundKind::Key; }
	if (ItemIdHas(Id, { TEXT("Gold"), TEXT("Coin"), TEXT("Purse") })) { return EAedirItemSoundKind::Gold; }
	if (ItemIdHas(Id, { TEXT("Scroll") })) { return EAedirItemSoundKind::Scroll; }
	if (ItemIdHas(Id, { TEXT("Potion") })) { return EAedirItemSoundKind::Potion; }
	if (ItemIdHas(Id, { TEXT("Staff"), TEXT("Spear") })) { return EAedirItemSoundKind::Staff; }
	if (ItemIdHas(Id, { TEXT("Jug"), TEXT("Carafe"), TEXT("Bucket") })) { return EAedirItemSoundKind::Wood; }
	if (ItemIdHas(Id, { TEXT("Chain"), TEXT("Pot"), TEXT("Tongs"), TEXT("Shovel") })) { return EAedirItemSoundKind::Metal; }
	if (ItemIdHas(Id, { TEXT("Coal"), TEXT("Boulder"), TEXT("Stone"), TEXT("Rock") })) { return EAedirItemSoundKind::Stone; }

	switch (Item->ItemClass)
	{
	case EAedirItemClass::Weapon:
		return Item->GetDamageType() == EAedirDamageType::Blunt ? EAedirItemSoundKind::Blunt : EAedirItemSoundKind::Blade;
	case EAedirItemClass::Armor:
		if (Item->IsShield())
		{
			return EAedirItemSoundKind::Wood;
		}
		if (Item->ArmorMaterial == EAedirArmorMaterial::Plate || Item->ArmorMaterial == EAedirArmorMaterial::Mail)
		{
			return EAedirItemSoundKind::HeavyArmour;
		}
		// Soft armour that protects is leather; the rest is plain cloth.
		return Item->ArmorProtection >= 0.2f ? EAedirItemSoundKind::LightArmour : EAedirItemSoundKind::Clothing;
	case EAedirItemClass::Book:
		return EAedirItemSoundKind::Book;
	case EAedirItemClass::Poison:
		return EAedirItemSoundKind::Potion;
	case EAedirItemClass::Food:
		return EAedirItemSoundKind::Ingredient;
	case EAedirItemClass::Object:
		return Item->Weight > 12.f ? EAedirItemSoundKind::Stone : EAedirItemSoundKind::Wood;
	default:
		return EAedirItemSoundKind::Wood;
	}
}

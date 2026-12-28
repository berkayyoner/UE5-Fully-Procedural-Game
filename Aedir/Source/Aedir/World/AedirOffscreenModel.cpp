#include "World/AedirOffscreenModel.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

#include "Combat/AedirCombatComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Items/AedirItemCatalog.h"
#include "World/AedirOffscreenSettings.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	// How far back in the store a new blood trace looks for one to join.
	constexpr int32 OffscreenMergeLookBack = 48;
	// Past the most kept, this share more is let in before the oldest are given up in one go, so the store is not shifted
	// for every trace.
	constexpr float OffscreenCapSlack = 0.1f;

	bool OffscreenBoneIsLeg(const FString& Bone)
	{
		return Bone.StartsWith(TEXT("thigh")) || Bone.StartsWith(TEXT("calf")) || Bone.StartsWith(TEXT("foot")) || Bone.StartsWith(TEXT("ball"));
	}

	const FAedirItemDef* OffscreenFind(FName Id)
	{
		return Id.IsNone() ? nullptr : UAedirItemCatalog::Find(Id);
	}

	// A blow lands somewhere on the part it strikes: the bones of each part, the trunk's spine most.
	FName OffscreenPickBone(EAedirBodyZone Zone, FRandomStream& Random)
	{
		static const TCHAR* const Head[] = { TEXT("head"), TEXT("head"), TEXT("head"), TEXT("neck_01") };
		static const TCHAR* const Torso[] = { TEXT("spine_03"), TEXT("spine_03"), TEXT("spine_02"), TEXT("spine_01"), TEXT("pelvis"), TEXT("clavicle_l"), TEXT("clavicle_r") };
		static const TCHAR* const Arm[] = { TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("hand_l"), TEXT("hand_r") };
		static const TCHAR* const Leg[] = { TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r") };
		switch (Zone)
		{
		case EAedirBodyZone::Head:
			return FName(Head[Random.RandHelper(UE_ARRAY_COUNT(Head))]);
		case EAedirBodyZone::Arm:
			return FName(Arm[Random.RandHelper(UE_ARRAY_COUNT(Arm))]);
		case EAedirBodyZone::Leg:
			return FName(Leg[Random.RandHelper(UE_ARRAY_COUNT(Leg))]);
		case EAedirBodyZone::Torso:
		default:
			return FName(Torso[Random.RandHelper(UE_ARRAY_COUNT(Torso))]);
		}
	}

	float OffscreenSkillOf(const FAedirOffscreenRecord& Record, const FAedirItemDef* Weapon)
	{
		const EAedirSkill Skill = Weapon && Weapon->bTwoHanded ? EAedirSkill::TwoHandedWeapon : EAedirSkill::SingleHandWeapon;
		const int32 Index = static_cast<int32>(Skill);
		return Record.Skills.IsValidIndex(Index) ? FMath::Clamp(Record.Skills[Index] / 100.f, 0.f, 1.f) : 0.f;
	}

	// How fit to fight it is: out of breath and dazed it does everything worse.
	float OffscreenFitness(const FAedirOffscreenRecord& Record, const UAedirOffscreenSettings& Settings)
	{
		const float Breath = Record.MaxStamina > 0.f ? FMath::Clamp(Record.Stamina / Record.MaxStamina, 0.f, 1.f) : 1.f;
		const float Wits = FMath::Clamp(Record.Consciousness / 100.f, 0.f, 1.f);
		return (1.f - Settings.TiredShare * (1.f - Breath)) * FMath::Lerp(0.5f, 1.f, Wits);
	}

	FVector OffscreenFlat(const FVector& Vector)
	{
		return FVector(Vector.X, Vector.Y, 0.0);
	}
}

namespace AedirOffscreen
{
	const FAedirRoutineSlot* PickSlot(const TArray<FAedirRoutineSlot>& Schedule, float Hour)
	{
		const FAedirRoutineSlot* Best = nullptr;
		const FAedirRoutineSlot* Latest = nullptr;
		for (const FAedirRoutineSlot& Slot : Schedule)
		{
			if (Slot.StartHour <= Hour && (!Best || Slot.StartHour > Best->StartHour))
			{
				Best = &Slot;
			}
			if (!Latest || Slot.StartHour > Latest->StartHour)
			{
				Latest = &Slot;
			}
		}
		return Best ? Best : Latest;
	}

	TArray<FAedirRoutineSlot> MakeDaySchedule(const FVector& Home, float HomeYaw, const FVector& Work, float WorkYaw, const FVector& Eat, float EatYaw, const UAedirOffscreenSettings& Settings)
	{
		const auto Make = [](float Hour, EAedirActivity Activity, const FVector& Place, float Yaw)
		{
			FAedirRoutineSlot Slot;
			Slot.StartHour = FMath::Fmod(FMath::Max(Hour, 0.f), 24.f);
			Slot.Activity = Activity;
			Slot.Place = Place;
			Slot.Yaw = Yaw;
			return Slot;
		};
		return {
			Make(Settings.WakeHour, EAedirActivity::Eat, Home, HomeYaw),
			Make(Settings.WorkHour, EAedirActivity::Work, Work, WorkYaw),
			Make(Settings.MealHour, EAedirActivity::Eat, Eat, EatYaw),
			Make(Settings.MealHour + 1.f, EAedirActivity::Work, Work, WorkYaw),
			Make(Settings.WorkEndHour, EAedirActivity::Idle, Eat, EatYaw),
			Make(Settings.SleepHour, EAedirActivity::Sleep, Home, HomeYaw)
		};
	}

	TArray<FAedirRoutineSlot> MakeGuardSchedule(const FVector& Home, float HomeYaw, const TArray<FVector>& Posts, const UAedirOffscreenSettings& Settings)
	{
		TArray<FAedirRoutineSlot> Schedule;
		const float From = FMath::Clamp(static_cast<float>(Settings.GuardShiftHours.X), 0.f, 24.f);
		const float To = FMath::Clamp(static_cast<float>(Settings.GuardShiftHours.Y), From, 24.f);
		FAedirRoutineSlot& Wake = Schedule.AddDefaulted_GetRef();
		Wake.StartHour = FMath::Max(From - 0.5f, 0.f);
		Wake.Activity = EAedirActivity::Eat;
		Wake.Place = Home;
		Wake.Yaw = HomeYaw;
		// Post after post through the watch, round and round.
		int32 Post = 0;
		for (float Hour = From; Hour < To && !Posts.IsEmpty(); Hour += FMath::Max(Settings.GuardPostHours, 0.25f))
		{
			FAedirRoutineSlot& Watch = Schedule.AddDefaulted_GetRef();
			Watch.StartHour = Hour;
			Watch.Activity = EAedirActivity::Guard;
			Watch.Place = Posts[Post % Posts.Num()];
			const FVector Next = Posts[(Post + 1) % Posts.Num()];
			Watch.Yaw = static_cast<float>((Watch.Place - Next).Rotation().Yaw);
			++Post;
		}
		FAedirRoutineSlot& Meal = Schedule.AddDefaulted_GetRef();
		Meal.StartHour = To;
		Meal.Activity = EAedirActivity::Eat;
		Meal.Place = Home;
		Meal.Yaw = HomeYaw;
		FAedirRoutineSlot& Sleep = Schedule.AddDefaulted_GetRef();
		Sleep.StartHour = FMath::Max(Settings.SleepHour, To);
		Sleep.Activity = EAedirActivity::Sleep;
		Sleep.Place = Home;
		Sleep.Yaw = HomeYaw;
		return Schedule;
	}

	TArray<FAedirRoutineSlot> MakeRoamSchedule(const TArray<FVector>& Places, float HoursEach, const UAedirOffscreenSettings& Settings)
	{
		TArray<FAedirRoutineSlot> Schedule;
		if (Places.IsEmpty())
		{
			return Schedule;
		}
		int32 Place = 1;
		for (float Hour = Settings.WakeHour; Hour < Settings.SleepHour; Hour += FMath::Max(HoursEach, 0.25f))
		{
			FAedirRoutineSlot& Slot = Schedule.AddDefaulted_GetRef();
			Slot.StartHour = Hour;
			Slot.Activity = EAedirActivity::Travel;
			Slot.Place = Places[Place % Places.Num()];
			Slot.Yaw = static_cast<float>((Slot.Place - Places[(Place + Places.Num() - 1) % Places.Num()]).Rotation().Yaw);
			++Place;
		}
		FAedirRoutineSlot& Sleep = Schedule.AddDefaulted_GetRef();
		Sleep.StartHour = Settings.SleepHour;
		Sleep.Activity = EAedirActivity::Sleep;
		Sleep.Place = Places[0];
		return Schedule;
	}

	bool HasLegsToStand(const FAedirOffscreenRecord& Record)
	{
		if (BreakLevel(Record.BrokenLimbs, EAedirLimb::LeftLeg) >= 2 || BreakLevel(Record.BrokenLimbs, EAedirLimb::RightLeg) >= 2)
		{
			return false;
		}
		for (const FName& Bone : Record.SeveredBones)
		{
			if (OffscreenBoneIsLeg(Bone.ToString()))
			{
				return false;
			}
		}
		return true;
	}

	bool CanStand(const FAedirOffscreenRecord& Record)
	{
		return Record.State != EAedirOffscreenState::Dead && Record.State != EAedirOffscreenState::Dying && Record.DyingSecondsLeft <= 0.f && Record.Blood > 0.f
			&& !Record.bKnockedOut && HasLegsToStand(Record);
	}

	float SpeedShare(const FAedirOffscreenRecord& Record, const UAedirOffscreenSettings& Settings)
	{
		if (!CanStand(Record))
		{
			return 0.f;
		}
		const float Health = Record.MaxHealth > 0.f ? FMath::Clamp(Record.Health / Record.MaxHealth, 0.f, 1.f) : 0.f;
		const float From = FMath::Max(Settings.SlowFromHealthShare, 0.01f);
		float Share = Health >= From ? 1.f : FMath::Lerp(Settings.SlowestSpeedShare, 1.f, Health / From);
		if (GaitOf(Record, false) == EAedirGaitKind::Limp)
		{
			Share *= Settings.LimpSpeedShare;
		}
		return Share;
	}

	EAedirGaitKind GaitOf(const FAedirOffscreenRecord& Record, bool bRun)
	{
		if (BreakLevel(Record.BrokenLimbs, EAedirLimb::LeftLeg) == 1 || BreakLevel(Record.BrokenLimbs, EAedirLimb::RightLeg) == 1)
		{
			return EAedirGaitKind::Limp;
		}
		return bRun ? EAedirGaitKind::Run : EAedirGaitKind::Walk;
	}

	void GetVisibleFlow(const TArray<FAedirWound>& Wounds, double Clock, const UAedirOffscreenSettings& Settings, float& OutDropsPerSecond, float& OutMlPerSecond)
	{
		OutDropsPerSecond = 0.f;
		OutMlPerSecond = 0.f;
		const UAedirWoundComponent* Rules = GetDefault<UAedirWoundComponent>();
		const float MeanGap = FMath::Max(0.5f * static_cast<float>(Settings.DripGapSecondsMinMax.X + Settings.DripGapSecondsMinMax.Y), 0.01f);
		for (const FAedirWound& Wound : Wounds)
		{
			const float Age = static_cast<float>(FMath::Max(Clock - Wound.StartServerTime, 0.0));
			if (Wound.Type == EAedirWoundType::Cut)
			{
				// A drop for every CutDripDropMl it lets out, at most CutDripsMostPerSecond.
				const float Flow = Rules->GetCutFlowMlPerSecond(Wound, Age);
				if (Flow > 0.f)
				{
					OutDropsPerSecond += FMath::Min(Flow / FMath::Max(Rules->CutDripDropMl, 0.005f), Rules->CutDripsMostPerSecond);
					OutMlPerSecond += Flow;
				}
			}
			else if (Wound.Type != EAedirWoundType::Bruise)
			{
				// A stab or a split by its bleeding, as UAedirWoundComponent::UpdateWoundVisuals drips it.
				const float Rate = UAedirWoundComponent::ComputeBleedRate(Wound.Type, Wound.GetSeverity(), Age, Rules->GetBleedScale(Wound));
				if (Rate > 0.f)
				{
					const float Drips = FMath::Clamp(Rate * (Wound.Type == EAedirWoundType::Split ? Rules->SplitDripsPerBleed : 1.f), static_cast<float>(Settings.DripRateMinMax.X), static_cast<float>(Settings.DripRateMinMax.Y)) / MeanGap;
					OutDropsPerSecond += Drips;
					OutMlPerSecond += Drips * Settings.NonCutDropMl;
				}
			}
		}
	}

	bool BleedsOntoFeet(const TArray<FAedirWound>& Wounds, double Clock)
	{
		for (const FAedirWound& Wound : Wounds)
		{
			if (Wound.Type != EAedirWoundType::Bruise && OffscreenBoneIsLeg(Wound.Bone.ToString())
				&& UAedirWoundComponent::ComputeBleedRate(Wound.Type, Wound.GetSeverity(), static_cast<float>(Clock - Wound.StartServerTime)) > 0.f)
			{
				return true;
			}
		}
		return false;
	}

	bool IsShod(const FAedirOffscreenRecord& Record)
	{
		for (const FAedirOffscreenItem& Item : Record.Gear)
		{
			const FAedirItemDef* Def = Item.Slot == EAedirGearSlot::Worn ? OffscreenFind(Item.CatalogId) : nullptr;
			if (Def && (Def->ArmorBones.Contains(FName(TEXT("foot_l"))) || Def->ArmorAttachBone == FName(TEXT("foot_l"))))
			{
				return true;
			}
		}
		return false;
	}

	float Walk(FAedirOffscreenRecord& Record, const FVector& Target, float Speed, bool bRun, float Seconds, double Clock, const FWeatherSums& Weather, const UAedirOffscreenSettings& Settings, FTraceSink& Sink)
	{
		const FVector To = OffscreenFlat(Target - Record.Location);
		const float Left = static_cast<float>(To.Size());
		if (Speed <= 0.f || Seconds <= 0.f || Left < 1.f)
		{
			return 0.f;
		}
		// Blood that gathered where it stood stays there as it goes.
		if (Record.PoolMl > 0.f)
		{
			BleedInPlace(Record, 0.f, Clock, Weather, Settings, Sink, true);
		}
		const FVector Way = To / Left;
		const float Go = FMath::Min(Left, Speed * Seconds);
		Record.Yaw = static_cast<float>(Way.Rotation().Yaw);

		// Its prints, a step apart, each foot to its own side.
		const float Step = FMath::Max((bRun ? static_cast<float>(Settings.StepWalkRunCm.Y) : static_cast<float>(Settings.StepWalkRunCm.X)) * FMath::Max(Record.BodyScale, 0.1f), 10.f);
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Way);
		const EAedirGaitKind Gait = GaitOf(Record, bRun);
		const bool bShod = IsShod(Record);
		const float Bloody = BleedsOntoFeet(Record.Wounds, Clock) ? 0.6f : 0.f;
		const FVector Start = Record.Location;
		if (Record.StepLeftCm <= 0.f || Record.StepLeftCm > Step)
		{
			Record.StepLeftCm = Step;
		}
		float At = Record.StepLeftCm;
		for (; At <= Go; At += Step)
		{
			const bool bLeft = Record.NextFoot == 0;
			FAedirFootprintTrace& Print = Sink.Prints.AddDefaulted_GetRef();
			Print.Location = Start + Way * At + Side * (bLeft ? -Settings.FootSideCm : Settings.FootSideCm) * Record.BodyScale;
			Print.Yaw = Record.Yaw;
			Print.FootCm = Settings.FootCm * Record.BodyScale;
			Print.bLeft = bLeft;
			Print.bShod = bShod;
			Print.Gait = Gait;
			Print.Strength = static_cast<float>(Settings.FootprintStrengthDepth.X);
			// A limping foot drags, a running one comes down harder.
			Print.Depth = static_cast<float>(Settings.FootprintStrengthDepth.Y) * (Gait == EAedirGaitKind::Run ? 1.2f : 1.f);
			Print.Bloody = Bloody;
			Print.Clock = Clock + At / Speed;
			Print.RainAt = Weather.Rain;
			Print.SnowAt = Weather.Snow;
			Record.NextFoot = bLeft ? 1 : 0;
		}
		Record.StepLeftCm = At - Go;

		// Its drops, as far apart as it goes in the time between two of them, gathered by every BloodMergeCm of the way.
		float DropsPerSecond = 0.f;
		float MlPerSecond = 0.f;
		GetVisibleFlow(Record.Wounds, Clock, Settings, DropsPerSecond, MlPerSecond);
		if (DropsPerSecond > 0.f)
		{
			const float Gap = Speed / DropsPerSecond;
			const float DropMl = MlPerSecond / DropsPerSecond;
			const float Gather = FMath::Max(Settings.BloodMergeCm, 1.f);
			float From = 0.f;
			int32 Drops = 0;
			float DripAt = FMath::Clamp(Record.DripLeftCm, 0.f, Gap);
			for (; DripAt <= Go; DripAt += Gap)
			{
				++Drops;
				if (DripAt - From >= Gather || DripAt + Gap > Go)
				{
					FAedirBloodTrace& Trace = Sink.Blood.AddDefaulted_GetRef();
					const float Middle = 0.5f * (From + DripAt);
					Trace.Location = Start + Way * Middle;
					Trace.Way = FVector2f(static_cast<float>(Way.X), static_cast<float>(Way.Y));
					Trace.Drops = Drops;
					Trace.Ml = Drops * DropMl;
					Trace.SpreadCm = FMath::Max(0.5f * (DripAt - From), 5.f);
					Trace.Clock = Clock + DripAt / Speed;
					Trace.RainAt = Weather.Rain;
					From = DripAt;
					Drops = 0;
				}
			}
			Record.DripLeftCm = DripAt - Go;
		}

		Record.Location = Start + Way * Go;
		return Go;
	}

	void BleedInPlace(FAedirOffscreenRecord& Record, float Seconds, double Clock, const FWeatherSums& Weather, const UAedirOffscreenSettings& Settings, FTraceSink& Sink, bool bFlush)
	{
		float DropsPerSecond = 0.f;
		float MlPerSecond = 0.f;
		if (Seconds > 0.f)
		{
			GetVisibleFlow(Record.Wounds, Clock, Settings, DropsPerSecond, MlPerSecond);
		}
		if (MlPerSecond > 0.f)
		{
			if (Record.PoolMl <= 0.f || FVector::Dist2D(Record.PoolAt, Record.Location) > Settings.PoolMergeCm)
			{
				if (Record.PoolMl > 0.f)
				{
					BleedInPlace(Record, 0.f, Clock, Weather, Settings, Sink, true);
				}
				Record.PoolAt = Record.Location;
			}
			Record.PoolMl += MlPerSecond * Seconds;
		}
		if (Record.PoolMl > 0.f && (bFlush || Record.PoolMl >= Settings.PoolLeastMl))
		{
			FAedirBloodTrace& Pool = Sink.Blood.AddDefaulted_GetRef();
			Pool.Location = Record.PoolAt;
			Pool.bPool = true;
			Pool.Ml = Record.PoolMl;
			Pool.Drops = 1;
			Pool.Clock = Clock + Seconds;
			Pool.RainAt = Weather.Rain;
			Record.PoolMl = 0.f;
		}
	}

	FName GetWeaponId(const FAedirOffscreenRecord& Record)
	{
		FName Left;
		for (const FAedirOffscreenItem& Item : Record.Gear)
		{
			const FAedirItemDef* Def = OffscreenFind(Item.CatalogId);
			if (!Def || Def->ItemClass != EAedirItemClass::Weapon)
			{
				continue;
			}
			if (Item.Slot == EAedirGearSlot::RightHand)
			{
				return Item.CatalogId;
			}
			if (Item.Slot == EAedirGearSlot::LeftHand)
			{
				Left = Item.CatalogId;
			}
		}
		if (!Left.IsNone())
		{
			return Left;
		}
		// In a fight a weapon at the belt is drawn.
		for (const FAedirOffscreenItem& Item : Record.Gear)
		{
			const FAedirItemDef* Def = OffscreenFind(Item.CatalogId);
			if (Def && Def->ItemClass == EAedirItemClass::Weapon && Item.Slot == EAedirGearSlot::Waist)
			{
				return Item.CatalogId;
			}
		}
		return NAME_None;
	}

	FBlow WorkOutBlow(const FAedirOffscreenRecord& Striker, const FAedirOffscreenRecord& Victim, FRandomStream& Random, const UAedirOffscreenSettings& Settings)
	{
		FBlow Blow;
		const UAedirCombatComponent* Combat = GetDefault<UAedirCombatComponent>();
		const UAedirStatsComponent* Stats = GetDefault<UAedirStatsComponent>();
		const FAedirItemDef* Weapon = OffscreenFind(GetWeaponId(Striker));
		const FAedirItemDef* VictimWeapon = OffscreenFind(GetWeaponId(Victim));
		const float Fit = OffscreenFitness(Striker, Settings);

		// Whether it lands, and whether the foe turns it aside; one down on the ground is struck at will.
		const bool bVictimUp = CanStand(Victim);
		const float Hit = bVictimUp ? FMath::Lerp(static_cast<float>(Settings.HitChanceMinMax.X), static_cast<float>(Settings.HitChanceMinMax.Y), OffscreenSkillOf(Striker, Weapon)) * Fit : 1.f;
		if (Random.FRand() >= Hit)
		{
			return Blow;
		}
		const float Guard = bVictimUp ? FMath::Lerp(static_cast<float>(Settings.GuardChanceMinMax.X), static_cast<float>(Settings.GuardChanceMinMax.Y), OffscreenSkillOf(Victim, VictimWeapon)) * OffscreenFitness(Victim, Settings) : 0.f;
		if (Random.FRand() < Guard)
		{
			Blow.bGuarded = true;
			return Blow;
		}
		Blow.bLanded = true;

		// Where: by the weights of the parts, a bone of it.
		const float Weights[4] = { FMath::Max(Settings.ZoneWeights.X, 0.f), FMath::Max(Settings.ZoneWeights.Y, 0.f), FMath::Max(Settings.ZoneWeights.Z, 0.f), FMath::Max(Settings.ZoneWeights.W, 0.f) };
		const EAedirBodyZone Zones[4] = { EAedirBodyZone::Head, EAedirBodyZone::Torso, EAedirBodyZone::Arm, EAedirBodyZone::Leg };
		float Roll = Random.FRand() * FMath::Max(Weights[0] + Weights[1] + Weights[2] + Weights[3], KINDA_SMALL_NUMBER);
		Blow.Zone = EAedirBodyZone::Torso;
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (Roll < Weights[Index])
			{
				Blow.Zone = Zones[Index];
				break;
			}
			Roll -= Weights[Index];
		}
		Blow.Bone = OffscreenPickBone(Blow.Zone, Random);
		Blow.bHead = Blow.Zone == EAedirBodyZone::Head;

		// How hard: the striking part's weight that lands at the point that strikes, and how fast the arm brings it.
		const float StrengthShare = FMath::Clamp((Striker.Strength - Stats->StrengthMin) / FMath::Max(Stats->StrengthMax - Stats->StrengthMin, 1.f), 0.f, 1.f);
		float Mass = Settings.FistMassKg;
		float Speed = FMath::Lerp(static_cast<float>(Settings.FistSpeedCmPerSecMinMax.X), static_cast<float>(Settings.FistSpeedCmPerSecMinMax.Y), StrengthShare);
		if (Weapon)
		{
			// A stiff body turning about its middle of weight: what lands of it at a point three quarters of the way out.
			const bool bHeadHeavy = Weapon->DamageType == EAedirDamageType::Blunt || Weapon->Id.ToString().Contains(TEXT("Axe"));
			const float Balance = bHeadHeavy ? Combat->HeadHeavyBalanceShare : Combat->WeaponBalanceShare;
			const float Length = FMath::Max(Weapon->WeaponLengthCm, 1.f);
			const float Radius = Length * FMath::Max(static_cast<float>(bHeadHeavy ? Combat->WeaponTurnRadiusShare.Y : Combat->WeaponTurnRadiusShare.X), 0.05f);
			const float FromMiddle = FMath::Abs(0.75f - Balance) * Length;
			const float AtPoint = Weapon->WeightKg / (1.f + FMath::Square(FromMiddle / Radius));
			Mass = FMath::Lerp(Weapon->WeightKg, AtPoint, Combat->WeaponPointMassShare) + Settings.ArmMassKg * Combat->WeaponArmMassShare;
			Speed = FMath::Lerp(static_cast<float>(Settings.WeaponSpeedCmPerSecMinMax.X), static_cast<float>(Settings.WeaponSpeedCmPerSecMinMax.Y), StrengthShare);
		}
		Blow.EnergyJoules = UAedirCombatComponent::ComputeImpactEnergy(Mass, Speed * Fit);
		Blow.DamageType = Weapon ? Weapon->DamageType : EAedirDamageType::Blunt;

		// What is worn there: the piece that takes the most of it.
		EAedirArmorMaterial Material = EAedirArmorMaterial::Soft;
		for (const FAedirOffscreenItem& Item : Victim.Gear)
		{
			const FAedirItemDef* Def = Item.Slot == EAedirGearSlot::Worn ? OffscreenFind(Item.CatalogId) : nullptr;
			if (!Def)
			{
				continue;
			}
			const bool bCovers = Def->ArmorBones.IsEmpty() ? Def->ArmorZone == Blow.Zone : Def->ArmorBones.Contains(Blow.Bone);
			if (bCovers && Def->ArmorProtection > Blow.Protection)
			{
				Blow.Protection = FMath::Clamp(Def->ArmorProtection, 0.f, 0.9f);
				Material = Def->ArmorMaterial;
			}
		}
		// An edge or a point that cannot get through mail or plate lands through it as a blunt blow; padding takes its share.
		if (Blow.Protection > 0.f && Blow.DamageType != EAedirDamageType::Blunt)
		{
			const float Through = Material == EAedirArmorMaterial::Plate ? Combat->BladePlateJoules : Material == EAedirArmorMaterial::Mail ? Combat->BladeMailJoules : Combat->BladePaddingJoules;
			if (Material != EAedirArmorMaterial::Soft && Blow.EnergyJoules < Through)
			{
				Blow.DamageType = EAedirDamageType::Blunt;
			}
			else
			{
				Blow.EnergyJoules = FMath::Max(Blow.EnergyJoules - Through, 0.f);
			}
		}

		// The harm to the health, as UAedirCombatComponent weighs a weapon's and a fist's.
		const float Zone = UAedirCombatComponent::GetZoneDamageMultiplier(Blow.Zone);
		if (Weapon)
		{
			const float Ramp = FMath::Clamp(FMath::GetRangePct(Combat->WeaponNoHarmJoules, FMath::Max(Combat->WeaponFullHarmJoules, Combat->WeaponNoHarmJoules + 1.f), Blow.EnergyJoules), 0.f, 1.f);
			Blow.Harm = (Weapon->FlatDamage + Blow.EnergyJoules * Combat->WeaponEnergyDamageScale) * Combat->WeaponDamageShare * Ramp * Zone * (1.f - Blow.Protection);
			Blow.HarmKind = EAedirHarm::Blow;
		}
		else
		{
			const float Ramp = FMath::Clamp(FMath::GetRangePct(Combat->FistNoHarmJoules, FMath::Max(Combat->FistFullHarmJoules, Combat->FistNoHarmJoules + 1.f), Blow.EnergyJoules), 0.f, 1.f);
			const float Share = Blow.Zone == EAedirBodyZone::Head ? Combat->FistHeadShare : Blow.Zone == EAedirBodyZone::Arm ? Combat->FistArmShare : Blow.Zone == EAedirBodyZone::Leg ? Combat->FistLegShare : Combat->FistTrunkShare;
			Blow.Harm = (Combat->FistDamage + Blow.EnergyJoules * Combat->ImpactDamageScale) * Ramp * Share * (1.f - Blow.Protection);
			Blow.HarmKind = Blow.bHead ? EAedirHarm::HeadKnock : EAedirHarm::Knock;
		}
		Blow.Harm = FMath::Min(Blow.Harm, Victim.MaxHealth * (Blow.bHead ? Combat->HeadBlowMaxHealthShare : Combat->BlowMaxHealthShare));
		if (Blow.bHead)
		{
			Blow.Senses = FMath::Max(Blow.EnergyJoules * (1.f - Blow.Protection) - Combat->SensesFreeJoules, 0.f) * Combat->SensesPerJoule;
		}

		// The wound, as the wound component judges a blow of that kind and energy through that armour.
		if (UAedirWoundComponent::ShouldCreateWound(Blow.DamageType, Blow.EnergyJoules, Blow.Protection))
		{
			Blow.bWound = true;
			Blow.WoundType = UAedirWoundComponent::ClassifyWound(Blow.DamageType);
			Blow.Severity = UAedirWoundComponent::ComputeSeverity(Blow.DamageType, Blow.EnergyJoules, Blow.Protection);
			if (Blow.WoundType == EAedirWoundType::Cut)
			{
				// Through the skin into the muscle by what is left past the skin, to the bone past the muscle too.
				Blow.DeepShare = FMath::Clamp((Blow.EnergyJoules - Combat->BladeSkinJoules) / FMath::Max(Combat->BladeMuscleJoules, 1.f), 0.f, 1.f);
				Blow.bToBone = Blow.EnergyJoules > Combat->BladeSkinJoules + Combat->BladeMuscleJoules;
			}
			else if (Blow.WoundType == EAedirWoundType::Bruise)
			{
				// Blows landing on the same place again and again burst the skin there.
				int32 Before = 0;
				for (const FAedirWound& Wound : Victim.Wounds)
				{
					Before += Wound.Bone == Blow.Bone && (Wound.Type == EAedirWoundType::Bruise || Wound.Type == EAedirWoundType::Split) ? 1 : 0;
				}
				if (Before + 1 >= Settings.SplitAfterBlows)
				{
					Blow.WoundType = EAedirWoundType::Split;
				}
			}
		}

		// A blunt blow hard enough for the victim's build breaks the bone of a limb it lands on.
		EAedirLimb Limb;
		const int32 Level = UAedirWoundComponent::GetBoneBreakLevel(Blow.Bone);
		if (Blow.DamageType == EAedirDamageType::Blunt && Level > 0 && UAedirCombatComponent::GetBoneLimb(Blow.Bone, Limb))
		{
			const bool bArm = Limb == EAedirLimb::LeftArm || Limb == EAedirLimb::RightArm;
			const FVector2D& Range = bArm ? (Level >= 3 ? Combat->BlowBreakUpperArmJoulesMinMax : Combat->BlowBreakForearmJoulesMinMax) : (Level >= 3 ? Combat->BlowBreakThighJoulesMinMax : Combat->BlowBreakShinJoulesMinMax);
			const float Build = FMath::Clamp(FMath::GetRangePct(static_cast<float>(Combat->BlowBreakStrengthMinMax.X), static_cast<float>(Combat->BlowBreakStrengthMinMax.Y), Victim.Strength), 0.f, 1.f);
			const float Needed = FMath::Lerp(static_cast<float>(Range.X), static_cast<float>(Range.Y), Build);
			const float Counted = Blow.EnergyJoules * (1.f - Blow.Protection) * (Level == 1 ? Combat->BlowBreakEndShare : 1.f);
			if (Counted >= Needed)
			{
				Blow.BreakLevel = Level;
				Blow.BreakLimb = Limb;
			}
		}
		return Blow;
	}

	float RoundSecondsOf(const FAedirOffscreenRecord& Record, const UAedirOffscreenSettings& Settings)
	{
		return FMath::Max(Settings.RoundSeconds, 0.2f) * (1.f + Settings.CalmRoundShare * (1.f - FMath::Clamp(Record.Aggression, 0.f, 1.f)));
	}

	bool WantsToFlee(const FAedirOffscreenRecord& Record, const UAedirOffscreenSettings& Settings)
	{
		const float Health = Record.MaxHealth > 0.f ? Record.Health / Record.MaxHealth : 0.f;
		const float Below = FMath::Lerp(static_cast<float>(Settings.FleeHealthShareMinMax.X), static_cast<float>(Settings.FleeHealthShareMinMax.Y), FMath::Clamp(Record.Aggression, 0.f, 1.f));
		return Health < Below || Record.Blood / 100.f < Settings.FleeBloodShare;
	}

	FAedirWound MakeWound(const FAedirOffscreenRecord& Record, const FBlow& Blow, double Clock, FRandomStream& Random)
	{
		FAedirWound Wound;
		// An id none of its wounds has.
		for (int32 Candidate = 1; Candidate < 256; ++Candidate)
		{
			if (!Record.Wounds.ContainsByPredicate([Candidate](const FAedirWound& Other) { return Other.Id == Candidate; }))
			{
				Wound.Id = static_cast<uint8>(Candidate);
				break;
			}
		}
		Wound.Bone = Blow.Bone;
		Wound.Type = Blow.WoundType;
		Wound.Severity255 = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Blow.Severity * 255.f), 1, 255));
		Wound.StartServerTime = static_cast<float>(Clock);
		Wound.Deep255 = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Blow.DeepShare * 255.f), 0, 255));
		Wound.bToBone = Blow.bToBone;
		Wound.BruiseMm = Blow.WoundType == EAedirWoundType::Bruise || Blow.WoundType == EAedirWoundType::Split ? static_cast<uint8>(Random.RandRange(25, 45)) : 0;
		// Not laid on the skin yet: a body made of the record finds the skin round the bone the way Along points out of it
		// (UAedirOffscreenBody::LayOffscreenWounds).
		Wound.Offset = FVector::ZeroVector;
		Wound.Normal = FVector::ZeroVector;
		Wound.Along = Random.GetUnitVector();
		return Wound;
	}

	float WashedShare(double RainSince, float RainSeconds)
	{
		return 1.f - FMath::Exp(-static_cast<float>(FMath::Max(RainSince, 0.0)) / FMath::Max(RainSeconds, 1.f));
	}

	float FootprintLeft(double AgeSeconds, float LifeSeconds, double RainSince, double SnowSince, const UAedirOffscreenSettings& Settings)
	{
		// Faded as UAedirFootprintSubsystem fades a print, slowly at first and at the end.
		const float Life = 1.f - FMath::SmoothStep(0.f, 1.f, static_cast<float>(FMath::Max(AgeSeconds, 0.0) / FMath::Max(LifeSeconds, 1.f)));
		const float Rained = 1.f - WashedShare(RainSince, Settings.FootprintRainSeconds);
		const float Snowed = 1.f - FMath::Clamp(static_cast<float>(FMath::Max(SnowSince, 0.0)) / FMath::Max(Settings.FootprintSnowSeconds, 1.f), 0.f, 1.f);
		return FMath::Clamp(Life * Rained * Snowed, 0.f, 1.f);
	}

	int32 AddBloodTrace(TArray<FAedirBloodTrace>& Store, const FAedirBloodTrace& Trace, const UAedirOffscreenSettings& Settings)
	{
		const float Reach = Trace.bPool ? Settings.PoolMergeCm : Settings.BloodMergeCm;
		for (int32 Index = Store.Num() - 1; Index >= FMath::Max(Store.Num() - OffscreenMergeLookBack, 0); --Index)
		{
			FAedirBloodTrace& Near = Store[Index];
			if (Near.bPool != Trace.bPool || Near.bPlaced || FVector::DistSquared2D(Near.Location, Trace.Location) > FMath::Square(Reach)
				|| (!Trace.bPool && FMath::Abs(Near.Clock - Trace.Clock) > Settings.BloodMergeSeconds))
			{
				continue;
			}
			// Joined: its middle weighed by the blood in each, spread over both, the newest time.
			const float Total = FMath::Max(Near.Ml + Trace.Ml, KINDA_SMALL_NUMBER);
			const FVector Middle = (Near.Location * Near.Ml + Trace.Location * Trace.Ml) / Total;
			if (!Trace.bPool)
			{
				Near.SpreadCm = FMath::Max(Near.SpreadCm, Trace.SpreadCm) + 0.5f * static_cast<float>(FVector::Dist2D(Near.Location, Trace.Location));
				const FVector2f Way = Near.Way * Near.Ml + Trace.Way * Trace.Ml;
				Near.Way = Way.GetSafeNormal();
			}
			Near.Location = Middle;
			Near.Ml += Trace.Ml;
			Near.Drops += Trace.Drops;
			Near.Clock = FMath::Max(Near.Clock, Trace.Clock);
			Near.RainAt = FMath::Max(Near.RainAt, Trace.RainAt);
			return Index;
		}
		Store.Add(Trace);
		const int32 Most = FMath::Max(Settings.MostBloodTraces, 1);
		if (Store.Num() > Most + FMath::CeilToInt(Most * OffscreenCapSlack))
		{
			Store.RemoveAt(0, Store.Num() - Most);
		}
		return Store.Num() - 1;
	}
}

namespace
{
	// The packed traces change with this; packs of another one are not read.
	constexpr uint8 OffscreenPackVersion = 1;

	uint8 OffscreenToByte(float Value, float Most)
	{
		return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value / Most * 255.f), 0, 255));
	}

	float OffscreenFromByte(uint8 Value, float Most)
	{
		return Value / 255.f * Most;
	}
}

void FAedirOffscreenSave::Pack()
{
	PackedBlood.Reset();
	PackedFootprints.Reset();
	{
		FMemoryWriter Out(PackedBlood);
		uint8 Version = OffscreenPackVersion;
		int32 Count = Blood.Num();
		Out << Version << Count;
		for (const FAedirBloodTrace& Trace : Blood)
		{
			FVector3f Where(Trace.Location);
			FVector2f Way = Trace.Way;
			float Ml = Trace.Ml;
			uint16 Drops = static_cast<uint16>(FMath::Clamp(Trace.Drops, 0, 65535));
			uint16 Spread = static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(Trace.SpreadCm), 0, 65535));
			uint8 Pool = Trace.bPool ? 1 : 0;
			float At = static_cast<float>(Trace.Clock);
			float Rain = static_cast<float>(Trace.RainAt);
			Out << Where << Way << Ml << Drops << Spread << Pool << At << Rain;
		}
	}
	{
		FMemoryWriter Out(PackedFootprints);
		uint8 Version = OffscreenPackVersion;
		int32 Count = Footprints.Num();
		Out << Version << Count;
		for (const FAedirFootprintTrace& Print : Footprints)
		{
			FVector3f Where(Print.Location);
			uint16 Yaw = static_cast<uint16>(FMath::RoundToInt(FRotator::ClampAxis(Print.Yaw) / 360.f * 65535.f));
			uint8 Foot = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Print.FootCm), 0, 255));
			uint8 Flags = (Print.bLeft ? 1 : 0) | (Print.bShod ? 2 : 0) | (static_cast<uint8>(Print.Gait) << 2);
			uint8 Strength = OffscreenToByte(Print.Strength, 2.f);
			uint8 Depth = OffscreenToByte(Print.Depth, 2.f);
			uint8 Bloody = OffscreenToByte(Print.Bloody, 1.f);
			float At = static_cast<float>(Print.Clock);
			float Rain = static_cast<float>(Print.RainAt);
			float Snow = static_cast<float>(Print.SnowAt);
			Out << Where << Yaw << Foot << Flags << Strength << Depth << Bloody << At << Rain << Snow;
		}
	}
}

void FAedirOffscreenSave::Unpack()
{
	Blood.Reset();
	Footprints.Reset();
	if (PackedBlood.Num() > 5)
	{
		FMemoryReader In(PackedBlood);
		uint8 Version = 0;
		int32 Count = 0;
		In << Version << Count;
		if (Version == OffscreenPackVersion && Count > 0)
		{
			Blood.Reserve(Count);
			for (int32 Index = 0; Index < Count && !In.AtEnd(); ++Index)
			{
				FVector3f Where;
				FVector2f Way;
				float Ml = 0.f;
				uint16 Drops = 0;
				uint16 Spread = 0;
				uint8 Pool = 0;
				float At = 0.f;
				float Rain = 0.f;
				In << Where << Way << Ml << Drops << Spread << Pool << At << Rain;
				FAedirBloodTrace& Trace = Blood.AddDefaulted_GetRef();
				Trace.Location = FVector(Where);
				Trace.Way = Way;
				Trace.Ml = Ml;
				Trace.Drops = Drops;
				Trace.SpreadCm = Spread;
				Trace.bPool = Pool != 0;
				Trace.Clock = At;
				Trace.RainAt = Rain;
			}
		}
	}
	if (PackedFootprints.Num() > 5)
	{
		FMemoryReader In(PackedFootprints);
		uint8 Version = 0;
		int32 Count = 0;
		In << Version << Count;
		if (Version == OffscreenPackVersion && Count > 0)
		{
			Footprints.Reserve(Count);
			for (int32 Index = 0; Index < Count && !In.AtEnd(); ++Index)
			{
				FVector3f Where;
				uint16 Yaw = 0;
				uint8 Foot = 0;
				uint8 Flags = 0;
				uint8 Strength = 0;
				uint8 Depth = 0;
				uint8 Bloody = 0;
				float At = 0.f;
				float Rain = 0.f;
				float Snow = 0.f;
				In << Where << Yaw << Foot << Flags << Strength << Depth << Bloody << At << Rain << Snow;
				FAedirFootprintTrace& Print = Footprints.AddDefaulted_GetRef();
				Print.Location = FVector(Where);
				Print.Yaw = Yaw / 65535.f * 360.f;
				Print.FootCm = Foot;
				Print.bLeft = (Flags & 1) != 0;
				Print.bShod = (Flags & 2) != 0;
				Print.Gait = static_cast<EAedirGaitKind>(FMath::Min((Flags >> 2) & 3, 2));
				Print.Strength = OffscreenFromByte(Strength, 2.f);
				Print.Depth = OffscreenFromByte(Depth, 2.f);
				Print.Bloody = OffscreenFromByte(Bloody, 1.f);
				Print.Clock = At;
				Print.RainAt = Rain;
				Print.SnowAt = Snow;
			}
		}
	}
}

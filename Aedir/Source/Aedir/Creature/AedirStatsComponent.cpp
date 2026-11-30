#include "AedirStatsComponent.h"
#include "Aedir.h"

#include "Creature/AedirRaceCatalog.h"
#include "Net/UnrealNetwork.h"

namespace
{
	// The senses come back this long after the last blow, at this many points a second, quicker on one's feet; one knocked
	// senseless wakes with this many back.
	constexpr float StatsConsciousnessQuietSeconds = 3.f;
	// The strength of an ordinary grown man, which the body's proportions are laid out for.
	constexpr float StatsUsualStrength = 10.f;
	constexpr float StatsConsciousnessRegen = 9.f;
	constexpr float StatsConsciousnessOutRegen = 6.f;
	constexpr float StatsConsciousnessWakeAt = 35.f;
	constexpr float StatsHungerSeconds = 2400.f;
	constexpr float StatsThirstSeconds = 1500.f;
	constexpr float StatsNeedRunSpeed = 500.f;
	constexpr float StatsNeedEffortShare = 0.6f;
	constexpr float StatsNeedFeltBelow = 25.f;
	constexpr float StatsNeedRegenLoss = 0.6f;
	constexpr float StatsEnergyFeltBelow = 70.f;
	constexpr float StatsEnergyNeedLoss = 0.75f;
	constexpr float StatsAthletismBase = 10.f;
	constexpr float StatsAthletismMaxStaminaGain = 0.8f;
	constexpr float StatsStaminaRegenWhileStraining = 0.4f;
	constexpr float StatsAthletismRegenGain = 1.2f;
	constexpr float StatsStarveDamagePerSecond = 0.25f;
	// Out of health, a body lies dying this long before it is dead; every further point of damage takes this much off.
	constexpr float StatsDyingMinSeconds = 8.f;
	constexpr float StatsDyingMaxSeconds = 18.f;
	constexpr float StatsDyingSecondsPerDamage = 0.15f;
	constexpr float AedirStatMin = 1.f;
	constexpr float AedirStatMax = 100.f;
	constexpr float AedirSkillMin = 0.f;
	constexpr float AedirSkillMax = 100.f;
	constexpr float AedirSpeedPerAthletism = 0.5f;
	constexpr float AedirJumpPerAthletism = 0.4f;
	constexpr float AedirCarryCapacityPerStrength = 2.f;
	constexpr float AedirExperienceBankStep = 0.05f;
	constexpr float AedirFatigueStartFraction = 0.5f;

	float SafeFraction(float Value, float Max)
	{
		return Max > 0.f ? Value / Max : 0.f;
	}
}

UAedirStatsComponent::UAedirStatsComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
	bWantsInitializeComponent = true;
	SetIsReplicatedByDefault(true);

	Skills.Init(0.f, static_cast<int32>(EAedirSkill::Count));
}

void UAedirStatsComponent::InitializeComponent()
{
	Super::InitializeComponent();

	const int32 SkillCount = static_cast<int32>(EAedirSkill::Count);
	if (Skills.Num() != SkillCount)
	{
		Skills.SetNumZeroed(SkillCount);
	}
}

void UAedirStatsComponent::LoseConsciousness(float Amount)
{
	if (!IsAuthoritative() || bIsDead || Amount <= 0.f)
	{
		return;
	}
	ConsciousnessQuietSeconds = 0.f;
	Consciousness = FMath::Max(Consciousness - Amount, 0.f);
	if (Consciousness <= 0.f && !bKnockedOut)
	{
		bKnockedOut = true;
		UE_LOG(LogAedir, Log, TEXT("[Senses] %s is knocked senseless."), *GetNameSafe(GetOwner()));
	}
}

void UAedirStatsComponent::GoSenseless(const TCHAR* Why)
{
	Consciousness = 0.f;
	ConsciousnessQuietSeconds = 0.f;
	if (!bKnockedOut)
	{
		bKnockedOut = true;
		UE_LOG(LogAedir, Log, TEXT("[Senses] %s drops senseless (%s): health %.0f, blood %.0f."), *GetNameSafe(GetOwner()), Why, Health, Blood);
	}
}

void UAedirStatsComponent::TakeHeadBlow(float Damage)
{
	if (!IsAuthoritative() || bIsDead || bIsDying || MaxHealth <= 0.f)
	{
		return;
	}
	const float Share = Damage / MaxHealth;
	if (Share < KnockoutHeadShareMinMax.X)
	{
		return;
	}
	const float Hardness = FMath::GetRangePct(KnockoutHeadShareMinMax.X, FMath::Max(KnockoutHeadShareMinMax.Y, KnockoutHeadShareMinMax.X + 0.01f), Share);
	const float Seconds = FMath::Lerp(KnockoutSecondsMinMax.X, KnockoutSecondsMinMax.Y, FMath::Clamp(Hardness, 0.f, 1.f));
	KnockoutSecondsLeft = FMath::Max(KnockoutSecondsLeft, Seconds);
	Consciousness = 0.f;
	ConsciousnessQuietSeconds = 0.f;
	bKnockedOut = true;
	UE_LOG(LogAedir, Log, TEXT("[Senses] %s is knocked out by a blow to the head of %.0f%% of its health, for %.0f s."), *GetNameSafe(GetOwner()), Share * 100.f, Seconds);
}

void UAedirStatsComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!IsAuthoritative() || bIsDead)
	{
		return;
	}

	bool bChanged = false;

	// Dying, nothing comes back; the time left runs out.
	if (bIsDying)
	{
		DyingSeconds -= DeltaTime;
		if (DyingSeconds <= 0.f)
		{
			Die();
		}
		return;
	}

	// The senses come back a while after the last blow or the hand leaves the throat, quicker while still standing; one
	// knocked out comes round once enough of them are back.
	ConsciousnessQuietSeconds += DeltaTime;
	HealthQuietSeconds += DeltaTime;
	// Next to no health left, whatever took it, the body is out until enough of it is back.
	const bool bHasWits = Health >= MaxHealth * HealthWakeShare;
	if (Health < MaxHealth * KnockHealthFloor && !bInvulnerable)
	{
		GoSenseless(TEXT("no health"));
	}
	// Knocked out by a blow to the head, nothing comes back until its time is up; then the body wakes.
	if (KnockoutSecondsLeft > 0.f)
	{
		KnockoutSecondsLeft = FMath::Max(KnockoutSecondsLeft - DeltaTime, 0.f);
		Consciousness = 0.f;
		if (KnockoutSecondsLeft <= 0.f)
		{
			Consciousness = StatsConsciousnessWakeAt;
			bKnockedOut = !bHasWits;
			ConsciousnessQuietSeconds = StatsConsciousnessQuietSeconds;
			UE_LOG(LogAedir, Log, TEXT("[Senses] %s comes round from the knock to the head."), *GetNameSafe(GetOwner()));
		}
	}
	else if (Consciousness < 100.f && ConsciousnessQuietSeconds >= StatsConsciousnessQuietSeconds)
	{
		Consciousness = FMath::Min(Consciousness + DeltaTime * (bKnockedOut ? StatsConsciousnessOutRegen : StatsConsciousnessRegen), 100.f);
		if (bKnockedOut && bHasWits && Consciousness >= StatsConsciousnessWakeAt)
		{
			bKnockedOut = false;
			UE_LOG(LogAedir, Log, TEXT("[Senses] %s comes round."), *GetNameSafe(GetOwner()));
		}
	}

	// A body at work burns through both faster. Thirst comes first.
	const AActor* Body = GetOwner();
	const float Effort = 1.f + FMath::Clamp(static_cast<float>(Body ? Body->GetVelocity().Size2D() : 0.0) / StatsNeedRunSpeed, 0.f, 1.f) * StatsNeedEffortShare;
	Hunger = FMath::Max(Hunger - DeltaTime * Effort * 100.f / StatsHungerSeconds, 0.f);
	Thirst = FMath::Max(Thirst - DeltaTime * Effort * 100.f / StatsThirstSeconds, 0.f);
	if (Hunger <= 0.f || Thirst <= 0.f)
	{
		// What the body does without it takes from its own blood, not at its wits.
		LoseBlood(StatsStarveDamagePerSecond * DeltaTime);
		if (bIsDead || bIsDying)
		{
			return;
		}
	}

	const UWorld* World = GetWorld();
	if (World)
	{
		// Breath comes back even in a fight, slower just after an effort, at full rate once the body has had a moment's rest.
		const bool bRested = World->GetTimeSeconds() - LastStaminaConsumptionTime >= StaminaRegenDelay;
		const float NewStamina = FMath::Min(GetMaxStamina(), Stamina + GetStaminaRegenRate() * (bRested ? 1.f : StatsStaminaRegenWhileStraining) * DeltaTime);
		bChanged |= NewStamina != Stamina;
		Stamina = NewStamina;
		// In god mode breath and mana stay full, whatever takes them away some other way.
		if (bInvulnerable && (Stamina < GetMaxStamina() || Mana < GetMaxMana()))
		{
			Stamina = GetMaxStamina();
			Mana = GetMaxMana();
			bChanged = true;
		}
	}

	// Blood comes back very slowly by itself, sooner out of food and drink, and no further than the wounds leave room for.
	const float Made = FMath::Min(BloodMaking, BloodMakingPerSecond * DeltaTime);
	BloodMaking -= Made;
	const float NewBlood = FMath::Max(FMath::Min(Blood + BloodRegenPerSecond * (1.f - GetNeedShare()) * DeltaTime + Made, BloodCapacity), FMath::Min(Blood, BloodCapacity));
	bChanged |= NewBlood != Blood;
	Blood = NewBlood;

	// Health comes back quickly, as far as the blood allows.
	const float Regen = HealthQuietSeconds >= HealthRegenDelay ? HealthRegenPerSecond * (1.f - GetNeedShare()) * DeltaTime : 0.f;
	const float NewHealth = FMath::Min(GetHealthCap(), Health + Regen);
	bChanged |= NewHealth != Health;
	Health = NewHealth;

	const float NewMana = FMath::Min(MaxMana, Mana + ManaRegenPerSecond * DeltaTime);
	bChanged |= NewMana != Mana;
	Mana = NewMana;

	if (bChanged)
	{
		OnStatChanged.Broadcast();
	}
}

void UAedirStatsComponent::AddFood(float FoodAmount, float DrinkAmount)
{
	Hunger = FMath::Clamp(Hunger + FoodAmount, 0.f, 100.f);
	Thirst = FMath::Clamp(Thirst + DrinkAmount, 0.f, 100.f);
	AddBloodMaking(FMath::Max(FoodAmount, 0.f) * BloodPerFood + FMath::Max(DrinkAmount, 0.f) * BloodPerDrink);
}

void UAedirStatsComponent::AddBloodMaking(float Amount)
{
	if (Amount > 0.f)
	{
		BloodMaking = FMath::Min(BloodMaking + Amount, FMath::Max(BloodMakingMax, BloodMaking));
	}
}

void UAedirStatsComponent::LoseBlood(float Amount)
{
	if (!IsAuthoritative() || bIsDead || bInvulnerable || Amount <= 0.f)
	{
		return;
	}
	// A body already failing slips away faster with every drop.
	if (bIsDying)
	{
		DyingSeconds -= Amount * StatsDyingSecondsPerDamage;
		if (DyingSeconds <= 0.f)
		{
			Die();
		}
		return;
	}
	Blood = FMath::Max(Blood - Amount, 0.f);
	Health = FMath::Min(Health, GetHealthCap());
	if (Blood <= 0.f)
	{
		Health = 0.f;
		bIsDying = true;
		DyingSeconds = FMath::FRandRange(StatsDyingMinSeconds, StatsDyingMaxSeconds);
		UE_LOG(LogAedir, Log, TEXT("[Blood] %s has no blood left and is dying."), *GetNameSafe(GetOwner()));
	}
	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::AddBlood(float Amount)
{
	if (!IsAuthoritative() || bIsDead || Amount <= 0.f)
	{
		return;
	}
	Blood = FMath::Max(Blood, FMath::Min(Blood + Amount, BloodCapacity));
	bIsDying = bIsDying && Blood <= 0.f;
	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::SetBlood(float NewBlood)
{
	if (IsAuthoritative() && !bIsDead)
	{
		const float Wanted = FMath::Clamp(NewBlood, 0.f, BloodCapacity);
		if (Wanted > Blood)
		{
			AddBlood(Wanted - Blood);
		}
		else
		{
			LoseBlood(Blood - Wanted);
		}
	}
}

void UAedirStatsComponent::SetBloodCapacity(float NewCapacity)
{
	if (!IsAuthoritative() || bIsDead)
	{
		return;
	}
	const float Capacity = bInvulnerable ? 100.f : FMath::Clamp(NewCapacity, 0.f, 100.f);
	if (!FMath::IsNearlyEqual(Capacity, BloodCapacity, 0.01f))
	{
		BloodCapacity = Capacity;
		if (Blood > BloodCapacity)
		{
			Blood = BloodCapacity;
			Health = FMath::Min(Health, GetHealthCap());
		}
		OnStatChanged.Broadcast();
	}
}

void UAedirStatsComponent::SetNeeds(float NewHunger, float NewThirst)
{
	Hunger = FMath::Clamp(NewHunger, 0.f, 100.f);
	Thirst = FMath::Clamp(NewThirst, 0.f, 100.f);
}

float UAedirStatsComponent::GetAthleticsShare() const
{
	return FMath::Clamp((Athletism - StatsAthletismBase) / (AedirStatMax - StatsAthletismBase), 0.f, 1.f);
}

float UAedirStatsComponent::GetStaminaRegenRate() const
{
	// The hungrier and thirstier, the slower the breath comes back. A trained body gets it back sooner.
	const float NeedLoss = FMath::Clamp(1.f - FMath::Min(Hunger, Thirst) / StatsEnergyFeltBelow, 0.f, 1.f) * StatsEnergyNeedLoss;
	// Hurt, it comes back slower, in proportion to the health gone.
	const float HealthLeft = FMath::Clamp(Health / FMath::Max(MaxHealth, 1.f), 0.f, 1.f);
	return StaminaRegenPerSecond * (1.f + GetAthleticsShare() * StatsAthletismRegenGain) * (1.f - NeedLoss) * FMath::Lerp(HurtStaminaRegenShare, 1.f, HealthLeft);
}

float UAedirStatsComponent::GetNeedShare() const
{
	return FMath::Clamp(1.f - FMath::Min(Hunger, Thirst) / StatsNeedFeltBelow, 0.f, 1.f);
}

void UAedirStatsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UAedirStatsComponent, Hunger);
	DOREPLIFETIME(UAedirStatsComponent, Thirst);

	DOREPLIFETIME(UAedirStatsComponent, Health);
	DOREPLIFETIME(UAedirStatsComponent, MaxHealth);
	DOREPLIFETIME(UAedirStatsComponent, Blood);
	DOREPLIFETIME(UAedirStatsComponent, BloodCapacity);
	DOREPLIFETIME(UAedirStatsComponent, Mana);
	DOREPLIFETIME(UAedirStatsComponent, MaxMana);
	DOREPLIFETIME(UAedirStatsComponent, Stamina);
	DOREPLIFETIME(UAedirStatsComponent, Consciousness);
	DOREPLIFETIME(UAedirStatsComponent, bKnockedOut);
	DOREPLIFETIME(UAedirStatsComponent, MaxStamina);
	DOREPLIFETIME(UAedirStatsComponent, Strength);
	DOREPLIFETIME(UAedirStatsComponent, Athletism);
	DOREPLIFETIME(UAedirStatsComponent, Skills);
	DOREPLIFETIME(UAedirStatsComponent, RaceSizeMultiplier);
	DOREPLIFETIME(UAedirStatsComponent, bIsDead);
	DOREPLIFETIME(UAedirStatsComponent, bIsDying);

	DOREPLIFETIME_CONDITION(UAedirStatsComponent, HealthRegenPerSecond, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, ManaRegenPerSecond, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, StaminaRegenPerSecond, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, StaminaRegenDelay, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, MaxStaminaGainPerStaminaSpent, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, MaxStaminaCap, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, StrengthMin, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, StrengthMax, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, MinSizeScale, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UAedirStatsComponent, MaxSizeScale, COND_InitialOnly);

	DOREPLIFETIME(UAedirStatsComponent, bInvulnerable);
}

bool UAedirStatsComponent::ConsumeStamina(float Amount)
{
	return ConsumeStaminaEffort(Amount, true);
}

bool UAedirStatsComponent::ConsumeStaminaEffort(float Amount, bool bPausesRegen)
{
	// In god mode everything is paid for and nothing runs out.
	if (bInvulnerable && Amount >= 0.f)
	{
		return true;
	}
	if (!IsAuthoritative() || Amount < 0.f || Stamina < Amount)
	{
		return false;
	}

	Stamina -= Amount;

	const UWorld* World = GetWorld();
	if (World && bPausesRegen)
	{
		LastStaminaConsumptionTime = World->GetTimeSeconds();
	}

	if (MaxStamina < MaxStaminaCap)
	{
		MaxStamina = FMath::Min(MaxStaminaCap, MaxStamina + Amount * MaxStaminaGainPerStaminaSpent);
	}

	OnStatChanged.Broadcast();
	return true;
}

bool UAedirStatsComponent::ConsumeMana(float Amount)
{
	if (bInvulnerable && Amount >= 0.f)
	{
		return true;
	}
	if (!IsAuthoritative() || Amount < 0.f || Mana < Amount)
	{
		return false;
	}

	Mana -= Amount;
	OnStatChanged.Broadcast();
	return true;
}

float UAedirStatsComponent::ApplyDamage(float Amount, EAedirHarm Harm)
{
	if (!IsAuthoritative() || bIsDead || bInvulnerable || Amount <= 0.f)
	{
		return 0.f;
	}

	// A body already failing slips away faster with every further wound; fists do not hurry it.
	const bool bKnock = Harm == EAedirHarm::Knock || Harm == EAedirHarm::HeadKnock;
	if (bIsDying)
	{
		if (!bKnock)
		{
			LoseBlood(Amount);
		}
		return 0.f;
	}

	HealthQuietSeconds = 0.f;
	const float Floor = bKnock ? MaxHealth * KnockHealthFloor : 0.f;
	const float AppliedDamage = FMath::Min(Amount, FMath::Max(Health - Floor, 0.f));
	Health -= AppliedDamage;
	if (bKnock)
	{
		// A fist to the head has nothing more to take than the senses; anywhere else it has nothing more to take at all.
		if (AppliedDamage < Amount && Harm == EAedirHarm::HeadKnock)
		{
			GoSenseless(TEXT("beaten"));
		}
	}
	else
	{
		// What the health cannot bear goes at the blood, and a blow hurts inside as well.
		LoseBlood(Amount - AppliedDamage + (Harm == EAedirHarm::Blow ? AppliedDamage * BlowBloodShare : 0.f));
	}

	OnStatChanged.Broadcast();
	return AppliedDamage;
}

void UAedirStatsComponent::Die()
{
	if (!IsAuthoritative() || bIsDead)
	{
		return;
	}
	Health = 0.f;
	bIsDying = false;
	bIsDead = true;
	OnDeath.Broadcast();
	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::Heal(float Amount)
{
	if (!IsAuthoritative() || bIsDead || Amount <= 0.f)
	{
		return;
	}

	Health = FMath::Min(GetHealthCap(), Health + Amount);
	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::RestoreAll()
{
	if (!IsAuthoritative())
	{
		return;
	}

	Blood = 100.f;
	BloodCapacity = 100.f;
	Health = MaxHealth;
	Mana = MaxMana;
	Stamina = GetMaxStamina();
	Consciousness = 100.f;
	KnockoutSecondsLeft = 0.f;
	bKnockedOut = false;
	bIsDead = false;
	bIsDying = false;

	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::AddSkillExperience(EAedirSkill Skill, float Amount)
{
	const int32 Index = static_cast<int32>(Skill);
	if (!IsAuthoritative() || !Skills.IsValidIndex(Index))
	{
		return;
	}

	Skills[Index] = FMath::Clamp(Skills[Index] + Amount, AedirSkillMin, AedirSkillMax);
	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::SetStamina(float NewStamina)
{
	if (IsAuthoritative())
	{
		Stamina = FMath::Clamp(NewStamina, 0.f, GetMaxStamina());
		OnStatChanged.Broadcast();
	}
}

void UAedirStatsComponent::SetMana(float NewMana)
{
	if (IsAuthoritative())
	{
		Mana = FMath::Clamp(NewMana, 0.f, GetMaxMana());
		OnStatChanged.Broadcast();
	}
}

void UAedirStatsComponent::SetSkill(EAedirSkill Skill, float NewLevel)
{
	const int32 Index = static_cast<int32>(Skill);
	if (IsAuthoritative() && Skills.IsValidIndex(Index))
	{
		Skills[Index] = FMath::Clamp(NewLevel, AedirSkillMin, AedirSkillMax);
		OnStatChanged.Broadcast();
	}
}

void UAedirStatsComponent::SetStrength(float NewStrength)
{
	if (!IsAuthoritative())
	{
		return;
	}

	Strength = FMath::Clamp(NewStrength, AedirStatMin, AedirStatMax);
	OnStatChanged.Broadcast();
	OnStrengthChanged.Broadcast(GetSizeScale());
}

void UAedirStatsComponent::SetAthletism(float NewAthletism)
{
	if (!IsAuthoritative())
	{
		return;
	}

	Athletism = FMath::Clamp(NewAthletism, AedirStatMin, AedirStatMax);
	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::AddStrengthExperience(float Amount)
{
	StrengthExperienceBank += Amount;
	if (StrengthExperienceBank >= AedirExperienceBankStep)
	{
		SetStrength(Strength + StrengthExperienceBank);
		StrengthExperienceBank = 0.f;
	}
}

void UAedirStatsComponent::AddAthleticsExperience(float Amount)
{
	AthleticsExperienceBank += Amount;
	if (AthleticsExperienceBank >= AedirExperienceBankStep)
	{
		SetAthletism(Athletism + AthleticsExperienceBank);
		AthleticsExperienceBank = 0.f;
	}
}

float UAedirStatsComponent::GetFatigue() const
{
	return FMath::Clamp((AedirFatigueStartFraction - GetStaminaFraction()) / AedirFatigueStartFraction, 0.f, 1.f);
}

void UAedirStatsComponent::ApplyRace(const FAedirRaceDef& Race)
{
	if (!IsAuthoritative())
	{
		return;
	}

	MaxHealth = Race.MaxHealth;
	Health = MaxHealth;
	Blood = 100.f;
	BloodCapacity = 100.f;
	MaxMana = Race.MaxMana;
	Mana = MaxMana;
	MaxStamina = FMath::Min(Race.MaxStamina, MaxStaminaCap);
	Stamina = MaxStamina;
	bIsDead = false;

	Strength = FMath::Clamp(Race.Strength, AedirStatMin, AedirStatMax);
	Athletism = FMath::Clamp(Race.Athletism, AedirStatMin, AedirStatMax);
	RaceSizeMultiplier = Race.HeightMultiplier;

	const int32 SkillCount = static_cast<int32>(EAedirSkill::Count);
	if (Skills.Num() != SkillCount)
	{
		Skills.SetNumZeroed(SkillCount);
	}

	for (const FAedirSkillBonus& Bonus : Race.SkillBonuses)
	{
		const int32 Index = static_cast<int32>(Bonus.Skill);
		if (Skills.IsValidIndex(Index))
		{
			Skills[Index] = FMath::Clamp(UAedirRaceCatalog::GetStartSkillValue(Race, Bonus.Skill), AedirSkillMin, AedirSkillMax);
		}
	}

	OnStatChanged.Broadcast();
	OnStrengthChanged.Broadcast(GetSizeScale());
}

float UAedirStatsComponent::GetHealthFraction() const
{
	return SafeFraction(Health, MaxHealth);
}

float UAedirStatsComponent::GetManaFraction() const
{
	return SafeFraction(Mana, MaxMana);
}

float UAedirStatsComponent::GetStamina() const
{
	return Stamina;
}

float UAedirStatsComponent::GetStaminaFraction() const
{
	return SafeFraction(Stamina, GetMaxStamina());
}

float UAedirStatsComponent::GetMaxStamina() const
{
	return MaxStamina * (1.f + GetAthleticsShare() * StatsAthletismMaxStaminaGain);
}

float UAedirStatsComponent::GetHealth() const
{
	return Health;
}

float UAedirStatsComponent::GetMaxHealth() const
{
	return MaxHealth;
}

float UAedirStatsComponent::GetMana() const
{
	return Mana;
}

float UAedirStatsComponent::GetMaxMana() const
{
	return MaxMana;
}

float UAedirStatsComponent::GetSkill(EAedirSkill Skill) const
{
	const int32 Index = static_cast<int32>(Skill);
	return Skills.IsValidIndex(Index) ? Skills[Index] : 0.f;
}

float UAedirStatsComponent::GetSizeScale() const
{
	const float Range = StrengthMax - StrengthMin;
	const float Alpha = Range > 0.f ? FMath::Clamp((Strength - StrengthMin) / Range, 0.f, 1.f) : 0.f;
	const float StrengthScale = FMath::Lerp(MinSizeScale, MaxSizeScale, Alpha);
	return UAedirRaceCatalog::ComputeRaceSizeScale(StrengthScale, RaceSizeMultiplier);
}

float UAedirStatsComponent::GetStrengthShare() const
{
	const float Range = StrengthMax - StrengthMin;
	return Range > 0.f ? FMath::Clamp((Strength - StrengthMin) / Range, 0.f, 1.f) : 0.f;
}

float UAedirStatsComponent::GetStrengthGrowth() const
{
	const float Range = StrengthMax - StrengthMin;
	const float Usual = Range > 0.f ? FMath::Clamp((StatsUsualStrength - StrengthMin) / Range, 0.f, 1.f) : 0.f;
	return FMath::Lerp(MinSizeScale, MaxSizeScale, GetStrengthShare()) / FMath::Max(FMath::Lerp(MinSizeScale, MaxSizeScale, Usual), 0.01f);
}

float UAedirStatsComponent::GetBulkScale() const
{
	const float Range = StrengthMax - StrengthMin;
	const float Alpha = Range > 0.f ? FMath::Clamp((Strength - StrengthMin) / Range, 0.f, 1.f) : 0.f;
	return FMath::Lerp(MinBulkScale, MaxBulkScale, Alpha);
}

float UAedirStatsComponent::GetSpeedMultiplier() const
{
	return 1.f + Athletism / AedirStatMax * AedirSpeedPerAthletism;
}

float UAedirStatsComponent::GetJumpHeightMultiplier() const
{
	return 1.f + Athletism / AedirStatMax * AedirJumpPerAthletism;
}

float UAedirStatsComponent::GetCarryCapacity() const
{
	return Strength * AedirCarryCapacityPerStrength;
}

bool UAedirStatsComponent::IsDead() const
{
	return bIsDead;
}

void UAedirStatsComponent::ApplySavedState(float InHealth, float InMaxHealth, float InMana, float InMaxMana, float InStamina, float InMaxStamina, float InStrength, float InAthletism, const TArray<float>& InSkills, float InBlood)
{
	if (!IsAuthoritative())
	{
		return;
	}

	MaxHealth = FMath::Max(0.f, InMaxHealth);
	Health = FMath::Clamp(InHealth, 0.f, MaxHealth);
	Blood = FMath::Clamp(InBlood, 0.f, 100.f);
	bIsDead = Health <= 0.f || Blood <= 0.f;
	Health = FMath::Min(Health, GetHealthCap());

	MaxMana = FMath::Max(0.f, InMaxMana);
	Mana = FMath::Clamp(InMana, 0.f, MaxMana);

	MaxStamina = FMath::Clamp(InMaxStamina, 0.f, MaxStaminaCap);
	Athletism = FMath::Clamp(InAthletism, AedirStatMin, AedirStatMax);
	Stamina = FMath::Clamp(InStamina, 0.f, GetMaxStamina());

	Strength = FMath::Clamp(InStrength, AedirStatMin, AedirStatMax);
	Athletism = FMath::Clamp(InAthletism, AedirStatMin, AedirStatMax);

	const int32 SkillCount = static_cast<int32>(EAedirSkill::Count);
	Skills.SetNumZeroed(SkillCount);
	for (int32 Index = 0; Index < SkillCount && Index < InSkills.Num(); ++Index)
	{
		Skills[Index] = FMath::Clamp(InSkills[Index], AedirSkillMin, AedirSkillMax);
	}

	OnStatChanged.Broadcast();
	OnStrengthChanged.Broadcast(GetSizeScale());
}

bool UAedirStatsComponent::IsAuthoritative() const
{
	return GetOwner() != nullptr && GetOwner()->HasAuthority();
}

void UAedirStatsComponent::OnRep_Stats()
{
	OnStatChanged.Broadcast();
}

void UAedirStatsComponent::OnRep_Strength()
{
	OnStatChanged.Broadcast();
	OnStrengthChanged.Broadcast(GetSizeScale());
}

void UAedirStatsComponent::OnRep_RaceSizeMultiplier()
{
	OnStrengthChanged.Broadcast(GetSizeScale());
}

void UAedirStatsComponent::OnRep_IsDead()
{
	if (bIsDead)
	{
		OnDeath.Broadcast();
	}

	OnStatChanged.Broadcast();
}

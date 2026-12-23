#include "Npc/AedirNpc.h"

#include "Aedir.h"

#include "Combat/AedirCombatComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Fists/AedirFistArms.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirNpcComboLog(TEXT("aedir.NpcComboLog"), 0, TEXT("Log each run of blows a person plans, why so many, and every sweep of its mouse (1), or not (0)."));

	int32 AedirComboPick(const FIntPoint& MinMax)
	{
		return FMath::RandRange(FMath::Min(MinMax.X, MinMax.Y), FMath::Max(MinMax.X, MinMax.Y));
	}
}

bool AAedirNpc::IsComboLogOn()
{
	return CVarAedirNpcComboLog.GetValueOnGameThread() != 0;
}

FAedirNpcCombo AAedirNpc::PlanCombination(const AAedirCreature* Foe) const
{
	FAedirNpcCombo Combo;
	// A foe in the fight stance guards itself in part; one with its hands down does not.
	const UAedirFistArms* FoeFists = Foe ? Foe->FindComponentByClass<UAedirFistArms>() : nullptr;
	const bool bFoeInStance = Foe && ((Foe->Combat && Foe->Combat->IsInFightStance()) || (FoeFists && FoeFists->IsSteering()));

	// A foe low on health, senses or breath looks unable to hold out, and draws more blows.
	const UAedirStatsComponent* FoeStats = Foe ? Foe->Stats.Get() : nullptr;
	const float FoeHealth = FoeStats ? FoeStats->GetHealthFraction() : 1.f;
	const float FoeSenses = FoeStats ? FoeStats->GetConsciousnessFraction() : 1.f;
	const float FoeBreath = FoeStats ? FoeStats->GetStaminaFraction() : 1.f;
	const float FoeLowest = FMath::Min3(FoeHealth, FoeSenses, FoeBreath);
	const float FoeWeak = FMath::Clamp((ComboFoeWeakFrom - FoeLowest) / FMath::Max(ComboFoeWeakFrom, 0.01f), 0.f, 1.f);
	const float Base = FMath::Clamp(Aggression, 0.f, 1.f);
	const float Fierce = FMath::Clamp(Base + FoeWeak * ComboFoeWeakAggression, 0.f, 1.f);

	// Between the calm run and the fierce one by that aggression, or chained back to back on an open foe.
	const int32 Low = FMath::RoundToInt(FMath::Lerp(static_cast<float>(FMath::Min(ComboBlowsCalmMinMax.X, ComboBlowsCalmMinMax.Y)), static_cast<float>(FMath::Min(ComboBlowsFierceMinMax.X, ComboBlowsFierceMinMax.Y)), Fierce));
	const int32 High = FMath::RoundToInt(FMath::Lerp(static_cast<float>(FMath::Max(ComboBlowsCalmMinMax.X, ComboBlowsCalmMinMax.Y)), static_cast<float>(FMath::Max(ComboBlowsFierceMinMax.X, ComboBlowsFierceMinMax.Y)), Fierce));
	const int32 Planned = bFoeInStance ? FMath::RandRange(FMath::Min(Low, High), FMath::Max(Low, High)) : FMath::Max(AedirComboPick(ComboBlowsOpenFoeMinMax), High);

	// Short of breath itself, the run is shorter and the guard after it longer.
	const float Breath = Stats ? Stats->GetStaminaFraction() : 1.f;
	const float Fresh = FMath::Clamp(Breath / FMath::Max(ComboTiredFrom, 0.01f), 0.f, 1.f);
	const float BlowsShare = FMath::Lerp(ComboTiredBlowsShare, 1.f, Fresh);
	Combo.Blows = FMath::Max(FMath::RoundToInt(Planned * BlowsShare), 1);
	Combo.RestShare = FMath::Lerp(FMath::Max(ComboTiredRestShare, 1.f), 1.f, Fresh);

	UE_CLOG(IsComboLogOn(), LogAedir, Log, TEXT("[NpcCombo] %s plans %d blows at %s (%s): aggression %.2f, %.2f with the foe weak %.2f (health %.0f%%, senses %.0f%%, breath %.0f%%), %d of %d-%d, own breath %.0f%% keeps %.2f of it, guard after x%.2f"),
		*GetName(), Combo.Blows, *GetNameSafe(Foe), bFoeInStance ? TEXT("foe in the fight stance") : TEXT("foe out of the stance"), Base, Fierce, FoeWeak, FoeHealth * 100.f, FoeSenses * 100.f, FoeBreath * 100.f,
		Planned, bFoeInStance ? FMath::Min(Low, High) : FMath::Max(FMath::Min(ComboBlowsOpenFoeMinMax.X, ComboBlowsOpenFoeMinMax.Y), High), bFoeInStance ? FMath::Max(Low, High) : FMath::Max(FMath::Max(ComboBlowsOpenFoeMinMax.X, ComboBlowsOpenFoeMinMax.Y), High),
		Breath * 100.f, BlowsShare, Combo.RestShare);
	return Combo;
}

void AAedirNpc::LogComboSweep(int32 Blow, int32 Blows, const FVector2D& From, const FVector2D& To, bool bBlade) const
{
	// A fist drawn back on its own side is the one thrown as the mouse comes in from there; a blade is swung from the side it
	// is drawn back to.
	UE_CLOG(IsComboLogOn(), LogAedir, Log, TEXT("[NpcCombo] %s sweep %d of %d: %s from the %s, mouse %.2f,%.2f to %.2f,%.2f"), *GetName(), Blow, Blows, bBlade ? TEXT("the blade") : From.X > 0.0 ? TEXT("the right fist") : TEXT("the left fist"),
		From.X > 0.0 ? TEXT("right") : TEXT("left"), From.X, From.Y, To.X, To.Y);
}

void AAedirNpc::LogComboGuard(int32 Thrown, int32 Blows, const TCHAR* Why, float DistanceCm) const
{
	UE_CLOG(IsComboLogOn(), LogAedir, Log, TEXT("[NpcCombo] %s back to the guard after %d of %d blows (%s), %.0f cm from the foe"), *GetName(), Thrown, Blows, Why, DistanceCm);
}

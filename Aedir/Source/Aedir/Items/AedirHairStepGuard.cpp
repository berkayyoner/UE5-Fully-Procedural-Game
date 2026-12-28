#include "Items/AedirHairStepGuard.h"

#include "Aedir.h"
#include "Engine/World.h"
#include "GroomComponent.h"
#include "HAL/IConsoleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UObject/UObjectIterator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirHairStepGuard(TEXT("aedir.HairStepGuard"), 1, TEXT("After a hitch the hair is set back to its hang while the body catches up and eased back into swinging (1), or left to be yanked and flung (0)."));
	TAutoConsoleVariable<int32> CVarAedirHairStepGuardLog(TEXT("aedir.HairStepGuardLog"), 0, TEXT("Logs each groom held in its hang or eased back in after a hitch (1)."));
}

void UAedirHairStepGuard::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.IsGameWorld() && InWorld.GetNetMode() != NM_DedicatedServer)
	{
		// Before any actor ticks, with the frame's game time known: the strands read the head's move in their own tick later on.
		TickHandle = FWorldDelegates::OnWorldPreActorTick.AddUObject(this, &UAedirHairStepGuard::BeforeTick);
	}
}

void UAedirHairStepGuard::Deinitialize()
{
	FWorldDelegates::OnWorldPreActorTick.Remove(TickHandle);
	RestoreAll();
	Super::Deinitialize();
}

void UAedirHairStepGuard::HoldHair()
{
	bHoldAsked = true;
}

void UAedirHairStepGuard::RestoreAll()
{
	for (FGuarded& Entry : Guarded)
	{
		UGroomComponent* Hair = Entry.Hair.Get();
		if (!Hair)
		{
			continue;
		}
		// Only what is still as this left it: someone who set it meanwhile keeps theirs.
		FHairSimulationSetup& Setup = Hair->SimulationSettings.SimulationSetup;
		if (Setup.LinearVelocityScale == Entry.SetLinear)
		{
			Setup.LinearVelocityScale = Entry.LinearScale;
		}
		if (Setup.AngularVelocityScale == Entry.SetAngular)
		{
			Setup.AngularVelocityScale = Entry.AngularScale;
		}
		if (Entry.bSetReset)
		{
			Setup.bResetSimulation = false;
		}
		Entry.SetLinear = Setup.LinearVelocityScale;
		Entry.SetAngular = Setup.AngularVelocityScale;
		Entry.bSetReset = false;
	}
}

void UAedirHairStepGuard::BeforeTick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	// While the world is paused the hair stands as it was: a long real frame then is no hitch, and a hold or ease under way
	// waits with the rest of the game.
	if (World != GetWorld() || TickType == LEVELTICK_PauseTick || World->IsPaused())
	{
		return;
	}
	// What was set for last frame holds for that frame only.
	RestoreAll();
	Guarded.RemoveAll([](const FGuarded& Entry) { return !Entry.Hair.IsValid() || (Entry.HoldLeft <= 0.f && Entry.EaseLeft <= 0.f); });
	if (CVarAedirHairStepGuard.GetValueOnGameThread() == 0)
	{
		Guarded.Reset();
		return;
	}
	const bool bLog = CVarAedirHairStepGuardLog.GetValueOnGameThread() != 0;
	// Only a hitch (or a hold asked for) needs a look at every groom; the ones being held or eased in are known.
	const bool bHoldAll = bHoldAsked || DeltaSeconds >= HairHitchFrameSeconds;
	bHoldAsked = false;
	if (bHoldAll)
	{
		for (TObjectIterator<UGroomComponent> It; It; ++It)
		{
			UGroomComponent* Hair = *It;
			if (!Hair || Hair->GetWorld() != World || !Hair->IsRegistered() || Hair->GetGroupCount() == 0)
			{
				continue;
			}
			FGuarded* Entry = Guarded.FindByPredicate([Hair](const FGuarded& Known) { return Known.Hair.Get() == Hair; });
			if (!Entry)
			{
				Entry = &Guarded.AddDefaulted_GetRef();
				Entry->Hair = Hair;
				Entry->LinearScale = Hair->SimulationSettings.SimulationSetup.LinearVelocityScale;
				Entry->AngularScale = Hair->SimulationSettings.SimulationSetup.AngularVelocityScale;
			}
			// The hold starts counting from the next frame: this one is the long frame itself.
			Entry->HoldLeft = HairHitchHoldSeconds + DeltaSeconds;
			Entry->EaseLeft = HairHitchEaseSeconds;
			UE_CLOG(bLog, LogAedir, Display, TEXT("[HairStepGuard] %s's %s: frame %.3f s, hair held in its hang %.2f s, then eased in over %.2f s"), *GetNameSafe(Hair->GetOwner()), *GetNameSafe(Hair->GroomAsset), DeltaSeconds, HairHitchHoldSeconds, HairHitchEaseSeconds);
		}
	}

	for (FGuarded& Entry : Guarded)
	{
		UGroomComponent* Hair = Entry.Hair.Get();
		FHairSimulationSetup& Setup = Hair->SimulationSettings.SimulationSetup;
		float Share = 1.f;
		if (Entry.HoldLeft > 0.f)
		{
			// Held: set back to the hang every frame, so the body's catching up does not pull the strands.
			Setup.bResetSimulation = true;
			Entry.bSetReset = true;
			Entry.HoldLeft -= DeltaSeconds;
		}
		else if (Entry.EaseLeft > 0.f)
		{
			// The head's speed comes back evenly over the ease, a gentle start rather than the walk taken up at once.
			Entry.EaseLeft -= DeltaSeconds;
			Share = 1.f - FMath::Clamp(Entry.EaseLeft / FMath::Max(HairHitchEaseSeconds, KINDA_SMALL_NUMBER), 0.f, 1.f);
		}
		// The strands step at most their longest step: the head's move over a longer frame is read over the short step,
		// so its speed is scaled by the share of the frame the step covers.
		for (int32 Group = 0; Group < static_cast<int32>(Hair->GetGroupCount()); ++Group)
		{
			const UNiagaraComponent* Niagara = Hair->GetNiagaraComponent(Group);
			const UNiagaraSystem* System = Niagara ? Niagara->GetAsset() : nullptr;
			if (!System || !Niagara->IsActive() || System->HasFixedTickDelta() || !System->GetMaxDeltaTime().IsSet())
			{
				continue;
			}
			const float Step = DeltaSeconds * Niagara->GetCustomTimeDilation();
			const float Longest = System->GetMaxDeltaTime().GetValue();
			if (Longest > 0.f && Step > Longest)
			{
				Share *= Longest / Step;
			}
			break;
		}
		if (Share < 1.f)
		{
			Setup.LinearVelocityScale = Entry.LinearScale * Share;
			Setup.AngularVelocityScale = Entry.AngularScale * Share;
		}
		Entry.SetLinear = Setup.LinearVelocityScale;
		Entry.SetAngular = Setup.AngularVelocityScale;
		UE_CLOG(bLog && (Entry.bSetReset || Share < 1.f), LogAedir, Display, TEXT("[HairStepGuard] %s: frame %.3f s, %s, head speed handed over x%.3f"), *GetNameSafe(Hair->GetOwner()), DeltaSeconds, Entry.bSetReset ? TEXT("held in its hang") : TEXT("swinging"), Share);
	}
}

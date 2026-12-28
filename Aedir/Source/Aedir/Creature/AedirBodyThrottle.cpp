#include "Creature/AedirBodyThrottle.h"

#include "Aedir.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirBodyThrottle(TEXT("aedir.BodyThrottle"), 1, TEXT("Far bodies nobody sees think a few times a second (1), or every body thinks every frame (0)."));
}

void UAedirBodyThrottle::Deinitialize()
{
	RestoreAll();
	Super::Deinitialize();
}

void UAedirBodyThrottle::Restore(TArray<FSlowedTick>& Ticks)
{
	for (const FSlowedTick& Slowed : Ticks)
	{
		// A tick whose interval was changed meanwhile by its owner keeps the owner's choice.
		if (Slowed.Owner.IsValid() && FMath::IsNearlyEqual(Slowed.Tick->TickInterval, Slowed.Set))
		{
			Slowed.Tick->TickInterval = Slowed.Before;
		}
	}
	Ticks.Reset();
}

void UAedirBodyThrottle::RestoreAll()
{
	for (TPair<TWeakObjectPtr<AAedirCreature>, TArray<FSlowedTick>>& Entry : Throttled)
	{
		Restore(Entry.Value);
	}
	Throttled.Reset();
}

void UAedirBodyThrottle::Slow(AAedirCreature& Body)
{
	TArray<FSlowedTick>& Ticks = Throttled.Add(&Body);
	auto Add = [this, &Ticks](UObject* Owner, FTickFunction& Tick)
	{
		if (!Tick.bCanEverTick || Tick.TickInterval >= BodyThrottleTickSeconds)
		{
			return;
		}
		Ticks.Add({ Owner, &Tick, Tick.TickInterval, BodyThrottleTickSeconds });
		Tick.TickInterval = BodyThrottleTickSeconds;
	};
	Add(&Body, Body.PrimaryActorTick);
	TInlineComponentArray<UActorComponent*> Components(&Body);
	for (UActorComponent* Component : Components)
	{
		// The skeleton and the movement keep every frame: what is drawn and how the body goes stay as they were.
		if (Component->IsA<USkeletalMeshComponent>() || Component->IsA<UCharacterMovementComponent>())
		{
			continue;
		}
		Add(Component, Component->PrimaryComponentTick);
	}
}

void UAedirBodyThrottle::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	for (auto It = Throttled.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid())
		{
			It.RemoveCurrent();
		}
	}
	const APlayerController* Controller = World->GetFirstPlayerController();
	if (CVarAedirBodyThrottle.GetValueOnGameThread() == 0 || !Controller || !Controller->PlayerCameraManager)
	{
		RestoreAll();
		return;
	}
	const FVector Eye = Controller->PlayerCameraManager->GetCameraLocation();
	const double NearSquared = FMath::Square(BodyThrottleDistanceMinMax.X);
	const double FarSquared = FMath::Square(FMath::Max(BodyThrottleDistanceMinMax.X, BodyThrottleDistanceMinMax.Y));
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		AAedirCreature* Body = *It;
		const USkeletalMeshComponent* Mesh = Body->GetMesh();
		TArray<FSlowedTick>* Slowed = Throttled.Find(Body);
		// Slowed beyond the far end; back to every frame only nearer than the near end.
		const bool bStanding = Body->GetLastMovementInputVector().IsNearlyZero() && Body->GetVelocity().SizeSquared2D() < FMath::Square(BodyThrottleStillSpeedCm);
		const bool bSlow = !Body->IsPlayerControlled() && Mesh && bStanding && Body->GetGameTimeSinceCreation() > BodyThrottleSettleSeconds
			&& FVector::DistSquared(Body->GetActorLocation(), Eye) > (Slowed ? NearSquared : FarSquared) && !Mesh->WasRecentlyRendered(BodyThrottleUnseenSeconds);
		if (bSlow && !Slowed)
		{
			Slow(*Body);
			UE_LOG(LogAedir, Log, TEXT("[BodyThrottle] %s at %.1f %.1f m, %.0f m off and unseen, thinks every %.2f s (%d ticks slowed)"), *Body->GetName(),
				Body->GetActorLocation().X / 100.0, Body->GetActorLocation().Y / 100.0, FVector::Dist(Body->GetActorLocation(), Eye) / 100.0, BodyThrottleTickSeconds, Throttled.FindChecked(Body).Num());
		}
		else if (!bSlow && Slowed)
		{
			UE_LOG(LogAedir, Log, TEXT("[BodyThrottle] %s, %.0f m off, %s, thinks every frame again"), *Body->GetName(),
				FVector::Dist(Body->GetActorLocation(), Eye) / 100.0, !bStanding ? TEXT("moving") : Mesh && Mesh->WasRecentlyRendered(BodyThrottleUnseenSeconds) ? TEXT("seen") : TEXT("near"));
			Restore(*Slowed);
			Throttled.Remove(Body);
		}
	}
}

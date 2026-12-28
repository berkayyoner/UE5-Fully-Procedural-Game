#include "Aedir.h"

#include "Containers/Ticker.h"
#include "Creature/AedirWayFinder.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirItemActor.h"
#include "Kismet/GameplayStatics.h"
#include "Npc/AedirNpc.h"
#include "Player/AedirPlayerCharacter.h"

// Whether people find their way round large loose things and straight past small ones: the nearest follower is sent to and fro over
// ten metres with nothing between, a sword and a bucket, a barrel of 60 kg, and the barrel dragged off again.
namespace
{
	const TCHAR* const WayTestLegs[] = { TEXT("to the start"), TEXT("nothing"), TEXT("sword and bucket"), TEXT("barrel at rest"), TEXT("barrel being dragged off"), TEXT("barrel gone aside") };
	constexpr double WayTestLongCm = 1000.0;
	constexpr double WayTestLegSeconds = 25.0;

	struct FWayTest
	{
		TWeakObjectPtr<AAedirPlayerCharacter> Player;
		TWeakObjectPtr<AAedirNpc> Npc;
		TWeakObjectPtr<AAedirItemActor> Barrel;
		TWeakObjectPtr<AAedirItemActor> Small[2];
		FVector Ends[2];
		int32 Leg = 0;
		int32 To = 0;
		double Until = 0.0;
		double Settle = 0.0;
		bool bWalking = false;
		double Aside = 0.0;
		double Nearest = UE_BIG_NUMBER;
		double Fastest = 0.0;
	};

	FVector WayTestGround(UWorld* World, const FVector& At)
	{
		FVector Ground = At;
		FAedirWayFinder::FindGround(World, At, 1000.f, 3000.f, nullptr, Ground);
		return Ground;
	}

	bool StepWayTest(FWayTest& Test)
	{
		AAedirNpc* Npc = Test.Npc.Get();
		AAedirPlayerCharacter* Player = Test.Player.Get();
		UWorld* World = Npc ? Npc->GetWorld() : nullptr;
		if (!World || !Player)
		{
			UE_LOG(LogAedir, Display, TEXT("[WayTest] ended: nobody left to walk"));
			return false;
		}
		const double Now = World->GetTimeSeconds();
		const FVector Middle = (Test.Ends[0] + Test.Ends[1]) * 0.5;
		const FVector Along = (Test.Ends[1] - Test.Ends[0]).GetSafeNormal2D();
		const FVector Across(-Along.Y, Along.X, 0.0);
		if (!Test.bWalking)
		{
			// Dragged off, it is walked past while it still moves; everything else has come to rest first.
			if (Now < Test.Settle)
			{
				return true;
			}
			AAedirItemActor* Barrel = Test.Barrel.Get();
			UE_LOG(LogAedir, Display, TEXT("[WayTest] leg '%s' begins: %d things in the way, straight walk %d, barrel awake %d"), WayTestLegs[Test.Leg], AAedirItemActor::GetInTheWay().Num(),
				FAedirWayFinder::CanWalkStraight(World, WayTestGround(World, Npc->GetActorLocation()), Test.Ends[Test.To], Npc) ? 1 : 0, Barrel && Barrel->Mesh->IsAnyRigidBodyAwake() ? 1 : 0);
			Npc->OrderGoTo(Player, Test.Ends[Test.To]);
			Test.bWalking = true;
			Test.Until = Now + WayTestLegSeconds;
			Test.Aside = 0.0;
			Test.Nearest = UE_BIG_NUMBER;
			Test.Fastest = 0.0;
			return true;
		}
		const FVector At = Npc->GetActorLocation();
		Test.Aside = FMath::Max(Test.Aside, FMath::Abs(FVector::DotProduct(At - Middle, Across)));
		if (const AAedirItemActor* Barrel = Test.Barrel.Get())
		{
			Test.Nearest = FMath::Min(Test.Nearest, FVector::Dist2D(At, Barrel->Mesh->Bounds.Origin));
			Test.Fastest = FMath::Max(Test.Fastest, Barrel->Mesh->GetPhysicsLinearVelocity().Size());
		}
		// Dragged, it is drawn along beside the line at a steady walk, as by a hand on its rim.
		if (Test.Leg == 4 && Test.Barrel.IsValid() && FMath::Abs(FVector::DotProduct(Test.Barrel->Mesh->Bounds.Origin - Middle, Across)) < 350.0)
		{
			const FVector Pull = Across * 120.0;
			const FVector Has = Test.Barrel->Mesh->GetPhysicsLinearVelocity();
			Test.Barrel->Mesh->SetPhysicsLinearVelocity(FVector(Pull.X, Pull.Y, Has.Z));
		}
		const double Left = FVector::Dist2D(At, Test.Ends[Test.To]);
		if (Left > 150.0 && Now < Test.Until)
		{
			return true;
		}
		UE_LOG(LogAedir, Display, TEXT("[WayTest] leg '%s': %s after %.1f s, %.0f cm short, went %.0f cm aside, passed %.0f cm from the barrel's middle, barrel's most speed %.0f cm/s, %d things in the way"),
			WayTestLegs[Test.Leg], Left <= 150.0 ? TEXT("there") : TEXT("NOT there"), WayTestLegSeconds - (Test.Until - Now), Left, Test.Aside, Test.Barrel.IsValid() ? Test.Nearest : -1.0, Test.Fastest, AAedirItemActor::GetInTheWay().Num());
		Test.bWalking = false;
		Test.To = 1 - Test.To;
		Test.Settle = Now + 4.0;
		++Test.Leg;
		if (Test.Leg == 2)
		{
			const TCHAR* const Ids[] = { TEXT("BloodySword"), TEXT("Bucket") };
			for (int32 Index = 0; Index < 2; ++Index)
			{
				Test.Small[Index] = AAedirCatalogItem::SpawnCatalogItem(World, FName(Ids[Index]), FTransform(FRotator(0.f, 90.f, 0.f), Middle + Along * (Index * 200.0 - 100.0) + FVector(0.0, 0.0, 40.0)));
			}
		}
		else if (Test.Leg == 3)
		{
			for (const TWeakObjectPtr<AAedirItemActor>& Thing : Test.Small)
			{
				if (Thing.IsValid())
				{
					Thing->Destroy();
				}
			}
			UStaticMesh* Shape = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Megascans/3D_Assets/BarrelOnStand/SM_BarrelOnStand.SM_BarrelOnStand"));
			const FTransform Where(FRotator::ZeroRotator, Middle + FVector(0.0, 0.0, 10.0));
			AAedirItemActor* Barrel = World->SpawnActorDeferred<AAedirItemActor>(AAedirItemActor::StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (Barrel && Shape)
			{
				Barrel->Mesh->SetStaticMesh(Shape);
				Barrel->Weight = 60.f;
				Barrel->ItemName = FText::FromString(TEXT("Barrel"));
				UGameplayStatics::FinishSpawningActor(Barrel, Where);
				const FVector Size = Barrel->Mesh->Bounds.BoxExtent * 2.0;
				UE_LOG(LogAedir, Display, TEXT("[WayTest] barrel %.0f x %.0f x %.0f cm, simulating %d"), Size.X, Size.Y, Size.Z, Barrel->Mesh->IsSimulatingPhysics() ? 1 : 0);
			}
			Test.Barrel = Barrel;
			Test.Settle = Now + 8.0;
		}
		else if (Test.Leg == 4)
		{
			Test.Settle = Now;
		}
		else if (Test.Leg == 5)
		{
			Test.Settle = Now + 8.0;
		}
		if (Test.Leg >= UE_ARRAY_COUNT(WayTestLegs))
		{
			UE_LOG(LogAedir, Display, TEXT("[WayTest] all legs walked"));
			return false;
		}
		return true;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAedirWayTest(TEXT("aedir.WayTest"), TEXT("Sends the nearest follower to and fro past nothing, small things and a barrel: <x m> <y m> <yaw> of the line's start."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AAedirPlayerCharacter* Player = World ? Cast<AAedirPlayerCharacter>(UGameplayStatics::GetPlayerPawn(World, 0)) : nullptr;
			if (!Player || Args.Num() < 3)
			{
				return;
			}
			TSharedRef<FWayTest> Test = MakeShared<FWayTest>();
			Test->Player = Player;
			for (TActorIterator<AAedirNpc> It(World); It; ++It)
			{
				if (!Test->Npc.IsValid() || Player->GetDistanceTo(*It) < Player->GetDistanceTo(Test->Npc.Get()))
				{
					Test->Npc = *It;
				}
			}
			const FVector Start(FCString::Atod(*Args[0]) * 100.0, FCString::Atod(*Args[1]) * 100.0, Player->GetActorLocation().Z);
			Test->Ends[0] = WayTestGround(World, Start);
			Test->Ends[1] = WayTestGround(World, Start + FRotator(0.0, FCString::Atod(*Args[2]), 0.0).Vector() * WayTestLongCm);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) { return StepWayTest(*Test); }));
		}));
}

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/AedirGroupSettings.h"
#include "Dev/AedirConsoleCommands.h"
#include "Misc/AutomationTest.h"
#include "Npc/AedirNpc.h"
#include "Npc/AedirNpcSides.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirNpcSidesTest, "Aedir.Npc.Sides", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirNpcSidesTest::RunTest(const FString& Parameters)
{
	using namespace AedirNpcSides;
	const int32 Above = GetDefault<AAedirNpc>()->CloseFriendAbove;
	TestEqual(TEXT("A close friend is one thought of above 50"), Above, 50);
	TestTrue(TEXT("Steps in for a close friend struck by a stranger"), StepsIn(51, 0, Above));
	TestTrue(TEXT("Steps in for a close friend struck by a foe"), StepsIn(80, -60, Above));
	TestFalse(TEXT("At 50 it only watches"), StepsIn(50, 0, Above));
	TestFalse(TEXT("Watches two strangers"), StepsIn(0, 0, Above));
	TestFalse(TEXT("Watches one it hates being struck"), StepsIn(-80, 0, Above));
	TestFalse(TEXT("Nor does it help its close friend strike a stranger"), StepsIn(0, 80, Above));
	TestFalse(TEXT("Stays out of a fight between two close friends"), StepsIn(80, 60, Above));
	TestFalse(TEXT("However much closer one of them is"), StepsIn(100, 51, Above));

	const float Least = GetDefault<AAedirNpc>()->UnarmedRallyAggression;
	TestFalse(TEXT("A meek one does not go bare-handed against a weapon"), Dares(false, true, Least - 0.1f, Least));
	TestTrue(TEXT("A fierce one does"), Dares(false, true, Least + 0.1f, Least));
	TestTrue(TEXT("Fists against fists anyone does"), Dares(false, false, 0.f, Least));
	TestTrue(TEXT("Armed anyone does"), Dares(true, true, 0.f, Least));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirNpcLikingTest, "Aedir.Npc.Liking", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirNpcLikingTest::RunTest(const FString& Parameters)
{
	using namespace AedirNpcSides;
	const UAedirGroupSettings* Settings = GetDefault<UAedirGroupSettings>();
	int32 Close = 0;
	int32 CloseFoes = 0;
	int32 Pairs = 0;
	for (int32 A = 0; A < 30; ++A)
	{
		for (int32 B = A + 1; B < 30; ++B)
		{
			const FString KeyA = FString::Printf(TEXT("Npc:Person %d"), A);
			const FString KeyB = FString::Printf(TEXT("Npc:Person %d"), B);
			const int32 Same = BaseLiking(Settings->SameGroupLiking, Settings->PersonalLikingSpread, KeyA, KeyB);
			TestEqual(TEXT("Two people think alike of each other"), Same, BaseLiking(Settings->SameGroupLiking, Settings->PersonalLikingSpread, KeyB, KeyA));
			TestTrue(TEXT("Never further from their groups than the spread"), FMath::Abs(Same - Settings->SameGroupLiking) <= Settings->PersonalLikingSpread + 1.f);
			Close += Same > 50 ? 1 : 0;
			CloseFoes += BaseLiking(Settings->EnemyLiking, Settings->PersonalLikingSpread, KeyA, KeyB) > 50 ? 1 : 0;
			++Pairs;
		}
	}
	TestTrue(TEXT("In one group some are close friends and most are not"), Close > Pairs / 10 && Close < Pairs / 2);
	TestEqual(TEXT("Nobody is born a close friend of a foe"), CloseFoes, 0);

	AAedirNpc* Person = NewObject<AAedirNpc>(GetTransientPackage());
	Person->ChangeRelationship(TEXT("Somebody"), 40);
	Person->ChangeRelationship(TEXT("Somebody"), 90);
	TestEqual(TEXT("Toward a player it ends at 100"), Person->GetRelationship(TEXT("Somebody")), 100);
	Person->ChangeRelationship(TEXT("Npc:Else"), -150);
	TestEqual(TEXT("Toward another it can outweigh what they began with"), Person->GetRelationship(TEXT("Npc:Else")), -150);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirNpcOrderInFightTest, "Aedir.Npc.OrderInFight", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirNpcOrderInFightTest::RunTest(const FString& Parameters)
{
	using namespace AedirNpcSides;
	FOrderInFight State;
	State.PostReachCm = FVector2D(350.0, 550.0);
	State.LeashCm = FVector2D(1500.0, 2000.0);

	State.Order = EAedirNpcOrder::Routine;
	State.FoeFromPostCm = 9000.f;
	State.FoeFromLeaderCm = 9000.f;
	TestFalse(TEXT("With no order it fights"), KeepsToOrder(State));

	State.Order = EAedirNpcOrder::GoingTo;
	State.FoeFromPostCm = 100.f;
	TestTrue(TEXT("Sent somewhere it goes, foe or no foe"), KeepsToOrder(State));

	State.Order = EAedirNpcOrder::Waiting;
	State.FoeFromPostCm = 900.f;
	TestTrue(TEXT("Told to wait it does not go after a foe far from its post"), KeepsToOrder(State));
	State.FoeFromPostCm = 300.f;
	State.bKeeping = true;
	TestFalse(TEXT("It fights one that comes to it"), KeepsToOrder(State));
	State.FoeFromPostCm = 450.f;
	TestTrue(TEXT("Between the two it goes on keeping"), KeepsToOrder(State));
	State.bKeeping = false;
	TestFalse(TEXT("And goes on fighting"), KeepsToOrder(State));

	State.Order = EAedirNpcOrder::Following;
	State.FoeFromLeaderCm = 600.f;
	TestFalse(TEXT("Following it fights near its leader"), KeepsToOrder(State));
	State.bCalledBack = true;
	TestTrue(TEXT("Called back it comes first"), KeepsToOrder(State));
	State.bCalledBack = false;
	State.FoeFromLeaderCm = 2500.f;
	TestTrue(TEXT("It does not chase a foe out of its leader's sight"), KeepsToOrder(State));
	State.FoeFromLeaderCm = 600.f;
	State.bFetching = true;
	TestTrue(TEXT("Sent for an item it gets it"), KeepsToOrder(State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirNpcConsoleTest, "Aedir.Npc.ConsoleCommands", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirNpcConsoleTest::RunTest(const FString& Parameters)
{
	const auto Offers = [](const TCHAR* Typed, const TCHAR* Command)
	{
		return AedirConsoleCommands::GetSuggestions(Typed).ContainsByPredicate([Command](const FString& Line) { return Line.StartsWith(Command); });
	};
	TestTrue(TEXT("td offers tdetect"), Offers(TEXT("td"), TEXT("tdetect")));
	TestTrue(TEXT("nots offers notseen"), Offers(TEXT("nots"), TEXT("notseen")));
	TestTrue(TEXT("ignore offers ignoreplayer"), Offers(TEXT("ignore"), TEXT("ignoreplayer")));
	TestTrue(TEXT("setr offers setrelation"), Offers(TEXT("setr"), TEXT("setrelation")));
	const TArray<FString> Spawn = AedirConsoleCommands::GetSuggestions(TEXT("spawn "));
	TestTrue(TEXT("spawn says that items may follow"), Spawn.ContainsByPredicate([](const FString& Line) { return Line.Contains(TEXT("[items...]")); }));
	return true;
}

#endif

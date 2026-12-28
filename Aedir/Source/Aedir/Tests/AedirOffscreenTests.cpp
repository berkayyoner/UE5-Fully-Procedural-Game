#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "World/AedirOffscreenModel.h"
#include "World/AedirOffscreenSettings.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	FAedirOffscreenRecord OffscreenTestPerson()
	{
		FAedirOffscreenRecord Record;
		Record.Skills.SetNumZeroed(static_cast<int32>(EAedirSkill::Count));
		Record.Strength = 15.f;
		Record.Athletism = 15.f;
		return Record;
	}

	FAedirWound OffscreenTestCut(float Severity)
	{
		FAedirWound Wound;
		Wound.Id = 1;
		Wound.Bone = TEXT("thigh_l");
		Wound.Type = EAedirWoundType::Cut;
		Wound.Severity255 = static_cast<uint8>(FMath::RoundToInt(Severity * 255.f));
		Wound.Deep255 = 200;
		Wound.StartServerTime = 0.f;
		return Wound;
	}

	// Walks a person 10 s straight on in this many pieces, and gives back what it left.
	AedirOffscreen::FTraceSink OffscreenTestWalk(FAedirOffscreenRecord Record, int32 Pieces, float Seconds = 10.f)
	{
		const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
		AedirOffscreen::FTraceSink Sink;
		const AedirOffscreen::FWeatherSums Weather;
		const float Piece = Seconds / Pieces;
		for (int32 Index = 0; Index < Pieces; ++Index)
		{
			AedirOffscreen::Walk(Record, FVector(1.0e6f, 0.f, 0.f), Settings.WalkRunCmPerSec.X, false, Piece, Index * Piece, Weather, Settings, Sink);
		}
		return Sink;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirOffscreenRoutineTest, "Aedir.Offscreen.Routine", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirOffscreenRoutineTest::RunTest(const FString& Parameters)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	const FVector Home(0.f, 0.f, 0.f);
	const FVector Work(1000.f, 0.f, 0.f);
	const FVector Eat(0.f, 1000.f, 0.f);
	const TArray<FAedirRoutineSlot> Day = AedirOffscreen::MakeDaySchedule(Home, 0.f, Work, 90.f, Eat, 180.f, Settings);
	const auto At = [&Day](float Hour) { return AedirOffscreen::PickSlot(Day, Hour); };
	TestTrue(TEXT("Asleep at home after midnight"), At(3.f) && At(3.f)->Activity == EAedirActivity::Sleep && At(3.f)->Place == Home);
	TestTrue(TEXT("Eats at home on waking"), At(Settings.WakeHour + 0.5f) && At(Settings.WakeHour + 0.5f)->Activity == EAedirActivity::Eat && At(Settings.WakeHour + 0.5f)->Place == Home);
	TestTrue(TEXT("At work in the morning"), At(Settings.WorkHour + 1.f) && At(Settings.WorkHour + 1.f)->Activity == EAedirActivity::Work && At(Settings.WorkHour + 1.f)->Place == Work);
	TestTrue(TEXT("Eats at the eating place at midday"), At(Settings.MealHour + 0.5f) && At(Settings.MealHour + 0.5f)->Place == Eat);
	TestTrue(TEXT("Back at work in the afternoon"), At(Settings.MealHour + 2.f) && At(Settings.MealHour + 2.f)->Activity == EAedirActivity::Work);
	TestTrue(TEXT("Idle in the evening"), At(Settings.WorkEndHour + 1.f) && At(Settings.WorkEndHour + 1.f)->Activity == EAedirActivity::Idle);
	TestTrue(TEXT("Asleep before midnight"), At(23.5f) && At(23.5f)->Activity == EAedirActivity::Sleep);

	TArray<FVector> Posts = { FVector(100.f, 0.f, 0.f), FVector(200.f, 0.f, 0.f) };
	const TArray<FAedirRoutineSlot> Watch = AedirOffscreen::MakeGuardSchedule(Home, 0.f, Posts, Settings);
	const FAedirRoutineSlot* OnShift = AedirOffscreen::PickSlot(Watch, Settings.GuardShiftHours.X + 0.5f);
	const FAedirRoutineSlot* NextPost = AedirOffscreen::PickSlot(Watch, Settings.GuardShiftHours.X + Settings.GuardPostHours + 0.5f);
	TestTrue(TEXT("A guard on shift stands guard"), OnShift && OnShift->Activity == EAedirActivity::Guard);
	TestTrue(TEXT("A guard moves on to the next post"), OnShift && NextPost && OnShift->Place != NextPost->Place);
	const FAedirRoutineSlot* OffShift = AedirOffscreen::PickSlot(Watch, FMath::Fmod(static_cast<float>(Settings.GuardShiftHours.Y) + 2.f, 24.f));
	TestTrue(TEXT("A guard off shift is at home"), OffShift && OffShift->Place == Home);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirOffscreenPrintsTest, "Aedir.Offscreen.Footprints", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirOffscreenPrintsTest::RunTest(const FString& Parameters)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	const FAedirOffscreenRecord Person = OffscreenTestPerson();
	const AedirOffscreen::FTraceSink Once = OffscreenTestWalk(Person, 1);
	const AedirOffscreen::FTraceSink Often = OffscreenTestWalk(Person, 37);
	const AedirOffscreen::FTraceSink Frames = OffscreenTestWalk(Person, 600);
	const float Walked = Settings.WalkRunCmPerSec.X * 10.f;
	const int32 Expected = FMath::FloorToInt(Walked / Settings.StepWalkRunCm.X);
	TestEqual(TEXT("A print every step"), Once.Prints.Num(), Expected);
	TestEqual(TEXT("The same prints walked in pieces"), Often.Prints.Num(), Once.Prints.Num());
	TestEqual(TEXT("The same prints walked frame by frame"), Frames.Prints.Num(), Once.Prints.Num());
	bool bAlternate = true;
	bool bSpaced = true;
	for (int32 Index = 1; Index < Often.Prints.Num(); ++Index)
	{
		bAlternate &= Often.Prints[Index].bLeft != Often.Prints[Index - 1].bLeft;
		bSpaced &= FMath::IsNearlyEqual(static_cast<float>(Often.Prints[Index].Location.X - Often.Prints[Index - 1].Location.X), static_cast<float>(Settings.StepWalkRunCm.X), 0.5f);
	}
	TestTrue(TEXT("Left and right feet in turn"), bAlternate);
	TestTrue(TEXT("A step apart"), bSpaced);
	TestFalse(TEXT("Bare feet without shoes"), Once.Prints.IsEmpty() || Once.Prints[0].bShod);
	TestTrue(TEXT("No blood without a wound"), Once.Blood.IsEmpty());

	FAedirOffscreenRecord Lame = Person;
	Lame.BrokenLimbs = static_cast<uint8>(1 << (2 * static_cast<int32>(EAedirLimb::LeftLeg)));
	TestTrue(TEXT("A cracked leg limps"), AedirOffscreen::GaitOf(Lame, false) == EAedirGaitKind::Limp);
	TestTrue(TEXT("A cracked leg is slower"), AedirOffscreen::SpeedShare(Lame, Settings) < AedirOffscreen::SpeedShare(Person, Settings));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirOffscreenDripsTest, "Aedir.Offscreen.Drips", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirOffscreenDripsTest::RunTest(const FString& Parameters)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	FAedirOffscreenRecord Person = OffscreenTestPerson();
	Person.Wounds.Add(OffscreenTestCut(0.7f));
	float DropsPerSecond = 0.f;
	float MlPerSecond = 0.f;
	AedirOffscreen::GetVisibleFlow(Person.Wounds, 1.0, Settings, DropsPerSecond, MlPerSecond);
	TestTrue(TEXT("A fresh cut drips"), DropsPerSecond > 0.f && MlPerSecond > 0.f);
	const UAedirWoundComponent* Rules = GetDefault<UAedirWoundComponent>();
	TestTrue(TEXT("No faster than the body drips it"), DropsPerSecond <= Rules->CutDripsMostPerSecond + KINDA_SMALL_NUMBER);

	// Over a short walk the flow barely changes: the blood left is the flow over the time, frame by frame or at once.
	const float Seconds = 2.f;
	const AedirOffscreen::FTraceSink Once = OffscreenTestWalk(Person, 1, Seconds);
	const AedirOffscreen::FTraceSink Frames = OffscreenTestWalk(Person, 120, Seconds);
	float OnceMl = 0.f;
	float FramesMl = 0.f;
	int32 OnceDrops = 0;
	int32 FramesDrops = 0;
	for (const FAedirBloodTrace& Trace : Once.Blood)
	{
		OnceMl += Trace.Ml;
		OnceDrops += Trace.Drops;
	}
	for (const FAedirBloodTrace& Trace : Frames.Blood)
	{
		FramesMl += Trace.Ml;
		FramesDrops += Trace.Drops;
	}
	const int32 Expected = FMath::FloorToInt(DropsPerSecond * Seconds);
	TestTrue(FString::Printf(TEXT("Drops by the flow at once (%d, about %d)"), OnceDrops, Expected), FMath::Abs(OnceDrops - Expected) <= 2);
	TestTrue(FString::Printf(TEXT("Drops by the flow frame by frame (%d, about %d)"), FramesDrops, Expected), FMath::Abs(FramesDrops - Expected) <= 3);
	TestTrue(FString::Printf(TEXT("Blood by the flow (%.3f mL against %.3f)"), OnceMl, MlPerSecond * Seconds), FMath::IsNearlyEqual(OnceMl, MlPerSecond * Seconds, MlPerSecond * 0.6f + 0.05f));
	bool bGathered = true;
	for (const FAedirBloodTrace& Trace : Frames.Blood)
	{
		bGathered &= Trace.SpreadCm <= Settings.BloodMergeCm + Settings.WalkRunCmPerSec.X / FMath::Max(DropsPerSecond, 0.01f);
	}
	TestTrue(TEXT("Drops gathered by stretches of the way"), bGathered);

	// Standing still the blood gathers into a pool.
	FAedirOffscreenRecord Still = Person;
	AedirOffscreen::FTraceSink Pooled;
	const AedirOffscreen::FWeatherSums Weather;
	for (int32 Index = 0; Index < 60; ++Index)
	{
		AedirOffscreen::BleedInPlace(Still, 1.f, Index, Weather, Settings, Pooled, Index == 59);
	}
	float PoolMl = 0.f;
	for (const FAedirBloodTrace& Trace : Pooled.Blood)
	{
		PoolMl += Trace.bPool ? Trace.Ml : 0.f;
	}
	TestTrue(FString::Printf(TEXT("A pool where it stood (%.2f mL)"), PoolMl), PoolMl > 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirOffscreenAgingTest, "Aedir.Offscreen.Aging", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirOffscreenAgingTest::RunTest(const FString& Parameters)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	TestEqual(TEXT("No rain washes nothing"), AedirOffscreen::WashedShare(0.0, 600.f), 0.f);
	TestTrue(TEXT("Rain washes more the longer"), AedirOffscreen::WashedShare(600.0, 600.f) > AedirOffscreen::WashedShare(60.0, 600.f));
	TestTrue(TEXT("Washing never goes past all"), AedirOffscreen::WashedShare(1.0e6, 600.f) <= 1.f);
	const float Life = 3.f * 72.f * 60.f;
	TestEqual(TEXT("A new print is whole"), AedirOffscreen::FootprintLeft(0.0, Life, 0.0, 0.0, Settings), 1.f);
	TestTrue(TEXT("An old print fades"), AedirOffscreen::FootprintLeft(Life * 0.7, Life, 0.0, 0.0, Settings) < AedirOffscreen::FootprintLeft(Life * 0.2, Life, 0.0, 0.0, Settings));
	TestTrue(TEXT("A print is gone at the end of its life"), AedirOffscreen::FootprintLeft(Life, Life, 0.0, 0.0, Settings) < 0.01f);
	TestTrue(TEXT("Rain takes prints away"), AedirOffscreen::FootprintLeft(60.0, Life, Settings.FootprintRainSeconds, 0.0, Settings) < AedirOffscreen::FootprintLeft(60.0, Life, 0.0, 0.0, Settings));
	TestTrue(TEXT("Snow covers prints"), AedirOffscreen::FootprintLeft(60.0, Life, 0.0, Settings.FootprintSnowSeconds, Settings) < 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirOffscreenMergeTest, "Aedir.Offscreen.TraceMerge", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirOffscreenMergeTest::RunTest(const FString& Parameters)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	TArray<FAedirBloodTrace> Store;
	FAedirBloodTrace Drop;
	Drop.Ml = 0.5f;
	Drop.Drops = 3;
	Drop.Way = FVector2f(1.f, 0.f);
	Drop.Clock = 10.0;
	AedirOffscreen::AddBloodTrace(Store, Drop, Settings);
	FAedirBloodTrace Close = Drop;
	Close.Location = FVector(Settings.BloodMergeCm * 0.5f, 0.f, 0.f);
	Close.Clock = 12.0;
	AedirOffscreen::AddBloodTrace(Store, Close, Settings);
	TestEqual(TEXT("Drops close together are kept as one"), Store.Num(), 1);
	TestTrue(TEXT("Their blood together"), Store.Num() == 1 && FMath::IsNearlyEqual(Store[0].Ml, 1.f) && Store[0].Drops == 6);
	FAedirBloodTrace Far = Drop;
	Far.Location = FVector(Settings.BloodMergeCm * 3.f, 0.f, 0.f);
	AedirOffscreen::AddBloodTrace(Store, Far, Settings);
	FAedirBloodTrace Later = Drop;
	Later.Clock = Drop.Clock + Settings.BloodMergeSeconds * 2.f;
	AedirOffscreen::AddBloodTrace(Store, Later, Settings);
	TestEqual(TEXT("Drops far apart, or long apart, are kept apart"), Store.Num(), 3);
	FAedirBloodTrace Pool = Drop;
	Pool.bPool = true;
	AedirOffscreen::AddBloodTrace(Store, Pool, Settings);
	TestEqual(TEXT("A pool is not a drop"), Store.Num(), 4);

	// However much is left, no more than the most kept (and a little room).
	TArray<FAedirBloodTrace> Many;
	for (int32 Index = 0; Index < Settings.MostBloodTraces * 2; ++Index)
	{
		FAedirBloodTrace Each = Drop;
		Each.Location = FVector(Index * Settings.BloodMergeCm * 2.f, 0.f, 0.f);
		AedirOffscreen::AddBloodTrace(Many, Each, Settings);
	}
	TestTrue(FString::Printf(TEXT("Capped (%d kept of %d)"), Many.Num(), Settings.MostBloodTraces * 2), Many.Num() <= FMath::CeilToInt(Settings.MostBloodTraces * 1.1f));
	TestTrue(TEXT("The newest kept"), !Many.IsEmpty() && Many.Last().Location.X > Settings.MostBloodTraces * Settings.BloodMergeCm * 2.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirOffscreenBlowTest, "Aedir.Offscreen.Blows", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirOffscreenBlowTest::RunTest(const FString& Parameters)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	FAedirOffscreenRecord Striker = OffscreenTestPerson();
	FAedirOffscreenItem& Sword = Striker.Gear.AddDefaulted_GetRef();
	Sword.CatalogId = TEXT("Sword");
	Sword.Slot = EAedirGearSlot::RightHand;
	Striker.Skills[static_cast<int32>(EAedirSkill::SingleHandWeapon)] = 40.f;
	TestEqual(TEXT("Fights with the sword in hand"), AedirOffscreen::GetWeaponId(Striker), FName(TEXT("Sword")));
	FAedirOffscreenRecord Bare = OffscreenTestPerson();
	FAedirOffscreenRecord Armoured = Bare;
	FAedirOffscreenItem& Cuirass = Armoured.Gear.AddDefaulted_GetRef();
	Cuirass.CatalogId = TEXT("IronCuirass");
	Cuirass.Slot = EAedirGearSlot::Worn;

	// The same dice give the same blow.
	FRandomStream DiceA(42);
	FRandomStream DiceB(42);
	const AedirOffscreen::FBlow A = AedirOffscreen::WorkOutBlow(Striker, Bare, DiceA, Settings);
	const AedirOffscreen::FBlow B = AedirOffscreen::WorkOutBlow(Striker, Bare, DiceB, Settings);
	TestTrue(TEXT("Blows are worked out the same from the same dice"), A.bLanded == B.bLanded && A.Bone == B.Bone && A.Harm == B.Harm && A.WoundType == B.WoundType && A.Severity == B.Severity);

	// Many sword blows: some miss or are guarded; on the trunk, iron keeps the cuts out that bare skin takes.
	int32 Landed = 0;
	int32 BareTrunkCuts = 0;
	int32 BareTrunk = 0;
	int32 IronTrunkCuts = 0;
	int32 IronTrunk = 0;
	float BareHarm = 0.f;
	float IronHarm = 0.f;
	FRandomStream DiceBare(7);
	FRandomStream DiceIron(7);
	for (int32 Index = 0; Index < 400; ++Index)
	{
		const AedirOffscreen::FBlow OnBare = AedirOffscreen::WorkOutBlow(Striker, Bare, DiceBare, Settings);
		const AedirOffscreen::FBlow OnIron = AedirOffscreen::WorkOutBlow(Striker, Armoured, DiceIron, Settings);
		Landed += OnBare.bLanded ? 1 : 0;
		if (OnBare.bLanded && OnBare.Zone == EAedirBodyZone::Torso)
		{
			++BareTrunk;
			BareTrunkCuts += OnBare.bWound && OnBare.WoundType == EAedirWoundType::Cut ? 1 : 0;
			BareHarm += OnBare.Harm;
		}
		if (OnIron.bLanded && OnIron.Zone == EAedirBodyZone::Torso)
		{
			++IronTrunk;
			IronTrunkCuts += OnIron.bWound && OnIron.WoundType == EAedirWoundType::Cut ? 1 : 0;
			IronHarm += OnIron.Harm;
		}
	}
	AddInfo(FString::Printf(TEXT("%d of 400 landed; trunk: bare %d cuts in %d (harm %.1f), iron %d cuts in %d (harm %.1f)"), Landed, BareTrunkCuts, BareTrunk, BareHarm, IronTrunkCuts, IronTrunk, IronHarm));
	TestTrue(TEXT("Some blows miss or are guarded"), Landed > 0 && Landed < 400);
	TestTrue(TEXT("Sword blows cut bare skin"), BareTrunkCuts > 0);
	TestTrue(TEXT("Iron keeps most cuts out"), IronTrunk > 0 && static_cast<float>(IronTrunkCuts) / IronTrunk < 0.5f * static_cast<float>(BareTrunkCuts) / FMath::Max(BareTrunk, 1));

	// A person cut down to little health or blood wants to run.
	FAedirOffscreenRecord Hurt = Bare;
	Hurt.MaxHealth = 100.f;
	Hurt.Health = 100.f;
	Hurt.Blood = 100.f;
	TestFalse(TEXT("Whole, it stands"), AedirOffscreen::WantsToFlee(Hurt, Settings));
	Hurt.Blood = Settings.FleeBloodShare * 100.f - 5.f;
	TestTrue(TEXT("Bled out past the share, it runs"), AedirOffscreen::WantsToFlee(Hurt, Settings));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirOffscreenPackTest, "Aedir.Offscreen.SavePack", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirOffscreenPackTest::RunTest(const FString& Parameters)
{
	FAedirOffscreenSave Save;
	for (int32 Index = 0; Index < 1000; ++Index)
	{
		FAedirBloodTrace& Drop = Save.Blood.AddDefaulted_GetRef();
		Drop.Location = FVector(Index * 37.5, -Index * 12.25, 80.5);
		Drop.Way = FVector2f(0.6f, 0.8f);
		Drop.Ml = 0.05f * Index;
		Drop.Drops = Index % 7;
		Drop.SpreadCm = 12.f;
		Drop.bPool = Index % 5 == 0;
		Drop.Clock = 100000.0 + Index;
		Drop.RainAt = 30.0 + Index;
		FAedirFootprintTrace& Print = Save.Footprints.AddDefaulted_GetRef();
		Print.Location = FVector(Index * 70.0, 9.0, 80.0);
		Print.Yaw = 270.5f;
		Print.FootCm = 27.f;
		Print.bLeft = Index % 2 == 0;
		Print.bShod = Index % 3 == 0;
		Print.Gait = EAedirGaitKind::Limp;
		Print.Strength = 0.5f;
		Print.Depth = 1.2f;
		Print.Bloody = 0.6f;
		Print.Clock = 100000.0 + Index * 0.5;
		Print.SnowAt = 4.0;
	}
	Save.Pack();
	const int32 Bytes = Save.PackedBlood.Num() + Save.PackedFootprints.Num();
	AddInfo(FString::Printf(TEXT("2000 traces packed into %d bytes"), Bytes));
	TestTrue(TEXT("Packed small (under 40 bytes a trace)"), Bytes < 2000 * 40);
	FAedirOffscreenSave Read;
	Read.PackedBlood = Save.PackedBlood;
	Read.PackedFootprints = Save.PackedFootprints;
	Read.Unpack();
	TestEqual(TEXT("Every drop back"), Read.Blood.Num(), Save.Blood.Num());
	TestEqual(TEXT("Every print back"), Read.Footprints.Num(), Save.Footprints.Num());
	bool bSame = Read.Blood.Num() == Save.Blood.Num() && Read.Footprints.Num() == Save.Footprints.Num();
	for (int32 Index = 0; bSame && Index < Save.Blood.Num(); ++Index)
	{
		const FAedirBloodTrace& A = Save.Blood[Index];
		const FAedirBloodTrace& B = Read.Blood[Index];
		bSame &= A.Location.Equals(B.Location, 0.1) && FMath::IsNearlyEqual(A.Ml, B.Ml) && A.Drops == B.Drops && A.bPool == B.bPool && FMath::IsNearlyEqual(A.Clock, B.Clock, 0.05) && FMath::IsNearlyEqual(A.RainAt, B.RainAt, 0.01);
		const FAedirFootprintTrace& P = Save.Footprints[Index];
		const FAedirFootprintTrace& Q = Read.Footprints[Index];
		bSame &= P.Location.Equals(Q.Location, 0.1) && FMath::IsNearlyEqual(P.Yaw, Q.Yaw, 0.05f) && P.bLeft == Q.bLeft && P.bShod == Q.bShod && P.Gait == Q.Gait
			&& FMath::IsNearlyEqual(P.Depth, Q.Depth, 0.01f) && FMath::IsNearlyEqual(P.Bloody, Q.Bloody, 0.01f) && FMath::IsNearlyEqual(P.Clock, Q.Clock, 0.05) && FMath::IsNearlyEqual(P.SnowAt, Q.SnowAt, 0.01);
	}
	TestTrue(TEXT("The same traces back"), bSame);
	return true;
}

#endif

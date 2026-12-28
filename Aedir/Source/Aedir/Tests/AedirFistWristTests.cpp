#include "Misc/AutomationTest.h"
#include "Fists/AedirFistArms.h"

#if WITH_DEV_AUTOMATION_TESTS

// One hand on a blade, the wrist ends at both sides as it stands in guard: at the full other side after one dip down on the way, at the full own side
// neither bent down nor tipped up (user rule, 2026-12-27).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAedirFistWristAtAimEndsTest, "Aedir.Fists.WristAtAimEnds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FAedirFistWristAtAimEndsTest::RunTest(const FString& Parameters)
{
	const UAedirFistArms* Arms = GetDefault<UAedirFistArms>();
	TestTrue(TEXT("The end lift at the full other side leaves the wrist as in guard"), FMath::Abs(Arms->BladeCrossEndWristUpDegrees) <= 2.f);
	const FVector Dip = Arms->BladeCrossWristDownStartPeakEnd;
	TestTrue(TEXT("On the way across the wrist dips down"), Arms->BladeCrossWristDownDegrees > 0.f);
	TestTrue(TEXT("The dip peaks between where it starts and where it ends"), Dip.X < Dip.Y && Dip.Y < Dip.Z);
	TestTrue(TEXT("The dip is over by the end of the way across"), Dip.Z <= 1.f);
	const FVector2D EndAim = Arms->BladeOneHandEndWristNeutralAimMinMax;
	TestTrue(TEXT("At the full right the wrist is back as in guard"), UAedirFistArms::GetEndWristNeutralShare(1.f, EndAim) >= 0.999f);
	TestTrue(TEXT("At the full left the wrist is back as in guard"), UAedirFistArms::GetEndWristNeutralShare(-1.f, EndAim) >= 0.999f);
	TestTrue(TEXT("The dip across is past its peak before the wrist is eased back"), EndAim.X >= Dip.Y);
	TestTrue(TEXT("The easing back takes a stretch of the way, not a step"), EndAim.Y - EndAim.X >= 0.1f);
	float Back = 0.f;
	for (int32 Step = 50; Step <= 100; ++Step)
	{
		const float Now = UAedirFistArms::GetEndWristNeutralShare(-Step / 100.f, EndAim);
		const float Rise = Now - Back;
		if (!TestTrue(FString::Printf(TEXT("Going on out the wrist comes back evenly, never with a jump (at %d%%)"), Step), Rise >= -0.001f && Rise <= 0.12f))
		{
			break;
		}
		Back = Now;
	}
	return true;
}

#endif

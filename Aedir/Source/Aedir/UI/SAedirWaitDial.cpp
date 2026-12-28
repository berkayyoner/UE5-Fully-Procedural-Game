#include "UI/SAedirWaitDial.h"

#include "Audio/AedirUISoundSubsystem.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Aedir.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Layout/Geometry.h"
#include "Math/RandomStream.h"
#include "UI/AedirUIStyle.h"
#include "UI/AedirWaitSettings.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSettings.h"

namespace
{
	// The dial is drawn for a radius of 300; every size below is for that and scales with it.
	constexpr float WaitDesignRadius = 300.f;
	constexpr int32 WaitRingSegments = 192;
	constexpr int32 WaitScallops = 96;
	constexpr int32 WaitBodySearchSteps = 480;
	constexpr float WaitSkipBlendSpeed = 1.8f;
	// Sun clear light and disc, only to work out where the bodies stand for the dial.
	constexpr float WaitSunRadiusDegrees = 0.27f;
	constexpr float WaitSunClearLux = 100000.f;

	// Light falls on the brass from the top left.
	const FVector2f WaitLight = FVector2f(-0.6f, -0.8f);

	FLinearColor WaitColor(uint8 R, uint8 G, uint8 B, float Alpha = 1.f)
	{
		return AedirUIStyle::WithAlpha(FLinearColor(FColor(R, G, B)), Alpha);
	}

	// Polished brass from its darkest hollow (0) to a bright highlight (1).
	FLinearColor WaitBrass(float Shade, float Alpha = 1.f)
	{
		const FLinearColor Deep = WaitColor(46, 30, 12);
		const FLinearColor Dark = WaitColor(104, 72, 30);
		const FLinearColor Mid = WaitColor(170, 128, 58);
		const FLinearColor Light = WaitColor(226, 190, 112);
		const FLinearColor High = WaitColor(255, 238, 186);
		const float T = FMath::Clamp(Shade, 0.f, 1.f) * 4.f;
		const FLinearColor Stops[] = { Deep, Dark, Mid, Light, High };
		const int32 Index = FMath::Min(static_cast<int32>(T), 3);
		return AedirUIStyle::WithAlpha(FMath::Lerp(Stops[Index], Stops[Index + 1], T - Index), Alpha);
	}

	// A point Radius from the middle at an angle clockwise from the top.
	FVector2f WaitPolar(const FVector2f& Center, float Radius, float Angle)
	{
		return Center + FVector2f(FMath::Sin(Angle), -FMath::Cos(Angle)) * Radius;
	}

	// The angle on the dial of an hour of the day: noon at the top, six in the morning on the left, midnight at the bottom.
	float WaitHourAngle(double Hour)
	{
		return static_cast<float>((Hour - 12.0) / 24.0 * UE_TWO_PI);
	}

	// How much a surface facing this way round the dial (outwards at Angle, or inwards) catches the light, 0 to 1.
	float WaitLit(float Angle, bool bFacingOut)
	{
		const FVector2f Normal = FVector2f(FMath::Sin(Angle), -FMath::Cos(Angle)) * (bFacingOut ? 1.f : -1.f);
		return 0.5f + 0.5f * FVector2f::DotProduct(Normal, WaitLight.GetSafeNormal());
	}

	void WaitDisc(FAedirUIMesh& Mesh, const FVector2f& Center, float Radius, const FLinearColor& Color, int32 Segments = 48)
	{
		TArray<FVector2f, TInlineAllocator<96>> Points;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			Points.Add(WaitPolar(Center, Radius, UE_TWO_PI * Index / Segments));
		}
		Mesh.AddConvex(Points, Color);
	}

	// A disc lighter in the middle than at its rim.
	void WaitDome(FAedirUIMesh& Mesh, const FVector2f& Center, float Radius, const FLinearColor& Rim, const FLinearColor& Middle, const FVector2f& HighlightOffset, int32 Segments = 40)
	{
		const FVector2f Peak = Center + HighlightOffset * Radius;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const FVector2f A = WaitPolar(Center, Radius, UE_TWO_PI * Index / Segments);
			const FVector2f B = WaitPolar(Center, Radius, UE_TWO_PI * (Index + 1) / Segments);
			Mesh.AddQuad(Peak, A, B, Peak, Middle, Rim, Rim, Middle);
			Mesh.AddSoftEdge(A, B, Rim, Rim);
		}
	}

	// A ring from Inner to Outer, each edge coloured by its angle; soft at the edges asked for.
	void WaitRing(FAedirUIMesh& Mesh, const FVector2f& Center, float Inner, float Outer, TFunctionRef<FLinearColor(float Angle, bool bOuter)> ColorAt, bool bSoftOuter, bool bSoftInner, int32 Segments = WaitRingSegments)
	{
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const float AngleA = UE_TWO_PI * Index / Segments;
			const float AngleB = UE_TWO_PI * (Index + 1) / Segments;
			const FLinearColor InA = ColorAt(AngleA, false);
			const FLinearColor InB = ColorAt(AngleB, false);
			const FLinearColor OutA = ColorAt(AngleA, true);
			const FLinearColor OutB = ColorAt(AngleB, true);
			const FVector2f IA = WaitPolar(Center, Inner, AngleA);
			const FVector2f IB = WaitPolar(Center, Inner, AngleB);
			const FVector2f OA = WaitPolar(Center, Outer, AngleA);
			const FVector2f OB = WaitPolar(Center, Outer, AngleB);
			Mesh.AddQuad(IA, OA, OB, IB, InA, OutA, OutB, InB);
			if (bSoftOuter)
			{
				Mesh.AddSoftEdge(OA, OB, OutA, OutB);
			}
			if (bSoftInner)
			{
				Mesh.AddSoftEdge(IB, IA, InB, InA);
			}
		}
	}

	// Part of a ring between two angles (clockwise from Start), in one colour.
	void WaitArc(FAedirUIMesh& Mesh, const FVector2f& Center, float Inner, float Outer, float Start, float Sweep, const FLinearColor& Color)
	{
		const int32 Segments = FMath::Max(2, FMath::CeilToInt(FMath::Abs(Sweep) / UE_TWO_PI * WaitRingSegments));
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const float AngleA = Start + Sweep * Index / Segments;
			const float AngleB = Start + Sweep * (Index + 1) / Segments;
			Mesh.AddQuad(WaitPolar(Center, Inner, AngleA), WaitPolar(Center, Outer, AngleA), WaitPolar(Center, Outer, AngleB), WaitPolar(Center, Inner, AngleB), Color, Color, Color, Color);
		}
	}

	// A blade from Root to Tip, split along its length so one half is lit and the other in shade.
	void WaitBlade(FAedirUIMesh& Mesh, const FVector2f& Root, const FVector2f& Tip, float HalfWidth, float WidestAt, const FLinearColor& Lit, const FLinearColor& Shade)
	{
		const FVector2f Along = (Tip - Root).GetSafeNormal();
		const FVector2f Side(-Along.Y, Along.X);
		const FVector2f Widest = FMath::Lerp(Root, Tip, WidestAt);
		const bool bSideLit = FVector2f::DotProduct(Side, WaitLight) > 0.f;
		const FVector2f Left[] = { Root, Widest + Side * HalfWidth, Tip };
		const FVector2f Right[] = { Root, Tip, Widest - Side * HalfWidth };
		Mesh.AddConvex(Left, bSideLit ? Lit : Shade);
		Mesh.AddConvex(Right, bSideLit ? Shade : Lit);
	}

	// A moon at its phase: the face lit on the side towards the sun, the rest dark with a little earthshine.
	void WaitMoon(FAedirUIMesh& Mesh, const FVector2f& Center, float Radius, float LitShare, const FVector2f& TowardsSun, const FLinearColor& LitColor, const FLinearColor& DarkColor)
	{
		WaitDisc(Mesh, Center, Radius, DarkColor, 40);
		const float Lit = FMath::Clamp(LitShare, 0.f, 1.f);
		if (Lit <= 0.01f)
		{
			return;
		}
		const FVector2f X = TowardsSun.IsNearlyZero() ? FVector2f(1.f, 0.f) : TowardsSun.GetSafeNormal();
		const FVector2f Y(-X.Y, X.X);
		constexpr int32 Steps = 24;
		const float Terminator = 1.f - 2.f * Lit;
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			const float PhiA = -UE_HALF_PI + UE_PI * Index / Steps;
			const float PhiB = -UE_HALF_PI + UE_PI * (Index + 1) / Steps;
			const FVector2f LimbA = Center + (X * FMath::Cos(PhiA) + Y * FMath::Sin(PhiA)) * Radius;
			const FVector2f LimbB = Center + (X * FMath::Cos(PhiB) + Y * FMath::Sin(PhiB)) * Radius;
			const FVector2f EdgeA = Center + (X * FMath::Cos(PhiA) * Terminator + Y * FMath::Sin(PhiA)) * Radius;
			const FVector2f EdgeB = Center + (X * FMath::Cos(PhiB) * Terminator + Y * FMath::Sin(PhiB)) * Radius;
			Mesh.AddQuad(EdgeA, LimbA, LimbB, EdgeB, LitColor, LitColor, LitColor, LitColor);
		}
	}

	FString WaitRoman(int32 Number)
	{
		struct FPart
		{
			int32 Value;
			const TCHAR* Letters;
		};
		static const FPart Parts[] = { { 10, TEXT("X") }, { 9, TEXT("IX") }, { 5, TEXT("V") }, { 4, TEXT("IV") }, { 1, TEXT("I") } };
		FString Text;
		for (const FPart& Part : Parts)
		{
			while (Number >= Part.Value)
			{
				Text += Part.Letters;
				Number -= Part.Value;
			}
		}
		return Text;
	}

	FString WaitClockText(double Clock)
	{
		double Hour = FMath::Fmod(Clock, 24.0);
		Hour = Hour < 0.0 ? Hour + 24.0 : Hour;
		const int32 Minutes = FMath::RoundToInt(Hour * 60.0) % (24 * 60);
		return FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60);
	}

	double WaitHourOfDay(double Clock)
	{
		const double Hour = FMath::Fmod(Clock, 24.0);
		return Hour < 0.0 ? Hour + 24.0 : Hour;
	}

	const UAedirWaitSettings& WaitSettings()
	{
		return *GetDefault<UAedirWaitSettings>();
	}

	// What the hand does to the dial, logged with aedir.WaitLog.
	bool WaitInputLog()
	{
		static IConsoleVariable* Log = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.WaitLog"));
		return Log && Log->GetInt() != 0;
	}
}

void SAedirWaitDial::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	ConfirmDelegate = InArgs._OnConfirm;
	CancelDelegate = InArgs._OnCancel;
	SetWaitHours(WaitSettings().StartWaitHours);
	ShownWaitHours = WaitHours;
}

void SAedirWaitDial::SetWaitHours(float Hours)
{
	const UAedirWaitSettings& Settings = WaitSettings();
	const float Low = FMath::Min(Settings.WaitHoursMinMax.X, Settings.WaitHoursMinMax.Y);
	const float High = FMath::Max(Settings.WaitHoursMinMax.X, Settings.WaitHoursMinMax.Y);
	const float Step = FMath::Max(Settings.HourStep, 0.05f);
	// Hunger or thirst would run out past this many hours: the dial goes no further, snapped down onto its step.
	const float NeedsHigh = FMath::Max(FMath::FloorToFloat(GetNeedsLimitHours() / Step) * Step, Low);
	const float Most = FMath::Min(High, NeedsHigh);
	RawWaitHours = FMath::Clamp(Hours, Low, Most);
	const float Snapped = FMath::Clamp(FMath::RoundToFloat(RawWaitHours / Step) * Step, Low, Most);
	if (Snapped != WaitHours)
	{
		UAedirUISoundSubsystem::Play(nullptr, EAedirUISound::MenuPrevNext);
	}
	WaitHours = Snapped;
}

bool SAedirWaitDial::GetNeedsAfter(float Hours, float& OutHungerNow, float& OutThirstNow, float& OutHunger, float& OutThirst) const
{
	UWorld* InWorld = World.Get();
	const APlayerController* Controller = InWorld ? InWorld->GetFirstPlayerController() : nullptr;
	const AAedirCreature* Pawn = Controller ? Cast<AAedirCreature>(Controller->GetPawn()) : nullptr;
	const UAedirStatsComponent* Stats = Pawn ? Pawn->Stats.Get() : nullptr;
	if (!Stats || Stats->IsDead())
	{
		return false;
	}
	// Waiting, the body lies still: it loses them at the resting rate, slower still when the wait is set to slow them.
	const UAedirWaitSettings& Settings = WaitSettings();
	float HungerLoss = 0.f;
	float ThirstLoss = 0.f;
	UAedirStatsComponent::GetRestNeedLossPerSecond(HungerLoss, ThirstLoss);
	const float Share = Settings.bSlowNeedsWhileWaiting ? FMath::Clamp(Settings.WaitNeedsRateShare, 0.f, 1.f) : 1.f;
	const float Seconds = FMath::Max(Hours, 0.f) * static_cast<float>(AAedirWeatherManager::GetDayRealSeconds()) / 24.f;
	OutHungerNow = Stats->GetHunger();
	OutThirstNow = Stats->GetThirst();
	OutHunger = FMath::Max(OutHungerNow - HungerLoss * Share * Seconds, 0.f);
	OutThirst = FMath::Max(OutThirstNow - ThirstLoss * Share * Seconds, 0.f);
	return true;
}

float SAedirWaitDial::GetNeedsLimitHours() const
{
	float HungerNow = 0.f;
	float ThirstNow = 0.f;
	float Hunger = 0.f;
	float Thirst = 0.f;
	if (!GetNeedsAfter(1.f, HungerNow, ThirstNow, Hunger, Thirst))
	{
		return 1.0e6f;
	}
	// The loss over one hour is even, so each runs down to the floor in a straight line.
	const float Floor = WaitSettings().WaitNeedsFloor;
	const auto HoursTo = [Floor](float Now, float PerHour) { return PerHour > KINDA_SMALL_NUMBER ? FMath::Max(Now - Floor, 0.f) / PerHour : 1.0e6f; };
	return FMath::Min(HoursTo(HungerNow, HungerNow - Hunger), HoursTo(ThirstNow, ThirstNow - Thirst));
}

void SAedirWaitDial::BeginSkipping(double InStartClock)
{
	bSkipping = true;
	bDragging = false;
	StartClock = InStartClock;
	ShownWaitHours = WaitHours;
}

double SAedirWaitDial::GetNowClock() const
{
	return AAedirWeatherManager::GetDayClock(World.Get());
}

double SAedirWaitDial::GetTargetClock() const
{
	return bSkipping ? StartClock + WaitHours : GetNowClock() + ShownWaitHours;
}

void SAedirWaitDial::GetLayout(const FVector2f& Size, FVector2f& OutCenter, float& OutRadius) const
{
	const UAedirWaitSettings& Settings = WaitSettings();
	const float Blend = FMath::SmoothStep(0.f, 1.f, SkipBlend);
	const float Radius = Settings.DialRadius * FMath::Lerp(1.f, Settings.SkippingDialScale, Blend);
	// While choosing it stands a little above the middle with the words under it; while the hours run it sinks to the bottom
	// of the screen so the sky above is seen.
	const FVector2f Choosing(Size.X * 0.5f, Size.Y * 0.5f - Settings.DialRadius * 0.1f);
	const FVector2f Skipping(Size.X * 0.5f, Size.Y - Radius - Settings.DialRadius * 0.34f);
	OutCenter = FMath::Lerp(Choosing, Skipping, Blend);
	OutRadius = Radius;
}

float SAedirWaitDial::AngleAt(const FVector2f& Local, const FVector2f& Size) const
{
	FVector2f Center;
	float Radius = 0.f;
	GetLayout(Size, Center, Radius);
	const FVector2f Offset = Local - Center;
	return FMath::Atan2(Offset.X, -Offset.Y);
}

void SAedirWaitDial::StepWait(float Steps)
{
	if (bSkipping)
	{
		return;
	}
	const float Step = FMath::Max(WaitSettings().HourStep, 0.05f);
	SetWaitHours(WaitHours + Steps * Step);
}

void SAedirWaitDial::Confirm()
{
	if (!bSkipping)
	{
		ConfirmDelegate.ExecuteIfBound(WaitHours);
	}
}

void SAedirWaitDial::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SLeafWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	const float Follow = FMath::Clamp(InDeltaTime * WaitSettings().PointerFollowSpeed, 0.f, 1.f);
	ShownWaitHours = FMath::Lerp(ShownWaitHours, WaitHours, Follow);
	if (FMath::Abs(ShownWaitHours - WaitHours) < 0.002f)
	{
		ShownWaitHours = WaitHours;
	}
	SkipBlend = FMath::FInterpConstantTo(SkipBlend, bSkipping ? 1.f : 0.f, InDeltaTime, WaitSkipBlendSpeed);
}

void SAedirWaitDial::RefreshSky(double TargetClock) const
{
	if (FMath::Abs(TargetClock - SkyClock) < 1.0e-4)
	{
		return;
	}
	SkyClock = TargetClock;
	Sky = AedirSky::Compute(TargetClock, 0.f, WaitSunRadiusDegrees, WaitSunClearLux, AAedirWeatherManager::GetDayRealSeconds(), *GetDefault<UAedirWeatherSettings>());

	// Each body is put on the ring at the hour of the sun's course that points nearest to it.
	const FVector Directions[3] = { Sky.SunDirection, Sky.Moons[0].Direction, Sky.Moons[1].Direction };
	for (int32 Body = 0; Body < 3; ++Body)
	{
		float BestHour = 0.f;
		double BestDot = -2.0;
		for (int32 Step = 0; Step < WaitBodySearchSteps; ++Step)
		{
			const double Hour = 24.0 * Step / WaitBodySearchSteps;
			const double Dot = FVector::DotProduct(AedirSky::CourseDirection(Hour, 0.f), Directions[Body]);
			if (Dot > BestDot)
			{
				BestDot = Dot;
				BestHour = static_cast<float>(Hour);
			}
		}
		BodyHours[Body] = BestHour;
	}
}

void SAedirWaitDial::PaintDial(FAedirUIMesh& Under, FAedirUIMesh& Over, const FVector2f& C, float R, double NowClock, double TargetClock) const
{
	using namespace AedirUIStyle;
	const float U = R / WaitDesignRadius;

	// Rim, hour band, rope bead and the sky plate, from the outside in.
	const float RimOuter = R;
	const float RimFlat = R - 6.f * U;
	const float RimInner = R - 11.f * U;
	const float BandOuter = R - 14.f * U;
	const float BandInner = R - 58.f * U;
	const float BeadInner = R - 66.f * U;
	const float Plate = BeadInner;
	const float Track = Plate * 0.7f;

	const float NowAngle = WaitHourAngle(WaitHourOfDay(NowClock));
	const float TargetAngle = WaitHourAngle(WaitHourOfDay(TargetClock));
	const float Waited = static_cast<float>(FMath::Clamp(TargetClock - NowClock, 0.0, 24.0));

	// The shadow the wheel throws on what is behind it.
	AddGlow(Under, C + FVector2f(0.f, 10.f * U), FVector2f(R * 1.32f, R * 1.32f), FLinearColor(0.f, 0.f, 0.f, 0.62f));

	// The hanger at the top, as an astrolabe's throne: a ring above a pointed arch of brass.
	{
		const FVector2f Top = C + FVector2f(0.f, -R);
		const FVector2f RingCenter = Top + FVector2f(0.f, -46.f * U);
		WaitRing(Under, RingCenter, 8.f * U, 16.f * U, [](float Angle, bool bOuter) { return WaitBrass(0.2f + 0.7f * WaitLit(Angle, bOuter)); }, true, true, 48);
		const FVector2f ArchLeft[] = { Top + FVector2f(-38.f, 10.f) * U, Top + FVector2f(-30.f, -12.f) * U, Top + FVector2f(-14.f, -26.f) * U, Top + FVector2f(0.f, -32.f) * U, Top + FVector2f(0.f, 10.f) * U };
		const FVector2f ArchRight[] = { Top + FVector2f(0.f, -32.f) * U, Top + FVector2f(14.f, -26.f) * U, Top + FVector2f(30.f, -12.f) * U, Top + FVector2f(38.f, 10.f) * U, Top + FVector2f(0.f, 10.f) * U };
		Under.AddConvex(ArchLeft, WaitBrass(0.72f));
		Under.AddConvex(ArchRight, WaitBrass(0.42f));
		// A pierced trefoil in the arch, and the knob the ring hangs from.
		for (const FVector2f& Leaf : { FVector2f(-8.f, -10.f), FVector2f(8.f, -10.f), FVector2f(0.f, -20.f) })
		{
			WaitDisc(Under, Top + Leaf * U, 5.5f * U, WaitBrass(0.08f), 20);
		}
		WaitDome(Under, Top + FVector2f(0.f, -34.f) * U, 5.f * U, WaitBrass(0.3f), WaitBrass(0.95f), FVector2f(-0.35f, -0.35f), 20);
	}

	// A scalloped edge round the whole wheel, each lobe lit from the top left.
	const float LobeHalf = UE_PI / WaitScallops;
	for (int32 Lobe = 0; Lobe < WaitScallops; ++Lobe)
	{
		const float Middle = UE_TWO_PI * (Lobe + 0.5f) / WaitScallops;
		TArray<FVector2f, TInlineAllocator<12>> Points;
		constexpr int32 LobeSteps = 8;
		for (int32 Step = 0; Step <= LobeSteps; ++Step)
		{
			const float T = static_cast<float>(Step) / LobeSteps;
			const float Angle = Middle - LobeHalf + 2.f * LobeHalf * T;
			Points.Add(WaitPolar(C, RimOuter - 1.f * U + 6.5f * U * FMath::Sin(UE_PI * T), Angle));
		}
		Points.Add(WaitPolar(C, RimOuter - 3.f * U, Middle + LobeHalf));
		Points.Add(WaitPolar(C, RimOuter - 3.f * U, Middle - LobeHalf));
		Under.AddConvex(Points, WaitBrass(0.18f + 0.6f * WaitLit(Middle, true)));
	}

	// The rim: an outer bevel catching the light, a flat polished top, and an inner bevel falling to the hour band.
	WaitRing(Under, C, RimFlat, RimOuter, [](float Angle, bool bOuter) { return WaitBrass(bOuter ? 0.25f + 0.6f * WaitLit(Angle, true) : 0.45f + 0.5f * WaitLit(Angle, true)); }, false, false);
	WaitRing(Under, C, RimInner, RimFlat, [](float Angle, bool bOuter) { return WaitBrass(bOuter ? 0.6f + 0.3f * WaitLit(Angle, true) : 0.5f + 0.3f * WaitLit(Angle, true)); }, false, false);
	WaitRing(Under, C, BandOuter, RimInner, [](float Angle, bool bOuter) { return WaitBrass(bOuter ? 0.3f + 0.5f * WaitLit(Angle, false) : 0.1f + 0.3f * WaitLit(Angle, false)); }, false, false);

	// The hour band, an aged brass a little darker towards its inner edge, warmer across the hours of day.
	WaitRing(Under, C, BandInner, BandOuter, [](float Angle, bool bOuter)
	{
		const float Day = FMath::Clamp(FMath::Cos(Angle) * 1.6f + 0.2f, 0.f, 1.f);
		const FLinearColor Base = FMath::Lerp(WaitColor(96, 74, 40), WaitColor(140, 106, 52), Day);
		return bOuter ? Base : FLinearColor(Base.R * 0.78f, Base.G * 0.78f, Base.B * 0.78f, 1.f);
	}, false, false);

	// The hours from now to the chosen one shine on the band.
	if (Waited > 0.01f)
	{
		WaitArc(Under, C, BandInner, BandOuter, NowAngle, Waited / 24.f * UE_TWO_PI, WaitColor(255, 222, 140, 0.26f));
	}

	// Hour ticks across the band's outer edge, quarter ticks between them; a fine engraved line on both edges.
	for (int32 Quarter = 0; Quarter < 96; ++Quarter)
	{
		const float Angle = UE_TWO_PI * Quarter / 96.f;
		const bool bHour = Quarter % 4 == 0;
		const float Length = (bHour ? 9.f : 4.f) * U;
		Under.AddLine(WaitPolar(C, BandOuter, Angle), WaitPolar(C, BandOuter - Length, Angle), (bHour ? 1.6f : 1.f) * U, WaitColor(30, 20, 8, 0.85f), WaitColor(30, 20, 8, 0.85f));
		if (bHour)
		{
			Under.AddLine(WaitPolar(C, BandInner + 6.f * U, Angle), WaitPolar(C, BandInner, Angle), 1.2f * U, WaitColor(30, 20, 8, 0.7f), WaitColor(30, 20, 8, 0.7f));
		}
	}
	WaitRing(Under, C, BandOuter - 1.2f * U, BandOuter, [](float, bool) { return WaitColor(30, 20, 8, 0.8f); }, false, false, 128);

	// Between each pair of hours a little four-petalled flower punched into the band.
	for (int32 Hour = 0; Hour < 24; ++Hour)
	{
		const float Angle = UE_TWO_PI * (Hour + 0.5f) / 24.f;
		AddDiamond(Under, WaitPolar(C, (BandOuter + BandInner) * 0.5f + 2.f * U, Angle), 2.2f * U, 2.2f * U, WaitColor(40, 26, 10, 0.75f));
	}

	// The rope bead round the plate: short slanted strands, lit and dark by turns.
	WaitRing(Under, C, BeadInner, BandInner, [](float Angle, bool bOuter) { return WaitBrass(0.15f + 0.35f * WaitLit(Angle, !bOuter)); }, false, false);
	constexpr int32 Strands = 120;
	for (int32 Strand = 0; Strand < Strands; ++Strand)
	{
		const float Angle = UE_TWO_PI * Strand / Strands;
		const float Slant = UE_TWO_PI / Strands * 0.9f;
		Under.AddLine(WaitPolar(C, BeadInner + 1.f * U, Angle), WaitPolar(C, BandInner - 1.f * U, Angle + Slant), 2.f * U, WaitBrass(0.55f + 0.4f * WaitLit(Angle, true)), WaitBrass(0.3f + 0.4f * WaitLit(Angle, true)));
	}

	// The sky plate. Above the horizon, the sky as it will be at the chosen hour on lapis; below, the dark earth.
	const double TargetHour = WaitHourOfDay(TargetClock);
	const float Elevation = AedirSky::CourseElevation(TargetHour);
	const float Day = FMath::SmoothStep(-8.f, 10.f, Elevation) * (1.f - 0.85f * Sky.EclipseDusk);
	const float Dusk = FMath::Exp(-FMath::Square(Elevation / 8.f)) * (1.f - Sky.EclipseDusk);
	const FLinearColor SkyTop = FMath::Lerp(WaitColor(8, 11, 30), WaitColor(30, 62, 138), Day);
	FLinearColor SkyLow = FMath::Lerp(WaitColor(16, 20, 44), WaitColor(96, 136, 190), Day) * (1.f - 0.45f * Dusk) + WaitColor(214, 112, 46) * (0.75f * Dusk);
	SkyLow.A = 1.f;
	const FLinearColor EarthHigh = WaitColor(40, 30, 19);
	const FLinearColor EarthLow = WaitColor(18, 13, 8);
	// The horizon chord, where the sun's course crosses it (sunrise on the left).
	float RiseHour = 6.f;
	{
		float Low = 0.f;
		float High = 12.f;
		for (int32 Step = 0; Step < 24; ++Step)
		{
			const float Middle = 0.5f * (Low + High);
			(AedirSky::CourseElevation(Middle) < 0.f ? Low : High) = Middle;
		}
		RiseHour = 0.5f * (Low + High);
	}
	const float HorizonY = -Track * FMath::Cos(WaitHourAngle(RiseHour)) * (Plate / Track);
	constexpr int32 Strips = 64;
	for (int32 Strip = 0; Strip < Strips; ++Strip)
	{
		const float YA = -Plate + 2.f * Plate * Strip / Strips;
		const float YB = -Plate + 2.f * Plate * (Strip + 1) / Strips;
		const auto HalfWidth = [Plate](float Y) { return FMath::Sqrt(FMath::Max(Plate * Plate - Y * Y, 0.f)); };
		const auto ColorAt = [&](float Y)
		{
			if (Y <= HorizonY)
			{
				return FMath::Lerp(SkyTop, SkyLow, FMath::Clamp((Y + Plate) / FMath::Max(HorizonY + Plate, 1.f), 0.f, 1.f));
			}
			return FMath::Lerp(EarthHigh, EarthLow, FMath::Clamp((Y - HorizonY) / FMath::Max(Plate - HorizonY, 1.f), 0.f, 1.f));
		};
		// A strip that holds the horizon is cut at it, so the line between sky and earth is sharp.
		TArray<float, TInlineAllocator<3>> Cuts = { YA };
		if (HorizonY > YA && HorizonY < YB)
		{
			Cuts.Add(HorizonY);
		}
		Cuts.Add(YB);
		for (int32 Cut = 0; Cut + 1 < Cuts.Num(); ++Cut)
		{
			const float Y0 = Cuts[Cut];
			const float Y1 = Cuts[Cut + 1];
			const bool bSky = 0.5f * (Y0 + Y1) <= HorizonY;
			const FLinearColor Color0 = ColorAt(bSky ? FMath::Min(Y0, HorizonY) : FMath::Max(Y0, HorizonY + 0.01f));
			const FLinearColor Color1 = ColorAt(bSky ? FMath::Min(Y1, HorizonY) : FMath::Max(Y1, HorizonY + 0.01f));
			const float W0 = HalfWidth(Y0);
			const float W1 = HalfWidth(Y1);
			Under.AddQuad(C + FVector2f(-W0, Y0), C + FVector2f(W0, Y0), C + FVector2f(W1, Y1), C + FVector2f(-W1, Y1), Color0, Color0, Color1, Color1);
		}
	}

	// Gilded stars on the lapis, brighter by night, turning with the sky.
	{
		FRandomStream Stars(4117);
		const float Turn = WaitHourAngle(TargetHour);
		const float Night = 1.f - Day;
		for (int32 Star = 0; Star < 64; ++Star)
		{
			const float Distance = Plate * FMath::Sqrt(Stars.FRandRange(0.04f, 0.9f));
			const float Angle = Stars.FRandRange(0.f, UE_TWO_PI) + Turn;
			const float Size = Stars.FRandRange(1.4f, 3.4f) * U;
			const FVector2f Point = WaitPolar(C, Distance, Angle);
			if (Point.Y - C.Y > HorizonY - Size * 2.f)
			{
				continue;
			}
			const FLinearColor Gold = WaitColor(236, 198, 110, 0.35f + 0.6f * Night);
			AddDiamond(Under, Point, Size * 0.55f, Size * 1.6f, Gold);
			AddDiamond(Under, Point, Size * 1.6f, Size * 0.55f, Gold);
		}
	}

	// Engraved lines of the plate: the hour lines, the circle the bodies ride on, the horizon.
	for (int32 Hour = 0; Hour < 24; ++Hour)
	{
		const float Angle = UE_TWO_PI * Hour / 24.f;
		Under.AddLine(WaitPolar(C, Plate * 0.22f, Angle), WaitPolar(C, Plate - 2.f * U, Angle), 0.8f * U, WaitColor(226, 190, 112, 0.0f), WaitColor(226, 190, 112, 0.22f));
	}
	WaitRing(Under, C, Track - 0.7f * U, Track + 0.7f * U, [](float, bool) { return WaitColor(226, 190, 112, 0.45f); }, true, true, 160);
	WaitRing(Under, C, Plate * 0.22f - 0.6f * U, Plate * 0.22f + 0.6f * U, [](float, bool) { return WaitColor(226, 190, 112, 0.3f); }, true, true, 96);
	{
		const float HalfChord = FMath::Sqrt(FMath::Max(Plate * Plate - HorizonY * HorizonY, 0.f));
		Under.AddLine(C + FVector2f(-HalfChord, HorizonY), C + FVector2f(HalfChord, HorizonY), 1.6f * U, WaitBrass(0.8f), WaitBrass(0.8f));
		// Hills along the horizon, and a walled town with its church on them, cut in the dark of the earth's edge.
		const auto Hill = [&](float X) { return HorizonY - (4.f + 3.5f * FMath::Sin(X / Plate * 9.f + 0.6f) + 2.f * FMath::Sin(X / Plate * 23.f)) * U; };
		constexpr int32 HillSteps = 60;
		for (int32 Step = 0; Step < HillSteps; ++Step)
		{
			const float XA = -HalfChord + 2.f * HalfChord * Step / HillSteps;
			const float XB = -HalfChord + 2.f * HalfChord * (Step + 1) / HillSteps;
			const FVector2f Points[] = { C + FVector2f(XA, Hill(XA)), C + FVector2f(XB, Hill(XB)), C + FVector2f(XB, HorizonY), C + FVector2f(XA, HorizonY) };
			Under.AddQuad(Points[0], Points[1], Points[2], Points[3], EarthHigh, EarthHigh, EarthHigh, EarthHigh);
		}
		const FLinearColor Town = WaitColor(28, 20, 12);
		const float TownX = -Plate * 0.38f;
		const float Base = HorizonY - 3.f * U;
		Under.AddRect(C + FVector2f(TownX - 26.f * U, Base - 7.f * U), C + FVector2f(TownX + 30.f * U, Base + 1.f * U), Town);
		for (const FVector2f& Tower : { FVector2f(-24.f, 15.f), FVector2f(-6.f, 11.f), FVector2f(26.f, 13.f) })
		{
			const float X = TownX + Tower.X * U;
			Under.AddRect(C + FVector2f(X - 3.5f * U, Base - Tower.Y * U), C + FVector2f(X + 3.5f * U, Base), Town);
			for (int32 Merlon = -1; Merlon <= 1; Merlon += 2)
			{
				Under.AddRect(C + FVector2f(X + (Merlon * 2.5f - 1.f) * U, Base - (Tower.Y + 2.f) * U), C + FVector2f(X + (Merlon * 2.5f + 1.f) * U, Base - Tower.Y * U), Town);
			}
		}
		const float Church = TownX + 10.f * U;
		Under.AddRect(C + FVector2f(Church - 3.f * U, Base - 16.f * U), C + FVector2f(Church + 3.f * U, Base), Town);
		const FVector2f Spire[] = { C + FVector2f(Church - 3.5f * U, Base - 16.f * U), C + FVector2f(Church, Base - 28.f * U), C + FVector2f(Church + 3.5f * U, Base - 16.f * U) };
		Under.AddConvex(Spire, Town);
	}

	// The noon eclipse, marked for every day at the top of the plate: the black disc of the day moon in a crown of light.
	{
		const FVector2f Mark = WaitPolar(C, Plate - 17.f * U, 0.f);
		const bool bInWait = FMath::FloorToDouble((TargetClock - 12.0) / 24.0) > FMath::FloorToDouble((NowClock - 12.0) / 24.0);
		if (bInWait)
		{
			AddGlow(Under, Mark, FVector2f(22.f, 22.f) * U, WaitColor(255, 226, 160, 0.35f));
		}
		for (int32 Ray = 0; Ray < 16; ++Ray)
		{
			const float Angle = UE_TWO_PI * Ray / 16.f;
			const float Length = (Ray % 2 == 0 ? 11.f : 8.5f) * U;
			Under.AddLine(WaitPolar(Mark, 6.f * U, Angle), WaitPolar(Mark, Length, Angle), 1.1f * U, WaitColor(255, 236, 190, 0.9f), WaitColor(255, 236, 190, 0.f));
		}
		WaitDisc(Under, Mark, 6.6f * U, WaitColor(255, 240, 200), 32);
		WaitDisc(Under, Mark, 5.6f * U, WaitColor(6, 6, 8), 32);
	}

	// The bodies on their ring, each set in a little brass bezel: the night moon, the sun, and the day moon over it.
	const FVector2f SunPoint = WaitPolar(C, Track, WaitHourAngle(BodyHours[0]));
	const FVector2f DayMoonPoint = WaitPolar(C, Track, WaitHourAngle(BodyHours[1]));
	const FVector2f NightMoonPoint = WaitPolar(C, Track, WaitHourAngle(BodyHours[2]));
	const auto Bezel = [&](const FVector2f& Point, float Radius)
	{
		WaitRing(Under, Point, Radius, Radius + 3.f * U, [](float Angle, bool bOuter) { return WaitBrass(0.25f + 0.6f * WaitLit(Angle, bOuter)); }, true, true, 40);
	};
	{
		const float Radius = 18.f * U;
		AddGlow(Under, NightMoonPoint, FVector2f(Radius, Radius) * 2.6f, WaitColor(200, 214, 255, 0.16f + 0.2f * (1.f - Day)));
		WaitMoon(Under, NightMoonPoint, Radius, Sky.Moons[1].LitShare, SunPoint - NightMoonPoint, WaitColor(236, 240, 248), WaitColor(34, 38, 52));
		// Its seas, faint where the face is dark.
		const float Seas = Sky.Moons[1].LitShare;
		for (const FVector3f& Sea : { FVector3f(-0.3f, -0.25f, 0.32f), FVector3f(0.25f, -0.05f, 0.26f), FVector3f(-0.05f, 0.35f, 0.22f) })
		{
			WaitDisc(Under, NightMoonPoint + FVector2f(Sea.X, Sea.Y) * Radius, Sea.Z * Radius, WaitColor(150, 156, 172, 0.45f * Seas), 18);
		}
		Bezel(NightMoonPoint, Radius);
	}
	{
		const float Radius = 15.f * U;
		AddGlow(Under, SunPoint, FVector2f(Radius, Radius) * 3.2f, WaitColor(255, 200, 90, 0.38f * (1.f - Sky.SunCovered)));
		for (int32 Ray = 0; Ray < 16; ++Ray)
		{
			const float Angle = UE_TWO_PI * Ray / 16.f;
			const float Length = Radius * (Ray % 2 == 0 ? 1.85f : 1.45f);
			const float Half = UE_PI / 16.f * 0.62f;
			const FVector2f Points[] = { WaitPolar(SunPoint, Radius * 0.9f, Angle - Half), WaitPolar(SunPoint, Length, Angle), WaitPolar(SunPoint, Radius * 0.9f, Angle + Half) };
			Under.AddConvex(Points, WaitBrass(Ray % 2 == 0 ? 0.88f : 0.68f));
		}
		WaitDome(Under, SunPoint, Radius, WaitColor(232, 150, 44), WaitColor(255, 232, 150), FVector2f(-0.3f, -0.3f));
		Bezel(SunPoint, Radius);
	}
	{
		const float Radius = 12.f * U;
		WaitMoon(Under, DayMoonPoint, Radius, Sky.Moons[0].LitShare, SunPoint - DayMoonPoint, WaitColor(214, 204, 184), WaitColor(40, 38, 40));
		Bezel(DayMoonPoint, Radius);
	}

	// A needle from the pointer's end across the hour band to the hour it is set to.
	Under.AddLine(WaitPolar(C, BeadInner - 2.f * U, TargetAngle), WaitPolar(C, BandOuter + 1.f * U, TargetAngle), 1.6f * U, WaitBrass(0.95f), WaitBrass(0.8f));
	AddGlow(Under, WaitPolar(C, (BandOuter + BandInner) * 0.5f, TargetAngle), FVector2f(24.f, 24.f) * U, WaitColor(255, 236, 180, 0.35f));

	// The pointer, a brass blade with a pierced sight and a counterweight tail, throwing a soft shadow on the plate.
	{
		const FVector2f Shadow(3.f * U, 5.f * U);
		const FVector2f Tip = WaitPolar(C, BeadInner - 2.f * U, TargetAngle);
		const FVector2f Tail = WaitPolar(C, Plate * 0.34f, TargetAngle + UE_PI);
		const FLinearColor ShadowColor(0.f, 0.f, 0.f, 0.4f);
		WaitBlade(Over, C + Shadow, Tip + Shadow, 9.f * U, 0.18f, ShadowColor, ShadowColor);
		WaitBlade(Over, C + Shadow, Tail + Shadow, 7.f * U, 0.5f, ShadowColor, ShadowColor);
		WaitBlade(Over, C, Tip, 9.f * U, 0.18f, WaitBrass(0.85f), WaitBrass(0.38f));
		WaitBlade(Over, C, Tail, 7.f * U, 0.5f, WaitBrass(0.75f), WaitBrass(0.32f));
		const FVector2f Sight = FMath::Lerp(C, Tip, 0.55f);
		WaitRing(Over, Sight, 3.f * U, 6.5f * U, [](float Angle, bool bOuter) { return WaitBrass(0.3f + 0.6f * WaitLit(Angle, bOuter)); }, true, true, 32);
		const FVector2f TailEnd = FMath::Lerp(C, Tail, 0.96f);
		for (const float Leaf : { -0.9f, 0.f, 0.9f })
		{
			WaitDome(Over, WaitPolar(TailEnd, 5.f * U, TargetAngle + UE_PI + Leaf), 4.f * U, WaitBrass(0.3f), WaitBrass(0.9f), FVector2f(-0.3f, -0.3f), 20);
		}
	}

	// The boss in the middle: eight petals round a domed pin.
	for (int32 Petal = 0; Petal < 8; ++Petal)
	{
		const float Angle = UE_TWO_PI * Petal / 8.f + UE_PI / 8.f;
		WaitBlade(Over, C, WaitPolar(C, 21.f * U, Angle), 6.f * U, 0.55f, WaitBrass(0.8f), WaitBrass(0.35f));
	}
	WaitRing(Over, C, 9.f * U, 12.f * U, [](float Angle, bool bOuter) { return WaitBrass(0.2f + 0.6f * WaitLit(Angle, bOuter)); }, true, true, 40);
	WaitDome(Over, C, 9.f * U, WaitBrass(0.35f), WaitBrass(1.f), FVector2f(-0.35f, -0.35f), 32);

	// The mark of the present hour outside the rim, a silver point turned in, and its line across the band.
	{
		const FLinearColor Silver = WaitColor(226, 230, 236);
		const FVector2f Base = WaitPolar(C, RimOuter + 16.f * U, NowAngle);
		const FVector2f Point = WaitPolar(C, RimOuter + 3.f * U, NowAngle);
		const FVector2f Across = FVector2f(FMath::Cos(NowAngle), FMath::Sin(NowAngle)) * 6.f * U;
		const FVector2f Points[] = { Base - Across, Base + Across, Point };
		Over.AddConvex(Points, Silver);
		AddDiamond(Over, WaitPolar(C, RimOuter + 21.f * U, NowAngle), 3.f * U, 3.f * U, Silver);
		Over.AddLine(WaitPolar(C, BandOuter, NowAngle), WaitPolar(C, BandInner, NowAngle), 1.4f * U, WithAlpha(Silver, 0.9f), WithAlpha(Silver, 0.6f));
	}
}

int32 SAedirWaitDial::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace AedirUIStyle;
	if (Shown <= 0.f)
	{
		return LayerId;
	}

	const UAedirWaitSettings& Settings = WaitSettings();
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	FVector2f Center;
	float Radius = 0.f;
	GetLayout(Size, Center, Radius);
	const float U = Radius / WaitDesignRadius;
	const float Feather = 1.f / FMath::Max(AllottedGeometry.Scale, UE_KINDA_SMALL_NUMBER);
	const float Blend = FMath::SmoothStep(0.f, 1.f, SkipBlend);

	const double NowClock = GetNowClock();
	const double TargetClock = FMath::Max(GetTargetClock(), NowClock);
	RefreshSky(TargetClock);

	// The world behind is darkened while choosing, much less while the hours run so the sky is seen.
	FAedirUIMesh Veil(Feather);
	const float VeilAlpha = FMath::Lerp(Settings.ChoosingVeil, Settings.SkippingVeil, Blend);
	AddVignette(Veil, Size, VeilAlpha * 0.75f, FMath::Min(VeilAlpha * 1.35f + 0.1f, 0.96f));
	DrawMesh(OutDrawElements, LayerId, AllottedGeometry, Veil, Shown);

	FAedirUIMesh Under(Feather);
	FAedirUIMesh Over(Feather);
	PaintDial(Under, Over, Center, Radius, NowClock, TargetClock);
	const int32 DialLayer = LayerId + 1;
	DrawMesh(OutDrawElements, DialLayer, AllottedGeometry, Under, Shown);

	// The hours, engraved: dark figures with a light edge under them, the chosen hour lit.
	const int32 NumeralLayer = DialLayer + 1;
	const float NumeralRadius = Radius - 36.f * U;
	const FSlateFontInfo NumeralFont = BoldFont(FMath::Max(12.5f * U, 6.f));
	const int32 TargetHourIndex = FMath::RoundToInt(WaitHourOfDay(TargetClock)) % 24;
	for (int32 Hour = 0; Hour < 24; ++Hour)
	{
		const FString Text = WaitRoman(Hour == 0 ? 24 : Hour);
		const FVector2f Point = WaitPolar(Center, NumeralRadius, WaitHourAngle(Hour));
		const float Height = MeasureText(Text, NumeralFont).Y;
		const FVector2f Position = Point - FVector2f(0.f, Height * 0.5f);
		const bool bChosen = Hour == TargetHourIndex;
		DrawText(OutDrawElements, NumeralLayer, AllottedGeometry, Text, NumeralFont, Position + FVector2f(0.7f, 0.9f) * U, WaitColor(236, 204, 140, 0.55f * Shown), EAedirTextAlign::Center);
		DrawText(OutDrawElements, NumeralLayer, AllottedGeometry, Text, NumeralFont, Position, bChosen ? WaitColor(255, 246, 214, Shown) : WaitColor(36, 24, 10, 0.95f * Shown), EAedirTextAlign::Center);
	}

	const int32 OverLayer = NumeralLayer + 1;
	DrawMesh(OutDrawElements, OverLayer, AllottedGeometry, Over, Shown);

	// The words under the wheel.
	const int32 TextLayer = OverLayer + 1;
	const UAedirWeatherSettings& Weather = *GetDefault<UAedirWeatherSettings>();
	const FAedirCalendarDate Date = AedirSky::CalendarDate(NowClock, Weather);
	const int32 DaysPerYear = FMath::Max(Weather.CalendarDaysPerYear, 1);
	const FString DateLine = Date.DayOfYear == 1
		? FString::Printf(TEXT("Day 1 of the year %d  \u00B7  this is the day of the Three Lights"), Date.Year)
		: FString::Printf(TEXT("Day %d of the year %d  \u00B7  the Three Lights in %d days"), Date.DayOfYear, Date.Year, DaysPerYear - Date.DayOfYear + 1);

	FString Title;
	FString Line;
	FString Hint;
	if (bSkipping)
	{
		const float Left = static_cast<float>(FMath::Max(StartClock + WaitHours - NowClock, 0.0));
		const int32 LeftHours = FMath::CeilToInt(Left - 0.02f);
		Title = TEXT("WAITING");
		Line = LeftHours <= 0 ? FString::Printf(TEXT("%s"), *WaitClockText(NowClock)) : FString::Printf(TEXT("%s  \u00B7  %d %s left"), *WaitClockText(NowClock), LeftHours, LeftHours == 1 ? TEXT("hour") : TEXT("hours"));
		Hint = TEXT("[ESC]  STOP");
	}
	else
	{
		const int32 Whole = FMath::RoundToInt(WaitHours);
		const bool bWholeHours = FMath::IsNearlyEqual(WaitHours, static_cast<float>(Whole), 0.01f);
		Title = Whole >= 24 && bWholeHours ? TEXT("WAIT A WHOLE DAY")
			: bWholeHours ? FString::Printf(TEXT("WAIT %d %s"), Whole, Whole == 1 ? TEXT("HOUR") : TEXT("HOURS"))
			: FString::Printf(TEXT("WAIT %.2g HOURS"), WaitHours);
		const double ChosenClock = NowClock + WaitHours;
		const int64 DaysOn = static_cast<int64>(FMath::FloorToDouble(ChosenClock / 24.0) - FMath::FloorToDouble(NowClock / 24.0));
		Line = FString::Printf(TEXT("From %s until %s%s"), *WaitClockText(NowClock), *WaitClockText(ChosenClock), DaysOn >= 1 ? TEXT(" the next day") : TEXT(""));
		Hint = TEXT("[DRAG]  OR  [WHEEL]  TURN        [ENTER]  WAIT        [ESC]  LEAVE");
	}

	const float TextScale = FMath::Lerp(1.f, 0.82f, Blend);
	float Y = Center.Y + Radius + 34.f * TextScale;
	const auto Write = [&](const FString& Text, const FSlateFontInfo& Font, const FLinearColor& Color, float Gap)
	{
		DrawText(OutDrawElements, TextLayer, AllottedGeometry, Text, Font, FVector2f(Center.X, Y), WithAlpha(Color, Shown), EAedirTextAlign::Center, 0.8f);
		Y += MeasureText(Text, Font).Y + Gap * TextScale;
	};
	if (bSkipping)
	{
		// Small, beside the wheel, so the sky is left free.
		Y = Center.Y - 22.f;
		const float X = Center.X + Radius + 56.f;
		DrawText(OutDrawElements, TextLayer, AllottedGeometry, Title, TitleFont(20.f), FVector2f(X, Y), WithAlpha(IvoryBright, Shown), EAedirTextAlign::Left, 0.8f);
		DrawText(OutDrawElements, TextLayer, AllottedGeometry, Line, LightFont(16.f), FVector2f(X, Y + 32.f), WithAlpha(Ivory, Shown), EAedirTextAlign::Left, 0.8f);
		DrawText(OutDrawElements, TextLayer, AllottedGeometry, DateLine, LightFont(13.f), FVector2f(X, Y + 58.f), WithAlpha(TextDim, Shown), EAedirTextAlign::Left, 0.8f);
		float HungerNow = 0.f;
		float ThirstNow = 0.f;
		float HungerThen = 0.f;
		float ThirstThen = 0.f;
		if (GetNeedsAfter(0.f, HungerNow, ThirstNow, HungerThen, ThirstThen))
		{
			const FLinearColor NeedsColor = FMath::Min(HungerNow, ThirstNow) < 25.f ? WaitColor(232, 112, 92) : Ivory;
			DrawText(OutDrawElements, TextLayer, AllottedGeometry, FString::Printf(TEXT("Hunger %.0f%%    Thirst %.0f%%"), HungerNow, ThirstNow), LightFont(13.f), FVector2f(X, Y + 80.f), WithAlpha(NeedsColor, Shown), EAedirTextAlign::Left, 0.8f);
		}
	}
	else
	{
		Write(Title, TitleFont(24.f), IvoryBright, 10.f);
		Write(Line, LightFont(18.f), Ivory, 8.f);
		Write(DateLine, LightFont(14.f), TextDim, 6.f);
		// What the body will want by then: hunger and thirst now and at the chosen hour, red when low.
		float HungerNow = 0.f;
		float ThirstNow = 0.f;
		float HungerThen = 0.f;
		float ThirstThen = 0.f;
		if (GetNeedsAfter(WaitHours, HungerNow, ThirstNow, HungerThen, ThirstThen))
		{
			const float Low = FMath::Min(HungerThen, ThirstThen);
			const FLinearColor NeedsColor = Low < 25.f ? WaitColor(232, 112, 92) : Ivory;
			Write(FString::Printf(TEXT("Hunger %.0f%%  \u2192  %.0f%%        Thirst %.0f%%  \u2192  %.0f%%"), HungerNow, HungerThen, ThirstNow, ThirstThen), LightFont(15.f), NeedsColor, 6.f);
			const UAedirWaitSettings& WaitConfig = WaitSettings();
			const float Most = FMath::Max(WaitConfig.WaitHoursMinMax.X, WaitConfig.WaitHoursMinMax.Y);
			if (GetNeedsLimitHours() < Most && WaitHours >= FMath::FloorToFloat(GetNeedsLimitHours() / FMath::Max(WaitConfig.HourStep, 0.05f)) * FMath::Max(WaitConfig.HourStep, 0.05f) - 0.01f)
			{
				Write(HungerThen <= ThirstThen ? TEXT("Too hungry to wait any longer: eat first") : TEXT("Too thirsty to wait any longer: drink first"), LightFont(14.f), WaitColor(232, 112, 92), 6.f);
			}
		}
		const bool bNoonWithin = FMath::FloorToDouble((NowClock + WaitHours - 12.0) / 24.0) > FMath::FloorToDouble((NowClock - 12.0) / 24.0);
		if (bNoonWithin)
		{
			Write(TEXT("The day moon darkens the sun at noon within this wait"), LightFont(14.f), WaitColor(236, 204, 140), 6.f);
		}
	}
	DrawText(OutDrawElements, TextLayer, AllottedGeometry, Hint, RegularFont(11.f, 120), FVector2f(Size.X * 0.5f, Size.Y - 44.f), WithAlpha(TextDim, 0.9f * Shown), EAedirTextAlign::Center);
	return TextLayer;
}

FReply SAedirWaitDial::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::U)
	{
		CancelDelegate.ExecuteIfBound();
		return FReply::Handled();
	}
	if (bSkipping)
	{
		return FReply::Handled();
	}
	if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::E)
	{
		Confirm();
	}
	else if (Key == EKeys::Right || Key == EKeys::Up || Key == EKeys::D || Key == EKeys::W)
	{
		StepWait(1.f);
	}
	else if (Key == EKeys::Left || Key == EKeys::Down || Key == EKeys::A || Key == EKeys::S)
	{
		StepWait(-1.f);
	}
	// Every other key stays with the dial too, so nothing reaches the body while it is open.
	return FReply::Handled();
}

FReply SAedirWaitDial::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bSkipping || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Handled();
	}
	const FVector2f Size = MyGeometry.GetLocalSize();
	const FVector2f Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	FVector2f Center;
	float Radius = 0.f;
	GetLayout(Size, Center, Radius);
	if (WaitInputLog())
	{
		UE_LOG(LogAedir, Display, TEXT("[Wait] press at %.0f,%.0f, dial middle %.0f,%.0f radius %.0f, angle %.1f deg"), Local.X, Local.Y, Center.X, Center.Y, Radius, FMath::RadiansToDegrees(AngleAt(Local, Size)));
	}
	if (FVector2f::Distance(Local, Center) > Radius * 1.12f)
	{
		return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
	}
	bDragging = true;
	bDragMoved = false;
	DragTurned = 0.f;
	DragLastAngle = AngleAt(Local, Size);
	RawWaitHours = WaitHours;
	return FReply::Handled().CaptureMouse(AsShared()).SetUserFocus(AsShared(), EFocusCause::Mouse);
}

FReply SAedirWaitDial::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// Slate also sends moves with no motion when widgets change; they carry no turn of the hand.
	if (!bDragging || bSkipping || MouseEvent.GetCursorDelta().IsNearlyZero())
	{
		return FReply::Handled();
	}
	const float Angle = AngleAt(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()), MyGeometry.GetLocalSize());
	const float Delta = FMath::UnwindRadians(Angle - DragLastAngle);
	DragLastAngle = Angle;
	DragTurned += FMath::Abs(Delta);
	// A turn of the hand a few degrees round is a drag, not a click.
	bDragMoved |= DragTurned > FMath::DegreesToRadians(4.f);
	if (bDragMoved)
	{
		SetWaitHours(RawWaitHours + Delta / UE_TWO_PI * 24.f);
	}
	if (WaitInputLog())
	{
		UE_LOG(LogAedir, Display, TEXT("[Wait] turned %.1f deg, dial at %.2f h (%.2f turned by hand)"), FMath::RadiansToDegrees(Delta), WaitHours, RawWaitHours);
	}
	return FReply::Handled();
}

FReply SAedirWaitDial::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Handled();
	}
	bDragging = false;
	if (!bDragMoved && !bSkipping)
	{
		// A click sets the pointer on the hour clicked, counted on round from the present hour.
		const float Angle = AngleAt(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()), MyGeometry.GetLocalSize());
		const float NowAngle = WaitHourAngle(WaitHourOfDay(GetNowClock()));
		float Hours = FMath::Fmod(Angle - NowAngle + 2.f * UE_TWO_PI, UE_TWO_PI) / UE_TWO_PI * 24.f;
		const float Step = FMath::Max(WaitSettings().HourStep, 0.05f);
		if (Hours < Step * 0.5f)
		{
			Hours += 24.f;
		}
		SetWaitHours(Hours);
		if (WaitInputLog())
		{
			UE_LOG(LogAedir, Display, TEXT("[Wait] clicked at %.1f deg, dial at %.2f h"), FMath::RadiansToDegrees(Angle), WaitHours);
		}
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SAedirWaitDial::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	StepWait(MouseEvent.GetWheelDelta() > 0.f ? 1.f : -1.f);
	if (WaitInputLog())
	{
		UE_LOG(LogAedir, Display, TEXT("[Wait] wheel %.1f, dial at %.2f h"), MouseEvent.GetWheelDelta(), WaitHours);
	}
	return FReply::Handled();
}

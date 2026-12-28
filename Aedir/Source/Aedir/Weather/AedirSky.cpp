#include "Weather/AedirSky.h"

#include "Math/RandomStream.h"
#include "Weather/AedirWeatherSettings.h"

namespace
{
	// Rings of the sun's disc weighed for how much of it the moon covers; enough that the last of the sun thins smoothly.
	constexpr int32 SkySunRings = 40;
	// The sun's edge gives this share less light than its middle (limb darkening, linear law).
	constexpr float SkyLimbDarkening = 0.6f;
	// With a partial eclipse the moon lingers near its closest to the sun over this much of the sun's radius either side.
	constexpr float SkyGreatestSpanOfSunRadius = 0.25f;
	// A moon low in the sky loses its light into the haze: none at this elevation, all of it from this one (degrees).
	constexpr float SkyMoonLightFromDegrees = -1.f;
	constexpr float SkyMoonLightFullDegrees = 6.f;
	// The corona shows over the last of this share of the sun's light; the diamond ring flares while this little is left,
	// strongest about here and gone by there.
	constexpr float SkyCoronaFromLight = 0.003f;
	constexpr float SkyRingRiseLight = 0.0006f;
	constexpr float SkyRingFadeFromLight = 0.0015f;
	constexpr float SkyRingGoneLight = 0.015f;
	// Stars and the glow all round come with the deepest part of an eclipse's dusk.
	constexpr float SkyEclipseStarsFrom = 0.8f;
	constexpr float SkyEclipseStarsFull = 0.97f;
	constexpr float SkyHorizonGlowFrom = 0.55f;
	constexpr float SkyHorizonGlowFull = 0.95f;
	// The stars turn once a sidereal day: a little faster than the sun.
	constexpr double SkySiderealPerSolar = 366.25 / 365.25;

	double SkyWrap24(double Hour)
	{
		const double Wrapped = FMath::Fmod(Hour, 24.0);
		return Wrapped < 0.0 ? Wrapped + 24.0 : Wrapped;
	}

	float SkyAngleDegrees(const FVector& A, const FVector& B)
	{
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.0, 1.0))));
	}

	// A body on the sun's course at Hour, moved Lean degrees off it to the course's left, and the way its north points.
	void SkyOnCourse(double Hour, float Lean, float NoonYaw, FVector& OutDirection, FVector& OutNorth)
	{
		const FVector Along = AedirSky::CourseDirection(Hour, NoonYaw);
		const FVector Ahead = (AedirSky::CourseDirection(Hour + 0.01, NoonYaw) - AedirSky::CourseDirection(Hour - 0.01, NoonYaw)).GetSafeNormal();
		const FVector Left = FVector::CrossProduct(Along, Ahead).GetSafeNormal();
		const float Radians = FMath::DegreesToRadians(Lean);
		OutDirection = (Along * FMath::Cos(Radians) + Left * FMath::Sin(Radians)).GetSafeNormal();
		OutNorth = (Left - OutDirection * FVector::DotProduct(Left, OutDirection)).GetSafeNormal();
	}

	// Monotone cubic through the knots (Steffen's slopes), the slopes at both ends given; X rising.
	double SkyMonotoneCurve(const double* X, const double* Y, int32 Count, double EndSlope, double At)
	{
		int32 Segment = 0;
		while (Segment < Count - 2 && At > X[Segment + 1])
		{
			++Segment;
		}
		const auto Secant = [X, Y](int32 Index) { return (Y[Index + 1] - Y[Index]) / FMath::Max(X[Index + 1] - X[Index], 1e-9); };
		const auto Slope = [&](int32 Index) -> double
		{
			if (Index <= 0 || Index >= Count - 1)
			{
				return EndSlope;
			}
			const double Before = Secant(Index - 1);
			const double After = Secant(Index);
			const double WidthBefore = X[Index] - X[Index - 1];
			const double WidthAfter = X[Index + 1] - X[Index];
			const double Mean = (Before * WidthAfter + After * WidthBefore) / FMath::Max(WidthBefore + WidthAfter, 1e-9);
			if (Before * After <= 0.0)
			{
				return 0.0;
			}
			return FMath::Sign(Before) * FMath::Min3(FMath::Abs(2.0 * Before), FMath::Abs(2.0 * After), FMath::Abs(Mean));
		};
		const double Width = FMath::Max(X[Segment + 1] - X[Segment], 1e-9);
		const double T = FMath::Clamp((At - X[Segment]) / Width, 0.0, 1.0);
		const double T2 = T * T;
		const double T3 = T2 * T;
		return (2.0 * T3 - 3.0 * T2 + 1.0) * Y[Segment] + (T3 - 2.0 * T2 + T) * Width * Slope(Segment)
			+ (-2.0 * T3 + 3.0 * T2) * Y[Segment + 1] + (T3 - T2) * Width * Slope(Segment + 1);
	}

	// How far the moon's middle must pass from the sun's for the eclipse to cover this share of the sun at its height.
	float SkyClosestForCoverage(float Coverage, float SunRadius, float MoonRadius)
	{
		const float Greatest = AedirSky::SunDiscCovered(0.f, SunRadius, MoonRadius, false);
		if (Coverage >= Greatest - 1e-4f)
		{
			// The whole of what this moon can hide: through the middle.
			return 0.f;
		}
		float Near = 0.f;
		float Far = SunRadius + MoonRadius;
		for (int32 Step = 0; Step < 40; ++Step)
		{
			const float Middle = 0.5f * (Near + Far);
			(AedirSky::SunDiscCovered(Middle, SunRadius, MoonRadius, false) > Coverage ? Near : Far) = Middle;
		}
		return 0.5f * (Near + Far);
	}
}

FAedirCalendarDate AedirSky::CalendarDate(double ClockHours, const UAedirWeatherSettings& Settings)
{
	const int64 DaysPerYear = FMath::Max(Settings.CalendarDaysPerYear, 1);
	const int64 Day = static_cast<int64>(FMath::FloorToDouble(ClockHours / 24.0)) + (FMath::Max(Settings.CalendarStartDayOfYear, 1) - 1);
	const int64 YearsOn = Day >= 0 ? Day / DaysPerYear : -((-Day + DaysPerYear - 1) / DaysPerYear);
	FAedirCalendarDate Date;
	Date.Year = Settings.CalendarStartYear + static_cast<int32>(YearsOn);
	Date.DayOfYear = static_cast<int32>(Day - YearsOn * DaysPerYear) + 1;
	return Date;
}

float AedirSky::ThreeLightsNearness(double ClockHours, const UAedirWeatherSettings& Settings)
{
	// Days from the nearest noon of a year's first day, counted smoothly through the clock.
	const double DaysPerYear = FMath::Max(Settings.CalendarDaysPerYear, 1);
	const double FromFirstNoon = ClockHours / 24.0 + (FMath::Max(Settings.CalendarStartDayOfYear, 1) - 1) - 0.5;
	double InYear = FMath::Fmod(FromFirstNoon, DaysPerYear);
	InYear = InYear < 0.0 ? InYear + DaysPerYear : InYear;
	const double Days = FMath::Min(InYear, DaysPerYear - InYear);
	return static_cast<float>(FMath::Exp(-FMath::Square(Days / FMath::Max(Settings.ThreeLightsSpreadDays, 0.05f))));
}

float AedirSky::CourseElevation(double Hour)
{
	return SunHighestDegrees * FMath::Sin(UE_PI * (Hour - 6.0) / 12.0);
}

FVector AedirSky::CourseDirection(double Hour, float NoonYaw)
{
	// The sun's light points along (-elevation, NoonYaw + 15 degrees an hour from noon); the sun itself is the other way.
	return FRotator(CourseElevation(Hour), NoonYaw + (Hour - 12.0) * 15.0 + 180.0, 0.0).Vector();
}

float AedirSky::SunDiscCovered(float Apart, float SunRadius, float MoonRadius, bool bLimbDarkened)
{
	if (SunRadius <= 0.f || Apart >= SunRadius + MoonRadius)
	{
		return 0.f;
	}
	// Ring by ring across the sun: the share of each ring's circle inside the moon's disc, weighed by the ring's length
	// (and its brightness, darker towards the edge).
	double Covered = 0.0;
	double Whole = 0.0;
	for (int32 Ring = 0; Ring < SkySunRings; ++Ring)
	{
		const double Out = (Ring + 0.5) / SkySunRings;
		const double Radius = Out * SunRadius;
		const double Bright = bLimbDarkened ? 1.0 - SkyLimbDarkening * (1.0 - FMath::Sqrt(FMath::Max(1.0 - Out * Out, 0.0))) : 1.0;
		const double Weight = Radius * Bright;
		double Inside = 0.0;
		if (Radius + Apart <= MoonRadius)
		{
			Inside = 1.0;
		}
		else if (Radius >= Apart + MoonRadius || Apart >= Radius + MoonRadius)
		{
			Inside = 0.0;
		}
		else
		{
			const double Cosine = (Radius * Radius + Apart * Apart - MoonRadius * MoonRadius) / FMath::Max(2.0 * Radius * Apart, 1e-12);
			Inside = FMath::Acos(FMath::Clamp(Cosine, -1.0, 1.0)) / UE_PI;
		}
		Covered += Inside * Weight;
		Whole += Weight;
	}
	return Whole > 0.0 ? static_cast<float>(Covered / Whole) : 0.f;
}

FAedirSkyState AedirSky::Compute(double ClockHours, float NoonYaw, float SunRadiusDegrees, float SunClearLux, float DayRealSeconds, const UAedirWeatherSettings& Settings)
{
	FAedirSkyState Sky;
	const double Hour = SkyWrap24(ClockHours);
	Sky.SunDirection = CourseDirection(Hour, NoonYaw);
	Sky.SunElevationDegrees = CourseElevation(Hour);
	Sky.SunRadiusDegrees = SunRadiusDegrees;

	// The day this moment belongs to runs from midnight to midnight round its noon; Away is the game hours from that noon.
	const double Day = FMath::FloorToDouble(ClockHours / 24.0);
	const double Away = ClockHours - (Day * 24.0 + 12.0);
	const double SecondsPerHour = FMath::Max(DayRealSeconds, 1.f) / 24.0;
	const double SecondsAway = Away * SecondsPerHour;
	const double HalfDaySeconds = 12.0 * SecondsPerHour;

	// --- The lesser moon, the day moon. It keeps near the sun all day: behind it in the morning, across its face at noon,
	// ahead of it in the afternoon, and back beside it at midnight. Near noon it keeps pace with the sun for a while, so the
	// eclipse lasts: its lead on the sun (game hours) follows a smooth curve through midnight, its farthest behind at 6,
	// the moments of first touch, the height and last touch, its farthest ahead at 18 and midnight again.
	const float SunRadius = SunRadiusDegrees;
	const float LesserRadius = SunRadius * Settings.LesserMoonSizeVsSun * Settings.MoonSizeScale;
	const float CourseDegreesPerHour = SkyAngleDegrees(CourseDirection(11.99, NoonYaw), CourseDirection(12.01, NoonYaw)) / 0.02f;
	const float LesserTilt = FMath::DegreesToRadians(Settings.LesserMoonTiltDegrees);
	// Across the course against along it, near the sun: the moon's way over the sun's face is a slanted line.
	const double Slant = 15.0 * FMath::Tan(LesserTilt) / FMath::Max(CourseDegreesPerHour, 1e-3f);
	const double SlantLength = FMath::Sqrt(1.0 + Slant * Slant);
	const float Closest = SkyClosestForCoverage(FMath::Clamp(Settings.EclipseGreatestCoverage, 0.f, 1.f), SunRadius, LesserRadius);
	const double Offset = Closest * SlantLength;
	// Where along the course (degrees from the sun, before and after) the moon is this far from the sun's middle.
	const auto AlongAt = [&](double Apart, double& OutBefore, double& OutAfter)
	{
		const double Root = FMath::Sqrt(FMath::Max((1.0 + Slant * Slant) * (Apart * Apart - Closest * Closest), 0.0));
		OutBefore = (-Offset * Slant - Root) / (1.0 + Slant * Slant);
		OutAfter = (-Offset * Slant + Root) / (1.0 + Slant * Slant);
	};
	const bool bTotal = Closest <= LesserRadius - SunRadius;
	const double HeightApart = bTotal ? FMath::Max<double>(LesserRadius - SunRadius, Closest + 1e-4) : FMath::Sqrt(Closest * Closest + FMath::Square(SkyGreatestSpanOfSunRadius * SunRadius));
	double TouchBefore, TouchAfter, HeightBefore, HeightAfter;
	AlongAt(SunRadius + LesserRadius, TouchBefore, TouchAfter);
	AlongAt(HeightApart, HeightBefore, HeightAfter);
	const double Middle = -Offset * Slant / (1.0 + Slant * Slant);

	// Each day its own lengths, between the Min and Max asked for.
	FRandomStream DayRandom(static_cast<int32>(FMath::Fmod(Day, 1000000.0)) * 7919 + 17);
	const double HeightSeconds = FMath::Max(DayRandom.FRandRange(static_cast<float>(Settings.EclipseGreatestSecondsMinMax.X), static_cast<float>(Settings.EclipseGreatestSecondsMinMax.Y)), 1.f);
	const double PartialSeconds = FMath::Max(DayRandom.FRandRange(static_cast<float>(Settings.EclipsePartialSecondsMinMax.X), static_cast<float>(Settings.EclipsePartialSecondsMinMax.Y)), 1.f);
	const double HalfHeight = FMath::Min(HeightSeconds * 0.5, HalfDaySeconds * 0.3);
	const double TouchSeconds = FMath::Min(HalfHeight + PartialSeconds, HalfDaySeconds * 0.6);
	const double ToHours = 1.0 / FMath::Max(CourseDegreesPerHour, 1e-3f);
	// The drift stays well clear of the eclipse's own span round noon.
	const double Drift = FMath::Max(static_cast<double>(Settings.DayMoonDriftHours), FMath::Abs(TouchBefore * ToHours) + 0.1);
	const double QuarterSeconds = 6.0 * SecondsPerHour;
	const double Times[] = { -HalfDaySeconds, -QuarterSeconds, -TouchSeconds, -HalfHeight, 0.0, HalfHeight, TouchSeconds, QuarterSeconds, HalfDaySeconds };
	const double Leads[] = { 0.0, -Drift, TouchBefore * ToHours, HeightBefore * ToHours, Middle * ToHours, HeightAfter * ToHours, TouchAfter * ToHours, Drift, 0.0 };
	const double Lead = SkyMonotoneCurve(Times, Leads, static_cast<int32>(UE_ARRAY_COUNT(Times)), -Drift / QuarterSeconds, SecondsAway);
	// Aside from the sun's course: the slant of its way at the sun, and more aside towards midnight (none at noon).
	const double ToMidnight = 0.5 * (1.0 - FMath::Cos(UE_TWO_PI * Away / 24.0));
	const float LesserLean = static_cast<float>(Offset + FMath::RadiansToDegrees(FMath::Atan(FMath::Tan(LesserTilt) * FMath::Sin(FMath::DegreesToRadians(15.0 * Lead))))
		+ Settings.DayMoonMidnightLeanDegrees * ToMidnight);
	SkyOnCourse(Hour + Lead, LesserLean, NoonYaw, Sky.Moons[0].Direction, Sky.Moons[0].North);
	Sky.Moons[0].RadiusDegrees = LesserRadius;

	// --- The greater moon, the night moon: on the course twelve hours on from the day moon and leaning the other way, which
	// is the very opposite point of the sky. Towards the Three Lights it comes round to a little ahead of the sun instead,
	// and aside to the high side of the sky, never crossing it, and goes back after.
	const double Nearness = ThreeLightsNearness(ClockHours, Settings);
	const double MeetLead = FMath::Max(static_cast<double>(Settings.ThreeLightsNightMoonLeadHours), 0.5);
	const double GreaterLead = (12.0 + Lead) * (1.0 - Nearness) + MeetLead * Nearness;
	const float GreaterLean = static_cast<float>(-LesserLean * (1.0 - Nearness) + Settings.ThreeLightsNightMoonLeanDegrees * Nearness);
	SkyOnCourse(Hour + GreaterLead, GreaterLean, NoonYaw, Sky.Moons[1].Direction, Sky.Moons[1].North);
	Sky.Moons[1].RadiusDegrees = Settings.GreaterMoonDiameterDegrees * 0.5f * Settings.MoonSizeScale;

	// Phases and the light each throws on the land: lit by the sun from its side, a sphere's light by its phase angle.
	const float FullLux[] = { Settings.LesserMoonFullLux, Settings.GreaterMoonFullLux };
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FAedirMoonSight& Moon = Sky.Moons[Index];
		const float FromSun = FMath::DegreesToRadians(SkyAngleDegrees(Moon.Direction, Sky.SunDirection));
		const float PhaseAngle = UE_PI - FromSun;
		Moon.LitShare = 0.5f * (1.f - FMath::Cos(FromSun));
		Moon.ElevationDegrees = static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Moon.Direction.Z, -1.0, 1.0))));
		const float SpherePhase = ((UE_PI - PhaseAngle) * FMath::Cos(PhaseAngle) + FMath::Sin(PhaseAngle)) / UE_PI;
		Moon.Lux = FullLux[Index] * FMath::Max(SpherePhase, 0.f) * FMath::SmoothStep(SkyMoonLightFromDegrees, SkyMoonLightFullDegrees, Moon.ElevationDegrees);
	}

	// --- The eclipse: how much of the sun the lesser moon hides, the light left, and how deep a dusk that makes.
	const float Apart = SkyAngleDegrees(Sky.Moons[0].Direction, Sky.SunDirection);
	Sky.SunCovered = SunDiscCovered(Apart, SunRadius, LesserRadius, false);
	Sky.SunLightLeft = 1.f - SunDiscCovered(Apart, SunRadius, LesserRadius, true);
	const float Floor = FMath::Clamp(Settings.EclipseTotalityLux / FMath::Max(SunClearLux, 1e-3f), 1e-5f, 0.5f);
	Sky.LightLeft = Sky.SunLightLeft + (1.f - Sky.SunLightLeft) * Floor;
	const float Depth = FMath::Clamp(FMath::Loge(1.f / Sky.LightLeft) / FMath::Loge(1.f / Floor), 0.f, 1.f);
	Sky.EclipseDusk = FMath::Pow(Depth, Settings.EclipseDuskPower);
	if (Sky.SunCovered > 0.f)
	{
		Sky.Corona = 1.f - FMath::SmoothStep(0.f, SkyCoronaFromLight, Sky.SunLightLeft);
		Sky.DiamondRing = FMath::SmoothStep(0.f, SkyRingRiseLight, Sky.SunLightLeft) * (1.f - FMath::SmoothStep(SkyRingFadeFromLight, SkyRingGoneLight, Sky.SunLightLeft));
		// The last bright point is on the sun's edge, on the side away from the moon's middle.
		FVector FromMoon = Sky.SunDirection - Sky.Moons[0].Direction;
		FromMoon -= Sky.SunDirection * FVector::DotProduct(FromMoon, Sky.SunDirection);
		const FVector Side = FromMoon.IsNearlyZero(1e-9) ? Sky.Moons[0].North : FromMoon.GetSafeNormal();
		const double Edge = FMath::DegreesToRadians(static_cast<double>(SunRadius));
		Sky.DiamondRingDirection = (Sky.SunDirection * FMath::Cos(Edge) + Side * FMath::Sin(Edge)).GetSafeNormal();
	}

	// --- Stars: out once the sun is far enough down, or in the depth of an eclipse; they turn with the sky.
	const float Below = -Sky.SunElevationDegrees;
	const float NightStars = FMath::SmoothStep(static_cast<float>(Settings.StarsOutSunBelowDegreesMinMax.X), static_cast<float>(Settings.StarsOutSunBelowDegreesMinMax.Y), Below);
	const float SunUp = FMath::SmoothStep(-2.f, 2.f, Sky.SunElevationDegrees);
	Sky.StarsShow = FMath::Max(NightStars, FMath::SmoothStep(SkyEclipseStarsFrom, SkyEclipseStarsFull, Sky.EclipseDusk) * SunUp);
	Sky.HorizonGlow = FMath::SmoothStep(SkyHorizonGlowFrom, SkyHorizonGlowFull, Sky.EclipseDusk) * SunUp;
	Sky.StarPole = FVector::CrossProduct(CourseDirection(6.0, NoonYaw), CourseDirection(12.0, NoonYaw)).GetSafeNormal();
	Sky.StarTurn = static_cast<float>(FMath::Fmod(ClockHours / 24.0 * SkySiderealPerSolar, 1.0) * UE_TWO_PI);
	return Sky;
}

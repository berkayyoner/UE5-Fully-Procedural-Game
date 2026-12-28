#pragma once

#include "CoreMinimal.h"

#include "AedirSky.generated.h"

class UAedirWeatherSettings;

// One moon as it stands in the sky now.
struct FAedirMoonSight
{
	// From the eye towards it, and the way its north points across its disc (both unit).
	FVector Direction = FVector::UpVector;
	FVector North = FVector::ForwardVector;
	float RadiusDegrees = 0.f;
	float ElevationDegrees = 0.f;
	// How much of its face is lit (0 new, 1 full), and the light it throws on the land now (lux).
	float LitShare = 0.f;
	float Lux = 0.f;
};

// The sun, the two moons, the stars and the noon eclipse at one moment. It follows from the clock alone, so every
// machine sees the same sky.
struct FAedirSkyState
{
	FVector SunDirection = FVector::UpVector;
	float SunElevationDegrees = 0.f;
	float SunRadiusDegrees = 0.f;

	// 0 the lesser moon (it crosses the sun at noon), 1 the greater.
	FAedirMoonSight Moons[2];

	// How much of the sun's disc is behind the lesser moon, and how much of its light still reaches the land (its edge
	// is darker than its middle, so the last crescent gives less than its share of the disc).
	float SunCovered = 0.f;
	float SunLightLeft = 1.f;
	// The same with the glow of the sky beyond the moon's shadow counted, as a share of full sunlight.
	float LightLeft = 1.f;
	// How deep into dusk the eclipse has taken the land (0 none, 1 the darkest totality).
	float EclipseDusk = 0.f;
	// The corona (0 to 1, only with the sun all hidden), the diamond ring and the point on the sun's edge it shines from.
	float Corona = 0.f;
	float DiamondRing = 0.f;
	FVector DiamondRingDirection = FVector::UpVector;
	// How strongly the stars show, and the sunset glow all round the horizon during totality (0 to 1).
	float StarsShow = 0.f;
	float HorizonGlow = 0.f;
	// The stars turn with the sky about this pole by this angle (radians).
	FVector StarPole = FVector::UpVector;
	float StarTurn = 0.f;
};

// A day of the game's calendar: the year (counted from the Three Lights) and the day of it, 1 the Three Lights itself.
USTRUCT(BlueprintType)
struct FAedirCalendarDate
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Calendar")
	int32 Year = 0;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Calendar")
	int32 DayOfYear = 1;
};

namespace AedirSky
{
	// The calendar date of a moment of the game's clock (unwrapped hours, day 0 began at 0).
	FAedirCalendarDate CalendarDate(double ClockHours, const UAedirWeatherSettings& Settings);
	// How far the night moon has come towards the Three Lights at this moment: 1 at noon of the day itself, 0 far from it.
	float ThreeLightsNearness(double ClockHours, const UAedirWeatherSettings& Settings);

	// The sun stands this high at noon (degrees) and goes round the sky once in 24 game hours, highest at noon.
	constexpr float SunHighestDegrees = 55.f;

	// How high a body at this hour of the sun's course stands (degrees, below 0 under the horizon).
	float CourseElevation(double Hour);

	// From the eye towards a body at this hour of the sun's course; NoonYaw is the yaw the sun's light points along at noon.
	FVector CourseDirection(double Hour, float NoonYaw);

	// The whole sky at this time. ClockHours counts the game's hours without wrapping (day 0 starts at 0); SunClearLux is
	// the light of a clear sun on the game's scale, against which the light of an eclipse is weighed.
	FAedirSkyState Compute(double ClockHours, float NoonYaw, float SunRadiusDegrees, float SunClearLux, float DayRealSeconds, const UAedirWeatherSettings& Settings);

	// The share of a sun's disc of radius SunRadius covered by a disc of radius MoonRadius whose middle is Apart from the
	// sun's (all in the same angle unit); with bLimbDarkened, the share of its light instead.
	float SunDiscCovered(float Apart, float SunRadius, float MoonRadius, bool bLimbDarkened);
}

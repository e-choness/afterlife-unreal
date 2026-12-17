#include "AlUse.h"
#include "AlPool.h"

#include "Components/BoxComponent.h"
#include "Components/LightComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"

AAlUse::FOnUse AAlUse::OnUse;

AAlUse::AAlUse()
{
	PrimaryActorTick.bCanEverTick = true;
	Touch = CreateDefaultSubobject<UBoxComponent>(TEXT("Touch"));
	RootComponent = Touch;
	Touch->SetBoxExtent(FVector(22));
	Touch->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Touch->SetCollisionObjectType(ECC_WorldDynamic);
	Touch->SetCollisionResponseToAllChannels(ECR_Ignore);
	Touch->SetHiddenInGame(true);
}

void AAlUse::BeginPlay()
{
	Super::BeginPlay();
	Level = bOn ? 1 : 0;
	const bool bNearest = (Kind == EAlUse::LightSwitch || Kind == EAlUse::Projector) && Circuit.IsNone(); // a lamp's own switch
	// A circuit may join several: "second/link+second/court".
	TArray<FString> Joined;
	Circuit.ToString().ParseIntoArray(Joined, TEXT("+"));
	auto OnCircuit = [&](const AActor* A) { return !Circuit.IsNone() && Joined.ContainsByPredicate([A](const FString& Tag) { return A->ActorHasTag(FName(*Tag)); }); };
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		ULightComponent* Light = It->FindComponentByClass<ULightComponent>();
		if (bNearest ? !Light || FVector::Dist(It->GetActorLocation(), GetActorLocation()) > 120 : !OnCircuit(*It)) continue;
		if (Light) Lamps.Add({ Light, Light->Intensity });
		else if (UPrimitiveComponent* Piece = It->FindComponentByClass<UPrimitiveComponent>()) (Kind == EAlUse::Shower ? Streams : Shades).Add(Piece);
	}
	if (!bOn) Glow(0);
}

FText AAlUse::Offer() const
{
	switch (Kind)
	{
	case EAlUse::LightSwitch: return bOn ? NSLOCTEXT("Afterlight", "Off", "E to switch off") : NSLOCTEXT("Afterlight", "On", "E to switch on");
	case EAlUse::Shower: return bOn ? NSLOCTEXT("Afterlight", "ShowerOff", "E to close the valve") : NSLOCTEXT("Afterlight", "ShowerOn", "E to open the valve");
	case EAlUse::Phone: return NSLOCTEXT("Afterlight", "Phone", "E to pick up");
	case EAlUse::Arcade: return NSLOCTEXT("Afterlight", "Arcade", "E to play");
	case EAlUse::Radio: return bOn ? NSLOCTEXT("Afterlight", "RadioOff", "E to switch the radio off") : NSLOCTEXT("Afterlight", "RadioOn", "E to switch the radio on");
	case EAlUse::Fountain: return NSLOCTEXT("Afterlight", "Fountain", "E to drink");
	case EAlUse::Bell: return NSLOCTEXT("Afterlight", "Bell", "E to ring");
	case EAlUse::Neon: return NSLOCTEXT("Afterlight", "Neon", "E for the sign");
	case EAlUse::Seat: return NSLOCTEXT("Afterlight", "Seat", "E to sit");
	case EAlUse::Knock: return NSLOCTEXT("Afterlight", "Knock", "E to knock");
	case EAlUse::Whistle: return NSLOCTEXT("Afterlight", "Whistle", "E to blow the whistle");
	case EAlUse::Waves: return FAlBreaker::At(GetWorld()->GetTimeSeconds()).Height > .05f ? NSLOCTEXT("Afterlight", "WavesRunning", "The waves are running") : NSLOCTEXT("Afterlight", "Waves", "E to start the wave machine");
	case EAlUse::Pump: return bOn ? NSLOCTEXT("Afterlight", "PumpOff", "E to stop the pump") : NSLOCTEXT("Afterlight", "PumpOn", "E to start the pump");
	case EAlUse::Gramophone: return bOn ? NSLOCTEXT("Afterlight", "RecordOff", "E to lift the needle") : NSLOCTEXT("Afterlight", "RecordOn", "E to play the record");
	case EAlUse::Cover: return bOn ? NSLOCTEXT("Afterlight", "CoverBack", "E to roll the cover back") : NSLOCTEXT("Afterlight", "CoverOut", "E to draw the cover over the pool");
	default: return bOn ? NSLOCTEXT("Afterlight", "ProjectorOff", "E to stop the projector") : NSLOCTEXT("Afterlight", "ProjectorOn", "E to start the projector");
	}
}

void AAlUse::Use(const FVector& Hand)
{
	if (Kind == EAlUse::Waves) FAlBreaker::Call(GetWorld()->GetTimeSeconds());
	if (IsMoment())
	{
		OnUse.Broadcast(this);
		return;
	}
	bOn = !bOn;
	Flicker = bOn ? 1.1f : 0; // old tubes take a while to catch
	OnUse.Broadcast(this);
}

void AAlUse::Glow(float Amount)
{
	for (const FLamp& Lamp : Lamps) if (Lamp.Light.IsValid()) Lamp.Light->SetIntensity(Lamp.Full * Amount);
	static TWeakObjectPtr<UMaterialParameterCollection> World;
	if (!World.IsValid()) World = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Afterlight/World/MPC_World.MPC_World"));
	if ((Kind == EAlUse::LightSwitch || Kind == EAlUse::Projector) && Circuit.IsNone() && World.IsValid() && Lamps.Num() && Lamps[0].Light.IsValid())
	{
		const FVector At = Lamps[0].Light->GetComponentLocation() / 100;
		UKismetMaterialLibrary::SetVectorParameterValue(this, World.Get(), Kind == EAlUse::Projector ? TEXT("Unlit2") : TEXT("Unlit"), FLinearColor(At.X, At.Z, At.Y, Amount > .4f ? 0 : .35f));
	}
	const bool bCover = Kind == EAlUse::Cover;
	static const TMap<FName, FName> Powers = { { TEXT("second"), TEXT("PowerSecond") }, { TEXT("theatre"), TEXT("PowerTheatre") }, { TEXT("marees"), TEXT("PowerMarees") }, { TEXT("nocturne"), TEXT("PowerNocturne") }, { TEXT("neon"), TEXT("Neon") }, { TEXT("arcade"), TEXT("Arcade") } };
	const FName* Power = Powers.Find(Circuit);
	for (const auto& Shade : Shades) if (Shade.IsValid()) Shade->SetCustomPrimitiveDataFloat(0, 1 - Amount);
	for (const auto& Stream : Streams) if (Stream.IsValid()) Stream->SetVisibility(Amount > .5f);
	if (bCover && World.IsValid()) UKismetMaterialLibrary::SetScalarParameterValue(this, World.Get(), TEXT("Cover"), FMath::SmoothStep(0.f, 1.f, Amount) * .35f + Amount * .65f);
	if (Power && World.IsValid()) UKismetMaterialLibrary::SetScalarParameterValue(this, World.Get(), *Power, Amount);
}

void AAlUse::Tick(float Seconds)
{
	Super::Tick(Seconds);
	if (Kind == EAlUse::Cover)
	{
		const float Before = Level;
		Level = FMath::FInterpConstantTo(Level, bOn ? 1.f : 0.f, Seconds, 1 / Run);
		if (Level != Before) Glow(Level);
		return;
	}
	if (Lamps.IsEmpty() && Shades.IsEmpty() && Streams.IsEmpty() && Circuit.IsNone()) return;
	const float Was = Level;
	if (bOn && Flicker > 0 && Kind != EAlUse::Shower)
	{
		Flicker -= Seconds;
		const float T = GetWorld()->GetTimeSeconds();
		Level = Flicker <= 0 ? 1 : (FMath::PerlinNoise1D(T * 17) + FMath::PerlinNoise1D(T * 41 + 3) > .1f - (1.1f - Flicker) * .5f ? .75f : .04f);
	}
	else Level = FMath::FInterpTo(Level, bOn ? 1.f : 0.f, Seconds, 14.f);
	if (Flicker <= 0 && FMath::Abs(Level - (bOn ? 1 : 0)) < .02f) Level = bOn ? 1 : 0; // a tube at a fiftieth still shows
	if (Was != Level) Glow(Level);
}

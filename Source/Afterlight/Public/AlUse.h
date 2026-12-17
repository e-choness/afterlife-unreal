#pragma once

#include "GameFramework/Actor.h"
#include "AlUse.generated.h"

UENUM()
enum class EAlUse : uint8 { LightSwitch, Shower, Phone, Arcade, Radio, Fountain, Bell, Neon, Projector, Cover, Seat, Knock, Whistle, Waves, Pump, Gramophone };

/** Something a hand can work: a switch, a valve, the payphone, the pinball, the radio; or a seat, a door to knock at. */
UCLASS()
class AFTERLIGHT_API AAlUse : public AActor
{
	GENERATED_BODY()

public:
	AAlUse();
	virtual void BeginPlay() override;
	virtual void Tick(float Seconds) override;

	UPROPERTY(EditAnywhere, Category = "Afterlight") EAlUse Kind = EAlUse::LightSwitch;
	/** Which lamps a switch works: the tag they carry. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") FName Circuit;
	UPROPERTY(EditAnywhere, Category = "Afterlight") bool bOn = true;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UBoxComponent> Touch;

	FText Offer() const;
	/** Things that are done once, not left on or off. */
	bool IsMoment() const { return Kind == EAlUse::Seat || Kind == EAlUse::Knock || Kind == EAlUse::Whistle || Kind == EAlUse::Waves || Kind == EAlUse::Bell; }
	void Use(const FVector& Hand);
	/** Seconds the pool cover takes from its drum to the far wall. */
	static constexpr float Run = 26;
	/** Told when one is worked: the sounds listen. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnUse, AAlUse*);
	static FOnUse OnUse;

private:
	void Glow(float Amount);
	struct FLamp { TWeakObjectPtr<class ULightComponent> Light; float Full; };
	TArray<FLamp> Lamps;
	/** Shades and tubes that glow with the lamps, and falling water a valve stops. */
	TArray<TWeakObjectPtr<class UPrimitiveComponent>> Shades, Streams;
	float Level = 1, Flicker = 0;
};

#pragma once

#include "GameFramework/Actor.h"
#include "AlLimits.generated.h"

USTRUCT()
struct FAlLimit
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere) FTransform Place;
	UPROPERTY(EditAnywhere) FVector Half = FVector(50);
};

/** The boxes the web build keeps the visitor out of: furniture, machines, rails, rubble. */
UCLASS()
class AFTERLIGHT_API AAlLimits : public AActor
{
	GENERATED_BODY()

public:
	AAlLimits();
	virtual void PostRegisterAllComponents() override;
	UPROPERTY(EditAnywhere, Category = "Afterlight") TArray<FAlLimit> Boxes;

private:
	UPROPERTY(Transient) TArray<TObjectPtr<class UBoxComponent>> Built;
};

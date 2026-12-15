#include "AlLimits.h"

#include "Components/BoxComponent.h"

AAlLimits::AAlLimits()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AAlLimits::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (Built.Num() || !GetWorld() || !GetWorld()->IsGameWorld()) return;
	for (const FAlLimit& Limit : Boxes)
	{
		UBoxComponent* Box = NewObject<UBoxComponent>(this, NAME_None, RF_Transient);
		Box->SetupAttachment(RootComponent);
		Box->SetBoxExtent(Limit.Half, false);
		Box->SetRelativeTransform(Limit.Place);
		Box->SetCollisionProfileName(TEXT("InvisibleWall"));
		Box->SetCanEverAffectNavigation(false);
		Box->RegisterComponent();
		Built.Add(Box);
	}
}

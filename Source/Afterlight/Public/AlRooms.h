#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "AlRooms.generated.h"

/**
 * The baths are larger inside than out: gardens, facades and the skyline of one area stand where the rooms of another
 * are. This shows only what can be seen from where the viewer stands, by the web version's own rules.
 * Pieces carry a tag "area/part"; lamps carry the tag of their area.
 */
UCLASS()
class AFTERLIGHT_API UAlRooms : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	enum EArea { Hall = 1, Second = 2, Theatre = 4, Marees = 8, Nocturne = 16 };
	/** The area a place belongs to (Unreal centimetres). */
	static int32 AreaOf(const FVector& P);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float Seconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAlRooms, STATGROUP_Tickables); }

private:
	static int32 Neighbours(const FVector& P, int32 Before);
	static bool Shows(FName Part, const FVector& P, int32 Areas);
	struct FPart { TArray<TWeakObjectPtr<AActor>> Pieces; TSet<TWeakObjectPtr<class UStaticMeshComponent>> Lit; bool bShown = true; };
	TMap<FName, FPart> Parts;
	int32 Areas = 0;
};

#pragma once

#include "GameFramework/HUD.h"
#include "AlScreen.generated.h"

class SWidget;
struct FSlateFontInfo;

/** What lies over the picture: the title, what the hand can do, and the web version's settings. */
UCLASS()
class AFTERLIGHT_API AAlScreen : public AHUD
{
	GENERATED_BODY()

public:
	AAlScreen();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float Seconds) override;

	/** Pauses and shows the settings. */
	void Open();
	void Close();
	/** Goes to a chapter, through black. */
	void Visit(int32 Chapter);

private:
	class AAlVisitor* Visitor() const;
	void Show(const TSharedRef<SWidget>& What);
	TSharedRef<SWidget> Intro();
	TSharedRef<SWidget> Settings();
	TSharedRef<SWidget> Places(const FSlateFontInfo& Face);
	void Apply();
	void Keep(bool bWrite);
	void Load();
	void Save();

	float Exposure = 0, Bodycam = 1, Sharpness = .95f, Volume = 1;
	bool bShafts = true, bReflections = true, bSound = true, bHDR = false;
	int32 Quality = 2, Drawn = -1;

	TSharedPtr<class SOverlay> Layer;
	TSharedPtr<SWidget> Panel;
	FText Hint, Title;
	float HintShown = 0, TitleAge = 0, Veil = 1;
	bool bReady = false;
	FName Going;
};

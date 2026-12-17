#pragma once

#include "GameFramework/HUD.h"
#include "AlScreen.generated.h"

class SWidget;
class SBox;
struct FSlateBrush;
struct FSlateFontInfo;

/**
 * What lies over the picture: the title screen, the menu with its pages and tabs, what the hand can do, and the name
 * of the place. Drawn in Slate, in engraved serif capitals, brass rules and strokes of ink.
 */
UCLASS()
class AFTERLIGHT_API AAlScreen : public AHUD
{
	GENERATED_BODY()

public:
	AAlScreen();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float Seconds) override;

	/** Pauses and shows the menu. */
	void Open();
	void Close();
	/** Goes to a chapter, through black. */
	void Visit(int32 Chapter);
	/** Back to the first screen, as the game opens. */
	void ShowTitle() { bStarted = false; Show(Title()); }

private:
	enum class EPage : uint8 { None, Chapters, Options };

	class AAlVisitor* Visitor() const;
	void Show(const TSharedRef<SWidget>& What);
	TSharedRef<SWidget> Title();
	TSharedRef<SWidget> Menu();
	TSharedRef<SWidget> Chapters();
	TSharedRef<SWidget> Options();
	TSharedRef<SWidget> Hints(const FText& Offer) const;
	void Back();
	void Apply();
	void Keep(bool bWrite);
	void Load();
	void Save();

	float Exposure = 0, Bodycam = 1, Sharpness = .95f, Volume = 1;
	bool bShafts = true, bReflections = true, bSound = true, bHDR = false, bVSync = true, bDLSS = false, bRR = true;
	int32 Quality = 2, Drawn = -1;

	TSharedPtr<class SOverlay> Layer;
	TSharedPtr<SWidget> Panel;
	/** What has the keyboard's and the pad's attention when a screen opens. */
	TSharedPtr<SWidget> Default, TabFocus;
	/** The words in the list that open each page, to come back to. */
	TMap<uint8, TSharedPtr<SWidget>> Openers;
	TSharedPtr<SBox> HintBox, PageBox;
	FText Hint, Shown, Place;
	float HintShown = 0, TitleAge = 0, Veil = 1, PanelAge = 0;
	bool bReady = false, bStarted = false;
	EPage Page = EPage::None;
	int32 Tab = 0;
	FName Going;
};

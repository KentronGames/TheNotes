// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Containers/Ticker.h"
#include "Engine/EngineBaseTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "TheNoteReport.h"
#include "TheNotesReportSubsystem.generated.h"

/**
 * Bug reports from the running game, packaged builds included: the report key (Alt+B) takes a picture, pauses the
 * game, asks what went wrong, and leaves one zip on the desktop with everything the game knew at that moment.
 * Nothing is sent anywhere. Exists only in a project that turned Bug Reports on (Project Settings, #Notes).
 */
UCLASS()
class THENOTES_API UTheNotesReportSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Takes the picture and opens the window, as the report key does. Nothing happens while one is already open. */
    UFUNCTION(BlueprintCallable, Category = "Notes")
    void OpenReport();

    /** Whether a report is being written: the picture taken, the window open or the archive on its way to the disk. */
    UFUNCTION(BlueprintPure, Category = "Notes")
    bool IsReportOpen() const { return Phase != EPhase::Idle; }

    /** The folder the archives go to: the desktop, or the game's Saved folder where there is none. */
    static FString ResolvedReportsDirectory();

    /** The archive's file name, one a person knows it by: the game, when, and the first words of the report. */
    static FString MakeArchiveName(const FTheNoteReport& Report);

    /**
     * Which build of the game this is: the first line of Build.txt in the given folder (a packaged game's is its
     * project folder, <game>/<Project>/Build.txt), which the project's packaging script writes. The engine knows only
     * its own version and date, the same in every build of the game. Without the file, the date of the program.
     */
    static FString DescribeBuild(const FString& Directory);

    /** Writes a report's archive into a folder and answers its path, or an empty string. Runs on any thread. */
    static FString WriteArchive(const FTheNoteReport& Report, const TArray<FColor>& Picture, FIntPoint PictureSize, const FString& Directory);

    /**
     * Raised at the moment the report key is pressed, for the project to add what only it knows: facts, texts, files.
     * Files are read when the person has pressed Save.
     */
    DECLARE_MULTICAST_DELEGATE_TwoParams(FOnGatherReport, const UGameInstance& /*GameInstance*/, FTheNoteReport& /*Report*/);
    static FOnGatherReport& OnGatherReport();

private:
    friend class FTheNotesReportKey;

    enum class EPhase : uint8
    {
        Idle,
        /** The picture was asked for and comes with the next drawn frame. */
        Shooting,
        /** The window is open and the game stands. */
        Writing,
        /** The archive is on its way to the disk. */
        Saving
    };

    /** The report key was pressed; true when it was ours to take. */
    bool HandleKey(const struct FKeyEvent& Event);

    bool HandleTick(float DeltaTime);
    void RememberTrail();
    void GatherReport();
    void HandlePicture(int32 Width, int32 Height, const TArray<FColor>& Colors);
    void HandleHdrPicture(int32 Width, int32 Height, const TArray<FLinearColor>& Colors);
    void StopListeningForPicture();
    void OpenWindow();
    void HandleWindowClosed(bool bSave, const FString& Text);
    void CloseWindow();
    void ShowMessage(const FText& Message);
    void HideMessage();

    EPhase Phase = EPhase::Idle;
    FTheNoteReport Report;
    TArray<FColor> Picture;
    FIntPoint PictureSize = FIntPoint::ZeroValue;
    bool bPictureAnswered = false;
    double ShootingSince = 0.0;

    /** The path of the archive once it is written, empty when it could not be. */
    TFuture<FString> Saving;

    /** A place a second, in real seconds; SecondsAgo is filled in when a report is made of them. */
    TArray<TPair<double, FTheNoteTrailPoint>> Trail;
    double LastTrailSeconds = 0.0;

    TSharedPtr<class FTheNotesReportKey> KeyListener;
    TSharedPtr<class SWidget> Window;
    TSharedPtr<class SWidget> MessageWidget;
    double MessageUntil = 0.0;

    /** How the game's viewport took input before the window opened, put back when it closes. */
    TWeakPtr<class SWidget> FocusBefore;
    EMouseCaptureMode CaptureBefore = EMouseCaptureMode::NoCapture;
    EMouseLockMode LockBefore = EMouseLockMode::DoNotLock;
    bool bIgnoreInputBefore = false;
    bool bPausedByReport = false;

    FDelegateHandle PictureHandle;
    FDelegateHandle HdrPictureHandle;
    FTSTicker::FDelegateHandle TickerHandle;
};

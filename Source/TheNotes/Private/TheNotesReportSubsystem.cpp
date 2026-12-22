// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotesReportSubsystem.h"

#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GenericPlatform/GenericPlatformOutputDevices.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformProcess.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"

#include "STheNoteReportWindow.h"
#include "TheNotesModule.h"
#include "TheNotesSettings.h"

#define LOCTEXT_NAMESPACE "TheNotesReport"

#if PLATFORM_WINDOWS
    #include "Windows/AllowWindowsPlatformTypes.h"
    #include <shlobj.h>
    #include "Windows/HideWindowsPlatformTypes.h"
#endif

extern ENGINE_API float GAverageFPS;

namespace TheNotesReportLocal
{
/** How long the walk before a report is remembered, a point a second. */
constexpr int32 TrailPoints = 120;

/** A picture that has not come by then never will - a minimised window draws nothing; the report goes without it. */
constexpr double PictureWaitSeconds = 1.5;

constexpr double MessageSeconds = 8.0;
constexpr int32 WindowZOrder = 10000;
constexpr double SightDistance = 20000.0;
constexpr int32 NameWordsLength = 40;

FString FallbackDirectory()
{
    return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("BugReports"));
}

/** Of a long log only the end is taken: the bug is there, and the archive has to fit into a message. */
constexpr int64 FileLimit = 32 * 1024 * 1024;

/** Reads a file another part of the game may still be writing - the log is one - keeping the last FileLimit bytes. */
bool ReadSharedFile(const FString& Path, TArray64<uint8>& Out)
{
    const TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_AllowWrite));
    if(!Reader.IsValid())
    {
        return false;
    }
    const int64 Size = Reader->TotalSize();
    const int64 Taken = FMath::Min(Size, FileLimit);
    Out.SetNumUninitialized(Taken);
    Reader->Seek(Size - Taken);
    Reader->Serialize(Out.GetData(), Taken);
    return !Reader->IsError();
}
}

/** Hears the report key before the game does, wherever the focus is. */
class FTheNotesReportKey : public IInputProcessor
{
public:
    explicit FTheNotesReportKey(UTheNotesReportSubsystem* InOwner) : Owner(InOwner) { }

    virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override { }

    virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& Event) override
    {
        UTheNotesReportSubsystem* Subsystem = Owner.Get();
        return Subsystem && Subsystem->HandleKey(Event);
    }

    virtual const TCHAR* GetDebugName() const override { return TEXT("TheNotesReportKey"); }

private:
    TWeakObjectPtr<UTheNotesReportSubsystem> Owner;
};

UTheNotesReportSubsystem::FOnGatherReport& UTheNotesReportSubsystem::OnGatherReport()
{
    static FOnGatherReport Delegate;
    return Delegate;
}

FString UTheNotesReportSubsystem::DescribeBuild(const FString& Directory)
{
    TArray<FString> Lines;
    if(FFileHelper::LoadFileToStringArray(Lines, *(Directory / TEXT("Build.txt"))) && !Lines.IsEmpty() && !Lines[0].TrimStartAndEnd().IsEmpty())
    {
        return Lines[0].TrimStartAndEnd();
    }
    const FDateTime Made = IFileManager::Get().GetTimeStamp(FPlatformProcess::ExecutablePath());
    return FString::Printf(TEXT("not named (no Build.txt), the program is of %s UTC"), *Made.ToString(TEXT("%Y-%m-%d %H:%M")));
}

bool UTheNotesReportSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    return Super::ShouldCreateSubsystem(Outer) && GetDefault<UTheNotesSettings>()->bBugReports && FSlateApplication::IsInitialized() && !IsRunningDedicatedServer() && !IsRunningCommandlet();
}

void UTheNotesReportSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    KeyListener = MakeShared<FTheNotesReportKey>(this);
    FSlateApplication::Get().RegisterInputPreProcessor(KeyListener, 0);
    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTheNotesReportSubsystem::HandleTick));
}

void UTheNotesReportSubsystem::Deinitialize()
{
    FTSTicker::RemoveTicker(TickerHandle);
    StopListeningForPicture();
    if(FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().UnregisterInputPreProcessor(KeyListener);
    }
    KeyListener.Reset();

    if(Phase == EPhase::Writing)
    {
        CloseWindow();
    }
    HideMessage();

    // The game is closing with an archive half written: what the person typed is worth the wait.
    if(Saving.IsValid())
    {
        Saving.Wait();
    }
    Phase = EPhase::Idle;

    Super::Deinitialize();
}

FString UTheNotesReportSubsystem::ResolvedReportsDirectory()
{
    FString Desktop;
#if PLATFORM_WINDOWS
    // Asked of Windows and not built from the home folder: OneDrive moves the desktop, and so may the person.
    PWSTR Known = nullptr;
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &Known)))
    {
        Desktop = Known;
    }
    CoTaskMemFree(Known);
#else
    Desktop = FString(FPlatformProcess::UserHomeDir()) / TEXT("Desktop");
#endif
    FPaths::NormalizeDirectoryName(Desktop);
    return !Desktop.IsEmpty() && IFileManager::Get().DirectoryExists(*Desktop) ? Desktop : TheNotesReportLocal::FallbackDirectory();
}

FString UTheNotesReportSubsystem::MakeArchiveName(const FTheNoteReport& Report)
{
    const FDateTime Local = Report.CreatedUtc + (FDateTime::Now() - FDateTime::UtcNow());
    const FString Words = Report.GetTitle().Left(TheNotesReportLocal::NameWordsLength);
    FString Name = FPaths::MakeValidFileName(FString::Printf(TEXT("%s Bug %s %s"), FApp::GetProjectName(), *Local.ToString(TEXT("%Y-%m-%d %H-%M-%S")), *Words)).TrimEnd();
    // Windows drops a dot at the end of a name, and the name would no longer be the one written.
    while(Name.RemoveFromEnd(TEXT(".")))
    {
    }
    return Name.TrimEnd() + TEXT(".zip");
}

bool UTheNotesReportSubsystem::HandleKey(const FKeyEvent& Event)
{
    const FInputChord& Chord = GetDefault<UTheNotesSettings>()->BugReportKey;
    if(!Chord.Key.IsValid() || Event.GetKey() != Chord.Key || Event.IsAltDown() != static_cast<bool>(Chord.bAlt) || Event.IsControlDown() != static_cast<bool>(Chord.bCtrl) || Event.IsShiftDown() != static_cast<bool>(Chord.bShift) ||
        Event.IsCommandDown() != static_cast<bool>(Chord.bCmd))
    {
        return false;
    }

    // In the editor the key is the game's only while the game has the keyboard: elsewhere Alt+B belongs to the editor.
    if(GIsEditor && Phase == EPhase::Idle)
    {
        const UGameViewportClient* Client = GetGameInstance()->GetGameViewportClient();
        const TSharedPtr<SViewport> Viewport = Client ? Client->GetGameViewportWidget() : nullptr;
        if(!Viewport.IsValid() || !Viewport->HasAnyUserFocusOrFocusedDescendants())
        {
            return false;
        }
    }

    if(!Event.IsRepeat())
    {
        OpenReport();
    }
    return true;
}

void UTheNotesReportSubsystem::OpenReport()
{
    const UGameViewportClient* Client = GetGameInstance()->GetGameViewportClient();
    if(Phase != EPhase::Idle || !Client || !GetWorld())
    {
        return;
    }

    HideMessage();
    GatherReport();

    Picture.Reset();
    PictureSize = FIntPoint::ZeroValue;
    bPictureAnswered = false;
    ShootingSince = FPlatformTime::Seconds();
    Phase = EPhase::Shooting;
    PictureHandle = UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &UTheNotesReportSubsystem::HandlePicture);
    HdrPictureHandle = UGameViewportClient::OnHDRScreenshotCaptured().AddUObject(this, &UTheNotesReportSubsystem::HandleHdrPicture);
    FScreenshotRequest::RequestScreenshot(/*bInShowUI*/ true, /*bInRestrictToGameViewport*/ true);
}

void UTheNotesReportSubsystem::GatherReport()
{
    UWorld* World = GetWorld();
    Report = FTheNoteReport();
    Report.Id = FGuid::NewGuid();
    Report.CreatedUtc = FDateTime::UtcNow();
    Report.Level = UWorld::RemovePIEPrefix(World->GetPackage()->GetName());

    const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
    if(Player)
    {
        Player->GetPlayerViewPoint(Report.CameraLocation, Report.CameraRotation);
        if(Player->PlayerCameraManager)
        {
            Report.CameraFieldOfView = Player->PlayerCameraManager->GetFOVAngle();
        }
        if(const APawn* Pawn = Player->GetPawn())
        {
            Report.bHasPlayer = true;
            Report.PlayerLocation = Pawn->GetActorLocation();
            Report.PlayerRotation = Pawn->GetActorRotation();
            Report.AddFact(TEXT("player speed"), FString::Printf(TEXT("%.0f cm/s"), Pawn->GetVelocity().Size()));
        }

        // What the middle of the screen shows is usually what the report is about.
        FHitResult Hit;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(TheNotesReportSight), true, Player->GetPawn());
        if(World->LineTraceSingleByChannel(Hit, Report.CameraLocation, Report.CameraLocation + Report.CameraRotation.Vector() * TheNotesReportLocal::SightDistance, ECC_Visibility, Query))
        {
            Report.AddFact(TEXT("looking at"), FString::Printf(TEXT("%s (%s), %.1f m away"), *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.Distance / 100.0));
        }
    }

    Report.AddFact(TEXT("game"), FString::Printf(TEXT("%s, %s"), FApp::GetProjectName(), LexToString(FApp::GetBuildConfiguration())));
#if WITH_EDITOR
    Report.AddFact(TEXT("build"), TEXT("none, run from the editor"));
#else
    Report.AddFact(TEXT("build"), DescribeBuild(FPaths::ProjectDir()));
#endif
    Report.AddFact(TEXT("engine"), FEngineVersion::Current().ToString());
    Report.AddFact(TEXT("level time"), FString::Printf(TEXT("%.0f s%s"), World->GetTimeSeconds(), World->IsPaused() ? TEXT(", paused") : TEXT("")));
    Report.AddFact(TEXT("frame rate"), FString::Printf(TEXT("%.0f fps"), GAverageFPS));

    FString OsName;
    FString OsVersion;
    FPlatformMisc::GetOSVersions(OsName, OsVersion);
    const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
    constexpr double Gigabyte = 1024.0 * 1024.0 * 1024.0;
    Report.AddFact(TEXT("system"), FString::Printf(TEXT("%s %s"), *OsName, *OsVersion));
    Report.AddFact(TEXT("cpu"), FPlatformMisc::GetCPUBrand().TrimStartAndEnd());
    Report.AddFact(TEXT("gpu"), FPlatformMisc::GetPrimaryGPUBrand());
    Report.AddFact(TEXT("memory"), FString::Printf(TEXT("%.1f of %.1f GB free, the game takes %.1f GB"), Memory.AvailablePhysical / Gigabyte, Memory.TotalPhysical / Gigabyte, Memory.UsedPhysical / Gigabyte));

    const double Now = FPlatformTime::Seconds();
    for(const TPair<double, FTheNoteTrailPoint>& Remembered : Trail)
    {
        FTheNoteTrailPoint& Point = Report.Trail.Add_GetRef(Remembered.Value);
        Point.SecondsAgo = static_cast<float>(Now - Remembered.Key);
    }

#if !NO_LOGGING
    Report.Files.Add(TEXT("game.log"), FPaths::ConvertRelativePathToFull(FGenericPlatformOutputDevices::GetAbsoluteLogFilename()));
#endif

    OnGatherReport().Broadcast(*GetGameInstance(), Report);
}

void UTheNotesReportSubsystem::HandlePicture(const int32 Width, const int32 Height, const TArray<FColor>& Colors)
{
    Picture = Colors;
    PictureSize = FIntPoint(Width, Height);
    bPictureAnswered = true;
}

void UTheNotesReportSubsystem::HandleHdrPicture(const int32 Width, const int32 Height, const TArray<FLinearColor>& Colors)
{
    // scRGB counts 80 nits as one, and a desktop's white in HDR is near 200: divided back, the picture reads as it looked.
    constexpr float DesktopWhite = 200.0f / 80.0f;
    Picture.SetNumUninitialized(Colors.Num());
    for(int32 Index = 0; Index < Colors.Num(); ++Index)
    {
        Picture[Index] = (Colors[Index] / DesktopWhite).GetClamped().ToFColorSRGB();
        Picture[Index].A = 255;
    }
    PictureSize = FIntPoint(Width, Height);
    bPictureAnswered = true;
}

void UTheNotesReportSubsystem::StopListeningForPicture()
{
    if(PictureHandle.IsValid())
    {
        UGameViewportClient::OnScreenshotCaptured().Remove(PictureHandle);
        UGameViewportClient::OnHDRScreenshotCaptured().Remove(HdrPictureHandle);
        PictureHandle.Reset();
        HdrPictureHandle.Reset();
        if(!bPictureAnswered)
        {
            // Nobody listens any more: left asked for, the picture would land in the screenshots folder.
            FScreenshotRequest::Reset();
        }
    }
}

bool UTheNotesReportSubsystem::HandleTick(const float DeltaTime)
{
    const double Now = FPlatformTime::Seconds();
    if(MessageWidget.IsValid() && Now > MessageUntil)
    {
        HideMessage();
    }

    switch(Phase)
    {
        case EPhase::Idle:
            if(Now - LastTrailSeconds >= 1.0)
            {
                LastTrailSeconds = Now;
                RememberTrail();
            }
            break;

        // The window opens here and not from the picture's delegate: that one is called in the middle of drawing.
        case EPhase::Shooting:
            if(bPictureAnswered || Now - ShootingSince > TheNotesReportLocal::PictureWaitSeconds)
            {
                StopListeningForPicture();
                OpenWindow();
            }
            break;

        case EPhase::Writing:
            break;

        case EPhase::Saving:
            if(Saving.IsReady())
            {
                const FString Path = Saving.Get();
                Saving = TFuture<FString>();
                Phase = EPhase::Idle;
                if(Path.IsEmpty())
                {
                    ShowMessage(LOCTEXT("Failed", "The bug report could not be saved: neither the desktop nor the game's own folder can be written to."));
                }
                else if(FPaths::GetPath(Path) == TheNotesReportLocal::FallbackDirectory())
                {
                    ShowMessage(FText::Format(LOCTEXT("SavedElsewhere", "The bug report is saved. Send this file to the developers:\n{0}"), FText::FromString(Path)));
                }
                else
                {
                    ShowMessage(FText::Format(LOCTEXT("Saved", "The bug report is on your desktop. Send this file to the developers:\n{0}"), FText::FromString(FPaths::GetCleanFilename(Path))));
                }
            }
            break;
    }
    return true;
}

void UTheNotesReportSubsystem::RememberTrail()
{
    const UWorld* World = GetWorld();
    const APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController();
    const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
    if(!Pawn || World->IsPaused())
    {
        return;
    }

    FTheNoteTrailPoint Point;
    Point.Location = Pawn->GetActorLocation();
    FVector ViewLocation;
    Player->GetPlayerViewPoint(ViewLocation, Point.View);
    Point.FramesPerSecond = GAverageFPS;
    if(Trail.Num() >= TheNotesReportLocal::TrailPoints)
    {
        Trail.RemoveAt(0);
    }
    Trail.Emplace(FPlatformTime::Seconds(), Point);
}

void UTheNotesReportSubsystem::OpenWindow()
{
    UGameViewportClient* Client = GetGameInstance()->GetGameViewportClient();
    if(!Client)
    {
        Phase = EPhase::Idle;
        return;
    }

    if(APlayerController* Player = GetGameInstance()->GetFirstLocalPlayerController())
    {
        // Their key-ups will go to the window: left pressed, the player walks on by himself afterwards.
        Player->FlushPressedKeys();
    }
    bPausedByReport = !UGameplayStatics::IsGamePaused(this) && UGameplayStatics::SetGamePaused(this, true);

    FSlateApplication& Slate = FSlateApplication::Get();
    FocusBefore = Slate.GetUserFocusedWidget(0);
    CaptureBefore = Client->GetMouseCaptureMode();
    LockBefore = Client->GetMouseLockMode();
    bIgnoreInputBefore = Client->IgnoreInput();
    Client->SetMouseCaptureMode(EMouseCaptureMode::NoCapture);
    Client->SetMouseLockMode(EMouseLockMode::DoNotLock);
    Client->SetIgnoreInput(true);
    Slate.ReleaseAllPointerCapture();

    const TSharedRef<STheNoteReportWindow> NewWindow = SNew(STheNoteReportWindow).OnClosed(FOnTheNoteReportClosed::CreateUObject(this, &UTheNotesReportSubsystem::HandleWindowClosed));
    Window = NewWindow;
    Client->AddViewportWidgetContent(NewWindow, TheNotesReportLocal::WindowZOrder);
    NewWindow->FocusText();
    Phase = EPhase::Writing;
}

void UTheNotesReportSubsystem::CloseWindow()
{
    UGameViewportClient* Client = GetGameInstance()->GetGameViewportClient();
    if(Client && Window.IsValid())
    {
        Client->RemoveViewportWidgetContent(Window.ToSharedRef());

        // Input first, focus after it: the viewport takes the mouse back as it gets the focus, and only if it may.
        Client->SetIgnoreInput(bIgnoreInputBefore);
        Client->SetMouseCaptureMode(CaptureBefore);
        Client->SetMouseLockMode(LockBefore);
        if(const TSharedPtr<SWidget> Focused = FocusBefore.Pin())
        {
            FSlateApplication::Get().SetAllUserFocus(Focused, EFocusCause::SetDirectly);
        }
        else
        {
            FSlateApplication::Get().SetAllUserFocusToGameViewport();
        }
    }
    Window.Reset();
    FocusBefore.Reset();

    if(bPausedByReport)
    {
        UGameplayStatics::SetGamePaused(this, false);
        bPausedByReport = false;
    }
}

void UTheNotesReportSubsystem::HandleWindowClosed(const bool bSave, const FString& Text)
{
    if(Phase != EPhase::Writing)
    {
        return;
    }
    CloseWindow();
    if(!bSave)
    {
        Phase = EPhase::Idle;
        Picture.Empty();
        return;
    }

    Report.Text = Text;
    // The log's last lines are still in memory, and they are the ones about the bug.
    if(GLog)
    {
        GLog->Flush();
    }

    Phase = EPhase::Saving;
    Saving = Async(EAsyncExecution::ThreadPool,
        [Written = MoveTemp(Report), Shot = MoveTemp(Picture), Size = PictureSize, Directory = ResolvedReportsDirectory(), Fallback = TheNotesReportLocal::FallbackDirectory()]()
        {
            const FString Path = WriteArchive(Written, Shot, Size, Directory);
            return Path.IsEmpty() && Fallback != Directory ? WriteArchive(Written, Shot, Size, Fallback) : Path;
        });
}

FString UTheNotesReportSubsystem::WriteArchive(const FTheNoteReport& Report, const TArray<FColor>& Picture, const FIntPoint PictureSize, const FString& Directory)
{
    FTheNoteZip Zip;
    Zip.AddText(FTheNoteReport::TextFileName(), Report.ToText());
    Zip.AddText(FTheNoteReport::JsonFileName(), Report.ToJson());
    if(Picture.Num() > 0 && Picture.Num() == PictureSize.X * PictureSize.Y)
    {
        TArray64<uint8> Png;
        FImageUtils::PNGCompressImageArray(PictureSize.X, PictureSize.Y, Picture, Png);
        Zip.Add(FTheNoteReport::ScreenshotFileName(), Png);
    }
    for(const TPair<FString, FString>& File : Report.TextFiles)
    {
        Zip.AddText(File.Key, File.Value);
    }
    for(const TPair<FString, FString>& File : Report.Files)
    {
        TArray64<uint8> Data;
        if(TheNotesReportLocal::ReadSharedFile(File.Value, Data))
        {
            Zip.Add(File.Key, Data);
        }
        else
        {
            UE_LOG(LogTheNotes, Warning, TEXT("The bug report goes without %s: cannot read %s"), *File.Key, *File.Value);
        }
    }

    // Under another name until it is whole: a zip lying there is always one that can be sent.
    const FString Path = Directory / MakeArchiveName(Report);
    const FString Unfinished = Path + TEXT(".part");
    if(!FFileHelper::SaveArrayToFile(Zip.Finish(), *Unfinished) || !IFileManager::Get().Move(*Path, *Unfinished))
    {
        IFileManager::Get().Delete(*Unfinished, false, true, true);
        UE_LOG(LogTheNotes, Warning, TEXT("Cannot write the bug report %s"), *Path);
        return FString();
    }
    UE_LOG(LogTheNotes, Display, TEXT("Bug report written: %s"), *Path);
    return Path;
}

void UTheNotesReportSubsystem::ShowMessage(const FText& Message)
{
    HideMessage();
    if(UGameViewportClient* Client = GetGameInstance()->GetGameViewportClient())
    {
        MessageWidget = SNew(STheNoteReportMessage).Message(Message);
        MessageUntil = FPlatformTime::Seconds() + TheNotesReportLocal::MessageSeconds;
        Client->AddViewportWidgetContent(MessageWidget.ToSharedRef(), TheNotesReportLocal::WindowZOrder);
    }
}

void UTheNotesReportSubsystem::HideMessage()
{
    if(MessageWidget.IsValid())
    {
        if(UGameViewportClient* Client = GetGameInstance()->GetGameViewportClient())
        {
            Client->RemoveViewportWidgetContent(MessageWidget.ToSharedRef());
        }
        MessageWidget.Reset();
    }
}

#undef LOCTEXT_NAMESPACE

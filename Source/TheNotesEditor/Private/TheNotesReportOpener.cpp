// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotesReportOpener.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "FileUtilities/ZipArchiveReader.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformFileManager.h"
#include "IDesktopPlatform.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "LevelEditorViewport.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SWindow.h"
#include "WorldPartition/LoaderAdapter/LoaderAdapterShape.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionEditorLoaderAdapter.h"

#include "TheNote.h"
#include "TheNoteStore.h"
#include "TheNotesEditorSubsystem.h"
#include "TheNotesReportSubsystem.h"

#define LOCTEXT_NAMESPACE "TheNotesReportOpener"

namespace TheNotesReportOpenerLocal
{
/** How much of the world is loaded around the place of the report, to each side. */
constexpr double LoadedAround = 5000.0;

const TCHAR* ReportCollection = TEXT("Bug report");

bool OpenLevel(const FString& Level, FString& OutError)
{
    const UWorld* World = GEditor->GetEditorWorldContext().World();
    if(World && World->GetPackage()->GetName() == Level)
    {
        return true;
    }

    FString Filename;
    if(!FPackageName::IsValidLongPackageName(Level) || !FPackageName::DoesPackageExist(Level, &Filename))
    {
        OutError = FString::Printf(TEXT("this project has no level %s"), *Level);
        return false;
    }
    if(!FEditorFileUtils::SaveDirtyPackages(/*bPromptUserToSave*/ true, /*bSaveMapPackages*/ true, /*bSaveContentPackages*/ true))
    {
        OutError = TEXT("the open level was not left");
        return false;
    }
    if(!FEditorFileUtils::LoadMap(Filename, false, true))
    {
        OutError = FString::Printf(TEXT("the level %s did not open"), *Level);
        return false;
    }
    return true;
}

/** In a World Partition level nothing stands around the place until its region is loaded. */
void LoadAround(UWorld* World, const FTheNoteReport& Report)
{
    UWorldPartition* Partition = World ? World->GetWorldPartition() : nullptr;
    if(!Partition)
    {
        return;
    }
    FBox Box(ForceInit);
    Box += Report.CameraLocation;
    Box += Report.GetPlace();
    if(UWorldPartitionEditorLoaderAdapter* Adapter = Partition->CreateEditorLoaderAdapter<FLoaderAdapterShape>(World, Box.ExpandBy(LoadedAround), ReportCollection))
    {
        Adapter->GetLoaderAdapter()->SetUserCreated(true);
        Adapter->GetLoaderAdapter()->Load();
    }
}

void ShowWindow(const FTheNoteReport& Report, const TArray<uint8>& Png)
{
    const TSharedRef<SSplitter> Content = SNew(SSplitter);

    TSharedPtr<FSlateDynamicImageBrush> Brush;
    FImage Image;
    if(Png.Num() > 0 && FImageUtils::DecompressImage(Png.GetData(), Png.Num(), Image))
    {
        Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
        const FName Name(*FString::Printf(TEXT("TheNotesReport_%s"), *Report.Id.ToString()));
        Brush = FSlateDynamicImageBrush::CreateWithImageData(Name, FVector2D(Image.SizeX, Image.SizeY), TArray<uint8>(Image.RawData));
        Content->AddSlot().Value(0.68f)[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[SNew(SImage).Image(Brush.Get())]];
    }
    Content->AddSlot().Value(0.32f)[SNew(SMultiLineEditableTextBox).Font(FCoreStyle::GetDefaultFontStyle("Mono", 9)).IsReadOnly(true).AutoWrapText(true).Text(FText::FromString(Report.ToText()))];

    const TSharedRef<SWindow> Window = SNew(SWindow).Title(FText::Format(LOCTEXT("WindowTitle", "Bug report: {0}"), FText::FromString(Report.GetTitle()))).ClientSize(FVector2D(1500.0, 640.0))[Content];
    // The brush is held by the window that shows it, and its texture goes with the window.
    Window->SetOnWindowClosed(FOnWindowClosed::CreateLambda(
        [Brush](const TSharedRef<SWindow>&)
        {
            if(Brush.IsValid())
            {
                Brush->ReleaseResource();
            }
        }));
    FSlateApplication::Get().AddWindow(Window);
}
}

void FTheNotesReportOpener::OpenWithDialog()
{
    IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
    if(!Desktop)
    {
        return;
    }
    TArray<FString> Files;
    const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
    if(!Desktop->OpenFileDialog(Parent, LOCTEXT("PickReport", "Open a bug report").ToString(), UTheNotesReportSubsystem::ResolvedReportsDirectory(), FString(), TEXT("Bug report (*.zip)|*.zip"), EFileDialogFlags::None, Files) || Files.Num() == 0)
    {
        return;
    }

    FString Error;
    if(!Open(Files[0], Error))
    {
        FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("CannotOpen", "This bug report cannot be opened: {0}."), FText::FromString(Error)));
    }
}

bool FTheNotesReportOpener::Open(const FString& ArchivePath, FString& OutError)
{
    using namespace TheNotesReportOpenerLocal;

    UTheNotesEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UTheNotesEditorSubsystem>() : nullptr;
    if(!Subsystem || GEditor->PlayWorld)
    {
        OutError = TEXT("stop the game in the editor first");
        return false;
    }

    FTheNoteReport Report;
    TArray<uint8> Png;
    if(!ReadArchive(ArchivePath, Report, Png, OutError) || !OpenLevel(Report.Level, OutError))
    {
        return false;
    }
    LoadAround(GEditor->GetEditorWorldContext().World(), Report);

    ATheNote* Note = Subsystem->FindNote(Report.Id);
    if(!Note)
    {
        Note = Subsystem->AddNote(MakeRecord(Report));
    }
    if(!Note)
    {
        OutError = TEXT("the note could not be placed in the level");
        return false;
    }
    GEditor->SelectNone(false, true, false);
    GEditor->SelectActor(Note, true, true);

    for(FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
    {
        if(Client && Client->IsPerspective())
        {
            Client->SetViewLocation(Report.CameraLocation);
            Client->SetViewRotation(Report.CameraRotation);
            Client->Invalidate();
        }
    }

    if(!FApp::IsUnattended())
    {
        ShowWindow(Report, Png);
    }
    return true;
}

bool FTheNotesReportOpener::ReadArchive(const FString& ArchivePath, FTheNoteReport& OutReport, TArray<uint8>& OutPicture, FString& OutError)
{
    // The reader takes the handle over and closes it, a broken archive's included.
    IFileHandle* Handle = FPlatformFileManager::Get().GetPlatformFile().OpenRead(*ArchivePath);
    if(!Handle)
    {
        OutError = FString::Printf(TEXT("cannot read %s"), *ArchivePath);
        return false;
    }
    const FZipArchiveReader Reader(Handle);
    TArray<uint8> Json;
    if(!Reader.IsValid() || !Reader.TryReadFile(FTheNoteReport::JsonFileName(), Json))
    {
        OutError = TEXT("the archive has no report.json, so it is not a bug report");
        return false;
    }
    const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Json.GetData()), Json.Num());
    if(!FTheNoteReport::FromJson(FString(Text.Length(), Text.Get()), OutReport, OutError))
    {
        return false;
    }

    OutPicture.Reset();
    if(Reader.GetFileNames().Contains(FTheNoteReport::ScreenshotFileName()))
    {
        Reader.TryReadFile(FTheNoteReport::ScreenshotFileName(), OutPicture);
    }
    return true;
}

FTheNoteRecord FTheNotesReportOpener::MakeRecord(const FTheNoteReport& Report)
{
    FTheNoteRecord Record = FTheNoteStore::MakeRecord(Report.Level, Report.GetPlace());
    Record.Id = Report.Id;
    Record.Title = Report.GetTitle();
    Record.Body = Report.Text.TrimStartAndEnd();
    Record.Collection = TheNotesReportOpenerLocal::ReportCollection;
    Record.bFacing = true;
    Record.FacingYaw = static_cast<float>(Report.CameraRotation.Yaw);
    return Record;
}

#undef LOCTEXT_NAMESPACE

// (c) 2026 Kentron Cowboys. All rights reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

#include "TheNote.h"
#include "TheNoteStore.h"
#include "TheNotesEditorSubsystem.h"
#include "TheNotesReportOpener.h"
#include "TheNotesReportSubsystem.h"
#include "TheNotesSettings.h"
#include "TheNotesViewportLabels.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNotesLeaveTheMapAloneTest, "TheNotes.Editor.NotesNeverDirtyTheMap", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNotesLeaveTheMapAloneTest::RunTest(const FString& Parameters)
{
    UTheNotesEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UTheNotesEditorSubsystem>() : nullptr;
    if(!TestNotNull(TEXT("the notes subsystem exists"), Subsystem))
    {
        return false;
    }

    UWorld* World = GEditor->GetEditorWorldContext().World();
    UPackage* Package = World ? World->GetPackage() : nullptr;
    if(!TestNotNull(TEXT("a level is open"), Package))
    {
        return false;
    }

    const FString Level = Subsystem->GetTrackedLevel();
    if(!TestFalse(TEXT("the open level is tracked"), Level.IsEmpty()))
    {
        return false;
    }

    // The whole point of this test is the delta, so the starting state has to be clean. Something
    // else having dirtied the map before us would otherwise read as our doing.
    Package->SetDirtyFlag(false);

    ATheNote* Note = Subsystem->CreateNoteAt(FVector(1234.0, 5678.0, 90.0));
    ON_SCOPE_EXIT
    {
        if(IsValid(Note) && World)
        {
            World->DestroyActor(Note);
            Subsystem->Flush();
        }
    };

    if(!TestNotNull(TEXT("a note is created"), Note))
    {
        return false;
    }

    // Three independent ways for a note to end up in somebody's commit, and all three have to be
    // shut: living in the map package, living in its own external actor package, or simply being
    // saveable at all.
    TestTrue(TEXT("the note actor is transient"), Note->HasAnyFlags(RF_Transient));
    TestNull(TEXT("the note has no external package"), Note->GetExternalPackage());
    TestFalse(TEXT("creating a note does not dirty the map"), Package->IsDirty());

    Subsystem->Flush();
    const FString File = FTheNoteStore::NoteFilePath(FTheNoteStore::FileOwner(Note->Record), Level, Note->Record.Id);
    TestTrue(TEXT("the note reached its own file"), IFileManager::Get().FileExists(*File));

    FString Untouched;
    FFileHelper::LoadFileToString(Untouched, *File);
    Subsystem->Flush();
    FString AfterIdleFlush;
    FFileHelper::LoadFileToString(AfterIdleFlush, *File);

    // A save that changes nothing must write the same bytes. Stamping every note on every flush
    // turns one dragged marker into a diff across the whole file, and the store stops being
    // reviewable — which is the entire reason the notes are text and not an asset.
    TestEqual(TEXT("a flush with nothing to say changes no bytes"), AfterIdleFlush, Untouched);

    // PostEditMove is what the editor itself calls after a gizmo drag or a transform typed into
    // the details panel, and it is what raises the actor-moved delegate. Moving the actor without
    // it would test a path no developer can take.
    Note->SetActorLocation(FVector(4321.0, 8765.0, 9.0));
    Note->PostEditMove(true);
    Subsystem->Flush();

    TArray<FTheNoteRecord> Written;
    FString Error;
    if(TestTrue(FString::Printf(TEXT("the file reads back: %s"), *Error), FTheNoteStore::LoadFile(File, Written, Error)))
    {
        const FTheNoteRecord* Moved = Written.FindByPredicate([Note](const FTheNoteRecord& Candidate)
        {
            return Candidate.Id == Note->Record.Id;
        });

        if(TestNotNull(TEXT("the moved note is in the file"), Moved))
        {
            TestTrue(TEXT("the move was written"), Moved->Location.Equals(FVector(4321.0, 8765.0, 9.0), 0.01));
        }
    }

    TestFalse(TEXT("moving a note does not dirty the map"), Package->IsDirty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNotesDuplicateIdentityTest, "TheNotes.Editor.ACopiedNoteBecomesItsOwn", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNotesDuplicateIdentityTest::RunTest(const FString& Parameters)
{
    UTheNotesEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UTheNotesEditorSubsystem>() : nullptr;
    UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
    if(!TestNotNull(TEXT("the notes subsystem exists"), Subsystem) || !TestNotNull(TEXT("a level is open"), World))
    {
        return false;
    }

    ATheNote* First = Subsystem->CreateNoteAt(FVector(100.0, 0.0, 0.0));
    ATheNote* Second = Subsystem->CreateNoteAt(FVector(200.0, 0.0, 0.0));
    ON_SCOPE_EXIT
    {
        if(IsValid(First))
        {
            World->DestroyActor(First);
        }
        if(IsValid(Second))
        {
            World->DestroyActor(Second);
        }
        Subsystem->Flush();
    };

    if(!TestNotNull(TEXT("the first note exists"), First) || !TestNotNull(TEXT("the second note exists"), Second))
    {
        return false;
    }

    First->Record.Title = TEXT("Original");
    Second->Record.Title = TEXT("Copy");

    // What Ctrl+W leaves behind: a second actor carrying the first one's identity. Nothing in the
    // editor prevents it, and without a fix one of the two notes never reaches the file.
    Second->Record.Id = First->Record.Id;
    Subsystem->Flush();

    TestTrue(TEXT("the copy was given an identity of its own"), Second->Record.Id != First->Record.Id);

    // Each note stands in a file of its own; the copy, given an identity of its own, in another.
    const TArray<FTheNoteRecord> Written = FTheNoteStore::LoadLevel(Subsystem->GetTrackedLevel());
    TestTrue(TEXT("the copy has a file of its own"),
        IFileManager::Get().FileExists(*FTheNoteStore::NoteFilePath(FTheNoteStore::FileOwner(Second->Record), Subsystem->GetTrackedLevel(), Second->Record.Id)));

    const bool bHasOriginal = Written.ContainsByPredicate([](const FTheNoteRecord& R) { return R.Title == TEXT("Original"); });
    const bool bHasCopy = Written.ContainsByPredicate([](const FTheNoteRecord& R) { return R.Title == TEXT("Copy"); });
    TestTrue(TEXT("both notes survived the save"), bHasOriginal && bHasCopy);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNotesPanelMeasureTest, "TheNotes.Editor.PanelFitsItsText", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNotesPanelMeasureTest::RunTest(const FString& Parameters)
{
    // -nullrhi cannot draw, but it can shape text, and the panel size is laid out by the same code
    // that draws it. A screen-filling black rectangle shipped because the two disagreed, and this
    // is the half of that failure a headless run can still catch.
    const TArray<FString> Body = { TEXT("Bla-bla-bla-bla"), TEXT("Bla-bla-bla-bla") };
    const FVector2D Size = FTheNotesViewportLabels::MeasurePanel(TEXT("Note title"), Body, TEXT("JefeKabanizzer"));

    if(!TestTrue(TEXT("the panel has a size at all"), Size.X > 0.0 && Size.Y > 0.0))
    {
        return false;
    }

    // Generous bounds on purpose: this is not pinning a layout, it is catching a panel measured in
    // the wrong units. The one that shipped was over five hundred by five hundred for this content.
    TestTrue(FString::Printf(TEXT("width is sane, got %.0f"), Size.X), Size.X > 60.0 && Size.X < 400.0);
    TestTrue(FString::Printf(TEXT("height is sane, got %.0f"), Size.Y), Size.Y > 60.0 && Size.Y < 260.0);

    const FVector2D Empty = FTheNotesViewportLabels::MeasurePanel(FString(), TArray<FString>(), FString());
    TestTrue(TEXT("nothing to say draws no box"), Empty.IsZero());

    const FVector2D Longer = FTheNotesViewportLabels::MeasurePanel(TEXT("Note title"), { TEXT("Bla"), TEXT("Bla"), TEXT("Bla"), TEXT("Bla") }, TEXT("JefeKabanizzer"));
    TestTrue(TEXT("more lines make a taller panel"), Longer.Y > Size.Y);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTheNotesReportArchiveTest, "TheNotes.Editor.AReportsArchiveOpensAsANoteInItsLevel", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FTheNotesReportArchiveTest::RunTest(const FString& Parameters)
{
    UTheNotesEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UTheNotesEditorSubsystem>() : nullptr;
    if(!TestNotNull(TEXT("the notes subsystem exists"), Subsystem) || !TestFalse(TEXT("the open level is tracked"), Subsystem->GetTrackedLevel().IsEmpty()))
    {
        return false;
    }

    const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("TheNotesTests") / FGuid::NewGuid().ToString());
    ON_SCOPE_EXIT
    {
        IFileManager::Get().DeleteDirectory(*Directory, false, true);
    };

    FTheNoteReport Written;
    Written.Id = FGuid::NewGuid();
    Written.Text = TEXT("\u0417\u0430\u0441\u0442\u0440\u044f\u043b \u0432 \u0434\u0432\u0435\u0440\u0438");
    Written.CreatedUtc = FDateTime::UtcNow();
    Written.Level = Subsystem->GetTrackedLevel();
    Written.CameraLocation = FVector(100.0, 200.0, 300.0);
    Written.TextFiles.Add(TEXT("system.txt"), TEXT("this computer"));
    // A file nobody can read costs the report that file, not the report.
    Written.Files.Add(TEXT("gone.log"), Directory / TEXT("no-such-file.log"));
    AddExpectedMessage(TEXT("goes without gone.log"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

    TArray<FColor> Picture;
    Picture.Init(FColor(10, 200, 30), 64 * 32);
    const FString Archive = UTheNotesReportSubsystem::WriteArchive(Written, Picture, FIntPoint(64, 32), Directory);
    if(!TestTrue(TEXT("the archive is written"), IFileManager::Get().FileExists(*Archive)))
    {
        return false;
    }

    FTheNoteReport Read;
    TArray<uint8> Png;
    FString Error;
    if(!TestTrue(TEXT("the archive reads back"), FTheNotesReportOpener::ReadArchive(Archive, Read, Png, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("its text"), Read.Text, Written.Text);
    FImage Image;
    TestTrue(TEXT("its picture"), FImageUtils::DecompressImage(Png.GetData(), Png.Num(), Image) && Image.SizeX == 64 && Image.SizeY == 32);

    ON_SCOPE_EXIT
    {
        Subsystem->DeleteNote(Written.Id);
        Subsystem->Flush();
    };
    TestTrue(TEXT("it opens"), FTheNotesReportOpener::Open(Archive, Error));
    ATheNote* Note = Subsystem->FindNote(Written.Id);
    if(TestNotNull(TEXT("its note stands in the level"), Note))
    {
        TestEqual(TEXT("the note says what was written"), Note->Record.Body, Written.Text);
        TestTrue(TEXT("where it happened"), Note->GetActorLocation().Equals(Written.CameraLocation, 0.1));
    }
    const int32 Notes = Subsystem->GetLevelNotes().Num();
    TestTrue(TEXT("it opens again"), FTheNotesReportOpener::Open(Archive, Error));
    TestEqual(TEXT("and stays one note"), Subsystem->GetLevelNotes().Num(), Notes);

    TestFalse(TEXT("a file that is no report is refused"), FTheNotesReportOpener::Open(Directory / TEXT("none.zip"), Error));
    return true;
}

#endif

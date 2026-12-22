// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotesEditorSubsystem.h"

#include "ContentBrowserModule.h"
#include "DirectoryWatcherModule.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "IContentBrowserSingleton.h"
#include "IDirectoryWatcher.h"
#include "ScopedTransaction.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/Engine.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Engine/Selection.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#include "TheNote.h"
#include "TheNoteCodes.h"
#include "TheNotePath.h"
#include "TheNoteStore.h"
#include "TheNotesModule.h"
#include "TheNotesSettings.h"

namespace TheNotesEditorSubsystemLocal
{
// Long enough that dragging a note across the viewport is one write rather than one per frame,
// short enough that a developer who alt-tabs to look at the file finds it already correct.
static constexpr float FlushDelaySeconds = 0.75f;

}

void UTheNotesEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    MapOpenedHandle = FEditorDelegates::OnMapOpened.AddUObject(this, &UTheNotesEditorSubsystem::HandleMapOpened);
    MapLoadHandle = FEditorDelegates::OnMapLoad.AddUObject(this, &UTheNotesEditorSubsystem::HandleMapLoad);
    UndoRedoHandle = FEditorDelegates::PostUndoRedo.AddUObject(this, &UTheNotesEditorSubsystem::HandleUndoRedo);
    PropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddUObject(this, &UTheNotesEditorSubsystem::HandleObjectPropertyChanged);

    if(GEngine)
    {
        ActorMovedHandle = GEngine->OnActorMoved().AddUObject(this, &UTheNotesEditorSubsystem::HandleActorMoved);
        ActorDeletedHandle = GEngine->OnLevelActorDeleted().AddUObject(this, &UTheNotesEditorSubsystem::HandleActorDeleted);
    }

    TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UTheNotesEditorSubsystem::HandleTick), TheNotesEditorSubsystemLocal::FlushDelaySeconds);

    StartWatchingStore();
}

void UTheNotesEditorSubsystem::Deinitialize()
{
    // The last write happens here rather than being left to the ticker: an editor closing does not
    // tick again, and the alternative is losing whatever was changed in the last second of a session.
    // Only what is pending: an editor that changed nothing must not write its picture of the files over
    // what others wrote since (a headless editor closing used to).
    if(bDirty)
    {
        Flush();
    }

    StopWatchingStore();
    FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
    FEditorDelegates::OnMapOpened.Remove(MapOpenedHandle);
    FEditorDelegates::OnMapLoad.Remove(MapLoadHandle);
    FEditorDelegates::PostUndoRedo.Remove(UndoRedoHandle);
    FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChangedHandle);
    if(GEngine)
    {
        GEngine->OnActorMoved().Remove(ActorMovedHandle);
        GEngine->OnLevelActorDeleted().Remove(ActorDeletedHandle);
    }

    Super::Deinitialize();
}

UWorld* UTheNotesEditorSubsystem::EditorWorld() const
{
    return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
}

FString UTheNotesEditorSubsystem::LevelPackageNameOf(const UWorld* World)
{
    const UPackage* Package = World ? World->GetPackage() : nullptr;
    return Package ? Package->GetName() : FString();
}

TArray<ATheNote*> UTheNotesEditorSubsystem::GetLevelNotes() const
{
    TArray<ATheNote*> Notes;
    UWorld* World = EditorWorld();
    if(!World)
    {
        return Notes;
    }

    for(TActorIterator<ATheNote> It(World); It; ++It)
    {
        if(IsValid(*It))
        {
            Notes.Add(*It);
        }
    }
    return Notes;
}

void UTheNotesEditorSubsystem::HandleMapOpened(const FString& Filename, bool bAsTemplate)
{
    ReloadFromStore();
}

void UTheNotesEditorSubsystem::HandleMapLoad(const FString& Filename, FCanLoadMap& OutCanLoadMap)
{
    if(bDirty)
    {
        Flush();
    }
}

void UTheNotesEditorSubsystem::HandleActorMoved(AActor* Actor)
{
    if(!bApplyingStore && Cast<ATheNote>(Actor))
    {
        MarkDirty();
    }
}

void UTheNotesEditorSubsystem::HandleActorDeleted(AActor* Actor)
{
    if(!bApplyingStore && Cast<ATheNote>(Actor))
    {
        MarkDirty();
    }
}

void UTheNotesEditorSubsystem::HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& Event)
{
    // The path's spline is edited as a component, and its changes are announced on the component.
    const UObject* Owner = Object && Cast<UActorComponent>(Object) ? Object->GetOuter() : Object;
    if(!bApplyingStore && Cast<ATheNote>(Owner))
    {
        // A code written by hand that another note of the level already carries: said at once, since the older
        // note keeps it at the next pass of codes.
        if(Event.GetPropertyName() == GET_MEMBER_NAME_CHECKED(FTheNoteRecord, Code))
        {
            const ATheNote* Edited = Cast<ATheNote>(Owner);
            for(const ATheNote* Other : GetLevelNotes())
            {
                if(Other != Edited && !Edited->Record.Code.IsEmpty() && Other->Record.Code == Edited->Record.Code)
                {
                    UE_LOG(LogTheNotes, Warning, TEXT("The code %s is already \"%s\"'s; codes repeat until one is changed"), *Edited->Record.Code, *Other->Record.Title);
                    FNotificationInfo Info(FText::Format(NSLOCTEXT("TheNotes", "CodeTaken", "{0} is already the code of \"{1}\""), FText::FromString(Edited->Record.Code), FText::FromString(Other->Record.Title)));
                    Info.ExpireDuration = 5.0f;
                    FSlateNotificationManager::Get().AddNotification(Info);
                    break;
                }
            }
        }
        MarkDirty();
        return;
    }

    // A note is built from the settings at spawn — its sprite most of all, whose colour is baked into the
    // pixels. Standing actors would otherwise keep the old look until the map was opened again, which
    // reads as a setting that does nothing.
    if(Cast<UTheNotesSettings>(Object))
    {
        bReloadRequested = true;
    }
}

void UTheNotesEditorSubsystem::HandleUndoRedo()
{
    // Undo can have restored a deleted note or removed a created one, and neither raises the actor
    // delegates. The set is read from the world at flush time, so saying "dirty" is the whole fix.
    MarkDirty();
}

bool UTheNotesEditorSubsystem::HandleTick(float DeltaTime)
{
    // Also the retry: the directory may not have existed at startup, and the setting naming it can
    // change while the editor runs.
    StartWatchingStore();

    const FString CurrentLevel = LevelPackageNameOf(EditorWorld());

    // The editor already has a map open when this subsystem is created, and that map arrives
    // through no delegate at all. The first tick that sees a world is the load for it.
    if(!CurrentLevel.IsEmpty() && CurrentLevel != TrackedLevel)
    {
        ReloadFromStore();
        return true;
    }

    if(bExternalChange)
    {
        // Local changes go out first - merged into the files, not over them - then what others wrote is taken in.
        bExternalChange = false;
        if(bDirty)
        {
            Flush();
        }
        ApplyExternalChanges();
        return true;
    }

    if(bDirty)
    {
        Flush();
        return true;
    }

    if(bReloadRequested)
    {
        bReloadRequested = false;
        ReloadFromStore();
    }
    return true;
}

void UTheNotesEditorSubsystem::HandleStoreDirectoryChanged(const TArray<FFileChangeData>& Changes)
{
    // Every change is looked at, our own writes too: comparing the files with what stands is cheap, and an event
    // thrown away because it came soon after a write of ours was another editor's change lost (2026-12-01).
    bExternalChange = true;
}

void UTheNotesEditorSubsystem::StartWatchingStore()
{
    const FString Directory = UTheNotesSettings::ResolvedNotesDirectory();
    if(Directory == WatchedDirectory)
    {
        return;
    }

    StopWatchingStore();

    if(!IFileManager::Get().DirectoryExists(*Directory))
    {
        return;
    }

    FDirectoryWatcherModule& Module = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher"));
    IDirectoryWatcher* Watcher = Module.Get();
    if(!Watcher)
    {
        return;
    }

    // Default flags: files only, subdirectories included — which is the store's own shape, one
    // directory per author under the root.
    const bool bRegistered = Watcher->RegisterDirectoryChangedCallback_Handle(Directory, IDirectoryWatcher::FDirectoryChanged::CreateUObject(this, &UTheNotesEditorSubsystem::HandleStoreDirectoryChanged), StoreWatcherHandle);

    if(!bRegistered)
    {
        UE_LOG(LogTheNotes, Warning, TEXT("Cannot watch '%s' for changes; notes arriving from source control will need TheNotes.Reload"), *Directory);
        return;
    }

    WatchedDirectory = Directory;
}

void UTheNotesEditorSubsystem::StopWatchingStore()
{
    if(WatchedDirectory.IsEmpty())
    {
        return;
    }

    FDirectoryWatcherModule* Module = FModuleManager::GetModulePtr<FDirectoryWatcherModule>(TEXT("DirectoryWatcher"));
    IDirectoryWatcher* Watcher = Module ? Module->Get() : nullptr;
    if(Watcher)
    {
        Watcher->UnregisterDirectoryChangedCallback_Handle(WatchedDirectory, StoreWatcherHandle);
    }

    WatchedDirectory.Reset();
    StoreWatcherHandle.Reset();
}

void UTheNotesEditorSubsystem::Reload()
{
    ReloadFromStore();
}

void UTheNotesEditorSubsystem::MarkDirty()
{
    bDirty = true;
}

void UTheNotesEditorSubsystem::DespawnAll()
{
    UWorld* World = EditorWorld();
    if(!World)
    {
        return;
    }

    TGuardValue<bool> Applying(bApplyingStore, true);
    for(ATheNote* Note : GetLevelNotes())
    {
        World->DestroyActor(Note);
    }
}

ATheNote* UTheNotesEditorSubsystem::SpawnFor(const FTheNoteRecord& Record)
{
    UWorld* World = EditorWorld();
    if(!World)
    {
        return nullptr;
    }

    FActorSpawnParameters Parameters;

    // RF_Transient is what keeps the note out of the .umap and out of World Partition's external
    // actors; RF_Transactional is what keeps Ctrl+Z working on it. The engine's default is the
    // second alone, so writing the first without the second silently costs undo.
    Parameters.ObjectFlags = RF_Transient | RF_Transactional;
    Parameters.bCreateActorPackage = false;
    Parameters.bNoFail = true;
    Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    const TSubclassOf<ATheNote> NoteClass = Record.IsPath() ? TSubclassOf<ATheNote>(ATheNotePath::StaticClass()) : UTheNotesSettings::ResolvedNoteActorClass();
    ATheNote* Note = World->SpawnActor<ATheNote>(NoteClass, FTransform(Record.Location), Parameters);
    if(!Note)
    {
        return nullptr;
    }

#if WITH_EDITOR
    // A note is a landmark: it has to be visible from wherever the developer is looking, not only
    // from inside the World Partition cell it happens to stand in.
    Note->SetIsSpatiallyLoaded(false);
#endif

    Note->ApplyRecord(Record);
    return Note;
}

void UTheNotesEditorSubsystem::ReloadFromStore()
{
    UWorld* World = EditorWorld();
    const FString LevelName = LevelPackageNameOf(World);

    // Anything pending belongs to the level being left, and the tracked level is what says where to
    // write it. Flushing after the switch would file the old level's notes under the new one.
    if(bDirty && !TrackedLevel.IsEmpty())
    {
        Flush();
    }

    DespawnAll();
    TrackedLevel = LevelName;
    KnownAuthors.Reset();
    bDirty = false;

    if(TrackedLevel.IsEmpty())
    {
        NotesChanged.Broadcast();
        return;
    }

    TGuardValue<bool> Applying(bApplyingStore, true);
    const TArray<FTheNoteRecord> Records = FTheNoteStore::LoadLevel(TrackedLevel);
    Known.Reset();
    for(const FTheNoteRecord& Record : Records)
    {
        KnownAuthors.Add(FTheNoteStore::FileOwner(Record));
        Known.Add(Record.Id, Record);
        SpawnFor(Record);
    }

    UE_LOG(LogTheNotes, Log, TEXT("%s: %d note(s) from %d author(s)"), *TrackedLevel, Records.Num(), KnownAuthors.Num());
    NotesChanged.Broadcast();
}

void UTheNotesEditorSubsystem::ApplyExternalChanges()
{
    if(TrackedLevel.IsEmpty() || LevelPackageNameOf(EditorWorld()) != TrackedLevel)
    {
        return;
    }

    const TArray<FTheNoteRecord> Records = FTheNoteStore::LoadLevel(TrackedLevel);
    TMap<FGuid, const FTheNoteRecord*> InFiles;
    for(const FTheNoteRecord& Record : Records)
    {
        InFiles.Add(Record.Id, &Record);
    }

    TGuardValue<bool> Applying(bApplyingStore, true);
    int32 Updated = 0;
    int32 Spawned = 0;
    int32 Removed = 0;
    TSet<FGuid> Standing;
    for(ATheNote* Note : GetLevelNotes())
    {
        Standing.Add(Note->Record.Id);
        const FTheNoteRecord* FromFile = InFiles.FindRef(Note->Record.Id);
        const FTheNoteRecord* WasKnown = Known.Find(Note->Record.Id);
        const bool bChangedHere = !WasKnown || !WasKnown->EqualsIgnoringStamps(Note->ToRecord());
        if(!FromFile)
        {
            // Gone from the files: someone deleted it - unless it is new here and simply not written yet.
            if(WasKnown && !bChangedHere)
            {
                EditorWorld()->DestroyActor(Note);
                ++Removed;
            }
            continue;
        }
        if(!bChangedHere && !FromFile->EqualsIgnoringStamps(Note->ToRecord()))
        {
            Note->ApplyRecord(*FromFile);
            Note->RerunConstructionScripts();
            ++Updated;
        }
    }
    for(const FTheNoteRecord& Record : Records)
    {
        KnownAuthors.Add(FTheNoteStore::FileOwner(Record));
        if(!Standing.Contains(Record.Id))
        {
            SpawnFor(Record);
            ++Spawned;
        }
    }

    Known.Reset();
    for(const FTheNoteRecord& Record : Records)
    {
        Known.Add(Record.Id, Record);
    }
    if(Updated + Spawned + Removed > 0)
    {
        UE_LOG(LogTheNotes, Log, TEXT("%s: taken from the files - %d changed, %d new, %d gone"), *TrackedLevel, Updated, Spawned, Removed);
        NotesChanged.Broadcast();
    }
}

void UTheNotesEditorSubsystem::Flush()
{
    // Unconditional on purpose: a method called Flush that quietly does nothing is how a change
    // reaches disk only sometimes. The dirty flag is the ticker's business — it decides when to
    // call this — and nothing that happens below writes a byte that was not going to change anyway.
    bDirty = false;
    if(TrackedLevel.IsEmpty())
    {
        return;
    }

    // The notes are read from the world, so a world that is no longer the tracked level's would read as "every note
    // deleted" and empty its files (2026-12-01: a map opened right after an edit deleted the scenario file).
    if(LevelPackageNameOf(EditorWorld()) != TrackedLevel)
    {
        UE_LOG(LogTheNotes, Warning, TEXT("Not writing %s: the open world is another level; its notes are no longer standing"), *TrackedLevel);
        return;
    }

    TMap<FString, TArray<FTheNoteRecord>> ByAuthor;
    TSet<FGuid> Seen;

    for(ATheNote* Note : GetLevelNotes())
    {
        // Ctrl+W copies a note's identity along with everything else, and two notes sharing one id
        // are one note as far as the store is concerned: the second silently replaces the first on
        // the next read. Re-signing here is what turns a copy into a note of its own. The new
        // identity is written back onto the actor, because the actor is what the next flush reads.
        if(!Note->Record.Id.IsValid() || Seen.Contains(Note->Record.Id))
        {
            Note->Record.Id = FGuid::NewGuid();
            Note->Record.CreatedAt = FDateTime::UtcNow();
            Note->Record.UpdatedAt = Note->Record.CreatedAt;
        }
        if(Note->Record.Author.IsEmpty())
        {
            Note->Record.Author = UTheNotesUserSettings::ResolvedAuthorName();
        }

        // A kind that signs its notes with a name of its own signs every one of them, the ones written before it did too.
        if(const FTheNoteKind* Kind = UTheNotesSettings::FindKind(Note->Record.Kind); Kind && !Kind->Author.IsEmpty())
        {
            Note->Record.Author = Kind->Author;
        }
        Note->Record.Level = TrackedLevel;
        Seen.Add(Note->Record.Id);
        ResolveLinks(*Note);

        // Grouped by the file the note lives in: its author's, or its kind's shared one.
        FTheNoteRecord Record = Note->ToRecord();
        const FString Owner = FTheNoteStore::FileOwner(Record);
        KnownAuthors.Add(Owner);
        ByAuthor.FindOrAdd(Owner).Add(MoveTemp(Record));
    }

    for(const FString& Author : KnownAuthors)
    {
        TArray<FTheNoteRecord>* Records = ByAuthor.Find(Author);

        // What the files say now: the older single file of the level if it is still there, then a file per note. A file
        // that is there and cannot be read is half-written by someone else: this author's notes are left alone this
        // round and tried again, never replaced by what stands here.
        const FString Single = FTheNoteStore::FilePath(Author, TrackedLevel);
        TArray<FTheNoteRecord> Previous;
        TMap<FGuid, FString> PreviousFile;
        bool bUnreadable = false;
        for(const FString& File : FTheNoteStore::AuthorFilesForLevel(Author, TrackedLevel))
        {
            TArray<FTheNoteRecord> InFile;
            FString ReadError;
            if(!FTheNoteStore::LoadFile(File, InFile, ReadError))
            {
                UE_LOG(LogTheNotes, Warning, TEXT("%s; not written this time"), *ReadError);
                bUnreadable = true;
                break;
            }
            for(FTheNoteRecord& Record : InFile)
            {
                PreviousFile.Add(Record.Id, File);
                Previous.Add(MoveTemp(Record));
            }
        }
        if(bUnreadable)
        {
            bDirty = true;
            continue;
        }

        // Merged, not overwritten: a note in the files this editor never had was added by someone else and stays; a
        // note this editor has not changed since it last read the files takes the files' version.
        TArray<FTheNoteRecord> Merged = Records ? *Records : TArray<FTheNoteRecord>();
        for(FTheNoteRecord& Candidate : Merged)
        {
            const FTheNoteRecord* WasKnown = Known.Find(Candidate.Id);
            const FTheNoteRecord* InFile = Previous.FindByPredicate([&Candidate](const FTheNoteRecord& Existing) { return Existing.Id == Candidate.Id; });
            if(WasKnown && InFile && WasKnown->EqualsIgnoringStamps(Candidate) && !InFile->EqualsIgnoringStamps(Candidate))
            {
                Candidate = *InFile;
                bExternalChange = true;
            }
        }
        for(const FTheNoteRecord& Existing : Previous)
        {
            const bool bHere = Merged.ContainsByPredicate([&Existing](const FTheNoteRecord& Each) { return Each.Id == Existing.Id; });
            if(!bHere && !Known.Contains(Existing.Id))
            {
                Merged.Add(Existing);
                bExternalChange = true;
            }
        }

        // Each note to its own file. What the file already says decides whether the note is new or changed: reading it
        // back is what keeps UpdatedAt still on the notes nobody touched, and a note that did not change is not written
        // at all, so a save that changes nothing touches no file. A note still in the older single file is written out
        // to its own whatever it says, and the single file goes once every one of its notes stands in its own.
        int32 Failed = 0;
        TSet<FGuid> Kept;
        for(FTheNoteRecord& Candidate : Merged)
        {
            Kept.Add(Candidate.Id);
            const FTheNoteRecord* Before = Previous.FindByPredicate([&Candidate](const FTheNoteRecord& Existing) { return Existing.Id == Candidate.Id; });
            const FString Path = FTheNoteStore::NoteFilePath(Author, TrackedLevel, Candidate.Id);
            const FString* From = PreviousFile.Find(Candidate.Id);
            const bool bInOwnFile = From && *From == Path;

            // A note the files have never seen keeps the stamps it was created with, so a fresh note reads "written and
            // last changed at the same moment" rather than showing an edit it never had.
            if(Before)
            {
                const bool bChanged = !Before->EqualsIgnoringStamps(Candidate);
                Candidate.CreatedAt = Before->CreatedAt;
                Candidate.UpdatedAt = bChanged ? FDateTime::UtcNow() : Before->UpdatedAt;
                if(!bChanged && bInOwnFile)
                {
                    continue;
                }
            }

            FString Error;
            if(!FTheNoteStore::SaveFile(Path, Author, TrackedLevel, {Candidate}, Error))
            {
                UE_LOG(LogTheNotes, Error, TEXT("%s"), *Error);
                ++Failed;
            }
        }

        // A note deleted here loses its file; a note's file only - another note's stays whatever happened to it.
        for(const FTheNoteRecord& Existing : Previous)
        {
            const FString* From = PreviousFile.Find(Existing.Id);
            if(Kept.Contains(Existing.Id) || !From || *From == Single)
            {
                continue;
            }
            FString Error;
            if(!FTheNoteStore::DeleteFile(*From, Error))
            {
                UE_LOG(LogTheNotes, Error, TEXT("%s"), *Error);
                ++Failed;
            }
        }
        if(Failed == 0)
        {
            FString Error;
            if(!FTheNoteStore::DeleteFile(Single, Error))
            {
                UE_LOG(LogTheNotes, Error, TEXT("%s"), *Error);
                ++Failed;
            }
        }

        // A level directory with no note left is removed rather than kept empty: nobody tidies an empty directory.
        TArray<FString> Left;
        IFileManager::Get().FindFiles(Left, *(FTheNoteStore::LevelDirectory(Author, TrackedLevel) / TEXT("*")), true, true);
        if(Left.IsEmpty())
        {
            IFileManager::Get().DeleteDirectory(*FTheNoteStore::LevelDirectory(Author, TrackedLevel), false, false);
        }

        if(Failed > 0)
        {
            bDirty = true;
            continue;
        }

        // What is on disk now is what this editor knows; a note deleted here is forgotten.
        for(const FTheNoteRecord& Existing : Previous)
        {
            Known.Remove(Existing.Id);
        }
        for(const FTheNoteRecord& Written : Merged)
        {
            Known.Add(Written.Id, Written);
        }
    }

    LastSelfWriteSeconds = FPlatformTime::Seconds();
    NotesChanged.Broadcast();
}

void UTheNotesEditorSubsystem::ResolveLinks(ATheNote& Note) const
{
    for(FTheNoteLink& Link : Note.Record.Links)
    {
        // A note picked as a target is an actor that is rebuilt at every load, its path with it, so the link is
        // turned into a link to that note's identity, which lasts.
        AActor* Target = Link.Actor.Get();
        if(const ATheNote* TargetNote = Cast<ATheNote>(Target))
        {
            Link.Note = TargetNote->Record.Id;
            Link.Actor.Reset();
            Link.ActorGuid.Invalidate();
        }

        if(Link.PointsAtNote())
        {
            const ATheNote* Found = FindNote(Link.Note);
            if(Found)
            {
                Link.TargetLocation = Found->GetActorLocation();
                if(Link.Label.IsEmpty())
                {
                    Link.Label = Found->Record.Title;
                }
            }
            continue;
        }

        if(Target)
        {
            Link.ActorGuid = Target->GetActorGuid();
            Link.TargetLocation = Target->GetActorLocation();
            if(Link.Label.IsEmpty())
            {
                Link.Label = Target->GetActorLabel();
            }
        }
    }
}

ATheNote* UTheNotesEditorSubsystem::FindNote(const FGuid& Id) const
{
    for(ATheNote* Note : GetLevelNotes())
    {
        if(Note->Record.Id == Id)
        {
            return Note;
        }
    }
    return nullptr;
}

AActor* UTheNotesEditorSubsystem::ResolveLinkTarget(const FTheNoteLink& Link) const
{
    if(Link.PointsAtNote())
    {
        return FindNote(Link.Note);
    }
    if(AActor* Loaded = Link.Actor.Get())
    {
        return Loaded;
    }

    // The path names the actor by its object name, which a level designer never sees and never changes; the
    // identity is the second way to it, for an actor that was re-created under another name.
    UWorld* World = EditorWorld();
    if(!World || !Link.ActorGuid.IsValid())
    {
        return nullptr;
    }
    for(TActorIterator<AActor> It(World); It; ++It)
    {
        if(It->GetActorGuid() == Link.ActorGuid)
        {
            return *It;
        }
    }
    return nullptr;
}

ATheNote* UTheNotesEditorSubsystem::CreateNoteAt(const FVector& Location)
{
    return CreateNoteOfKind(Location, NAME_None, NAME_None);
}

ATheNote* UTheNotesEditorSubsystem::CreatePath(const TArray<FVector>& Corners, const FName Kind, const FName Folder)
{
    if(Corners.Num() < 2)
    {
        UE_LOG(LogTheNotes, Warning, TEXT("Cannot create a path with %d corner(s): it needs two"), Corners.Num());
        return nullptr;
    }

    TArray<FTheNotePathPoint> Path;
    for(const FVector& Corner : Corners)
    {
        FTheNotePathPoint Point;
        Point.Location = Corner;
        Path.Add(Point);
    }
    return CreateNoteOfKind(Corners[0], Kind, Folder, &Path);
}

ATheNote* UTheNotesEditorSubsystem::CreateNoteOfKind(const FVector& Location, const FName Kind, const FName Folder, const TArray<FTheNotePathPoint>* Path)
{
    UWorld* World = EditorWorld();
    if(!World)
    {
        return nullptr;
    }

    if(TrackedLevel.IsEmpty())
    {
        TrackedLevel = LevelPackageNameOf(World);
    }
    if(TrackedLevel.IsEmpty())
    {
        UE_LOG(LogTheNotes, Warning, TEXT("Cannot create a note: no level is open"));
        return nullptr;
    }

    const FTheNoteKind* KindInfo = UTheNotesSettings::FindKind(Kind);
    const FText What = KindInfo && !KindInfo->DisplayName.IsEmpty() ? KindInfo->DisplayName : NSLOCTEXT("TheNotes", "DevNote", "DEV Note");
    const FScopedTransaction Transaction(FText::Format(NSLOCTEXT("TheNotes", "CreateNoteOfKind", "Create {0}"), What));

    // What the note is ABOUT, when the answer is on screen and selected. A coordinate says where a
    // problem is and not what it is attached to, and the actor's own label is the cheapest way to carry
    // that: it is a title the author can then rewrite, not a reference that can dangle.
    FString Subject;
    if(GEditor)
    {
        TArray<AActor*> Selected;
        GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
        if(Selected.Num() == 1 && !Selected[0]->IsA<ATheNote>())
        {
            Subject = Selected[0]->GetActorLabel();
        }
    }

    ATheNote* Note = nullptr;
    {
        TGuardValue<bool> Applying(bApplyingStore, true);
        FTheNoteRecord Record = FTheNoteStore::MakeRecord(TrackedLevel, Location);
        Record.Title = Subject;
        Record.Kind = Kind;
        Record.Folder = Folder;
        if(KindInfo && !KindInfo->Author.IsEmpty())
        {
            Record.Author = KindInfo->Author;
        }
        if(Path)
        {
            Record.Path = *Path;
        }
        // A kind that codes its notes gives the new one the next free code of its prefix at once.
        const FString Prefix = FTheNoteCodes::PrefixOf(Kind);
        if(!Prefix.IsEmpty())
        {
            TArray<const FTheNoteRecord*> Others;
            for(const ATheNote* Other : GetLevelNotes())
            {
                if(FTheNoteCodes::PrefixOf(Other->Record.Kind) == Prefix)
                {
                    Others.Add(&Other->Record);
                }
            }
            Record.Code = FTheNoteCodes::Next(Others, Prefix);
        }
        Note = SpawnFor(Record);
    }
    if(!Note)
    {
        return nullptr;
    }

    KnownAuthors.Add(FTheNoteStore::FileOwner(Note->Record));

    if(GEditor)
    {
        GEditor->SelectNone(false, true, false);
        GEditor->SelectActor(Note, true, true);
    }

    MarkDirty();
    return Note;
}

ATheNote* UTheNotesEditorSubsystem::AddNote(const FTheNoteRecord& Record)
{
    if(!EditorWorld() || !Record.IsValidRecord() || Record.Level != LevelPackageNameOf(EditorWorld()))
    {
        UE_LOG(LogTheNotes, Warning, TEXT("Cannot add the note '%s': its level %s is not the open one"), *Record.Title, *Record.Level);
        return nullptr;
    }
    TrackedLevel = Record.Level;

    const FScopedTransaction Transaction(NSLOCTEXT("TheNotes", "AddNote", "Add DEV Note"));
    ATheNote* Note = nullptr;
    {
        TGuardValue<bool> Applying(bApplyingStore, true);
        Note = SpawnFor(Record);
    }
    if(!Note)
    {
        return nullptr;
    }
    KnownAuthors.Add(FTheNoteStore::FileOwner(Note->Record));
    if(GEditor)
    {
        GEditor->SelectNone(false, true, false);
        GEditor->SelectActor(Note, true, true);
    }
    MarkDirty();
    return Note;
}

int32 UTheNotesEditorSubsystem::AssignCodes()
{
    // One pass a prefix: kinds of one prefix count together, whatever their names.
    TMap<FString, TArray<ATheNote*>> ByPrefix;
    for(ATheNote* Note : GetLevelNotes())
    {
        const FString Prefix = FTheNoteCodes::PrefixOf(Note->Record.Kind);
        if(!Prefix.IsEmpty())
        {
            ByPrefix.FindOrAdd(Prefix).Add(Note);
        }
    }

    int32 Given = 0;
    TOptional<FScopedTransaction> Transaction;
    for(const TPair<FString, TArray<ATheNote*>>& Group : ByPrefix)
    {
        TArray<const FTheNoteRecord*> Records;
        for(const ATheNote* Note : Group.Value)
        {
            Records.Add(&Note->Record);
        }
        for(const TPair<int32, FString>& Entry : FTheNoteCodes::Plan(Records, Group.Key))
        {
            if(!Transaction.IsSet())
            {
                Transaction.Emplace(NSLOCTEXT("TheNotes", "AssignCodes", "Give notes their codes"));
            }
            ATheNote* Note = Group.Value[Entry.Key];
            UE_LOG(LogTheNotes, Log, TEXT("%s \"%s\": code %s -> %s"), *Note->Record.Id.ToString(), *Note->Record.Title, Note->Record.Code.IsEmpty() ? TEXT("(none)") : *Note->Record.Code, *Entry.Value);
            Note->Modify();
            Note->Record.Code = Entry.Value;
            // The details panel's own end of an edit: the note redraws and the store writes its file.
            Note->PostEditChange();
            ++Given;
        }
    }
    return Given;
}

void UTheNotesEditorSubsystem::CommentOnAssets(const TArray<FString>& AssetPackageNames, const FString& Text)
{
    if(AssetPackageNames.Num() == 0 || Text.IsEmpty())
    {
        return;
    }

    const FString Author = UTheNotesUserSettings::ResolvedAuthorName();
    TArray<FTheNoteRecord> Records = FTheNoteStore::LoadAssetComments(Author);

    for(const FString& AssetPackageName : AssetPackageNames)
    {
        FTheNoteRecord Record = FTheNoteStore::MakeAssetRecord(AssetPackageName);

        // The asset's own name is the title, so the list reads as a list of assets rather than of
        // first lines. The comment is one field to type, and asking for a title as well is asking for
        // the asset's name a second time.
        Record.Title = FPackageName::GetShortName(AssetPackageName);
        Record.Body = Text;
        Records.Add(MoveTemp(Record));
    }

    FString Error;
    if(!FTheNoteStore::SaveAssetComments(Author, Records, Error))
    {
        UE_LOG(LogTheNotes, Error, TEXT("%s"), *Error);
        return;
    }

    // Our own write comes back through the directory watcher like anyone else's, and a reload it
    // triggers would despawn and respawn every note standing in the open level for nothing.
    LastSelfWriteSeconds = FPlatformTime::Seconds();
    UE_LOG(LogTheNotes, Log, TEXT("%d asset comment(s) written to %s"), AssetPackageNames.Num(), *FTheNoteStore::AssetsFilePath(Author));
    NotesChanged.Broadcast();
}

bool UTheNotesEditorSubsystem::FocusOnNote(const FGuid& Id)
{
    for(ATheNote* Note : GetLevelNotes())
    {
        if(Note->Record.Id == Id)
        {
            if(GEditor)
            {
                GEditor->SelectNone(false, true, false);
                GEditor->SelectActor(Note, true, true);
                GEditor->MoveViewportCamerasToActor(*Note, false);
            }
            return true;
        }
    }
    return FocusOnAsset(Id);
}

bool UTheNotesEditorSubsystem::FocusOnAsset(const FGuid& Id)
{
    for(const FString& File : FTheNoteStore::AssetFiles())
    {
        TArray<FTheNoteRecord> Records;
        FString Error;
        if(!FTheNoteStore::LoadFile(File, Records, Error))
        {
            UE_LOG(LogTheNotes, Warning, TEXT("%s"), *Error);
            continue;
        }

        const FTheNoteRecord* Found = Records.FindByPredicate([&Id](const FTheNoteRecord& Record) { return Record.Id == Id; });
        if(!Found || Found->Asset.IsEmpty())
        {
            continue;
        }

        // By package name rather than by object path: the record stores the package, and building an
        // object path out of it would guess that the asset inside is named after its package — true
        // for everything the content browser makes and not a rule the engine keeps.
        TArray<FAssetData> Assets;
        IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*Found->Asset), Assets);
        if(Assets.Num() == 0)
        {
            UE_LOG(LogTheNotes, Warning, TEXT("The asset '%s' this comment is about no longer exists"), *Found->Asset);
            return false;
        }

        FContentBrowserModule& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
        ContentBrowser.Get().SyncBrowserToAssets(Assets);
        return true;
    }
    return false;
}

bool UTheNotesEditorSubsystem::DeleteNote(const FGuid& Id)
{
    // No world is not a refusal any more: an asset comment lives in a file and is deleted whether or
    // not a level happens to be open.
    UWorld* World = EditorWorld();
    const TArray<ATheNote*> Notes = World ? GetLevelNotes() : TArray<ATheNote*>();

    for(ATheNote* Note : Notes)
    {
        if(Note->Record.Id != Id)
        {
            continue;
        }

        const FScopedTransaction Transaction(NSLOCTEXT("TheNotes", "DeleteNote", "Delete DEV Note"));

        // Not guarded by bApplyingStore: this IS a change the store has to hear about, and the author
        // whose last note this was stays in KnownAuthors so the flush writes his file empty and removes it.
        World->DestroyActor(Note);
        MarkDirty();
        return true;
    }
    return DeleteAssetComment(Id);
}

bool UTheNotesEditorSubsystem::DeleteAssetComment(const FGuid& Id)
{
    for(const FString& File : FTheNoteStore::AssetFiles())
    {
        TArray<FTheNoteRecord> Records;
        FString Error;
        if(!FTheNoteStore::LoadFile(File, Records, Error))
        {
            UE_LOG(LogTheNotes, Warning, TEXT("%s"), *Error);
            continue;
        }

        const int32 Index = Records.IndexOfByPredicate([&Id](const FTheNoteRecord& Record) { return Record.Id == Id; });
        if(Index == INDEX_NONE)
        {
            continue;
        }

        // Taken before the removal: the author is what says which file to write back, and the last
        // comment in a file takes the only copy of it with him.
        const FString Author = Records[Index].Author;
        Records.RemoveAt(Index);

        if(!FTheNoteStore::SaveAssetComments(Author, Records, Error))
        {
            UE_LOG(LogTheNotes, Error, TEXT("%s"), *Error);
            return false;
        }

        LastSelfWriteSeconds = FPlatformTime::Seconds();
        NotesChanged.Broadcast();
        return true;
    }
    return false;
}

TArray<FTheNoteRecord> UTheNotesEditorSubsystem::CollectAllNotes() const
{
    TArray<FTheNoteRecord> All;

    // The open level is read from its actors, not from its files: a note moved a second ago is on
    // screen and has to be in the list, and its file is up to three quarters of a second behind.
    for(const ATheNote* Note : GetLevelNotes())
    {
        FTheNoteRecord Record = Note->ToRecord();
        Record.Level = TrackedLevel;
        All.Add(MoveTemp(Record));
    }

    // The open level's own notes are the ones already taken from actors above. An asset comment is
    // never one of them — it has no level and no actor — so the test asks about the level note, not
    // about a level being empty: with no map open, an empty tracked level would otherwise swallow
    // every asset comment there is.
    for(const FTheNoteRecord& Record : FTheNoteStore::LoadAll())
    {
        if(!Record.Asset.IsEmpty() || Record.Level != TrackedLevel)
        {
            All.Add(Record);
        }
    }

    All.Sort(
        [](const FTheNoteRecord& A, const FTheNoteRecord& B)
        {
            if(A.Author != B.Author)
            {
                return A.Author < B.Author;
            }
            if(A.Collection != B.Collection)
            {
                return A.Collection < B.Collection;
            }
            return A.Title < B.Title;
        });
    return All;
}

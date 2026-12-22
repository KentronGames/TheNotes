// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "Containers/Ticker.h"

#include "TheNoteRecord.h"

#include "TheNotesEditorSubsystem.generated.h"

/**
 * Keeps the notes on disk and the note actors in the open level saying the same thing.
 *
 * The direction is decided per event and never runs both ways at once. Opening a level reads the
 * files and spawns; from then on the actors are the truth and every change flushes back to the
 * files. Nothing here ever writes into the map: the actors are spawned transient, which is the one
 * guarantee that keeps a developer's notes out of the level designer's files.
 *
 * The set of notes is always re-derived from the world rather than remembered. Undo and redo move
 * actors in and out behind our back, and a remembered list would have to be repaired after each
 * one; a list read from the world is correct by construction.
 */
UCLASS()
class THENOTESEDITOR_API UTheNotesEditorSubsystem : public UEditorSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Writes a new note at a world position, spawns its actor and selects it. */
    class ATheNote* CreateNoteAt(const FVector& Location);

    /**
     * Writes a new note of a kind the project names (None is an ordinary note), standing in an outliner folder
     * (None for none; a folder the level does not have is kept in the record and not created), spawns it and
     * selects it.
     */
    class ATheNote* CreateNoteOfKind(const FVector& Location, FName Kind, FName Folder, const TArray<struct FTheNotePathPoint>* Path = nullptr);

    /** Stands a note made elsewhere - of a bug report - in the open level as it is, its identity included, and selects it. */
    class ATheNote* AddNote(const struct FTheNoteRecord& Record);

    /** Writes a new path through these corners, exactly where they are, and selects it. */
    class ATheNote* CreatePath(const TArray<FVector>& Corners, FName Kind, FName Folder);

    /**
     * Gives every note of the open level whose kind has a Code Prefix and that has no code - or shares one with an older
     * note, after a merge - its lasting code (FTheNoteCodes). Undone with Ctrl+Z, written to the files. Answers how many.
     */
    int32 AssignCodes();

    /** The note actor with this identity in the open level, or null. */
    class ATheNote* FindNote(const FGuid& Id) const;

    /** What a link points at in the open level: the note, the actor, or null when it is gone. */
    class AActor* ResolveLinkTarget(const struct FTheNoteLink& Link) const;

    /**
     * Writes the same comment onto each of these assets and puts it on disk at once.
     *
     * Not deferred like a level note: an asset comment has no actor to hold it in the meantime, so
     * between the dialog closing and the file being written it would exist nowhere at all. One text
     * over several assets is what a multiple selection means — the developer said one thing about the
     * batch, and a comment per asset is what makes it findable from any one of them.
     */
    void CommentOnAssets(const TArray<FString>& AssetPackageNames, const FString& Text);

    /** Selects the note with this identity and moves the viewport cameras to it, or shows the asset it is about. */
    bool FocusOnNote(const FGuid& Id);

    /**
     * Removes the note with this identity from the open level, and from the file at the next flush.
     *
     * Deleting IS how a note is closed: the store is committed text, so the thought stays in history
     * while the level stops carrying a marker nobody needs any more. Answers false for a note that
     * belongs to a level that is not open — there is no actor to remove. An asset comment is deleted
     * from whichever author's file holds it, open level or not: it has no actor to be missing.
     */
    bool DeleteNote(const FGuid& Id);

    /** Every note the browser lists: the open level from its actors, every other level from disk. */
    TArray<FTheNoteRecord> CollectAllNotes() const;

    /** The note actors standing in the open level. */
    TArray<class ATheNote*> GetLevelNotes() const;

    /** The long package name of the level whose notes are loaded, or empty when none is. */
    const FString& GetTrackedLevel() const { return TrackedLevel; }

    /** Writes every pending change to disk immediately. */
    void Flush();

    /**
     * Throws away the spawned notes and reads the open level's files again.
     *
     * The one thing that makes notes arriving from source control visible without reopening the
     * map. Pending local changes are written first, so this never costs unsaved work.
     */
    void Reload();

    /** Raised after the store or the set of note actors changes, so the browser can refresh. */
    FSimpleMulticastDelegate& OnNotesChanged() { return NotesChanged; }

private:
    void HandleMapOpened(const FString& Filename, bool bAsTemplate);

    /** Before another map replaces this one: what is pending is written while its notes still stand. */
    void HandleMapLoad(const FString& Filename, struct FCanLoadMap& OutCanLoadMap);

    /**
     * The files changed under us - another editor, the agent's read-out, source control: the standing notes take the
     * files' version in place - changed ones updated, new ones spawned, gone ones removed - so an actor a text box is
     * bound to is never replaced under the cursor. A note changed here and not yet written keeps its change.
     */
    void ApplyExternalChanges();
    void HandleActorMoved(AActor* Actor);
    void HandleActorDeleted(AActor* Actor);
    void HandleObjectPropertyChanged(UObject* Object, struct FPropertyChangedEvent& Event);
    void HandleUndoRedo();
    void HandleStoreDirectoryChanged(const TArray<struct FFileChangeData>& Changes);
    bool HandleTick(float DeltaTime);

    /**
     * Registers the file watch, or re-registers it when the configured directory has changed.
     *
     * Silently does nothing while the directory does not exist: the platform watcher opens an
     * existing handle and cannot wait for one to appear, and the ticker calls this again — so a
     * project whose first note has not been written yet starts watching the moment it is.
     */
    void StartWatchingStore();
    void StopWatchingStore();

    class UWorld* EditorWorld() const;
    static FString LevelPackageNameOf(const class UWorld* World);

    bool DeleteAssetComment(const FGuid& Id);

    /** Turns picked notes into note links and records each target's label, identity and position. */
    void ResolveLinks(class ATheNote& Note) const;
    bool FocusOnAsset(const FGuid& Id);

    void ReloadFromStore();
    void DespawnAll();
    class ATheNote* SpawnFor(const FTheNoteRecord& Record);
    void MarkDirty();

    /** Long package name of the level the spawned actors belong to; empty when there is none. */
    FString TrackedLevel;

    /**
     * Every author with notes in this level, from the moment it was opened. An author whose last
     * note has just been deleted is still in here, because his file has to be written to say so.
     */
    TSet<FString> KnownAuthors;

    /** True while this subsystem is the one changing actors, so its own work does not look dirty. */
    bool bApplyingStore = false;

    bool bDirty = false;

    /** The directory the watch is registered on. Empty means nothing is being watched. */
    FString WatchedDirectory;

    /**
     * Raised when the spawned actors have to be built again, acted on by the ticker so a burst costs one
     * reload. Two causes: the files changed under us, or a setting that decides what a note looks like
     * did — the mark's colour lives in its pixels, so the standing actors hold the old texture.
     */
    bool bReloadRequested = false;

    /**
     * When this subsystem last wrote the store, on the platform clock.
     *
     * Our own writes come back through the watcher like anyone else's, and a reload triggered by
     * them would destroy and respawn the very actors the developer is dragging. Anything arriving
     * within the grace window after a write of ours is therefore taken to be that write.
     */
    double LastSelfWriteSeconds = 0.0;

    /**
     * Each note as this editor last read or wrote it. A flush merges against it instead of overwriting the file: a
     * note in the file that this editor never had was added by someone else and is kept; a note this editor had and
     * no longer stands was deleted here and goes; a note this editor has not changed takes the file's version.
     */
    TMap<FGuid, FTheNoteRecord> Known;

    /** Set by the directory watcher, acted on by the ticker: the files may differ from what stands. */
    bool bExternalChange = false;

    FSimpleMulticastDelegate NotesChanged;

    FDelegateHandle MapOpenedHandle;
    FDelegateHandle MapLoadHandle;
    FDelegateHandle ActorMovedHandle;
    FDelegateHandle ActorDeletedHandle;
    FDelegateHandle PropertyChangedHandle;
    FDelegateHandle UndoRedoHandle;
    FDelegateHandle StoreWatcherHandle;
    FTSTicker::FDelegateHandle TickerHandle;
};

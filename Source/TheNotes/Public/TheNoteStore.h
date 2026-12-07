// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"

#include "TheNoteRecord.h"

/**
 * The note files on disk: <NotesDirectory>/<Author>/<Level>/<Id>.json, one note a file, plus <Author>/Assets.json.
 *
 * One file per note is the whole conflict story. Two developers writing notes in the same level - into one shared
 * kind's directory too - write different files, so their work merges without a conflict; one file for all of an
 * author's (or a shared kind's) notes in a level made every two branches that both added notes conflict, and a
 * conflict resolved with one side dropped the other's notes. A file's path still answers which author, which level and which note without parsing it. The older
 * <Author>/<Level>.json is still read; the next save spreads it into the level's directory and removes it.
 *
 * Comments on assets take one more file per author rather than one per asset: an asset is commented
 * once or twice in its life, so a file each would be a directory of one-line files, and the whole
 * point of the asset file is that a reader — a person or an agent — opens ONE path to see what this
 * author has said about the content. A level's flattened name always carries its mount point
 * (/Game/Maps/L_Main becomes Game.Maps.L_Main.json), so no level can claim the assets file's name.
 */
struct THENOTES_API FTheNoteStore
{
    /** File name for a level, without directory: /Game/Maps/L_Main becomes Game.Maps.L_Main.json. */
    static FString LevelFileName(const FString& LevelPackageName);

    /** File name every author's asset comments are kept in, without directory. */
    static FString AssetsFileName();

    /**
     * Whose file a note is kept in: its kind's shared directory when the kind has one, its author's otherwise.
     * The directory a note's file sits in under the notes directory, so it is also what FilePath takes as Author.
     */
    static FString FileOwner(const FTheNoteRecord& Record);

    /** Full path of one author's single file for one level - the older layout, read and then spread by the next save. */
    static FString FilePath(const FString& Author, const FString& LevelPackageName);

    /** The directory one author's notes for one level stand in, a file each. */
    static FString LevelDirectory(const FString& Author, const FString& LevelPackageName);

    /** Full path of one note's file. */
    static FString NoteFilePath(const FString& Author, const FString& LevelPackageName, const FGuid& Id);

    /** Every file one author has for one level: the older single file if it is still there, then a file per note. */
    static TArray<FString> AuthorFilesForLevel(const FString& Author, const FString& LevelPackageName);

    /** Full path of one author's asset comments. */
    static FString AssetsFilePath(const FString& Author);

    /** Every note file that exists for a level, across all authors. */
    static TArray<FString> FilesForLevel(const FString& LevelPackageName);

    /** Every note file that exists, for every level and author. */
    static TArray<FString> AllFiles();

    /** Every author's assets file that exists. */
    static TArray<FString> AssetFiles();

    /**
     * Reads one file. Returns false and fills OutError on malformed JSON, leaving OutRecords empty:
     * a file we cannot read is reported, never silently treated as a level with no notes.
     */
    static bool LoadFile(const FString& FilePath, TArray<FTheNoteRecord>& OutRecords, FString& OutError);

    /**
     * Writes one author's notes for one level, replacing whatever the file held.
     *
     * An empty level writes the assets file instead: no level line at the top, and each entry carries
     * the asset it is about, because one asset file holds comments on many assets while one level file
     * holds notes standing in one level.
     */
    static bool SaveFile(const FString& FilePath, const FString& Author, const FString& LevelPackageName, const TArray<FTheNoteRecord>& Records, FString& OutError);

    /** Deletes an author's file for a level. Missing is success — the state asked for is reached. */
    static bool DeleteFile(const FString& FilePath, FString& OutError);

    /**
     * The notes these files hold, one record an id however many files carry it: a note in both a level's older single
     * file and its own file is read from its own file, a note twice in one layout from the later file. Unreadable files
     * are logged and skipped.
     */
    static TArray<FTheNoteRecord> LoadFiles(const TArray<FString>& Files);

    /** Every note in a level, from every author, with unreadable files logged and skipped. */
    static TArray<FTheNoteRecord> LoadLevel(const FString& LevelPackageName);

    /** Every note anywhere, for the browser's list. */
    static TArray<FTheNoteRecord> LoadAll();

    /** One author's comments on assets, sorted by the asset they are about. */
    static TArray<FTheNoteRecord> LoadAssetComments(const FString& Author);

    /** Writes one author's asset comments, removing the file when he has none left. */
    static bool SaveAssetComments(const FString& Author, const TArray<FTheNoteRecord>& Records, FString& OutError);

    /** A new record, signed by this developer and stamped with the current time. */
    static FTheNoteRecord MakeRecord(const FString& LevelPackageName, const FVector& Location);

    /** A new comment on an asset, signed and stamped the same way. */
    static FTheNoteRecord MakeAssetRecord(const FString& AssetPackageName);
};

#include "ui/FolderMerge.h"

#include "instruments/MovedSounds.h"
#include "io/ProjectFile.h"
#include "ui/Preferences.h"

#include <algorithm>

namespace syntra
{
namespace
{
    constexpr int kChunkBytes = 1 << 20;

    void addMoves (std::vector<FileMove>& moves, const juce::File& folder, const juce::File& mainFolder, const juce::Array<juce::File>& files)
    {
        for (const juce::File& file : files)
        {
            const juce::File target = mainFolder.getChildFile (file.getRelativePathFrom (folder));
            const bool planned =
                std::any_of (moves.begin(), moves.end(), [&target] (const FileMove& other) { return other.target == target; });
            if (planned || target.exists() || file.isSymbolicLink() || file.isAChildOf (mainFolder))
                continue;

            moves.push_back ({file, target});
        }
    }

    bool copyToDisk (const juce::File& source, const juce::File& target, const std::function<bool()>& shouldStop)
    {
        juce::FileInputStream input (source);
        juce::FileOutputStream output (target);
        if (!input.openedOk() || !output.openedOk())
            return false;

        while (!input.isExhausted())
        {
            if (shouldStop != nullptr && shouldStop())
                return false;
            if (output.writeFromInputStream (input, kChunkBytes) <= 0)
                return false;
        }

        output.flush();
        return input.getStatus().wasOk() && output.getStatus().wasOk() && output.getPosition() == input.getTotalLength();
    }
} // namespace

std::vector<FileMove> planFolderMerge (const juce::File& mainFolder, const juce::StringArray& alternativeFolders)
{
    std::vector<FileMove> moves;
    if (!Preferences::isFolderAvailable (mainFolder))
        return moves;

    constexpr int kFiles = juce::File::findFiles | juce::File::ignoreHiddenFiles;
    for (const juce::String& path : alternativeFolders)
    {
        const juce::File folder (path);
        if (folder == mainFolder || !Preferences::isFolderAvailable (folder))
            continue;

        addMoves (moves, folder, mainFolder, folder.findChildFiles (kFiles, false, "*" + io::kProjectExtension));
        for (const juce::String& name : {kRecordingsFolder, kExportsFolder})
        {
            addMoves (moves, folder, mainFolder,
                      folder.getChildFile (name).findChildFiles (kFiles, true, "*", juce::File::FollowSymlinks::no));
        }
    }

    return moves;
}

bool moveFileSafely (const FileMove& move, const std::function<bool()>& shouldStop)
{
    if (move.target.exists() || move.target.getParentDirectory().createDirectory().failed())
        return false;

    const juce::File partial = move.target.getSiblingFile (move.target.getFileName() + ".part");
    partial.deleteFile();
    if (!copyToDisk (move.source, partial, shouldStop))
    {
        partial.deleteFile();
        return false;
    }

    partial.setLastModificationTime (move.source.getLastModificationTime());
    if (move.target.exists() || !partial.moveFileTo (move.target))
    {
        partial.deleteFile();
        return false;
    }
    if (!move.source.deleteFile())
    {
        move.target.deleteFile();
        return false;
    }

    return true;
}

FolderMerger::FolderMerger (std::vector<FileMove> plannedMoves)
    : ThreadWithProgressWindow (TRANS ("Moving files to the project folder"), true, true, -1), moves (std::move (plannedMoves))
{
}

void FolderMerger::run()
{
    for (size_t i = 0; i < moves.size() && !threadShouldExit(); ++i)
    {
        setProgress (static_cast<double> (i) / static_cast<double> (moves.size()));
        setStatusMessage (moves[i].source.getFileName());
        if (moveFileSafely (moves[i], [this] { return threadShouldExit(); }))
        {
            moved.push_back (moves[i]);
        }
        else if (!threadShouldExit())
        {
            ++numFailed;
        }
    }
}

void FolderMerger::threadComplete (bool) { juce::NullCheckedInvocation::invoke (onFinished, moved, numFailed); }
} // namespace syntra

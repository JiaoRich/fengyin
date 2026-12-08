#pragma once

#include "OnlineScoreDemo.h"
#include <map>

namespace fengyin::score_demo {
class LocalLibrary
{
public:
    using Files = std::map<String, juce::File>;

    LocalLibrary()
    {
        const auto pathToSettings = settingsPath();
        const auto settings = juce::JSON::parse(pathToSettings);
        const auto path = settings.getProperty("directory", {}).toString();
        if (juce::File::isAbsolutePath(path)) directory = juce::File(path);
        else if (!pathToSettings.exists())
        {
            const auto installPath = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                .getSiblingFile("score-library-path.txt").loadFileAsString().trim();
            if (juce::File::isAbsolutePath(installPath)) directory = juce::File(installPath);
        }
        const auto savedFavorites = settings.getProperty("favorites", {});
        if (const auto* paths = savedFavorites.getArray())
            for (const auto& saved : *paths)
                if (const auto favorite = saved.toString(); juce::File::isAbsolutePath(favorite))
                    favorites.addIfNotAlreadyThere(favorite);
    }

    static Files scan(const juce::File& folder)
    {
        Files found;
        for (const auto& entry : juce::RangedDirectoryIterator(folder, true, "*",
                 juce::File::findFiles | juce::File::ignoreHiddenFiles, juce::File::FollowSymlinks::no))
        {
            const auto& file = entry.getFile();
            if (file.hasFileExtension("mp4;m4v;mov;webm;mkv;avi;wmv;mpg;mpeg") && !file.isSymbolicLink())
                found.emplace(file.getRelativePathFrom(folder), file);
        }
        return found;
    }

    bool save() const
    {
        juce::Array<var> paths;
        for (const auto& favorite : favorites) paths.add(favorite);
        const auto file = settingsPath();
        return file.getParentDirectory().createDirectory()
            && file.replaceWithText(juce::JSON::toString(object({{"directory", directory.getFullPathName()},
                                                                  {"favorites", var(paths)}})));
    }

    var snapshot(const String& status, const String& message = {}) const
    {
        juce::Array<var> entries;
        for (const auto& [id, file] : files)
            entries.add(object({{"id", id}, {"name", file.getFileNameWithoutExtension()},
                                {"favorite", favorites.contains(file.getFullPathName())}}));
        return object({{"status", status}, {"message", message}, {"entries", var(entries)},
                       {"revision", revision}, {"directory", directory.getFullPathName()}});
    }

    juce::File directory;
    juce::StringArray favorites;
    Files files;
    int revision = 0;
    bool scanning = false;
    bool scanned = false;

private:
    static juce::File settingsPath()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("FengYin").getChildFile("score-library-demo.json");
    }
};
}

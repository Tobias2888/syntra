#include "model/Migrations.h"

#include "model/Ids.h"
#include "model/versions/ProjectVersion2.h"
#include "model/versions/ProjectVersion3.h"
#include "model/versions/ProjectVersion4.h"

namespace syntra
{
const FileFormat& getProjectFormat()
{
    static const FileFormat format = []
    {
        std::vector<std::unique_ptr<FileVersion>> versions;
        versions.push_back (std::make_unique<ProjectVersion2>());
        versions.push_back (std::make_unique<ProjectVersion3>());
        versions.push_back (std::make_unique<ProjectVersion4>());
        return FileFormat (ids::PROJECT, ids::schemaVersion, std::move (versions));
    }();
    jassert (format.getCurrentVersion() == kSchemaVersion);
    return format;
}

juce::Result migrateProject (juce::ValueTree& project)
{
    if (!project.hasType (ids::PROJECT))
        return juce::Result::fail ("Not a SYNTRA project (root element is '" + project.getType().toString() + "')");

    return getProjectFormat().upgrade (project);
}
} // namespace syntra

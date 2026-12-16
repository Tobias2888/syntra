#include "instruments/SoundLibrary.h"

namespace syntra
{
const std::vector<SoundLibrary::Entry>& SoundLibrary::getEntries()
{
    static const std::vector<Entry> entries{
        {"Piano", "Grand Piano", 0, 0, 60, 3.0f},
        {"Piano", "Bright Piano", 0, 1, 60, 3.0f},
        {"Piano", "Electric Grand Piano", 0, 2, 60, -1.0f},
        {"Piano", "Honky-Tonk Piano", 0, 3, 60, 3.0f},
        {"Piano", "Electric Piano", 0, 4, 60, -1.5f},
        {"Piano", "Bell Electric Piano", 0, 5, 60, 2.0f},
        {"Piano", "Wide Electric Piano", 8, 4, 60, 2.5f},
        {"Piano", "Wide Bell Electric Piano", 8, 5, 60, 5.5f},
        {"Piano", "Harpsichord", 0, 6, 60, 0.0f},
        {"Piano", "Full Harpsichord", 8, 6, 60, 1.0f},
        {"Piano", "Clavinet", 0, 7, 60, 0.0f},
        {"Organ", "Drawbar Organ", 0, 16, 60, 2.5f},
        {"Organ", "Percussive Organ", 0, 17, 60, -2.5f},
        {"Organ", "Rock Organ", 0, 18, 60, -1.0f},
        {"Organ", "Church Organ", 0, 19, 60, 0.0f},
        {"Organ", "Reed Organ", 0, 20, 60, 1.0f},
        {"Organ", "Wide Drawbar Organ", 8, 16, 60, 7.5f},
        {"Organ", "Wide Percussive Organ", 8, 17, 60, 1.0f},
        {"Organ", "Small Church Organ", 8, 19, 60, -1.5f},
        {"Organ", "Accordion", 0, 21, 60, 2.5f},
        {"Organ", "Italian Accordion", 8, 21, 60, 1.5f},
        {"Organ", "Bandoneon", 0, 23, 60, 2.0f},
        {"Organ", "Harmonica", 0, 22, 60, 2.0f},
        {"Guitar", "Nylon Guitar", 0, 24, 52, -1.0f},
        {"Guitar", "Steel Guitar", 0, 25, 52, 0.5f},
        {"Guitar", "12-String Guitar", 8, 25, 52, -0.5f},
        {"Guitar", "Clean Electric Guitar", 0, 27, 52, -1.0f},
        {"Guitar", "Jazz Guitar", 0, 26, 52, -1.0f},
        {"Guitar", "Muted Electric Guitar", 0, 28, 52, 4.0f},
        {"Guitar", "Funk Guitar", 8, 28, 52, 0.5f},
        {"Guitar", "Overdriven Guitar", 0, 29, 52, -3.0f},
        {"Guitar", "Distorted Guitar", 0, 30, 52, -6.0f},
        {"Guitar", "Hawaiian Guitar", 8, 26, 52, 1.5f},
        {"Guitar", "Ukulele", 8, 24, 52, -1.0f},
        {"Guitar", "Mandolin", 16, 25, 52, 0.5f},
        {"Guitar", "Banjo", 0, 105, 52, 2.5f},
        {"Guitar", "Guitar Harmonics", 0, 31, 52, -5.5f},
        {"Guitar", "Guitar Feedback", 8, 30, 52, -5.5f},
        {"Guitar", "Guitar Feedback 2", 8, 31, 52, 5.5f},
        {"Bass", "Fingered Bass", 0, 33, 36, 0.0f},
        {"Bass", "Picked Bass", 0, 34, 36, 0.5f},
        {"Bass", "Acoustic Bass", 0, 32, 36, 0.0f},
        {"Bass", "Fretless Bass", 0, 35, 36, -1.0f},
        {"Bass", "Slap Bass", 0, 36, 36, 0.5f},
        {"Bass", "Pop Bass", 0, 37, 36, 1.5f},
        {"Bass", "Synth Bass", 0, 38, 36, 0.5f},
        {"Bass", "Synth Bass 2", 0, 39, 36, -5.5f},
        {"Bass", "Synth Bass 3", 8, 38, 36, -0.5f},
        {"Bass", "Synth Bass 4", 8, 39, 36, -1.5f},
        {"Strings", "Violin", 0, 40, 60, -1.5f},
        {"Strings", "Slow Violin", 8, 40, 60, -1.5f},
        {"Strings", "Viola", 0, 41, 60, -1.0f},
        {"Strings", "Cello", 0, 42, 60, -0.5f},
        {"Strings", "Double Bass", 0, 43, 60, 5.5f},
        {"Strings", "String Section", 0, 48, 60, 1.5f},
        {"Strings", "Slow Strings", 0, 49, 60, -1.5f},
        {"Strings", "Tremolo Strings", 0, 44, 60, 0.0f},
        {"Strings", "Plucked Strings", 0, 45, 60, -1.0f},
        {"Strings", "Harp", 0, 46, 60, 0.0f},
        {"Strings", "Fiddle", 0, 110, 60, -5.0f},
        {"Strings", "Synth Strings", 0, 50, 60, -0.5f},
        {"Strings", "Synth Strings 2", 0, 51, 60, -1.0f},
        {"Strings", "Synth Strings 3", 8, 50, 60, -1.5f},
        {"Strings", "Orchestra Pad", 8, 48, 60, 1.5f},
        {"Strings", "Orchestra Hit", 0, 55, 60, 1.0f},
        {"Brass", "Trumpet", 0, 56, 55, 3.0f},
        {"Brass", "Muted Trumpet", 0, 59, 55, 0.5f},
        {"Brass", "Trombone", 0, 57, 55, -4.0f},
        {"Brass", "Tuba", 0, 58, 55, -5.0f},
        {"Brass", "French Horns", 0, 60, 55, -1.0f},
        {"Brass", "Brass Section", 0, 61, 55, 0.0f},
        {"Brass", "Brass Section 2", 8, 61, 55, 0.0f},
        {"Brass", "Synth Brass", 0, 62, 55, 0.0f},
        {"Brass", "Synth Brass 2", 0, 63, 55, 1.0f},
        {"Brass", "Synth Brass 3", 8, 62, 55, 1.0f},
        {"Brass", "Synth Brass 4", 8, 63, 55, 1.0f},
        {"Woodwinds", "Flute", 0, 73, 67, -2.0f},
        {"Woodwinds", "Piccolo", 0, 72, 67, -1.5f},
        {"Woodwinds", "Recorder", 0, 74, 67, -1.0f},
        {"Woodwinds", "Pan Flute", 0, 75, 67, -1.0f},
        {"Woodwinds", "Clarinet", 0, 71, 67, -5.0f},
        {"Woodwinds", "Oboe", 0, 68, 67, -3.5f},
        {"Woodwinds", "English Horn", 0, 69, 67, -2.0f},
        {"Woodwinds", "Bassoon", 0, 70, 67, -1.5f},
        {"Woodwinds", "Soprano Saxophone", 0, 64, 67, -2.5f},
        {"Woodwinds", "Alto Saxophone", 0, 65, 67, -3.0f},
        {"Woodwinds", "Tenor Saxophone", 0, 66, 67, -0.5f},
        {"Woodwinds", "Baritone Saxophone", 0, 67, 67, -0.5f},
        {"Woodwinds", "Ocarina", 0, 79, 67, -3.0f},
        {"Woodwinds", "Whistle", 0, 78, 67, -5.5f},
        {"Woodwinds", "Blown Bottle", 0, 76, 67, -2.5f},
        {"Voices", "Choir Aahs", 0, 52, 60, 1.0f},
        {"Voices", "Choir Oohs", 0, 53, 60, -2.0f},
        {"Voices", "Synth Voice", 0, 54, 60, 1.0f},
        {"Voices", "Solo Voice Lead", 0, 85, 60, -1.5f},
        {"Voices", "Space Choir", 0, 91, 60, 0.5f},
        {"Bells and mallets", "Glockenspiel", 0, 9, 72, 0.5f},
        {"Bells and mallets", "Xylophone", 0, 13, 72, 8.0f},
        {"Bells and mallets", "Marimba", 0, 12, 72, -1.0f},
        {"Bells and mallets", "Vibraphone", 0, 11, 72, 5.5f},
        {"Bells and mallets", "Celesta", 0, 8, 72, -1.0f},
        {"Bells and mallets", "Music Box", 0, 10, 72, -1.0f},
        {"Bells and mallets", "Tubular Bells", 0, 14, 72, -2.0f},
        {"Bells and mallets", "Church Bell", 8, 14, 72, -5.0f},
        {"Bells and mallets", "Dulcimer", 0, 15, 72, 5.5f},
        {"Bells and mallets", "Kalimba", 0, 108, 72, 5.0f},
        {"Bells and mallets", "Steel Drums", 0, 114, 72, -3.0f},
        {"Bells and mallets", "Tinker Bell", 0, 112, 72, 3.0f},
        {"World", "Sitar", 0, 104, 60, 2.0f},
        {"World", "Shamisen", 0, 106, 60, 7.5f},
        {"World", "Koto", 0, 107, 60, 2.0f},
        {"World", "Taisho Koto", 8, 107, 60, 1.5f},
        {"World", "Shakuhachi", 0, 77, 60, -5.5f},
        {"World", "Shehnai", 0, 111, 60, 1.0f},
        {"World", "Bagpipe", 0, 109, 60, -0.5f},
        {"Drum kits", "Standard Drum Kit", 128, 0, 36, 3.0f},
        {"Drum kits", "Room Drum Kit", 128, 8, 36, 2.5f},
        {"Drum kits", "Power Drum Kit", 128, 16, 36, 1.0f},
        {"Drum kits", "Electronic Drum Kit", 128, 24, 36, 0.5f},
        {"Drum kits", "808 Drum Kit", 128, 25, 36, -3.5f},
        {"Drum kits", "Jazz Drum Kit", 128, 32, 36, 1.5f},
        {"Drum kits", "Brush Drum Kit", 128, 40, 36, 2.5f},
        {"Drum kits", "Orchestra Drum Kit", 128, 48, 36, 4.5f},
        {"Drum kits", "Standard Drum Kit 2", 128, 1, 36, 2.0f},
        {"Drum kits", "Standard Drum Kit 3", 128, 2, 36, 2.0f},
        {"Drum kits", "Standard Drum Kit 4", 128, 3, 36, 2.0f},
        {"Drum kits", "Standard Drum Kit 5", 128, 4, 36, 3.5f},
        {"Drum kits", "Standard Drum Kit 6", 128, 5, 36, 2.5f},
        {"Drum kits", "Standard Drum Kit 7", 128, 6, 36, 2.5f},
        {"Drum kits", "Standard Drum Kit 8", 128, 7, 36, 2.0f},
        {"Drum kits", "Room Drum Kit 2", 128, 9, 36, 1.5f},
        {"Drum kits", "Room Drum Kit 3", 128, 10, 36, 0.0f},
        {"Drum kits", "Room Drum Kit 4", 128, 11, 36, 2.0f},
        {"Drum kits", "Room Drum Kit 5", 128, 12, 36, 3.0f},
        {"Drum kits", "Room Drum Kit 6", 128, 13, 36, 2.0f},
        {"Drum kits", "Room Drum Kit 7", 128, 14, 36, 2.0f},
        {"Drum kits", "Room Drum Kit 8", 128, 15, 36, 2.5f},
        {"Drum kits", "Power Drum Kit 2", 128, 17, 36, 2.0f},
        {"Drum kits", "Power Drum Kit 3", 128, 18, 36, 1.0f},
        {"Drum kits", "Power Drum Kit 4", 128, 19, 36, 1.0f},
        {"Drum kits", "Jazz Drum Kit 2", 128, 33, 36, 1.0f},
        {"Drum kits", "Jazz Drum Kit 3", 128, 34, 36, 2.5f},
        {"Drum kits", "Jazz Drum Kit 4", 128, 35, 36, 2.5f},
        {"Drum kits", "Jazz Drum Kit 5", 128, 36, 36, 2.0f},
        {"Drum kits", "Brush Drum Kit 2", 128, 41, 36, 4.5f},
        {"Drum kits", "Brush Drum Kit 3", 128, 42, 36, 3.5f},
        {"Percussion", "Timpani", 0, 47, 60, 8.0f},
        {"Percussion", "Taiko Drum", 0, 116, 60, 1.0f},
        {"Percussion", "Concert Bass Drum", 8, 116, 60, 1.5f},
        {"Percussion", "Melodic Tom", 0, 117, 60, 2.0f},
        {"Percussion", "Melodic Tom 2", 8, 117, 60, 1.5f},
        {"Percussion", "Synth Drum", 0, 118, 60, -2.5f},
        {"Percussion", "808 Tom", 8, 118, 60, 1.0f},
        {"Percussion", "Woodblock", 0, 115, 60, 8.0f},
        {"Percussion", "Castanets", 8, 115, 60, 5.5f},
        {"Percussion", "Agogo", 0, 113, 60, 6.0f},
        {"Percussion", "Reverse Cymbal", 0, 119, 60, 1.5f},
        {"Synth leads", "Saw Lead", 0, 81, 60, 1.0f},
        {"Synth leads", "Square Lead", 0, 80, 60, -1.0f},
        {"Synth leads", "Sine Lead", 8, 80, 60, -7.5f},
        {"Synth leads", "Calliope Lead", 0, 82, 60, 3.0f},
        {"Synth leads", "Chiff Lead", 0, 83, 60, 2.5f},
        {"Synth leads", "Charang Lead", 0, 84, 60, 0.0f},
        {"Synth leads", "Fifths Lead", 0, 86, 60, 7.5f},
        {"Synth leads", "Bass and Lead", 0, 87, 60, 1.5f},
        {"Synth pads", "Warm Pad", 0, 89, 60, 2.0f},
        {"Synth pads", "Polysynth Pad", 0, 90, 60, 0.5f},
        {"Synth pads", "Fantasy Pad", 0, 88, 60, 3.5f},
        {"Synth pads", "Bowed Glass Pad", 0, 92, 60, -2.0f},
        {"Synth pads", "Metallic Pad", 0, 93, 60, -4.0f},
        {"Synth pads", "Halo Pad", 0, 94, 60, 1.5f},
        {"Synth pads", "Sweep Pad", 0, 95, 60, 5.0f},
        {"Synth pads", "Ice Rain", 0, 96, 60, 1.5f},
        {"Synth pads", "Soundtrack", 0, 97, 60, 3.0f},
        {"Synth pads", "Crystal", 0, 98, 60, 3.5f},
        {"Synth pads", "Atmosphere", 0, 99, 60, -0.5f},
        {"Synth pads", "Brightness", 0, 100, 60, 3.0f},
        {"Synth pads", "Goblins", 0, 101, 60, 7.5f},
        {"Synth pads", "Echo Drops", 0, 102, 60, 3.0f},
        {"Synth pads", "Star Theme", 0, 103, 60, 1.0f},
        {"Sound effects", "Sea Shore", 0, 122, 60, 2.0f},
        {"Sound effects", "Birds", 0, 123, 60, -5.5f},
        {"Sound effects", "Telephone", 0, 124, 60, -3.5f},
        {"Sound effects", "Helicopter", 0, 125, 60, 8.0f},
        {"Sound effects", "Applause", 0, 126, 60, -3.0f},
        {"Sound effects", "Gun Shot", 0, 127, 60, -2.5f},
        {"Sound effects", "Guitar Fret Noise", 0, 120, 60, -1.5f},
        {"Sound effects", "Breath Noise", 0, 121, 60, -1.0f},
        {"Sound effects", "Noise Burst", 9, 125, 60, 0.5f},
    };
    return entries;
}

int SoundLibrary::findEntry (int bank, int program)
{
    const std::vector<Entry>& entries = getEntries();
    for (size_t i = 0; i < entries.size(); ++i)
    {
        if (entries[i].bank == bank && entries[i].program == program)
            return static_cast<int> (i);
    }
    return -1;
}

SoundLibrary& SoundLibrary::getInstance()
{
    static SoundLibrary library;
    return library;
}

juce::File SoundLibrary::getDownloadFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SYNTRA/Instruments");
}

juce::File SoundLibrary::getFile() const
{
    const juce::ScopedLock scope (lock);
    if (customFile != juce::File())
        return customFile;

    const juce::File program = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (const char* folder : {"Instruments", "../share/syntra/Instruments", "../Resources/Instruments"})
    {
        const juce::File bundled = program.getChildFile (folder).getChildFile (kFileName);
        if (bundled.existsAsFile())
            return bundled;
    }
    return getDownloadFolder().getChildFile (kFileName);
}

void SoundLibrary::setFile (const juce::File& newFile)
{
    const juce::ScopedLock scope (lock);
    customFile = newFile;
}

std::shared_ptr<const SampleProgram> SoundLibrary::load (int bank, int program)
{
    const juce::ScopedLock scope (lock);
    const juce::File file = getFile();
    if (font == nullptr || !font->isValid() || openFile != file)
    {
        programs.clear();
        openFile = file;
        font = std::make_unique<SoundFont> (file);
    }

    std::weak_ptr<const SampleProgram>& known = programs[{bank, program}];
    std::shared_ptr<const SampleProgram> loaded = known.lock();
    if (loaded == nullptr)
    {
        const std::shared_ptr<SampleProgram> fresh = font->load (bank, program);
        const int entry = findEntry (bank, program);
        if (fresh != nullptr && entry >= 0)
        {
            fresh->gain = juce::Decibels::decibelsToGain (getEntries()[static_cast<size_t> (entry)].trim);
        }
        loaded = fresh;
        known = loaded;
    }
    return loaded;
}
} // namespace syntra

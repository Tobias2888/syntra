#pragma once

#include "instruments/SoundLibrary.h"

#include <juce_core/juce_core.h>

namespace syntra
{
class TestSoundFont final
{
public:
    TestSoundFont()
    {
        writeFile();
        SoundLibrary::getInstance().setFile (folder.getFile().getChildFile (SoundLibrary::kFileName));
    }

    ~TestSoundFont()
    {
        SoundLibrary::getInstance().setFile ({});
        folder.getFile().deleteRecursively();
    }

private:
    static constexpr int kRate = 48000;
    static constexpr int kPeriod = 100;
    static constexpr int kLength = kPeriod * 48;

    static void writeText (juce::MemoryOutputStream& stream, const char* text, int size)
    {
        const int length = static_cast<int> (std::strlen (text));
        stream.write (text, static_cast<size_t> (length));
        stream.writeRepeatedByte (0, static_cast<size_t> (size - length));
    }

    static void writeShorts (juce::MemoryOutputStream& stream, std::initializer_list<int> values)
    {
        for (const int value : values)
        {
            stream.writeShort (static_cast<short> (value));
        }
    }

    static void writeChunk (juce::MemoryOutputStream& stream, const char* id, const juce::MemoryOutputStream& content,
                            const char* kind = "")
    {
        stream.write (id, 4);
        stream.writeInt (static_cast<int> (content.getDataSize() + std::strlen (kind)));
        stream.write (kind, std::strlen (kind));
        stream.write (content.getData(), content.getDataSize());
    }

    static void writePreset (juce::MemoryOutputStream& stream, const char* name, int bank, int program, int bag)
    {
        writeText (stream, name, 20);
        writeShorts (stream, {program, bank, bag});
        stream.writeRepeatedByte (0, 12);
    }

    void writeFile() const
    {
        juce::MemoryOutputStream audio;
        for (int i = 0; i < kLength + 46; ++i)
        {
            const float value =
                i < kLength ? std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (i % kPeriod) / kPeriod) : 0.0f;
            audio.writeShort (static_cast<short> (value * 16000.0f));
        }

        juce::MemoryOutputStream phdr, pbag, pgen, inst, ibag, igen, shdr;
        writePreset (phdr, "Tone", 0, 0, 0);
        writePreset (phdr, "Short", 0, 40, 1);
        writePreset (phdr, "EOP", 0, 0, 2);
        writeShorts (pbag, {0, 0, 1, 0, 2, 0});
        writeShorts (pgen, {41, 0, 41, 1, 0, 0});
        for (const std::pair<const char*, int>& item : {std::pair<const char*, int> ("Tone", 0), {"Short", 1}, {"EOI", 3}})
        {
            writeText (inst, item.first, 20);
            writeShorts (inst, {item.second});
        }
        writeShorts (ibag, {0, 0, 3, 0, 6, 0, 9, 0});
        writeShorts (igen, {54, 1, 38, -1200, 53, 0, 43, 0x3b00, 57, 1, 53, 0, 43, 0x7f3c, 57, 1, 53, 0, 0, 0});
        writeText (shdr, "Sine", 20);
        for (const int value : {0, kLength, kPeriod * 8, kPeriod * 40, kRate})
        {
            shdr.writeInt (value);
        }
        shdr.writeByte (60);
        shdr.writeByte (0);
        writeShorts (shdr, {0, 1});
        writeText (shdr, "EOS", 46);

        juce::MemoryOutputStream smpl, presets, body;
        writeChunk (smpl, "smpl", audio);
        for (const std::pair<const char*, const juce::MemoryOutputStream*>& part :
             {std::pair<const char*, const juce::MemoryOutputStream*> ("phdr", &phdr),
              {"pbag", &pbag},
              {"pgen", &pgen},
              {"inst", &inst},
              {"ibag", &ibag},
              {"igen", &igen},
              {"shdr", &shdr}})
        {
            writeChunk (presets, part.first, *part.second);
        }
        writeChunk (body, "LIST", smpl, "sdta");
        writeChunk (body, "LIST", presets, "pdta");
        juce::MemoryOutputStream file;
        writeChunk (file, "RIFF", body, "sfbk");
        folder.getFile().createDirectory();
        folder.getFile().getChildFile (SoundLibrary::kFileName).replaceWithData (file.getData(), file.getDataSize());
    }

    juce::TemporaryFile folder;
};
} // namespace syntra

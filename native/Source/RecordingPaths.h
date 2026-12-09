#pragma once
#include <juce_core/juce_core.h>
namespace fengyin {
struct RecordingPaths {
    static juce::File defaultRoot() {
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
            .getChildFile(juce::String::fromUTF8("风吟录制"));
    }
    static juce::File root() { return configuredRoot() == juce::File() ? defaultRoot() : configuredRoot(); }
    // The application sets the root on its message thread while recorders are idle.
    static void setRoot(const juce::File& folder) { configuredRoot() = folder; }
    static juce::File audio(const juce::File& base = root()){return base.getChildFile(juce::String::fromUTF8("录音文件"));}
    static juce::File video(const juce::File& base = root()){return base.getChildFile(juce::String::fromUTF8("录屏文件"));}
    static juce::File temporary(const juce::File& base = root()){return base.getChildFile(juce::String::fromUTF8("临时文件"));}
    static bool ensureFolders(){return audio().createDirectory().wasOk() && video().createDirectory().wasOk() && temporary().createDirectory().wasOk();}
    static bool canSaveTo(const juce::File& base) {
        if(!base.isDirectory()) return false;
        for(const auto& folder : {audio(base), video(base), temporary(base)}) {
            if(folder.createDirectory().failed()) return false;
            const juce::TemporaryFile probe(folder.getChildFile("fengyin-write-check"));
            auto stream = probe.getFile().createOutputStream();
            if(!stream || !stream->writeByte(0)) return false;
            stream->flush();
            if(stream->getStatus().failed()) return false;
        }
        return true;
    }
    static juce::File next(const juce::File& folder,const juce::String& extension,const juce::String& date={}) {
        const auto day=date.isNotEmpty()?date.substring(juce::jmax(0,date.length()-6)):juce::Time::getCurrentTime().formatted("%y%m%d");
        const auto prefix=juce::String::fromUTF8("风吟录制-")+day+"-";
        for(int sequence=1;sequence<10000;++sequence) {
            const auto file=folder.getChildFile(prefix+juce::String(sequence)+"."+extension);
            if(!file.exists() && !file.withFileExtension(".partial.mp4").exists()
                && !file.withFileExtension(".partial.wav").exists()
                && !file.withFileExtension(".status").exists() && !file.withFileExtension(".stop").exists())return file;
        }
        return folder.getChildFile(prefix+juce::Uuid().toString()+"."+extension);
    }
private:
    static juce::File& configuredRoot() {
        static juce::File folder;
        return folder;
    }
};
}

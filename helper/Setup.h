// What the window does: puts the helper in the home folder, starts it at login, and asks once for the password to let programs use the synth's USB.
#pragma once
#include <juce_core/juce_core.h>
#include <csignal>
#include <sys/stat.h>
namespace unh {
using juce::File; using juce::String;
struct Setup {
    static constexpr const char* kRule = "/etc/udev/rules.d/70-studio87-ultranova.rules";
    static constexpr const char* kRuleText = "SUBSYSTEM==\"usb\", ENV{DEVTYPE}==\"usb_device\", ATTR{idVendor}==\"1235\", ATTR{idProduct}==\"0011\", TAG+=\"uaccess\"";
    static File home() { return File::getSpecialLocation(File::userHomeDirectory); }
    static File xdg(const char* var, const char* def) { const auto v = juce::SystemStats::getEnvironmentVariable(var, {}); return File::isAbsolutePath(v) ? File(v) : home().getChildFile(def); }
    static File dir() { return xdg("XDG_DATA_HOME", ".local/share").getChildFile("Studio 87/UltraNova USB Helper"); }
    static File helper() { return dir().getChildFile("ultranova-helper"); }
    static File window() { return dir().getChildFile("UltraNova-USB-Helper"); }
    static File atLogin() { return xdg("XDG_CONFIG_HOME", ".config").getChildFile("autostart/studio87-ultranova-helper.desktop"); }
    static File menu() { return xdg("XDG_DATA_HOME", ".local/share").getChildFile("applications/studio87-ultranova-helper.desktop"); }
    static File run(const char* end) { return xdg("XDG_RUNTIME_DIR", "/tmp").getChildFile(String("studio87-ultranova-helper") + end); }
    static bool installed() { return helper().existsAsFile(); }
    static bool ruleThere() { return File(kRule).loadFileAsString().contains(kRuleText); }
    static String status() { return juce::StringArray::fromLines(run(".status").loadFileAsString())[1]; }
    static int state() { const auto t = run(".status").loadFileAsString(); return t.isEmpty() ? -1 : t.getIntValue(); }

    static bool put(const File& f, const void* d, size_t n, bool exec) { f.getParentDirectory().createDirectory(); const auto t = f.getSiblingFile(f.getFileName() + ".new"); return t.replaceWithData(d, n) && (!exec || t.setExecutePermission(true)) && t.moveFileTo(f); }
    static String quoted(const File& f) { return "\"" + f.getFullPathName().replace("\\", "\\\\").replace("\"", "\\\"").replace("`", "\\`").replace("$", "\\$") + "\""; }
    static void halt() { const int pid = run(".lock").loadFileAsString().getIntValue(); if (pid > 1 && File("/proc/" + String(pid) + "/exe").getLinkedTarget().getFileName().startsWith("ultranova-helper")) { ::kill(pid, SIGTERM); for (int i = 0; i < 40 && File("/proc/" + String(pid)).exists(); ++i) juce::Thread::sleep(100); } }
    static bool start() { juce::ChildProcess p; return p.start(juce::StringArray { "setsid", "-f", helper().getFullPathName() }, 0) && p.waitForProcessToFinish(5000); }
    // One question for the password, through the desktop's own window. The text that runs as administrator is fixed.
    static bool asRoot(const String& script) { juce::ChildProcess p; return p.start(juce::StringArray { "pkexec", "/bin/sh", "-c", script }) && p.waitForProcessToFinish(180000) && p.getExitCode() == 0; }
    static bool letIn() { return asRoot(String("printf '%s\\n' '") + kRuleText + "' > " + kRule + " && chmod 644 " + kRule + " && udevadm control --reload && udevadm trigger --action=add --subsystem-match=usb --attr-match=idVendor=1235"); }

    static juce::Result install(const void* data, size_t size) {
        halt(); if (!put(helper(), data, size, true)) return juce::Result::fail("Could not write to " + dir().getFullPathName());
        const auto me = File::getSpecialLocation(File::currentExecutableFile); if (me != window()) { juce::MemoryBlock b; if (!me.loadFileAsData(b) || !put(window(), b.getData(), b.getSize(), true)) return juce::Result::fail("Could not write to " + dir().getFullPathName()); }
        const String head = "[Desktop Entry]\nType=Application\nName=UltraNova USB Helper\nComment=Gives the Novation UltraNova a MIDI port\n", a = head + "Exec=" + quoted(helper()) + "\nX-GNOME-Autostart-enabled=true\nNoDisplay=true\n", m = head + "Exec=" + quoted(window()) + "\nCategories=AudioVideo;Audio;Midi;\n";
        if (!put(atLogin(), a.toRawUTF8(), a.getNumBytesAsUTF8(), false) || !put(menu(), m.toRawUTF8(), m.getNumBytesAsUTF8(), false)) return juce::Result::fail("Could not write the start entry.");
        if (!ruleThere() && !letIn()) { start(); return juce::Result::fail("It is installed, but the permission for the USB connection was not given. Press Install once more and enter your password."); }
        return start() ? juce::Result::ok() : juce::Result::fail("The helper did not start.");
    }
    static juce::Result remove() {
        halt(); if (ruleThere() && !asRoot(String("rm -f ") + kRule + " && udevadm control --reload")) return juce::Result::fail("The USB permission could not be removed. Try again and enter your password.");
        for (const auto& f : { atLogin(), menu(), helper(), window() }) f.deleteFile();
        dir().deleteFile(); return installed() ? juce::Result::fail("Could not delete " + helper().getFullPathName()) : juce::Result::ok();
    }
};
}

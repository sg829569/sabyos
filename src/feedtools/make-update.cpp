// Build a sabyOS hotfix manifest for the stable or beta channel (C++17).
#include "common.h"

#include <ctime>
#include <iostream>

using namespace sbt;

static const char *USAGE =
    "Build a sabyOS hotfix manifest for the stable or beta channel.\n"
    "\n"
    "Usage:\n"
    "    scripts/make-update --channel beta VERSION \"Release notes\" overlay/path [...]\n"
    "\n"
    "Each file path must start with \"overlay/\". The file is copied to\n"
    "updates/<channel>/files/<system path>, and updates/<channel>/manifest.json is\n"
    "rewritten with the new version, notes and SHA-256 checksums. Files already\n"
    "listed in that channel's manifest stay listed, so an update only downloads\n"
    "the files that changed.\n";

static std::string today() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return buf;
}

int main(int argc, char **argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    std::string channel = "stable";
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--channel") {
            if (i + 1 >= args.size()) {
                std::cerr << "--channel needs stable or beta\n";
                return 1;
            }
            channel = lowerAscii(trim(args[i + 1]));
            args.erase(args.begin() + (long)i, args.begin() + (long)i + 2);
            break;
        }
    }
    if (channel != "stable" && channel != "beta") {
        std::cerr << "Unknown channel: " << channel << " (use stable or beta)\n";
        return 1;
    }
    if (args.size() < 3) {
        std::cout << USAGE;
        return 1;
    }
    const std::string version = args[0];
    const std::string notes = args[1];
    const std::string root = findRoot();
    const std::string channelDir = root + "/updates/" + channel;
    const std::string manifestPath = channelDir + "/manifest.json";
    std::map<std::string, FeedEntry> keep;
    if (isRegular(manifestPath)) {
        Manifest old;
        std::string err;
        if (loadManifest(manifestPath, old, err)) {
            for (const FeedEntry &e : old.files) {
                if (!e.path.empty()) keep[e.path] = e;
            }
        }
    }
    try {
        for (size_t i = 2; i < args.size(); ++i) {
            std::string srcArg = absPath(args[i]);
            std::string rel = relPath(srcArg, root);
            if (!startsWith(rel, "overlay/")) {
                std::cerr << "Skip (not in overlay/): " << rel << "\n";
                return 1;
            }
            const std::string systemPath = rel.substr(8);
            const std::string full = root + "/" + rel;
            if (!isRegular(full)) {
                std::cerr << "File not found: " << rel << "\n";
                return 1;
            }
            const std::string dest = channelDir + "/files/" + systemPath;
            mkdirs(dirName(dest));
            struct stat st;
            if (::stat(full.c_str(), &st) != 0)
                throw std::runtime_error("cannot stat " + full);
            copyFile2(full, dest);
            FeedEntry e;
            e.path = systemPath;
            e.url = "files/" + systemPath;
            e.sha256 = sha256File(dest);
            e.mode = modeString(st.st_mode & 0777);
            keep[systemPath] = e;
        }
        Manifest m;
        m.version = version;
        m.channel = channel;
        std::string releaseVersion, codename;
        if (readReleaseInfo(root, releaseVersion, codename) && !codename.empty())
            m.codename = codename;
        else
            m.codename = "Green Bloom";
        m.released = today();
        m.notes = notes;
        for (const auto &kv : keep) m.files.push_back(kv.second);
        mkdirs(channelDir);
        writeFile(manifestPath, renderManifest(m), 0644);
        std::cout << "Wrote " << manifestPath << " (channel " << channel << ", version "
                  << version << ", " << m.files.size() << " files)\n";
        std::cout << "Next: commit and push the updates/" << channel << " folder.\n";
        return 0;
    } catch (const std::exception &ex) {
        std::cerr << "make-update: " << ex.what() << "\n";
        return 1;
    }
}
